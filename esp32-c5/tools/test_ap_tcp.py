#!/usr/bin/env python3
"""WiFi AP (TCP 2323) CLI 回归测试。

前置：
  1. 设备停止干扰；
  2. 串口 `ctl ap on`（或 ROOT → CONTROL → WIFI AP ON）；
  3. PC 连接开放热点 `XIAO-C5-CFG`（默认网关 192.168.4.1）。

用法：python tools/test_ap_tcp.py [--host 192.168.4.1] [--port 2323]
"""
import argparse
import socket
import sys
import time


def recv_until(sock, needle, timeout):
    buf = b""
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            chunk = sock.recv(1024)
        except socket.timeout:
            break
        if not chunk:
            break
        buf += chunk
        if needle.encode() in buf:
            return True, buf.decode(errors="ignore")
    return False, buf.decode(errors="ignore")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="192.168.4.1")
    ap.add_argument("--port", type=int, default=2323)
    args = ap.parse_args()

    try:
        sock = socket.create_connection((args.host, args.port), timeout=5)
    except OSError as exc:
        print(f"FAIL connect {args.host}:{args.port}: {exc}")
        print("提示：确认已执行 ctl ap on，且 PC 已连上 XIAO-C5-CFG")
        sys.exit(2)
    sock.settimeout(0.2)
    time.sleep(1.0)
    recv_until(sock, "", 0.5)   # 清掉欢迎输出

    fails = 0
    for cmd, needle in [("status", "wifi"), ("ctl", "mask="), ("txpower", "dBm")]:
        sock.sendall((cmd + "\n").encode())
        ok, text = recv_until(sock, needle, 4)
        print(("PASS " if ok else "FAIL ") + f"{cmd!r} -> contains {needle!r}")
        if not ok:
            fails += 1
            print(text[-400:])
    sock.close()
    print(f"\n{3 - fails}/3 passed")
    sys.exit(0 if fails == 0 else 1)


if __name__ == "__main__":
    main()