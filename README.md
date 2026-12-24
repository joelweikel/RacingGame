# MMORP Racer

A WIP multiplayer party racing game set in the MMORP universe. Planned targets are WebAssembly, Wii U, and native PC with advanced graphics.

[Play in your browser](https://joelweikel.github.io/RacingGame/) or get the Windows build from [GitHub Releases](https://github.com/joelweikel/RacingGame/releases). On Windows, extract the ZIP and run `RacingGame.exe` with the included `assets` folder beside it.

The four car portraits below were captured on Windows with DXR path tracing at **4 samples per pixel**.

<img src="screenshots/maelstrom.png" alt="Joeltech Maelstrom staging a launch on Dustline Oval with a blue turbine plume" width="49%">
<img src="screenshots/gale.png" alt="Blue Joeltech Gale on Dustline Oval with the splitter and rear wing equipped" width="49%">

<img src="screenshots/slimrider.png" alt="Red SlimRider on Dustline Oval" width="49%">
<img src="screenshots/slim-cruiser.png" alt="Teal Slim Cruiser on Dustline Oval" width="49%">

- **Joeltech Maelstrom** weighs 1,450 kg and has a 2,009 hp centrifugal gas turbine with a free power turbine driving the rear wheels. It has 200 hp of electric assist per axle, race-stiff springs, and downforce from both the body and the upward exhaust.
- **Joeltech Gale** has 2+2 seating, a mid-engine 3.9 L flat-plane V8, and 30:70 front-to-rear AWD.
- **Slim Motorsports SlimRider** has a 7.2 L V10 and rear-wheel drive.
- **Slim Motorsports Slim Cruiser** has a 320 hp 2.0 L turbo inline-four, front-biased on-demand AWD, and SlimRider wheels.

## Garage

Choose a car under **Play** to open its garage. The RGB sliders adjust the body paint and brake calipers together. The garage shows engine specs and live horsepower and torque curves, and the hood intake shows how much horsepower it adds. The splitter and upgraded rear wing increase grip at speed and add drag. The stock wing is fitted whenever the upgrade is off.

## Local multiplayer

Choose **Multiplayer** with two controllers connected, or use the keyboard for Player 1 and one controller for Player 2. On Wii U, use the GamePad for Player 1 and a Pro Controller for Player 2.

Both drivers can choose cars, adjust paint and fit parts at the same time. Use Up and Down to select a row and Left and Right to change it. Press Up from **Car** to jump to **Ready**, then confirm with **A** or **Enter**. Once both drivers are ready, Player 1 selects the course and confirms to start. Either player can go back to the garage from map selection.

On Windows and in the browser, choose **Dustline Oval** or **MMORP Zone** for split-screen time trials. Player 1 drives on top and Player 2 on the bottom. Cars pass through each other. Cross the line to start your clock and follow the course through every checkpoint. Each lap shows the difference from your previous session best in seconds. A negative time means you improved. Recoveries invalidate the lap. Reset car restarts only your run and keeps your records. Restart in the pause menu clears both drivers' session times.

On supported Windows GPUs, the Path tracing setting applies to both split-screen views. Overlapping cars fade into a dithered silhouette in each driver's view. The shared garage and drag race use raster rendering.

On **Orange Autos Test Track**, hold accelerate and reverse together to stage both cars. Release reverse on green. In multiplayer you can use the full width of the strip and bump the other car. Each car brakes automatically after crossing the finish. Once both runs end, the results rank drivers by reaction time plus quarter-mile time and show 0–60 mph, eighth-mile time, and finish speed. Unfinished runs time out 60 seconds after green. Player 1 can press **Enter** or **A** after the result for a rematch.

## Car customization

Gale, SlimRider, and Slim Cruiser offer an Orange Autos turbo diesel swap. Slim Cruiser can also take a 431 hp Joeltech 3.0 L turbo inline-five. Maelstrom's swap is a 67 hp Morris Minor inline-four. Each car's setup is saved when you leave the garage.

Drag the preview or use the look controls to orbit the car. The default look controls are the right stick or **I**, **J**, **K**, and **L**.

![Path-traced Slim Cruiser garage preview with teal paint, a Joeltech inline-five, and power and torque curves](screenshots/ui/garage.png)

Hold **Z** or click and hold the left stick to disengage the clutch. At a stop, hold **W + S** or both triggers to stage launch control. Keep accelerating and release reverse to launch. In the Maelstrom, hold the clutch and throttle to spool the turbine with both electric axles disengaged. The upward jet adds downforce and a little forward thrust, even while braking.

Click **Drive mode** in the HUD, press **V**, or click the right stick to cycle modes. Street and Comfort enable traction control, stability control, and ABS. Track keeps ABS active. Derelíct and Off disable all three. The stock Maelstrom starts in Street, can run on its electric motors alone in EV, and spools the turbine for extra downforce under braking in Track (Aggressive).

In Derelict Camp, aim a nearby exhaust outlet at the grass to see it bend. Gasoline cars spit flames on high-RPM shifts under throttle. Floor the diesel from low boost to roll coal, and watch the boost gauge as the turbo spools.

## Dustline Oval

Four gaps in the outer wall lead onto the sand. Look for teal and white posts near both ends of each straight. Enter through the same gaps to get back on track. Follow the checkpoints in order for a timed lap.

On Windows and in the browser, the High graphics preset adds asphalt aggregate, tire wear, sand ripples and textured trackside surfaces to both desert tracks.

![Gale at the Dustline Oval starting gantry](screenshots/dustline.png)

## Orange Autos Test Track

Choose **Play** and select **Orange Autos Test Track** for a solo quarter-mile run. Hold Accelerate and Reverse together to stage. Keep both held through the three amber lights, then release Reverse on green. With default keyboard controls, hold **W + S**, release **S**, and press **R** to retry. An early release or leaving your lane invalidates the run.

The timer shows your reaction to green separately from your elapsed time over 402.336 m. At the finish the car brakes automatically and the timer locks in both times, your 0–60 mph time and finish speed. This course uses the raster renderer.

![Gale staged at the Orange Autos Test Track starting lights](screenshots/orange-autos.png)

## MMORP Zone

Choose **MMORP Zone** in Map Select to race a banked circuit suspended in aquamarine, lime, blue, and purple volumetric clouds. Original MMORP characters drift around the course. If you drive off the edge, the car falls and the screen fades to black before you reappear on a nearby stretch.

![Path-traced MMORP Zone with a Gale on the suspended road, a floating MMORP character, and colored volumetric clouds](screenshots/mmorp-zone.png)

MMORP Zone and Dustline Oval run as unlimited time trials. The HUD shows your last lap and fastest clean lap, and the game saves both between sessions. Drive through the start line to begin timing. Back across it and drive through again to restart. A lap with a recovery can count as your last lap, and the fastest lap requires a clean run.

## Autobahn

Choose **Autobahn** in Map Select for an endless four-lane highway raised above grassy hills with scattered trees. A concrete median and steel guardrails line the road. It starts at night with working headlights and street lamps. Press **N** to switch to daylight.

## Derelict Camp

Choose **Derelict Camp** in Map Select for an endless mountain road. It starts at night. **N** toggles daylight on the default keyboard layout.

Keep an eye on the campsites off the road. Slim occasionally wanders among the camp structures and keeps walking when you drive past.

![Dark-red SlimRider drifting on the Derelict Camp road with the splitter equipped](screenshots/slimrider-derelict-camp.png)
Wind-swept grass is sparse in the distance and fills in near the car. It recovers after the tires flatten it. On Windows, Automatic chooses a preset from CPU threads, system RAM, and graphics memory. WebGL defaults to Low.

Choose a graphics preset, scenery LOD, render scale, bloom, or track reflections under **Settings → Graphics**. Track reflections use nearby visible scenery and fall back to the sky and track colors. Headlights turn on at night, and rear lights cast a red glow when the car brakes or drives at night. With High scenery LOD, the landscape extends to 1.59 km and scattered grass to 315 m. The High graphics preset uses two 4096×4096 shadow maps for near and distant shadows.

![Graphics settings with Path tracing set to 4 samples](screenshots/ui/settings.png)

Derelict Camp generates its trees from the world seed. Nearby trees on Windows with Medium or High scenery LOD have curved leaf meshes, bark, and forked branches. Distant trees and the browser use lightweight foliage cutouts built around the same branches and canopy. With **Path tracing** enabled, canopy gaps are visible in reflections and leaves cast individual shadows.

## Windows path tracing

Set **Path tracing** to **1**, **2**, or **4 samples** under **Settings → Graphics** for multi-bounce lighting, reflections, and glass. Higher settings reduce noise at the cost of GPU time. Still car previews accumulate samples until the view or car setup changes. The mode uses DXR 1.1, Shader Model 6.6, and Win32 OpenGL texture sharing. The Windows build compiles its shaders with DXC when available. The game defaults to raster rendering and uses it on unsupported hardware and in the browser. The light transport is based on the [NVIDIA RTXPT Intro Sample](https://github.com/NVIDIA-RTX/RTXPT/blob/main/Docs/intro-sample.md).

Run `RacingGame.exe --path-tracing-smoke --gale` on a supported PC to check the five path-traced courses and compare Test Grid frame times at 1080p and 1440p.
