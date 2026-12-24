# RacingGame for Wii U

Choose **Play** to pick a course with the current car or **Garage** to choose and customize any of the four cars. **Controls** shows the driving bindings. Use the D-pad or left stick to navigate, A to select and B to go back. Orbit the preview with the right stick.

In the garage, use Left and Right to edit RGB channels, the hood intake, splitter, wing and engine. Tap for a single paint step or hold for faster changes. X restores the original paint. Press Plus or select **Choose track** to race. Setups remain available per car until you close the game. To return to the main menu during a race, pause with Plus and press X.

The GamePad displays a dedicated instrument cluster during driving. Tap once to mirror the TV and again to restore the dashboard. Menus and pause always appear on both screens. Gale uses a white digital cluster with a sweeping rev bar. SlimRider has a raised central tachometer flanked by a speedometer and a combined oil and fuel dial. Slim Cruiser pairs analog RPM and speed dials with an amber information screen. Maelstrom separates turbine RPM and electric horsepower. Each car starts a course with 25 to 100% fuel, cold oil and a fresh trip meter. The trip, temperature and fuel readings survive car changes and respawns on the same course. Oil and fuel are estimates for display only. The lamp symbol distinguishes daytime running lights from headlights. TC OFF follows the active drive mode.

In solo play, D-pad Up and Down cycle through Dustline Oval, Derelict Camp, Autobahn, MMORP Zone, Orange Autos Test Track and Test Grid. Switching courses resets the car. Dustline Oval and MMORP Zone track session lap times. The camp and highway stream nearby terrain as you drive. On Dustline Oval, teal and white posts mark four gaps in the outside barrier where you can drive onto the sand. The Wii U resets the car 174 metres from the oval centre.

On Orange Autos Test Track, hold **ZR + ZL** through the three amber lights. Release **ZL** on green while keeping **ZR** held. The finish display shows elapsed time, reaction time and speed. Press **A** to retry.

Choose **Multiplayer** for a shared-screen drag race. Player 1 uses the GamePad and Player 2 uses a Pro Controller. Both players can change cars, paint, parts and engines simultaneously. Press Up from **Car** to jump to **Ready**, then press **A**. Once both players are ready, Player 1 presses **A** to start Orange Autos Test Track. The lights start when both cars are staged. Both drivers can use the full strip and make contact. Each car brakes automatically after finishing. The results show placement, total time, quarter-mile time, reaction, 0–60 mph, eighth-mile time and finish speed. Press **A** on the GamePad for a rematch or **Plus** then **X** to return to the main menu.

The face buttons match the physical positions of the desktop defaults. With a position-mapped Xbox controller in Cemu, Xbox A corresponds to Wii U B.

| Wii U GamePad or player-one Pro Controller | Xbox position | Action |
| --- | --- | --- |
| Left stick | Left stick | Steer |
| Right stick | Right stick | Hold to rotate and tilt. Release to recenter after 0.65 seconds |
| D-pad Up / Down | D-pad Up / Down | Cycle courses |
| Hold D-pad Left | D-pad Left | Rear view |
| D-pad Right | D-pad Right | Toggle overhead view |
| ZR / ZL | RT / LT | Accelerate / reverse |
| ZR + ZL at rest | RT + LT | Stage launch |
| Hold B | A | E-brake, locks both rear wheels |
| Hold Y | X | Service brake |
| L / R | LB / RB | Shift down / up and enter manual mode |
| Minus | Back | Toggle automatic shifting |
| Click left / right stick | LS / RS | Hold clutch / cycle drive mode |
| A | B | Reset car |
| X | Y | Change car |
| Plus | Start | Pause |
| Minus while paused | Back while paused | Toggle day/night on regular courses |

Dustline Oval and Test Grid start in daylight. Derelict Camp and Autobahn start at night. MMORP Zone has its own sky and lighting. Daytime running lights stay on, tail lights and headlight beams come on at night, and both brakes activate the brake lights.

The host exporter bakes cloudy skies and integrates the MMORP cloud volume into a panoramic sky mesh. The Zone combines this with moving mist banks, distance and height fog on the road and figures, and colored light spill baked into the deck. Terrain tiles bake ground shading and streetlight pools as they load. Sun flare and localized additive bloom use geometry. Above 49 mph the chase camera blends two additional samples of the road or markings for motion blur. The car and HUD stay sharp.

Slim patrols selected campsites in Derelict Camp. The Wii U uses a fixed world seed, so the first patrol is near the third campsite along the road. The exporter packs the 40 walk poses from `assets/slim-walk.glb` with shared indices. The animation runs at 24 frames per second and pauses with the race.

Tire slip produces smoke and skid marks on pavement. Loose terrain produces dust. Derelict Camp uses distance and height to blend fog into the scenery. Opaque windows and paint use a per-vertex approximation of the WebGL sky, ground and sun reflections. Lamp covers remain translucent. Soft contact and cast shadows use projected outlines of the body and wheels.

The Wii U build shares the desktop driving simulation, tire effects simulation, road geometry, collision and recovery logic. It uses simplified scenery with baked vertex lighting. Sound, textures, full dynamic lighting and persistent garage and lap records remain pending.

## Test from SD without installing

Extract `build/wiiu/RacingGame-SD.zip` to the SD root. Confirm `sd:/wiiu/apps/RacingGame-SD/RacingGame-SD.rpx` exists. Open RacingGame SD in the Homebrew Launcher on Tiramisu or the Wii U Menu on Aroma with [Homebrew on Menu](https://github.com/wiiu-env/homebrew_on_menu_plugin) enabled and RPX files visible. This archive is generated by `python wiiu/title.py` after building the RPX.

## Installed channel status

**RacingGame Test v4** reached gameplay on a US Wii U running 5.5.6 U and Tiramisu. Gameplay audio is pending. A faint buzz was reported. Earlier channel builds had installation or startup failures.

Read [Wii U channel build and troubleshooting notes](CHANNEL_NOTES.md) before repackaging. They cover the tested layout, permissions, crash logs and release checks. Preserve the original Test ZIP and the known working v4 ZIP before rebuilding.

## Rebuild on Windows

Use the existing Visual Studio CMake build, devkitPro wiiu-dev, Python 3.11+ with Pillow and cryptography, and JDK 21. Run from the repository root.

```powershell
./wiiu/build.ps1
python wiiu/title.py
```

Load build/wiiu/title/code/RacingGame.rpx in Cemu. To create the installable ZIP, use the pinned [NUSPacker](https://github.com/ihaveamac/nuspacker) source and your own local Wii U OTP backup. Keep the backup outside this project.

```powershell
git clone https://github.com/ihaveamac/nuspacker.git build/nuspacker
git -C build/nuspacker checkout 797b84af32e5bb0c353577a7a3f67e236f7b7ee3
python wiiu/package.py "D:/backup/otp.bin" "C:/Program Files/Java/jdk-21/bin" --test-id
```

The command above builds `RacingGameTest-WiiU-v4.zip` for title ID `0005000010524700`. The packager reuses the title key from `RacingGameTest-WiiU.zip` when present. The `--compat` option builds `RacingGame-WiiU-v4.zip` for the original ID using the original ZIP.

The packaging script builds the packer from source, passes keys through a pipe, suppresses key logging and verifies the title ID, version, content sizes, TMD hashes and all required launch files through their packed filesystem paths before archiving. XML layouts follow [the Homebrew Launcher RPX channel](https://github.com/dimok789/homebrew_launcher/tree/homebrew_launcher_rpx/channel).

The GX2 renderer embeds the public-domain [devkitPro matrix and colour shader](https://github.com/devkitPro/wiiu-examples/tree/011d95b67c6ed87ccff8b62d5e55ae4eaea1c7a5/graphics/gx2/gx2_gyro_cube). It draws the scene directly into the TV and GamePad render targets, then draws the HUD with depth testing disabled. Check visible gameplay after the splash screen when testing changes. Cemu 1.26.2 can report 60 FPS even when the screen is black.
