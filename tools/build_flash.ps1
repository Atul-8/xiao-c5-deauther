# Build (and optionally flash) the XIAO ESP32-C5 deauther firmware on Windows.
#
# What it does:
#   1. activates the Espressif EIM-installed ESP-IDF v6.1 profile
#   2. swaps the stock libnet80211.a for patched_libnet/libnet80211_v61.a
#      (one byte: `li a3,0xd0` -> `li a3,0xc0`, enables spoofed-SA mgmt TX)
#   3. idf.py build
#   4. esptool write-flash over the USB-Serial-JTAG CDC port (default COM4)
#   5. restores the stock libnet80211.a so other v6.1 projects stay untouched
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1
#   powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1 -Port COM7 -NoFlash
#   powershell -ExecutionPolicy Bypass -File tools\build_flash.ps1 -Full   # + bootloader/partition

[CmdletBinding()]
param(
    [string]$Port = "COM4",
    [switch]$NoFlash,
    [switch]$Full,
    [string]$IdfProfile = "C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1"
)

$ErrorActionPreference = "Stop"

$repo = Split-Path -Parent $PSScriptRoot
$proj = Join-Path $repo "esp32-c5"
$patched = Join-Path $proj "patched_libnet\libnet80211_v61.a"

if (-not (Test-Path $IdfProfile)) {
    throw "ESP-IDF activation profile not found: $IdfProfile (pass -IdfProfile)"
}
if (-not (Test-Path $patched)) {
    throw "patched lib missing: $patched (run: python tools/patch_lib_v61.py)"
}

Write-Host "[1/4] activating ESP-IDF v6.1 ..." -ForegroundColor Cyan
. $IdfProfile 2>&1 | Out-Null
Write-Host "      IDF_PATH=$env:IDF_PATH"

$idfLib = Join-Path $env:IDF_PATH "components\esp_wifi\lib\esp32c5\libnet80211.a"
$stockBak = "$idfLib.stock-v6.1"
if (-not (Test-Path $idfLib)) {
    throw "libnet80211.a not found under IDF: $idfLib"
}

Write-Host "[2/4] swapping in patched libnet80211.a ..." -ForegroundColor Cyan
if (-not (Test-Path $stockBak)) {
    Copy-Item $idfLib $stockBak -Force
    Write-Host "      stock backup: $stockBak"
}
Copy-Item $patched $idfLib -Force

$flashArgs = @()
if (-not $NoFlash) {
    $flashArgs = @(
        "--chip", "esp32c5", "-p", $Port, "-b", "460800",
        "--before", "default-reset", "--after", "hard-reset",
        "write-flash", "--flash-mode", "dio", "--flash-freq", "40m", "--flash-size", "2MB"
    )
    if ($Full) {
        $flashArgs += @("0x2000", "build\bootloader\bootloader.bin",
                        "0x8000", "build\partition_table\partition-table.bin")
    }
    $flashArgs += @("0x10000", "build\esp32c5_deauther.bin")
}

Push-Location $proj
try {
    Write-Host "[3/4] idf.py build ..." -ForegroundColor Cyan
    idf.py build
    if ($LASTEXITCODE -ne 0) {
        # 并行构建时 ldgen 会偶发读到正在重写的 .a 而报 "Expected 'In archive'"，
        # 见 .ai/errors/raw/ERR-001.md。串行重试一次即可，不要怀疑库损坏。
        # ldgen 偶发读到空/半写的归档（见 .ai/errors/raw/ERR-001.md），串行重试最多 3 次
        $ok = $false
        for ($i = 1; $i -le 3 -and -not $ok; $i++) {
            Write-Host "      parallel build failed; serialized retry $i/3 (cmake --build -j 1)" -ForegroundColor Yellow
            cmake --build build -j 1
            $ok = ($LASTEXITCODE -eq 0)
        }
        if (-not $ok) { throw "build failed after retries - see .ai/errors/raw/ERR-001.md" }
    }
    $appBin = Join-Path $proj "build\esp32c5_deauther.bin"
    if (-not (Test-Path $appBin)) { throw "app binary not produced: $appBin" }
    Write-Host ("      app size {0:N0} bytes" -f (Get-Item $appBin).Length) -ForegroundColor Green

    if ($NoFlash) {
        Write-Host "[4/4] flash skipped (-NoFlash)" -ForegroundColor Yellow
    } else {
        Write-Host "[4/4] flashing $Port ..." -ForegroundColor Cyan
        & python -m esptool @flashArgs
        if ($LASTEXITCODE -ne 0) { throw "esptool flash failed ($LASTEXITCODE)" }
        Write-Host "      flashed. console: python esp32-c5\tools\serial_console_win.py --port $Port" -ForegroundColor Green
    }
} finally {
    Pop-Location
    if (Test-Path $stockBak) {
        Copy-Item $stockBak $idfLib -Force
        Write-Host "      restored stock libnet80211.a" -ForegroundColor DarkGray
    }
}
