# XIAO C5 Deauther — Round Display + AP Web Console

**English** | [简体中文](README.zh-CN.md)

**A Wi-Fi deauthentication (deauth) tool.** It scans every 2.4 GHz / 5 GHz
network around you, then keeps sending deauthentication frames at the ones
you pick - phones, laptops and IoT devices on those networks get forced
offline, and reconnect the moment you stop. Use it to test how your own
network and its clients behave under that kind of attack.

What it can do:

- **Scan** - every 2.4 GHz / 5 GHz network in range (up to 64), with SSID,
  channel, band and signal strength
- **Targeted jam** - select 1-16 networks; five frame types
  (broadcast / unicast / disassoc / authflood / mixed)
- **Jam all** - one command hits every scanned network
- **Whitelist / blacklist** - your own devices are never hit; blacklisted
  ones are always hit, NVS-persisted
- **Controlled output** - set a duration (or run until you stop it) and a
  frame-rate cap; live packet counter and pps readout
- **Three ways to control it** - web console on its own Wi-Fi hotspot
  (phone/PC), the onboard 240x240 round display (touch), or a USB serial CLI

<p align="center">
  <img src="screenshots/esp32c5-deauther-hero.png" width="320" alt="XIAO ESP32-C5 deauther: round display UI, jamming the target router while other devices stay online">
</p>

One radio, three jobs (hotspot, scanning, jamming), so the hotspot briefly
drops while scanning or attacking and comes back on its own. The full BLE
stack and the Flutter/Garmin apps are still in the repo, unchanged from
upstream - only the `transport_ble_init()` call was removed from `main.c`,
so Bluetooth simply never starts at runtime. The BLE path still works if
re-enabled - it is unchanged from upstream — Wi-Fi and BLE fight over the same
antenna and it wasn't stable, so the AP web console is the recommended
control path anyway - nothing to install, works on any phone or PC.

> **Documentation structure** is adapted from
> [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget)
> (English README + `README.zh-CN.md`, Notice → Features → Layout →
> Requirements → Getting started → Acknowledgements → License). Only the
> document structure/architecture ideas are borrowed; no GPL-3.0 source code
> is copied.

---

## Notice of modifications

This repository is a fork of
[x1watt/esp32-c5-deauth](https://github.com/x1watt/esp32-c5-deauth)
(Apache-2.0, Max Brito and contributors). The upstream itself is a rework of
[AnvilBrain/esp32-c5-dualband-deauther](https://github.com/AnvilBrain/esp32-c5-dualband-deauther)
(MIT), which introduced the ESP32-C5 5 GHz forged-source management-frame
technique and the one-byte `libnet80211.a` patch.

Changes in this fork:

- ESP-IDF **v6.1** support with a re-derived `libnet80211.a` patch.
- Native round-display UI (GC9A01 + CHSC6X): **ATTACK / AP LIST / SETTINGS /
  CONTROL** pages.
- AP web console: four-page responsive UI, WebSocket `/ws`, zh/en.
- **AP+STA** radio mode; 2.4 GHz SoftAP `XIAO-C5-CFG`, BLE stack kept but not started (`transport_ble_init()` not called).
- **TDM scan**: stop AP → dual-band scan → save to NVS → reboot → restore AP.
- Attack stop restores the SoftAP channel and AP service.
- Windows build/flash/serial tooling, host-side tests and documentation.

Current build at a glance:

| Item | Value |
|---|---|
| Radio mode | AP + STA |
| SoftAP | `XIAO-C5-CFG`, open, 2.4 GHz ch6 |
| Web | `http://192.168.4.1/` |
| Serial | USB-Serial-JTAG CLI |
| BLE | kept identical to upstream, disabled by default in this build. For control, just use the AP web console: no app to install |
| Scan | TDM + NVS + reboot (AP is offline for ~8–10 s) |
| Attack | AP service pauses; restored automatically on stop/timeout |

## Features

### On the board

- 2.4 GHz + 5 GHz AP scan, up to 64 APs; result persisted in NVS.
- Multi-AP selection (`sel`) and “nuke all” mode.
- Attack modes: `broadcast`, `unicast`, `disassoc`, `authflood`, `mixed`
  (CLI); the screen and web default to `broadcast`.
- Whitelist (hard veto) and blacklist (always hit), persisted in NVS.
- Round-display UI:
  - **ATTACK** — state, selected APs, pps, progress, START/STOP
  - **AP LIST** — scan, AP list, selection
  - **SETTINGS** — duration, low power, auto resume, clear all
  - **CONTROL** — serial / BLE / AP / screen switches + MAC
- Touch gestures and BOOT-button fallback; four pages with circular safe-area
  layout.

### On the web

Open `http://192.168.4.1/` after joining the SoftAP. Four tabs mirror the
round display:

| Tab | Functions |
|---|---|
| ATTACK | status, duration, START/STOP; “START” with no selection = nuke all |
| AP LIST | scan, AP list; `JAM` selects that AP and starts; `STOP` stops/clears |
| SETTINGS | low power, auto resume, clear all |
| CONTROL | serial/BLE/AP/screen switches, log, raw CLI |

The page talks to the same `cli_exec()` as the serial port, and polls a
machine-readable `state` JSON every 2 s.

### On the host (optional)

- `flutter/` — Android/Linux BLE controller (BLE must be enabled in firmware).
- `garmin/` — Garmin Fenix controller (Connect IQ SDK).
- Both are optional; the device is fully usable without a host.

## Architecture

```
Optional hosts: Flutter (BLE) / Garmin (Connect IQ)
        │ BLE / AP / serial
Transport: serial / AP (HTTP + WS + TCP) / BLE
        │ same cli_exec()
Control: CLI / round UI / channel switches
        │
Core: wifi_ctrl / attack / frames / targets / acl / sniffer
        │
Platform: GC9A01 / CHSC6X / canvas / fonts / io
```

Design rules:

- **Offline autonomy** — the device scans, selects, attacks and displays
  state without a PC.
- **Single-radio arbitration** — AP, STA scan and attack share one radio and
  must explicitly hand over/restore it.
- **One command bus** — screen, serial, web and BLE all call the same CLI;
  no per-transport business logic.
- **Single source of truth** — `attack` / `targets` / `ctl_mode` / `ui_model`
  hold state; `state` JSON is a snapshot.
- **Recoverable failure path** — scan results go to NVS; a reboot restores the
  AP list and a clean SoftAP.

Detailed note: [`docs/architecture.md`](docs/architecture.md) (Chinese version: [`architecture.zh.md`](docs/architecture.zh.md)).

## Repository layout

```
xiao-c5-deauther/
├── esp32-c5/                  ESP-IDF firmware
│   ├── main/                  CLI, scan, attack, ACL, round UI, web server
│   │   └── web/index.html     Four-tab web console (embedded)
│   ├── patched_libnet/        libnet80211 patched blobs
│   └── tools/                 serial tools, host tests
├── tools/                     build/flash/patch scripts
├── docs/                      architecture, UI manual, test plan, licenses
├── flutter/                   optional Android/Linux BLE controller
├── garmin/                    optional Garmin Connect IQ app
├── idf/                       local ESP-IDF reference/toolchain
├── inspirations/              upstream reference implementations (licenses kept)
├── refs/                      hardware/driver reference (GPL-3.0, not built)
├── screenshots/               demo/screenshot assets
├── LICENSE                    Apache-2.0
├── NOTICE                     third-party attribution
├── README.md                  this file (English)
└── README.zh-CN.md            Simplified Chinese
```

## Requirements

**Firmware**

- Seeed XIAO ESP32-C5 (ESP32-C5, Wi-Fi 6 dual-band + BLE 5).
- Seeed Round Display for XIAO (GC9A01 240×240 + CHSC6X touch); the firmware
  still works over serial/web without the display.
- ESP-IDF **v6.1** (tested) and a data-capable USB-C cable.
- No ESP Component Registry downloads (`managed_components/` is not used).

**Host (optional)**

- Python 3.10+ with `pyserial` for Windows serial tools.
- Flutter 3.x + Android SDK for `flutter/`.
- Garmin Connect IQ SDK for `garmin/`.

## Getting started

```powershell
# Build + flash COM4 (Windows)
powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1

# Build only / choose port / full bootloader+partition
powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1 -NoFlash
powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1 -Port COM7 -Full
```

Manual ESP-IDF build:

```bash
cd esp32-c5
idf.py set-target esp32c5
idf.py build
idf.py -p COM4 flash
```

The build script temporarily swaps in
`patched_libnet/libnet80211_v61.a`, builds/flashes, then restores the stock
ESP-IDF library.

### Connect and use

1. Power the board and wait for the round display.
2. Join Wi-Fi **`XIAO-C5-CFG`** (open).
3. Open **`http://192.168.4.1/`**.
4. Use ATTACK / AP LIST / SETTINGS / CONTROL.

### Serial

```powershell
python esp32-c5\tools\serial_console_win.py --port COM4
python esp32-c5\tools\serial_probe.py --port COM4 --cmd "help" --cmd "status" --wait 1.5
```

### Scan / attack behavior

- **Scan**: AP stops, dual-band scan runs, result is saved to NVS, the device
  reboots. The web/phone loses the AP for ~8–10 s; reconnect Wi-Fi and reopen
  the page. The AP list is restored automatically.
- **Attack**: AP service pauses; on stop/timeout the channel and AP service are
  restored. Reconnect Wi-Fi after the attack.

### Common CLI

```text
scan / ls / sel <idx> / mode <...> / start <sec> [pps] / stop / status / state
dur <sec> / lp on|off / auto on|off / clear all
nuke [sec] [pps] / rate [pps]
wifi on|off / ctl serial|ble|ap|screen on|off
wl / bl ...        # whitelist / blacklist
help
```

Also available (advanced, serial/console oriented):

```text
sniff <ap_idx> <sec>   # capture clients of one AP
dev scan [sec] / dev ls  # passive device sweep
t24 <idx> / t5 <idx> / sta <idx>  # legacy single-target slots
txpower <dBm>          # set/get max TX power
backlight on|off       # screen backlight
reset                  # soft-reboot the device
```

`state` example:

```json
{"run":0,"elapsed":0,"pkts":0,"pps":0,"mode":"broadcast","aps":11,"sel":0,
 "wifi":1,"ctl":13,"dur":30,"lp":0,"auto":0}
```

## Acknowledgements

This repository would not exist without the upstream projects below. See
[`NOTICE`](NOTICE) and [`docs/third-party.md`](docs/third-party.md) for
the full attribution and license texts (Chinese version: [`third-party.zh.md`](docs/third-party.zh.md)).

| Project | License | Relationship |
|---|---|---|
| [x1watt/esp32-c5-deauth](https://github.com/x1watt/esp32-c5-deauth) | Apache-2.0 | Direct fork source (Max Brito and contributors) |
| [AnvilBrain/esp32-c5-dualband-deauther](https://github.com/AnvilBrain/esp32-c5-dualband-deauther) | MIT + Ethical-Use restriction | Technical upstream; 5 GHz management-frame patch |
| [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget) | GPL-3.0 | Hardware/architecture/documentation reference only; no source copied |
| [ESP-IDF](https://github.com/espressif/esp-idf) | Apache-2.0 | Build framework, Wi-Fi/BLE/lwIP components |
| [Spleen](https://github.com/fcambus/spleen) | BSD-2-Clause | Round-display ASCII font |
| [Flutter](https://flutter.dev) + pub packages | their own licenses | Optional BLE host app |
| Garmin Connect IQ SDK | proprietary | Optional watch app; not bundled |

## License

This repository is released under the **Apache License 2.0**. See
[`LICENSE`](LICENSE) and [`NOTICE`](NOTICE). Third-party components remain
under their own licenses; when redistributing binaries, ship `NOTICE` (or
equivalent release notes) so the Spleen/upstream notices are preserved.

## Safety

This is a Wi-Fi security-testing tool, not a general-purpose jammer.

- Test only networks you own or have written permission to test.
- Do not use it for denial of service, bypassing paid Wi-Fi, or harassing
  others.
- The SoftAP is open; be aware of other devices on the same subnet.
- You are responsible for complying with local laws.
