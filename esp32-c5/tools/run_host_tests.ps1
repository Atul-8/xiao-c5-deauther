# 圆屏 UI 主机侧回归：单元测试（滚动/手势）+ 页面渲染预览。
#
# 为什么在主机跑：ESP32-C5 上只能看到结果，改一行就要烧一次；这两块逻辑与
# 绘图原语都不依赖 ESP-IDF，可以用本机 gcc 编译，在烧录前把交互判定和版式
# 先用 PNG 预览一遍。
#
# 用法：
#   powershell -ExecutionPolicy Bypass -File esp32-c5\tools\run_host_tests.ps1
#   powershell -ExecutionPolicy Bypass -File esp32-c5\tools\run_host_tests.ps1 -Gcc C:\path\to\gcc.exe
#   powershell -ExecutionPolicy Bypass -File esp32-c5\tools\run_host_tests.ps1 -SkipRender

[CmdletBinding()]
param(
    [string]$Gcc = "",
    [switch]$SkipRender
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot          # esp32-c5
$main = Join-Path $root "main"
$tests = Join-Path $root "test\host"
$bin = Join-Path $tests "bin"
$out = Join-Path $tests "out"

function Resolve-Gcc {
    if ($Gcc -ne "") {
        if (-not (Test-Path $Gcc)) { throw "gcc not found: $Gcc" }
        return (Resolve-Path $Gcc).Path
    }
    $cmd = Get-Command gcc -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($p in @("D:\edit_software\w64devkit\bin\gcc.exe",
                     "C:\msys64\mingw64\bin\gcc.exe")) {
        if (Test-Path $p) { return $p }
    }
    throw "gcc not found; pass -Gcc <path>"
}

$gcc = Resolve-Gcc
New-Item -ItemType Directory -Force -Path $bin, $out | Out-Null

function Invoke-Cc {
    param([string]$Exe, [string[]]$Sources)
    Write-Host "  cc -> $Exe" -ForegroundColor DarkGray
    & $gcc -std=c11 -O1 -g -Wall -Wextra -Wno-unused-parameter -I $main @Sources -o $Exe
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $Exe" }
}

$failed = 0

Write-Host "[1/2] unit tests (ui_scroll / ui_gesture)" -ForegroundColor Cyan
$logicExe = Join-Path $bin "test_ui_logic.exe"
Invoke-Cc -Exe $logicExe -Sources @(
    (Join-Path $tests "test_ui_logic.c"),
    (Join-Path $main "ui_scroll.c"),
    (Join-Path $main "ui_gesture.c")
)
& $logicExe
if ($LASTEXITCODE -ne 0) { $failed++ }

if (-not $SkipRender) {
    Write-Host "[2/2] render screens -> PNG (240x240)" -ForegroundColor Cyan
    $renderExe = Join-Path $bin "render_screens.exe"
    Invoke-Cc -Exe $renderExe -Sources @(
        (Join-Path $tests "render_screens.c"),
        (Join-Path $main "gfx_canvas.c"),
        (Join-Path $main "gfx_fonts.c"),
        (Join-Path $main "ui_pages.c")
    )
    & $renderExe $out
    if ($LASTEXITCODE -ne 0) {
        $failed++
    } else {
        # PPM -> PNG（Pillow）；没有 Pillow 就留下 PPM，用任意看图工具打开
        $py = Get-Command python -ErrorAction SilentlyContinue
        if ($py) {
            & $py.Source (Join-Path $tests "ppm2png.py") $out
            if ($LASTEXITCODE -ne 0) {
                Write-Host "  (Pillow 不可用，保留 PPM；可 pip install pillow)" -ForegroundColor Yellow
            }
        } else {
            Write-Host "  (未找到 python，保留 PPM)" -ForegroundColor Yellow
        }
        Write-Host "  preview: $out" -ForegroundColor Green
    }
}

if ($failed -ne 0) {
    Write-Host "HOST TESTS FAILED ($failed)" -ForegroundColor Red
    exit 1
}
Write-Host "HOST TESTS OK" -ForegroundColor Green