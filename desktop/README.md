# Sailing Simulator Pro on Unreal Engine 5

Launch **Sailing Simulator Pro** from Applications on Apple Silicon, or open `SailingSimulatorDesktop.uproject` in Unreal Engine 5.8.4 and select **Play**. **Coral Pass** starts under sail in open water between a volcanic island and a lighthouse harbor. The `SeaTrial` map is also available in the Content Browser. Press **H** for the controls. The mouse stays visible while sailing.

| Control | Action |
| --- | --- |
| A / D or ← / → | Steer to port / starboard. Release to return the helm amidships. |
| C | Center the rudder. |
| W / S or ↑ / ↓ | Raise / lower throttle through neutral into reverse. W or ↑ also starts a stopped engine. |
| Space or the engine switch | Start / stop the engine. The lever keeps its setting. A neutral start gives 12% ahead. |
| Drag the throttle lever | Set power from full ahead to full astern while the engine is running. |
| Z / X, Y | Ease / trim the sheet, resume automatic trim with Y. |
| V or the view button | Cycle through chase, helm, orbit, and drone. |
| Left-drag the scene, scroll | Look around. Scroll to zoom in exterior views. |
| R or double-click the scene | Recenter the current view. |
| P | Enter / leave a slow cinematic orbit. Drag or scroll to frame the shot. Click, Esc, or Tab to return to sailing. |
| World button or comma | Open world controls. Click a setting, or use Tab and Space. Escape or comma closes the panel. |
| H | Open controls. |
| Esc | Pause, go back one settings page, or resume from the voyage overview. |
| T | Go over the side in first person. Press T again from anywhere to return to the helm. The yacht holds position. |
| WASD / arrows, mouse, Shift | Walk or swim and look around. Hold Shift while moving to go faster. The mouse is captured while exploring and released for panels. |
| Space, C / Ctrl | Jump or swim up. Tap C or Ctrl to dive from the surface or from deeper wading water. Hold it to swim deeper. You can also dive by looking down and swimming forward. Ashore, tap C or Ctrl to crouch. |
| E, F away from the helm | Climb aboard at a stern step, retake the wheel, or pick up a nearby crab or find. F switches the dive torch on or off. |
| E beside a jet ski | Mount from the shore or water surface. While riding, hold W for gas, S to brake or reverse, A / D to steer, and press E to dismount at low speed. |
| Q / N | Open the map. Drag to pan, scroll to zoom, click to mark a waypoint, and use Delete to clear it. R follows the player, and F fits the islands. |
| Tab | Open the 10 × 10 hold. Hover for details or select with the arrows. Enter performs the displayed action, X sells one, Shift+X sells a stack. Press 2 for the goods catalogue and 1 for the hold. |
| J / B, F / G at the helm | Sound the horn or ring the bell. Send a red or green signal flare. The camera frames the stern for ignition, follows its rise, and returns to the yacht. |
| M, O or 0 / Shift+O | Toggle sound. Select the next or previous radio station. The radio cycles through three SomaFM streams, the onboard shanty band, My music when tracks have been added, and off. |
| 1 / 2 / 3 / 4 | Trade winds / golden hour / squall / moonlight |
| L | Trigger a lightning strike during a squall |

Sound starts on. **M** and the sound button toggle it. The diesel, bell and horn use local recordings. The engine loop follows throttle and softens underwater. Footsteps shuffle the recordings from the web game and vary in tone with the surface and depth of the water. Their cadence follows the distance walked or run. The radio starts off.

**Esc** opens a voyage overview with a heading dial, sea conditions and yacht speed. While swimming it shows depth and remaining air. Use the section buttons or the arrow keys and **Enter** to navigate. **Resume** returns directly to the voyage from the menu or its settings pages.

In **Graphics**, each preset describes its effect. Press **P** or choose **Preview scene** to compare presets on the same paused view. **P** or **Esc** returns to Graphics. Output resolution and shading use the current display. **Sound** has a master switch and independent levels for music, environmental sounds and the motors. In **Sound → My music**, add files or a folder on your Mac. The library remembers the selected sources and plays MP3, AAC, M4A, WAV, FLAC and AIFF in place. Click a track to play it or select one with the arrows and press **Enter**. **Language** lists all thirty languages by their own names and can follow the system language.

Inventory holds equipment, both crab species and twenty goods in the same 100 cells. Cargo stacks contain up to 100 units. Shore crabs sell for 10 coins and seabed crabs for 30. Hover over a rendered thumbnail for the item's name, rarity, use and unit prices. The tank shows depth, remaining air and dive time. Look down at a textured find or crab within reach and press **E** when the collect prompt appears. Rocks and hulls can block the view. To recover a personal buoy, aim at it before opening the inventory.

Off the reef shelf, scattered plains carry occasional ordinary supplies. The hollows reach about 33 m and hold two salvage pieces each. The less common trenches reach about 42 m and hold one or two valuable finds. Four caves each hold a black pearl and a silver token. The first hollow is south of the starting reef, with a trench to the southwest and a cave farther south of the lighthouse. Moving out of range and back never refills a site during the voyage.

Browse the catalogue anywhere. At the Coral Pass quay, buy the selected good or refill an empty reserve cylinder for 70 coins. A full cylinder restores up to 35 percentage points underwater and leaves an empty in the hold. Crab rations grant 25% extra swim speed for 60 seconds spent swimming. Deploy a marker buoy from the water, helm or jet ski, give the site a name and return alongside to recover it with B in the inventory. Recipes are described in the item hints. The map shows the sailed track, shallow water, landmarks, ships and jet skis. A waypoint shows distance and bearing in the sailing HUD.

From half a metre below the surface in fair weather, a swimmer can see across the reef. Water colour and contrast depend on the distance to the seabed and on storm conditions. Underwater, the Saturn 3 ambience loops and three whale calls take turns with pauses. At the surface the recordings fade out, and the ambient loop pauses until the next dive.

Each island in Coral Pass has one jet ski at the shore. Another floats beside the harbour quay. The map marks their current locations. The water jet gives quick acceleration and stronger steering under power. The hull rises onto plane, banks into turns and leaves a narrow white wake. Release the gas to coast. Hold brake to slow down and then reverse. The yacht stays hove to while the skipper is away. Press **T** to return to the helm.

The ocean mesh, Chaos buoyancy and swimming share one wave spectrum and one clock. Each offshore wave has a second-order Stokes crest whose shape depends on its wavelength and amplitude. Bow impacts use the speed at which the hull crosses that moving surface. The speed of an individual water particle also accounts for its horizontal travel up or down the wave face. In storms and hurricanes, swell trains between 78 m and 224 m form groups. Shorter wind waves between 13.5 m and 48 m cross those groups and form breaking crests on their faces. The developed offshore spectrum has a significant wave height of 9.7 m in a storm and 13.2 m in a hurricane. When the player changes the weather, the sea takes tens of seconds to build or settle. Foam appears where the surface converges. In a storm, foam from the past two seconds lingers behind the moving crest and stretches into streaks carried by the wind and water. Spray blows clear of the crests. The long swell loses energy across island shelves and over the shallow coral beside the starting channel. The reef samples the same seabed shape used to build its mesh. Along each shore, water depth determines how fast a crest travels, how much it steepens and where it spills. The swash runs up the sand and leaves a darker strip as it drains. Around surveyed rock outcrops, a baked shallow-water cycle splits the crest at the rock face, carries bubbles down each flank, and exposes submerged ledges as the water drains. The yacht, each moving jet ski, the coastal tanker and the gas carrier leave transverse and divergent gravity waves. Length, beam and speed determine their spacing and spread. Propellers and water jets aerate the narrow path behind the stern. The unbroken waves on either side show up in moving reflections. Their inboard waves meet between the hulls, and the transverse wavelength lengthens with speed. The two bows throw spray independently when they enter a wave. Water leaves each bow with its impact speed, spreads in the wind and falls back into the sea. Each bow strike also deposits foam at the point of entry. The sheet fans outboard and aft, drifts with the wind-driven surface current, and drains into broken strands over the next eight seconds. Sheltered wave faces carry broader sky reflections between the whitecaps. Bow impacts and an overboard splash also send rings across the water.

The foam pattern uses grains one twenty-fourth of the previous size across waves and swash. The larger white patches still follow the breakers and wakes.

The loaded catamaran displaces 9.8 tonnes. Eight points under the two hulls measure the supporting water surface. Pitch and roll damping follow the rotation of the long swell. The bows lose headway when they meet a rising face. The working sail area and centre of effort decrease in a gale, with the shorter main and jib visible on the rig. The exterior camera clears incoming waves at its own position.

Holding a steering key moves the rudder from centre to full deflection. The helm targets a turn rate as well as applying rudder force, with authority at less than a knot under sail. The command follows sternway when the yacht drifts backward during a tack. Propeller wash provides steering at low speed under power.

Two animated Fourier wave fields supply the smaller ripples that break up reflections. Each wavelength travels at its own speed. The wind-chop field also carries foam with the orbital velocity of the waves and lets it drain after a crest passes. This motion is baked into the same texture sample as the ripples. Nearby pixels reuse the ocean mesh’s long-wave slopes and evaluate the shorter waves individually. At grazing angles the material samples along the long axis of each pixel’s footprint, keeping the crosswise ripples visible in the sun path. At a distance, unresolved ripples broaden the reflected sunlight. Single Layer Water refracts the reef, sand channels, dolphins and sharks. A single 5.44 m reef shark cruises about 30 m from the yacht for 30 seconds. It takes five seconds to dive, spends a minute at depth and then rises again. The dolphin pod visits during the shark’s deep interval. Its slate back and pale underside use 4096 × 4096 colour and roughness maps.

One blue whale surfaces to breathe, showing its back and sometimes its flukes as it dives. A second whale breaches roughly every 35–55 seconds when there is a clear stretch of open water in view about 150–250 m away. Both whales choose routes that leave room for the full body at least 50 m from shore. The breaching whale accelerates from depth, rises and rolls in the air, then hits the waves on its flank. The impact raises a sheet of spray and leaves bubbles, foam and spreading rings. With sound on, the splash reaches the player from the point of impact after a short delay. Jumping overboard carries the skipper about 2 m underwater in open water and draws a plume of small and large air bubbles down with him. They rise, spread and pop at the surface.

In **World**, time of day and weather can be set independently or left to cycle automatically. **Clear** gives a trade wind. **Calm** gives light air and a low residual swell. Clouds, overcast, rain, downpour, storm and hurricane are also available. Rain moves with the wind, stipples nearby water and wets the sailcloth, deck and shore. Those surfaces dry gradually when the rain passes. Distant landmarks fade into the rain with increasing storm strength. The panel shows wind, wave height and frame rate. On the volcanic island, lava follows the ravines and ash rises from the crater in a locally ray-marched column.

At Light Cay the modeled light station includes a keeper’s cottage, gallery, glazing and Fresnel lens. Beyond the departure islands, the wreck of *The Siren’s Light* rests on a reef with its surviving sailor on the adjacent beach. Approaching within 120 m with a clear view of the rig adds **Pirate ship** to the voyage chart. The discovery is saved. A 176 m product tanker lies by the quay, and a 184 m LNG carrier lies beyond the lighthouse. Seven additional deep-water anchorages hold tankers, LNG carriers, and 146 m container ships off the outer cays and on each side of the volcano. The map marks all nine merchant ships. Their hulls block the yacht, chase camera and swimmer.

On approach to beaches or shallow coral heads, the yacht slows and turns toward navigable water. This works bow-first or in reverse. The reef shelf and coastal rocks can physically stop the hulls on contact. Steering toward open water gives you the helm immediately. If the hulls are already stranded, the yacht automatically refloats in clear water nearby, even with the engine off.

The volcanic island pairs surveyed Mount St. Helens relief with a matching aerial photograph. The terrain, coastal rock scans, and coconut groves use Nanite. The boat has clear coat, a sewn mainsail and jib, and a textured skipper. Terrain and rock textures include 4096 × 4096 surface maps. The distant sky uses 8192 × 4096 photographs. A small radiance map baked from the original HDR daylight exposure restores bright cloud edges in the sky and its reflection. Rebuilding this map with the source fetcher requires ffmpeg. [Asset credits](../public/models/README.md#unreal-engine-desktop-assets)

The coconut palms, coastal trees and jacarandas use downloaded models with 4K materials. Ferns and anthuriums grow on the sheltered slopes among patches of leaf litter. Leaves transmit sunlight, bend with the local wind and darken as rain accumulates. Coastal channel buoys retain their red and green marks and rock with the sea surface at their moorings.

The standalone preview and packaged game open in borderless fullscreen. **Output resolution** offers Adaptive, the display size and up to three smaller sizes. A fixed size preserves the display aspect ratio. On macOS, Ultra offers two shading modes at 2560 × 1440 pixels and above. **Target 30 FPS** adjusts the scene’s shading grid using GPU frame times and spatially reconstructs the selected output size. **Native shading** shades the entire selected size. The game remembers both choices. Adaptive output can vary both grids. Instruments and menus use display resolution. The Mac renderer smooths sail and rigging edges with current-frame SMAA and composites the cloud layer against current scene depth.

**High** adds filtered sun shadows (cascaded on macOS and virtual on other platforms), Lumen bounce lighting and ambient occlusion, and detailed screen-space water reflections. A shallow bank of sea mist catches the low sun and takes shadows from clouds and foliage. The camera meters the whole frame. Rain lowers exposure while foliage and painted surfaces keep their colour, and bloom is limited to bright highlights. **Ultra** increases shadow and reflection detail, uses Lumen reflections on the water, and enables hardware Lumen ray tracing on supported non-Metal platforms. High and Ultra also use Nanite displacement on the volcanic island, parallax occlusion on harbor masonry, and subsurface scattering on leaves and the skipper’s skin. Press **P** for cinematic depth of field focused on the yacht. Low and Medium use simpler shadows and reflections from the captured sky. Adaptive resolution gives Ultra a 12 ms GPU budget. On Retina displays it adjusts shading and reconstruction independently to leave time for display compositing. An explicit frame limit takes priority. Boat physics runs at 60 Hz.

**Tab** opens the inventory at the helm, while exploring, and over the map or a paused settings page. Close it with **Tab** or **Esc** to return. In **Map**, place a pin to preview a safe arrival. Fast travel costs 100 coins, and a 90-coin harbour ticket covers one paid crossing. Returning to the discovered marina or a cay where you completed a delivery is free. A new wallet starts with 1000 coins. Meridian saves the wallet after the port is discovered. Travel takes the occupied vessel or, on foot and in the water, the skipper. Leaving the yacht cuts its engine. **Exit** in the pause menu quits the game.

Low aircraft pass every 36 seconds. A banner tow, an aerobatic display and a sightseeing flight take turns. The aerobatic pilot draws a vertical loop in smoke and rolls on departure. Wingtip lights mark the aircraft after dark. Each plays a recorded flyby on the World sound channel. The sound follows the aircraft, with the recorded peak at closest approach and quieter playback on wider passes. At cruising altitude, the two contrails bend as the wind carries them sideways, then broaden and fade along their length.

## Visiting Meridian Island

Open the Coral Pass chart with **Q** and use **F** to fit the archipelago. Meridian Island is north of the starting yacht. Follow the entrance buoys between the breakwaters, then turn in the marina to reach the eight numbered berths along the quay. The motoryacht 35 is tied to the side of the western guest pier facing the basin, near its outer end. M07 and M08 sit below Quay Arcade. The separate deep-water pier serves the cargo terminal.

Approach **M01–M08** parallel to the quay, below **1.3 knots**. Press **E** to secure the lines, then **T** to stand on deck. At the aft edge beside the floating pontoon, **E** crosses the gangway. Follow the ramp to Quayside Arcade and Marina Walk. To depart, cross back or return to the helm with **T**, then cast off with **E**.

To swim ashore, press **T** at the unmoored helm. Use **E** at the yellow-marked steel ladders on the concrete marina and cargo quays. At a low wooden pier, face the edge and press **Space**. The skipper grabs the edge and pulls up onto the boards, then returns to walking controls.

Use **E** at doors, lifts, residents and service counters. At the harbour office, accept a delivery, sail to the marked cay, slow down and press **E** to transfer the cargo. Return to the marina and visit the counter to claim it. The boatyard fits sonar to reveal underwater caches. The gallery exhibits your finds, the lounge recruits a captain, the garage lends a car for the ring road, and Meridian Tower offers waterfront projects and an observation deck. The port automatically saves earned coins, cargo, discoveries, contracts and route income locally.

Register a workboat at the boatyard to pilot the launch from the west pier. A licensed route with a hired captain runs on game time. Investment in the waterfront opens a survey terrace, a covered laboratory and a maritime gallery that you can visit on foot.

The yard also outfits a survey drone and a research submersible. Launch from the yard counter or walk to the sides of the yacht’s foredeck. Steer with **WASD**, change altitude or depth with **Space** and **C**, and use **E** at the survey diamond to record observations. **E** recalls the craft to the operator. The tower commissions four field reports across the harbour, ridge and outer reef. The garage also sells a dune buggy and a four-wheel-drive vehicle for unpaved terrain.

The lounge can staff four independent trade lines. Shares bought at Meridian Tower increase their receipts and put your company's emblem on the harbour office. The tower also offers East Beach Resort and a furnished penthouse overlooking the water.

The lounge offers a sealed salvage lot for 180 game coins every ten minutes of simulation time. Each lot contains a full reserve cylinder (60%), a silver trade token (30%) or a black pearl (10%). Recent openings stay in the auction ledger. Collecting three duplicate stamps earns a shell pendant at the same counter.

Watch the chart for floating cargo, temporary triple demand on a delivery route and a six-buoy night sprint. The sprint awards a purse and fits racing colours to the yacht.

Commission the expedition ship at the yard to use its bridge, working deck and slewing davit. Send your registered 4×4 to the cargo quay from the garage or drive it alongside. Press **E** at the davit to lift the car, steer the expedition ship from its bridge and use the davit again alongside a level quay to unload. The megayacht refit adds a forward hangar and a flight deck from which to launch the equipped survey drone.

The island layout is in `Tools/data/MegaIslandLayout.json`. To regenerate it, run Blender in background mode with `Tools/bake_mega_island.py` and `Tools/prepare_mega_models.py`, then run `Tools/build_mega_island.py` using the Unreal Editor’s `-ExecutePythonScript` option. The terrain, chart, marina wave attenuation and shore guard use the same baked survey. Run `Sailing.Meridian` in Unreal Automation with `-SailingMeridianVolatile` for the playable visit with an isolated wallet.

Run `Tools/prepare_meridian_streets.py` in Blender to extract the supplied road textures and bake the lawn blades. Import them with `SAILING_STREETS_ONLY=1` and `Tools/build_mega_island.py`. Both crossings use the boulevard's alignment for paint, curb ramps and pedestrian routes. The `meridian-crosswalk`, `meridian-lawn` and `meridian-conversation` replay views show the streets at walking height.

The sixteen downtown models are in `assets/mega-island/skyscrapers`. The plaza file contains the building shells from the supplied `Untitled.glb`. To prepare it again, run Blender in background mode with `--python Tools/prepare_meridian_plaza.py -- PATH_TO_UNTITLED_GLB PATH_TO_MERIDIAN_PLAZA_TOWER_GLB`. For a skyline-only rebuild, pass `-- --layout-only` to `bake_mega_island.py` and `-- --skyline-only` to `prepare_mega_models.py`. Run the Unreal import with `SAILING_SKYLINE_ONLY=1`, `SAILING_REBUILD_MERIDIAN_SURFACES=1` and the changed mesh names in `SAILING_REIMPORT_MERIDIAN`. To rebuild the modular cityscape source, run `yarn node desktop/Tools/prepare_meridian_cityscape.mjs <scene.gltf> assets/mega-island/skyscrapers/cityscape-tower.glb` from the repository root. The Shard is trimmed from its supplied London scan during Blender preparation. Use `-SailingWaterView=meridian-facade` for the London tower or `meridian-market-skyline` for The Shard from Market Street.

Meridian’s seven street models have 504 native motion sequences. The game blends between captured gestures and matches the walk cycle to walking speed. Prepared meshes and textures are in `assets/mega-island/characters/meridian`. To regenerate them from the originals, run Blender with `--disable-autoexec --python Tools/prepare_meridian_people.py -- --source ORIGINALS`. Import the meshes with `-ExecutePythonScript=Tools/import_meridian_people.py`. Run `Tools/prepare_meridian_street_motion.py BVH_CACHE BAKE_DIRECTORY` with NumPy and the pinned CMU recordings, then import the sequences with `MERIDIAN_MOTION_BAKE=BAKE_DIRECTORY` and `-run=pythonscript -script=Tools/import_meridian_motion.py`.

Smoke rises from the cargo warehouses, waves throw spray against the breakwaters and the boatyard welding bench casts flickering light. Braziers burn by the lounge and civic square. The freight van raises dust on the dry apron. Rain darkens paving, forms expanding rings and changes the spray behind tyres. For repeatable game captures combine `-SailingWaterFrames` with `-SailingWaterView=meridian-approach`, `meridian-marina`, `meridian-motoryacht`, `meridian-street`, `meridian-office`, `meridian-fire`, `meridian-yard`, `meridian-dust` or `meridian-rain`. Select the downpour with `-SailingWeather=Downpour`.

For native-resolution offscreen footage, add `-SailingCaptureNative -ResX=1440 -ResY=900` to the capture command. Gameplay benchmarks use the player's selected shading and reconstruction settings.

## Build and run on macOS

Run these commands from the repository root.

```sh
npm start            # Open the development preview and watch for saves.
npm run build        # Rebuild the Apple Silicon Shipping app and DMG.
npm run installapp   # Install the app from the DMG into /Applications.
```

The Zsh shortcuts `npm build` and `npm installapp` run the same scripts in this checkout. In another Zsh environment, load them with `source desktop/Tools/npm-commands.zsh`.

Saving C++ rebuilds the editor target and reopens the game. Saving an Unreal map, asset, or configuration file reopens the preview directly. The preview starts a fresh sailing session on reload and gives the game window keyboard and mouse focus when its viewport is ready. Press Ctrl+C to stop watching. Set `UE_ROOT` if Unreal is installed outside the default Epic Games locations.

The DMG is written to `desktop/Saved/Builds/Sailing-Simulator-Pro-macOS-arm64.dmg`. You can also open the image in Finder and drag the app to Applications. Use `npm start -- -SailingWeather=hurricane` for a hurricane preview. Weather names such as `calm`, `downpour` and `storm` start in the developed sea state. The `day`, `golden`, `night` and `squall` shortcuts also work.

For a repeatable gameplay capture, launch the player with `-SailingCapture="$HOME/Library/Containers/com.YourCompany.SailingSimulatorDesktop/Data/tmp/view.png" -SailingHideHUD -UseFixedTimeStep -fps=30`. The signed macOS player writes to its app container after seven seconds of sailing and exits. Add `-SailingWide` for the wider chase framing.

To measure real gameplay frame times, launch the player with `-SailingBenchmark="$HOME/Library/Containers/com.YourCompany.SailingSimulatorDesktop/Data/tmp/sailing.csv"`. The game warms up for at least five seconds and 120 frames, measures the next 600 frames by default, then writes the output dimensions, average FPS, median, p95, p99 and maximum frame times, and counts over 16.67, 33.33, 66.67 and 100 ms. Use `-SailingBenchmarkFrames=1800` for a longer run and `-SailingFrameTrace` to record per-frame thread and GPU timings beside the summary. Use `-SailingWeather=golden`, `day`, `squall`, or `night` to compare conditions at the same window size.

On macOS, use `open -nW "/path/to/Sailing Simulator Pro.app" --args …` to give the player normal foreground scheduling. To measure a 3840 × 2160 Metal surface on a smaller display, select the fixed UHD output in the benchmark profile and add `-RenderOffscreen -Windowed -ForceRes -ResX=3840 -ResY=2160`. The CSV reports both the mean shading percentage and the reconstructed output percentage. Screen presentation can be measured separately on a connected display.

On November 27, 2026 the macOS Shipping build averaged 47.4–52.3 FPS across ten Ultra scenarios on a 10-core M5 GPU with 24 GB of unified memory. Each scenario used a fixed 3840 × 2160 offscreen output, Target 30 FPS and 1,200 measured frames. Mean shading resolution ranged from approximately 832 × 468 to 1280 × 720 across the scenes. Of 12,000 frame intervals, 11,999 stayed within 33.33 ms. A further 3,600-frame sunset sail orbit averaged 47.1 FPS. Its slowest sequence of 30 frames ran at 35.2 FPS, and its longest individual frame took 61.1 ms.

On November 28, 2026 the Meridian Island Shipping build rendered each of the following scenes three times on the same M5, with 1,200 measured frames per run and adaptive shading at 3840 × 2160 offscreen output. Each timing column gives the median of the three runs. Eleven of the 14,400 frame intervals exceeded 33.33 ms.

| Scene | Average FPS | p95 frame time | p99 frame time | Approximate internal shading size |
| --- | ---: | ---: | ---: | ---: |
| Sailing into Meridian | 92.66 | 25.50 ms | 25.95 ms | 844 × 474 |
| City boulevard | 86.87 | 25.23 ms | 26.02 ms | 844 × 474 |
| Crossing in a downpour | 68.25 | 23.43 ms | 25.45 ms | 710 × 400 |
| Harbour office | 93.01 | 21.50 ms | 25.74 ms | 1219 × 685 |

Add `-SailingBenchmarkDive` to measure the same 600 frames underwater, or `-SailingBenchmarkAlongside` to start a few metres off the moored merchant ship and sail along its hull. The dive uses the normal overboard and dive inputs before the warm-up. For repeatable water views, use `-SailingWaterView=beach`, `sail`, `turn`, `entry`, or `shark` to watch the shoreline, a sailing wake, a powered turn, an overboard jump, or a surfaced dorsal fin. Use `waterline` for a close stern-quarter view of foam and spray with the engine off. The `dolphin`, `whale` and `distant-whale` views follow a visiting animal and begin recording when it reaches the surface. Use `-SailingWaterView=sail-orbit` to sweep the camera past both sails and hold it at each end. To record consecutive rendered frames, supply a writable directory with `-SailingWaterFrames` and a count with `-SailingWaterFrameCount`. Add `-SailingWaterJpeg` for faster high-resolution sequence recording.

Use `-SailingWaterView=sand` to stand on the sand with the first-person camera pitched down 45 degrees towards the incoming swash. `sand-rock` places the same standing observer beside a tidal rock. `sand-horizon` looks up from the first spot. Use `-SailingWaterView=strand` for a standing-height view across the wash on Long Cay. At High and Ultra, sections of the incoming crest roll forward, throw spray, and leave broken strands of foam. Ultra can draw six simultaneous curling sections and High can draw three. Suspended sand changes the colour of the breaker, and a draining film leaves a reflection on the damp beach. When wading, the skipper feels the horizontal water velocity at leg depth.

`-SailingWaterView=rockwash` frames a breaker at the exposed Long Cay headland from above. The water material and the buoyancy sampler read the same rock contours. The sandy foreshore slopes by 7.5 cm per metre before it blends into the deeper reef. The island mesh and breaker dispersion use this same cross-shore profile. The 64-phase shallow-water solve transports both water and foam across the surveyed bed. Incident swells split around exposed rock and draw water and residual foam back through the channels. After moving coastal rocks, run `Tools/bake_rock_surf.py` with the Unreal Editor’s `-ExecutePythonScript` to survey their heights and rebuild the static flow lookup. Then run `Tools/bake_rock_wash.py` with Blender’s Python to regenerate the animated `Content/Coastal/Surf/RockWash.rgba`.

The `shallow-dive` and `surface-reef` replay cameras show the same reef from 0.5 m underwater and from deck height. The `volcano` camera frames the crater, lava and lower slopes from offshore.

The marina and fairway have natural sediment relief, short algae and small bottom-dwellers. Offshore terrain supports larger limestone reef heads, branching corals and sponges. The port limits keep reef sharks seaward of the final buoyed approaches. To rebuild the life meshes, run `Tools/bake_seabed_life.py` in Blender and `Tools/import_seabed_life.py` in Unreal Editor. The `meridian-basin-bed`, `meridian-fairway-bed` and `ocean-bed-life` replay views follow the real collision floor.

Red crabs scuttle along the strand. Blue crabs live on the submerged sand and reef shelf. Both follow the ground and move away when approached. The `shore-crabs`, `seabed-crabs` and `merchant-wake` replay cameras follow a living crab or an underway ship in the level. Run Blender with `--background --python desktop/Tools/bake_crabs.py` to prepare both meshes and their textures for reimport.

To replay the lighthouse beach approach at full throttle, use `-SailingWaterView=shore-approach` with the same recording or benchmark options.

The `pirate` water view frames the yacht alongside the two masts of *The Siren’s Light*. The `castaway` view visits the sailor on foot with the wreck behind him. The `ship-shadow` view frames the shaded side of the anchored tanker. The `buoy` view frames the nearest channel marker and its moving waterline. The `canopy` view looks through the coastal woodland on Long Cay from walking height. Run `swift desktop/Tools/test_ship_shadow.swift` to render and check the tanker view, or pass a PNG from that daylight replay to check a packaged build.

Use `-SailingWaterView=flare` to capture the normal launch camera from its first frame. `-SailingWaterView=contrail` frames the airliner and its wake.

## Rebuild the source content

The included Unreal packages open directly. Run the following from the repository root to regenerate the source meshes for editing or reimporting.

```sh
python3 desktop/Tools/fetch_coastal_sources.py
yarn node desktop/Tools/unpack_mesh.mjs desktop/Saved/CoastalSources/HarborLighthouse.glb desktop/Saved/CoastalSources/LightStation.glb
yarn node desktop/Tools/unpack_mesh.mjs public/models/yacht-sailboat-pbr.glb desktop/Saved/CoastalSources/Yacht.glb
yarn node desktop/Tools/unpack_mesh.mjs public/models/trader-man.glb desktop/Saved/CoastalSources/Skipper.glb
/Applications/Blender.app/Contents/MacOS/Blender --background --factory-startup --python-exit-code 1 --python desktop/Tools/coastal_geometry.py
node -r ./.pnp.cjs desktop/Tools/bake_aircraft.mjs
UE_ROOT='/Users/Shared/Epic Games/UE5/UE_5.8'
PROJECT="$PWD/desktop/SailingSimulatorDesktop.uproject"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
"$EDITOR" "$PROJECT" -ExecutePythonScript="$PWD/desktop/Tools/create_coral_pass.py" -RenderOffscreen -unattended
```

The level script replaces actors tagged `CoralPassGenerated` and reuses existing textures, materials, and meshes. Set `SAILING_REIMPORT_MESHES` to a comma-separated list such as `Catamaran,CatamaranRig` after rebaking those meshes, or to `1` to reimport every mesh. To rebuild selected material graphs in place, compile the editor target and set `SAILING_REBUILD_MATERIALS` to their roles, for example `water,foam,ash`.

To regenerate the survivor, unpack `public/models/trader-pirate.glb` to `desktop/Saved/CoastalSources/Castaway.glb` with `desktop/Tools/unpack_mesh.mjs`. Run `desktop/Tools/prepare_castaway.py` in Blender, then `desktop/Tools/import_castaway.py` through Unreal Editor to reuse the existing StreetBase skeleton. Run `create_coral_pass.py` with `SAILING_WRECK_ONLY=1` to rebuild the ship, reef rocks, and survivor in the existing map.

To rebuild just the beach and reef finds and the bottlenose dolphin, run Blender in background mode with `--python desktop/Tools/bake_coastal_finds.py`. Then run Unreal Editor with `-ExecutePythonScript="$PWD/desktop/Tools/import_coastal_finds.py" -RenderOffscreen -unattended`. The mesh and material packages are updated in place. The downloaded source models are in `assets/coastal-finds`.

Run `bake_seabed.py` with Blender and `import_seabed.py` with Unreal Editor to rebuild the offshore terrain, caves, reef and island shelves. Changes to their shared depth profile in `seabed_relief.py` also require the Meridian terrain bake and import described above. The `reef-slope` and `trench-slope` replay cameras look down the slopes at the starting reef and South Cay. After baking the finds, crabs and channel buoy, `bake_inventory_icons.py` renders the equipment and cargo thumbnails. Run `import_inventory_media.py` with `SAILING_ICONS_ONLY=1` to refresh both inventory textures.

To prepare the coastal meshes again, run `desktop/Tools/prepare_coastal_models.py` in Blender with `--background --factory-startup --disable-autoexec --python-exit-code 1`. It reads the source archives from Downloads or `SAILING_DOWNLOADS`. Put `fern_02_alpha_4k.png` and `anthurium_botany_01_alpha_4k.png` beside the archives or in `SAILING_FOLIAGE_TEXTURES`. The leaf-litter normal map requires ffmpeg. Run `replace_coastal_models.py` with Unreal's `-ExecutePythonScript` to apply the models and ground finish to existing maps. Set `SAILING_REFRESH_COASTAL_MATERIALS=1` to rebuild the model materials.

To prepare the channel buoys from `ocean_buoy.glb` and `buoy.glb`, pass `-- OceanBuoy GreenBuoy` after the Blender script. This uses ffmpeg to resize their textures. Run `replace_coastal_models.py` with `SAILING_BUOYS_ONLY=1` to apply them at the existing moorings in Coral Pass and Sea Trial.

To rebake the advected shore foam, run `desktop/Tools/surf_transport.py` with Blender’s Python and rebuild the `water` material with `SAILING_REIMPORT_TEXTURES=VT_SurfTransport`. To rebake just the wind waves, run `desktop/Tools/ocean_spectrum.py` with Blender’s Python. Rebuild the `water` material with `SAILING_REIMPORT_TEXTURES=VT_WindChop,VT_Capillary` to import both updated sequences. To rebake the foam and spray textures, run `desktop/Tools/breaker_foam.py` with the same Python, then rebuild the `water,spindrift` materials with `SAILING_REIMPORT_TEXTURES=T_BreakerFoam,T_BreakerSpray`.

### World surface maps

The desktop maps use a streamed 4K surface library. Source images, artist credits, physical assignments and licenses are in the [surface catalogue](../assets/world-surfaces/README.md). The packaged game reads the local Unreal assets from `Content/WorldSurfaces`.

To regenerate the library, run `Tools/import_world_surfaces.py` with the Unreal Editor Python commandlet. `SAILING_WORLD_SURFACES=textures` imports the source files and checks their SHA-256 hashes. `materials` wires the maps into existing scenes and models. `verify` validates saved texture sizes, colour space, streaming, material inputs and mesh assignments. The default `all` runs all three stages. After a fresh procedural world rebuild, run the material stage against the regenerated models.
