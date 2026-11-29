#!/usr/bin/env python3
"""Safe end-to-end check for the band/channel attack filter.

The AP we target is first added to the *whitelist*, so the attack loop runs
(and logs) but no deauth frame is ever transmitted: acl_wl_contains() vetoes
it inside attack_burst_for_ap().

It exercises: scan -> ls -> wl add -> sel -> start (whitelisted -> 0 frames) -> stop -> wl clear.
"""
import re
import sys
import time

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM4"
BAUD = 115200
BOOT_DRAIN = 1.6


def open_port(port):
    ser = serial.Serial(port, BAUD, timeout=0.2)
    ser.dtr = False
    ser.rts = False
    ser.reset_input_buffer()
    time.sleep(0.2)
    return ser


def drain(ser, seconds, sink):
    end = time.time() + seconds
    while time.time() < end:
        chunk = ser.read(4096)
        if chunk:
            sink.append(chunk.decode("utf-8", "replace"))


def send(ser, cmd, wait, sink, label=None):
    print(f"\n===== TX: {cmd} =====")
    ser.write((cmd + "\n").encode())
    sink.clear()
    drain(ser, wait, sink)
    text = "".join(sink)
    for line in text.splitlines():
        if line.strip():
            print("  " + line)
    return text


def main():
    ser = open_port(PORT)
    boot = []
    drain(ser, BOOT_DRAIN, boot)
    print("boot drain bytes:", sum(len(c) for c in boot))

    out = send(ser, "scan", 26, [])
    if "APs" not in out and "no APs" not in out:
        print("WARN: scan output not recognised")

    ls = send(ser, "ls", 2.0, [])
    ap5 = ap24 = None
    for line in ls.splitlines():
        m = re.match(r"\s*(\d+)\s+(\d+)\s+(2\.4GHz|5GHz)\s+(-?\d+)\s+"
                     r"([0-9A-Fa-f:]{17})", line)
        if not m:
            continue
        idx, ch, band, rssi, bssid = m.groups()
        if band == "5GHz" and ap5 is None:
            ap5 = (int(idx), int(ch), bssid)
        if band == "2.4GHz" and ap24 is None:
            ap24 = (int(idx), int(ch), bssid)
    print("picked 5G:", ap5, " 2.4G:", ap24)
    if not (ap24 or ap5):
        print("FAIL: no AP found")
        return 2

    bssid = (ap24 or ap5)[2]
    idx = (ap24 or ap5)[0]
    send(ser, f"wl add {bssid} bssid", 1.2, [])
    send(ser, f"sel {idx}", 1.2, [])

    # The AP is whitelisted: the loop runs but 0 frames may be sent.
    send(ser, "start 2", 3.5, [])
    send(ser, "status", 1.5, [])
    send(ser, "stop", 1.5, [])

    send(ser, f"wl rm {bssid}", 1.0, [])
    send(ser, "status", 1.0, [])

    ser.dtr = False
    ser.rts = False
    ser.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
