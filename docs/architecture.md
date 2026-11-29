# Architecture

> Organisation inspired by
> [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget):
> **offline-autonomous device + optional host + layered modules**. Only the
> architectural ideas and document structure are borrowed; no GPL-3.0 source
> code is copied.

Chinese version: [`architecture.zh.md`](architecture.zh.md).

## 1. Design principles

1. **Offline autonomy** — the device scans, selects targets, jams and shows
   status with no PC attached; web / Flutter / Garmin are optional control
   surfaces.
2. **One radio, one state machine** — AP, STA scan and attack share a single
   radio; hand-over is explicit, no module starts/stops Wi-Fi on its own.
3. **Control decoupled from transport** — round display, serial, WebSocket and
   BLE all call the same CLI; business logic lives in one place.
4. **Single source of truth** — `attack` / `targets` / `ctl_mode` / `ui_model`
   hold the state; the `state` JSON is its machine-readable snapshot.
5. **Platform code separated from logic** — display/touch drivers, radio
   control, attack scheduling and the command layer live in separate files.
6. **Recoverable failure paths** — scan results are persisted before the radio
   is given up, so a reboot always restores a usable AP.

## 2. Layers and modules

```
┌─────────────────────────────────────────────────────────────┐
│ Optional hosts: flutter/ (BLE)   garmin/ (Connect IQ)       │
└───────────────────────────┬─────────────────────────────────┘
                            │ BLE / AP / serial
┌───────────────────────────▼─────────────────────────────────┐
│ Transport (transport_*)                                     │
│   transport_serial  USB-Serial-JTAG CLI                     │
│   transport_ap      HTTP :80 + WebSocket /ws + TCP 2323     │
│   transport_ble     NimBLE NUS (not started in this build)  │
└───────────────────────────┬─────────────────────────────────┘
                            │ byte stream → cli_exec()
┌───────────────────────────▼─────────────────────────────────┐
│ Control (cli.c / ctl_mode.c / ui*.c)                        │
│   command parsing, state JSON, round-display pages          │
└───────────────────────────┬─────────────────────────────────┘
                            │ core APIs / targets
┌───────────────────────────▼─────────────────────────────────┐
│ Core                                                        │
│   wifi_ctrl.c  APSTA / scan / channel / TX power / radio    │
│   attack.c     deauth scheduling, modes, rate cap, restore  │
│   frames.c     802.11 management frames + esp_wifi_80211_tx │
│   targets.c    AP/STA lists, selection, NVS restore         │
│   acl.c        whitelist / blacklist (NVS)                  │
│   sniffer.c    promiscuous STA discovery                    │
└───────────────────────────┬─────────────────────────────────┘
                            │
┌───────────────────────────▼─────────────────────────────────┐
│ Platform / drivers                                          │
│   gfx_display  GC9A01 SPI band rendering + backlight        │
│   gfx_touch    CHSC6X / CST816S                             │
│   gfx_canvas   clipping, text, circular safe area           │
│   gfx_fonts    Spleen ASCII fonts                           │
│   io.c         sink broadcast (serial / AP / BLE / log)     │
└─────────────────────────────────────────────────────────────┘
```

## 3. Directory mapping

| Directory | Role | Notes |
|---|---|---|
| `esp32-c5/main/` | firmware body | platform drivers + core + control + transport |
| `esp32-c5/main/web/` | web front end | four-tab console, embedded at build time |
| `esp32-c5/patched_libnet/` | platform patch | 1-byte ESP32-C5 Wi-Fi blob patch |
| `esp32-c5/test/` | tests | host-side tests / visualisation output |
| `tools/` | build tooling | Windows build/flash/patch scripts |
| `docs/` | documentation | architecture, UI manual, test plan, licenses |
| `flutter/` | optional host | Android/Linux BLE controller |
| `garmin/` | optional host | Fenix watch controller |
| `idf/` | toolchain reference | local ESP-IDF |
| `refs/`, `inspirations/` | reference | licenses kept; not part of the build |

## 4. Single-radio arbitration (the important part)

```
IDLE (APSTA, AP on 2.4 GHz ch6)
  │
  ├─ scan ──► AP service stop ──► WiFi STA-only ──► dual-band scan
  │                               └─ result → NVS → reboot
  │                                                   │
  │                                                   ▼
  │                                        AP restored at boot
  │
  └─ attack ─► radio-level SoftAP pause ─► target channel ─► deauth loop
                               └─ stop / timeout → ch6 + AP service back
```

- **Scan**: the AP must hand over the radio. On the C5 an APSTA scan can leave
  the AP TCP path wedged, so the result is stored in NVS and the device
  reboots into a clean AP.
- **Attack**: the AP service is paused and the radio hops to each target
  channel; when the attack stops, ch6 and the AP service come back.
- Web/phone disconnection during scan or attack is **by design** — the page
  warns the user before it happens.

## 5. State and command bus

- Every control surface (round display / serial / web / BLE) calls
  `cli_exec()`; business state lives in the core modules.
- `state` prints a JSON snapshot that web/BLE/hosts poll for synchronisation:

```json
{"run":0,"elapsed":0,"pkts":0,"pps":0,"mode":"broadcast",
 "aps":11,"sel":0,"wifi":1,"ctl":13,"dur":30,"lp":0,"auto":0}
```

- The round display's `ui_model` is refreshed from `attack_stats` / `targets`
  / `ctl_mask` on every tick — there is no second, screen-private state.

## 6. Testing and verifiability

- Host-side tests / visualisation: `esp32-c5/test/host/`, `docs/test-plan.md`
- Build scripts: `tools/build_flash.ps1` (Windows)
- End-to-end verification: serial `status` / `state`, AP WebSocket
  `state` / `ls`, phone HTTP
- Every capability/limitation documented in
  [`project-capabilities.zh.md`](project-capabilities.zh.md) maps to a
  reproducible command.

## 7. Relationship to the reference repository

- The reference repo is an **SDR spectrum-survey gadget** (GPL-3.0); this
  repository is a **Wi-Fi deauth tester** — different function. What is
  borrowed is the "autonomous device + optional host + layered components +
  docs/tests" organisation.
- No code was copied; `refs/rf-gadget/` is kept as hardware/architecture
  reference with its GPL-3.0 LICENSE.
- This repository is Apache-2.0; third-party attribution lives in `NOTICE`
  and [`third-party.md`](third-party.md).
