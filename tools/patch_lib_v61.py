"""Patch ESP-IDF v6.1's libnet80211.a (esp32c5) so ieee80211_raw_frame_sanity_check
accepts deauth (0xc0) frames built with a spoofed source address.

The v5.5.1 patched lib shipped with the repo differs from its stock lib in exactly
one byte: the `li a3, 0xd0` constant at function offset 0x128 becomes `li a3, 0xc0`.
This script locates the same instruction in the v6.1 archive's ieee80211_output.o
member, patches it, and writes a new archive next to the project.

Usage: python tools/patch_lib_v61.py
"""
import struct
import sys
from pathlib import Path

V61 = Path(r"D:\edit_software\ESP_IDF\.espressif\v6.1\esp-idf\components\esp_wifi\lib\esp32c5\libnet80211.a")
OUT = Path(r"E:\WORK_PROJECT\deauth\esp32-c5\patched_libnet\libnet80211_v61.a")
MEMBER = "ieee80211_output.o"
TARGET_ADDR = 0x128  # offset of the `li a3, 208` instruction inside the function


def parse_archive(data):
    """Yield (name, data_start, data_len, header_start)."""
    if data[:8] != b"!<arch>\n":
        raise ValueError("not an ar archive")
    pos = 8
    longnames = b""
    entries = []
    while pos + 60 <= len(data):
        hdr = data[pos:pos + 60]
        name = hdr[0:16].decode("ascii", "replace").rstrip()
        size = int(hdr[48:58].decode("ascii").strip() or 0)
        start = pos + 60
        entries.append((name, start, size, pos))
        # track GNU long-name table
        if name == "//":
            longnames = data[start:start + size]
        pos = start + size
        if size % 2:
            pos += 1
    return entries, longnames


def resolve_name(name, longnames):
    if name.startswith("/") and name[1:].isdigit():
        off = int(name[1:])
        end = longnames.find(b"/\n", off)
        if end < 0:
            end = longnames.find(b"\n", off)
        return longnames[off:end].decode()
    return name.rstrip("/")


def elf_sections(blob):
    if blob[:4] != b"\x7fELF":
        raise ValueError("not an ELF")
    is64 = blob[4] == 2
    if is64:
        raise ValueError("unexpected ELF64")
    e_shoff = struct.unpack_from("<I", blob, 0x20)[0]
    e_shentsize = struct.unpack_from("<H", blob, 0x2E)[0]
    e_shnum = struct.unpack_from("<H", blob, 0x30)[0]
    e_shstrndx = struct.unpack_from("<H", blob, 0x32)[0]
    secs = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sh_type = struct.unpack_from("<I", blob, off + 4)[0]
        sh_flags = struct.unpack_from("<I", blob, off + 8)[0]
        sh_addr = struct.unpack_from("<I", blob, off + 12)[0]
        sh_offset = struct.unpack_from("<I", blob, off + 16)[0]
        sh_size = struct.unpack_from("<I", blob, off + 20)[0]
        sh_name = struct.unpack_from("<I", blob, off)[0]
        secs.append((i, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_name))
    # section-name string table
    shstr_off = shstr_size = 0
    for i, sh_type, flags, addr, off, sz, name in secs:
        if i == e_shstrndx:
            shstr_off, shstr_size = off, sz
    strtab = blob[shstr_off:shstr_off + shstr_size]

    def secname(name_off):
        end = strtab.find(b"\x00", name_off)
        return strtab[name_off:end].decode("ascii", "replace")

    return [(i, sh_type, flags, addr, off, sz, secname(name))
            for (i, sh_type, flags, addr, off, sz, name) in secs]


def main():
    data = bytearray(V61.read_bytes())
    entries, longnames = parse_archive(data)
    member = None
    for name, start, size, hdr in entries:
        if resolve_name(name, longnames) == MEMBER:
            member = (start, size)
            break
    if not member:
        sys.exit("member not found")

    start, size = member
    # find the section holding ieee80211_raw_frame_sanity_check: several .text
    # sections start at vaddr 0, so match the section name and the instruction.
    secs = elf_sections(data[start:start + size])
    candidates = []
    for i, sh_type, flags, addr, off, sz, sname in secs:
        if sh_type != 1 or not (flags & 0x4 or flags & 0x2):
            continue
        if "sanity_check" in sname:
            candidates.append((sname, addr, off, sz))
    if not candidates:
        # fall back: any exec section whose byte at TARGET_ADDR is the li a3,0xd0
        for i, sh_type, flags, addr, off, sz, sname in secs:
            if sh_type == 1 and addr <= TARGET_ADDR < addr + sz:
                cand = start + off + (TARGET_ADDR - addr)
                if bytes(data[cand:cand + 4]) == bytes.fromhex("9306000d"):
                    candidates.append((sname, addr, off, sz))
    if not candidates:
        sys.exit("sanity_check section not found")
    sname, addr, off, sz = candidates[0]
    print(f"using section {sname} vaddr={addr:#x} fileoff={off:#x}")
    file_off = start + off + (TARGET_ADDR - addr)
    word = bytes(data[file_off:file_off + 4])
    print(f"member {MEMBER}: data@{start:#x} section vaddr={addr:#x} fileoff={off:#x}")
    print(f"instruction @0x{TARGET_ADDR:x}: {word.hex()}")
    if word != bytes.fromhex("9306000d"):
        sys.exit("unexpected instruction; refusing to patch")
    data[file_off + 3] = 0x0C
    OUT.write_bytes(data)
    print(f"patched -> {OUT} (byte {file_off:#x}: 0d -> 0c)")

    # verify by re-parsing
    check = OUT.read_bytes()
    assert check[file_off] == 0x93 and check[file_off + 3] == 0x0C


if __name__ == "__main__":
    main()
