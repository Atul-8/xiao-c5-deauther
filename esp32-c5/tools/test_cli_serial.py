#!/usr/bin/env python3
"""串口 CLI 回归测试（COM56 / 115200）。

覆盖：基础命令、控制通道互锁（ctl）、TX 功率、背光、低功耗。
用法：
  python tools/test_cli_serial.py --port COM56 [--scan]
"""
import argparse
import sys
import time

import serial


def read_until(ser, needle, timeout):
    buf = b""
    t0 = time.time()
    while time.time() - t0 < timeout:
        chunk = ser.read(256)
        if chunk:
            buf += chunk
            if needle.encode() in buf:
                return True, buf.decode(errors="ignore")
        else:
            time.sleep(0.02)
    return False, buf.decode(errors="ignore")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default="COM56")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--scan", action="store_true", help="额外跑一次双频扫描（约 25s）")
    args = ap.parse_args()

    ser = serial.Serial(args.port, args.baud, timeout=0.05)
    try:
        ser.dtr = False
        ser.rts = False
    except Exception:
        pass
    time.sleep(3.0)          # 等设备启动
    ser.reset_input_buffer()

    cases = [
        ("help", "scan", 3),
        ("status", "filter:", 3),
        ("txpower", "dBm", 3),
        ("backlight", "backlight:", 3),
        ("lp off", "lp: off", 3),
        ("ctl", "mask=", 3),
        ("ctl screen off", "screen=0", 3),
        ("ctl serial off", "refused", 3),      # 互锁：不能两个本地通道都关
        ("ctl screen on", "screen=1", 3),
        ("ctl serial on", "serial=1", 3),
        ("mode broadcast", "mode", 3),
        ("mode mixed", "mode", 3),
        ("stop", "attack:", 4),
    ]
    if args.scan:
        cases.insert(1, ("scan", "scan:", 30))

    fails = 0
    for cmd, needle, timeout in cases:
        if cmd == "@wait":
            ok, text = read_until(ser, needle, timeout)
            print(("PASS " if ok else "FAIL ") + f"(wait) -> contains {needle!r}")
            if not ok:
                fails += 1
                print(text[-400:])
            continue
        ser.write((cmd + "\n").encode())
        ok, text = read_until(ser, needle, timeout)
        print(("PASS " if ok else "FAIL ") + f"{cmd!r} -> contains {needle!r}")
        if not ok:
            fails += 1
            print(text[-400:])
        time.sleep(0.1)

    ser.close()
    print(f"\n{len(cases) - fails}/{len(cases)} passed")
    sys.exit(0 if fails == 0 else 1)


if __name__ == "__main__":
    main()