# Third-Party Code, Dependencies and Licenses

This file lists the third-party projects used or referenced by the
`xiao-c5-deauther` repository, with their licenses and attribution.
**The upstream LICENSE files are authoritative**; if this file conflicts
with them, the upstream text wins.

This repository as a whole: **Apache License 2.0**, see the root
[`LICENSE`](../LICENSE) and [`NOTICE`](../NOTICE).

Chinese version: [`third-party.zh.md`](third-party.zh.md).

---

## 1. Direct / technical upstream

| Project | Author | License | Relationship |
|---|---|---|---|
| [x1watt/esp32-c5-deauth](https://github.com/x1watt/esp32-c5-deauth) | Max Brito and contributors | **Apache-2.0** | Direct fork source; upstream `LICENSE`/`NOTICE` kept |
| [AnvilBrain/esp32-c5-dualband-deauther](https://github.com/AnvilBrain/esp32-c5-dualband-deauther) | AnvilBrain | **MIT + Ethical-Use additional restriction** | Technical upstream; ESP32-C5 5 GHz forged-source management-frame / `libnet80211.a` patch idea and original implementation |
| [Atul-8/esp32c5-rf-gadget](https://github.com/Atul-8/esp32c5-rf-gadget) | Atul | **GPL-3.0** | Pinout / hardware notes and documentation-structure reference only; **no source copied** |

MIT allows use, modification and redistribution as long as the copyright
notice and license text are preserved. The AnvilBrain license adds one
condition: the software may only be used for legitimate, educational and
authorized-testing purposes — never for disrupting networks without the
owner's permission. The full text is kept verbatim in
`inspirations/.../LICENSE` and `NOTICE`.

> If `refs/rf-gadget/` contains GPL-3.0 sources, they are hardware reference
> only, are not linked into the firmware build, and their `LICENSE` must be
> kept when redistributing the repository.

## 2. Firmware dependencies

| Dependency | License | Notes |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) v6.1 | **Apache-2.0** | Build system, Wi-Fi, TCP/IP, HTTP server |
| lwIP (bundled with IDF) | **BSD-3-Clause** | TCP/IP stack, licensed per its component files |
| NimBLE (bundled with IDF) | **Apache-2.0** | BLE stack; compiled in but not started in this build |
| `libnet80211.a` (ESP32-C5 Wi-Fi prebuilt library) | **Apache-2.0** (`components/esp_wifi/lib/LICENSE` in ESP-IDF) | This repository stores a 1-byte patched copy; see `esp32-c5/patched_libnet/README.md` for the modification notice and redistribution terms |
| [esptool](https://github.com/espressif/esptool) | **GPL-2.0** | Flashing tool, used unmodified from the IDF environment |
| [pyserial](https://github.com/pyserial/pyserial) | **BSD-3-Clause** | Windows serial scripts |

> The firmware build downloads nothing from the ESP Component Registry; the
> GC9A01/CHSC6X display and touch drivers are original ESP-IDF code in this
> repository — no LVGL, no Arduino.

## 3. Round-display font

| Project | License | Usage |
|---|---|---|
| [Spleen](https://github.com/fcambus/spleen) | **BSD-2-Clause** | 6×12 / 8×16 / 12×24 / 16×32 ASCII subset, generated into `gfx_fonts.c` by `tools/gen_font_spleen.py` |

The full Spleen license text is preserved verbatim in the root
[`NOTICE`](../NOTICE). When distributing binaries, repeat the same copyright
and license notice in the accompanying documentation or release notes.

## 4. Optional host apps

### Flutter (`flutter/`)

| Dependency | Notes |
|---|---|
| [Flutter](https://flutter.dev) | UI framework, BSD-3-Clause |
| [flutter_blue_plus](https://pub.dev/packages/flutter_blue_plus) | BLE communication; see its pub.dev license |
| [provider](https://pub.dev/packages/provider) | State management; see its pub.dev license |
| [permission_handler](https://pub.dev/packages/permission_handler) | Android permissions; see its pub.dev license |
| [cupertino_icons](https://pub.dev/packages/cupertino_icons) | Icons; see its pub.dev license |

Flutter dependencies are fetched by `pub` at build time and are **not
vendored** in this repository. If you distribute an APK, list the packages in
an about/acknowledgements screen.

### Garmin (`garmin/`)

- Built with the **Garmin Connect IQ SDK**; the SDK is proprietary Garmin
  software and must be installed locally by the user under Garmin's terms.
- This repository only contains application source files (`DeautherApp`, …),
  not the SDK.

## 5. Tooling and test dependencies (optional)

| Tool | Purpose | License |
|---|---|---|
| Python `matplotlib` | `tools/jam_effect_viz.py` visualisation | per its upstream LICENSE |
| Python `Pillow` | image scripts (if used) | HPND/PIL license |
| `pytest` (if used) | unit tests | MIT |

These never ship inside the firmware; they are development-only.

## 6. Attribution / release checklist

Before publishing sources or firmware binaries:

- [ ] Keep the root `LICENSE` (Apache-2.0)
- [ ] Keep the root `NOTICE` (upstream, Spleen, third-party attribution)
- [ ] Keep `inspirations/.../LICENSE` (MIT + Ethical-Use restriction, verbatim)
- [ ] Keep the Apache-2.0 license and modification notice with any patched
      `libnet80211` copy (`patched_libnet/README.md`)
- [ ] Attach `NOTICE` (or equivalent release notes) to binary releases so the
      Spleen/upstream notices survive
- [ ] List the pub packages in the Flutter app's about screen when shipping an
      APK
- [ ] Do not commit Garmin SDK files
- [ ] Do not link GPL-3.0 code (`refs/`) into the Apache-2.0 firmware

## 7. Safety and compliance

This repository is a Wi-Fi security-testing tool, **not a general-purpose
jammer**. Obtain explicit permission from the network owner before sending
deauth/disassoc frames; do not use it for denial of service, bypassing paid
networks, or harassing others. The user is responsible for compliance with
local law.
