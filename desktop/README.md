# Sailing Simulator Pro on Unreal Engine 5

Launch **Sailing Simulator Pro** from Applications on Apple Silicon, or open `SailingSimulatorDesktop.uproject` in Unreal Engine 5.8.4 and select **Play**. **Coral Pass** starts under sail just offshore from Skipper Cay in an archipelago of forty islands. The `SeaTrial` map is also available in the Content Browser. Press **H** for the controls. The mouse stays visible while sailing.

| Control | Action |
| --- | --- |
| A / D or ← / → | Steer to port / starboard. Release to return the helm amidships. |
| C | Center the rudder. |
| W / S or ↑ / ↓ | Raise / lower throttle through neutral into reverse. With the engine off, start in the requested direction. |
| Space or the engine switch | Start / stop the engine. The lever keeps its setting. A neutral start gives 12% ahead. |
| Drag the throttle lever | Set power from full ahead to full astern while the engine is running. |
| Z / X, Y | Ease / trim the sheet, resume automatic trim with Y. |
| V or the view button | Cycle through chase, helm, orbit, and drone. |
| Mouse, middle button, scroll | Look around. Hold the middle button to check astern at the wheel. Scroll to zoom in exterior views. |
| R or double-click the scene | Recenter the current view. |
| P | Enter / leave a slow cinematic orbit. Drag or scroll to frame the shot. Click, Esc, or Tab to return to sailing. |
| World button or comma | Open world controls. Click a setting, or use Tab and Space. Escape or comma closes the panel. |
| H | Open controls. |
| Esc | Pause, go back one settings page, or resume from the voyage overview. |
| T | Leave or return to the helm. When secured to a pier, T returns you to the helm and casts off. |
| E at a berth | Step ashore from any direction, even when already tied up. T, starting the engine, or moving the throttle releases the lines. W / ↑ selects ahead and S / ↓ selects astern. Use the on-screen deck button to walk aboard while staying tied up. |
| WASD / arrows, mouse, Shift | Walk or swim and look around. Hold Shift to run (3.6 to 8.64 m/s ashore, 2.8 to 4.9 m/s on deck) or swim at 3.5× speed. Mouse sensitivity is shared between walking, swimming and the helm. Moving the mouse during a jump overboard takes over the view. |
| Space, C / Ctrl | Jump or swim up. Tap C or Ctrl to dive from the surface or from deeper wading water. Hold it to swim deeper. You can also dive by looking down and swimming forward. Ashore, tap C or Ctrl to crouch. |
| E, F away from the helm | Climb aboard at a stern step, retake the wheel, or pick up a nearby crab or find. F switches the dive torch on or off. |
| E beside a jet ski | Mount from the shore or water surface. While riding, hold W for gas, S to brake or reverse, A / D to steer, and press E to step onto a nearby pier or dismount at low speed in open water. |
| Q / N | Open the map. Drag to pan, scroll to zoom, click to mark a waypoint, and use Delete to clear it. R follows the player, and F fits the islands. |
| Tab | Open the 10 × 10 hold. Hover for details or select with the arrows. Enter performs the displayed action, X sells one, Shift+X sells a stack. Press 2 for the goods catalogue and 1 for the hold. |
| J / B, F / G at the helm | Sound the horn or ring the bell. Send a red or green signal flare. The camera frames the stern for ignition, follows its rise, and returns to the yacht. |
| M, O or 0 / Shift+O | Toggle sound. Select the next or previous radio station. The radio cycles through three SomaFM streams, the onboard shanty band, My music when tracks have been added, and off. |
| 1 / 2 / 3 / 4 | Trade winds / golden hour / squall / moonlight |
| L | Trigger a lightning strike during a squall |

Sound starts on. **M** and the sound button toggle it. The diesel, outboard and jet ski have separate loops. Their pitch and tone follow the load with a short delay. Wading splashes follow each footfall. A jump has one water entry sound. Swimming uses six alternating strokes for each combination of pace and depth. Stopping silences the strokes. The radio starts off.

Press **E** facing a nearby resident for a brief greeting. Pairs on the beach chat in English as they walk. Speaking to one of them interrupts the exchange. **People** controls voices and **Effects** controls footsteps. Walking and running each have six variations on ten surfaces, including separate dry sand, wet sand, shallow water, yacht deck and wooden pier sounds.

The [island audio masters and line list](../RawAssets/Audio/Island/README.md) are imported with `desktop/Tools/import_island_audio.py` in the Unreal Python commandlet. Run `Sailing.Audio.Footsteps`, `Sailing.Audio.ResidentSpeech`, `Sailing.Coast.PhysicalSurfaces` and `Sailing.Meridian.StreetLife` on Coral Pass with audio and graphics enabled.

**Esc** opens a voyage overview with a heading dial, sea conditions and yacht speed. While swimming it shows depth and remaining air. Use the section buttons or the arrow keys and **Enter** to navigate. **Resume** returns directly to the voyage from the menu or its settings pages.

In **Graphics**, each preset describes its effect. Press **P** or choose **Preview scene** to compare presets on the same paused view. **P** or **Esc** returns to Graphics. Output resolution and shading use the current display. **Sound** has a master switch and independent levels for music, environmental sounds and the motors. In **Sound → My music**, add files or a folder on your Mac. The library remembers the selected sources and plays MP3, AAC, M4A, WAV, FLAC and AIFF in place. Click a track to play it or select one with the arrows and press **Enter**. **Language** lists all thirty languages by their own names and can follow the system language.

Inventory holds equipment, both crab species and twenty goods in the same 100 cells. Cargo stacks contain up to 100 units. Shore crabs sell for 10 coins and seabed crabs for 30. Hover over a rendered thumbnail for the item's name, rarity, use and unit prices. The tank shows depth, remaining air and dive time. Look down at a textured find or crab within reach and press **E** when the collect prompt appears. Rocks and hulls can block the view. To recover a personal buoy, aim at it before opening the inventory.

Off the reef shelf, scattered plains carry occasional ordinary supplies. The hollows reach about 33 m and hold two salvage pieces each. The less common trenches reach about 42 m and hold one or two valuable finds. Four caves each hold a black pearl and a silver token. The first hollow is south of the starting reef, with a trench to the southwest and a cave farther south of the lighthouse. Moving out of range and back never refills a site during the voyage.

Browse the catalogue anywhere. At the Coral Pass quay, buy the selected good or refill an empty reserve cylinder for 70 coins. A full cylinder restores up to 35 percentage points underwater and leaves an empty in the hold. Crab rations grant 25% extra swim speed for 60 seconds spent swimming. Deploy a marker buoy from the water, helm or jet ski, give the site a name and return alongside to recover it with B in the inventory. Recipes are described in the item hints. The map shows the sailed track, shallow water, landmarks, ships and jet skis. The full map shows the waypoint, distance and bearing.

From half a metre below the surface in fair weather, a swimmer can see across the reef. Water colour and contrast depend on the distance to the seabed and on storm conditions. Underwater, the Saturn 3 ambience loops and three whale calls take turns with pauses. At the surface the recordings fade out, and the ambient loop pauses until the next dive.

Each island in Coral Pass has one jet ski at the shore. Another floats beside the harbour quay. The map marks their current locations. The water jet gives quick acceleration and stronger steering under power. The hull rises onto plane, banks into turns and leaves a narrow white wake. Release the gas to coast. Hold brake to slow down and then reverse. The yacht stays hove to while the skipper is away. Press **T** to return to the helm.

The ocean mesh, Chaos buoyancy and swimming share one wave spectrum and one clock. Each offshore wave has a second-order Stokes crest whose shape depends on its wavelength and amplitude. Bow impacts use the speed at which the hull crosses that moving surface. The speed of an individual water particle also accounts for its horizontal travel up or down the wave face. In storms and hurricanes, swell trains between 78 m and 224 m form groups. Shorter wind waves between 13.5 m and 48 m cross those groups and form breaking crests on their faces. The developed offshore spectrum has a significant wave height of 9.7 m in a storm and 13.2 m in a hurricane. When the player changes the weather, the sea takes tens of seconds to build or settle. Foam appears where the surface converges. In a storm, foam from the past two seconds lingers behind the moving crest and stretches into streaks carried by the wind and water. Spray blows clear of the crests. The long swell loses energy across island shelves and over the shallow coral beside the starting channel. The reef samples the same seabed shape used to build its mesh. Along each shore, water depth determines how fast a crest travels, how much it steepens and where it spills. The swash runs up the sand and leaves a darker strip as it drains. Around surveyed rock outcrops, a baked shallow-water cycle splits the crest at the rock face, carries bubbles down each flank, and exposes submerged ledges as the water drains. The yacht, each moving jet ski, the coastal tanker and the gas carrier leave transverse and divergent gravity waves. Length, beam and speed determine their spacing and spread. Propellers and water jets aerate the narrow path behind the stern. The unbroken waves on either side show up in moving reflections. Their inboard waves meet between the hulls, and the transverse wavelength lengthens with speed. The two bows throw spray independently when they enter a wave. Water leaves each bow with its impact speed, spreads in the wind and falls back into the sea. Each bow strike also deposits foam at the point of entry. The sheet fans outboard and aft, drifts with the wind-driven surface current, and drains into broken strands over the next eight seconds. Sheltered wave faces carry broader sky reflections between the whitecaps. Bow impacts and an overboard splash also send rings across the water.

Each bow sheds a short foam ribbon while cutting into a crest. Hard impacts add longer-lived fans. The water material folds the larger patches into filaments and leaves scattered bubbles as the film drains. In High and Ultra, individual drops separate from the bow spray and shore breakers, drift with the wind and fall back to the moving surface.

The loaded catamaran displaces 9.8 tonnes. Eight points under the two hulls measure the supporting water surface. Pitch and roll damping follow the rotation of the long swell. The bows lose headway when they meet a rising face. The working sail area and centre of effort decrease in a gale, with the shorter main and jib visible on the rig. The exterior camera clears incoming waves at its own position.

Holding a steering key moves the rudder from centre to full deflection. The helm targets a turn rate as well as applying rudder force, with authority at less than a knot under sail. The command follows sternway when the yacht drifts backward during a tack. Beside a pier, the shore guard leaves steering to the skipper. Rebound keeps the forward helm response until the skipper selects reverse. Propeller wash provides steering at low speed under power.

Two animated Fourier wave fields supply the smaller ripples that break up reflections. Each wavelength travels at its own speed. The wind-chop field also carries foam with the orbital velocity of the waves and lets it drain after a crest passes. This motion is baked into the same texture sample as the ripples. Nearby pixels reuse the ocean mesh’s long-wave slopes and evaluate the shorter waves individually. At grazing angles the material samples along the long axis of each pixel’s footprint, keeping the crosswise ripples visible in the sun path. At a distance, unresolved ripples broaden the reflected sunlight. Single Layer Water refracts the reef, sand channels, dolphins and sharks. A single 5.44 m reef shark cruises about 30 m from the yacht for 30 seconds. It takes five seconds to dive, spends a minute at depth and then rises again. The dolphin pod visits during the shark’s deep interval. Its slate back and pale underside use 4096 × 4096 colour and roughness maps.

One blue whale surfaces to breathe, showing its back and sometimes its flukes as it dives. A second whale breaches roughly every 35–55 seconds when there is a clear stretch of open water in view about 150–250 m away. Both whales choose routes that leave room for the full body at least 50 m from shore. The breaching whale accelerates from depth, rises and rolls in the air, then hits the waves on its flank. The impact raises a sheet of spray and leaves bubbles, foam and spreading rings. With sound on, the splash reaches the player from the point of impact after a short delay. Jumping overboard carries the skipper about 2 m underwater in open water and draws a plume of small and large air bubbles down with him. They rise, spread and pop at the surface.

In **World**, time of day and weather can be set independently or left to cycle automatically. **Clear** gives a trade wind. **Calm** gives light air and a low residual swell. Clouds, overcast, rain, downpour, storm and hurricane are also available. Rain moves with the wind, stipples nearby water and wets the sailcloth, deck and shore. Those surfaces dry gradually when the rain passes. Distant landmarks fade into the rain with increasing storm strength. The panel shows wind, wave height and frame rate. On the volcanic island, lava follows the ravines and ash rises from the crater in a locally ray-marched column.

At Light Cay the modeled light station includes a keeper’s cottage, gallery, glazing and Fresnel lens. Beyond the departure islands, the wreck of *The Siren’s Light* rests on a reef with its surviving sailor on the adjacent beach. Approaching within 120 m with a clear view of the rig adds **Pirate ship** to the voyage chart. The discovery is saved. A 176 m product tanker lies by the quay, and a 184 m LNG carrier lies beyond the lighthouse. Seven additional deep-water anchorages hold tankers, LNG carriers, and 146 m container ships off the outer cays and on each side of the volcano. The map marks all nine merchant ships. Their hulls block the yacht, chase camera and swimmer.

On approach to beaches or shallow coral heads, the yacht slows and turns toward navigable water. This works bow-first or in reverse. The reef shelf and coastal rocks can physically stop the hulls on contact. Steering toward open water gives you the helm immediately. If the hulls are already stranded, the yacht automatically refloats in clear water nearby, even with the engine off.

The volcanic island pairs surveyed Mount St. Helens relief with a matching aerial photograph. The terrain, coastal rock scans, and coconut groves use Nanite. The boat has clear coat, a sewn mainsail and jib, and a textured skipper. Terrain and rock textures include 4096 × 4096 surface maps. The distant sky uses 8192 × 4096 photographs. A small radiance map baked from the original HDR daylight exposure restores bright cloud edges in the sky and its reflection. Rebuilding this map with the source fetcher requires ffmpeg. [Asset credits](../public/models/README.md#unreal-engine-desktop-assets)

The coconut palms, coastal trees and jacarandas use downloaded models with 4K materials. Ferns and anthuriums grow on the sheltered slopes among patches of leaf litter. Leaves transmit sunlight, bend with the local wind and darken as rain accumulates. Coastal channel buoys retain their red and green marks and rock with the sea surface at their moorings.

The standalone preview and packaged game open in borderless fullscreen. **Output resolution** offers Adaptive, the display size and up to three smaller sizes. A fixed size preserves the display aspect ratio. On macOS, Ultra offers three shading modes. **Target 30 FPS** is the default when no mode has been saved. It varies the shading grid with GPU time while retaining detailed reflections and shadows. **Native shading** shades the entire selected size. **Target 60 FPS** prioritizes frame rate. These targets are independent of the frame limit. The game remembers the player’s choices. Instruments and menus use display resolution.

**Auto** and **High** use virtual shadow maps, TSR, Lumen indirect lighting and screen-space water reflections. **Ultra** adds full-grid Lumen reflections on Single Layer Water. The first translucent layer can reflect the scene in the detailed profiles. On macOS, Ultra Native requests hardware tracing when the RHI supports it. Target 30 uses software Lumen to keep the cost of animated vegetation bounded. On macOS, **Ultra → Target 60 FPS** uses cascades, TAA and screen-space water reflections. Low and Medium reduce shadow and reflection costs.

For repeatable lighting checks, pass `-SailingGraphics=4` with `-SailingWaterView=meadow -SailingWeather=golden`, `-SailingWaterView=grove -SailingWeather=day`, `-SailingWaterView=understory -SailingWeather=day` or `-SailingWaterView=island-houses -SailingWeather=overcast-dusk`. The replay option `-SailingShading=0` selects Target 30, `1` selects Native and `2` selects Target 60 without saving the choice. `-SailingCaptureNative` with both output dimensions takes precedence.

Use `-SailingWaterView=pier-waterline` to look along the gap between the catamaran and Skipper Cay's pier, 16 cm above the moving water. Compare the rails, the ladder and the reflection of the hull in daylight, then check clearance in a squall. With fixed 3840 × 2160 output, Ultra Target 30 starts with a 2560 × 1440 shading grid and full 4K reconstruction. Under sustained overload TSR can step down to 3200 × 1800 and then 2560 × 1440. The input stays at least half the TSR width and height. Target 60 keeps at least 1280 × 720 primary pixels. Frame rate can fall below the target in demanding scenes. For fixed-size frame sequences, check the `Replay output` log line for output, reconstruction and shading dimensions.

For a pier regression check in Coral Pass, run `Sailing.Meridian.PierImpact`, `Sailing.Meridian.DeckJump`, `Sailing.Meridian.SwimPassages`, `Sailing.Meridian.AutoMooring` and `Sailing.JetSki.Motoryacht` with `-SailingMeridianVolatile`. Jump sideways from the stern onto the timber, walk down the pier, then dive between the piles. The lungs and air bar appear when the swimmer's eyes are submerged. Use the `entry` replay with the HUD visible to check the icon.

Check the wash behind each propeller during the `turn` replay, the starboard stem in `bow-spray` and the draining foam at `strand`. For ground cover, approach the slope in `meadow` at a sprint. Grass fades out by 28 m in Ultra Target 60, 34 m in High and Auto, and 40 m in Ultra Target 30 and Native.

To regenerate the foam and spray textures, run `desktop/Tools/breaker_foam.py` with Blender's Python. Run `rebuild_coast_finishes.py` in Unreal with `SAILING_FOAM_ONLY=1` and `SAILING_REIMPORT_TEXTURES=T_BreakerFoam,T_BreakerSpray`. Use `SAILING_CRABS_ONLY=1` separately for the two crab materials. Their instance data carries the current and previous stride phase and weight for temporal reconstruction.

After editing a Pilot, Haus or Modern 15 shell or interior mesh, run `desktop/Tools/build_house_shadows.py` with Unreal Editor. It builds one opaque shadow section per mesh and keeps window openings clear. Check the first approach with `-SailingWaterView=island-houses -SailingWeather=overcast-dusk -SailingGraphics=4 -SailingCaptureNative`. Inspect the log for virtual shadow map overflow and confirm that the lamps still illuminate the blinds.

The camera meters a trimmed luminance histogram. Sun, sky and cloud lighting also affect near-field grass, branches and stones. Ground cover streams in 6 m patches, with extra density in Ultra. The yacht runs at 60 Hz with two rounded floats, a separate deck contact and eight water samples. The two aft samples determine propeller immersion independently. See the [Coral Pass rendering and physics checks](../docs/desktop/coral-pass-render-and-physics.md) for material rebuilds, repeatable shots and performance measurements.

**Tab** opens the inventory at the helm, while exploring, on the map and from the pause menu. Opening it from pause keeps the game paused and restores the same page on return. Choose **Controls → Keyboard and mouse** or press **H** in Controls for the grouped key guide. Close it with **Tab** or **Esc** to return. In **Map**, place a pin to preview the arrival surface and distance from the pin. The green ring marks the landing. Walkers arrive on clear ground or pier decking. Swimmers can land on dry ground or a pier and stay in the water for offshore pins. Fast travel costs 100 coins, and a 90-coin harbour ticket covers one paid crossing. Returning to the discovered marina or a cay where you completed a delivery is free. A new wallet starts with 1000 coins. Coral Pass saves the wallet during exploration. Travel takes the occupied vessel or, on foot and in the water, the skipper. Leaving the yacht cuts its engine. **Exit** in the pause menu quits the game.

Low aircraft pass every two minutes of game time. Every third pass is an aerobatic display. The other passes tow a banner. The aerobatic pilot draws a vertical loop in smoke and rolls on departure. Wingtip lights mark the aircraft after dark. The two propeller loops play on the World sound channel for the entire pass. Distance controls the level and radial speed shifts the pitch. At cruising altitude, the two contrails bend as the wind carries them sideways, then broaden and fade along their length. The volcano ejects glowing fragments every fifteen minutes of game time.

## Exploring the forty islands

Coral Pass includes the six original cays, the volcanic island and 33 islands to their north. Open the chart with **Q**. Press **F** to fit the islands or zoom in to distinguish the wooden piers, service markers and shorelines. The yacht starts under sail off Skipper Cay.

Accept a delivery at a harbour office. The chart marks it with an orange diamond and plots the course if you have no other pin. Sail out from a harbour, slow down within 30 m of the diamond and press **E**. Return to port and claim the reward at the office. Fast travel resets the voyage for the contract.

Press **E** near a pier to step onto clear boards at any speed or heading. The catamaran docks automatically when it has a safe route. If the route is blocked, it brakes and holds position. Once the lines are secure, press **E** at the gangway to step aboard or **T** to take the helm and cast off. Swimmers can climb the ladder at the end of the crosspiece.

Moon Shell has three furnished homes, Juniper Cay and Mangrove Key have two each. Face a door and press **E** from outside its swing to open or close it. Use the replay views `island-houses`, `juniper-house` and `mangrove-house` to inspect lighting. Use `yacht-shadow` in daylight to inspect the shadow on the water.

Press **I** in Coral Pass to open the Durianphone's 3×4 app grid. The weather strip above the grid also opens a forecast. Use the **arrow keys** to move focus and **Enter** to press. The mouse stays captured for free look. Clicks and scrolling have no phone actions. **Backspace** goes back or erases a digit. **Home** opens the grid and **End** shows recent apps. The bottom triangle, circle and square open Back, Home and Recent apps. The shortcuts **1–9** and **0** on the grid open Messages, Collection, Store, Map, Guide, Phone, Tasks, Weather, Camera and Gallery. **I** or **Esc** puts the phone away.

* Camera opens the full-screen first-person view. Use **WASD** to aim. **+/−** or the focused zoom button adjusts magnification from 1× to 4×. Use **Space** or the shutter to photograph the scene above water. Gallery opens a page of six photos. Select one to enlarge it, then use the side controls to browse. The HUD-free JPEGs at viewport resolution are in `Saved/PhonePhotos` under the game's saved data directory. Volatile sessions use a separate temporary album.
* Finance transfers credits between the wallet and a bank account. Transfers to game contacts are gifts. Choose the recipient with the arrows and **Enter** and review the amount before confirming. Purchases use wallet credits. The shipping stakes, resort and penthouse use the tower's prices and influence requirements.
* Trading offers a 2,800-credit tank with 50% more capacity. A reserve cylinder still holds the same volume of air. The port store remains separate.
* Transport registers a sports car, buggy, 4×4 or harbour launch. Pick up cars at the garage and the launch at the Shipwright Cay pier. Each vehicle has a one-time engine upgrade costing 20% of its purchase price, increasing forward acceleration or thrust by 15%.

The skipper raises the handset from the right pocket in 0.58 seconds and lowers it in 0.44 seconds. Press **I** mid-movement to reverse it. An outside yacht camera temporarily uses the helm eye and returns to the previous view when the phone is down. The thumb reaches for the selected control as the hand sways. The handset stays pocketed underwater. Submerging with the phone open dismisses it. Both hands are occupied during a ladder climb or mantle, so the phone is available again upon landing. The phone, rail and ledge grips share the finger, palm and sleeve geometry in `SailingHands.cpp`.

Press **+/−** on the map to zoom smoothly between the archipelago and local waters. The blue dot marks your position and the red dot marks the active pin. **Open chart** brings up the full navigation controls. Guide lists discoveries by habitat. Tasks shows inventory progress and the harbour contract. The dialler accepts number keys and **Enter**, or selection of a contact with the arrow keys and **Enter**. Rita (101), Lev (102) and Ina (103) give text replies about their orders. Calls stay inside the game and never charge credits or submit items.

**1–3** switch between Messages, Collection and Store outside the dialler. Select a row with the arrows and **Enter** or press **4–7** to send an order or make a purchase. In Collection, select a habitat or press **4–6** for a terrain hint on the base handset. The hint stays visible while you read. Orders have a one-time reward per customer and never expire. The order bonus is independent of the resale value of the items. Finds already in the hold count. The survey handset adds location hints and field reports (**I → 1 → 7**). Each pair of distinct journal entries, one coast type and one reef or deep type, pays 900 credits once. Earlier journal entries qualify, including finds you have sold or used in a recipe. Reports leave cargo intact. Four coast and three reef types earn 2,700 in reports. The fourth paid pair brings lifetime report earnings to 3,600, covering the handset price. With sonar fitted, open **Q** and select a yellow sonar contact to navigate there. Dive to the survey cache and press **E** within reach to collect its one-time recovery fee. An ordered launch appears by the pier on Shipwright Cay. The phone, wallet and completed orders are saved together. The starting wallet is available before a port visit.

### Field crafting

Press **E** or click briefly to collect a find. Dragging the mouse cancels the click. Buy supplies and refill empty cylinders at a shop, harbour office, shipyard or the Coral Pass quay. A full reserve cylinder gives up to 35 percentage points of air in one use. Above 65% air, the action shows the smaller gain and warns that the excess will be lost.

Open the inventory with **Tab**, switch to **Catalogue (2)**, select a recipe, and press **C** or click **Craft one**. No station, cooldown, or preparation is needed. Missing raw materials are listed beside the recipe. A marker buoy uses existing line and float if available, or assembles them straight from raw materials in the same action. Materials are only taken when the finished item fits, including slots just emptied by the craft. Crafted items do not grant discovery rewards or count as naturally found artifacts.

### Collection and rewards

Discoveries are credited when physically collected, never on buying or crafting the same type. The first of each type pays once and stays in the journal after sale or delivery. Finish sets in any order without a deadline:

| Habitat | Types available, with first discovery credits | One-time set bonus |
| --- | --- | ---: |
| Coast | Shore crab 100, driftwood 120, coconut fibre 120, sailcloth 140, salt 140, resin 190, cork 190, sea glass 280 | Any 4: 2,200 |
| Reef | Seabed crab 180, kelp 220, copper wire 240, empty cylinder 310, mother-of-pearl 420 | Any 3: 2,500 |
| Deep | Silver token 850, salvaged pendant 900, black pearl 1,200 | Any 2: 3,900 |

From 1,000 starting credits, the cheapest qualifying Coast set leaves 3,680; Coast and Reef leave 6,820; all three leave 12,470 before spending or optional orders. The store prices are 3,500 for the new handset, 6,000 for sonar, and 9,500 for the launch. These targets are choices, not cumulative purchase guarantees. Orders are a separate use for duplicates (400/700/900); a rare recovery site is not reset by a reload. Older saves retain inventory and wallet; prior untracked pickups are not inferred from their contents.

To exercise the phone without opening a real save profile, run `Automation RunTests Sailing.Phone` in Coral Pass with `-SailingMeridianVolatile`. For screenshots use `Sailing.Phone.Apps` and `Sailing.Phone.Display` with graphics enabled, `-SailingWeather=day` and `-SailingPhoneShots=/absolute/output/directory`. Set `-SailingAppsMotion=/absolute/output/directory` with `-UseFixedTimeStep -fps=30` to capture the app walkthrough frame by frame. The Reflection shot faces the reflected solar beam. Drawing and Stowing capture the wrist in motion. For a frame sequence run `Sailing.Phone.Pocket` with `-UseFixedTimeStep -fps=30 -SailingHelm -SailingPhoneMotion=/absolute/output/directory`. `Sailing.Phone.Reflection` checks the fraction of headings for a level camera.

The thumb uses fixed-length segments and shifts the grip for distant taps. `Sailing.Phone.HandReach` checks the reach grid and repeated taps. `Sailing.Meridian.HandView` captures the climb with the same screenshot option. Run `Sailing.Meridian.PierArrival`, `Sailing.Meridian.PierMantle` and `Sailing.Meridian.ShoreMantle` for traversal coverage. The phone and rail share a rigged, continuous hand. The game stages the weight and UV data in `desktop/Content/Coastal/Hands/Digits.bin` as UFS data. See [model credits](../public/models/README.md) for the Arunthayan source and licence. To regenerate from its 374,231,370-byte source, run `blender -b --factory-startup --disable-autoexec /path/to/Arunthayan.blend --python-exit-code 1 --python desktop/Tools/prepare_skipper_hands.py` from the repository root. This also extracts two masked 2048² hand maps from the 4096² body maps. Set `SAILING_REBUILD_HANDS=1` when running the Unreal editor with `-run=pythonscript -script="$PWD/desktop/Tools/phone_materials.py" -NullRHI -unattended`.

### Island residents

The 18 islanders in `Content/MegaIsland/People/Island` share two bind poses, Teo and Mara. Each skeleton has 72 clips in `People/Motion`. The fitted meshes include four LODs, relaxed finger poses, blink and speech shapes. The recorded voice envelope drives jaw movement and closes the lips during pauses. Individual phonemes are not tracked. The hidden skipper shadow and wreck survivor retain their original skeleton.

To regenerate from the repository root, use Blender 5.2, Python with NumPy, SciPy and Pillow, and Unreal Editor 5.8. The game loads the checked-in Unreal packages directly. No generator is needed at runtime.

1. Place [MPFB](https://github.com/makehumancommunity/mpfb2/tree/30c159e4632ce72a6c0c6ec9650987cf432608cc) at `desktop/Saved/IslandCast/mpfb2`. Unpack the [CC0 system pack](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html) into `desktop/Saved/IslandCast/system` with `clothes`, `eyes` and `skins` directly inside. The archive SHA-256 is `b542127a8e25547c7c29c19f2d1d2adb9a664c80396ecd694095dbc8028a0107`.
2. Run `python3 desktop/Tools/bake_island_fabrics.py` and `blender -b --factory-startup --python-exit-code 1 --python desktop/Tools/prepare_island_cast.py`. The roster and clothing palette live in `desktop/Tools/island_cast.py`. Keep the name and frame pairs in `SailingCrowdMotion.h` aligned.
3. Run `desktop/Tools/import_island_cast.py` through the Unreal Python commandlet. This writes the actual Unreal reference poses to `desktop/Saved/IslandCast/rigs.json`. Build both frame owners before selecting individual meshes with `ISLAND_PEOPLE`.
4. Run `python3 desktop/Tools/bake_island_motion.py`. Set `MERIDIAN_MOTION_BAKE="$PWD/desktop/Saved/IslandCast/motion"` for the `desktop/Tools/import_meridian_motion.py` commandlet. Each gait uses the distance travelled per cycle in metres and fires two contact notifications.
5. Run `Sailing.Meridian.MotionLibrary`, `Sailing.Meridian.StreetLife`, `Sailing.Audio.ResidentSpeech` and `Sailing.Meridian.MotionActors` on Coral Pass with `-SailingMeridianVolatile`. Use `-MeridianMotionFrames=/absolute/output/directory -UseFixedTimeStep -fps=30` for the motion reel. Add `-MeridianLongWalk` for the 162-frame tracking shot or `-MeridianPortraits` for a close view of each face.

### Engine sound and phone assets

The engine channel controls the player's motors, both deep-water ships and each visible route boat. The latter emitters follow their vessels independently of island ambience. `Sailing.Audio.MarineTraffic` checks the spatial voices, distance and depth rolloff, and engine mute. Use fresh volatile sessions for `SailingProbe.VesselSideBoarding` and `Sailing.JetSki.Motoryacht` to check the outboard and diesel at the helm.

To reimport the 48 kHz mono effects in `RawAssets/Audio/Coastal`, run the Unreal editor on this project with `-run=pythonscript -script="$PWD/desktop/Tools/import_coastal_foley.py" -NullRHI -unattended`. This also sets looping, inline loading and virtualization for all five motors. Run `Sailing.Audio`, `Sailing.JetSki.Voyage` and `Sailing.Wildlife.WhaleBreach` with graphics and audio enabled.

The cooked phone mesh, glass and art are included. To regenerate them, run Blender with `--factory-startup -b -P desktop/Tools/prepare_phone.py -- /path/to/durianphone_i_-_a_phone_concept.glb`, then `yarn node desktop/Tools/phone_art.cjs` and the Unreal editor with `-ExecutePythonScript="$PWD/desktop/Tools/import_phone.py" -NullRHI -unattended`. Set `SAILING_PHONE_ART_ONLY=1` for the icons and background alone. Set `SAILING_REIMPORT_MESHES=Durianphone` to replace an existing mesh. Keep CPU access enabled on the mesh. The perspective pass renders the static mesh and articulated hand together in a depth buffer. The screen slot carries the live app texture and reflections use the weather actor's direct beam. Rebuild only the finishes by running `desktop/Tools/phone_materials.py` in the Unreal editor.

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
