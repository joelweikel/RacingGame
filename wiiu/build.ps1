param([string]$Devkit = 'C:/devkitPro')
$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot/.."
$env:DEVKITPRO = $Devkit
$env:DEVKITPPC = "$Devkit/devkitPPC"
$wut = "$Devkit/wut"
$out = 'build/wiiu'
New-Item -Force -ItemType Directory "$out/title/code" | Out-Null
$cmake = ((Select-String '^CMAKE_COMMAND:INTERNAL=' build/CMakeCache.txt).Line -split '=',2)[1]
& $cmake --build build --config Release --target wiiu_bake
if ($LASTEXITCODE) { throw 'Asset tool build failed' }
& build/Release/wiiu_bake.exe | Set-Content "$out/cars.inc" -Encoding ascii
if ($LASTEXITCODE) { throw 'Car export failed' }
python wiiu/font.py
if ($LASTEXITCODE) { throw 'Font export failed' }
$flags = @('-std=c++17','-O2','-mcpu=750','-meabi','-mhard-float','-DESPRESSO',
    '-ffunction-sections','-fdata-sections','-Isrc','-Ibuild/_deps/glm-src',"-I$out",
    "-I$wut/include","-L$wut/lib","-specs=$wut/share/wut.specs")
& "$env:DEVKITPPC/bin/powerpc-eabi-g++.exe" @flags src/hud.cpp src/specs.cpp src/driving.cpp src/chase_camera.cpp src/tire_simulation.cpp src/camp.cpp src/camp_trees.cpp src/mmorp_zone.cpp src/lap_timer.cpp wiiu/main.cpp wiiu/meshes.S '-Wl,--gc-sections' -lwut -o "$out/game.elf"
if ($LASTEXITCODE) { throw 'PowerPC build failed' }
& "$Devkit/tools/bin/elf2rpl.exe" "$out/game.elf" "$out/title/code/RacingGame.rpx"
if ($LASTEXITCODE) { throw 'RPX conversion failed' }
