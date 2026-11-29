# libnet80211 patched libraries

This directory contains ESP32-C5 `libnet80211.a` builds used as a build input
for firmware that needs `esp_wifi_80211_tx()` to accept forged source
addresses.

## Source and license

- Original library: ESP-IDF `components/esp_wifi/lib/` for ESP32-C5.
- License: **Apache License 2.0**, see
  `components/esp_wifi/lib/LICENSE` in ESP-IDF and the repository's
  [`LICENSE`](../../LICENSE).
- The library is a binary component; this repository stores a patched copy only
  as a build input.

## Modification notice (Apache-2.0 §4(b))

The file was modified locally by a **one-byte patch** at:

```text
ieee80211_raw_frame_sanity_check + 0x128
  li a3,0xd0   (93 06 00 0d)  ->  li a3,0xc0 (93 06 00 0c)
```

This makes the sanity check accept management frames with a forged source
address. It is used for authorized Wi-Fi security testing only.

## Redistribution

If you redistribute this repository or a firmware binary containing the
patched library:

- keep the Apache-2.0 license and this modification notice;
- keep the upstream copyright/attribution in `NOTICE`;
- do not remove the modification notice from derived copies.

The patch can be regenerated from a stock ESP-IDF v6.1 library with
`tools/patch_lib_v61.py`; the build script restores the stock library after
flashing.
