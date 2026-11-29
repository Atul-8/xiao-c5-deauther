#!/usr/bin/env python3
"""BLE NUS CLI 回归测试（需要 bleak：pip install bleak）。

设备名：ESP32C5-Deauther
NUS 服务 / RX / TX：
  6e400001-b5a3-f393-e0a9-e50e24dcca9e  (service)
  6e400002-b5a3-f393-e0a9-e50e24dcca9e  (RX, write)
  6e400003-b5a3-f393-e0a9-e50e24dcca9e  (TX, notify)

用法：python tools/test_ble_cli.py [--name ESP32C5-Deauther] [--timeout 20]
前置：ROOT → CONTROL → BLE ON（且未干扰）。
"""
import argparse
import asyncio
import sys

try:
    from bleak import BleakClient, BleakScanner
except ImportError:
    print("缺少 bleak：pip install bleak")
    sys.exit(2)

SVC = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"


async def run(name, timeout):
    print(f"scanning for {name} ...")
    dev = await BleakScanner.find_device_by_name(name, timeout=timeout)
    if dev is None:
        print("FAIL device not found (BLE 通道是否打开？设备是否在广播？)")
        return 1

    lines = []

    def on_notify(_char, data: bytearray):
        lines.append(data.decode(errors="ignore"))

    fails = 0
    async with BleakClient(dev) as client:
        await client.start_notify(TX, on_notify)
        await asyncio.sleep(1.0)
        for cmd, needle in [("status", "filter:"), ("ctl", "mask=")]:
            lines.clear()
            await client.write_gatt_char(RX, (cmd + "\n").encode(), response=True)
            ok = False
            t0 = asyncio.get_event_loop().time()
            while asyncio.get_event_loop().time() - t0 < 4:
                if needle in "".join(lines):
                    ok = True
                    break
                await asyncio.sleep(0.1)
            print(("PASS " if ok else "FAIL ") + f"{cmd!r} -> contains {needle!r}")
            if not ok:
                fails += 1
                print("".join(lines)[-400:])
        await client.stop_notify(TX)
    print(f"\n{2 - fails}/2 passed")
    return 0 if fails == 0 else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--name", default="ESP32C5-Deauther")
    ap.add_argument("--timeout", type=float, default=20)
    args = ap.parse_args()
    sys.exit(asyncio.run(run(args.name, args.timeout)))


if __name__ == "__main__":
    main()