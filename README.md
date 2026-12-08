# MMORP Racer

A WIP multiplayer party racing game set in the MMORP universe. Planned targets are WebAssembly, Wii U, and native PC with advanced graphics.

The car and track screenshots below were captured on Windows with DXR path tracing at **4 samples per pixel**.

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

Gale, SlimRider, and Slim Cruiser offer an Orange Autos turbo diesel swap. Slim Cruiser can also take a 431 hp Joeltech 3.0 L turbo inline-five. Maelstrom's swap is a 67 hp Morris Minor inline-four. Each car's setup is saved when you leave the garage.

Drag the preview or use the look controls to orbit the car. The default look controls are the right stick or **I**, **J**, **K**, and **L**.

![Path-traced Slim Cruiser garage preview with teal paint, a Joeltech inline-five, and power and torque curves](screenshots/ui/garage.png)

Hold **Z** or click and hold the left stick to disengage the clutch. At a stop, hold **W + S** or both triggers to stage launch control. Keep accelerating and release reverse to launch. In the Maelstrom, hold the clutch and throttle to spool the turbine with both electric axles disengaged. The upward jet adds downforce and a little forward thrust, even while braking.

Click **Drive mode** in the HUD, press **V**, or click the right stick to cycle modes. Street and Comfort enable traction control, stability control, and ABS. Track keeps ABS active. Derelíct and Off disable all three. The stock Maelstrom starts in Street, can run on its electric motors alone in EV, and spools the turbine for extra downforce under braking in Track (Aggressive).

In Derelict Camp, aim a nearby exhaust outlet at the grass to see it bend. Gasoline cars spit flames on high-RPM shifts under throttle. Floor the diesel from low boost to roll coal, and watch the boost gauge as the turbo spools.

## Derelict Camp trees

Select **Play â†’ Derelict Camp** for the endless mountain road. It starts at night. **N** toggles daylight on the default keyboard layout.

![Dark-red SlimRider drifting on the Derelict Camp road with the splitter equipped](screenshots/slimrider-derelict-camp.png)
Wind-swept grass is sparse in the distance and fills in near the car. It recovers after the tires flatten it. On Windows, Automatic chooses a preset from CPU threads, system RAM, and graphics memory. WebGL defaults to Low.

Choose a graphics preset, scenery LOD, render scale, bloom, or track reflections under **Settings â†’ Graphics**. Track reflections use nearby visible scenery and fall back to the sky and track colors. Headlights turn on at night, and rear lights cast a red glow when the car brakes or drives at night. With High scenery LOD, the landscape extends to 1.59 km and scattered grass to 315 m. The High graphics preset uses two 4096Ã—4096 shadow maps for near and distant shadows.

![Graphics settings with Path tracing set to 4 samples](screenshots/ui/settings.png)

Export the three tree levels from Blender as `assets/camp-tree-lod0.glb`, `assets/camp-tree-lod1.glb`, and `assets/camp-tree-lod2.glb`. Use the same size and origin at the base of the trunk for all three, with **Y Up** and **Apply Modifiers**. Bake foliage to an embedded PNG base-color texture and use glTF alpha **Mask** for cutout branches. A missing level uses the next coarser mesh when available, or a cube tree. The browser build includes LODs 1 and 2. Rebuild to include new exports.

## Windows path tracing

Set **Path tracing** to **1**, **2**, or **4 samples** under **Settings → Graphics** for multi-bounce lighting, reflections, and glass. Higher settings reduce noise at the cost of GPU time. Still car previews accumulate samples until the view or car setup changes. The mode uses DXR 1.1, Shader Model 6.6, and Win32 OpenGL texture sharing. The Windows build compiles its shaders with DXC when available. The game defaults to raster rendering and uses it on unsupported hardware and in the browser. The light transport is based on the [NVIDIA RTXPT Intro Sample](https://github.com/NVIDIA-RTX/RTXPT/blob/main/Docs/intro-sample.md).

Run `RacingGame.exe --path-tracing-smoke --gale` on a supported PC to check all three courses and compare Test Grid frame times at 1080p and 1440p.
