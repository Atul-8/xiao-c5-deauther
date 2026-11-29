#!/usr/bin/env bash
# 在 idf-vm（Linux）里构建本工程；Windows 侧只负责烧录。
#
# 用法（在 Windows 上）：
#   ssh idf-vm "bash /media/sf_E_DRIVE/_00AE_PROJECR/esp32c5_project/deauth/xiao-c5-deauther/esp32-c5/tools/vm_build.sh --clean"
# 然后 Windows 侧烧录：
#   python -m esptool --chip esp32c5 -p COM56 ... write-flash 0x10000 esp32-c5\build\esp32c5_deauther.bin
#
# --clean：先 idf.py fullclean（Windows 与 VM 不能共用同一个 build/，切换平台后第一次必须 clean）。
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJ="$(cd "$HERE/.." && pwd)"
IDF_PATH="${IDF_PATH:-$HOME/esp/esp-idf}"

if [ -f "$IDF_PATH/export.sh" ]; then
    # shellcheck disable=SC1090
    source "$IDF_PATH/export.sh" >/dev/null
else
    echo "ERROR: IDF export.sh not found at $IDF_PATH" >&2
    exit 1
fi

cd "$PROJ"
if [ "${1:-}" = "--clean" ]; then
    idf.py fullclean
fi

idf.py build
ls -l build/esp32c5_deauther.bin
echo "OK: VM build finished -> $PROJ/build/esp32c5_deauther.bin"