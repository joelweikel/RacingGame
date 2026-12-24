param([string]$Devkit = 'C:/devkitPro')
$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot/.."
$env:DEVKITPRO = $Devkit
$env:DEVKITPPC = "$Devkit/devkitPPC"
$out = 'build/wiiu'
$app = "$out/channel-check/wiiu/apps/RacingGameCheck"
New-Item -Force -ItemType Directory $app | Out-Null
& "$env:DEVKITPPC/bin/powerpc-eabi-g++.exe" -std=c++17 -O2 -Wall -mcpu=750 -meabi -mhard-float -DESPRESSO "-I$Devkit/wut/include" "-L$Devkit/wut/lib" "-specs=$Devkit/wut/share/wut.specs" wiiu/channel_check.cpp -lwut -o "$out/channel-check.elf"
if ($LASTEXITCODE) { throw 'Diagnostic build failed' }
& "$Devkit/tools/bin/elf2rpl.exe" "$out/channel-check.elf" "$app/RacingGameCheck.rpx"
if ($LASTEXITCODE) { throw 'RPX conversion failed' }
'<app version="1"><name>RacingGame Check 2</name><short_description>Read installed channel information</short_description></app>' | Set-Content "$app/meta.xml" -Encoding ascii
python -m zipfile -c "$out/RacingGame-Check2.zip" "$out/channel-check/wiiu"
if ($LASTEXITCODE) { throw 'Diagnostic archive failed' }
