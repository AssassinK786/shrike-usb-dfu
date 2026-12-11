#!/usr/bin/env bash
# Bench helper (WSL + usbipd-win, no admin, no buttons): copy a UF2 to the RP2 Boot drive via Windows.
# Precondition: the Shrike is in BOOTSEL (drive "RPI-RP2" visible to Windows).
#   scripts/win_install.sh build_test/shrike-usb-dfu.uf2
set -euo pipefail
f=$(realpath "$1"); W=/mnt/c/Users/Public/shrike_dfu; mkdir -p $W; cp "$f" $W/fw.uf2
powershell.exe -NoProfile -Command '
$v = Get-Volume | Where-Object { $_.FileSystemLabel -eq "RPI-RP2" } | Select-Object -First 1
if (-not $v) { Write-Error "no RPI-RP2 drive"; exit 1 }
Copy-Item C:\Users\Public\shrike_dfu\fw.uf2 ($v.DriveLetter + ":\")' 
echo installed
