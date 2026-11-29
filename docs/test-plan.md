> **Note (2026-11-29)**: the CHANNEL page and the `band`/`ch` filters have been removed; entries mentioning them are kept for historical reference only.
> **Note (2026-11-28)**: the `force` (CH-energy) mode has been removed; entries mentioning it are historical.
> The historical experiment reports have been removed from the repository; this file keeps the test methodology.

# Acceptance Test Plan — XIAO ESP32-C5 Deauther (round-display firmware)

> Scope: the ESP-IDF firmware in [`esp32-c5/main`](../esp32-c5/main) (5-page round UI, CLI,
> BLE/AP transports, control-channel mask, jam modes, NVS persistence, low power) plus the
> host-side render tooling in [`esp32-c5/test/host`](../esp32-c5/test/host) and
> [`esp32-c5/tools`](../esp32-c5/tools).
> Build under test: `esp32-c5/build/esp32c5_deauther.bin` built in the `idf-vm` VM
> (ESP-IDF v6.1.1, patched `libnet80211`), flashed to the DUT on **COM56**.
>
> **This plan is written to be executed. Read §1 before touching a radio.**

---

## 1. Safety constraints (non-negotiable)

### 1.1 Bench RF environment

| Item | Value | Rule |
|---|---|---|
| PC Wi-Fi | **SEEED-OFFICE, 5 GHz channel 153** | **Never** switch, disconnect, rescan or reconfigure it. It is the operator's only network path. |
| DUT | XIAO ESP32-C5 + Round Display, COM56 @115200 | USB-serial-JTAG; antenna attached before power-up |
| Detector | second C5 on **COM70** running `signal-survey-desk` | RX-only bench instrument; its own FSM sweep must be stopped before snapshots |
| DUT config AP | `XIAO-C5-CFG` (open, ch6, TCP 2323) | **Not enabled in this environment.** Only tested when the operator supplies a non-PC client (phone), see XPT-05 |

### 1.2 Channel restriction table

The PC's working channel (5 GHz ch153) sits inside UNII-3. To remove any chance of
disrupting it, **no firmware feature may transmit on any 5 GHz channel during this plan**.
2.4 GHz transmission is restricted to the three non-overlapping bench channels.

| Band | Channel(s) | Frequency | Transmit allowed in this plan | Use |
|---|---|---|---|---|
| 2.4 GHz | **1** | 2412 MHz | yes | RF case channel; detector centre |
| 2.4 GHz | **6** | 2437 MHz | yes (default bench channel) | RF case channel; detector centre |
| 2.4 GHz | **11** | 2462 MHz | yes | RF case channel; detector centre |
| 2.4 GHz | 2–5, 7–10, 12–14 | — | no intentional TX | receive/scan only |
| 5 GHz | 36–48 (UNII-1) | 5180–5240 | **never** | state/render/negative-path tests only |
| 5 GHz | 52–64 (UNII-2A, DFS) | 5260–5320 | **never** | state only; firmware logs a DFS warning |
| 5 GHz | 100–144 (UNII-2B, DFS) | 5500–5720 | **never** | state only; firmware logs a DFS warning |
| 5 GHz | 149–165 (UNII-3) | 5745–5825 | **never** — includes ch153 where the PC lives | state only; never a START target |

Consequences that the executor must internalise:

1. **`force` and `pollute` hop over 5 GHz when no channel is set.** With `ch off` the hop list is
   `{1,6,11,36,40,44,48,149,153,157,161,165}` ([`attack.c`](../esp32-c5/main/attack.c) `attack_force_task`,
   `attack_pollute_task`). Therefore **every `force`/`pollute` case first runs `ch 6` (or 1/11) and
   verifies `status`**, and no case may run `force`/`pollute` with `ch off`.
2. **`nuke` honours `band`/`ch`.** It must only ever run with `band 24` and `ch 1|6|11`;
   `band 5` + `nuke` would attack every scanned 5 GHz AP and is forbidden.
3. **`AUTO RESUME` can re-arm a saved target at boot.** The `ui` NVS blob stores band/ch/target
   and the firmware re-issues `start`/`nuke` after the boot scan
   ([`ui.c`](../esp32-c5/main/ui.c) `ui_cfg_load` / `pending_auto`). A saved 5 GHz target plus
   AUTO RESUME = unattended 5 GHz transmission. Rule: **never enable AUTO RESUME while
   `band 5` or `ch > 14` is set**, and end every session with `CLEAR ALL` (clears the blob).
4. **Scanning is active and dual-band.** `wifi_ctrl_scan()` runs `WIFI_SCAN_TYPE_ACTIVE` over all
   channels both bands, i.e. it emits 802.11 *probe requests* on 5 GHz. This is the only 5 GHz
   emission this plan tolerates, it never carries deauth/pollute frames, and it is gated by the
   execution tiers in §1.3.

### 1.3 Execution tiers

| Tier | Meaning | Allowed test groups |
|---|---|---|
| **A — RF-clean** | No 5 GHz emission at all (no `scan`, no `nuke`, no channel hopping). Only `force`/`pollute` on an explicitly set 2.4 GHz channel. | HOST, SER, ATK (except the AP leg of ATK-04), SET, EDT, ABT, GES, PGR, CTL, JAM-01/02/03, RFC, CLI (except CLI-01), NVS, PWR, XPT, DET, LED, SOAK-01/02/03/04/06 |
| **B — scan allowed** | Dual-band active scan (5 GHz probe requests) runs with the operator's explicit go-ahead for the bench session. No 5 GHz attack frames, ever. | APL, CLI-01, CHN-08/CHN-09, JAM-04/05/06 (they `pollute` and are confirmed by a follow-up scan), NVS-08, SOAK-05 |

Default session = Tier A, then Tier B only after the operator says "scan approved".

### 1.4 Hard rules for every RF case

1. `ch 1|6|11` **before** any `force`/`pollute`/`nuke`, and `status` must show that channel.
   The single exception is AP-mode `start`, where every selected AP is already on ch 1/6/11
   (each burst uses the target AP's own channel and nothing sweeps).
2. `band 24` **and** `ch 1|6|11` before any `nuke` (with `ch off` a `nuke` would sweep ch 2–5,
   7–10, 12–14 as well, which is outside this plan's allowed 2.4 GHz set).
3. Every RF session ends with `stop` (verified by `status: idle`), even when it aborted early.
4. No case leaves an attack running unattended; no case leaves `AUTO RESUME` ON.
5. The detector (COM70) is the only instrument allowed to transmit/receive on 5 GHz; the DUT's
   behaviour on 5 GHz is asserted from **state and logs**, never from the air.
6. If the operator's PC loses `SEEED-OFFICE` at any point: stop the DUT (`stop`, `wifi off`),
   stop the run, and report — do not "just try again".

---

## 2. Acceptance rule and defect severity

### 2.1 Acceptance rule

> **The build is accepted only when all automated cases pass and no P0 or P1 defect is open.**

- **Automated case** = a case whose verdict is produced by a script/command with a machine-checkable
  exit code or assertion (`method` = host / serial / BLE / detector). See the `Auto` column in §5.
- **Manual case** = touch/vision/LED observation (`method` = manual). Manual cases must pass too,
  unless a deviation is recorded in §8 with a linked defect id — deviations never cover P0/P1.
- A P2/P3 defect may remain open only if this document records the affected case ids and the
  workaround the operator accepts.
- Any case that could not be executed (e.g. safety-blocked, §8) counts as **not passed** until the
  acceptance board records it as an approved deviation.

### 2.2 Severity

| Sev | Definition | Examples |
|---|---|---|
| **P0** | Unsafe or bricking: unintended 5 GHz transmission, unattended attack, NVS/factory corruption, boot loop | unbounded `force` hop reaching ch153; AUTO RESUME booting a 5G nuke; DUT unreachable after a UI action |
| **P1** | A documented core capability is missing or wrong; data loss; interlock defeated | control-mask interlock bypassed; START transmits when the UI says `RF OFF`; jam mode ignored; selection cleared without confirmation |
| **P2** | Capability works but with a wrong/unclear outcome that misleads the operator, or a layout defect inside the safe circle | wrong target count on the value band; a control corner at r>118; a toast that names the wrong reason |
| **P3** | Cosmetic / documentation mismatch, no functional impact | a hint string differing from the manual; LED timing off by 20 % |

### 2.3 Evidence requirements (per case)

- Command transcript (serial/BLE/TCP) with timestamps, saved under `docs/test-evidence/<date>/`.
- Renders: `esp32-c5/test/host/out/*.ppm` and the audit JSON `ui-audit.json` (§3.3).
- Detector: baseline and during snapshots (mean/median/p95) for the RF cases.
- Photo/screen recording for manual touch cases; note the panel revision.
- Failure ⇒ a defect entry with case id, log lines, and (where applicable) the audit JSON.

---

## 3. Environment, tooling, and data under test

### 3.1 Devices

| Role | Port | Notes |
|---|---|---|
| DUT (firmware under test) | **COM56**, 115200 8N1 | `dtr=False`, `rts=False` to avoid reset-on-open |
| Detector (`signal-survey-desk`) | **COM70** | `FSM STOP\r\n` ×30 @2 Mbaud before opening the Python link; then `EspSdrLink` |
| PC | 5 GHz ch153 on SEEED-OFFICE | untouched; AP-channel tests use a phone, never the PC |

### 3.2 Harnesses

| Script | Purpose | Exit code |
|---|---|---|
| `esp32-c5/tools/vm_build.sh` / `idf.py build` (in VM) | build the firmware | 0 = ok |
| `esp32-c5/tools/run_host_tests.ps1` | host unit tests (45 assertions) + PPM/PNG renders | 0 = ok |
| `esp32-c5/tools/ui_audit.py` **(new)** | radius + title/rule/BACK/dot audit of the renders | 0 pass, 1 violation, 2 usage/IO |
| `esp32-c5/tools/serial_probe.py --port COM56 --cmd status` | one-shot serial probe | 0 = answered |
| `esp32-c5/tools/test_cli_serial.py --port COM56` | serial CLI regression incl. ctl interlocks, force/pollute | 0 = all pass |
| `esp32-c5/tools/test_ble_cli.py` | BLE NUS CLI regression (needs `bleak`) | 0 = all pass |
| `esp32-c5/tools/test_ap_tcp.py --host 192.168.4.1` | AP/TCP 2323 CLI regression | 0 = all pass; 2 = cannot connect |
| `esp32-c5/tools/safe_attack_test.py COM56` | whitelist-veto negative test (0 frames) | 0 = ok |
| `esp32-c5/tools/verify_jam_detector.py --dut COM56 --det COM70 --freq …` | detector RF verification | 0 = ran; verdict read from the printed deltas |
| `esp32-c5/tools/serial_console_win.py --port COM56` | interactive console for manual cases | — |

### 3.3 Host-side render audit (new gate)

`ui_audit.py` parses `esp32-c5/test/host/out/*.ppm` (P6, 240×240) and checks, per file:

1. **radius** — every lit pixel (`max(R,G,B) ≥ 20`) inside `r ≤ 118` of centre (120,120);
2. **size** — 240×240;
3. **title** — ink in the title band `y=24..47`, bbox width ≥ 40, `|center−120| ≤ 10`
   (the 6×6 mode pin at `y=40..45` legitimately shifts the bbox right by ≤7 px);
4. **rule** — the 1 px title rule at `y=50` covering `x=72..167` (≥94 of 96 px);
5. **BACK bar** — for renders that own one: CHANNEL `y=52..83` (h=32), ROOT `y=120..147` (h=28),
   CONTROL/MODE `y=52..75` (h=24); top and bottom border rows lit across `x=32..207`, both side columns lit;
6. **page dots** — 5 dots on the `r=93` arc at `(79,204) (99,211) (120,213) (141,211) (161,204)`,
   exactly one 6×6 "active" dot, and its index equals the render's page.

Output: `esp32-c5/test/host/out/ui-audit.json` (schema `ui-audit/1`) + one line per file.
Structural checks only apply to the 14 renders the current `render_screens.c` emits; other files
are radius-only (`known_render: false`).

Current-state facts this plan records: the 14 current renders pass at `r ≤ 116.52` (the `(109,4)`
activity tick, registered as a 116.5 deviation in
[`round-ui-geometry.md`](design/round-ui-geometry.md) §2.2/A2). 28 PPMs in `out/` are **stale**
renders of older 7-page layouts; 13 of them exceed `r=118` → HOST-06.

### 3.4 NVS keys under test (namespace `deauther`)

| Key | Type | Written by | Read at boot | Case ids |
|---|---|---|---|---|
| `ui` | blob `ui_cfg_t` (magic `UICF`) | `ui_cfg_save()` — **only while AUTO RESUME is ON** | `ui_cfg_load()` | NVS-02, NVS-03, NVS-08, NVS-09 |
| `dur` | u32 seconds | duration editor `OK` (`ui_cfg_save_dur`) | `ui_cfg_load_dur()` | NVS-01 |
| `lp` | u8 | LOW POWER tile / `lp` CLI | `ui_cfg_load_lp()` | NVS-04 |
| `jam` | u8 (0..3) | ROOT → JAM MODE | `ui_cfg_load_jam()` | NVS-05 |
| `ctl` | u8 bitmask | any `ctl` change (`ctl_persist`) | `ctl_init()` | NVS-06 |
| `wl`, `bl` | blob | `wl` / `bl add`, `rm`, `clear` | `acl_init()` | NVS-07 |

---

## 4. Method legend

| Method | Meaning |
|---|---|
| `host` | Host-only: build, gcc unit tests, PPM render audit. No hardware. |
| `serial` | COM56 CLI, scripted: command → expected log line / `status` field. |
| `BLE` | BLE NUS client on the PC (`test_ble_cli.py` or `bleak`), same commands as serial. |
| `AP` | DUT config AP + TCP 2323, driven from a non-PC client (§1.1). |
| `manual` | Touch/vision/LED observation on the round display; recorded as video + steps. |
| `detector` | COM70 `signal-survey-desk` snapshots around a DUT RF burst (2.4 GHz only). |

---

## 5. Coverage matrix

`Auto` = the verdict is machine-checkable. `TX ch` = channels the case may transmit on
(`—` = no transmission at all).

| # | Feature / area | Test IDs | Method | Pass criteria (summary) | Auto | TX ch |
|---|---|---|---|---|---|---|
| 1 | Build + artifact | HOST-01 | host | VM build exit 0, fresh `esp32c5_deauther.bin` | yes | — |
| 2 | Host unit tests (scroll/gesture) | HOST-02 | host | `test_ui_logic.exe` 0 failures, exit 0 | yes | — |
| 3 | Page renders | HOST-03 | host | 14 PPM (+PNG) regenerated, exit 0 | yes | — |
| 4 | Render geometry audit | HOST-04, HOST-05 | host | `ui_audit.py --current-only` exit 0; negative self-test exit 1 | yes | — |
| 5 | Stale render hygiene | HOST-06 | host | default audit exit 0 after `out/*.ppm` cleanup | yes | — |
| 6 | Boot / serial baseline | SER-01..07 | serial | `help`/`status`/boot banner as expected | yes | — |
| 7 | **RF ATTACK page** | ATK-01..10 | manual + serial | layout, START/STOP, toasts, stats, jam routing | mixed | 1/6/11 |
| 8 | **AP LIST page** | APL-01..09 | manual + serial | scan, checkbox-only select, confirm, scroll, AP attack | mixed | 1/6/11 |
| 9 | **CHANNEL page** | CHN-01..10 | manual + serial | 3 levels, ANY, BACK/gesture, band/ch AND | mixed | 1/6/11 (5G = state only) |
| 10 | **SETTINGS page** | SET-01..08 | manual + serial | 4 tiles, values, CLEAR ALL, hit areas | mixed | — |
| 11 | **Duration editor** | EDT-01..07 | manual + serial | keypad, 4-digit cap, OK/ESC, `dur` NVS | mixed | — |
| 12 | **ABOUT page** | ABT-01..04 | manual | content, RF bar, 5-tap counter | no | — |
| 13 | **Gestures** | GES-01..08 | manual (logic in HOST-02) | tap/drag/swipe/long-press semantics | mixed | — |
| 14 | **Pager** | PGR-01..06 | manual + host | 5 pages, dot arc, target-mode switch, BOOT | mixed | — |
| 15 | **ROOT two subpages (CONTROL / JAM MODE)** | CTL-01..09, JAM-01..07 | manual + serial | menu, 4 control tiles, 4 jam modes, BACK | mixed | 1/6/11 |
| 16 | **Control mask interlocks** | CTL-03..08, ATK-08, SET-03, PWR-06 | manual + serial | `KEEP 1 LOCAL`, `STOP FIRST`, auto-drop on jam | mixed | 1/6/11 |
| 17 | **Jam modes FORCE / BEACON / PROBE / DATA** | JAM-02..07 | manual + serial + detector | selected mode drives the ALL-CH start | mixed | 1/6/11 |
| 18 | **force / pollute CLI** | RFC-01, RFC-03..09 | serial (+detector) | pps classes, clamps, refusals, stop | yes | 1/6/11 |
| 19 | Core CLI / targets / ACL | CLI-01..08 | serial | scan/select/band/ch/mode/acl/sniff/wifi | yes | — (CLI-01 scan: Tier B) |
| 20 | **Persistence NVS** | NVS-01..09 | serial + manual | each key restored; blob gated by AUTO RESUME | mixed | — |
| 21 | **Low power / backlight** | PWR-01..07 | manual + serial | 10 s sleep, double-tap/BOOT wake, `lp`/`backlight` | mixed | 1/6/11 |
| 22 | **5-tap ROOT entry** | ABT-02..04, CTL-01 | manual | 5 taps ≤2 s inside the text region opens ROOT | no | — |
| 23 | **Serial / BLE / AP channels** | XPT-01..06, SER-01 | serial/BLE/AP | discovery, UUIDs, limits, `STOP FIRST` | mixed | — |
| 24 | **Detector RF verification** | DET-01..07 | detector | energy delta per mode; no 5 GHz leakage | yes | 1/6/11 |
| 25 | **Stress / soak** | SOAK-01..06 | serial + manual | 30 min run, 200 cycles, reboot loop, stability | mixed | 1/6/11 |
| 26 | LED status | LED-01..03 | manual | idle / connected / attacking rhythms | no | 1/6/11 |

---

## 6. Test cases

Legend: **Steps** are compressed (precondition ⇒ action ⇒ assertion).
"log:" means the serial line the harness must match. All RF cases obey §1.4.

### A. Host-side (no hardware)

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| HOST-01 | `ssh idf-vm "… idf.py build"`; compare `esp32-c5/build/esp32c5_deauther.bin` mtime vs `esp32-c5/main/*.c` | build exit 0; artifact newer than sources; `esptool … write-flash 0x10000 …` succeeds; boot banner shows the same build | host | yes | — |
| HOST-02 | `run_host_tests.ps1 -SkipRender` | `test_ui_logic.exe` prints no `FAIL`, exit 0 (45 assertions) | host | yes | — |
| HOST-03 | `run_host_tests.ps1` (full) | 14 PPM + PNG written, exit 0 | host | yes | — |
| HOST-04 | `python esp32-c5/tools/ui_audit.py --current-only` | exit 0, `14/14 files pass`, `ui-audit.json` written with `summary.ok=true`; every file has `checks[]` = size/radius/title/rule/back/dots all `ok` (skips allowed) | host | yes | — |
| HOST-05 | Negative self-test: copy `01-attack-idle.ppm` to a scratch dir, set pixel (12,20) white, blank rows 24..47 and 200..218; `ui_audit.py --dir <scratch>` | exit 1; message names `radius … worst r=147.19`, `title: no ink`, `dots: missing [0,1,2,3,4]`; and swapping the active dot to index 3 reports `active dot is 3, expected page 0` | host | yes | — |
| HOST-06 | `python esp32-c5/tools/ui_audit.py` (whole dir, current state) | Currently exit 1: 13 stale PPMs exceed `r=118` (`03-target-ap`, `03-networks-top`, `05-networks-pressed`, `06-config`, …). **Action:** delete `esp32-c5/test/host/out/*.ppm`, re-run HOST-03, then this command must exit 0 with 14 files | host | yes | — |

### B. Serial console baseline

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| SER-01 | open COM56 (dtr/rts low) ⇒ `help` | banner + full command list includes `force`, `pollute`, `ctl`, `lp`, `backlight`, `txpower` | serial | yes | — |
| SER-02 | `status` | `status: idle  mode=mixed  filter: band=all ch=any` | serial | yes | — |
| SER-03 | `txpower` ⇒ `txpower 10` ⇒ `txpower` | `txpower: 20 dBm` (default) ⇒ `txpower: 10 dBm` ⇒ `txpower: 10 dBm`; value ≤20 | serial | yes | — |
| SER-04 | `backlight off` ⇒ `backlight on` | `backlight: 0` (panel dark) then `backlight: 1` (lit); log `backlight 0 (GPIO…)` | serial | yes | — |
| SER-05 | `nosuchcmd`, empty line, 300-char line | `unknown: nosuchcmd (try \`help\`)`; no crash; state intact after | serial | yes | — |
| SER-06 | `reset` | `reset: restarting chip in 200ms`; port re-enumerates; boot banner within 5 s; `status` answers again | serial | yes | — |
| SER-07 | boot log capture (open port, 3 s) | contains `main: serial up`, `main: ble init done`, `wifi: STA mode up`, `ctl mask=0x…` (fresh NVS: `0x03`), `cfg loaded: …`, `display ready, touch=yes` | serial | yes | — |

### C. RF ATTACK page

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| ATK-01 | idle, nothing configured; compare with `01-attack-idle.ppm` | title `[RF ATTACK]`; state `IDLE`; RF bar animating; target chip `AP or CH`; stat1 `2.4G + 5G`; stat2 `TAP START TO RUN`; top tick arc dim | manual | no | — |
| ATK-02 | `ch 6` ⇒ `force 10` ⇒ observe page | state `RUNNING` (red), cursor blinking, stat1 `T+00xxS 0xxxxPKT`, stat2 `2.4G n 5G 0 BL 0`, ticks light progressively to the duration | manual | no | 6 |
| ATK-03 | tap `[START]` on the CHANNEL page (jam path) ⇒ tap `[STOP]` | `status: running …` then `status: idle`; log `attack: stop requested` + `attack: stopped after Ns`; button returns to `[START]` | manual+serial | yes | 6 |
| ATK-04 | (a) `ch 6` ⇒ chip shows `CH 6` ⇒ tap chip → CHANNEL page + cyan pin. (b) on AP LIST select one 2.4 GHz AP with `sel N` ⇒ chip shows `AP 1/N` ⇒ tap → AP LIST page + pin | chip text matches the active mode; tapping jumps to the page that owns that mode | manual | no | — (no start) |
| ATK-05 | `wifi off` ⇒ tap `[START]` ⇒ `wifi on` | state `RF OFF` (amber), end ticks amber; toast `RF OFF` + 120 ms button shake; no `attack: start` in the log; after `wifi on` state returns `IDLE` | manual+serial | yes | — |
| ATK-06 | `ch 6` ⇒ long-press `[START]` ≥700 ms | log `cmd: force N` + `attack: start mode=force`; toast `FORCE JAM`; no scan required; release must not also start a second attack (no `already running`) | manual+serial | yes | 6 |
| ATK-07 | go to CHANNEL page (no APs selected) ⇒ `[START]` on the ATTACK page | log `cmd: force <dur>` when `jam=FORCE`, `cmd: pollute <kind> <dur>` (kind = beacon/probe/data) otherwise; toast `JAM`; state `RUNNING` | manual+serial | yes | 6 |
| ATK-08 | `ctl ble on` ⇒ start jam ⇒ `ctl` | log `ctl: BLE off for jamming`; toast `BLE/AP OFF`; `ctl` shows `ble=0`; attack runs | serial | yes | 6 |
| ATK-09 | default duration 30 s ⇒ set 5 s (SET-02) ⇒ start ⇒ wait | attack self-stops at ≈5 s (`stopped after 5s`), state `IDLE`, `[START]` available again | serial | yes | 6 |
| ATK-10 | duration `INF` (`start 0` / `force 0`) ⇒ run 20 s ⇒ `stop` | keeps running past 20 s (`status: running … elapsed=…`), then stops on `stop`; no auto-stop | serial | yes | 6 |

### D. AP LIST page (Tier B)

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| APL-01 | `wifi off` on the page; then `wifi on`, before any scan | `WIFI OFF`; after `wifi on` → `NO AP YET` + `TAP SCAN ABOVE` | manual | no | — |
| APL-02 | tap `SCAN` | button shows `WAIT`; value band `SCANNING...`; list appears in 2–5 s; count equals `ls` line count; log `scan: N APs` | manual+serial | yes | Tier B (probe reqs on 5G) |
| APL-03 | tap a row body; then tap its `[ ]` | body tap: second line shows `[ ] TO SELECT` for 2 s, `sel ls` unchanged, no green bar. Checkbox tap: `[X]` + 3 px green left bar, log `sel N on`, value band `N AP 1 SEL` | manual+serial | yes | — (no TX) |
| APL-04 | (state only) `band 5` ⇒ `ch 36` ⇒ select a 2.4 GHz AP | after selection `status` shows `band=all ch=any` (selecting an AP clears the channel filter); no transmission occurs | serial | yes | — |
| APL-05 | select 16 APs (`sel N` ×16) ⇒ try the 17th | `sel ls` stays 16; no crash; UI shows 16 selected (`TARGETS_MAX_SEL` = 16) | serial | yes | — |
| APL-06 | with ≥1 selected ⇒ tap `SCAN` once ⇒ wait 1 s ⇒ tap again within 2.5 s | first tap: `CLEAR n SEL?` for 2.5 s, no scan. Second tap inside the window: scan runs and selection is cleared. Tap after 2.5 s: confirm re-armed, still no scan | manual | no | Tier B |
| APL-07 | drag list up; release; tap during coasting | list follows the finger; coasts and settles; the tap only stops the scroll (no selection change, no hint) | manual | no | — |
| APL-08 | populate ≥6 APs (mixed SSID lengths) ⇒ compare rows with `ls` | SSID truncated to 15 chars; second line `#03 CH36 5G -62`; 3 rows per screen, no half row at the bottom; index equals `ls` idx | manual | no | Tier B |
| APL-09 | select one AP whose channel is 1/6/11 ⇒ `[START]` | log `cmd: start <dur>`; `status: running mode=mixed … aps=1`; pkts rising; the `5G` counter stays 0 | manual+serial | yes | that 2.4G ch |

### E. CHANNEL page

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| CHN-01 | open the page (compare `05-channel-root.ppm`) | 4 full-width 176×34 buttons `ALL / 2.4G / 5G-UNII / 5G-ALL` in 12×24; no BACK bar; only complete rows are drawn | manual | no | — |
| CHN-02 | `5G-UNII` ⇒ (compare `06-channel-sub.ppm`) | BACK bar 176×32 labelled `5G-UNII`; 2×2 tiles `UNII-1/2A/2B/3` at 84×48 with `4 CH / 4 CH / 12 CH / 5 CH` | manual | no | — |
| CHN-03 | any group ⇒ tap a channel cell (pick 6) | cell turns inverse-green; log `ch: 6`; `status` `filter: band=24 ch=6`; `band` auto-follows (`24` for ≤14, `5` for >14); the previous AP selection is cleared (`clear: selection reset`) | manual+serial | yes | — (no start) |
| CHN-04 | ALL group ⇒ tap `ANY` | log `band: all` + `ch: off`; `status` `band=all ch=any`; no cell highlighted | manual+serial | yes | — |
| CHN-05 | level 2 ⇒ tap BACK ⇒ re-enter ⇒ drag down >48 px at scroll 0 ⇒ repeat when scrolled | BACK returns one level (grid→sub or root; sub→root); the drag-down gesture returns the same way; when scrolled, the first pull scrolls to top and only the next pull returns | manual | no | — |
| CHN-06 | ALL / 5G-ALL grid (39 / 25+ channels) ⇒ drag | grid scrolls with inertia; scroll bar at y=196; no half row drawn; visible channel numbers match the group's list | manual | no | — |
| CHN-07 | select a 5 GHz AP first (`sel N`) — selecting clears `band`/`ch` — then `band 24` + `ch 36` ⇒ `start 2` | log `attack: no targets match band/channel filter`; `status` idle; 0 frames (filter rejects before any TX) | serial | yes | — (filtered) |
| CHN-08 | `band 24` + `ch 6` ⇒ `nuke 5` | `status: running mode=nuke … aps=N`; only 2.4 GHz APs attacked; `5G` counter 0; ends `stopped after 5s` | serial+detector | yes | 6 |
| CHN-09 | **safety negative:** select `5G-UNII-1` ⇒ `36` ⇒ `status` ⇒ do **not** start | `status` shows `band=5 ch=36` (state accepted) and the detector at 2437 MHz shows **no** energy delta; nothing transmits | serial+detector | yes | — |
| CHN-10 | `ch 52` then `ch 100` | log `ch: WARNING DFS channel — TX may be restricted; use 36/40/44/48/149/153/157/161/165`; `status` accepts the value; no transmission attempted | serial | yes | — |

### F. SETTINGS page

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| SET-01 | open the page (compare `08-settings.ppm`) | 2×2 tiles at 84×64 with gap 8: `DURATION` (value), `LOW POWER` OFF, `AUTO RESUME` OFF, `CLEAR ALL` `TAP`; the only cyan text is an `ON` value | manual | no | — |
| SET-02 | tap DURATION 6× | value cycles `30s → 60s → INF → 5s → 15s → 30s → 60s` (list `{INF,5,15,30,60}`, default 30 s); a previously set custom value is replaced by a preset | manual | no | — |
| SET-03 | tap LOW POWER | value `ON` + toast `LOW POWER ON`; if BLE/AP were on, `ctl` now shows `ble=0 ap=0`; second tap → `OFF` + toast, backlight forced on | manual+serial | yes | — |
| SET-04 | tap AUTO RESUME on then off | ON: toast `AUTO RESUME ON`; OFF: toast `AUTO RESUME OFF` and the `ui` NVS blob is erased (proved by NVS-03) | manual+serial | yes | — |
| SET-05 | run an attack with a selection and `ch 6` ⇒ tap CLEAR ALL | log `attack: stop requested` … `clear: selection reset` + `ch: off` + `band: all`; toast `CLEARED`; state `IDLE`; value band `N AP 0 SEL`; `status` filter any; AUTO RESUME `OFF` | manual+serial | yes | 6 |
| SET-06 | tap the four corners/edges of each tile; tap the 8 px gaps | every point inside a tile activates that tile; gap taps do nothing (nothing highlights, no state change) | manual | no | — |
| SET-07 | tap the tile's label text vs its value area | identical result (the whole tile is the hit target, not the text) | manual | no | — |
| SET-08 | set a custom duration (EDT-04) ⇒ return to SETTINGS | DURATION tile shows e.g. `300s`; short tap switches it to a preset (`60s`) and the custom value is no longer used by START | manual | no | — |

### G. Duration editor (modal keypad)

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| EDT-01 | long-press DURATION ≥700 ms | modal `[DURATION]`, `ESC` at x=32..67 / y=58..81, centred big value (empty), 4×3 keypad `1 2 3 4 / 5 6 7 8 / 9 0 DEL OK`; page dots gone (compare `10-duration-editor.ppm`) | manual | no | — |
| EDT-02 | press `3 0 0`; then press 2 more digits | value shows `300s`; a 4-digit value caps at `9999`; a 5th digit is ignored | manual | no | — |
| EDT-03 | press digits then `DEL` ×N, then `DEL` again at 0 digits | each DEL removes the last digit; at 0 digits nothing changes (no underflow) | manual | no | — |
| EDT-04 | enter `300` ⇒ `OK` ⇒ reboot | returns to SETTINGS, toast `SAVED`; NVS `dur`=300; after reboot DURATION shows `300s` | manual+serial | yes | — |
| EDT-05 | open editor, press `OK` immediately | toast `MIN 1S`, editor stays open, nothing written | manual | no | — |
| EDT-06 | open editor, type `5`, press `ESC` | returns without change; DURATION keeps its previous value; `dur` unchanged after reboot | manual+serial | yes | — |
| EDT-07 | while the editor is open: horizontal swipe, tap a page area, tap the `[START]` region | none of them act (the modal swallows page gestures and taps); the editor does not slide with the pager | manual | no | — |

### H. ABOUT page and 5-tap ROOT entry

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| ABT-01 | open the page (compare `09-about.ppm`) | `[ABOUT]`; `XIAO-C5`, `DEAUTHER` (12×24); `2.4G / 5G RF ATTACK`; rule at y=140; `MAC xx:xx:…`; `TAP ABOUT 5x FOR ROOT`; RF bar cycling 1→5→1 | manual | no | — |
| ABT-02 | 5 taps inside x=40..200 / y=50..192, gaps ≤2 s | bars turn red 1,2,3,4 then ROOT opens on the 5th; the counter resets afterwards (compare `11-about-taps.ppm` for the 3-tap state) | manual | no | — |
| ABT-03 | 4 taps, wait >2 s, tap once | counter restarts (only 1 bar red), ROOT does not open | manual | no | — |
| ABT-04 | tap at y≈215 (page-dot zone) and at x≈25, five times each | taps outside the text region never count; ROOT stays closed | manual | no | — |

### I. Gestures

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| GES-01 | tap a button with a <10 px, <600 ms press | exactly one action; threshold logic is covered by HOST-02 | manual | no | — |
| GES-02 | horizontal drag 60 px and release; then a 130 px drag; then a fast 40 px flick (speed ≥400 px/s) | 60 px → snaps back; 130 px → next page; flick → next page; motion is 1:1 until release, then a 200 ms ease-out | manual | no | — |
| GES-03 | on ABOUT swipe right, then swipe left to wrap | ABOUT → ATTACK and ATTACK → ABOUT (circular) | manual | no | — |
| GES-04 | trigger a page animation, then tap where `[START]` will be | the tap is ignored (no accidental attack) | manual | no | — |
| GES-05 | vertical drag on AP LIST and on a scrolling CHANNEL grid | follows the finger; overscroll at the ends is rubber-banded (≤30 px) and springs back; release coasts then settles | manual | no | — |
| GES-06 | drag to fling, then tap while it coasts | scroll stops; selection/hint unchanged | manual | no | — |
| GES-07 | hold START 900 ms; hold an AP row 900 ms | START fires the FORCE path (≥700 ms rule); a row long-press does nothing beyond normal press feedback | manual+serial | yes | 6 |
| GES-08 | open the editor, then swipe pages; open ROOT, then swipe pages | both are inert while a modal is open | manual | no | — |

### J. Pager and BOOT key

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| PGR-01 | swipe through all five pages | order `ATTACK → AP LIST → CHANNEL → SETTINGS → ABOUT`; the active page dot is larger/brighter at the matching arc index | manual | no | — |
| PGR-02 | dot geometry on each page render | 5 dots on the r=93 arc, active index == page index (machine-checked) | host | yes | — |
| PGR-03 | settle on AP LIST; then settle on CHANNEL | `target_all` flips: chip shows `AP …` on AP LIST and `CH …` on CHANNEL; the cyan pin sits on the title of the page that owns the mode | manual | no | — |
| PGR-04 | short-press BOOT 5 times | page advances one per press, wrapping; log `boot short -> page N`; no page action fires | manual+serial | yes | — |
| PGR-05 | long-press BOOT (≥700 ms) on ATTACK, then on AP LIST | ATTACK: start/stop (log `boot long` + `cmd: …`); AP LIST: scan (`request_scan`) | manual+serial | yes | 6 (start leg) |
| PGR-06 | `ctl screen off` ⇒ navigate with BOOT only | BOOT navigation still works; the screen renders state changes made over serial; taps do nothing | manual+serial | yes | — |

### K. ROOT → CONTROL, and the control mask

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| CTL-01 | 5-tap entry (ABT-02) ⇒ observe the menu (compare `12-root.ppm`) | `[ROOT]`; tiles `CONTROL` (`4 CHANNELS`) and `JAM MODE` (`FORCE/BEACON`); BACK bar y=120..147; status line `JAM: <MODE>`; BACK at the menu closes ROOT | manual | no | — |
| CTL-02 | enter CONTROL (compare `13-root-control.ppm`); toggle each tile | four tiles `SERIAL / BLE / WIFI AP / SCREEN` with `ON` (primary) / `OFF` (dim); each tap matches a `ctl` mask change in the log and in `ctl` output | manual+serial | yes | — |
| CTL-03 | `ctl serial off` ⇒ `ctl screen off` | second command is refused: `ctl: refused (KEEP 1 LOCAL)`; the mask keeps exactly one local channel; the UI shows the matching `ON`/`OFF` pair | serial+manual | yes | — |
| CTL-04 | `ch 6` ⇒ `force 10` ⇒ `ctl ble on` ⇒ `ctl ap on` | both refused with `ctl: refused (STOP FIRST)`; mask unchanged; UI tiles stay `OFF` (toast `STOP FIRST`); attack unaffected | serial+manual | yes | 6 |
| CTL-05 | start a jam while BLE and AP are on | see ATK-08: both auto-dropped with `ctl: BLE off for jamming` / `ctl: AP off for jamming`, toast `BLE/AP OFF` | serial+manual | yes | 6 |
| CTL-06 | `ctl screen off` ⇒ `reset` ⇒ boot log | boot log `ctl mask=0x…` has screen=0; touch is ignored after boot; `ctl` confirms; `ctl screen on` over serial restores touch | serial+manual | yes | — |
| CTL-07 | **known gap:** `ctl serial off` ⇒ send `status` ⇒ then use the screen to re-enable | Expected per manual §8 ("serial only logs, no longer accepts commands"): no reply to `status`. **Current firmware:** the command still executes — `transport_serial.c` feeds `cli_feed()` without consulting `CTL_SERIAL`. Record the actual result as a **P1 defect** and re-enable via ROOT → CONTROL → SERIAL | serial+manual | yes | — |
| CTL-08 | `ctl screen off` ⇒ change state over serial (e.g. `lp on`) | the screen keeps rendering (value updates within 0.25 s) but ignores taps: "view only" semantics | manual+serial | yes | — |
| CTL-09 | boot with a persisted mask that has both local bits clear (needs an NVS image with `ctl=0`) | `ctl_init()` forces `SERIAL` back on; boot log mask has serial=1. Optional / crafted-image only | serial | yes | — |

### L. ROOT → JAM MODE

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| JAM-01 | open JAM MODE (compare `14-root-mode.ppm`) | 4 tiles `FORCE/DEAUTH`, `BEACON/SSID FLOOD`, `PROBE/PROBE RESP`, `DATA/NULL DATA`; the current one is highlighted (primary border + 3 px left bar + `PANEL_HI`); BACK bar present | manual | no | — |
| JAM-02 | select BEACON ⇒ BACK ⇒ BACK ⇒ reboot | ROOT status shows `JAM: BEACON`; after reboot still BEACON (NVS `jam`); the ATTACK-page ALL-CH start then uses `pollute beacon` | manual+serial | yes | — |
| JAM-03 | `ch 6` ⇒ jam=FORCE ⇒ ALL CH page ⇒ START | log `cmd: force <dur>`; mode=force; detector delta at 2437 MHz; pps ≈3000–4000 | manual+serial+detector | yes | 6 |
| JAM-04 | jam=BEACON ⇒ START | log `cmd: pollute beacon <dur>`; `pollute: … kind=0 … pps≈80–90`; detector delta present; a later `scan` lists many `FREE_WIFI_xx` / `IoT-NET_xx` SSIDs (SSID flood) | manual+serial+detector | yes | 6 |
| JAM-05 | jam=PROBE ⇒ START | log `cmd: pollute probe <dur>`; `kind=1`; pps ≈80 | manual+serial+detector | yes | 6 |
| JAM-06 | jam=DATA ⇒ START | log `cmd: pollute data <dur>`; `kind=4`; pps ≈110 | manual+serial+detector | yes | 6 |
| JAM-07 | jam=BEACON ⇒ go to AP LIST ⇒ select one AP on ch 1/6/11 ⇒ START | log `cmd: start <dur>` (not `pollute`): AP mode always uses `start`; jam mode only affects the ALL-CH / no-selection path | manual+serial | yes | that 2.4G ch |

### M. force / pollute CLI

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| RFC-01 | `ch 6` ⇒ `status` ⇒ `force 5` | `status` shows `ch=6` **before** start; log `attack: start mode=force duration=5s`; `force: Ns ch=6 radio=6 pkts=… pps≈3000–4000`; ends `stopped after 5s total=…`; `status` idle | serial | yes | 6 |
| RFC-02 | *(not executed)* `ch off` ⇒ `force 5` | **Forbidden in this environment**: the hop list contains 36–165, i.e. 5 GHz. Recorded as a blocked case (§8) and as a firmware-guard candidate (honour `band 24` in `force`/`pollute`) | — | yes | — |
| RFC-03 | `ch 6` ⇒ `pollute beacon 5`, then `probe 5`, `data 5`, `mix 5` | logs `attack: start mode=pollute kind=0/1/4/3`; `pollute: … kind=… pps≈80–90 / 80 / 110 / 90`; each ends `stopped after 5s`; `mix` rotates `kind` all three values in successive 2 s lines | serial | yes | 6 |
| RFC-04 | `ch 6` ⇒ `pollute cts 5` | runs but transmits 0 frames (`pollute: … kind=2 … pkts=0`); ESP-IDF refuses control-frame injection (`invalid buffer`). Documented limitation: must not crash or wedge | serial | yes | 6 |
| RFC-05 | `force 10` ⇒ `force 10` ⇒ `start 5` ⇒ `pollute beacon 5` | the three follow-ups log `attack: already running`; only one attack task; the original still runs | serial | yes | 6 |
| RFC-06 | `wifi off` ⇒ `force 5` ⇒ `wifi on` | `attack: wifi radio is off — run \`wifi on\``; nothing starts; after `wifi on` the same command works | serial | yes | — |
| RFC-07 | `ch 6` ⇒ `force 99999` ⇒ immediately `stop` | duration clamped to `3600s` in the start line; stops cleanly on `stop`; no overflow/negative elapsed | serial | yes | 6 |
| RFC-08 | `stop` while idle; `stop` while running | idle: `attack: not running`; running: `attack: stop requested` then `stopped after Ns` within 2 s | serial | yes | 6 |
| RFC-09 | procedure gate used by every RF case | the harness prints `status` before and after each RF command; any TX-bearing command that ran without `filter: … ch=1/6/11` fails the whole run, not just the case | serial | yes | 1/6/11 |

### N. Core CLI, targets, ACL (non-RF)

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| CLI-01 | `scan` ⇒ `ls` | `scan: start (dual-band)` … `scan: N APs` (N ≤64); `ls` header `idx ch band rssi bssid ssid`; band column `2.4GHz`/`5GHz`; matches the UI AP LIST count | serial | yes | Tier B |
| CLI-02 | `sel N` ×2 (toggle) ⇒ `sel ls` ⇒ `sel clear` ⇒ `clear` | toggles `on`/`off`; `sel:` index list; `sel: cleared`; `clear: selection reset`; `sel 999` ⇒ `sel: bad index` | serial | yes | — |
| CLI-03 | `band all`, `band 24`, `band 5`; `ch 6`, `ch off`, `ch 0`, `ch 200` | echoes `band: 24/5/all`; `ch: 6`, `ch: off`; `ch 0` / `ch 200` ⇒ `ch: bad channel (1..196, or off)`; DFS channels log the warning | serial | yes | — |
| CLI-04 | `mode` getter, then each of unicast / disassoc / authflood / broadcast / mixed, then `mode bogus` | getter prints the current name; each setter echoes its name; `bogus` ⇒ the five-value hint | serial | yes | — |
| CLI-05 | `wl add 11:22:33:44:55:66` (auto), `wl add … bssid`, duplicate, `wl ls`, `wl rm …`, `wl clear`; same for `bl`; `wl add zz` | `added` / `already present` / `removed` / `not found` / `cleared`; `bad mac` on garbage; `list full` over capacity; kinds preserved in `ls` | serial | yes | — |
| CLI-06 | `safe_attack_test.py COM56` (whitelist veto) | selected+saved AP is whitelisted ⇒ `start 2` runs but `total=0` / `pkts=0`; `band 24` + 5 GHz target ⇒ `no targets match`; ends with `wl rm` + `band all` | serial | yes | 5 GHz AP selection is state only; **no frames** (whitelist) |
| CLI-07 | `sniff <ap> 5`, `stas`, `dev scan 5`, `dev ls` | RX-only: sniff prints the capture table, `stas` lists STA MACs (or `(no STAs …)`), `dev ls` machine lines end with `(sta end)` | serial | yes | Tier B (scan) |
| CLI-08 | `wifi` on / off / status, `txpower [0..20]`, `backlight` on / off, `lp` on / off, `reboot` | each echoes its state; out-of-range TX power clamps to 0..20; `reboot` behaves like `reset` | serial | yes | — |

### O. Persistence (NVS)

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| NVS-01 | editor `OK` 300 ⇒ `reset` ⇒ SETTINGS | DURATION shows `300s`; the `dur` key survives independently of AUTO RESUME | serial+manual | yes | — |
| NVS-02 | AUTO RESUME **ON** ⇒ `band 24`, `ch 6`, select 2 APs, duration 30 s ⇒ `reset` | after boot: band 24, ch 6, the same 2 BSSIDs re-selected, duration 30 s (`ui` blob restore) | serial+manual | yes | — |
| NVS-03 | AUTO RESUME **OFF** ⇒ change band/ch/duration ⇒ `reset` | defaults after boot: `band=all ch=any`, 30 s, nothing selected — `ui_cfg_save()` is a no-op while auto-resume is off | serial | yes | — |
| NVS-04 | LOW POWER ON ⇒ `reset` | after boot, 10 s without touch turns the backlight off (`lp` key) | serial+manual | yes | — |
| NVS-05 | JAM MODE = PROBE ⇒ `reset` | ROOT status shows `JAM: PROBE`; ALL-CH start uses `pollute probe` (`jam` key) | serial+manual | yes | 6 |
| NVS-06 | `ctl ble on` (stopped) ⇒ `reset` | boot log `ctl mask=0x…` has ble=1; BLE advertising comes back | serial | yes | — |
| NVS-07 | add 2 `wl` + 2 `bl` entries ⇒ `reset` | both lists intact with their kinds after reboot (`wl ls`, `bl ls`) | serial | yes | — |
| NVS-08 | AUTO RESUME ON with `band 24` / `ch 6` and a selection ⇒ power-cycle (real USB replug) | after boot: scan runs, then `auto resume: start 30` appears in the log; the attack runs on 2.4 GHz only; `5G` counter 0 | serial+detector | yes | 6 |
| NVS-09 | **safety procedure + cleanup:** after NVS-08, tap CLEAR ALL ⇒ `reset` | `ui` blob gone: no auto start after boot, filter `band=all ch=any`; the rule "never enable AUTO RESUME with `band 5` / `ch>14`" is checked in the session checklist (§1.2 item 3) | serial+manual | yes | — |

### P. Low power and backlight

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| PWR-01 | `lp on` ⇒ leave untouched 10 s (with an attack running) | backlight off at ≈10 s (`panel sleep` log); the attack keeps running (`status` pps still rising); no rendering | manual+serial | yes | 6 |
| PWR-02 | while asleep: single tap ⇒ wait 1 s ⇒ double tap (≤600 ms apart) | single tap does nothing; the double tap wakes the screen (`low power: screen on (double tap)`) and shows live state | manual | no | — |
| PWR-03 | while asleep: short-press BOOT; then long-press BOOT | either press wakes the screen instead of navigating/starting | manual | no | — |
| PWR-04 | `lp off` | never sleeps; backlight on; `lp: off` | serial+manual | yes | — |
| PWR-05 | `backlight off` ⇒ `backlight on` with `lp off` | panel dark then lit; the `lp` state itself is unchanged (does not re-arm sleep) | serial+manual | yes | — |
| PWR-06 | BLE + AP on ⇒ `lp on` | both dropped (`ctl` mask ble=0 ap=0) and the LP mode announced; BLE no longer discoverable | serial | yes | — |
| PWR-07 | `lp on` + a tap every 8 s for 40 s | never sleeps (the idle timer resets on touch), proving the 10 s window is activity-based | manual | no | — |

### Q. Serial / BLE / AP channels

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| XPT-01 | `serial_probe.py --port COM56 --cmd status` | answer < 200 ms, one `status:` line, exit 0; 115200 8N1, no flow control | serial | yes | — |
| XPT-02 | `test_ble_cli.py` (BLE ON, not attacking) | device `ESP32C5-Deauther` found; NUS svc `6e400001-b5a3-f393-e0a9-e50e24dcca9e`, RX `…0002` (write), TX `…0003` (notify); `status`/`ctl` answered over notify; 2/2 pass | BLE | yes | — |
| XPT-03 | `force 10` ⇒ `ctl ble on` ⇒ `stop` ⇒ `ctl ble on` ⇒ `ctl ble off` | refused while running (`ctl: refused (STOP FIRST)`, UI toast `STOP FIRST`); accepted after stop (advertising starts, `advertising as ESP32C5-Deauther`); `off` stops advertising and closes connections | serial+BLE | yes | 6 |
| XPT-04 | connect 3 BLE clients; try a 4th; leave one idle 60 s | 4th refused (`max connections reached, refusing`), 3 stay usable; the idle one is force-disconnected at ≈60 s (`ble: slot N idle timeout — disconnecting`) | BLE | no | — |
| XPT-05 | stop attack ⇒ `ctl ap on` ⇒ **phone** joins `XIAO-C5-CFG` ⇒ `python esp32-c5/tools/test_ap_tcp.py --host 192.168.4.1` | AP visible on ch6 (open), TCP 2323 answers `status`/`ctl`/`txpower` (3/3), max 2 clients honoured; **the PC stays on SEEED-OFFICE ch153** — if only the PC is available as client, the case is skipped and recorded as blocked | AP | yes | — |
| XPT-06 | `ctl ap off` | AP disappears; radio returns to STA mode (`ap: config AP stopped`); `scan` works again; `ctl` shows ap=0 | AP+serial | yes | — |

### R. Detector RF verification (COM70)

Calibration applies to all DET cases: stop the detector's own sweep (`FSM STOP`), then take a
**baseline** snapshot immediately before each burst. Report `mean/median/p95` of the power codes.
If the baseline `mean > 180` (saturated), increase the board separation to ≥2 m or drop the DUT to
`txpower 5` and re-baseline; a saturated baseline invalidates the run.
Snapshot counts: 2 for baseline, 3 during.

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| DET-01 | `verify_jam_detector.py --dut COM56 --det COM70 --freq 2437000000 --span 20000000 --modes force` (link setup only) | `FSM STOP` accepted, `EspSdrLink` opens (≤5 retries), `identity` non-empty, baseline printed with `n>0`; no detector garbage leaks into the DUT port | detector | yes | — |
| DET-02 | `ch 6` ⇒ `force 10`, detector at 2437 MHz | during − baseline: `Δmean ≥ +15` codes **and** `Δp95 ≥ +25`, in ≥2 of 3 snapshots; reproduced in 2 consecutive runs; DUT log pps ≈3000–4000 | detector | yes | 6 |
| DET-03 | same at `ch 1` (2412 MHz) and `ch 11` (2462 MHz) | same thresholds as DET-02 at each centre frequency; the peak sits on the selected channel | detector | yes | 1, 11 |
| DET-04 | `ch 6` ⇒ `pollute beacon 20`, `probe 20`, `data 20` (one mode per run) | `Δmean ≥ +5` in ≥2 of 3 snapshots for each mode (lower duty cycle than force by design, ≈80–110 pps) | detector | yes | 6 |
| DET-05 | **5 GHz leakage check:** `ch 6` ⇒ `force 20` while the detector snapshots 5180 MHz and 5745 MHz | `abs(Δmean) ≤ 3` codes on both 5 GHz centres (no emission outside 2.4 GHz) | detector | yes | 6 |
| DET-06 | `ch 1` ⇒ `force 10`, detector at 2437 MHz | `abs(Δmean) ≤ 5` codes: channel selection is respected, no spill onto the neighbouring bench channel | detector | yes | 1 |
| DET-07 | re-baseline after each burst; record drift | baseline `mean` stable within ±3 codes across the run; every RF case's evidence file carries its own baseline block | detector | yes | — |

### S. LED

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| LED-01 | idle, no BLE connection | 1 short pulse (≈80 ms) every ≈5 s on the yellow LED (GPIO27, active low) | manual | no | — |
| LED-02 | connect a BLE client ⇒ observe | 2 pulses per ≈5 s while connected; returns to 1 pulse after disconnect | manual | no | — |
| LED-03 | `ch 6` ⇒ `force 10` | continuous fast strobe (≈80 ms on / 80 ms off) while running; idle rhythm returns after `stop` | manual | no | 6 |

### T. Stress / soak

| ID | Steps | Pass criteria | Method | Auto | TX ch |
|---|---|---|---|---|---|
| SOAK-01 | `ch 6` ⇒ `force 1800` (30 min), detector samples at 0 / 15 / 30 min | no panic/reset/watchdog; `force:` log every 2 s with pps within ±20 % of the start; `stop` ends it cleanly; UI still responsive at 4 Hz | serial+detector | yes | 6 |
| SOAK-02 | 200 × (`force 5` ⇒ wait for `stopped after`) with `ch 6` | every cycle returns to idle; no `task create failed`, no stuck `already running`; final `status` idle | serial | yes | 6 |
| SOAK-03 | 50 × (swipe through 5 pages + open/close ROOT + open/close editor) | no stuck animation, no missed tap on a settled page, dots/title consistent at the end; HOST-04 still green after a re-render | manual | no | — |
| SOAK-04 | 20 × `reset`, with `ctl` / `jam` / `dur` persisted | boot each time within 5 s; `ctl mask`, `JAM:` and DURATION identical every boot; no NVS error lines | serial | yes | — |
| SOAK-05 | 20 × (`scan` ⇒ `start 5` ⇒ `stop`) on a 2.4 GHz target set | scan and attack never overlap (single radio): no `scan: failed`, `status` correct between phases, no lost selection | serial | yes | Tier B |
| SOAK-06 | 30 min force with periodic touch interaction (page flips/taps) | taps still register (no starvation), refresh stays ≈4 Hz, attack pps within ±20 % | manual+serial | yes | 6 |

---

## 7. Execution procedure

1. **Pre-flight (5 min):** confirm the PC is on SEEED-OFFICE / 5 GHz / 153 and will not be touched;
   confirm the DUT antenna is attached; confirm COM56 = DUT (USB-Serial-JTAG) and COM70 = detector.
   Run HOST-01..06 (`run_host_tests.ps1`, `ui_audit.py`).
2. **Flash & smoke (10 min):** flash the VM-built bin, capture the boot log (SER-07), then `status`,
   `help`, `ctl`, `backlight`, `lp off`. Record the build hash in the evidence file.
3. **Tier A — non-transmitting (60–90 min):** SER, SET, EDT, ABT, GES, PGR, CTL, JAM-01/02, NVS,
   PWR, XPT-01..04/06, CHN-01..06/10, ATK-01/04/05, CLI-02..05/08.
4. **Tier A — RF on 2.4 GHz (60 min):** ATK-02/03/06..10, JAM-03, RFC-01/03..09,
   CLI-06, DET-01..07, LED-03, SOAK-01/02/04/06. After each burst: `stop` + re-baseline.
5. **Tier B — scan allowed (30–45 min):** APL-01..09, CLI-01/07, CHN-07..09, JAM-04..06,
   NVS-08/09, SOAK-05, optional XPT-05 (phone only).
6. **Session close (mandatory):** `stop` ⇒ CLEAR ALL ⇒ confirm `status: idle`,
   `filter: band=all ch=any`, AUTO RESUME `OFF`, `ctl` mask has serial+screen on ⇒ unplug.
7. **Report:** fill the acceptance board (§9), file defects with severity, attach evidence paths.

Recovery rules: any unexplained reset ⇒ stop the run, capture logs, treat as P1 until explained;
any 5 GHz emission signal (DET-05 fails, or the PC's link degrades) ⇒ stop immediately, treat as P0.

---

## 8. Known limitations, deviations, and blocked cases

**Static review findings (not yet executed — flagged so the run can confirm them):**

| id | Finding | Severity | Case |
|---|---|---|---|
| F-01 | `CTL_SERIAL` is persisted and displayed but **never enforced**: `transport_serial.c` calls `cli_feed()` unconditionally, so `ctl serial off` does not stop serial commands (the manual promises it does). `CTL_BLE` (rx callback) and `CTL_SCREEN` (UI input) are enforced. | P1 | CTL-07 |
| F-02 | `force`/`pollute` with `ch off` hop over 5 GHz (36–165). On this bench that is a prohibited emission; a firmware guard (honour `band 24`, or refuse when `ch=0`) is recommended. | P1 (safety) | RFC-02 (blocked) |
| F-03 | `AUTO RESUME` re-issues `start`/`nuke` from a persisted band/ch that may be 5 GHz ⇒ unattended 5 GHz transmission after boot. Recommend refusing auto-resume when the saved state is 5 GHz, and refusing to persist a 5 GHz target while auto-resume is on. | P1 (safety) | NVS-08 / NVS-09 procedure |
| F-04 | `out/` holds 28 stale PPMs from older 7-page layouts; 13 violate `r ≤ 118`. The audit gate must be run `--current-only` until they are deleted. | P2 | HOST-06 |
| F-05 | `pollute cts` transmits 0 frames (ESP-IDF rejects control-frame injection, `invalid buffer`). Documentation-only limitation, expected to stay. | P3 | RFC-04 |
| F-06 | CHSC6X coordinates may be 0..255 instead of 0..239 (the driver only clamps); if taps near the right/bottom edge miss by >5 %, UI coordinates need scaling. | P2 | GES-01, SET-06, APL-03 |
| F-07 | The DUT config AP is **open** (no auth) on ch6 and exposes the CLI on TCP 2323; combined with F-01 the "local only" interlock is weaker than documented. Bench-only, never leave enabled. | P2 (security) | XPT-05, CTL-07 |
| F-08 | Single radio: `scan` and attack are mutually exclusive; BLE traffic during scanning starves (IDF coexistence defaults kept on purpose). Expect slower scans with a BLE client connected. | P3 | APL-02, XPT-02 |

**Blocked in this environment (count as not passed unless the operator accepts a deviation):**

| id | Case | Why | Unblock condition |
|---|---|---|---|
| B-01 | RFC-02 (`force` with `ch off`) | would hop onto 5 GHz | bench with no 5 GHz restriction, or F-02 fixed |
| B-02 | XPT-05 (AP/TCP) | the PC must not leave SEEED-OFFICE; the AP is not to be enabled without a phone | a phone / second Wi-Fi client is provided |
| B-03 | APL-06 / APL-08 (and any Tier B case) | require a Tier B scan approval | operator's "scan approved" |
| B-04 | CTL-09 | needs a crafted NVS image | factory image with `ctl=0` prepared |

---

## 9. Acceptance board (fill during the run)

| Group | Cases | Automated | Manual | Pass | Fail/blocked | Notes |
|---|---|---|---|---|---|---|
| HOST | 6 | 6 | 0 | | | |
| SER | 7 | 7 | 0 | | | |
| ATK | 10 | 7 | 3 | | | |
| APL | 9 | 5 | 4 | | | Tier B for 4 |
| CHN | 10 | 6 | 4 | | | CHN-09 must stay TX-free |
| SET | 8 | 3 | 5 | | | |
| EDT | 7 | 2 | 5 | | | |
| ABT | 4 | 0 | 4 | | | |
| GES | 8 | 1 | 7 | | | |
| PGR | 6 | 4 | 2 | | | |
| CTL | 9 | 8 | 1 | | | CTL-07 = F-01 |
| JAM | 7 | 6 | 1 | | | |
| RFC | 9 | 9 | 0 | | | RFC-02 blocked |
| CLI | 8 | 8 | 0 | | | |
| NVS | 9 | 9 | 0 | | | |
| PWR | 7 | 4 | 3 | | | |
| XPT | 6 | 5 | 1 | | | XPT-05 blocked |
| DET | 7 | 7 | 0 | | | |
| LED | 3 | 0 | 3 | | | |
| SOAK | 6 | 5 | 1 | | | |
| **Total** | **146** | **102** | **44** | | | |

**Acceptance = 102/102 automated cases pass AND 0 open P0/P1.**

---

## Appendix A — CLI quick reference used above

```
help, ?                      command list
status                       idle/running + mode + filter + elapsed/pkts/pps
scan, ls                     dual-band scan (ACTIVE, both bands) / AP table
sel <n>, sel ls, sel clear, clear            multi-select (max 16)
band all / 24 / 5            attack band filter
ch <n>, ch off               attack channel filter (1..196; DFS logs a warning)
mode broadcast / unicast / disassoc / authflood / mixed
start <sec>, start 0         AP-mode attack (0 = until stop)
nuke <sec>                   attack every scanned AP with MIXED (honours band/ch)
force <sec>, force 0         blind deauth on the current channel (0 = until stop)
pollute <beacon|probe|data|mix|cts> [sec]     frame-type pollution
stop                         stop any running attack
wifi on / off / status       radio on/off (serial console stays up)
txpower [0..20]              max TX power in dBm
backlight on / off           backlight override
lp on / off                  low-power (10 s idle screen off)
reset, reboot                esp_restart (200 ms delay)
wl|bl add <mac> [bssid|sta], rm <mac>, ls, clear
ctl [serial|ble|ap|screen] [on|off]           mask=0x.. + refused reason
sniff <ap_idx> <sec>, stas, dev scan [sec], dev ls
```

NVS namespace `deauther`: keys `ui` (blob), `dur` (u32), `lp` (u8), `jam` (u8), `ctl` (u8), `wl` / `bl` (blob).

## Appendix B — layout constants the audit relies on

| Constant | Value | Source |
|---|---|---|
| Screen / centre | 240×240, (120,120) | GC9A01 |
| Visible / design radius | R = 118 / R ≤ 116 | [`round-ui-geometry.md`](design/round-ui-geometry.md) |
| Title band / rule | y=24..47 / y=50, x=72..167 | `ui_theme.h` `UI_TITLE_Y/H`, `UI_RULE_X/W` |
| BACK bars | CHANNEL y=52 h=32 · ROOT y=120 h=28 · CONTROL/MODE y=52 h=24 | `ui_theme.h`, `ui_pages.c` |
| Page dots | r=93 at (79,204) (99,211) (120,213) (141,211) (161,204); active 6×6 | `ui_pages.c` `ui_page_dots` |
| Top tick arc | r=115, 12 ticks; the 6th is the activity dot at (109,4) with rmax 116.5 (registered deviation) | `ui_pages.c` `s_ticks` |
| Full-width row limit | 176 px (x=32..208) is only safe down to y=192 | `ui_theme.h` |

## Appendix C — `ui-audit.json` schema (v1)

```json
{
  "schema": "ui-audit/1",
  "tool": "esp32-c5/tools/ui_audit.py",
  "dir": "<abs path>",
  "params": {"width": 240, "height": 240, "center": [120, 120],
             "radius": 118.0, "threshold": 20},
  "summary": {"files": 14, "passed": 14, "failed": 0,
              "known_renders": ["01-attack-idle", "..."], "ok": true},
  "files": [
    {"file": "01-attack-idle.ppm", "render": "01-attack-idle", "known_render": true,
     "size": [240, 240], "lit_pixels": 12514, "max_lit_radius": 116.52,
     "max_lit_pixel": [109, 4], "radius_violations": 0, "violation_samples": [],
     "checks": [{"id": "radius", "ok": true, "detail": "max lit r=116.52 <= 118 (12514 lit px)"},
                {"id": "title", "ok": true, "rows": [25, 46], "columns": [69, 187], "center": 128.0},
                {"id": "rule", "ok": true, "row": 50, "ink": 96},
                {"id": "dots", "ok": true, "active": 0,
                 "dots": [{"index": 0, "radius": 93.24, "on_arc": true}]}],
     "ok": true}
  ],
  "notes": ["..."]
}
```

Exit codes: `0` all pass · `1` at least one check failed · `2` usage/IO error (bad dir, no PPMs).