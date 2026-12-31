# MAJOTO 0.9.9 · 3D game engine

[简体中文](README.md) · **English**

[Download for Windows](https://github.com/nikaitong-hiro/MAJOTO/releases/latest) · [MIT license](LICENSE) · [Data sources](NOTICE.md) · [Release process](Docs/Releases.md)

MAJOTO is a C++20 engine prototype for Windows x64 with a Direct3D 12 renderer, a native editor and a set of physics experiments. This repository contains the engine, tools, tests and sample data. The editor interface and most linked technical notes are in Chinese. This guide includes the Chinese menu labels so you can follow along.

[Quick start](#quick-start) · [Build from source](#build-from-source) · [Scene editor](#scene-editor) · [Physics lab](#physics-lab) · [Flight and world systems](#flight-and-world-systems) · [Development previews](#development-previews) · [Scope and limitations](#scope-and-limitations)

## Contributors

| Contributor | Work |
| --- | --- |
| [nikaitong-hiro](https://github.com/nikaitong-hiro) | Project founder and maintainer. Sets the direction for engine design. |
| **GPT-6.3Astra** | Helped write and revise engine code, write tests and prepare technical documentation. |

## What's new in 0.9.9

[VariantKeys](Engine/Core/VariantKeys.hpp) maps compact choices to stable keys for storage. Reordering a menu preserves the choice. Missing or ambiguous keys return an empty result so applications can keep the original save. [Tests](Tests/VariantKeysTest.cpp) cover permutations, gaps and invalid records.

## 0.9.8

[SlotRing](Engine/Core/SlotRing.hpp) finds the next eligible slot in a cycle of up to 32 positions. When capacity shrinks it preserves valid indices and moves overflow into the lowest free positions. [Tests](Tests/SlotRingTest.cpp) compare the results with linear search and check wraparound, empty sets, and shrinking capacity.

## 0.9.7

[VariantSet](Engine/Core/VariantSet.hpp) shares equipment choices across menus, hosts and replays. A byte carries up to four groups. Disabling an option preserves the other IDs. Invalid selections and extra bits are rejected. Applications own the schema version. [Tests](Tests/VariantSetTest.cpp) cover sparse options and wraparound.

## What's new in 0.9.6

[VoiceBus](Engine/Core/VoiceBus.hpp) resamples mono speech into 48 kHz stereo. It supports pan, priority, a short crossfade and automatic attenuation of other sounds. The application retains the samples. The audio thread needs no allocation. Run Audio.VoiceBus to verify block boundaries and interruptions.

## What's new in 0.9.5

[FreeAssembly](Docs/FreeAssembly.md) fits contact points to a group of meshes in a shared rest space. After release the parts move together under gravity, off-centre impulses and friction. Build it alone or exclude it from a project.

[WaterJet](Engine/Physics/WaterJet.hpp) keeps a 120 Hz discharge history. Water already in flight reaches the surface after the valve closes, and the wet patch dries over time. [SurfaceMixer](Engine/Physics/SurfaceSound.hpp) pans up to eight outlets relative to the listener. Each jet assumes a fixed downward launch speed, uniform gravity, a level receiving surface and a flight of at most one second. Run `Physics.WaterJet` to check pulses, shutoff, restore and stereo balance.

## What's new in 0.9.4

Tracks can brake independently. A reduced free-turbine model supplies drive power, and the optional [trackenergy module](Docs/TrackEnergy.md) measures drive work, external loads, slip, rolling resistance and braking over 200 ms of simulation time. It also builds as a standalone C++20 library. The [fixed-wing model](Docs/FixedWing.md) updates the neutral wing sections and leading-edge schedules of two aircraft.

## What's new in 0.9.3

The main and HDR targets support additive lighting effects. Opaque geometry can hide a glow behind a wall, and overlapping glows can add light without changing depth or destination alpha. See [graphics resource requirements](Docs/Contracts.md#图形资源).

### 0.9.2 · Instanced drawing

The Direct3D 12 renderer can now draw multiple copies of an indexed mesh in one call. Each copy has its own transform and tint. Use a shared instance buffer and select a range per draw to skip off-screen regions without uploading a new buffer. The GPU test checks the rendered pixels against individual draws and exercises invalid ranges. Existing single-mesh calls keep their defaults. Rebuild C++ clients after updating the RHI.

### 0.9.1 · Compressed textures

The Direct3D 12 backend now uploads BC1 textures and their mipmaps directly. GPU tests compare a rendered BC1 texture with an RGBA8 reference and check the size of a 12-level mip chain for a non-square texture. See [graphics resource requirements](Docs/Contracts.md#图形资源).

## Quick start

Download the Windows x64 ZIP and extract it to a writable folder. Keep `bin/Content` and `bin/Shaders` in place. Back up source projects and saves before opening an older project. You need a GPU that supports Direct3D 12 feature level 12_0. The Windows Graphics Tools debug layer is required for `--debug-gpu` and automated GPU tests.

| Program in `bin/` | What to try |
|---|---|
| `MAJOTOEditor.exe` | Edit the sample scene, wire up nodes and try the development assistant. |
| `MAJOTOGame.exe` | Press Space to start the rolling boulder. Walk across the bridge and test persistent road closures. |
| `MAJOTOFlood.exe` | Compare dam failure, bridge damage and sediment transport with and without a diversion channel. |
| `MAJOTOLab.exe` | Explore free fall, a pendulum, cloth and a one-dimensional pool. Use `--nuclear` for the nuclear physics demonstrations. |
| `MAJOTOAtlas.exe` | Browse Earth, settlements, major roads and a simplified solar system. |
| `MAJOTOTerrain.exe` | Walk through Yosemite Valley, try directional prefetching and restore your position. |
| `MAJOTOFlightTrace.exe` | Run repeatable flight cases and export CSV traces from the command line. |

To build and test the Release configuration, run `./Tools/Verify.ps1 -Configuration release` in PowerShell 7 from the repository root. See [Build from source](#build-from-source) for the prerequisites and individual commands.

## Development previews

Some controls refer to the separate *Witch Island* game. The standalone tools in this repository cover the engine experiments. Each link describes the setup and validation for that revision.

| Revision | Experiment |
|---|---|
| R19 | [GPU pressure solver and per-frame performance comparisons](Docs/PressureCompute.md) |
| R18 | [Local wind tunnel grid refinement and crosswind comparisons](Docs/FlowPatch.md) |
| R17 | [Aerodynamic loads at each wheel and suspension feedback](Docs/WheelLoads.md) |
| R16 | [Independent suspension, wheel and track boundary conditions](Docs/RunningBoundary.md) |
| R15 | [Moving-wall pressure transfer and fixed-trajectory tests](Docs/PressureTransfer.md) |
| R14 | [Moving walls and crosswinds at the far boundary during a test drive](Docs/MovingBoundary.md) |
| R13 | [Long crosswind runs and vehicle motion](Docs/GridStudy.md). In the 3D vehicle view, press Y for 192 ms and 960 ms statistics. Z reruns a 1,920 ms trial on different grids. In the Songling test drive tunnel, Z includes heave and rotation in the friction calculation. |
| R12 | [Wake and boundary sensitivity](Docs/VolumeWake.md). In the 3D vehicle view, W starts a 960 ms run, X changes the tunnel extent and E continues the calculation. In the test drive tunnel, Delete shows horizontal wind power. |
| R11 | [Reconstructing the hull from depth samples](Docs/DepthHull.md). M switches hulls in the T-64BV test drive tunnel. K compares them in the 3D vehicle experiment. |
| R10 | [Low Mach number correction](Docs/LoadStudy.md). Press M in the 3D gas experiment to switch solvers and A to compare loads over the same interval. V starts a 240 ms vehicle run. |
| R9 | [Moving surface loads](Docs/WallStress.md). The T-64BV tunnel computes surface friction and loads on both tracks. Page Down compares moving tracks, stationary surfaces and pressure alone. In the [3D flow lab](Docs/GasVolume.md), L changes the duration and P changes the initial velocity field. |

### R7 · Compressible flow

Open **3D 流** or run `MAJOTOEditor.exe --volume-lab`. The optional [gasvolume module](Docs/GasVolume.md) supports pressure and viscous loads, heated walls, three linked section views, two grid resolutions and standalone volume playback.

Open **2D 流** (labelled **气流实验** when 3D is disabled) or run `MAJOTOEditor.exe --gas-lab`. The standalone [gasflow module](Docs/GasFlow.md) provides an inviscid 2D grid, loads on stationary bodies and a shock tube comparison. Pause to change resolution.

## Flight and world systems

### 0.9.0 · Flight dynamics, equipment temperature and audio

- The fixed-wing integrator uses the SI load interface in `Engine/Physics/BodyLoads.hpp`. Forces use world coordinates. Moments and inertia use the principal body axes. Angular velocity is in rad/s. The moment arm starts at the current centre of gravity and ends at the point of application. The aircraft handles ground support, tyres and flight envelope limits.
- Each committed step samples the equipment. Wiring and devices each have a thermal capacitance. The heat inputs are AC and DC line losses and device dissipation. See [Flight systems](Docs/FlightSystems.md) for the Trident exercise, cooling and saves.
- Run `BodyLoadsTest.exe` and `FlightCouplingTest.exe` from the Release test directory. Give the latter a new output directory to generate CSV and 48 kHz stereo WAV files for individual engine shutdowns and restarts on five aircraft. Each record covers nine seconds. Shutdown occurs at second one and restart at second four in simulation time. Device buffering can affect playback timing.

### 0.8.36 · Airport editor

Select **东屿机场编辑器** or run `MAJOTOEditor.exe --airport`. The engine shows a plan view. The WI.48 game uses the same objects, properties and numerical graph for its `--airport-editor` 3D preview. The default source is `%LOCALAPPDATA%/MAJOTO/Projects/East36.mja`. Pass `--airport-source path.mja` for a separate project.

| Controls | Action |
|---|---|
| 1 / 2 / 3 / 4 | Select either edge light group, the main switch or the Trident radar. |
| Left / Right | Adjust the value. Brightness is a percentage. A value of −1 inherits the setting. |
| Up / Down, Page Up / Page Down | Adjust radar tilt and range. |
| E, I, F | Toggle the device, restore inherited lighting or test the main switch alone. |
| Space, period, G | Run or pause, advance one step, switch between nodes and curves. |
| F8 | Export the object ID, revision, step, frame interval and power for the last 600 frames. |
| F5 / F9, F7 | Save or load the source, or build and read back the matching MJB scene. Save before exiting. |
| Ctrl+Z / Ctrl+Y | Undo or redo. |
| A, Y, N, D | Rehearse a proposal, confirm, reject or disconnect. |

Pass `--airport-source path.mja --models path` to load model routing. Only M requests a service. Lighting uses the `material` route. The switch and radar use `scene`. The data category is `setting`. The paths are `Airport/3601`, `Airport/3602`, `Airport/3600` and `Airport/1256`. Lighting also requires read access to the main switch. A missing allowlist entry rejects the request. The model can propose bounded integer edits to the selected property and the associated switch.

`Editor.Airport` and `Editor.AirportUI` cover damaged packages, identity, dependencies, permission levels, offline permissions, single stepping and native controls. Run `MAJOTOEditor.exe --airport-check new-test-folder` to generate a project, a runtime package and three screenshots. This first format covers four objects on East Island runway 36. An MJB file stores changed settings and needs the corresponding game executable and scene assets.

### 0.8.35 · World time and state transfer

- `World/StepClock.hpp` consumes monotonic deltas in nanoseconds. It tracks wall time, the scaled target, committed 120 Hz steps and the substep remainder separately. A pause advances only wall time. Each `settle` call commits up to its limit. An unsuccessful step stays pending. A callback must commit state and events atomically before returning success.
- The default budget in `World/StepPolicy.hpp` is nine steps per frame. Six saturated frames without falling time debt lower the target by 0.1×, down to 0.4×. Thirty consecutive frames with spare capacity recover 0.05×, up to 1×. Developers can tune the policy. Away and offline time use their own WorldTime policies. Pausing does not trigger catch-up.
- Each subsystem maintains a cursor. The nearest complete constraint at project, scene, region, object or device level applies. The policy checks locks, dependencies, minimum node quality and supported levels. L0 disables the module, L1 approximates, L2 runs in real time and L3 uses high precision. A rejected switch preserves the previous configuration. Display load only affects display work. Choose the global mode while paused.
- `World.Settlement` covers 200 ms of debt, rate scaling, quality conflicts, offline policy and retries. Callers of `avionics::forecast` check power and transmitter state. Each solver defines its own levels and error comparisons.

In **可视化节点 → 数值图**, switch solver inputs, step, save or restore snapshots and inject a matrix fault. The dam experiment displays cumulative, current and longest consecutive threshold exceedance at the bridge. See [Numerical graphs and validation](Docs/PhysicsLab.md#数值图与验证).

### Optional modules and flight traces

- **0.8.33** registered dependencies and versions for 15 physics modules. The five configuration scopes support flight presets, explicit exclusions and dependency diagnostics. The full engine always includes the world module. Choose `radar`, `drill`, `full` or `custom`. The Windows package records the build in `Modules/`. See [Configuration and trimming](Docs/FlightSystems.md).
- **0.8.32** includes AC, RF and [fission, fusion and particle motion demonstrations](Docs/Nuclear.md) among the [15 optional modules](Docs/FlightSystems.md). Open the editor lab or run `bin/MAJOTOLab.exe --nuclear --view transport`. The documentation separates references from fictional game parameters.
- **0.8.31** supports [per-project module builds](Docs/FlightSystems.md). Weather radar, DC power, thermal calculations and engine audio are independent choices.
- **0.8.30** generates engine data from aircraft-specific tables and meshes. Each of five aircraft uses its own rated thrust or equivalent power. Rotor locations determine yaw moments. The Tu-95M treats each contra-rotating pair as one disk. See [Ratings, sources and limits](Docs/FixedWing.md).
- **0.8.29** adds a layered atmosphere, a supersonic pitot model, CAS, EAS, sweep-adjusted wave drag, and individual afterburner fuel consumption and thermal protection on two fighters. Run `bin/MAJOTOFlightTrace.exe --type mig25 --case air-wet > wet.csv`. Substitute `air-dry` or `air-cut` for comparison. The original `--check` suite covered 71 cases. See [FW8 cases and assumptions](Docs/FixedWing.md).
- **0.8.28** computes local lift increments and roll from five sets of measured control surfaces, wing sections and tails. Try `bin/MAJOTOFlightTrace.exe --type su27 --case section-combo > right.csv`. Use `a320`, `trident`, `mig25` or `tu95` for the same input. Compare 16 sections and three moments. The standalone engine uses generated tables. The game build checks the original meshes. See [Methods and data](Docs/FixedWing.md).
- **0.8.26** models two passenger zones, cargo holds and separate fuel tanks. Try `bin/MAJOTOFlightTrace.exe --type a320 --case forward > forward.csv` and compare `aft` at equal mass. Use `standard`, `light` and `full` for mass changes, or `transfer` and `reserve` for tank switching and depletion. See [Loading and dynamics](Docs/FixedWing.md).
- **0.8.25** adds independent throttles, engine failures, restarts, windmilling drag and yaw moments. Run `bin/MAJOTOFlightTrace.exe --type a320 --case left-out`. Other cases include `right-out`, `split`, `restore`, `corrected` and the Trident's `centre-out`. See [Airliner dynamics](Docs/FixedWing.md).

Run `bin/MAJOTOFlightTrace.exe --check` for all five aircraft. For a 120 Hz trace, run `bin/MAJOTOFlightTrace.exe --type trident --case pedal > trident.csv`. Use `a320` or `trident` with `pedal`, `bank`, `combined` or `crosswind` to examine [three-axis rotation, airflow coordinates and independent rudder control](Docs/FixedWing.md). These cases run without game assets. Flight assistance, control response and inertia are tuned for gameplay and are unsuitable for real flight operations.

## Rendering and terrain

The engine includes [portrait materials](Docs/Softbox.md) and [camera sampling](Docs/Lens.md). The following notes trace the rendering updates.

| Version | Feature |
|---|---|
| 0.8.23 | [D3D12 portrait reconstruction at MSAA sample positions](Docs/Lens.md) preserves subpixel HDR positions in layered depth of field. This reduces shimmer on hair cards and lashes. Studio lighting adds chin bounce, collar falloff and dyed hair tip response. |
| 0.8.22 | [Expression blending, bounce light and hair outlines](Docs/Softbox.md) combine vertex expressions before skinning and use local coordinates and light direction to draw fine contours along cutouts. |
| 0.8.21 | [Layered portrait depth of field](Docs/Lens.md) draws and filters the background separately. Aperture, framing and focus distance control blur. The subject composites by pixel coverage. |
| 0.8.20 | [Two-layer transmission](Docs/Transmission.md) depth-peels the two sheets nearest to the light, accumulates RGB transmission at the receiver and shades occluded hair rims. The single-layer path remains available. |
| 0.8.19 | [Four-tile local shadow atlas](Docs/ShadowAtlas.md) lets each nearby actor cast shadows. Bangs, eyes, cheeks and clothing respond to the current pose and light. Hand, atlas and sun depth maps can share a frame. |
| 0.8.18 | [Local shadows and alpha clipping](Docs/LocalShadow.md) in the RHI and D3D12 backend use animated geometry to cast shadows through gaps in hands and clothing onto faces and hair. |
| 0.8.17 | [Two-link arm solving and soft occlusion](Docs/ArmReach.md) let the hand and sleeve block side lighting as the arm rises, using existing meshes and textures. |
| 0.8.16 | [Local pose correction](Docs/LocalPose.md) deforms the mesh with the skeleton and updates normals from the deformation gradient. |
| 0.8.15 | [Character fill lighting](Docs/Fill.md) adds warm cheeks, fill on light hair and reflected background colour. |
| 0.8.14 | [Portrait sampling](Docs/Portrait.md) uses an HDR buffer at twice the width and height for post-processing. Reconstruction keeps the foreground focused. The same device can return to native resolution. |
| 0.8.13 | [Hair and cheek shading](Docs/Fibre.md) exposes C++ mesh and HLSL functions for deformed hair tangents and head-relative cheek shadows. |
| 0.8.12 | [Eye and hair lighting](Docs/Iris.md) identifies iris geometry from gaze deformation and adds paired catchlights, head-relative facial shadows and hair highlights. |
| 0.8.11 | [Flight weather](Docs/FlightWeather.md) adds repeatable horizontal gusts, low-level shear and timing of consecutive slow frames. Wind updates preserve ground speed. |
| 0.8.10 | [Spatial supersampling](Docs/Supersampling.md) renders world geometry at twice the width and height, resolves to the window, then draws instruments and text. |
| 0.8.9 | [Temporal stability and horizon coverage](Docs/Temporal.md) expose frame reversal statistics and a sea horizon coverage function for games and tests. |
| 0.8.8 | [Toon lighting](Docs/Toon.md) adds highlight compression, tonal transitions and outline coverage. |
| 0.8.7 | [Batch texture uploads and cached visibility](Docs/Visibility.md) support worker threads, cache invalidation and adjacent asset prefetch for outfit and character changes. See WI.14 `Source/Cast.cpp` for a game example. |
| 0.8.6 | [Directional visibility](Docs/Visibility.md) in EngineRenderer evaluates selected vertices at load time, including double-sided meshes with transparent holes. WI.13 uses it on hair and cheeks. |
| 0.8.5 | [Slope walking and contact](Docs/Terrain.md) use surface snapshots, two-leg IK and clothing constraints. EngineSurface accepts shoe centres and clearances for contact shadows. The standalone walk is first person. WI.12 shows a rigged example with 5 and F3. |
| 0.8.4 | [Regional terrain integration](Docs/Terrain.md) shares the camera, reversed depth, local shadows and horizon occlusion. Terrain limits the third-person camera. Grass and flowers occupy fixed cells and fade after roughly 15 m. |
| 0.8.3 | [Multisampling](Docs/Contracts.md) requests 4× MSAA for terrain. Use `MAJOTOTerrain.exe --samples 1` for raw edges or `--samples 2` to save memory. Startup reports the actual sample count. The editor valley uses post-process anti-aliasing. |
| 0.8.2 | [Terrain streaming](Docs/Terrain.md) is available from **地形试走** or `MAJOTOTerrain.exe`. Press 1, 2 or 3 for the valley overview, Glacier Point area or valley floor. Drag to turn, scroll to change elevation, use WASD to move, Space to jump, F5/F9 to save or restore and H to hide the interface. |

### 0.8.1 · Atlas and lab

In **核物理实验**, click **+8 秒** and switch between the detector, power station and microscopic tabs. Disable the heat source and advance time to observe residual heat and falling power output. These three exercises use fictional [game parameters](Docs/Nuclear.md).

In `MAJOTOAtlas.exe`, drag to rotate and scroll to zoom. B shows Beijing, Tab cycles through settlements, 3 returns to the globe, 6 selects Saturn and 9 selects the Moon. Earth and the simplified solar system use metres. The current orbital viewer has a minimum altitude of 40 km. The regional terrain viewer shares the world module and opens separately. See [Planetary data](Docs/Atlas.md).

## Dam breach experiment

Choose **河谷溃坝试验** in the editor sidebar and click **运行**. Water leaves the reservoir through the gate. When both dam sections fail, the flood reaches the bridge downstream. The experiment uses the current bridge threshold and node rules. Trial state stays separate from the source scene.

Pause to change precision, advance a single step, open or close the diversion channel and reset, save or restore a trial. The editor stores `dam-trial.fld` next to the scene. The standalone program reads the same format.

| Standalone controls | Action |
|---|---|
| Space / Enter | Play or pause / reset |
| M / N while paused | Switch precision / single step |
| T while paused | Toggle the side channel and reset |
| 1 / 2 / 3 / 4 | Overview / gate / bridge / overhead |
| R / B / H / F11 | Reset camera / change lighting / toggle shadows / toggle fullscreen |
| F5 / F9 | Save or restore `dam.save` beside the executable |

Launch with `--mixed` and press Space to try automatic switching. At step 240 the program pauses, switches to high precision and resumes. Twelve steps after the bridge breaks it switches back to real time in the same way. Saves preserve the schedule. Switching manually cancels it. Reset keeps the current manual mode or automatic schedule. If a switch fails, the trial pauses in the previous mode so you can resume or save. See [Inputs, error criteria and model limits](Docs/Flood.md).

~~~powershell
.\bin\MAJOTOFlood.exe --mixed
.\bin\MAJOTOFlood.exe --divert --precision --view 3
.\bin\MAJOTOFlood.exe --ticks 600 --capture impact.png --1440p --save bridge.fld
.\bin\MAJOTOFlood.exe --load bridge.fld --ticks 180 --capture downstream.png --1440p
.\bin\MAJOTOFlood.exe --project .\bin\Workspace\ValleyBridge.gpk --load .\bin\Workspace\dam-trial.fld
.\bin\MAJOTOFlood.exe --report --trace samples.csv > trials.csv
~~~

The `--view` values 0–3 correspond to keys 1–4. The `--ticks` argument specifies additional committed steps. A trial ends at 1,440 steps. Each report covers two terrain configurations and three solver sequences, yielding 8,646 samples including initial states. For custom saves, supply a package with the same bridge threshold and node graph. You can omit `--project` for the unchanged sample.

## Compare two bridge impacts

1. Open `MAJOTOGame.exe` and press Space. The boulder crosses into the eastern region at physics step 71 and hits the deck at step 72. Red and white barriers appear and twelve planks drop from the middle. Press Space to pause.
2. Press V for the bridge walk. Hold W to move forward and S to move back. The character stops at the barrier after the break. V returns to the free camera, which can pass through geometry.
3. Press F5 to save. Press L to leave the area, then L again to return. The bridge remains broken. Restart and press F9 to restore the damage without firing the break event again. The executable needs permission to write `valley.save` next to itself.
4. Press T to reset with an impulse threshold of 18,000 N·s. Replay the impact. The same impulse leaves the bridge intact. T restores 8,500 N·s. Select the saved threshold before using F9.

| Controls | Action |
|---|---|
| Space / Enter | Play or pause / reset |
| Left drag / right drag / wheel | Orbit / pan / zoom |
| WASD, Q/E, R | Move, change elevation, reset camera |
| C / H | Show collision geometry / toggle shadows |
| B | Cycle through daylight, backlight and wet conditions |
| V / L | Toggle walking / leave or return |
| F5 / F9 / F11 / Esc | Save / load / fullscreen / close this demo |

## Scene editor

1. Open `bin/MAJOTOEditor.exe`. Select **西岸桥墩** (west pier) on the left. Set X to `-3.75` on the right and press Enter. **定位** frames the selection. **复位** resets the camera. Drag the viewport to orbit.
2. Select **悬索桥** (suspension bridge) and set the impulse threshold to `18000`. Esc cancels numeric input. Ctrl+Z and Ctrl+Y undo and redo. The three sphere dimensions change together to keep the collider spherical.
3. Choose **试玩** to start an independent play world. Playtesting leaves player saves untouched. Use **暂停** and **继续** to control time. **重置** returns to the source document.
4. Click **保存** or press Ctrl+S to write `bin/Workspace/ValleyBridge.ge`. The editor loads it by default on the next launch. **生成运行包** writes `ValleyBridge.gpk` beside it and preserves the original sample package. With `--source`, the editor saves to the specified source and builds the package in that directory.
5. From the extracted directory, launch your edited level. Compare the moved pier and the intact deck after impact in play mode and in the game.

~~~powershell
.\bin\MAJOTOGame.exe --project .\bin\Workspace\ValleyBridge.gpk
~~~

The sample supports hierarchy selection, material editing, numeric transforms, rigid-body properties, node graphs, the assistant and playtesting. Bridge piers can move independently. They currently carry no structural load. Arbitrary object creation, deletion and three-axis dragging are still pending. Use a writable directory and preferably a desktop of at least 1280 × 800.

### Try the development assistant

1. In edit mode, open **AI 开发助手** and click **离线演练 / 换桥** at the lower left. The rehearsal uses a fixed proposal and makes no network requests.
2. The independent lighting change has already selected wet conditions. Review the bridge, materials, break threshold and C++ declarations. Confirm the group and return to the scene. The metal deck and cross braces survive the playtest.
3. Reset play mode. Press Ctrl+Z once to undo the bridge and C++ changes, then again to restore the lighting. You can also save, build the package and run the game as above.
4. Model connections are off by default. See the [assistant guide](Docs/Assistant.md) for project allowlists, one-time grants, two protocols, four task routes and C++ export.

### Edit the node graph

1. Open **可视化节点**. The default graph starts at **桥体断裂**. It reads the actual impulse into V0, tests the value, closes the road, checks player presence and raises a single alarm. The lower panel shows execution order, variables and outputs.
2. Click **预演事件** to inspect the path with a 14,355 N·s sample. Preview leaves the world unchanged and silent. **实际试玩** uses physical contact. Pause to inspect the path and click **重置** to resume editing.
3. Click a green or orange output and then a blue input. Right-click the output to disconnect. Orange indicates a false condition. Drag cards to rearrange them. Add nodes on the left. On the right, remove nodes, adjust variables and thresholds or configure event policies. Undo and redo apply to graph edits.
4. Connect **读取冲量** directly to **触发警报**. Impact now raises the alarm without placing a roadblock. Missing deck geometry still stops the walker. Click **保存**, return to the main viewport and choose **生成运行包** to use your graph in the standalone game.

A local alarm in an interactive window plays a single 0.55-second synthesized warning. Previews, hidden captures, loading, offline progress and distant updates stay silent. Offline progress defaults to off. Use `--offline-ticks` to opt into a repeatable offline run.

### Materials, characters and rendering passes

Select the bridge or boulder and open **材质预览**. Roughness ranges from 0.08 to 1 and metalness from 0 to 1. Changes affect every object sharing the material. Red marks +X and blue marks +Z beside the preview sphere. **GPU 计时** shows pass times and memory for the last completed frame. **日间** changes the environment.

In the standalone game, press V for the third-person bridge walk, W/S to move and C to display the capsule and scene colliders. The character uses 15 joints, quaternion interpolation, linear blend skinning and two-link leg IK. Movement is restricted to the bridge route. After a break, the walker stays on the nearest accessible side.

~~~powershell
.\bin\MAJOTOGame.exe --1440p --light day --capture day.png
.\bin\MAJOTOGame.exe --1440p --light backlight --capture sun.png
.\bin\MAJOTOGame.exe --1440p --light wet --capture wet.png
.\bin\MAJOTOGame.exe --material 12 --capture cedar.png
.\bin\MAJOTOGame.exe --walk 6.32 --save pose.save --capture pose.png
.\bin\MAJOTOGame.exe --character --load pose.save --capture restored.png
.\bin\MAJOTOGame.exe --1440p --light wet --profile wet.csv
~~~

The `--profile` run warms up for 30 frames and measures 120 frames. It records GPU timestamp differences and resource use per pass. Run it separately from `--capture`. The profiler disables vertical sync and waits for each frame to complete. Its results measure pass cost only. Interactive frame rate, display latency and the 60 FPS target require separate tests. Use `--size 1280x720` for capture size and `--exposure` for the exposure multiplier. Compare with `--no-aa`, `--no-water` or `--no-shadows`.

## Physics lab

Open `bin/MAJOTOLab.exe` or select **物理实验室** in the editor. Each run covers 240 committed steps, or two simulated seconds. Built-in data keeps the baseline independent of edits to the source scene. Free fall and the pendulum are on the left, an impulse fracture test is in the centre, cloth is on the right and a 1D shallow-water pool sits in front. Each demonstration uses its own display scale. Readouts use the solver's metric state.

In the editor, use **运行**, **暂停**, **单步**, **切至高精度** and **切至实时**. Pause before switching. In the standalone lab, press Space to run or pause, M to change precision while paused, N to step, Enter to reset and R to reset the camera. Both modes start from the same state. Real time uses 1/120 s substeps and 32 cells in the pool. High precision uses 1/480 s and 64 cells. These settings apply to the lab.

~~~powershell
.\bin\MAJOTOLab.exe --precision
.\bin\MAJOTOLab.exe --report
.\bin\MAJOTOLab.exe --capture sample.png --precision --ticks 61
~~~

Report timing covers numerical work and measurement. It excludes the window and rendering. See [Test procedures and error criteria](Docs/PhysicsLab.md). The lab currently prioritizes correctness for mesh and dynamic geometry uploads. The pool runs separately from the valley. Open-world performance validation remains pending.

## Reproduce a run

Run these commands from the extracted folder. Captures use a hidden swap chain and fixed physics steps at 120 steps per second. The offline command advances only the requested number of steps and starts no background service.

~~~powershell
.\bin\MAJOTOGame.exe --check
.\bin\MAJOTOGame.exe --capture before.png --ticks 71 --save before.save
.\bin\MAJOTOGame.exe --capture impact.png --load before.save --ticks 53 --save after.save
.\bin\MAJOTOGame.exe --capture restore.png --load after.save
.\bin\MAJOTOGame.exe --capture offline.png --offline-ticks 124
.\bin\MAJOTOGame.exe --capture control.png --strong --ticks 124
.\bin\MAJOTOGame.exe --capture bounds.png --collision --1440p
~~~

Use `--adapter` with part of a GPU name. The `--no-shadows` switch disables shadows. The `--yaw` argument uses radians. Default captures are 1600 × 900. The `--check` command checks the core library, shader containers and scene package only. Failures return a nonzero exit code.

## Build from source

Use Windows x64, the Visual Studio 2026 MSVC C++ tools, a Windows SDK with x64 DXC and CMake 4.2 or later. The project has been tested with CMake 4.5.2 and Windows SDK 10.0.26100.0. The engine and physics code are developed in this repository. Start in the directory containing `CMakePresets.json`.

~~~powershell
.\Tools\Verify.ps1 -Configuration all
~~~

This checks Debug, RelWithDebInfo and Release, then installs Release into `out/MAJOTO`. On a configured publishing workstation, add `-LocalOnly` to skip publication. A normal clone builds locally. You can also run individual steps.

~~~powershell
cmake --preset win64
cmake --build --preset release --parallel 8
ctest --preset release
cmake --install out/build/win64 --config Release
.\out\MAJOTO\bin\MAJOTOGame.exe
~~~

On a builder without a GPU, run the CPU subset with `ctest --preset release -LE GPU`. The tools, tests and importer live under `out/build/win64/bin/Release`. To customize the scene, work on a copy of `Content/ValleyBridge.ge` and substitute its path in the commands below.

~~~powershell
.\out\build\win64\bin\Release\MAJOTOEditor.exe --source Content\ValleyBridge.ge
.\out\build\win64\bin\Release\MAJOTOCook.exe Content\ValleyBridge.ge custom.gpk
~~~

## Scope and limitations

The valley bridge demo uses a simplified boulder impulse and a shader water surface. The dam breach demo uses a separate 2D shallow-water grid, erosion, deposition and horizontal debris feedback. Debris contacts the bed. Debris-to-debris collisions remain pending. Two downstream regions exchange boundary flux and stay resident in memory. General rigid-body collision, rope tension and multilayer breaking waves remain open work. C++ limits the commands that nodes can execute. Large-world testing, live model integration and final frame-rate validation remain pending.

Geometry and rendering live in `Engine/Renderer`. The hardware abstraction and Direct3D 12 backend live in `Engine/RHI` and `Engine/Backends/D3D12`. See `Engine/Scene`, `Engine/Assets`, `Engine/Physics` and `Engine/World` for scenes, resources, physics and persistence. Startup and input are in `Apps`. Tests are in `Tests`. See [Module contracts](Docs/Contracts.md).
