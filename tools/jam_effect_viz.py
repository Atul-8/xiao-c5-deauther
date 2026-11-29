"""Jam-effect visualizer: control the DUT (COM4), log the victim (COM9), and
plot what the deauth flood does to the victim link.

Usage:
  python tools/jam_effect_viz.py --victim-port COM9 --dut-port COM4 \
      --ssid JAMTEST --attack 15

Outputs (under deauth/test/host/out/<session>/):
  victim.csv  - parsed samples
  effect.png  - timeline: loss%, RTT avg/max, RSSI, drops, attack window
  config.json - AP / ports / timing
"""
import argparse
import csv
import ctypes
import json
import os
import re
import time

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import serial.win32 as w

CLRDTR, SETDTR, CLRRTS, SETRTS = 6, 5, 4, 3
BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(BASE, "esp32-c5", "test", "host", "out")


class DtrSafeSerial:
    def __init__(self, port, baud=115200, timeout=0.2):
        self.port = port
        path = "\\\\.\\" + port
        self._h = w.CreateFile(path, w.GENERIC_READ | w.GENERIC_WRITE, 0,
                               None, w.OPEN_EXISTING, 0, None)
        if not self._h:
            raise OSError("CreateFile failed " + port)
        dcb = w.DCB()
        dcb.DCBlength = ctypes.sizeof(w.DCB)
        w.GetCommState(self._h, ctypes.byref(dcb))
        dcb.BaudRate = baud
        dcb.ByteSize = 8
        dcb.Parity = w.NOPARITY
        dcb.StopBits = w.ONESTOPBIT
        dcb.fBinary = 1
        dcb.fParity = 0
        dcb.fOutxCtsFlow = 0
        dcb.fOutxDsrFlow = 0
        dcb.fDtrControl = w.DTR_CONTROL_DISABLE
        dcb.fRtsControl = w.RTS_CONTROL_DISABLE
        dcb.fOutX = 0
        dcb.fInX = 0
        w.SetCommState(self._h, ctypes.byref(dcb))
        t = w.COMMTIMEOUTS()
        t.ReadIntervalTimeout = 20
        t.ReadTotalTimeoutMultiplier = 0
        t.ReadTotalTimeoutConstant = max(1, int(timeout * 1000))
        t.WriteTotalTimeoutMultiplier = 0
        t.WriteTotalTimeoutConstant = 500
        w.SetCommTimeouts(self._h, ctypes.byref(t))
        w.EscapeCommFunction(self._h, CLRDTR)
        w.EscapeCommFunction(self._h, CLRRTS)

    def read(self, n=8192):
        buf = ctypes.create_string_buffer(n)
        got = ctypes.c_ulong()
        if w.ReadFile(self._h, buf, n, ctypes.byref(got), None):
            return buf.raw[:got.value]
        return b""

    def write_line(self, s):
        data = (s + "\n").encode()
        n = ctypes.c_ulong()
        w.WriteFile(self._h, data, len(data), ctypes.byref(n), None)

    def close(self):
        try:
            w.EscapeCommFunction(self._h, CLRDTR)
            w.EscapeCommFunction(self._h, CLRRTS)
        finally:
            w.CloseHandle(self._h)


class Collector:
    def __init__(self, victim_port):
        self.v = DtrSafeSerial(victim_port)
        self.samples = []
        self.t0 = time.time()
        self._buf = b""

    def poll(self):
        self._buf += self.v.read(8192)
        while b"\n" in self._buf:
            line, self._buf = self._buf.split(b"\n", 1)
            line = line.strip().decode("utf-8", "ignore")
            if not line.startswith("CSV,"):
                continue
            p = line.split(",")
            if len(p) < 10:
                continue
            try:
                s = {
                    "t": time.time() - self.t0,
                    "victim_ms": int(p[1]), "up": int(p[2]), "ch": int(p[3]),
                    "rssi": int(p[4]), "loss": int(p[5]), "avg": int(p[6]),
                    "max": int(p[7]), "drop": int(p[8]), "reason": int(p[9]),
                }
            except ValueError:
                continue
            self.samples.append(s)

    def close(self):
        self.v.close()


def parse_ap(listing, ssid):
    pat = re.compile(r"^\s*(\d+)\s+(\d+)\s+(2\.4GHz|5GHz)\s+(-?\d+)\s+"
                     r"([0-9A-Fa-f:]{17})\s+" + re.escape(ssid) + r"\s*$")
    for line in listing.splitlines():
        m = pat.match(line)
        if m:
            return {"idx": int(m.group(1)), "ch": int(m.group(2)),
                    "band": m.group(3), "rssi": int(m.group(4)),
                    "bssid": m.group(5)}
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--victim-port", default="COM9")
    ap.add_argument("--dut-port", default="COM4")
    ap.add_argument("--ssid", default="JAMTEST")
    ap.add_argument("--attack", type=int, default=15, help="attack seconds")
    ap.add_argument("--pps", type=int, default=0,
                    help="optional TX rate cap for this run (0 = firmware default)")
    ap.add_argument("--replot", default=None,
                    help="replot an existing session dir from victim.csv/config.json")
    args = ap.parse_args()

    if args.replot:
        sdir = args.replot if os.path.isabs(args.replot) else os.path.join(BASE, args.replot)
        cfg = json.load(open(os.path.join(sdir, "config.json"), encoding="utf-8"))
        samples = []
        with open(os.path.join(sdir, "victim.csv"), encoding="utf-8") as f:
            for r in csv.DictReader(f):
                samples.append({k: (float(v) if k == "t" else int(v)) for k, v in r.items()})
        plot(samples, cfg["ap"], cfg["attack_start_s"], cfg["attack_end_s"],
             cfg["attack_s"], os.path.join(sdir, "effect.png"))
        print("replotted ->", os.path.join(sdir, "effect.png"), flush=True)
        return

    sess = time.strftime("viz-%Y%m%dT%H%M%S")
    sdir = os.path.join(OUT, sess)
    os.makedirs(sdir, exist_ok=True)

    c = Collector(args.victim_port)
    d = DtrSafeSerial(args.dut_port)
    d.read(8192)
    c.poll()
    time.sleep(0.5)

    def dut(cmd, wait=0.3):
        d.write_line(cmd)
        time.sleep(wait)
        return d.read(8192).decode("utf-8", "ignore")

    def pump(seconds, collect=True):
        end = time.time() + seconds
        while time.time() < end:
            if collect:
                c.poll()
            time.sleep(0.05)

    print("[1/5] baseline 5s ...", flush=True)
    pump(5)

    print("[2/5] DUT scan (25s) ...", flush=True)
    dut("scan", 0.2)
    scan_text = ""
    deadline = time.time() + 35
    while time.time() < deadline:
        c.poll()
        scan_text += d.read(8192).decode("utf-8", "ignore")
        if "APs" in scan_text or "no APs" in scan_text:
            break
        time.sleep(0.2)
    ls_text = dut("ls", 0.8)
    print(ls_text, flush=True)
    apinfo = parse_ap(ls_text, args.ssid)
    if not apinfo:
        ls_text += dut("ls", 0.8)
        print(ls_text, flush=True)
        apinfo = parse_ap(ls_text, args.ssid)
    if not apinfo:
        c.close(); d.close()
        raise SystemExit(f"SSID {args.ssid} not found in DUT scan")
    print("AP:", apinfo, flush=True)

    print("[3/5] arm DUT ...", flush=True)
    dut("band 24" if apinfo["band"] == "2.4GHz" else "band 5")
    dut(f"ch {apinfo['ch']}")
    dut(f"sel {apinfo['idx']}")
    dut("mode broadcast")
    dut("status", 0.5)

    print(f"[4/5] attack {args.attack}s @ {args.pps or 'default'} pps ...", flush=True)
    attack_start = time.time() - c.t0
    cmd = f"start {args.attack}" + (f" {args.pps}" if args.pps else "")
    dut(cmd, 0.5)
    attack_log = ""
    end = time.time() + args.attack + 2
    while time.time() < end:
        c.poll()
        attack_log += d.read(8192).decode("utf-8", "ignore")
        time.sleep(0.05)
    dut("stop", 0.5)
    attack_end = time.time() - c.t0
    print(attack_log[-800:], flush=True)

    print("[5/5] recovery 8s ...", flush=True)
    pump(8)
    c.close(); d.close()

    with open(os.path.join(sdir, "victim.csv"), "w", newline="", encoding="utf-8") as f:
        wr = csv.DictWriter(f, fieldnames=["t", "victim_ms", "up", "ch", "rssi",
                                           "loss", "avg", "max", "drop", "reason"])
        wr.writeheader()
        for s in c.samples:
            wr.writerow(s)
    with open(os.path.join(sdir, "config.json"), "w", encoding="utf-8") as f:
        json.dump({"ap": apinfo, "victim_port": args.victim_port,
                   "dut_port": args.dut_port, "attack_s": args.attack,
                   "pps": args.pps,
                   "attack_start_s": attack_start, "attack_end_s": attack_end,
                   "samples": len(c.samples)}, f, ensure_ascii=False, indent=2)

    plot(c.samples, apinfo, attack_start, attack_end, args.attack,
         os.path.join(sdir, "effect.png"))
    print("done ->", sdir, flush=True)


def plot(samples, apinfo, a0, a1, attack_s, dest):
    if not samples:
        raise SystemExit("no victim samples")
    # The victim's drop counter is cumulative since boot; show deltas for this run.
    base_drop = samples[0]["drop"]
    for s in samples:
        s["drop"] = max(0, s["drop"] - base_drop)
    import numpy as np
    t = np.array([s["t"] for s in samples])
    loss = np.array([s["loss"] for s in samples], dtype=float)
    avg = np.array([s["avg"] for s in samples], dtype=float)
    mx = np.array([s["max"] for s in samples], dtype=float)
    rssi = np.array([s["rssi"] for s in samples], dtype=float)
    up = np.array([s["up"] for s in samples], dtype=int)
    off = up == 0
    # Firmware freezes the sliding probe window while the link is down, so
    # `loss` is 0 during an outage. For a *link* view, an outage is 100% loss.
    eff = np.where(off, 100.0, loss)
    avg_m = np.where(off, np.nan, avg)
    mx_m = np.where(off, np.nan, mx)
    rssi_m = np.where(off | (rssi == 0), np.nan, rssi)
    a1 = a0 + attack_s  # exact attack window, not the stop-command latency

    drop_events, seen = [], 0
    for s in samples:
        if s["drop"] > seen:
            drop_events.append(s)
            seen = s["drop"]

    fig = plt.figure(figsize=(15, 8.5), dpi=110)
    gs = fig.add_gridspec(3, 1, height_ratios=[2.2, 1.8, 1.2], hspace=0.32)
    ax1 = fig.add_subplot(gs[0])
    ax2 = fig.add_subplot(gs[1], sharex=ax1)
    ax3 = fig.add_subplot(gs[2], sharex=ax1)
    fig.patch.set_facecolor("#0d1117")
    for a in (ax1, ax2, ax3):
        a.set_facecolor("#0d1117")
        a.tick_params(colors="#9aa4b2")
        for sp in a.spines.values():
            sp.set_color("#30363d")
        a.grid(color="#21262d", linewidth=0.7)
        a.axvspan(a0, a1, color="#ff4d4f", alpha=0.12, lw=0)

    ax1.fill_between(t, 0, eff, color="#ff4d4f", alpha=0.35, step="post")
    ax1.plot(t, eff, color="#ff4d4f", lw=2, drawstyle="steps-post",
             label="link loss % (offline = 100)")
    ax1.set_ylim(0, 112)
    ax1.set_ylabel("link loss %", color="#e6edf3")
    ax1.set_title(f"{apinfo['band']} ch{apinfo['ch']} - broadcast deauth on "
                  f"{apinfo['bssid']}", color="#e6edf3", fontsize=14, pad=22)
    ax1.text((a0 + a1) / 2, 104, f"DEAUTH {attack_s}s", color="#ff7875",
             ha="center", va="center", fontsize=12, fontweight="bold")
    ax1.legend(loc="upper left", facecolor="#161b22", edgecolor="#30363d",
               labelcolor="#e6edf3")

    # UP/DOWN step at the top of the loss panel
    up_y = np.where(up == 1, 6.0, 2.0)
    ax1.step(t, up_y, where="post", color="#3fb950", lw=2, alpha=0.9)
    ax1.fill_between(t, 0, 8, where=(up == 0), step="post",
                     color="#ff4d4f", alpha=0.55, lw=0)

    ax2.plot(t, avg_m, color="#58a6ff", lw=2.0, label="RTT avg ms")
    ax2.plot(t, mx_m, color="#d2a8ff", lw=1.3, alpha=0.9, label="RTT max ms")
    ax2.set_ylim(bottom=0)
    ax2.set_ylabel("RTT (ms)", color="#e6edf3")
    ax2.legend(loc="upper left", facecolor="#161b22", edgecolor="#30363d",
               labelcolor="#e6edf3")

    ax3.plot(t, rssi_m, color="#3fb950", lw=1.8, label="RSSI dBm")
    ax3.set_ylabel("RSSI (dBm)", color="#e6edf3")
    ax3.set_xlabel("host time (s)", color="#e6edf3")
    for s in drop_events:
        ax3.axvline(s["t"], color="#f0883e", lw=1.2, ls="--", alpha=0.9)
        ax3.text(s["t"], ax3.get_ylim()[1], f" drop {s['drop']}",
                 color="#f0883e", fontsize=9, va="top", rotation=90)
    ax3.legend(loc="lower left", facecolor="#161b22", edgecolor="#30363d",
               labelcolor="#e6edf3")

    offline_s = int(off.sum())
    off_pct = 100.0 * offline_s / len(samples)
    txt = (f"max link loss {eff.max():.0f}%   offline {offline_s}/{len(samples)}s "
           f"({off_pct:.0f}%)   drops {samples[-1]['drop']}   "
           f"max RTT {np.nanmax(mx_m):.0f} ms")
    fig.text(0.5, 0.02, txt, color="#e6edf3", ha="center", fontsize=11)
    fig.savefig(dest, facecolor=fig.get_facecolor(), bbox_inches="tight")
    plt.close(fig)


if __name__ == "__main__":
    main()

