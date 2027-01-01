# Sailing Simulator Pro: repository guide for coding agents

This file is the repository-level operating manual for automated coding agents and human contributors. It applies to every file below the repository root unless a more specific `AGENTS.md` is added in a subdirectory.

Sailing Simulator Pro has two playable runtimes. The native desktop game is the Unreal Engine project in `desktop/`. The browser game is the React and Three.js application in `app/` and `src/simulator/`, built as a Cloudflare Worker for ChatGPT Sites. The runtimes have their own physics, rendering, input, and saves. Some source assets are shared. Identify the target runtime before changing code or choosing checks.

Use the codebase-memory graph to find symbols, trace callers, and read focused source snippets. Index this checkout if it has no graph. Use repository files directly for configuration, documentation, generated layouts, and working-tree changes the graph lacks.

## Finding 3D models

When the user asks you to find 3D models for Sailing Simulator Pro, look only for high-poly rigged source models with a file or source archive size of 100–500 MB. Exclude low-poly models. Select models with photorealistic materials. Verify polygon detail, the rig, source size, and the material maps needed for the surface, such as base color, normal, roughness, and metallic, before selecting a model. In the target runtime, check that reflections, roughness, and shadows match the real surfaces under scene lighting.

## Desktop game (Unreal Engine)

The desktop source of truth is [SailingSimulatorDesktop.uproject](desktop/SailingSimulatorDesktop.uproject), using Unreal Engine 5.8 (5.8.4 in the [desktop guide](desktop/README.md)). The game starts on `/Engine/Maps/Entry` for the title and save browser. `/Game/Maps/CoralPass` is the playable world and editor startup map. `SeaTrial` remains available for development. Packaging targets Apple Silicon macOS. The numbered sections below describe the browser runtime unless they explicitly name desktop.

### Desktop workflow

| Command or path | Purpose |
| --- | --- |
| `npm start` | On Mac, open the native menu, then build and watch the Unreal preview on voyage selection. Arguments bypass the external launcher. `npm start -- -SailingSkipMenu -SailingMeridianVolatile` starts isolated play. Elsewhere start web production. |
| `npm run build` | On Mac, cook and verify Shipping and create `desktop/Saved/Builds/Sailing-Simulator-Pro-macOS-arm64.dmg`. Elsewhere run the verified web build. |
| `npm run installapp` | Install the verified DMG in `/Applications`. |
| `npm run dev`, `npm run build:web`, `npm run start:web` | Explicit browser commands on every platform. |
| `desktop/Tools/macos.sh`, `desktop/Tools/watch.mjs` | Set `UE_ROOT` for nonstandard installs. Use `bash desktop/Tools/macos.sh compile-menu` for AppKit or `compile` for the editor. The watcher rebuilds `Source` and reloads `Config` and `Content` changes. Restart after launcher edits. `Binaries`, `Intermediate`, `Saved` and `DerivedDataCache` are generated. |
| `npm run localization:desktop` | Regenerate `desktop/Source/SailingLoadingScreen/Private/SailingLocalizationData.inl` for both menus and gameplay (30 languages). In Yarn PnP use `yarn node --import tsx desktop/Tools/localization.ts`. Edit `toolMessages.ts`, `voyageMenuMessages.ts` and Russian overrides in `meridianRussian.ts`, `portBalanceMessages.ts`, `missionRussian.ts` and `missionCardsRussian.ts`. |

### Desktop launch and saves

- `desktop/Launcher/SailingTitle.h` serves development `main.mm` and packaged `desktop/Source/SailingLoadingScreen/Private/Mac/SailingFirstMenu.mm`. Settings and Quit work before renderer startup. Keep the selected display covered until first draw. The watcher passes `-SailingLaunch=New`, `-SailingLaunch=Continue` or `-SailingLaunch=Load` once and waits for `Sailing preview window ready`. Import `Saved/SailingMenu.ini` outside volatile sessions. Preferences span voyages.
- `SailingLoadingScreen.cpp` gates Unreal startup via `WantsVoyageMenu()`. Capture, benchmark, automation, NullRHI, volatile and skip-menu runs normally bypass Entry. `-SailingMenuTest` forces it. Normalize Retina scale for Slate artwork in `desktop/Content/Slate/Startup`. `SailingLoadingMotion.mm` uses Core Animation through stalls and respects Reduce Motion.
- `SailingVoyageMenu.cpp` and `SailingVoyageMenuPaint.cpp` render UMG menus. Disable world rendering behind the title still. Restore gameplay cursor and frame cap on boarding. New resets vessel, wallet, hold and turnover without deleting slots. Continue uses the latest valid save. Load lists the autosave first, then manual saves by date, newest first. In pause `F5` opens Save, `F9` opens Load and `F10` returns to the title. Confirm manual replacement, deletion and unsafe discard.
- `SailingSaveLibrary.cpp` owns `Saved/SaveGames/Voyages/Voyage00.sav` (auto) and 01–50 (manual). `SailingSaveThumbnail.cpp` captures 320×180 previews. Show the new card after the asynchronous write commits. Preserve version, index and CRC checks, temporary writes and verified `.bak` recovery. Never rotate a broken primary over a valid backup.
- `USailingVoyageSession` survives `OpenLevel`. Keep its travel logic in `SailingVoyageSession.cpp`. `SailingVoyageState.cpp` validates and restores hull motion, helm, mooring, skipper, fleet, chart, weather, sea clock, port, inventory, turnover, finds and edited beaches. Replan docking against live traffic. Keep slot, world and port versions distinct. An empty library can import a valid legacy ledger into 00 at the starting pose without modifying the originals.
- In slot play `SaveEconomy` requests a world checkpoint. Direct sessions use the Meridian path, isolated by `-SailingMeridianVolatile`. Autosave after travel, docking, finds, transactions, five minutes of active play and before returning to title. Defer unsafe writes and retain requests arriving during capture or I/O. `USailingVoyageState::Safe` checks incapacitation, hull pose, flooding, grounding, refloat and physics state.

### Desktop source map

Paths in this table are relative to `desktop/Source/SailingSimulatorDesktop/`. Check current code before treating plans in `docs/desktop/` as shipped features.

| Files | Responsibility and constraints |
| --- | --- |
| `SailingTrial.cpp`, `SailingPhysics.cpp`, `SailingWaterMath.inl` | Yacht, sails, engine, Chaos buoyancy, shoaling and Kelvin wakes. Match CPU, mesh, shader and swimmer clocks and spectra. |
| `SailingWeather.cpp`, `SailingPlayerController.cpp`, `SailingDisplay.cpp`, `SailingDisplayUpscaler.cpp`, `SailingViewportClient.cpp` | Day cycle, histogram exposure, cloud lighting, rain, particles, bloom, display and capture. Check active settings after scalability loads. |
| `SailingExplorer.cpp`, `SailingBodyCollision.h`, `SailingPierLadder.cpp` | Probe floor after resolving swimmer position. Sweep for headroom and body clearance. Keep passages between piles and hulls swimmable. |
| `SailingHullComponent.cpp`, `SailingShoreGuard.cpp`, `SailingMooringComponent.cpp` | Rounded pontoons, raised bridge, CCD, fenders, gangways and docking. The 9.8 t yacht samples eight points at 60 Hz. Aft immersion controls propellers and rudder wash. Limit buoyancy and impact on contact. Preserve sternway, rebound and speed-dependent grip. Check each leg against boats and piles. |
| `SailingArchipelago.cpp`, `SailingIslandCoast.cpp`, `SailingIslandSettlements.cpp`, `SailingBayfront.cpp` | 33 surveyed cays, six original meshes and volcano. Shared CPU/GPU coast, piers, boats and three landmarks. |
| `SailingGroundCover.cpp`, `SailingMegaIsland.cpp` | Stream seeded 6 m cells off paths. Filter baked and planted trees against the shared grove boundary before `USailingTreeCollision` builds trunk and low-branch collision. Leave fronds, pebbles, shingle and approaches to piers, counters and houses clear. |
| `SailingCityLife.cpp`, `SailingCrowdMotion.cpp`, `SailingMeridianAudio.cpp` | Keep resident state independent of pooled meshes. Test Glass Cay's two-stop lift, moving floor and doors that reopen on obstruction. Preserve hinged doors and find keys in Moon Shell's Pilot, Modern 15 and Haus. Juniper and Mangrove houses are exterior-only. |
| `SailingSeabed.cpp`, `SeabedSites.inl`, `SailingFinds.cpp`, `SailingCrabs.cpp`, `SailingSharks.cpp` | Caves, salvage, seeded benthic instances and encounters. Share `Sailing::InPortWater` across habitats and shark exclusion. |
| `SailingPortEconomy.cpp`, `SailingPortState.h`, `SailingPortBalance.h`, `SailingWallet.cpp`, `SailingCargo.cpp` | Progress, transactions, prices, rewards, cargo, cash flow and migration. |
| `SailingMeridianInteraction.cpp`, `SailingMeridianFleet.cpp`, `SailingMeridianSurvey.cpp`, `SailingExpeditionShip.cpp` | Counters, vehicles, crewed routes, surveys and upgrades. |
| `SailingHandset.h`, `SailingPhoneInput.cpp`, `SailingPhoneDisplay.cpp`, `SailingPhonePhotos.cpp` | App state, focus, thumb, display and photos. `SailingPhone.cpp` handles orders and purchases. `SailingPhoneFinance.cpp` builds savings goals. |
| `SailingLocalMissions.cpp`, `SailingPortMissions.h`, `SailingMissionGuide.cpp`, `SailingOrderTarget.cpp`, `SailingChart.cpp` | Practice, contracts, mission pins, arrival previews and phone map. `SailingTrialHUD.cpp` draws bearings. |
| `SailingToolBelt.cpp`, `SailingHandTools.cpp`, `SailingToolHUD.cpp`, `SailingHands.cpp` | Wheel, models, optics and shared grips. `SailingSand.cpp` edits terrain, `SailingSandSpray.cpp` animates it. |
| `SailingPausePanel.cpp`, `SailingPauseVoyage.cpp`, `SailingPauseAudio.cpp`, `SailingDeckPanels.cpp`, `SailingInventoryActions.cpp` | Pause, graphics preview, audio, local music and hold. Sound starts on, radio off. |
| `SailingMarineTraffic.cpp`, `SailingWake.cpp`, `SailingHarbourFX.cpp`, `SailingVoyageSound.cpp` | Ships, wake history, harbour effects, spatial and body sounds. |
| `SailingPickup.cpp`, `SailingCollection.cpp` | Prefer direct visible-triangle hits over aim assistance. Exclude hidden finds and menu clicks. Track journal and trios. |
| `SailingJetSki.cpp`, `SailingJetSkiMotion.h` | Check waterline clearance in turns, side boarding, helm visibility and safe dismount. Show lungs and air only with eyes submerged. |
| `SailingFoamField.cpp`, `SailingSpray.h`, `SailingSpraySheet.h` | Bow ribbons, spray, propeller wash and foam deposition. |

### Desktop play and camera

- Start under sail off Skipper Cay. Press `E` at a service pier's seaward face for docking and shore access. Board via gangway or deck button. `T` retakes the helm and casts off. At the wheel `E`, engine start or throttle changes also release lines. `W/S` or arrows start in gear. Space retains throttle. Hold middle mouse to look astern. Comma or helm `Y` opens World. `Shift+Y` restores auto trim.
- Stabilize the helm before mouse look. Leave from the current eye pose and allow free look during the leap. Shift changes shore pace from 3.6 to 8.64 m/s, deck pace from 2.8 to 4.9 and swimming by 3.5×. Support look-down diving and explicit vertical input. Preserve deck momentum, standing headroom and hand, shoulder and body clearance on mantles.
- `USailingExplorer::StepWalk` uses actual ground/deck-relative travel. In `GetCameraView` ease dip and pitch per step, lateral shift and roll per pair (peak dip 1.45 cm walking, 2.61 cm running). Keep contacts, collision, pickup rays and other camera modes independent.
- Pause supports keyboard navigation, `H` help, graphics preview and separate audio levels. `Tab` opens the 100-cell hold over pause or chart and returns to the focused page. In Catalogue (`2`), `C` crafts one recipe including missing intermediates when possible. `Q/N` opens the chart, `F` fits 40 islands. Preview surface and offset. Walkers need clear ground or decking. Swimmers may arrive dry or afloat. Pay 100 or a 90-credit ticket. Returns to discovered harbour or completed deliveries are free.
- `E` talks to residents or picks up finds. A short empty-handed left click also collects. Drag cancels pickup. Preserve physical `I/U` on non-Latin Mac layouts.

### Desktop equipment and digging

- Hold `U` at the helm, on deck or ashore. Select by mouse, arrows or `1–3` and release. Release with no selection to stow. `Esc` cancels or stows before pausing. Clear tools on incompatible mode changes or opening phone, chart or inventory. Consume tool clicks before pickup.
- Select `1` and click to toggle 10× binoculars with bearing. Restore the previous view when stowed. With `2` aim the flare pistol skyward and click left for red or right for green. Fire from the barrel and keep free look. Helm `F/G` signals retain their camera. With `3` hold left click to dig sand within 2.85 m ashore. Block pier boards, rock and painted turf.
- After contact, finish the 0.8–1.1 s stroke even if stowed. Cut with the blade, grow the heap on impact and conserve volume through slumping. Track local water height, collision, traces and normals. Save settled heights even mid-stroke.
- Reuse refined triangles and painted masks. Preserve signed displacement in cm (`UV3.x`) and negative edit tag (`UV3.y`). `create_coral_pass.py` enables cooked CPU access on all six original cays. Test placed and generated islands.

### Desktop phone, chart and economy

- `I` draws in 0.58 s, stows in 0.44 s and reverses smoothly. Borrow the helm eye and restore the outside view. Stow underwater, on ladders and during mantles. Depth-test hand and case together. Keep live glass reflections tied to direct sunlight. Retarget taps with fixed thumb lengths and a sliding grip.
- Mouse controls free look. Ignore phone clicks and scroll. Use arrows, Enter, Backspace, Home and End to navigate. Grid `1–9` and `0` open Messages, Collection, Store, Map, Guide, Dialler, Tasks, Weather, Camera and Gallery. The 3×4 grid also offers Finance, Trading and Transport. Weather opens from the forecast strip. Calls to `101–103` give local replies. Prevent delayed taps from repeating immediate shortcuts.
- `+/−` zooms the phone map independently or the camera from 1× to 4×. Aim with WASD, shoot above water with Space. Save HUD-free viewport JPEGs to `Saved/PhonePhotos`, isolated in volatile runs. Gallery shows six per page. Unbind screenshot delegates.
- `I → 1 → 4–6` tracks missing shore crabs, glass or nacre, or submits a ready order once. Prefer available finds, then a beach for crabs or accessible shop for goods. Keep first-find and ready-order hints. Mission pins bypass click snapping, follow the objective and include vertical distance. Manual pins take over. Clear obsolete targets and previews together.

| Tasks (`I → 7`) | Progress |
| --- | --- |
| `4` Practice, `8` cycle | Start each separately. Save a photo (300), sail 250 m at helm (700) or dive to 3 m and surface (600). Ignore travel jumps and off-helm drift. Only awards persist. |
| `5` Delivery, `9` cycle | At the helm, approach within 58 m of a harbour pier, then sail beyond 88 m at over 1.3 m/s. Press `E` within 30 m at ≤2.2 m/s. Return to port and claim by phone or counter to unlock licence and free return. Fast travel during the trip resets it. Earn 3,200–6,800 plus up to 20% for speed and 750 per first round trip. |
| `6` Research | Four chapters alternate drone (left bow) and submersible (right). Direct players missing equipment to the yard. Keep 1,950 m range, 34/26 m target radii and required altitude/depth. Record and recall with `E`, file by phone. |
| `7` Sonar | Without sonar, open the offer. With sonar, track the nearest remaining yellow cache. Four pay 11,000 total. |

- Separate phone accept and claim actions from counter rows. Share `SailingPortBalance.h` quotes. Start at 1,000. Survey Phone costs 2,800, sonar 5,200 and Shipwright Cay launch 9,500. `I → 1 → 7` pays 750 per unused coast/underwater journal pair, including prior finds, without consuming cargo.
- The 16-type journal counts physical first finds. Coast/Reef/Deep require 4/3/2 types and pay 1,250/1,800/2,850 plus two influence. A separate saved trio counts distinct physical finds per batch. Deepest habitat sets base 360/540/750, plus 20% per completed set including one just earned, and one influence. Exclude purchases and crafting. Preserve rare-site keys.
- Finance categorizes turnover. Move legacy savings into the wallet once. Goals persist by key without locking cash. Include missing vessels in goals and apply refit and penthouse discounts at sale. Each staffed line has its own 360 s payout clock. A separate clock pays for research, shares and the resort. Combined maximum 2,400 per period. Preserve deadlines and roll back failed transactions.
- Trading's 2,200-credit tank adds 50% capacity with unchanged reserve volume. Transport offers one 15% engine upgrade per vehicle for 20% of price. See [recipes](desktop/README.md#field-crafting) and [economy study](docs/desktop/economy-balance.md).

### Desktop water, wakes and wildlife

- Chaos integrates at 60 Hz with `MaxPhysicsDeltaTime=0.4` (24 steps). Publish `WaterFrame` once post-physics from `GetPhysicsResultsTime_External()` before water and wakes. Hold the restored phase until the solver establishes its offset. Publishing per solver step can repeat or skip visible wave phases.
- Match CPU `WaterCoordinate` and triangle diagonals to the displaced mesh. The 128×128 near grid spans ±20.16 m, nine patches plus two eight-tile rings. Preserve edge stitching, `WaterSurface` and compatibility with shorter saved arrays.
- Sample both sides fore and aft, plus amidships on merchant ships. Ventilated intakes lose thrust. Preserve flight momentum, apply landing pressure once. Track hull contact separately from power. Coasting sheds waves and take-off leaves old waves propagating. Sample jumps and tight turns between regular samples. Reset slots on hull size changes.
- `SampleBowSea` combines passing wakes and swell before applying pier shelter once. Exclude own wake and impact rings from bow spray. Use relative crest speed per pontoon. Match pressure ridges, troughs, derivatives and trailing footfall ripples on CPU and GPU.
- Feed separate bows, propeller immersion and rudder angle into foam. Sample wet rails at 60 Hz. Carry release velocity, wind drag and gravity through overlapping spray. High and Ultra add fine droplets. Return spray to observer-centred foam ashore. Preserve jet wash shoulders. Reset interpolation on camera cuts while retaining hull history.
- `SailingWhales.cpp` predicts the view and checks swept lanes with `SailingShoreGuard.cpp`. Keep 50 m shore clearance swimming and 100 m for the entire breaching body. Require visible open water (66–112 s opportunities). Preserve fluke clearance, impact rings, foam, spray and delayed sound.

### Desktop rendering

- `SailingAirTraffic.cpp` staggers airliners at 2,700 and 3,200 m across resets. Pass `JetTrack` and `CrossingTrack` (position m, age s), `JetRoute` and `CrossingRoute` (horizontal velocity m/s, duration s) to `M_TradeWindSky`. Twin plumes merge, drift and dissipate in ~80 s by day. Check `Sailing.Voyage.LocalFlights`.
- Low passes every two minutes alternate two tows and one stunt with separate `M_DisplaySmoke` geometry. Move the banner with the aircraft, flutter locally with fixed UVs. Use `yarn node desktop/Tools/bake_aircraft.mjs --banner-only` (4096×1024), `SAILING_REBUILD_MATERIALS=flight_banner` and `SAILING_REIMPORT_TEXTURES=T_FlightBanner`. Track actual position and radial speed through loops.
- After `distant_sky()` edits use `SAILING_REBUILD_MATERIALS=distant_sky` via `rebuild_coast_finishes.py`. Check `-SailingWeather=day` with `-SailingWaterView=first-playable`, `contrail` and `contrail-wide`. For dotted longitude seams check `sky-seam`. Match shortest-angle UV gradients across `atan2` for daylight, gain, sunset and storm.
- Auto, High and detailed Ultra use TSR, virtual shadows and Lumen GI. Detailed Ultra adds Lumen water reflections. Mac Ultra `-SailingShading=0` selects Target 30 (default, software Lumen), `1` Native (hardware tracing when available), `2` Target 60 (TAA, cascades, screen reflections). Replay overrides are temporary. Separate shading, reconstruction and output. Adaptive modes release excess allocations. Target 30 can reduce TSR resolution. Keep bilinear final upscale and full-resolution HUD.
- On Metal refresh directional shadow pages each frame, cache local lights and disable `r.Shadow.Virtual.UseHZB` only in Native. Mac gameplay disables `r.VolumetricFog.Emissive` for scattering-only maps. Revisit for local or emissive fog. High/Ultra pools are 1,152/2,400 MiB.
- In Native hardware tracing check `Coastal hit shaders ready` from `PrepareCoastalHits` before play. Correlate initial stalls with Metal compiler and PSO logs. Wait for arrival geometry and lighting warmup while distant motion and audio stream independently.
- Compare foliage, rigging and foam with temporal filtering and `-SailingNoDenoise`. `M_CoastalDenoise` runs between tone mapping and Slate. Keep film grain and sharpening off. See [rendering and physics](docs/desktop/coral-pass-render-and-physics.md).

### Desktop residents and audio

- Match the [resident roster](desktop/README.md#island-residents) in `desktop/Tools/island_cast.py` and `SailingCrowdMotion.h`. The 18 meshes in `MegaIsland/People/Island` have four LODs and 27 facial morphs. Teo and Mara each own 72 clips. Keep the original skipper shadow and castaway rigs.
- With pinned MPFB and CC0 data in `desktop/Saved/IslandCast` run `bake_island_fabrics.py`, Blender 5.2 `prepare_island_cast.py`, then `bake_island_faces.py`, `bake_island_complexion.py` and `bake_island_weave.py`. Match expressions, lashes and hair in `island_portrait.py`, `island_fibres.py` and `island_groom.py`. Keep dermis, iris fibre and weave data linear.
- Unreal `import_island_cast.py` exports `rigs.json`. Import both owners before using `ISLAND_PEOPLE`. Use `ISLAND_GEOMETRY_ONLY=1` or `ISLAND_FINISHES_ONLY=1`. With `ISLAND_REUSE_MAPS=1`, check `ISLAND_REFRESH_COMPLEXION` and `ISLAND_REFRESH_FABRIC`. `relax_resident_meshes.py` and the Meridian street pipeline target legacy meshes.
- `island_capture.py` checks pinned CMU takes in `MERIDIAN_BVH_CACHE`. Run `bake_island_motion.py`, rebuild the editor, then `import_meridian_motion.py` with `MERIDIAN_MOTION_BAKE="$PWD/desktop/Saved/IslandCast/motion"`. `USailingMotionAuthoring::CommitPerformance` checks rate and keys. Preserve 60 Hz MTN2, 30 Hz legacy MTN1, recorder compression without frame stripping, stride speed and two contacts per gait. Check compressed stance drift, ankles, skinning and head acceleration.
- Run `import_island_audio.py` after Meridian routing. [Four voices](RawAssets/Audio/Island/README.md) have 69 takes each. Track 52 personal lines and 25 topics separately per resident. Greetings interrupt pairs. Diving stops speech. Rebuild `IslandArticulation.inl` with `bake_island_articulation.py` and recompile after audio edits. Match voice, subtitles, jaw envelope and lip timing. Check gaze and squint.
- The People slider controls speech and Effects controls footsteps. Player and residents share `GroundFootSurface` with separate shuffles, six takes per gait on ten surfaces. Use physical material overrides during streaming. Distinguish deck, pier, dry/wet sand and wading. Play one entry sound and alternate strokes by depth and pace only when moving.
- `import_coastal_foley.py` imports `RawAssets/Audio/Coastal`. Keep diesel, outboard, jet ski, tow and stunt loops inline and virtualized. `import_helm_media.py` owns horn, bell and atlas. Engine covers player, merchant and route vessels offshore. World covers aircraft. Base whale impact delay on skipper position. Filter underwater at 2.3 kHz.
- Stage `desktop/Content/Menu` as NonUFS for AppKit. After WAV edits run `import_menu_sounds.py` and cook `/Game/MenuSounds` for Master and Interface. Keep all three maps in `DefaultGame.ini`.

### Desktop asset pipelines

Use `desktop/Tools` from the repository root. See the [desktop guide](desktop/README.md) for full regeneration commands.

- `SailingArchipelago.cpp` defines active geography. Legacy layouts supply assets. For houses use `prepare_mega_models.py` and `build_mega_island.py`. After Pilot, Haus or Modern 15 edits run Unreal `build_house_shadows.py`. Preserve glass openings and check lamps through blinds. For skyline glazing edit `meridian_facades.py` and run `refresh_skyline_glass.py` to check bound slots, colour, roughness and specular.
- Run Blender `prepare_phone.py`, `yarn node desktop/Tools/phone_art.cjs` for `desktop/Art`, then Unreal `-ExecutePythonScript="$PWD/desktop/Tools/import_phone.py"`. Use `SAILING_PHONE_ART_ONLY=1` or `SAILING_REIMPORT_MESHES=Durianphone`. Preserve CPU access, `screen` slot and CC BY-SA attribution.
- Phone, ladder, mantle and tools share grips. Use Blender `prepare_skipper_hands.py` and Unreal `phone_materials.py` with `SAILING_REBUILD_HANDS=1`. Stage `Coastal/Hands/Digits.bin` as UFS. Exclude Arunthayan source and distribute the adapted hand only inside the game.
- Author maps and materials with `create_coral_pass.py` and `coastal_materials.py`. For rock surf use Unreal `bake_rock_surf.py` and Blender `bake_rock_wash.py`. Pair `bake_seabed.py` and `bake_seabed_life.py` with `import_seabed.py` and `import_seabed_life.py`. Shared depth changes require a Meridian terrain bake.
- For beach edits run `SAILING_BEACH_ONLY=1 "$editor" "$project" -run=pythonscript -script="$PWD/desktop/Tools/rebuild_coast_finishes.py" -NullRHI -unattended` using absolute paths from the rendering guide. Retain `desktop/Saved/CoastalSources/CoastalModels/materials.json` and maps. Include `M_CoastalGround`, `M_LooseSand`, `MI_OffshoreSediment`, `M_IslandTree02_1`, `M_JacarandaTree_2` and `M_CoconutPalm_0`. Preserve golden sand, dark wet band, distinct bed, veins, palm wood mask and rain/sun-dependent two-sided scattering.
- `SAILING_GROUND_LIGHTING_ONLY=1` refreshes ground and offshore lighting. Keep Clear Coat across shore. Use Default Lit sediment only if every transformed bound including cave roofs ends at or below −115 cm (`FullSedimentZCm`). Preserve rock slots, static switch and five sediment maps.
- `SAILING_REEF_ONLY=1` rebuilds `M_BenthicLife` and `M_ReefCoral`. Stream reefs to 156 m. Scale fades with view distance before culling (126/142 m for coral/limestone at unit scale). Keep grass and urchins local. Probe patch clearance and individual urchin hits. Check full shark and whale swim volumes.
- After moving baked trees refresh `T_GroveFloor` with `bake_grove_floor.py`. Match all 12 physical IDs across `DefaultEngine.ini`, `build_physical_surfaces.py`, `Content/Coastal/Physics` and footstep selection.
- For foam run Blender `breaker_foam.py` then the finishes script with `SAILING_FOAM_ONLY=1` and `SAILING_REIMPORT_TEXTURES=T_BreakerFoam,T_BreakerSpray`. Separate modes include `SAILING_CRABS_ONLY=1`, `SAILING_DENOISE_ONLY=1`, `SAILING_SURFACE_FILTERS_ONLY=1` and `SAILING_REBUILD_MATERIALS=water`. Match previous and current crab stride data.
- Match CPU and shader `PierTransfer` using survey blue (28 cm limit under timber). In Single Layer Water use foam for diffuse coverage, disturbance for roughness and specular attenuation, bubbles for scattering and extinction. Keep sediment under scene lighting for pier shadows.
- Import, bind and verify licensed 4K maps from `assets/world-surfaces/` with `import_world_surfaces.py` after material or world rebuilds. Maintain [model credits](public/models/README.md) and Meridian audio, motion and skyline credits in `desktop/Content`.

### Desktop verification

Run Unreal Automation on `/Game/Maps/CoralPass` with `-SailingMeridianVolatile` unless testing the menu. Inspect individual results even on exit 0. NullRHI skips `NonNullRHI` tests. Enable graphics and sound for visuals and playback. Run each probe in a fresh process, including `SailingProbe.FieldWalk`, `SailingProbe.FieldPickupInput`, `SailingProbe.VesselSideBoarding` and `SailingProbe.GlassCayWalk`.

| Change | Checks |
| --- | --- |
| Input, traversal, mooring | `Sailing.Controls`, `Sailing.Coast`, `Sailing.Yacht.HullContacts` and full `Sailing.Meridian` for boarding, mantles, swimming, lifts and transactions. `Sailing.Meridian.Visit` now checks route guidance and income. Scheduled events remain retired. |
| Menu | See [AppKit test](desktop/README.md#build-and-run-on-macos). Run `Sailing.Menu.Flow` without a map override with `-SailingMenuTest -SailingMeridianVolatile -SailingSaveProfile=<id>` (new alphanumeric ID, ≤64 characters). Test `-SailingLaunch=New` or `-SailingLaunch=Load`. Reuse the profile with `-SailingMenuResume -SailingLaunch=Continue`. `Sailing.Menu.Views` needs `-SailingMenuShots=<dir>`. |
| Saves | `Sailing.Controls.SaveLibrary` checks capacity and recovery. Run `Sailing.Saves.VoyageState` twice with a separate new `-SailingSaveProfile=<id>`. Add `-SailingVoyageReadback` on run two. Named profiles persist across volatile processes. |
| Tools | `Sailing.Controls.HandTools`, `Sailing.Coast.Sand` and `SailingProbe.Tools` (`-SailingToolShots=<dir>` or `-SailingDigFrames=<dir>`). Run `SailingProbe.SandPersistence` twice with the same fresh `-SailingSandTestProfile=<GUID>`. Add `-SailingSandReadback` on run two and optionally `-SailingSandDeep` for 300 strokes. |
| Phone and economy | `Sailing.Phone` (including `Sailing.Phone.OrderTargets`, `Sailing.Phone.MissionChart` and `Sailing.Phone.Practice`), `SailingProbe.Missions`, `Sailing.Cargo` and `Sailing.Craft`. Use `-SailingPhoneShots=<dir>` for `Sailing.Phone.Apps`, `Sailing.Phone.Display` and `Sailing.Meridian.HandView`. Run `python3 -B desktop/Tools/economy_balance.py --check` (Python 3.10+). Omit `--check` to regenerate after checking assumptions against C++. |
| Residents and audio | `Sailing.Meridian.MotionLibrary`, `Sailing.Meridian.StreetLife`, `Sailing.Meridian.MotionActors`, `Sailing.Coast.PhysicalSurfaces` and `Sailing.Audio` including `Sailing.Audio.Footsteps`, `Sailing.Audio.ResidentSpeech`, `Sailing.Audio.MarineTraffic` and `Sailing.Audio.AircraftPass`. Capture with `-MeridianMotionFrames=<dir> -MeridianMotion60 -UseFixedTimeStep -fps=60` or `-MeridianSpeechFrames=<dir>`. |
| Water | `Sailing.Sea`, `Sailing.JetSki`, `Sailing.Yacht`, `Sailing.Coast.WaterTiles`, `Sailing.Coast.SeabedLighting`, `Sailing.Seabed.Habitats` and `Sailing.Wildlife.WhaleBreach`. Check `wake-review`, `jet-wake` and `swash-walk` with `-SailingWaterView=<view> -SailingWaterFrames=<dir> -UseFixedTimeStep -fps=30 -SailingWaterFrameCount=195`. Check `clock.csv` for ~0.03333 s steps in `sea_s` across cuts. |

### Desktop captures, performance and shipping

- Verify bindings in a fresh Unreal Python process with `SAILING_WORLD_SURFACES=verify` and `import_world_surfaces.py`. Match Skipper Cay with `-RenderOffscreen -SailingWaterView=island-beach -SailingWeather=day -SailingGraphics=4 -SailingShading=0`. Check `grove`, `understory`, `shore-walk`, `island-houses` at overcast dusk and `pier-waterline` in day and squall.
- Other views include `meridian-facade`, `meridian-underpier`, `plaza-dive` (90 frames at 30 fps), `meridian-basin-bed`, `meridian-fairway-bed` and `ocean-bed-life`. Use `-SailingCaptureNative` for requested resolution.
- Compare `-SailingBenchmark=<csv> -SailingFrameTrace` at fixed weather and output. `python3 desktop/Tools/benchmark_ultra.py <app> <output> --mode target30 --frames 360 --require-60` rejects any frame over 1/60 s. Separate `native` and `target60` runs. Use `--fullscreen` on UHD. Editor `--gpu-passes` ranks overlapping passes on frames 150–224. Remeasure FPS without profiling.
- `bash desktop/Tools/benchmark_first_person.sh 120` runs Native 4K helm, Long Cay beach and jet ski in day and storm. Avoid concurrent Unreal sessions. Set `out` to the printed `desktop/Saved/FirstPerson.*` directory. Inspect Metal CPU and renderer logs. `python3 desktop/Tools/first_person_fps.py --native-4k --require-30 "$out/day.csv" "$out/storm.csv"` checks every interval.
- Report offscreen and muted runs separately. Pair launcher `--offscreen --weather=storm --leg=helm` with checker `--native-4k-offscreen --leg helm`. For separate `-SailingFirstPerson -SailingBenchmark=<csv>` diagnostics use `SailingFirstPersonBenchmark.cpp` with `-SailingCompareFog` (frames divisible by four) or Development `-SailingProfilePasses`.
- Shipping `macos.sh` checks shader failures, signature and IoStore via `verify_meridian_package.py`. Match roster, motion, dialogue, steps, reef, hand, phone, banner and sand assets. Verify staging separately. `test_meridian_player.py` checks advancing pier and market frames with sound.

## 1. Browser product concept

Sailing Simulator Pro presents a responsive catamaran in a stylized but physically legible tropical sea. Its design goal is a convincing, immediately playable marine scene on desktop and mobile hardware rather than a naval-architecture-grade solver.

The experience should communicate the following at a glance:

- the catamaran is floating on, not above, the same waves the player sees;
- engine, throttle, rudder, sails, current heading, and apparent wind are distinct concepts;
- the two hulls create two wakes, while the engine creates a separate propeller wash;
- day and night are coherent environment states rather than unrelated color filters;
- islands are tropical land masses with shallow water and collision boundaries, not circular platforms, an endless world with at least one cay or island in every 1.2 km cell, so land lies every one to two kilometres in any direction;
- large ships (container ships, tankers, bulk carriers, car carriers, cruise liners) pass in the distance or lie at anchor; they can be reached, their wakes rock the yacht, and they are heard and seen at night;
- wildlife uses authored, licensed, rigged 3D models and moves forward with inertia;
- whales stay hidden at depth most of the time; a surfacing is a rare event in which only the back, the blowhole and, when lobtailing, the peduncle and flukes clear the water; a full breach happens only far from the yacht, every half a minute to a minute, by a separate distant whale;
- dolphins leap only at real speed, in one continuous ballistic arc; sharks are mostly a dark shape below the surface;
- mobile controls remain readable, reachable, and independent from camera gestures;
- sound is a layered simulation channel that starts only when the player asks for it (the sound capsule or a sound button, inside that trusted gesture); clicks elsewhere, other keys and the engine switch never start it (`AudioSystem.armed`), though once started any gesture may resume a context the browser suspended. `M` is the sound key: the player asking for sound by name, it turns it on (starting the audio inside that key press) or off from anywhere, the first-person view and the cinematic view included.

Visual richness must not come at the expense of a stable frame rate. Medium mobile GPUs are an explicit target. Prefer perceptually useful detail over indiscriminate polygon count, texture resolution, draw calls, or particle count.

## 2. Browser architectural rules

1. Keep one `Simulator` owner, one `RenderLoop`, one fixed-step update, and one variable-rate render update.
2. Do not append alternate implementations to the end of another file or redefine global functions.
3. Do not reintroduce the old monolithic HTML simulator, an iframe wrapper, CDN-hosted Three.js scripts, or runtime code generation.
4. Put reusable simulation behavior in the appropriate system class. React owns interface state and sends explicit commands to the simulator; it does not own marine physics.
5. Keep the GPU ocean and CPU water sampler mathematically consistent. Physics, wake placement, wildlife contact, and rendering must describe the same water surface.
6. Use fixed-step physics for vessel forces and wake sampling. Use variable-rate updates for visual interpolation, cameras, audio automation, and HUD refresh.
7. Every listener, GPU resource, mixer, timer, and observer created by a system must be released in its `dispose()` path.
8. Prefer bounded pools and instancing for frequently created visuals. Do not allocate thousands of meshes or vectors every frame.
9. Required assets fail the loading phase clearly. Optional assets are omitted cleanly; never replace a failed detailed animal with a crude procedural primitive.
10. Preserve asset attribution and license information in `public/models/README.md` whenever models are added, replaced, or transformed.

## 3. Browser runtime and toolchain

| Layer | Current implementation | Notes |
| --- | --- | --- |
| UI | React 19.2.6 | Client component in `app/components/SailingSimulator.tsx` |
| Application surface | Next 16.2.6 conventions | Built through Vinext/Vite for the Sites runtime |
| Language | TypeScript 5.9, strict mode | Do not weaken compiler settings to hide an error |
| 3D renderer | Three.js 0.180 | WebGL renderer, local modules and local assets |
| Build | Vite 8 + Vinext 0.0.50 | Cloudflare-compatible output |
| Hosting | Cloudflare Worker via ChatGPT Sites | Configuration lives in `.openai/hosting.json` |
| Unit tests | Node test runner + `tsx` | `tests/unit/*.test.ts` |
| Rendered smoke test | Node test runner | `tests/rendered-html.test.mjs` |
| Minimum Node | 22.13.0 | Declared in `package.json` |

The repository is intentionally self-contained at runtime. Three.js and application code are bundled. Models and their textures are local GLB files under `public/models`.

## 4. Repository map

### Application shell

| Path | Responsibility |
| --- | --- |
| `app/page.tsx` | Root route; starts free sailing directly |
| `app/story/page.tsx` | Campaign route; enables story gameplay and opens its main menu |
| `app/layout.tsx` | Document metadata and root layout |
| `app/components/SailingSimulator.tsx` | Canvas lifecycle, responsive HUD, controls, settings, sound-unlock affordance, simulator bridge |
| `app/components/SoundPrompt.tsx` | The “tap for sound” capsule and its fine-dust dissolve (canvas) into the corner sound button |
| `app/components/dustMath.ts` | Pure dust model for that dissolve: 1.5 px grains, left-to-right release wave, drift and stream into the button, fade |
| `app/components/i18n.ts` | Thirty language definitions, system-language resolution, aliases, RTL helpers |
| `app/components/VoyageUI.tsx` | Signal buttons (horn, bell, flare chooser), the radio mini-player and GTA-style station banner, the nearest-loot chip, find/discovery cards, the tow offer |
| `app/components/ControlsCard.tsx` | The controls card: every key (or, on touch screens, where every control is) grouped by helm, view, signals and sound, over the side and general; opens by itself on the first visit (`sailing-onboarding-done`), with `H` or the “?” scene action at any time |
| `app/components/DustNotice.tsx`, `dustCanvas.ts` | Action notices as bright pills like the sound prompt that crumble into dust blown up and away (`animateDust`, shared with `SoundPrompt`); shown over everything, the first-person view included |
| `app/components/featureMessages.ts` | Words for the voyage features (English and Russian; other languages fall back to English) |
| `app/components/ChartView.tsx`, `chartDraw.ts` | The round minimap and the full-screen chart (pan, wheel/pinch zoom, recenter, legend, scale); canvas drawing of the sea, islands, places, finds, track, yacht and fog |
| `app/globals.css` | Full-screen layout, mobile breakpoints, safe areas, control sizing, UI states |
| `app/chatgpt-auth.ts` | Sites/ChatGPT runtime integration; do not remove without understanding the host contract |

### Simulator orchestration and core

| Path | Responsibility |
| --- | --- |
| `src/simulator/Simulator.ts` | Sole subsystem owner, initialization, state persistence, update ordering, snapshots, teardown |
| `src/simulator/state.ts` | Default simulator state and engine power transition logic |
| `src/simulator/types.ts` | Public simulator, snapshot, control, camera, lighting, and quality types |
| `src/simulator/vessel/HumanFigure.ts` | Single skinned draw with blended body weights, two-bone IK, procedural clothes, skin and hair shading, baked occlusion and optional articulated fingers. |
| `src/simulator/vessel/RiggedSkipper.ts`, `src/simulator/vessel/Skipper.ts` | `Vessel` prefers the rigged `traderMan` and falls back to the procedural skipper. Both pose the hands at the wheel, plant the feet, balance against heel and heave, glance, gesture and leap overboard. |
| `app/components/steering.ts` | Swipe and tilt steering maths (wheel angle from gravity in the screen plane, orientation fallback), screen angle with the legacy iOS fallback, iOS motion and orientation permission |
| `app/components/portMessages.ts` | Map, quality, photo and steering words in all thirty languages |
| `src/simulator/math.ts` | Allocation-free scalar helpers |
| `src/simulator/core/RenderLoop.ts` | Visibility-aware requestAnimationFrame loop with 60 Hz fixed-step accumulator |
| `src/simulator/core/FramePacer.ts` | Pure frame-rate cap (60 fps, 30 fps unfocused) so 120/144 Hz displays do not double the GPU work |
| `src/simulator/core/RenderBudget.ts` | Pure pixel budget (`budgetPixelRatio`), GPU-time governor (`GpuGovernor`) that eases the render scale, and the frame-rate judge (`FpsJudge`) for the preset fallback |
| `src/simulator/core/GpuTimer.ts` | Asynchronous GPU frame timing through `EXT_disjoint_timer_query_webgl2`, where the browser has it |
| `src/simulator/core/AssetManager.ts` | Manifest, parallel GLB loading, required/optional behavior, cloning, progress, disposal |
| `src/simulator/core/ModelResources.ts` | Handheld texture sizing before upload and model-owned GPU resources and bitmap disposal |
| `src/simulator/core/QualityManager.ts` | Low/medium/high settings, DPR, shadows, ocean tessellation and shader detail, post-processing switches, adaptive quality |
| `src/simulator/core/PostProcessing.ts` | HDR scene target, bloom, lens finish, tone mapping; bypassed on the low preset |
| `src/simulator/core/ShaderPatch.ts` | Composable `onBeforeCompile` patches for built-in materials |
| `src/simulator/core/StaticBatching.ts` | Merges fixed parts that share a material into one mesh each; finds stacked copies of one shell |
| `src/simulator/core/SkinnedMerge.ts` | Merges the flat-coloured skinned parts of one rig into a single skinned mesh with vertex colours |
| `src/simulator/core/Subdivision.ts` | One step of Loop subdivision for a skinned, flat-coloured mesh: welded topology, crease rules, inherited colours, blended skin weights |
| `src/simulator/core/FastGeometry.ts` | Geometry work for things built while the yacht sails (islands), value for value what three.js gives, without its calls per vertex: `mergeTransformed` (copies placed by matrices and merged in one pass: clone, `applyMatrix4` and `mergeGeometries`), `computeVertexNormalsFast`, `computeBoundingSphereFast`; anything they do not cover goes to three.js |

### Environment

| Path | Responsibility |
| --- | --- |
| `src/simulator/environment/OceanMath.ts` | Shared Gerstner spectrum, shading-only detail spectrum, CPU sampler of the displaced surface and of the water's motion at depth |
| `src/simulator/environment/SurfaceImpacts.ts` | Ring waves and slicks from impacts, as a pure function and its GLSL twin |
| `src/simulator/environment/OceanGrid.ts` | Pure builder for the camera-focused grid and its per-vertex cell size |
| `src/simulator/environment/OceanSystem.ts` | Ocean mesh, uniforms, whole-cell re-centring, quality changes |
| `src/simulator/environment/shaders/oceanShader.ts` | Ocean GLSL generated from the shared spectra and island definitions |
| `src/simulator/environment/shaders/skyShader.ts` | Analytic sky and clouds shared by the dome, the lighting capture, and ocean reflections |
| `src/simulator/environment/SkyUniforms.ts` | Uniform objects shared by reference between sky and ocean |
| `src/simulator/environment/CloudNoise.ts` | Pure: the tileable 3D noise the cloud volume is carved from (Perlin–Worley body, cell-noise erosion, weather), its CPU sampler, and the weather thresholds that make a cover fraction mean that fraction of the sea |
| `src/simulator/environment/shaders/cloudShader.ts` | The cloud volume's ray march into the map of the sky, the map's chart (`cloudMapUv`), and the clouds' shadow on the sea (`CLOUD_SHADOW_GLSL`) |
| `src/simulator/environment/CloudMap.ts` | Owns the map of the sky the clouds are marched into (three targets, a tile a frame, two passes blended), its pure helpers and the CPU twin of the cloud shadow (`cloudShadowAt`) |
| `src/simulator/environment/EnvironmentMath.ts` | Pure day/night state derivation |
| `src/simulator/environment/EnvironmentPalette.ts` | Pure scene-linear colour palette for day, dusk, and night |
| `src/simulator/environment/WindMath.ts` | Pure, deterministic true-wind gusts and shifts |
| `src/simulator/environment/EnvironmentSystem.ts` | Sky dome, image-based lighting capture, fog, exposure, sun, moon, stars, directional light |
| `src/simulator/environment/IslandMath.ts` | Pure, seeded, endless (per-cell) island generator, bathymetry, coastline noise, terrain noise, exact nearest-coast search over the 3×3 cells, shader island slots |
| `src/simulator/environment/IslandSystem.ts` | Terrain (two LODs per island), procedural palms merged per island in two levels, grass and leaf cards, seabed following the yacht, draw distances, collision, shore direction |
| `src/simulator/environment/IslandSurface.ts` | Sand and ground shading (grain, ripples, wet sand, grass and soil detail), swash on the beach, the two-cascade palm shadow map (`PalmShadowMap`, `addIslandShadows` for any island material) and trunk contact shading |
| `src/simulator/environment/PalmModels.ts` | Procedural coconut palms: curved ringed trunks with a bark texture and normal map, pinnate fronds on an alpha-tested texture with coverage-preserving mipmaps, coconuts; six variants in a near and a far level |
| `src/simulator/environment/IslandVegetation.ts` | Grass tussocks and the fringe along the vegetation line (wind-swayed cards), leaf-card clusters for the scrub |
| `src/simulator/environment/FurnitureSurface.ts` | Close-up detail for boulders (granite grain, cracks, lichen), scrub (leaf clumps, ragged outline, sun through the leaves) and buildings (grain), plus island shadows |
| `src/simulator/core/ScreenLod.ts` | Screen-size LOD for heavy authored meshes (ships, shark, whale, gulls): meshoptimizer-simplified index buffers sharing the source attributes, with hysteresis |
| `src/simulator/environment/SurfMath.ts` | Pure surf model (breaking crest, bore, swash, drying sand) and its GLSL twin, shared by ocean and sand; the island slot uniforms the shaders read |
| `src/simulator/environment/WeatherMath.ts` | Pure weather model: seven kinds (clear … hurricane) as presets, exponential easing, deterministic auto planner |
| `src/simulator/environment/LightningMath.ts` | Pure lightning: strikes hashed from time slots (kind, distance, leader and return strokes), their light, thunder delay, the branching channel |
| `src/simulator/environment/LightningSystem.ts` | Bolts as camera-facing HDR ribbons from a pool of three, the sky flash's direction and focus, strike events for the thunder |
| `src/simulator/environment/RainSystem.ts` | One instanced draw of rain streaks in a camera-following box; intensity selects a stratified subset of the seeds |
| `src/simulator/environment/OceanReflection.ts` | Planar mirror of the world above the sea (oblique near plane), sampled by the ocean shader |
| `src/simulator/environment/UnderwaterLight.ts` | Beer–Lambert absorption for everything below the surface |

### Vessel

| Path | Responsibility |
| --- | --- |
| `src/simulator/vessel/Vessel.ts` | Detailed yacht GLB normalization, part classification, boom pivot, appendages, nav and masthead lights, cockpit lantern, jib and skipper, visual pose |
| `src/simulator/vessel/BoomDynamics.ts` | Pure boom swing on its sheet, gybe slam (heard only on a real gybe with wind in the sail, `audibleSlam`), the sails' side held steady near head to wind (`steadyLeewardSide`), mirrored pivot pose |
| `src/simulator/vessel/Appendages.ts` | Procedural saildrive legs, three-bladed propellers and spade rudders |
| `src/simulator/vessel/HelmStation.ts` | Starboard aft helm: pedestal, leather-rimmed wheel, instrument pod with chart plotter, speed/depth and wind displays (one canvas atlas), compass, engine lever, guard rail, seat, winch |
| `src/simulator/vessel/HelmInstruments.ts` | Pure helm numbers: chart projection and range, wind needle, engine revolutions, compass card, lever angle |
| `src/simulator/vessel/YachtShading.ts` | Antifouling, boot stripe, wet band, non-skid deck, sail seams and translucency |
| `src/simulator/vessel/ShoreGuard.ts` | Pure collision avoidance near islands and ships' hulls: look-ahead sweep of the hull, temporary helm override, hand-back; turns with a helmsman who steers the short way out to sea, and abandons a manoeuvre that has crept along the beach for `STALL_SECONDS` (seaward turn, else back off) so the yacht is never held against a coast. Beside a ship (`updateShipGuard`, chosen when a hull is nearer than any coast) it lets her come alongside to about a metre (`SHIP_GUARD_MARGIN` 0.55 m off the edge; in `shipguard.test.ts` she lies about 1.35 m off) and steps in only when she would touch within `shipStoppingRoom`: astern if closing fast, bow brought parallel the short way round, helm back as soon as she stops closing — it never takes her away from the ship |
| `src/simulator/vessel/ShoreContact.ts` | Pure hull-outline shore cushion and impulse contact (physical backstop behind the guard) |
| `src/simulator/vessel/VesselPhysics.ts` | Engines, sails, windage, hull and keel hydrodynamics, rudders, seakeeping, grounding |
| `src/simulator/vessel/SailAerodynamics.ts` | Pure sail lift/drag polar and automatic sheeting |
| `src/simulator/vessel/SailSystem.ts` | Sail material and wind/trim deformation |
| `src/simulator/vessel/JibSail.ts` | The jib on a forestay from a front beam: CPU cloth grid (belly, twist, leech flutter, flogging and crossing in a tack), furling drum, sheet |
| `src/simulator/vessel/WakeField.ts` | Top-down wake texture (foam, aerated slick, wave height) the ocean shader samples |
| `src/simulator/vessel/WakeSystem.ts` | Twin hull tracks, prop wash, bow droplets; wildlife splashes by contact kind: droplets, mist, crown sheets, rings, foam fields, fin trails, whale blows |

### Ships

| Path | Responsibility |
| --- | --- |
| `src/simulator/ships/ShipMath.ts` | Pure ship types, lane and anchorage planning, steering (shoal avoidance, give way to starboard), hull waterplane and contact, sound signals, Kelvin wake (CPU sampler and GLSL twin) |
| `src/simulator/ships/ShipGeometry.ts` | Procedural ships: lofted hull with raked stem, sheer and transom, paint bands, fittings, superstructure per type, night lights |
| `src/simulator/ships/ShipModels.ts` | Background loading and one-time preparation of imported ship GLBs (sea plane stripped, bow to +Z, real length, draught, merged per material); shared clones per ship |
| `src/simulator/ships/ShipModelMath.ts` | Pure fitting of an imported ship model (`SHIP_MODELS`, `bowYaw`, `isSeaSurface`, `fitShipModel`) and its measured waterline (`measureHullProfile`, `profileHalfWidth`) |
| `src/simulator/ships/ShipShadowMath.ts` | Pure ship-shadow rules: the four nearest ships in range, slot atlas mapping, uniforms and the shared GLSL lookup `shipShadowAt` |
| `src/simulator/ships/ShipShadows.ts` | The ships' sun shadows: each of the four nearest ships drawn depth-only from the light into a quarter of a 2048² depth atlas (layer `SHIP_SHADOW_LAYER`, off on the low preset); ship materials take the direct light off in it and the sea loses its glitter and is darker there. The atlas is redrawn every third frame while the same ships hold the slots and the sun stands still, at once otherwise |
| `src/simulator/ships/ShipSystem.ts` | Owns the ships: placement and replacement, one mesh per ship, points of light at night, wake uniforms, yacht contact, horn events, sound sources |

### Wildlife

| Path | Responsibility |
| --- | --- |
| `src/simulator/wildlife/WildlifeSystem.ts` | Owns every animal and the shared `MarineWorld` (rendered surface, bathymetry, yacht, each other) |
| `RenderHealth.ts` (core) | Pure policy for a silently broken view: flat-frame detection, context restore/reload timing, usable-camera test; `Simulator` probes a pixel column every ~2.5 s (on WebGL 2 through a pixel buffer and a fence, read a frame or more later, so the probe never stalls the GPU pipeline) and rebuilds the render targets after three flat readings |
| `SailMath.ts` | Pure sail shape (draft, twist, flutter, wrinkle from wind, luff and trim) and triangle tessellation; the cloth shader in `SailSystem.ts` evaluates the same shape with a finite-difference normal |
| `WhaleBehavior.ts` | Pure whale state machine, depth keeping, tail-chain springs, lobtail planning, tail forward kinematics |
| `WhaleController.ts` | Whale rig (`createWhaleRig`): procedural fluke strokes and turn bends, flipper clip, tracked blowhole/back/fluke contact points |
| `WhaleBreach.ts` | Pure distant breach: rare scheduling, run-up from depth, ballistic flight with roll, splash, dive |
| `WhaleBreachController.ts` | Second whale rig for breaches, body contact points, splash and spray |
| `ShoreAvoidance.ts` | Shared look-ahead steering around shallows and the hard deep-water confinement for every swimmer |
| `DolphinBehavior.ts` | Pure pod modes, per-dolphin leap state machine, speed gates, ballistics, hull clearance |
| `DolphinController.ts` | Dolphin rig: procedural dorsoventral body wave, path-following arc, contact points |
| `SharkBehavior.ts` | Pure shark state machine: patrol, investigate, close pass, burst, retreat, deep swim, and the scheduled fin show (circling a yacht at rest, running alongside one under way) |
| `SharkController.ts` | Shark rig: clip phase and weight from the behaviour, turn curvature, countershading, fin contact |
| `WaterContact.ts` | `MarineWorld`, `WaterEffects`, surface-crossing hysteresis, contact energy, deep-water steering |
| `BodyRig.ts` | Procedural bones in the animal frame, body points, clip filtering, animation LOD intervals |
| `ReefFishController.ts` | Instanced reef fish extracted from the school asset, vertex-shader swimming |
| `ReefFishMath.ts` | Pure boids schooling, depth band, flight from threats, tail-beat rules |
| `GullBehavior.ts` | Pure gull flight: soar, follow the yacht's wake, skim, dive, land, rest on the water, take off; coordinated banking, flap bouts, wing pose |
| `GullFlockController.ts` | The flock: the rig turned into the flight frame, merged, Loop-subdivided once, painted as herring gulls with feather detail in the shader; flap clip driven by the behaviour's phase, procedural shoulder/hand/tip stroke, glide "M" and folding |
| `SwimmerDynamics.ts` | Shared forward-only swimmer: turn radius, bounded rates, pitch steering and overshoot-free depth holding |
| `WildlifeModel.ts` | GLB normalization, animation selection, asset validation, heading helpers |

### Input, camera, audio, and HUD

| Path | Responsibility |
| --- | --- |
| `src/simulator/input/InputController.ts` | Keyboard, gamepad, rudder/throttle setters, dead zones; the helm sign convention (`HELM_STARBOARD`: the physics frame has +X on the left of the view, so a starboard helm is a negative `controls.rudder`; `rudderFromHelm`/`helmFromRudder` convert, the HUD speaks the player's terms) and which keys belong to a focused element (`keyBelongsToElement`: only text entry and a slider's own arrows; held keys are dropped on window blur) |
| `src/simulator/input/TouchControls.ts` | Camera-only pointer orbit, pinch zoom, double-tap recenter |
| `src/simulator/camera/CameraController.ts` | Chase, helm, orbit, drone framing; damping; FOV; water-floor guard |
| `src/simulator/audio/AudioSystem.ts` | Web Audio lifecycle, buses, engine synthesis, waves, wind, splash cues, music bus (shanty band, party barge, monolith hum) |
| `src/simulator/audio/BoatSoundMath.ts`, `BoatVoices.ts` | Pure levels of the yacht's own sound layers (slap → bow rush → spray above 6 kn, rigging, flogging, winches, gust swell; under power the flog is softer and the rigging and the filling crack are silent) and the voices that play them; flare launch, pick-up chime |
| `src/simulator/audio/WindSoundMath.ts` | Pure wind levels from the weather (`windSoundLevels`): a breeze barely heard in fair weather; in a storm (`windFury`) a deep roar, a howl, spindrift hiss and, in a hurricane, a shriek, all breathing with the gusts (`windWander`) |
| `src/simulator/audio/HornSynth.ts`, `BellSynth.ts` | Marine horns (the yacht's typhon and the ships' whistles: tube-filtered harmonic waves, air-valve hiss, pitch rising into tune and sagging out, bounded value-curve automation) and the open-sea impulse response; the ship's bell (bronze modes as beating doublets, clapper strike) |
| `src/simulator/vessel/ShipBell.ts` | The bronze bell on the mast front (where its sound comes from), its shiver and its clapper swinging plumb |
| `src/simulator/camera/FlareCamera.ts` | The pull-back shot of a flare: 70–95 m out, square to its lean, following the climb to the apex and the first metres under the parachute |
| `src/simulator/audio/MusicMath.ts`, `MusicSynth.ts` | Notes of "Drunken Sailor" (traditional, public domain) and jigs composed per seed; the look-ahead sequencer, the shanty band and the barge's house groove |
| `src/simulator/audio/RadioSystem.ts` | The yacht radio: SomaFM streams through a plain media element with server fallbacks, the band on board, per-station mood grade |
| `src/simulator/effects/FireworksMath.ts`, `FireworksSystem.ts` | The cruise liner's fireworks: shows every minute or two after dark and now and then by day (`nextShowGap`), rockets on gold trails bursting into peony, chrysanthemum, willow, ring, crossette and crackle shells, drawn as additive HDR streaks in one instanced draw; each burst is a delayed boom (`AudioSystem.fireworkBoom`) |
| `src/simulator/effects/FlareMath.ts`, `FlareSystem.ts` | Parachute flare flight, burn, flicker, smoke and its light (handed to `EnvironmentSystem.setFlare`, no extra light) |
| `src/simulator/effects/LootMath.ts`, `LootSystem.ts`, `LootModels.ts` | Floating bottles, crates and flamingos on a 260 m hash grid, pick-up alongside, contents (sail colours, messages, cargo and doubloons) |
| `src/simulator/effects/VolcanoMath.ts`, `VolcanoSystem.ts` | Eruption schedule, plume, ash column (umbrella spreading), pyroclastic collapse, shock puffs, ballistic bombs and sparks; plume, crater glow, lava tongues and eruptions on volcanic islands; the eruption's light and roar |
| `src/simulator/effects/LitPuffs.ts`, `EmberStreaks.ts` | Instanced, depth-sorted, sun-lit smoke billows (noise bump, cavity shading, silver lining, glow from below) and motion-blurred incandescent streaks |
| `src/simulator/aircraft/AircraftMath.ts`, `AircraftModels.ts`, `AircraftSystem.ts` | Low passes of a floatplane (sightseeing or towing a banner) and airliners at cruise with growing, spreading, drifting contrails; procedural models; the low plane's sound position and photo subject |
| `src/simulator/map/ChartMath.ts` | Explored sea (sparse fog cells, compact run-length save) and the yacht's track for the chart |
| `src/simulator/effects/PoiMath.ts`, `PoiSystem.ts`, `PoiModels.ts`, `PuffPoints.ts` | Party barge, pirate wreck on its reef and monolith: placement, footprints (physics obstacles), procedural models and animation; pooled soft puffs for smoke |
| `src/simulator/vessel/RescueMath.ts` | `findOpenWater`: where a stuck yacht is towed |
| `src/simulator/ui/HudController.ts` | Snapshot throttling between simulator and React |
| `src/simulator/diver/DiverMath.ts` | Pure first-person movement: walking constants, `stepSwim` (surface float spring with wave-rise feed-forward to `SwimWorld.floatLine` — the highest drawn water within a stride, so the eyes never sit inside a triangle of the sea mesh — duck dive, a kick up out of the water (`hop`), neutral buoyancy under water, seabed and hull limits), `stepWalk` (on his feet ashore: beaches, hills, the shallows with wading slowdown, slopes too steep stop him, trunks and towers pushed out of, jumping and landing), scuba air use by ambient pressure, refill, `hullDistance` |
| `src/simulator/diver/LeapMath.ts` | The leap over the side (`T`): three seconds in first person — hands off the wheel, a turn outboard, a step to the deck edge, a crouch and a feet-first jump clear of the hull; `Skipper.leap` poses the figure (head folded away, the rest seen as one's own body) and the eyes go under before control returns |
| `src/simulator/diver/DeckField.ts` | Layered deck heightfield rasterised from the yacht's meshes (vessel space); `floor`/`footing` report height and walls (a rise above `STEP_UP` and below headroom) |
| `src/simulator/diver/DiverController.ts` | Modes `helm` → `leap` → `swim` ⇄ `land`, and `deck` after climbing aboard; keyboard/mouse (pointer lock, requested inside the `T` key press or the button click, so no extra click is needed)/touch input, deck walking in the yacht's frame, standing up where the water is shallower than `WADE_START` and swimming again past `SWIM_START`, climbing aboard at the sterns, the first-person camera, prompts and audio hooks. `InputController.enabled` is false and the yacht is hove-to while away from the helm; the fine sea lattice and the islands follow the skipper while he is away (`Simulator.worldFocus`), and he walks on `IslandSystem.terrainHeightAt`, piers (`pierDeckAt`, a jump up) and round `obstacleClearance` |
| `src/simulator/diver/UnderwaterWorld.ts`, `DiveFish.ts` | Seabed patch, instanced reef, light shafts, marine snow, bubbles, the torch (a `SpotLight` that never leaves the scene, intensity 0 when off) and schooling fish; only updated and visible while the camera is in or near the water |
| `app/components/DiverHud.tsx`, `diverMessages.ts` | Depth and air gauges, the purse (gold, finds in the bag), prompts (take the helm, climb aboard, pick up a find / open a chest, talk to a trader), back-to-helm, touch stick and buttons; texts for all 30 languages |
| `src/simulator/economy/EconomyMath.ts` | Pure economy: prices (`upgradePrice = round(base × 1.65^level)`), the upgrades (engine, helm monitor, sonar, flare gun; tank, fins, torch) and what each level does (`engineBoost`, `sonarRange/Depth/RevealsTier`, `monitorFeatures`, `flareBoost`, `gearBoost`), the decor (flags, helm charms, bobbleheads), the sea floor's finds per 40 m cell (`findsInCell`: deterministic, tier 1 junk 10–40 everywhere from 1.4 m, tier 2 artefacts 100–350 commoner deep and on reefs, tier 3 chests 500–1500 only deep or among reefs), the bag and the saved state (`restoreEconomy` checks every field) |
| `src/simulator/economy/FindModels.ts`, `SeabedLoot.ts` | Procedural meshes per find (vertex colour + `glow` for living coral and gold), drawn instanced round the diver (`DRAW_RADIUS` 70 m) with a glint above each; `reachable` (within `PICKUP_REACH`), `scan` for the sonar (tier first, nearest first, at most `SONAR_LIMIT`) |
| `src/simulator/economy/Traders.ts` | One island trader per island with a pier (`IslandProps.traderSpot`, in front of the hut), with a rigged model when available. The procedural `HumanFigure` fallback uses the smaller skeleton without digit chains. Traders block walkers (`Simulator.landObstacle`). |
| `src/simulator/vessel/YachtDecor.ts`, `WideMonitor.ts` | Bought decor on the yacht (a flag waving to the apparent wind at the port stern, a charm swinging from the helm arch, a spring-headed bobblehead on the pod) and the widescreen helm display (chart with depth map/relief, sonar ring and contacts, big SOG, heading, depth, coordinates) |
| `app/components/ShopModal.tsx`, `shopMessages.ts` | The trader's shop: tabs «Sell finds», «Yacht upgrades», «Decor», «Gear» (keys 1–4, Esc or E closes), level pips, the effect now and next, prices and how much is missing; English and Russian (others fall back to English) |

### Build, hosting, and tests

| Path | Responsibility |
| --- | --- |
| `scripts/build-verified.sh` | Canonical production build wrapper |
| `scripts/start.sh`, `scripts/build-inputs.mjs` | Web production launcher and source fingerprint. Rebuild when output is missing, incomplete, or stale, and reuse the verified build when the fingerprint matches. |
| `scripts/prepare-loading-mark.mjs` | Extracts the supplied GIF's first frame into a hashed, centered web loading mark. The CSS rotates the static SVG and respects reduced motion. |
| `scripts/start-server.mjs` | Starts Vinext and opens the default browser once it confirms it is listening, using the actual host/port; `BROWSER=none` or CI suppresses opening |
| `scripts/run-bounded.mjs` | Portable build deadline and subprocess termination (macOS/Linux, no GNU timeout required) |
| `scripts/sites-env.sh` | Reproducible environment wrapper for lint/type/build commands |
| `scripts/install-ci.sh` | CI installation path |
| `build/sites-vite-plugin.ts` | Sites-specific Vite behavior |
| `worker/index.ts` | Cloudflare Worker entrypoint |
| `.openai/hosting.json` | Sites project configuration and deployment identity |
| `tests/unit/simulator.test.ts` | Environment, engine, wake, physics, and stability invariants |
| `tests/unit/wildlife.test.ts` | Shared surface, impacts, contact, whale/dolphin/shark behaviour runs against the real sea |
| `tests/unit/assets.test.ts` | GLB quality/rig/animation/weight constraints and island geometry constraint |
| `tests/unit/i18n.test.ts` | Language coverage, aliases, fallback, and preference semantics |
| `tests/unit/rendering.test.ts` | Static batching, shell detection, shared skeletons, exact skinned merging, distant fish meshes |
| `tests/unit/mobile-stability.test.ts` | Route-specific GLBs, texture limits, shared assets, late disposal, serial background adoption, and context recovery |
| `tests/unit/startup.test.ts` | Web production launcher, verified build reuse, stale bundle rebuild, and browser startup |
| `tests/unit/helm.test.ts` | Chart plotter orientation against the rendered view, range steps, needles, compass, lever |
| `tests/unit/world.test.ts` | Endless islands (every cell inhabited, no overlaps, land within 2 km), exact coast search, shader slots, ship lanes, steering, contact, Kelvin wake, horns, gull flight, loop subdivision |
| `tests/unit/rig-and-reef.test.ts` | Boom and gybe, underwater absorption, wet band, foil sections, reef-fish schooling |
| `tests/unit/shipguard.test.ts` | Hull clearance to the nearest ship; the yacht turns away from and leaves a ship's side by herself (fendered contact `SHIP_CONTACT`) |
| `tests/unit/sailing-sound.test.ts` | Boat sound layers by speed, flogging and winches, a gust as one bounded event |
| `tests/unit/fireworks.test.ts` | Show gaps by day and night, rockets climbing and bursting high, shells opening wide and burning out, crossette splits |
| `tests/unit/sound.test.ts` | Wind by the weather (faint in fair weather, a storm's roar and howl, a hurricane's shriek, gusts); no rigging, crack or loud flog under power; the sails' side held near head to wind; a boom slam heard only on a real gybe |
| `tests/unit/signals.test.ts` | Flare flight, burn and light; night against day |
| `tests/unit/chart.test.ts` | The chart's fog (reveal, save and restore), the track; island characters, the furnished home islands, hills kept off the beach, the pier footprint; jib sheeting |
| `tests/unit/places.test.ts` | Loot placement, reach and contents; the one volcano, east of the start, and its eruptions; the places near the start and their footprints; towing to open water; shanty notes and radio stations |
| `tests/unit/postprocessing.test.ts` | Bloom bright-pass and finish guarded against NaN and half-float overflow |
| `tests/unit/clouds.test.ts` | Cloud noise (range, seamless tiling), cover fraction against the weather thresholds, the sky map's chart and tiles, cloud tops and haze, presets (none on low, none on a phone below high), cloud shadows (where they fall, none of its own under a closed sky), the lens flare's guard, rounded chop crests |
| `tests/unit/characters.test.ts` | Mark and the Vanguard men drawn as the authored characters (each contractor always the same soldier, both used); the look over a gun just handed over goes out, turns it and comes back, and a shot ends it |
| `tests/unit/framepacer.test.ts`, `gestures.test.ts` | Frame cap and resynchronisation; double-tap recognition |
| `tests/rendered-html.test.mjs` | Built-route smoke test |

Generated folders such as `dist`, `.next`, `.sites-runtime`, and `node_modules` are not source. Never hand-edit or commit their generated contents unless the hosting tool explicitly owns a required metadata change.

## 5. Coordinate, scale, and model conventions

- World up is `+Y`.
- Simulation forward/bow is `+Z`.
- The physics frame's `right` is `+X`, and much of the code calls it starboard. three.js is right-handed, though: a camera looking along `+Z` shows `+X` on the LEFT of the screen, so as the player sees the yacht `+X` is her port side, a positive `controls.rudder` turns her to port and the heading grows to port. Anything the player touches or reads must follow what the view shows, not the name: helm input goes through `HELM_STARBOARD` (wheel, slider, keys and gamepad to the right turn her to the right of the screen), compass bearings are `compassBearing(heading) = −heading` (north `+Z`, east `−X`, growing to starboard; the binnacle card is laid out the same way), the wind dial labels wind over `+X` as port, and the chart plotter and thunder panning use the projected view; `tests/unit/helm.test.ts` checks the chart against a projected camera and `simulator.test.ts` that a starboard helm moves her toward `−X`.
- Heading zero points along `+Z`; heading increases toward `+X`.
- Distances are treated as meters.
- Speeds in physics are meters per second. HUD knots use the factor `1.943844`.
- Rudder control state is normalized to `[-1, 1]`; the HUD maps that range to `[-35°, 35°]`.
- Throttle is continuous `[-1, 1]`: negative astern, zero neutral, positive ahead.
- Sail trim is clamped to `[0.2, 1]`.
- The imported yacht source points its bow toward `-Z`; `Vessel` rotates and scales it to the simulator convention.
- Imported wildlife forward axes differ by source. Normalize each model once in `WildlifeModel` or its visual setup; never compensate by letting an animal translate backward.

When introducing a model, document its native axis, units, expected bounding dimension, named nodes, animations, and any runtime rotation. Do not scatter unexplained `Math.PI` corrections through update code.

## 6. Initialization contract

`Simulator.init()` currently performs these stages in order:

1. construct and apply `QualityManager`;
2. load the start's GLB models through `AssetManager.load` (`stage: "start"`: the yacht, her skipper, the dolphins and the gulls; the palms are procedural, `PalmModels`), the loading bar following the bytes received (`assetBytes`); every other model (sharks, whale, crabs, the other islanders, reef fish) follows after the first frame, one at a time (`AssetManager.loadLater`), each joining the scene as it arrives (`WildlifeSystem.adoptLateAssets`, `Simulator.buildCrabs`, `Traders.setModels`), and then the ships' models, also one at a time (`ShipSystem.loadModelsInBackground`);
3. create the GPU ocean;
4. create the unified environment and current light mode;
5. create islands and bathymetry;
6. create vessel physics and the ships (every ship type is built here, before the first frame);
7. create the yacht visual and sail system;
8. create wake, foam, and particle pools;
9. create wildlife controllers from loaded assets;
10. create and configure the camera;
11. attach keyboard/gamepad input;
12. attach canvas camera gestures;
13. install resize observation;
14. compile every shader program against the active render target (`prewarmShaders`), one part of the scene per frame so the loading bar keeps moving; the loading screen (`SCENE_LOAD_STEPS` beyond the downloads) stays up until the first frame is on screen, so the interface never shows over a black canvas while a tablet compiles;
15. construct and start the render loop;
16. emit the first running snapshot.

`AudioSystem` is constructed earlier, in the `Simulator` constructor, so gesture listeners exist while assets are loading. This is intentional for iOS/WebKit, where a user may tap the loading screen before `init()` finishes.

Required asset failures move the simulator to an error state and surface a readable message. Optional wildlife failures log a warning and omit that animal.

The web loading screen preloads the centered mark from `app/layout.tsx` and rotates it in CSS. Keep the preload, CSS path, and `public/sw.js` precache in sync when regenerating the mark. `AssetManager` loads marine assets on both routes and limits campaign-only boats, weapons, and characters to `/story`. Background adoption and shader compilation finish before the next model starts loading.

## 7. Frame-order contract

The order of each simulation frame is an invariant.

### Fixed step: 1/60 second

1. advance shared ocean time and focus;
2. apply keyboard/gamepad input;
3. force throttle to neutral if the engine is stopped;
4. step the ships (`ShipSystem.fixedUpdate`), so their wakes are current for buoyancy;
5. integrate vessel forces, collision, and buoyancy; then keep the yacht out of the ships' hulls;
6. sample and advance wake, spray, splash decals, and droplets.

The loop clamps a long frame to 50 ms, caps the accumulator at five fixed steps, and performs no more than five catch-up steps. That prevents a backgrounded or stalled tab from creating a spiral of death.

### Variable-rate update

1. refresh ocean focus/uniforms;
2. animate palms;
3. put the yacht between her last two fixed steps (`VesselPhysics.blendPose(alpha)`, undone by `restorePose` before the next step; heading is blended the short way round), so a fast yacht does not judder when frames and 60 Hz steps drift apart; interpolate sails and swing the boom; a gybe slam is passed to audio; place the ships on the swell;
4. update wildlife movement and animation mixers, and the reef-fish schools (which flee the hulls, dolphins and shark);
5. redraw the wake field at a throttled rate (about 30 Hz);
6. update camera spring and FOV;
7. derive and apply environment state, and refresh the lighting capture when the time of day has moved;
8. light the spray from the same palette and redraw the palm shadow map if the light has moved;
9. automate audio parameters;
10. publish HUD state on its own cadence;
11. render once through `PostProcessing`.

Do not run physics from React renders, HUD timers, GLB animation clip events, or arbitrary pointer event frequency.

## 8. State ownership and persistence

`SimulatorState` owns:

- normalized rudder, throttle, and sail trim;
- camera mode;
- lighting mode;
- quality preset;
- master sound preference;
- helm auto-return, steady helm view, the sail colour and the colours found, doubloons, flamingos, places discovered and the keys of things already picked up (all saved);
- engine running state for the current session;
- engine-only mute preference.

The persistence key is `sailing-simulator-pro-preferences-v2`. Persisted fields are lighting, camera, the quality preset the player picked by hand (`qualityChoice`; an automatic fallback is never saved, and the old `quality` field is ignored, because it used to keep every later visit on a preset reached in one slow moment), master sound, and engine mute. Engine running and active throttle deliberately do not persist across a page load.

An engine start selects slow ahead when the throttle is near neutral and never touches the engine-sound preference: engine power and engine sound are independent controls.

On coarse input devices Auto starts at Low. Loading a saved High or Ultra choice applies Medium on those devices. The player can select High or Ultra during the session.

**Quality choice.** The player picks Auto, Low, Medium, High, or Ultra. The snapshot carries the requested `qualityChoice` and the level in force, `quality`. Render scale can adapt at each quality level. Automatic preset changes are limited to Auto, which tops out at High on desktop and can only step down on handhelds. No saved choice means Auto.

**Chart.** `ExploredSea` (`map/ChartMath.ts`) is the fog of war: 160 m cells revealed within `SIGHT_RANGE` (720 m) of the yacht, saved as row runs under `sailing-simulator-chart-v1` (at most `MAX_EXPLORED`, oldest forgotten first, saved at most every 6 s and on dispose); squares charted by the earlier `exploredCells` chart are carried over on load. `Simulator.chart(x0, z0, x1, z1)` assembles what the chart draws from the same world maths the simulation uses (islands of the cells in view, volcanoes and places with their found flag, finds afloat, the track); `ChartView.tsx` and `chartDraw.ts` draw the minimap and the full chart (key `N`, or the map button), north-up.

React receives immutable `SimulationSnapshot` values. A UI control must invoke a public `Simulator` method; it must not mutate physics objects, system internals, or a stale snapshot.

## 9. Ocean system

The ocean is a focused `3600 × 3600` meter grid built by `OceanGrid.ts`. Its centre is a uniform lattice (about 1.25 m cells on high, 1.7 m on low) and the cells grow smoothly toward the horizon. The mesh is re-centred on the yacht in whole inner cells, so the dense lattice is locked to the world and never slides across the waves. Every vertex stores the size of its largest neighbouring cell; the vertex shader fades a wave out wherever the local cells can no longer resolve it.

Eight wave definitions in `OceanMath.ts` (`OCEAN_WAVES`) are the shared source for:

- GLSL Gerstner displacement;
- the per-pixel analytic surface normal;
- CPU height and normal sampling;
- ten yacht buoyancy points;
- wake and splash placement;
- wildlife surface contact;
- camera water-floor protection.

The first six describe a moderate trade-wind sea aligned with the true wind. The last two (`storm: true`, 118 m and 76 m) are the storm swell: their amplitude factor is zero until the wave scale passes `STORM_SWELL_START` and full at `STORM_SWELL_FULL`, so fair weather is exactly the six-component sea, a storm runs about 6.5 m significant wave height and a hurricane about 10 m. The storm swell shoals away over the island shelves (`SurfMath.stormShoalAt` and its GLSL twin `stormShoalFactor`, from the nearest-island slots; the CPU sampler reads it through `setShoalField`), so a hurricane does not wash over the cays; the GLSL twins used by other materials (`OCEAN_SURFACE_HEIGHT_GLSL`) take it unshoaled. Its crests are kept out of the whitecap fold (`stormFold`, `maximumOceanFold(…, false)`): a long swell does not break, the wind sea on it does, and in a gale the foam is drawn out into streaks along the wind. Every displaced wavelength stays above 5 m.

The GPU moves each vertex sideways as well as up, so `sampleOcean` first inverts the horizontal Gerstner excursion (two fixed-point steps, `surfaceBasePoint`) and returns the height and normal of the surface actually drawn over the queried point; `OCEAN_SURFACE_HEIGHT_GLSL` does the same in shaders. With a `depth` argument it instead returns the vertical motion of the water that far down (each wave attenuated by e^(−k·depth)): heavy swimmers ride this, so a whale at ten metres is barely moved by the swell and one at the surface rides it fully.

`SurfaceImpacts.ts` adds up to eight ring-wave impacts (`OceanSystem.addImpact`): a group of crests spreading from each splash and a glassy slick behind it that damps the wind ripples, lasting up to about twenty seconds for a fluke slap. Like the detail spectrum they only shape the normal. If a wave parameter changes, verify GPU and CPU calculations still use the same direction, amplitude, wavelength, speed, steepness, phase convention, and world coordinates, and keep `maximumOceanSlope()` under the tested limit.

Passing ships add their wakes to the same surface (`ShipMath`, uniforms `uShipPose`/`uShipShape`, four slots): the vertex stage displaces it by the Kelvin waves' height wherever the grid can carry them, `OceanSystem.sample` adds the same height and slope (so a ship's wake really rocks the yacht and moves the camera floor), and the fragment stage shades their slope like the swell and draws their foam and slick through the yacht's wake path. The yacht's wet band (`OCEAN_SURFACE_HEIGHT_GLSL`) does not include ship wakes.

The wind-sea chop (`chopLayer`) has narrow crests, not creased ones: `chopRidge` rounds the ridge of its noise over a tenth of its width. A true crease (`1 − |2n − 1|`) puts a hard line between the facet that mirrors the sky and the one that faces the eye, and the whole sea reads as cut paper with outlined patches; likewise the change from a facet mirroring the sky to one mirroring the sea (`mirrorsSea`) widens with roughness. Under broken cloud the sea carries the clouds' shadows (see "Volumetric clouds").

`OCEAN_DETAIL_WAVES` are shorter waves that only perturb the shading normal. They have no CPU companion on purpose: they are too small to move the yacht.

`shaders/oceanShader.ts` generates both stages from those tables, so there is exactly one copy of each number. The fragment stage:

- rebuilds the slope of all shared waves analytically per pixel, so normals are crisp regardless of tessellation;
- adds the detail spectrum and drifting capillary ripple layers, each faded against the pixel footprint, with the faded energy converted into specular roughness instead of being dropped. The ripple noise is stretched along the crest direction (across the mean wind, `RIPPLE_STRETCH`) and the ripple slope is steepened where it is already steep (heavy-tailed, like real wind ripples), so from above the sea shows short, crisp bright dashes of mirrored sky over dark navy rather than round speckles or silky bands;
- keeps the water body dark (deep water returns only a few percent of the light, so the mirrored sky is several times brighter than the body) and only moderately clear over deep water; the shallows stay clear;
- reflects the shared analytic sky (and, on high, its clouds) with Schlick Fresnel, and on medium/high a planar mirror of the yacht, islands and birds (`OceanReflection`) distorted by the swell and ripples;
- draws the sun and moon glitter path with a GGX lobe whose width follows the unresolved wave energy, a broad sheen around it, and HDR sparkles from individual facets that bloom; away from the path (where calm water would mirror the light, `sunPath`) the lobe keeps 28 % and the sparkles 10 %, so a high-noon sea does not glitter evenly to the horizon like wet plastic;
- colours the water body from the island bathymetry: deep blue offshore, turquoise over the shelf, sand showing through at the beach; the shaders evaluate only the eight islands nearest the yacht (`ISLAND_SLOTS`, uniforms `uIslandShape`/`uIslandFrame`, refreshed every frame by `IslandSystem.update`), and only measure the irregular coast within 60 m of it;
- scatters sunlight forward through wave crests;
- breaks whitecaps on the steepest crests inside gusts;
- draws the surf from `SurfMath`: each wave steepens on the shelf (its face tilts the normal along the shore normal), breaks into a bore of white water and runs in; every wave has its own strength and run-up, and the timing drifts along the coast. The breaking line is ragged (the shore distance is jittered by noise away from the beach, where the swash must still meet the island's wet sand), and the white water is marbled (`foamMarble`: ridges of domain-warped value noise that writhe slowly, never a cell pattern; `foamCover` thresholds it by cover), a solid bore whose edges fray into branching streaks, and streaks then flecks in the foam it leaves behind (`surfTrail`, shading only, no CPU twin), which thins out over the rest of the cycle;
- samples the wake field (`WakeField`): its wave height bends the normal, its aerated band pales the water and damps the ripples, and its foam is broken into lace at pixel scale; the yacht's white water behind the transoms fades over a few seconds and lingers as a lace of bubbles a boat length or two astern (`WakeSystem`);
- keeps a local contact shadow under both hulls;
- is clear looking down (about 58 % see-through at the nadir, closing toward grazing angles), so what swims below shows its own colour, already veiled by `UnderwaterLight`;
- fades into the sky's own horizon colour between `HORIZON_FADE_START` (640 m) and `HORIZON_FADE_END` (1250 m), so sea and sky meet without a seam and ships a kilometre off still sit on visible water.

All colours are scene-linear and the shader ends with the renderer's tone-mapping and colour-space chunks, so it renders identically with and without the HDR pipeline.

The ocean material is transparent, depth-tested, and does not write depth. Its render order is `2`. Any transparent terrain below it must be deliberately ordered before the ocean.

Never return to CPU-deforming the full ocean grid. CPU work should remain limited to the small number of water samples needed by physics and contact effects.

## 10. Vessel physics

`VesselPhysics` is a purpose-built force model, not a generic rigid-body engine. Surge, sway, and yaw are integrated from summed forces; heave, pitch, and roll are damped oscillators with the natural periods of a cruising catamaran. All tunable numbers are named constants at the top of the file.

Forces and moments, in the order they are computed each fixed step:

- **True wind** from `WindMath.sampleWind`: about 8 m/s toward `(6.8, 0, 4.2)`, with deterministic gusts, lulls, and slow shifts. It is a closed-form function of simulation time, so integration stays reproducible at any step size.
- **Sails** from `SailAerodynamics.solveSail`: the crew sheets the sail to the angle of attack the trim control asks for, limited by the tightest sheeting angle and by the shrouds. Lift and drag follow a real polar, so the yacht cannot sail closer than roughly 35° to the true wind, is fastest on a reach, and runs downwind as a drag device. "Sail trim" keeps its meaning: more trim, more power.
- **Windage** on hulls and rig, which makes a stopped yacht drift and lets the bow fall off the wind.
- **Engines**: the helm sets a shaft-speed target; the shafts spool up and down at finite rates. Thrust follows shaft speed squared and fades as the hull catches up with the propeller race. Bollard thrust is 33.7 kN ahead and 15 kN astern (twin high-output outboards): about 20 kn flat out in calm water, 13 kn at half, 8 kn just engaged; the shafts idle at a fifth of their speed. Above `RUDDER_FLOW_KNEE` the rudders' grip grows only slowly with speed, so a fast run turns no quicker than a cruise.
- **Hull resistance**, quadratic plus a small linear term, rising in shoal water.
- **Keels** as lifting foils: they resist leeway in proportion to boat speed, stall if overloaded, and cost induced drag. A slow yacht therefore slides sideways more than a fast one.
- **Rudders** with authority from water flow, including the propeller race, so a burst of throttle turns a nearly stopped yacht. They also act as fixed fins that damp yaw.
- **Seaway**: the slope of the water plane under the hulls surges and sways the yacht, so she slows climbing a wave and accelerates down its face.
- **Shoal water** adds drag through the keels but never pins the yacht.
- **Shore guard** (`ShoreGuard.updateShoreGuard`, before any force): the leading edge of the hulls is swept along the course, and along where the present swing takes the bow, over a look-ahead that grows with speed. If it meets water within `GUARD_MARGIN` of the coast, the guard takes the helm: it picks an escape heading to the side that clears soonest and keeps that side for the whole manoeuvre, steers for it with the real rudders and a propeller kick, sets a speed for the room left (backing off first when the bow is already at the beach), and eases the sheets under sail. It hands the helm back only when the course is clear, the yacht is heading out to sea and is far enough off; a helmsman who turns straight back is taken further out each time. `guard.output` is what the physics, wake and visuals use; the player's own controls are never changed, and the rudder card says so while the guard holds the helm. A helmsman already turning clear (|rudder| ≥ `ACTIVE_HELM`, his turn clearing at least 80 % of the look-ahead, the coast not too close) keeps the helm; while the guard steers, a player turning the same way harder gets his own rudder; and once the water ahead is clear and the player is steering again, the helm is handed back at once (look-ahead `GUARD_BASE_LOOKAHEAD` 15 m + `GUARD_LOOKAHEAD_PER_SPEED` 5.5 m per m/s). The guard's clearance is the nearer of the island shore and the nearest ship's hull (`VesselPhysics.hullClearance`, set to `nearestHullClearance` over the ships, with the hull's outward normal), so a yacht approaching or lying against a big ship's side turns away by herself exactly as from a beach; `resolveContact` stays the physical wall behind it.
- **Shore contact** (`ShoreContact.resolveShoreContact`): ten points around the twin-hull outline are tested against the signed distance to the rendered waterline (`IslandMath.shoreClearance`). Within `SHORE_CUSHION` a soft push and torque start turning the bow away; on contact the deepest point takes a rigid-body impulse with restitution `SHORE_RESTITUTION`, a little friction and a turn kick toward the open tangent, so the yacht rebounds and changes course at once instead of sticking in the sand. A hard contact throws a slap splash at the bow. `IslandSystem.constrainToWater` keeps the hull centre at least 2.2 m off the coast as the final guard.

Sign conventions: positive pitch lowers the bow; positive roll lowers the starboard hull; `telemetry.apparentWindAngle` is the signed angle the wind comes *from* (0 = head to wind, positive = over the starboard side); `telemetry.leewardSide` is the side the sails fill toward. The yacht heels to leeward.

Buoyancy samples ten points and derives the water plane under the hulls. The water's own vertical acceleration under the hulls is passed to the heave (`HEAVE_FOLLOW`), so the yacht climbs and falls with a storm swell several metres high instead of lagging into it (tested in a hurricane sea). Heave, pitch, and roll are driven toward that plane plus the steady trim caused by sail, engine, and turning loads. Avoid directly setting yacht visual `y` from a different wave formula; that creates the appearance that the boat is hanging in the air.

Physics must remain finite. Any new force should be bounded, unit-tested, and stable at both 60 Hz and 120 Hz integration in the existing comparison test. The polar, top-speed, helm-sense, grounding, and seaway tests in `tests/unit/simulator.test.ts` are the acceptance criteria for retuning.

## 11. Yacht visual and sails

The primary yacht is `public/models/yacht-sailboat-pbr.glb`. It is a detailed optimized catamaran, not a procedural assembly. At runtime `Vessel` normalizes its dimensions and orientation, configures PBR materials, and adds simulator-owned effects such as navigation lights.

The source file's node names are generic, so `Vessel.classifyParts` finds the hulls, deck, mast, boom and sail by their shape and material. The boom and sail are re-parented to a pivot on the mast axis; `BoomDynamics` swings them to the angle the physics' sheeting chooses, on the side the sail fills from. On the other tack the pivot mirrors the rig across the centreline so the cloth's camber always faces leeward. Near head to wind the sails keep the side they are on until the wind is clearly on the other bow (`steadyLeewardSide`, a band of ±0.15 in the sine of the apparent wind angle), so a yacht motoring into the wind does not swing them from side to side. A gybe slams the boom across and the audio system plays the thud — only a real one (`audibleSlam`: the apparent wind abaft the beam, fading in from 86° to 106°, and stronger than about 5 m/s); the boom crossing in a tack or under power is silent.

The source file splits the yacht into more than forty meshes. After `classifyParts` has measured them, `batchStaticParts` merges the fixed ones by material into nine (`StaticBatching`), which cuts the yacht from about fifty draw calls per pass to under twenty. The coachroof exists three times, a few centimetres apart; the copies stay visible (they differ in detail and resolve each other's z-fighting) but only one casts a shadow. Anything that has to move on its own (boom, sail, propellers, rudders) stays a separate mesh.

The model ships without underwater appendages or textures. `Appendages` builds a saildrive leg with a three-bladed bronze propeller and a balanced NACA-section spade rudder for each hull, placed from the measured hull bottom. `YachtShading` paints antifouling, a boot stripe, a cove line, a wet band that follows the real wave surface, a non-skid deck and sail seams in vessel space; sailcloth passes a little diffuse light when the sun is behind it.

The physics counts the main and the jib as one sail plan (`SailAerodynamics`); the model carries only the main, so `JibSail` adds the headsail: a forestay from a short front beam between the bows to near the masthead, with a furling drum. Its cloth is a 19×23 grid recomputed every frame (straight luff on the stay, belly from wind and trim, twist at the head, leech flutter near luffing, the whole sail flogging and crossing over in a tack) and its sheet runs to the cabin top. It sheets on the boom's side (`jibSheetAngle`, a little closer than the main and inside its leads) and takes the sail colour. The main's belly (`SailMath.sailShape`) reaches `MAX_DRAFT` 0.2 of the chord in a breeze with the sheet in.

`Vessel.ts` uses `RiggedSkipper` with the `traderMan` asset when its skeleton is usable. The fallback `Skipper` (a skinned `HumanFigure`) stands behind the wheel with his hands on the rim, feet planted by leg IK, a balance spring against the heel, knees that give to the deck's heave, weight shifting from foot to foot, breathing, quick glances that settle (ahead, up at the sails, along the horizon, down at the instruments) and, every 16–36 s, a gesture with one hand off the wheel or a look back over the shoulder.

The procedural `HumanFigure` uses lofted anatomical sections, a sculpted head, blended joint weights, hemmed clothing, baked vertex occlusion and `figureSurface` for fabric, hair, skin and wind response (`uFigureWind`). Keep outward winding (`orientOutward`). `Simulator` hides the skipper with `setCrewVisible` in helm view or within about a metre of his eyes.

Only the procedural skipper opts into `new HumanFigure(undefined, true)`. Each hand adds four three-joint fingers and a two-joint thumb in the same mesh, with a separate nail region. `openHand(side, amount)` staggers release during gestures and the leap while preserving segment lengths. `resetPose()` must reset the full skeleton, including all 28 extra joints.

At night the side lights, the stern light, an all-round masthead light and a warm lantern under the cockpit roof light the boat (point lights always in the scene, zero by day, so no shader recompiles), with lenses bright enough for bloom halos.

Rules for yacht work:

- preserve named or semantically discoverable hull, mast, sail, cockpit, and rigging nodes;
- keep opaque hull materials depth-writing and physically shaded;
- do not make the entire sail emissive to fake sunlight;
- sun core geometry must respect the depth buffer, including when it is behind a sail;
- deform sails smoothly from wind and trim; do not simply snap a flat triangle between sides;
- use the physics root for position, heading, pitch, and roll, with visual-only damping inside `Vessel`;
- keep propellers/rudders tied to engine/rudder state if the asset exposes suitable nodes;
- the helm station is procedural (`HelmStation`) because the asset has none. It stands on the starboard aft deck, inside the transom (its parts are laid out and then shifted forward by `HELM_STATION_SHIFT`; `helm.test.ts` raycasts the yacht model to check there is deck under the helmsman and under the seat), out of the boom's sweep (the boom clears the coachroof by only half a metre): a pedestal with a leather-rimmed five-spoke wheel that turns with the rudder, an instrument pod whose chart plotter shows the islands, the ships as AIS targets and the yacht head-up, a speed/depth/RPM display and a wind dial (one 1024×672 canvas atlas, redrawn about five times a second and only while the helm camera or a close camera can read it; red night palette), a binnacle compass whose card keeps north, the engine lever that follows the throttle, a guard rail, a helm seat and the sheet winch. Static parts are merged by material with vertex colours: eight draw calls. The helm camera stands at `HELM_EYE`;
- validate close camera framing after any scale, pivot, or bounding-box change;
- keep new fixed parts batchable (one material, no per-part animation); a part that must move on its own needs its own mesh outside the batches;
- underwater parts do not cast shadows: nothing could show them.

## 12. Wake, footprint, foam, and splash

The wake is intentionally divided into separate effects:

1. two hull tracks, emitted from the port and starboard stern positions;
2. one central propeller wash, emitted whenever throttle magnitude exceeds the prop threshold;
3. bow droplets at higher forward speed;
4. wildlife contact effects from bounded pools: droplets, mist, crown sheets, rings, foam fields, fin trails and whale blows.

The current wake contract is:

- hull tracks begin above `0.06 m/s`;
- above about `1.1 m/s` each bow also sheds a diverging wave that drifts outward and slows, drawing the V of a displacement hull;
- bow spray begins near `2.1 m/s` (`bowSprayRate`);
- prop wash begins when absolute throttle is above `0.04`, even before the hull has accelerated;
- track history samples after `wakeSampleSpacing(speed)` of movement: `0.28 m` at low speed, growing to `1 m` at speed so the bounded pool holds the whole twelve seconds;
- a maximum time interval supplements distance sampling so stationary prop wash and very slow motion remain visible;
- slow or stationary maximum interval is `0.55 s`; moving interval is `0.22 s`;
- the wake is not a set of decals on the water: every sample is drawn as a soft stamp into the wake field (`WakeField`, a texture of about 150 m following the yacht), and the ocean shader turns that into water: foam, aerated slick and a height field whose slope it shades like the swell;
- stern-track stamps carry the transverse waves: their phase is the distance behind the stern times `g / v²`, so the crests follow the yacht at her own speed and spread to the Kelvin wedge;
- bow stamps are single crests that move out sideways at `v · tan 19.47°` (`KELVIN_TANGENT`), so the diverging arms always lie on the Kelvin angle;
- overlapping stamps are weighted by the track length each stands for, so density does not depend on sampling; fresh foam collapses within seconds and a faint aerated band lingers;
- foam is lit by the ocean shader with the rest of the surface; spray is lit from the environment palette;
- hull tracks live about 12 seconds; prop tracks about 8 seconds;
- the ocean shader itself draws the water piling against each hull's waterplane: a lapping line at rest, a bow wave and a ribbon of aerated water along the sides that grow with speed.

Distance remains the primary spacing rule. The time fallback exists only to make active prop wash and slow-ahead foam visible; do not replace the distance rule with frame-dependent spawning.

Wake samples and the field's stamp capacity are bounded and derived from quality at construction time (field resolution 512, 384 or 256 texels); the field is redrawn from scratch each time, so it holds no history. Splash droplets use a bounded `Points` pool. New effects must reuse these pools or introduce another bounded pool rather than allocating a mesh per frame.

A wildlife splash position must be an actual world-space water-contact position, not a hard-coded distance from the animal root.

`WakeSystem.splash(position, intensity, kind, velocity)` shapes the water by how the body met the surface (`SplashKind`): `entry` opens a crown that rises and falls back, `exit` drags a sheet of spray along the body's own velocity, `slap` blasts water out and leaves a foam field that lasts tens of seconds, `breath` is a back or fin breaking the surface, and `blow` is a whale's (or a dolphin's tiny) exhalation that drifts downwind as mist. Intensity is contact energy from `contactIntensity(mass, speed)`: a dolphin re-entering at speed is about 1, a fluke slap about 5. Heavier contacts throw more and finer droplets plus a soft mist cloud, never bigger balls. Each splash also starts a ring-wave impact in the ocean shader. `trail()`, `shed()` and `ripple()` add fin trails, water running off a body in the air, and a spray-free slick. Crowns, trails and particles are fixed-size pools sized by quality.

## 13. Islands and bathymetry

The world is cut into `WORLD_CELL` (1.2 km) cells. `IslandMath.islandsInCell(column, row)` generates each cell deterministically from a hash of its coordinates: one primary island and, at random, one or two more — mostly cays and islets, some wooded islands, one in eight a large high island with ridged hills, forest and bare rock. Centres stay `cellMargin(reach)` from the cell edge, so islands of different cells never come closer than their shelves plus a channel; cell (0, 0) holds the three fixed home islands; the yacht starts (and resets) at `VesselPhysics.START_POSITION`, about 250 m off the nearest beach with the home islands ahead, and the camera snaps there (`CameraController.snap`). Each definition provides a unique `id`, a `seed` (0…95) that replaces the old array index in the coastline noise and in the shaders' phases, centre, beach radius, elliptical Z scale, summit height and a two-lobed coastline bulge. `START_ISLANDS` is the stable list near the start used by tests. Caches are bounded and regenerate identically. The world has one volcano: in the cell east of the start (`isVolcanoCell`, column 1, row 0; `VolcanoSystem.MAX_VOLCANOES` 1) the primary island is a volcano (`volcano: true`, beach radius 150–190 m, 64–86 m high): `volcanoHeight` gives the concave cone with gullies and a crater, the terrain is black sand, lava rock and ash with only a fringe of palms, and `VolcanoSystem` adds the plume, lava and eruptions. It is an island like any other for collision, bathymetry and surf.

Coast queries (`distanceFromWaterline`, `nearestShore`) measure only the islands of the 3×3 cells around the point (`islandsAround`), so the answer is exact and a query touches a handful of islands. `IslandSystem` streams visuals: islands within `ISLAND_BUILD_RADIUS` are built (one per frame, nearest first), those beyond `ISLAND_RELEASE_RADIUS` are disposed; palms are merged per island and the palm shadow map is invalidated when the set changes. `IslandSystem.depthAt()` derives a shallow-water profile near each beach and deep-water variation elsewhere. The same definitions support soft avoidance, collision constraint, and direction back toward open water.

Island definitions, bathymetry, coastline noise, and terrain noise live in the pure module `IslandMath.ts`. The ocean shader compiles the same definitions, so shore wash and shallow-water colour follow the rendered coast.

The rendered island uses irregular radial geometry (rings crowd toward the beach) and a short submerged apron. Terrain triangles are wound counter-clockwise seen from above so the top face is the lit front face. Vegetation, dry grass and dunes come from low-frequency terrain noise; a `sandMask` attribute marks the sand.

`IslandSurface` decorates the terrain material: sand grain, rare shell fragments and broad colour patches that fade to their average before they can shimmer; wind ripples and micro-relief in the normal, faded by the pixel footprint; wet sand (darker, glossy) near the waterline and wherever the swash has just been; the swash sheet itself with its foam lace (`SurfMath`, the same waves the ocean draws). Inside the vegetation line the ground is grass and soil: broad dry and lush patches, leaf litter, tufts and blade grain in colour and normal, bare soil on slopes. Palm shadows come from `PalmShadowMap`: the groves, scrub and buildings (on `PALM_SHADOW_LAYER`) are drawn from the dominant light into two depth cascades (a wide one and a sharp near one around the yacht, each mesh with its own depth material so the fronds' alpha cut-outs cast leaf-shaped shadows), only when the light moves or the yacht leaves the cascade's square, and sampled with a rotated Poisson disc for soft edges (`palmShadowAt` blends the cascades). `addIslandShadows` puts the same shadows on palms, furniture and grass, so trees shade each other and the scrub; each trunk also darkens the sand around its foot.

Water depth (`waterDepthAt`) slopes down from the rendered, irregular waterline, so physics, wildlife and the ocean colour agree on where the shallows are.

Each island's terrain is a `THREE.LOD` of two meshes (the coarse one beyond 380 m); its vertex count follows its size. Islands are drawn to 2 km (70 % of that on the low preset), groves to 1.3 km, and islands beyond 650 m are left out of the planar mirror. The wide palm cascade covers a 520 m square around the yacht on a 120 m grid, the near cascade (up to 2048²) a 150 m square on a 25 m grid; each is redrawn when the yacht moves into another square or the light moves; the 32 trunk-contact slots hold the trunks nearest that square. The seabed plane follows the yacht.

Palms are procedural (`PalmModels.createPalmVariants`): six coconut palms with a curved, ringed trunk (bark texture and normal map), a crown of drooping pinnate fronds on an alpha-tested leaflet texture (alpha-to-coverage, mipmaps that keep the leaves' coverage so far crowns do not thin out) and a cluster of coconuts, each in a near level and a far level of about a quarter of the triangles. `plantPalms` plants them inside the vegetated zone and merges each island's grove per part and level (trunks, fronds, nuts), so a grove is a handful of draw calls; the near level is shown within `GROVE_DETAIL_DISTANCE` (230 m) of the camera, the far one beyond, and the water's mirror always takes the far one. The trunks sway, the fronds flutter, and sun shines through them from behind. Scrub carries crossed leaf cards around its core, and grass tussocks and a fringe along the vegetation line (`IslandVegetation.buildGrass`) are drawn within 240 m; neither is mirrored. The outer apron fades with vertex alpha before its final edge. This prevents clear water from revealing a giant circular shelf that can be mistaken for a ring or a flat whale.

Every island also has a character and furniture (`IslandProps`, decided from its id so it never changes): a low sandy cay, a lush island thick with scrub, a hilly one, or a rocky one with rounded granite boulders on the shore and tors on its hills. Gaussian hills (`hillHeight`) add to `terrainSurfaceHeight` inside the vegetation line (palms and props sample the same height); their flanks are forest and, on rocky islands, bare granite. Palms vary in size and lean out over the beach (more near the shore). Some islands get a wooden pier with a stilt hut of bamboo and thatch (windows lit at night), large ones a red-and-white lighthouse with a keeper's cottage, a glowing lantern and two beams turning every 20 s (additive cones whose edges fade with the view angle). The first home island always shows the pier and hut toward the start, the second the lighthouse. Boulders, scrub and buildings are vertex-coloured and merged per island into one solid and one glowing mesh (`furnishIsland`), drawn to 1.1 km (a lighthouse as far as its island). A pier's footprint is an obstacle for the physics and the shore guard (`IslandSystem.structureClearance`, combined into `physics.hullClearance` with ships and places).

Island constraints:

- keep the visible terrain radius scale at or below the tested limit;
- keep the hard collision boundary approximately two meters outside the nominal beach radius, and keep it inelastic;
- render the transparent terrain before the transparent ocean;
- do not add a wide opaque underwater disc;
- keep beach color warm muted yellow, not pure white or neon yellow;
- maintain a plausible transition from beach to shallow blue water;
- if bathymetry changes, update collision and HUD depth behavior together;
- avoid adding high-detail palm geometry to every distant island without LOD or instancing.

## 14. Unified day and night environment

`EnvironmentMath.deriveTimeOfDay()` produces a bounded state. `EnvironmentPalette.deriveEnvironmentPalette()` turns that state into every colour the scene uses, in scene-linear RGB: zenith, horizon, sun tint, dominant light, ambient light, cloud colours, and water colours, including a warm twilight as the sun crosses the horizon. This palette is the only place day, dusk, and night colours are defined.

One analytic sky function (`shaders/skyShader.ts`) is evaluated by three consumers:

- the visible sky dome, with procedural fair-weather clouds lit from the sun or moon;
- the image-based-lighting capture, which `EnvironmentSystem` prefilters with `PMREMGenerator` and assigns to `scene.environment` so PBR materials are lit by, and reflect, the sky that is on screen (below the horizon the capture shows the sea);
- the ocean, which reflects it and fades into its horizon.

The capture is refreshed only when the night factor has moved, at most a few times per second during a day/night transition, and the previous target is disposed.

The sun, moon and stars are drawn by the sky shader itself (`skyCelestial`), under the clouds: clouds drift across them, and every piece of geometry hides them by being drawn later. The solar disc is HDR (it blooms), with limb darkening, and dims near the horizon so it stays red-orange; the moon shows the familiar face — the real maria (Imbrium, Serenitatis, Tranquillitatis, Crisium, Fecunditatis, Nectaris, Procellarum, Nubium, Humorum, Vaporum, Frigoris) where they lie as seen from Earth, Tycho and Copernicus with their rays, craters thinning out over the seas — and a soft, darker limb; stars twinkle on a stereographic grid, sized to a pixel. The lighting capture leaves them out (`uCelestial` 0): the directional light already carries the sun and the moon.

Weather comes from `WeatherMath` (see “Weather, sea state and the day cycle” below): a sunny sky when fair (`clear`, shown to the player as “Sunny”): a few crisp cumulus (about 23 % cover, visible down to the horizon), and `sunshine` 1, which in `deriveEnvironmentPalette` deepens the zenith to cobalt, clears the horizon of its lavender haze, makes the sun half as strong again and golden, brightens the fill, turns the open sea a luminous ultramarine and the shallows a vivid turquoise, opens the exposure 8 % and thins the fog by 40 % (cloudy keeps a little of it; none for the rest, none at dusk or night), thicker and darker as the weather worsens. By day the sun stands about 29° up (`deriveTimeOfDay`, higher at the top of the automatic arc), high enough for the deep blue of the sea seen from above and short shadows on deck. A day/night change takes `TRANSITION_SECONDS` (11 s) and passes through a full sunset or sunrise.

Lighting: one directional light carries the palette's dominant light (at 1.3× the palette's irradiance: direct sun is several times the sky's light on a clear day, and a weaker key lets the sky fill tint every white surface blue and flatten it) and casts a tight shadow frustum (about ±17 m) that follows the yacht for crisp self-shadowing; a weak hemisphere light (0.3) and the sky capture (`environmentIntensity` 0.5) fill the shadows. Turning shadows on or off with a preset change rebuilds every lit material (three.js bakes shadow support into the program). There is no separate ambient light; ambient comes from the capture.

### Under the surface

`UnderwaterLight` applies the same Beer–Lambert transmittance to every material below the local wave surface (evaluated per vertex from the shared spectrum): wildlife, the reef fish, the hulls' underwater parts, the appendages, the island aprons and the seabed. Red is absorbed within a few metres, blue last, and the water's own colour is scattered back in, so submerged things read as in the water rather than behind glass. The in-scattered colour follows the palette. Near the surface, moving sunlight caustics (fading with depth, off at night) play over every submerged material.

Navigation lights stay in the scene at zero intensity by day. Toggling their visibility would change the scene's light count and recompile every lit shader at dusk.

Night requirements:

- the scene remains readable rather than nearly black;
- the moon stands about 12° above the horizon at full night (`MOON_NIGHT_ELEVATION`, 0.215 rad), ahead of the opening view near where the sun stood, and is drawn a little larger than life (`MOON_RADIUS` 0.021, as the sun): the chase camera looks along the sea and shows only about 20° above the horizon, so a moon 30° up was never on screen;
- the moon is part of the sky, so geometry and clouds pass in front of it;
- moon halo is soft and controlled;
- small stars use varied low intensity and glow, not large flat dots;
- moonlight creates a broken elongated glitter path on the water;
- yacht navigation lights and their lamp lenses activate with night factor;
- no stale dark sky sector may remain after repeated day/night switching.

Sun requirements:

- the solar disc is part of the sky, behind all geometry and the clouds;
- a sail or mast can occlude it;
- the wide solar glow is part of the sky itself, so it is naturally behind all geometry;
- avoid excessive sail transparency or emissive brightness that makes the sun appear through canvas.

Do not independently set `scene.background`, fog, sky dome, ocean colours, lighting capture, and exposure from multiple event handlers. Environment ownership is centralized.

The diver sees the sea from below through the ocean's back faces (`oceanShader`, `!gl_FrontFacing`, only when `uCameraUnder`, set as soon as the eyes are under at all): Snell's window as a soft-edged luminous glow bent by the swell (the ripples only shimmer in it; at a grazing look it does not open), total internal reflection outside it shading the water column below rather than a mirror sheet, wake foam as a lace. From below the surface writes depth, so nothing drawn after it from above — fireworks, ash and glow, flares, contrails — shows through. From just over the water a swimmer's sea leans facets turned away from the eye back toward it and lets downward glances mirror the sea, not the pale horizon. The diver's detailed seabed (sand with wandering ripples, grit, shell, burrows, sea-grass meadows, litter of shells, pebbles, sea cucumbers, sand dollars and coral rubble, all faded to their average where finer than a pixel) is drawn only under the surface. `Simulator.updateUnderwater` drives the underwater amount, water colour and fog density from depth and daylight into `EnvironmentSystem.setUnderwater` (FogExp2, sky hidden), `OceanSystem.setUnderside`, `UnderwaterLight.setView`, `PostProcessing.setUnderwater` (wobble, aberration), `AudioSystem.setUnderwater` (low-pass, hum) and `IslandSystem.setDeepSeabedVisible` (the flat far seabed is hidden while the diver's own seabed is drawn). Planar reflection is skipped under water.

### Volumetric clouds

From the medium preset on a desktop (`QualitySettings.cloudMapSize`, `cloudMapSizeFor`: 768, 1024, 1536 texels; 0 on low, and on a phone or tablet below high) the clouds are a volume, not a pattern on the dome. A slab of air between `CLOUD_BASE` (900 m) and the tops (`cloudTopFor`: 1.5 km deep in fair weather, 3.8 km under a storm) is wrapped round the Earth (`EARTH_RADIUS`), so the deck comes down to the horizon in true perspective. Its density is carved from one tileable 64³ noise texture (`CloudNoise.buildCloudNoise`, built once, about a third of a second):

- the **weather** (B channel, two layers, `WEATHER_LAYERS`) says where cloud fields stand; `weatherThresholds` turns `WeatherSample.cloudCover` into the threshold above which exactly that fraction of the sea lies, so "0.19" still means a few cumulus and "0.94" a closed sky;
- inside a field the **body** (R, Perlin–Worley) separates single cumulus with sky between them; a closing sky (`smoothstep(0.58, 0.94, cover)`) joins them into a deck that keeps thin places;
- a height **profile** gives each cloud a flat base and a rounded head, tallest in the middle of a field;
- **erosion** (G, cell noise) moves the surface itself: wisps at the base, cauliflower heads above.

`cloudMarchFragment` marches it: long strides find a cloud (a probe without erosion, never less than the real density), then the march steps back a stride and walks the cloud in quarter steps, so an edge is where it is and no dither grain shows. Every lit sample marches five steps toward the light; the light reaching it is three octaves of Beer's law (multiple scattering), mixed between the palette's `cloudShade` (darker at the flat base) and `cloudLit`, plus a silver lining toward the sun and aerial perspective into the horizon's colour (`cloudAerialFor`). The colours stay the palette's: storms, dusk and night need no second set.

Marching a volume per pixel of the screen, of the sea's mirror and of the lighting capture is far too dear, and clouds change slowly. `CloudMap` marches them into a **map of the sky** instead: a stereographic chart of the upper hemisphere (`cloudMapUv`; conformal, one piece, finest at the horizon), premultiplied radiance in rgb and cover in alpha, half-float with a mip chain. One tile is drawn a frame (`cloudTilesFor`² tiles to a pass, at most about 65 000 texels a frame; the first pass all at once so the sky never opens empty), every tile of a pass from one snapshot of light, cover and wind. Three targets go round: the last two passes are on show, blended by how far the pass in hand has come (`uCloudMapBlend`), so the sky moves smoothly however long a pass takes. The viewer's own position is part of the drift, so clouds are passed under way.

`skyClouds` in `skyShader.ts` is the only reader (`skyCloudVolume`, chosen by the uniform `uCloudVolume`, so nothing recompiles when the volume is switched): the dome reads mip 0 and cuts the map's soft edges overhead into wisps with fine noise laid on the cloud base (`uCloudDrift`); the sea's mirror reads a blurred mip, more blurred with distance; the lighting capture mip 3. All three therefore agree on where a cloud is, and the mirror costs two texture reads instead of a noise fbm. Lightning and the moon's lining are added at the read, so a flash needs no new pass.

**Cloud shadows.** `CLOUD_SHADOW_GLSL` (`cloudShadowAt`) evaluates the volume's density where the ray from a point of the sea to the light crosses the clouds' widest level (`CLOUD_SHADOW_LEVEL`): the ocean takes up to 82 % of its direct light there (the glitter goes out, the body darkens). `CloudMap.shadowAt`, the same arithmetic on the CPU, dims the key light by up to `CLOUD_SHADE_DEPTH` as a cloud passes over the yacht (eased over 0.7 s). Only broken cloud throws shadows (`cloudShadowStrength`): a closed sky's even gloom is already in the palette, and dimming it again would double it.

Rules: the march writes scene-linear radiance (no tone curve) into the map; keep `cloudDensity`'s probe (coarse) never less than its eroded value; keep the shader's and `CloudNoise.cloudWeatherAt`'s weather layers one table; a new consumer of the sky gets its clouds through `skyClouds`, never by marching.

### Presentation pipeline

`PostProcessing` renders the scene into a multisampled half-float target, applies bloom only to pixels brighter than `BLOOM_THRESHOLD`, then runs one finishing pass: slight corner fringing, saturation, vignette, the renderer's ACES tone curve, the display transfer, and fine grain. On the low preset, or on a GPU that cannot render to half-float, the scene renders directly and every material tone-maps itself. Custom shaders must therefore output scene-linear colour and end with `#include <tonemapping_fragment>` and `#include <colorspace_fragment>`.

Values above 1 are meaningful: the solar disc, sun glitter, and lamp lenses are deliberately brighter than white so they bloom. Do not mark such materials `toneMapped: false`.

The finish pass is also the lens. **Sharpening** (`QualitySettings.sharpen`, 0.16/0.24/0.28 on medium/high/ultra): each pixel is pushed away from the mean of its four neighbours, in a compressed brightness (so a sun glint does not ring) and by a bounded factor; it gives back the fine texture a budgeted resolution and the multisample resolve soften. **Lens flare** (`QualitySettings.lensFlare`, `LENS_FLARE_GLSL`): a few faint ghosts along the line through the frame's centre, a streak, diffraction spikes round the disc and a veil of stray light, drawn analytically in the same pass (no extra pass, nothing while the sun is out of frame: `PostProcessing.setSun(…, inFrame)`, from `Simulator.aimSunShafts`, which now runs whenever the pipeline does). The lens answers only a sun it can see, and reads that from the picture: the solar disc is a saturated gold nothing else has (red far above blue at the sun's place), so a disc behind a sail, a cloud or an island gives no flare.

### Weather, sea state and the day cycle

The player (manual) or the planner `autoWeatherKind(time)` (auto, the default; the first 480 s are always clear, storms and hurricanes wait until 900 s) picks a `WeatherKind`; `stepWeather` eases a `WeatherSample` toward its preset. The sample drives, and nothing else may define:

- the sea: `OceanMath.setSeaScale(sample.waves)` sets per-wave amplitude factors `seaFactors` (GLSL `uSeaFactors`, CPU `sampleOcean`), so buoyancy, wake, wildlife and the camera floor follow the same higher sea; `significantWaveHeight` feeds the HUD; `uMaxFold` replaces the old constant fold limit;
- the wind: `VesselPhysics.windScale` and `reefFactor` (the crew reefs above `REEF_START_SPEED`), palm lean, wind ripples, whitecaps (`uBreaking`), haze;
- sky and light: `EnvironmentPalette` storm darkening, exposure, fog, lightning (below);
- rain: `RainSystem` (`QualityManager.rainDrops`), ocean rain rings, rain hiss and patter.

Lightning (`LightningMath`, `LightningSystem`) is drawn from 1.6 s time slots by hashing the slot, so it is reproducible at any frame rate. From `storm` 0.35 (a downpour) there is now and then a distant flash six to thirteen kilometres off; from 0.6 (a storm) several strikes a minute, mostly one to eleven kilometres away and one in seven or so close by, more in a hurricane. A strike is a cloud-to-ground bolt (a branching channel from the cloud base to the sea) or a flash inside the cloud. Its light is a stepped leader that reveals the channel downward in 45 ms, then one to four return strokes (a spike of a few milliseconds and a glowing tail). Bolts are camera-facing ribbons with an HDR core and halo, additive, at most three at once; one farther than `BOLT_RENDER_DISTANCE` (1.9 km) is drawn there at its true angular size, behind the islands and ships on the horizon, dimmed by the air and the rain. The sky flash (`uFlash`) lights the clouds around the strike's direction (`uFlashDirection`) and fills the whole sky only for a close one (`uFlashFocus`); the scene light follows `strikeSceneLight` (the lit cloud deck floods the sea for kilometres: a strike 2–3 km off lights the scene nearly as one overhead, one 10 km off only flickers), held by the eye for ~80 ms so a return stroke is never lost between frames; it is applied by `litByLightning` to the palette (ambient, haze/fog, rain, so the sea, islands, ships and squalls all leap out of the dark), by the hemisphere and environment intensity, and by the key light, which turns toward the strike high above the clouds and adds a cold blue-white (the sun light is reused, so no light is added and nothing recompiles mid-storm); the sky capture never flashes. Each strike's thunder arrives `distance / 343 m/s` later, panned to where it struck: a crack and a crash close by, a long low roll from far away, nothing beyond `THUNDER_RANGE`.

`autoTime` turns on the automatic day cycle (`dayCycleState`: day, dusk, night, dawn, with the sun climbing in the day); `EnvironmentSystem` follows the goal at the usual transition speed. Persisted: `autoTime`, `weatherMode`, `weather` (the present weather itself is not persisted).

The moon's face is drawn in the sky shader (`moonCraters`: three scales of craters with a bright rim and a lit inner wall, broad dark seas, fine mottling) at a radiance below the bloom threshold, so the detail is not washed out; the sun has a wide soft glow (`skyAtmosphere`) around its disc. Every HDR value entering bloom and the finish pass is made finite and capped at `HDR_CEILING` (`saneColor`, `hardenBrightPass`): one overflowed or NaN half-float pixel is otherwise smeared by the blur over the whole frame (blinking or a black screen). After a lost WebGL context is restored the lighting capture, render budget and buffers are rebuilt.

`OceanReflection` is a whole second scene render, so it is skipped once the sea is rough (`calmSea = 1 − smoothstep(0.45, 0.75, storm)`): the storm sea reflects the sky and clouds only, with the cheap cloud path (`skyClouds` detail < 0). The heave of the yacht is driven by moving averages of the sampled water level (`VesselPhysics`), which take chop flicker out of its velocity and acceleration without delaying a swell. Outside the helm the camera near plane is 0.35 m (finer depth at range); ships have their own lighter haze patch (`ship-haze-v1`) so they read at several kilometres.

The mirror target of `OceanReflection` has a mip chain; the ocean shader blurs it by roughness and contact distance (`mirroredWorld`) and lifts Fresnel where an object is really mirrored.

## 14a. Aircraft and eruptions

`AircraftSystem` flies two kinds of aircraft, all procedural (`AircraftModels`): a floatplane (lofted superellipse fuselage, NACA-like wing with dihedral, struts, floats, spinner, blades and a blur disc, nav lights, three canvas liveries) passes low with only `LOW_PASS_GAP` (18–45 s) between passes (`planLowPass`: 120–260 m up, 250–900 m off the yacht, a lazy S-turn with bank = atan(v²κ/g)), either sightseeing or towing a 24 m banner (`TIKI BAR`, `MARRY ME LENA?`…) that ripples on its rope 45 m behind. By day every other pass is an aerobatic monoplane (`buildStuntPlane`: sunburst livery, bubble canopy, spatted gear, three-blade propeller) at 45–70 m and 72–82 m/s, 130–260 m off, which flies a barrel roll as it passes the yacht (`STUNT_ROLL`: a 24 m corkscrew round its line of flight over 4.4 s, one full roll, inverted at the top) trailing white display smoke (`LitPuffs`, on within `STUNT_SMOKE_REACH` of the roll). Airliners cruise at 9.5–11.5 km and 232 m/s on tracks up to 34 km out, drawn past the far plane by the sky projection (`SKY_PROJECT`), with strobes. Only one airliner (and so one contrail) is in the sky at a time (`AIRLINERS`), the next coming 15–60 s after the last trail has gone: a sky criss-crossed by trails read as white sticks. Its contrail is one ribbon mesh: a point per engine per second, forming a little behind the engines, widening and merging with age, drifting with `WIND_ALOFT`, sagging and waving gently along its length as it ages, fading after `persistence` (30–65 s in dry air, 90–160 s near saturation; `contrailShape`), never thinner than 1.5 px (opacity scaled down instead) and faded at the horizon. The shader turns a crisp twin line into a band with turbulent, fraying edges, fibres streaming along it and, once old, the Crow-instability chain of puffs about a kilometre apart. `AudioSystem.setLowPlane` gives the floatplane an engine heard from where it was when the sound left it (distance / 343 m/s), with Doppler, air absorption and an echo off the sea; `setAirliner` a distant rumble. The photo director offers the low plane within 1.1 km.

Eruptions (`VolcanoMath`, `VolcanoSystem`): a slot every `ERUPTION_SLOT` (105) s, four in five of which erupt — one every two minutes or so; a blast flash lights the scene through `EnvironmentSystem.setFlare` (`ERUPTION_RGB`), an ash column rises at 45–85 m/s, slows and spreads into an umbrella that drifts downwind (`ashPuff`: fed for `ASH_EMIT` s, most puffs early and fastest, as a cone of many modest dark-brown billows widening with height, the umbrella drawn out downwind into an anvil; ash keeps its shape through more of the haze than steam, `fogScale`), a strong one collapses into a pyroclastic flow of many small grey billows hugging the slope (`collapsePuff`) and throws a shock ring (`shockPuff`); bombs and sparks fly ballistic arcs as motion-blurred streaks (`EmberStreaks`), find the cone by bisection and roll down it; a tall, narrow additive glare stands over the vent while the fountain plays. The crater glow is a low, flattened sprite (the lit underside of the steam), faint by day; the fire's light on the column is a warm tinge by day and plain only at night. Smoke is `LitPuffs`: camera-facing billows sorted back to front, a tileable noise bump, sun and ambient lighting with cavity darkening, a silver lining against the sun and the fire's glow from below; ash darkens as it ages. `AudioSystem.setEruptionRoar` is a deep rumble that surges with the eruption.

Storms clear the sea: `WildlifeSystem.setStorm` (fed `WeatherSample.storm` every frame) sends the whales, sharks, dolphins and reef fish deep from `STORM_LEAVE_ABOVE` (0.55) and brings them back below `STORM_RETURN_BELOW` (0.45). Over `STORM_LEAVE` seconds the marine group sinks out of sight (the underwater absorption does the fading), their surface effects stop, no new breach starts and no photo subjects are offered; once gone they are not updated at all. `presence` hands the same fade to `DiveFish`, whose schools swim off into the murk.

## 15. Wildlife assets and validation

The simulator loads external rigged GLBs for all visible living objects. There are no primitive-mesh animal fallbacks.

`isDetailedSwimAsset()` and controller-specific checks guard geometry, rigging, and animations. If an optional shark, whale, fish, or gull asset fails validation or loading, omit it. If the required dolphin fails, loading fails visibly.

General motion rules:

- every animal is a forward-only swimmer (`SwimmerDynamics`): velocity is always along the body axis, speed stays positive, and the turn rate is limited by a minimum turning radius at the current speed, so nothing pivots in place;
- yaw and pitch rates change with bounded acceleration; bank follows turn rate and stays small;
- heavy swimmers (whales, sharks, cruising dolphins) hold depth with a critically damped, bounded vertical controller (`stepSwimmerAtDepth`) and take their pitch from the resulting path, so depth changes never overshoot; leaping dolphins steer by pitch;
- depth is kept relative to the mean surface, and the water's own motion at that depth (`sampleOcean(x, z, t, depth)`) carries the body on top: nothing bobs on a sine of its own;
- behaviour is pure (`*Behavior.ts`: state machine, steering, kinematics, pose parameters) and unit-tested against the real sea and bathymetry; controllers only map it onto the rig and the effects;
- tails and spines are bent procedurally through the real joints with `ProceduralBone`, in the animal's own frame, on top of whatever the mixer last wrote; authored clips are filtered (`filterClip`) to the secondary motion they do well;
- surface contact is tracked at named body points (`BodyPoint` + `SurfacePoint` with hysteresis), never at the model centre; splash energy comes from mass and speed through the surface;
- animals keep off islands with `ShoreAvoidance`: `steerClearOfShallows` looks ahead along a fan of headings, as far as the animal needs to turn at its speed and radius, picks the clear heading closest to its wish and reports an urgency used to ease off; `confineToDeepWater` is the hard limit that eases a body back to deep water at swimming speed, so land is unreachable; leaps need a clear deep run ahead; reef fish never take a step onto the beach;
- animals keep each other at a distance and never occupy the yacht's hull and keel box;
- an animal left far behind a moving yacht is moved ahead of her only while it is deep and out of sight;
- skeletal sampling slows with camera distance (`animationInterval`) and animals hidden by depth or distance are not drawn.

### Dolphins

`DolphinBehavior` runs a pod and its members. The pod roams calmly around a stopped or slow yacht, escorts her abeam, rides the pressure wave just ahead of her bows, or crosses ahead of her and loops back, depending on her speed. Pod members keep loose slots with individual speed, depth and timing, grouped in knots of two or three (`podJitter`) rather than a ruled echelon, surge ahead and drop back when playful, and rise to breathe with a small chuff of mist.

Each dolphin runs:

`cruise → accelerate → approach_surface → leap → airborne → reentry → dive → recover → cruise`

The pod holds 6, 9 or 12 dolphins on the low, medium and high presets (`dolphinCount`), 1, 2 or 3 sharks patrol independently (`sharkCount`; each gives way to the whale and to the others), and reef fish density is 0.75, 1.25 and 1.8.

Leaps are speed gated twice. A dolphin only commits to one (`canCommitToLeap`) in a playful pod (yacht at least `DOLPHIN_PLAY_VESSEL_SPEED`, about 3.5 kn), after its cooldown, already swimming at `DOLPHIN_LEAP_ENTRY_SPEED` or more, over deep water and clear of the hulls. It then accelerates at depth and only leaves the water if it has actually reached `DOLPHIN_LEAP_MIN_SPEED`; otherwise it levels off. A calm pod never leaps. The run-up depth (`leapRunDepth`) is what lets the body rotate to its exit angle before the rostrum breaks the surface. From that moment the motion is ballistic, the body axis lies along the velocity and arches with the path's curvature, the strokes stop, and the dolphin re-enters head first carrying its momentum into a dive that the water slows. Variants: low porpoising arcs, high arcs, paired leaps started a fraction of a second apart, and rare spinner leaps that complete one or two rolls before re-entry.

The rig is rooted at the tail and its authored clip only flaps the pectoral fins, so the dorsoventral body wave is procedural (frequency from speed, larger toward the flukes) and the model is shifted to keep the mid-body on the path. The model is scaled by its length to a 2.7 m bottlenose.

### Sharks

`SharkBehavior` runs:

`cruise ⇄ patrol → investigate → approach → accelerate → retreat → deep_swim`, with an occasional `fin_show`.

The shark patrols wide circles, cruises with slow changes of course, spirals in to look at the yacht and turns away, and drops into the deep where it disappears. Rarely (`SHARK_CLOSE_PASS_COOLDOWN`) it curves in and passes under the hulls below `SHARK_UNDER_KEEL_DEPTH`, sometimes followed by a burst. Every `SHARK_FIN_SHOW_INTERVAL` (30–65 s after the last one ended) each shark shows its fin near the yacht, the classic sight, for `SHARK_FIN_SHOW_LENGTH` (16–26 s) once surfaced, leaving a thin foam line: round a yacht lying still it circles 15–21 m out; beside one under way it holds a station off one beam that slides from ahead to abeam (by small heading offsets from her course, never aiming across her bows, `SHARK_FIN_RUN_LIMITS` up to 6.4 m/s), never inside `SHARK_FIN_SHOW_CLEARANCE`. A shark that has fallen astern or wandered off first comes back unseen, deep and well ahead (or tries again a few seconds later if only shoal water is there). It never jumps, never chases the yacht for long and dives quickly if she comes over it. The authored swim clip is kept but driven: its phase is the shark's own tail-beat phase (faster with speed and effort) and its weight is the effort, so a gliding shark barely strokes and a bursting one thrashes; the spine curves into turns. The source ships white, so the material is countershaded (dark back, pale belly), which is what makes it a dark shape from above. Do not use the bite clip for locomotion.

### Reef fish

The licensed school asset holds nine rigged fish of four species in one choreographed loop. `ReefFishController` lifts one fish of each species out of it at load time (grouping vertices by the bone that weighs on them most, and using that fish's head and tail bones for its axis) and draws every fish as an instance of that geometry. The swimming body wave and its effect on normals are computed in the vertex shader from a per-instance phase and amplitude.

`ReefFishMath` gives each species its own schooling (separation, alignment, cohesion), a patch of reef on the shelf of the island nearest the yacht, a depth band between the reef and the surface, and flight from the hulls, dolphins and shark; the alarm passes through the school. Fish obey the same rules as larger animals: positive speed, bounded turn rate and pitch, no instantaneous reversal. Schools far from the camera are neither simulated nor drawn. Each school's bounding sphere is rebuilt from its fish every frame, so a school outside the view is frustum-culled, and beyond `FISH_DETAIL_DISTANCE` (24 m, where a fish is under ten pixels long) it is drawn from a simplified mesh with about a sixth of the triangles.

### Whales

`WhaleBehavior` runs one whale:

`deep_swim → ascend → surface → prepare_tail_slap → tail_slap → submerge → cooldown → deep_swim`

The whale spends most of its time deep (about ten metres), where the water hides it completely; it is not hidden by any material trick. It surfaces only when the moment is right: at a comfortable distance from a stopped yacht on a course that will not carry it into her, or timed to come up abeam of a moving one (closest approach in about twenty to forty seconds). It climbs slowly and levels off near the surface (an 18 m body climbing steeply would lift its head metres out), breathes two or three times with only a sliver of back and the blowhole clear, each breath a blow of mist that drifts downwind, lies along the swell, and circles a stopped yacht rather than heading at her.

After surfacing it may lobtail (almost always the first time, then more likely the longer it has gone without; never within `WHALE_SLAP_COOLDOWN`): it slows, tips its head down, and its peduncle lifts the flukes two to four metres clear while the torso stays under; water pours off them. It holds, then strikes one to three times with varying force, height and body angle. The tail is a chain of three real joints (`locator4`, `locator5`, `locator6`) whose bends follow damped springs, stiff at the root and laggier toward the flukes, so every stroke starts in the body and whips through to the tip; a strike is about twice as powerful as a lift. Otherwise it sounds, sometimes lifting its flukes as it goes down. A sounding whale leaves a glassy footprint.

The slap fires once per downstroke when a tracked fluke point crosses down through the rendered surface fast enough, at that point, with energy from the fluke's mass and speed. Depths are from the mean sea level, but near the top the whale rides the swell: its centre follows the water height above it (fully within 4 m of the surface, not at all below 12 m) and its body pitches with the slope of the swell, so in a storm it never hangs in the air over a trough; the distant breacher's leap is likewise measured from the water under it. `WHALE_SHALLOWEST_DEPTH` is a hard limit on the body centre; the seabed may squeeze the whale up but never out of the sea, and it steers for water at least 13.5 m deep. The authored swim clip beats the flukes through seven metres, so only its flipper and eye tracks are played. Swimming, the flukes beat every four to eight seconds through the three tail joints (stronger when speeding up or climbing), the head dips slightly against each stroke, the tail bends toward the inside of a turn, and the flipper clip works harder when turning.

### Distant breaches

`WhaleBreach` runs a second, separate whale that is only ever seen breaching: often (`BREACH_MIN_INTERVAL`–`BREACH_MAX_INTERVAL`, 45–110 s, the first within about 40 s), `BREACH_MIN_DISTANCE`–`BREACH_MAX_DISTANCE` from the yacht, ahead or off her bow, over deep water and at least `BREACH_MIN_SHORE` (200 m) off every coast along the whole run-up, flight and dive, running across the line of sight. It accelerates up from twelve metres, leaves the water on the arc its plan needs (full breach onto its back, flank breach, or chin breach), flies ballistically while its body lags the path and rolls, and crashes down; the water stops it within a body length and it dives out of sight. `WhaleBreachController` draws it with its own rig and throws spray where body points actually cross the surface: a sheet of water on the way out, the largest splash, mist and ring waves on the way down, and churned water afterwards. The whale near the yacht still never lifts its body out.

### Gulls

`GullBehavior` flies each bird: `soar` (circling a centre that drifts with the yacht, rising and sinking on the circle), `follow` (a station over the wake when she is under way; birds that overtake weave and fall back), `skim` (a long glide a metre or two above the waves), `dive` (climb, fold, plunge: a splash), `land` (a slowing glide into the wind and a soft touchdown), `rest` (afloat at `GULL_FLOAT_HEIGHT`, riding the swell head to wind, paddling) and `takeoff` (running along the surface on fast strokes; a resting bird takes off with an alarm call when the yacht comes within `GULL_ALARM_DISTANCE`). Airspeed stays forward and above `GULL_MIN_SPEED` in flight; the turn rate is bounded and the bank is that of a coordinated turn (tan bank = V·ω/g, at most `GULL_MAX_BANK`); flapping comes in bouts and harder to climb, accelerate and take off; birds keep a few metres apart.

`GullFlockController` measures the rig's flight frame from the posed skeleton once (the source is built upright and only lies down in its clips) and corrects it on a body node, so the root's frame is the bird's. The merged bird is Loop-subdivided once (`subdivideSkinnedLoop`, creases kept) and shared by the flock; the plumage is painted per triangle (white body, silver-grey mantle and upper wing on whichever face of the single-sheet wing shows the top, white trailing edge, black tips with white mirrors, yellow bill with a red spot) and the shader adds primary shafts, scalloped secondaries and sunlight through the wing. The flap and glide clips always sum to full weight (the second glide clip, which turns the body, is stopped); on top, the shoulder, hand and tip are stroked a beat apart so the wing whips, hold a shallow "M" in a glide, and fold back along the body (the hand tucked by scale) to dive or sit.

## 15a. Ships

`ShipSystem` keeps nine ships near the yacht, five under way and four at anchor (`MOVING_SHIPS`, `MAX_SHIPS`), so a large ship lies every one to two kilometres wherever she sails; the ocean shader draws the wakes of the four nearest (`WAKE_SLOTS`, `writeShipUniforms`). Types (`SHIP_SPECS`): a 334 m container ship, a 310 m tanker, a 290 m LNG carrier, a 262 m bulk carrier, a 150 m general cargo ship, a 300 m car carrier, a 330 m cruise liner and a 201 m cruise ferry, each in one of three paint schemes; a tanker or bulk carrier is laden or in ballast (riding up to five metres high, red antifouling showing).

- **Lanes** (`planLane`): a straight course whose closest approach to the yacht lies 300–800 m off, clear of every coast by `LANE_SHORE_CLEARANCE` over the passage. A new ship appears 1.5–1.95 km up her lane, in the haze; at the start the first ship already crosses ahead of the yacht and the others are within sight. A ship far astern and moving away (`RECYCLE_DISTANCE`) is replaced; a slot that finds no clear lane retries a few seconds later.
- **Anchorage** (`planAnchorage`): open water well off the islands, head to wind, swinging slowly; moved ahead of the yacht once she is more than `ANCHOR_RECYCLE_DISTANCE` away. It is the ship the yacht can always reach.
- **Steering** (`stepShip`): service speed with bounded acceleration and turn rate; turns away when shoal water lies ahead; gives way to starboard to a ship on her starboard side on a collision course (and to an anchored ship), but takes the other side when the chosen one runs toward shoal water.
- **Contact**: the hull at the waterline is a wall — the side the player sees: for a ship drawn with an imported model, the model's own hull measured once when it is prepared (`measureHullProfile`: the widest point within 1.2 m below to 3.5 m above the waterline in each of 64 stations, from its vertices, points along its long edges and horizontal cuts through its triangles every 0.6 m, so a simplified flat side is found all along; above that, up to the yacht's masthead (`RIG_TOP`), a flaring bow or an overhang counts less `RIG_INSET`, the distance her mast stands inboard of her hulls, so the rig does not pass into it; `Ship.hullProfile`), otherwise the procedural planform (`hullHalfWidth`, the same the geometry and the wake use). The models are often narrower than their type's nominal beam, so the analytic wall held the yacht metres off the visible side. Points of the yacht's outline inside it are pushed out (`SHIP_CONTACT`: contact 0.22 m, cushion 0.8 m) and her motion into the side is reversed with restitution, relative to the ship's motion; a hard contact throws a slap splash and a thud. She can lie alongside a metre or so off the steel.
- **Wake**: a Kelvin pattern (divergent waves on the 19.47° arms, transverse waves following at the ship's speed with wavenumber g/V²), white water along the arms and a turbulent foam centreline that lasts `WAKE_FOAM_SECONDS`, a smooth slick that lasts `WAKE_SLICK_SECONDS`, a bow wave and a lapping line along the hull (see §9).
- **Imported models** (`ShipModels`, `ShipModelMath`): each kind may list GLB models in `SHIP_MODELS` (bow axis, how much of the hull is below the waterline, CC BY credit). They load in the background after the scene starts (not on the low preset: about 22 MB); models are listed with the waterline read off each model (`waterline`, model units) and the bow axis checked on renders; a ship switches from its procedural hull to its type's model as soon as that has loaded (variant chosen by the ship's scheme). Each model is prepared once: the author's sea plane is removed (by name, or flat and wider than everything else), it is turned bow to +Z, scaled to the type's real length, centred, set with its keel at the draught, and merged into one mesh per material; ships share its geometry and materials. The procedural points of light stay at night; the wake, contact and horns use the type's dimensions as before. Optimize a download before adding it (glTF-Transform: remove sea planes and props, flatten, weld, meshoptimizer simplify, palette, join, WebP ≤ 1024 px, quantize; keep each file under 8 MB) and record its credit in `public/models/README.md`; `world.test.ts` checks every listed file exists, is credited and is not too heavy. Eight are in use (all CC BY 4.0, Sketchfab): container ship (RM02), tanker and LNG carrier (Art Blender), two cruise liners (siuliano, farhad.Guli), bulk carrier (Gwenaël Hervé), cruise ferry M/S Europa (FHA_studios), general cargo ship (hungry_drifter); the car carrier stays procedural.
- **Visual** (`ShipGeometry`): kinds without a loaded model are drawn procedurally in one of five designs (`SHIP_STYLE`: an LNG carrier as a tanker, a ferry as a small liner, a general cargo ship as a small bulk carrier, at their own dimensions); one geometry per type and scheme with vertex colours, one shared-program material per ship (one draw call); the lofted hull has a raked stem, flared bow, sheer, flat bottom and bilge, transom; hawse pipes and anchors, draught marks, rubbing strake; container stacks, a tanker's pipe deck, catwalk and manifold crane, hatch covers and cranes, a liner's ten terraced decks of balconies and lifeboats, a car carrier's slab sides. Below the waterline the hull is veiled by `UnderwaterLight`. The ships ride the swell (heave, pitch, roll from four samples, heavily damped).
- **Night**: windows and deck lights glow (an emissive `shipLight` attribute, channel 0); masthead, side and stern lights burn under way (channel 1), anchor lights at anchor (channel 2). A `THREE.Points` layer keeps the lamps and lit windows a few pixels wide at any range, dimmed by the haze.
- **Sound** (`AudioSystem.updateShips`, `shipHorn`): the two nearest ships each have a voice — a low throb with the beat of a slow two-stroke diesel, losing its highs with distance, and the rush of the bow wave when close. A ship sounds five short blasts when the yacht stands into her path within 650 m ahead, and now and then one prolonged blast; the sound arrives as late as it takes to cross the water. The whistle is synthesised by `HornSynth.playHorn` as a stack of air horns tuned to a chord (fundamental, fifth, octave plus a detuned octave for beating): each a tube-filtered harmonic wave (weak fundamental below the flare cut-off, a 380–520 Hz resonance, a rolled-off top), a sputtering onset, the pitch rising into tune and sagging on release, diaphragm flutter, a slow waver, an air-valve hiss, and the open-sea echo (`openSeaImpulse`, more of it the farther the ship); the larger the ship the lower the chord. No recordings are used. Every envelope is a bounded value curve (`approach`), never an open `setTargetAtTime`, so later events cannot interact with it.

## 16. Audio system

The current audio implementation is procedural Web Audio. There are no runtime audio downloads. The graph contains:

```text
Master → DynamicsCompressor → destination
  EngineBus → diesel firing pulses + half-speed crank + combustion knock + wet-exhaust burble → opening low-pass; starter cue
  EnvironmentBus → wave noise (barely heard on a fair day, a roar in a storm) + wind by the weather (all but silent when fair) (`windSoundLevels`: a breath of breeze when fair; in a storm a deep roar, a howl through two resonant bands, spindrift hiss and, in a hurricane, a shriek, all surging with the gusts) + hull-water noise
  WildlifeBus → one-shot splashes (panned to where they happened, darker with distance) + positional gull calls (also when a bird is disturbed on the water or takes off)
  EnvironmentBus → thunder per strike (delayed by distance, panned to the strike, crack when close, low roll when far)
  EnvironmentBus → two ship voices (diesel throb and beat, bow-wave rush, air absorption by distance) + ship horns (delayed by distance / 343 m/s)
  EnvironmentBus → BoatVoices: hull slap, bow rush, spray, rigging, sail flogging and the crack as it fills, winch ratchet, eased-sheet slip; flare
  EnvironmentBus → on-board emitters (HRTF panner, inverse-distance level, air absorption, more sea echo with distance; followed every frame): the yacht's horn from the mast, the bell from the mast front
  EnvironmentBus ← sea echo (ConvolverNode, `openSeaImpulse`, unit energy, normalize off): horns and the bell
  MusicBus → shanty band (radio), party barge groove (low-passed and quieter with distance), monolith hum; radio static between stations
```

The yacht's sound is layered by what she does (`boatSoundLevels`): water lapping at the hulls at rest (faint on a calm sea, silent once under way), the bow wave's rush opening with speed (no spray bursts: played as knocks against the hulls they sounded like metal being struck at speed), the rigging singing when it blows hard (true wind over about 18 kn), the sail flogging while it luffs (going about) and cracking full on the new tack, the winches ratcheting while the sheet comes in. Under power (`motoring`) the flog is a soft flutter, never a rattle, and neither the rigging nor the filling crack sounds; the boom's slam is heard only on a real gybe (`audibleSlam`): a yacht motoring fast makes no metallic banging. The wind is heard by the weather, not by the yacht's own speed (`WindSoundMath`): barely there on a fair day, whatever her speed; a gale's roar and howl in a storm (`windFury`, from the storm and the wind scale), a hurricane's shriek on top. A gust (`WindMath.gustEvent`) is one event: heard coming (`GUST_WARNING` s ahead), seen as a darker patch running over the water (`uGustPatch`), then wind, heel and speed rise together.

The yacht's horn is a deep marine typhon, not a car's two-tone beep: two horns a few cents apart on D3 (146.8 Hz, a COLREG 20 m+ voice), one 2.4 s blast. It and the bell sound from where they are on the yacht (`Vessel.signalPoints`: the horns on the mast front at about 3.4 m above its foot, the bell on its bracket), so they are loud and beside the helmsman, smaller and to one side from the chase camera, faint and echoing from far off, and they follow the camera while they ring. The bell (`BellSynth`) is struck twice and rings out (its level holds to 12 m, so it is clear from the chase camera too); the bell on the mast shivers and its clapper swings. The air horn and the bell are buttons whose purpose is a sound, so they may start the audio graph inside their own gesture (`Simulator.playSignal`), but never when the player switched sound off (the interface says so instead). A ship within hail answers the horn with one long blast. The radio streams SomaFM (listener-supported, credited in the player with a link) through a visible-in-the-UI plain `<audio>` element — never a hidden YouTube player, which YouTube's terms forbid — tries each server in turn, pauses with a hidden page, and mutes with the master switch; turning the radio on is itself a request for sound.

The master sound setting and audio readiness are different states:

- `soundEnabled` is a saved user preference;
- `audioReady` means the browser `AudioContext` is actually running.

Browsers, especially iOS Safari and embedded web views, require a trusted gesture. The system therefore:

- installs capture listeners before asset loading;
- listens for pointer, touch, mouse, click, and keyboard gestures;
- supports `AudioContext` and `webkitAudioContext`;
- retries construction without options on older WebKit;
- releases a stuck resume lock after a short timeout;
- shows a prominent localized “Tap for sound” capsule once the scene is ready while sound is enabled but the context is not running; after `SOUND_PROMPT_SECONDS` (or as soon as sound starts or it is tapped) the capsule dissolves into fine dust, as a deleted message does in a messenger, that streams into the permanent mute/unmute button at the start of the scene actions (top left), which glows as it arrives (`SoundPrompt`: the capsule painted onto a canvas and cut into 1.5 px grains by `dustMath`; a plain fade with reduced motion);
- the corner button pulses while sound is enabled but still locked; one press unlocks and plays, the next mutes;
- treats the sound-unlock capsule and the corner button as single touch targets and performs the complete enable/resume path on `pointerdown`, with `click` retained as the keyboard fallback; WebKit does not count a touch's `pointerdown` as user activation, so every later gesture event asks `context.resume()` again even while an earlier attempt is pending (`resumeFromGesture`), and the horn, bell and flare sounds play once the context runs: the first tap on any of them works;
- tracks `statechange`, visibility, page hide/show, and focus;
- suspends on a hidden page and waits for the next trusted gesture to resume.

Do not display “sound on” as if it proves playback. Use `audioReady` for the active state. Do not auto-create or resume an `AudioContext` from server code, module evaluation, a timer, or an untrusted promise continuation.

Engine mute controls only `EngineBus`. Master sound controls the master gain. Waves and wind must continue when the engine bus is muted.

While an audible engine is running, the engine bus is boosted and the environment bus is gently ducked. The engine combines two RPM-controlled oscillators, a band-limited mechanical-noise layer, and a one-shot start cue so it remains distinguishable on phone speakers.

The engine is a small four-cylinder diesel: firing frequency 26 Hz at idle to 86 Hz flat out, a harmonic spectrum with its energy between 150 Hz and 1.5 kHz, and a low-pass that opens with revs and load, so it is calm and muffled at idle and fuller (never shrill) under power. Wind is pink noise in a low band that the breeze and the weather move slowly. Gulls call at irregular intervals from where they fly (long call, kee-ow, alarm keks, soft mew; pitch and timing vary every call). No licensed recordings could be fetched in this environment; everything is synthesised.

When tuning audio, test on small phone speakers. Important engine fundamentals and environmental energy must not exist only below approximately 100 Hz. Keep total gain bounded through the compressor and avoid clipping.

## 17. Camera and gesture separation

Four camera modes are supported:

- `chase`: damped third-person follow with speed-sensitive FOV;
- `helm`: the helmsman's eyes at the starboard helm (`HELM_EYE`), carried exactly with the yacht so nothing lags into the wheel or the pod, while the head keeps most of its level against her roll and pitch (`HEAD_ROLL_SHARE`, `HEAD_PITCH_SHARE`); limited look range, no zoom. With the steady view (`steadyHelm`, on by default, saved) the eye height is low-passed and only 15 % of the pitch and 10 % of the roll reach the camera: the boat rocks, the player is not made seasick;
- `orbit`: freer inspection around the yacht;
- `drone`: elevated long-distance view.

Canvas gestures are camera-only:

- one pointer: orbit/look;
- two pointers: pinch zoom;
- double tap: recenter;
- wheel: zoom on desktop.

Rudder and throttle inputs are React controls outside the canvas. Their events must not leak into camera orbit. Maintain large touch targets and `touch-action` rules when modifying CSS.

The camera may not pass below the sampled water surface. Portrait devices receive increased follow distance so the yacht remains framed. Camera motion is damped; avoid hard teleports after ordinary mode input.

## 18. Interface, mobile behavior, and accessibility

The main settings panel is minimized by default on all devices, especially phones. Its collapsed form must still identify the controls and expose a large expand button. The persistent primary controls contain:

- a visible rudder wheel indicator;
- a horizontal rudder range input and explicit center button;
- a large engine on/off switch;
- a continuous vertical throttle range from reverse through neutral to forward.

UI requirements:

- use semantic `button`, `input`, `select`, headings, and labels;
- retain keyboard focus states;
- maintain at least roughly 44 × 44 CSS pixel touch targets;
- honor `env(safe-area-inset-*)` on iOS;
- avoid 8 px body text or clipped labels;
- keep the engine switch large enough to fill its card rather than resembling a tiny status dot;
- keep the rotated vertical throttle centered inside its fixed slot at every breakpoint; do not rely on the range input's overflowing layout box for placement;
- keep the rudder range explicitly styled as a large touch control: a thick visible track, a roughly 50 px thumb, and full-width track placement with its port/starboard labels above it on narrow screens;
- give the rudder track its own full-width row; do not constrain it to the narrow middle column between the wheel and centering button. On phone portrait, place the throttle above the rudder so the latter can span the control bar;
- show visible feedback when engine state changes;
- keep control panel and primary controls usable in portrait and landscape;
- prevent the settings drawer from permanently covering the yacht;
- preserve localized labels even when strings are longer than English;
- use compact line icons for dense settings buttons while preserving localized `aria-label` and `title` text, active-state contrast, keyboard focus, and 44 px touch targets;
- use `aria-pressed`, `aria-expanded`, `aria-controls`, and live regions where they communicate state;
- never put a live region on a value that changes every frame (the heading in the collapsed panel is plain text).

Layout is driven by tokens on `.simulator-shell` (`--gap`, `--top-bar`, `--edge-*` with safe areas, `--throttle-width`, `--throttle-length`); breakpoints change the tokens and the arrangement, not scattered offsets:

- desktop and large tablets: instruments, reset/photo and the notice column on the left and centre top, settings top right, rudder bottom left, throttle bottom right; from 1280 px wide the open settings use two short columns so they clear the throttle on a 720 px tall laptop, and the throttle (300 px on a desktop) shortens only on short windows; any press outside the open control panel closes it (the press still steers, looks or presses what it hit);
- up to 900 px wide or 560 px tall: reset and photo mode become 44 px icon buttons (names kept for assistive technology and as tooltips);
- phone portrait (up to 680 px): a bottom dock; the rudder spans the width and the narrow throttle stands above its right end, beside the yacht rather than over it; settings open as a bottom sheet over a scrim;
- compact phone dock (portrait up to 680 px wide and landscape up to 560 px tall): the rudder is one slim strip (wheel, track, centre) and the whole track is a swipe surface (`.rudder-swipe`, relative drag) on coarse pointers, hidden while tilt steering is on; the throttle is hidden while the engine is off (`.throttle-control.is-off` shows only the switch) and springs out of the switch when it starts (`.throttle-reveal`: a 0fr→1fr grid row, plus a scaled inner block on an iOS-like spring, `--spring` / `--spring-soft` as `linear()` curves with a cubic-Bézier fallback; tucks back in quickly without bounce); its travel is about twice the old one (`--throttle-length`), and in phone landscape it stands beside the switch (two columns, the order as its only caption) because there is no height for it above; the collapsed settings show only the ≡ button so the instruments, wind units included, are never covered;
- the chart: a round minimap (north up, about 1.3 km round the yacht, `.minimap`) sits under the settings header on desktop, under the ≡ button on portrait phones and left of it in landscape, hidden while the settings are open; a tap or `N` opens the full-screen chart (`ChartView`, `role="dialog"`): drag to pan, wheel or pinch to zoom, +/−, recenter, compass, legend, scale bar, explored area and places found; `N` or `Esc` closes it. Unexplored sea is under fog (cells within `SIGHT_RANGE` of the yacht are revealed and saved in `sailing-simulator-chart-v1`); found places carry their names, places seen but not visited a "?"; labels never overlap;
- phone landscape and short windows (up to 560 px tall): rudder bottom left, throttle bottom right, the middle left to the yacht; settings open as a side sheet; below 350 px tall the collapsed settings button steps left of the throttle column;
- over the scene there are only the sound-unlock prompt and the action plaque: what a switch has just done (`showNotice`: “Time of day: Night”, “Weather: Auto”, “Engine sound: Off”) shows as a bright pill like the sound prompt, centred 10 % below the middle of the screen, then crumbles into dust blown up and away (`DustNotice`, over everything — the skipper's own view too — never taking a tap); the first-run tip stays at the top of the open control panel (`.panel-status`); while the shore guard holds the helm the rudder card's readout says “Steering clear of the island” instead of the angle, which is why the wheel does not answer for that moment;
- layout containers that only position their children (`.primary-controls`, `.scene-actions`, `.notice-stack`) set `pointer-events: none`, so their empty areas belong to the camera; every control inside sets it back;
- the apparent-wind card is shown on every phone at least 360 px wide: in portrait it shows the short caption (`messages.wind`) and drops the angle so speed, depth and wind fit beside the controls pill; the scene actions include a one-tap camera cycle (chase → helm → orbit → drone) whose label is the current mode;
- phone conveniences: the Screen Wake Lock keeps the display on while the page is visible (re-requested on `visibilitychange`, released on unmount, failures ignored); starting or stopping the engine gives a short `navigator.vibrate` tick where supported; `overscroll-behavior: none` and `-webkit-touch-callout: none` stop pull-to-refresh and long-press menus;
- the app is an installable PWA: `public/manifest.webmanifest` (id `/`, fullscreen, theme `#061923`, screenshots in `public/screenshots` for the richer install sheet), `icon-192/512.png`, a maskable icon and `apple-touch-icon.png`; the manifest link is written directly in `<head>` of `app/layout.tsx` (through `metadata` it would become absolute to `metadataBase` and break installs on any other host), `appleWebApp` stays in `metadata`. `public/sw.js` is the service worker (registered in production by `usePwaInstall`): network-first page with the last copy for offline starts, cache-first hashed `/assets/*`, stale-while-revalidate models, icons and other public files; bump its `VERSION` when the caching rules change. When the browser offers an install prompt, the yacht tab's service row shows an "Install app" button (`messages.installApp`);
- the scene actions are sound, camera cycle, photo, radio, then (after a divider) horn, bell and flare gun; reset is not among them: the "Yacht" tab of the panel holds the service commands (recenter camera, tow to open water, restart with a confirmation), and a "Stuck? Tow to open water" chip appears by itself when she has been held fast while the player tries to move (`snapshot.stuck`). Pop-overs (flare colour, radio) hang below their button in the row and beside it in the portrait column, and close on any press elsewhere;
- the panel has two tabs: "Sea & sky" (time, sound, camera, weather, quality, language) and "Yacht" (sail trim, helm auto-return (off by default: the helm stays where it is put; saved as `helmReturnsToCentre`, the old `autoCenterHelm` field is ignored), steady helm view, sail colours, logbook, service, keyboard list on fine pointers);
- the controls card (`ControlsCard`) opens by itself on the first visit (`sailing-onboarding-done` in storage) instead of a step-by-step guide, and with `H` or the “?” scene action at any time; find/discovery cards live in the notice column on desktop and landscape (between the rudder card and the throttle on short screens, below the scene actions) and above the rudder, left of the throttle, on portrait phones; the nearest thing afloat within 340 m is a chip with distance and an arrow;
- keyboard commands handled by React (never in text fields): `N` chart, `P` photo, `H` controls card, `M` sound on/off, `J` horn, `B` bell, `F`/`G` red/green flare, `O`/`Shift+O` radio, `V` camera, `R` recenter, `T` over the side / back to the helm, `Esc`; `A`/`D` and the arrows (the helm stays put when released unless auto-return is on), `W`/`S` (W starts the engine), `Q`/`E` sheet, `C`/`Space` centre belong to `InputController`, also while a slider has the focus (its native one-notch arrow steps are taken over); a gamepad is only read once it has been used (a press, or a stick moved well off its rest), so a sensor or virtual pad resting off-centre cannot turn the helm;
- photo mode fades the interface out (inert while hidden); one tap or click on the scene (a short press that barely moved, so drags still frame the shot), `Escape` or `Tab` fades it back in; the hint says so for three seconds. In photo mode the camera is a photographer (`PhotoDirector`, applied by `CameraController.direct` after the normal camera, which it never disturbs): a breach (from its run-up), a whale at the surface or slapping its tail, a ship's horn, a shark's fin and leaping dolphins — in that order of priority — (and a low floatplane, an eruption) make it swing toward the event without zooming (`PhotoShot.fov` is NaN: the camera keeps its own field of view, so a far subject looks as far as it is), hold for `PHOTO_HOLD` seconds (or until the event is over), then ease back; a drag or zoom by the player wins and keeps it quiet for `PHOTO_USER_PAUSE` seconds. Where the camera stands it is never behind the sails: `photoShot(…, heading)` tries positions round and behind the yacht until the sight line to the subject misses the yacht's rig box (`YACHT_BOX`, `yachtBlocksSight`). Photo mode shows three translucent buttons top left — auto-target on/off (`Simulator.setPhotoAutoTarget`; off leaves the camera where the player puts it), take photo (`Simulator.capturePhoto`: `toBlob` right after the final draw, shared on touch devices and downloaded elsewhere, never including the interface) and sound on/off. The map button and minimap (`ChartView`, bottom left just above the rudder: its top edge is measured into `--minimap-bottom`), `N`, bell, horn and flare buttons live in the normal interface; the skipper stands at the wheel (hidden from his own eyes in the helm view).
- phones: the wheel indicator and the whole rudder strip (`.rudder-swipe`) are swipe targets (`touch-action: none`, relative drag) and a tilt button switches on tilt steering: turn the phone like a wheel (the wheel angle is gravity's direction in the screen plane from `devicemotion`, in portrait or landscape, upright or tilted back; orientation's roll is the fallback; iOS motion and orientation permission are requested from the tap; the neutral pose is the one held when it was switched on or the rudder centred, and it is captured again after every screen rotation (the helm is held amidships for ~0.45 s while the turn settles), because browsers report the new screen angle at slightly different moments and iOS can be off by a half turn in landscape, which used to leave the wheel saturated, inverted or dead after turning the phone; a device with no sensor turns it off again and says so); a dismissible hint suggests turning the phone sideways in portrait.
- ships keep `SHIP_MIN_SPACING` (1.5 km) from each other when placed, and no two horn blasts, from any ships, sound closer than `HORN_MIN_INTERVAL` (30 s; a blast held back is retried after 2 s, and a reply to the player's horn waits for the gap too).
- the noon sun disc is a hot tropical yellow (`SUN_DISC_GOLD`, solved through the ACES curve: blue must stay zero or the curve bleaches it white) drawn opaque over the sky (`skySun`), its limb deep gold, inside a golden aureole that covers the blue near the disc rather than adding to it;
- firing a flare pulls the camera back (`FlareCamera`, through `CameraController.direct`, ahead of the photo director): 70–95 m out to the side, low over the water, it follows the rocket from the cockpit to the apex and the star's first `FLARE_SHOT_DESCENT` metres under its parachute, then hands back; a drag or zoom hands back at once;
- the sea's sparkle and glitter keep to the sun's path (`sunPath` in the ocean shader), so the rest of the water stays satin.

Verify layout changes at least at 320×568, 375×667, 390×844, 360×740, 568×320, 667×375, 844×390, 932×430, 768×1024, 1024×768, 1280×720, 1366×768 and 1920×1080, with the panel open and closed, in a long language (German or Russian), an RTL language and a non-Latin script (Tamil).

The compact help prompt may disappear after successful interaction, but critical state such as engine running, throttle, speed, and rudder angle must remain observable.

## 19. Localization

`app/components/i18n.ts` contains thirty languages:

English, Chinese, Hindi, Spanish, French, Arabic, Bengali, Portuguese, Russian, Urdu, Indonesian, German, Japanese, Swahili, Marathi, Telugu, Turkish, Tamil, Vietnamese, Korean, Italian, Persian, Polish, Ukrainian, Dutch, Thai, Gujarati, Filipino, Malay, and Hebrew.

Startup resolution checks, in order:

1. a valid explicit preference stored under `sailing-simulator-language-v2`;
2. `navigator.languages`;
3. `navigator.language`;
4. `Intl.DateTimeFormat().resolvedOptions().locale`;
5. English fallback.

Locale tags are lowercased, underscores become hyphens, regional suffixes fall back to their base code, and aliases such as `iw → he`, `in → id`, and `tl → fil` are supported. System `languagechange` events continue to update the app only while no valid manual preference is saved.

Arabic, Persian, Hebrew, and Urdu set document direction to RTL. Adding a UI message requires adding it to the English shape and all thirty translations; tests enforce structural completeness. The voyage features' words (`featureMessages.ts`) are a separate table in English and Russian with English as the fallback; translating them into the other languages is open work.

## 19a. Economy: finds, traders, upgrades

- **Gold** is the old `doubloons` (crates still pay into it). Everything else lives in its own key, `sailing-simulator-economy-v1` (`EconomyState`: upgrade levels, the bag, decor owned and put up, the keys of finds taken, newest last, at most `MAX_TAKEN_FINDS`).
- **Finds** are decided by a hash of their 40 m cell (`findsInCell`), so the sea floor is the same on every visit and a taken find stays gone. Under water (`SeabedLoot.update`) the finds within 70 m are laid out on `Simulator.groundBase` (the same bottom the diver swims over); a find within `PICKUP_REACH` of his eyes gives the `pickup` prompt (E): a chest pays straight into the purse, everything else goes in the bag.
- **Traders** stand on every island with a pier; within `TRADE_REACH` ashore the prompt is `trade` and E opens `ShopModal` (`SimulatorOptions.onTrade`). While a dialog is open (`Simulator.setDiverFrozen`) the skipper stands still and the keys are the dialog's; closing it captures the mouse again.
- **Upgrades** are applied in `Simulator.applyEconomy`: `VesselPhysics.engineBoost`, `FlareSystem.boost` (+ `EnvironmentSystem.setFlare` reach), `DiverController.gear` (swim speed, air), `UnderwaterWorld.setTorchBoost`, `Vessel.setMonitorLevel`/`setDecor`. The sonar sweeps every `SONAR_INTERVAL` from the yacht (`SeabedLoot.scan`) into the helm monitor and the chart (`ChartFeatures.sonar`, `traders`).
- **Progression**: every first level and most decor cost less than a shallow swim's junk; the top engine and sonar levels cost several chests (`tests/unit/economy.test.ts` keeps it so).

## 20. Quality and performance

| Preset | Max DPR | Pixel budget | Ocean segments | Shadow map | Foam density | Gulls / dolphins | Reef fish | Ocean detail | Sky detail | HDR pipeline | Bloom | MSAA |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: | ---: |
| Low | 1.0 | 1.0 MP | 96 | 512 | 0.45 | 3 / 2 | 35% | 0.30 | 0 | off | – | – |
| Medium | 1.25 | 1.7 MP | 144 | 1024 | 0.70 | 6 / 3 | 60% | 0.55 | 1 | on | 0.20 | 2× |
| High | 1.5 | 2.6 MP | 224 | 2048 | 0.90 | 6 / 4 | 100% (142 fish) | 1.00 | 1 | on | 0.26 | 4× |
| Ultra | 1.75 | 3.4 MP | 288 | 4096 | 1.00 | 6 / 6 | 120% | 1.00 + capillaries | 1 | on + GTAO + sun shafts (half res) | 0.30 | 4× |

**Ultra** is only ever the player's choice (not offered on touch devices; automatic mode tops out at high and steps down from ultra to high, `stepDown`). On top of high it adds: mirror at 0.6 of the screen, capillary ripple octaves in the ocean normal up close (`uMicro`), ground-truth ambient occlusion (`AmbientOcclusion.ts`: three's GTAO on the scene's own resolved depth, normals rebuilt from depth, applied only to surfaces above the water line because the sea writes no depth), sun shafts (`SunShafts.ts`: open sky round the sun above the horizon, radially blurred at half resolution, added in linear HDR before bloom; `Simulator.aimSunShafts` hides them below the horizon, at night, under water, behind the camera and under heavy cloud), 16× anisotropic filtering (`Simulator.applyTextureQuality`, never lowering what a texture asked for; also 2/4/8× on low/medium/high), meshes at full detail (`ScreenLod.fullDetail`), and the densest grass. 4× MSAA is used rather than TAA (no ghosting on moving waves and wakes) and planar reflections rather than SSR (the sea is one plane; SSR would miss everything off screen).

**Clouds and lens by preset.** Volumetric cloud map: none on low, 768 on medium (desktop only), 1024 on high, 1536 on ultra, with 40/52/64 march strides. Lens flare 0/0.7/0.85/1 and sharpening 0/0.16/0.24/0.28. All three need the HDR pipeline's half-float targets.

**Dense grass** (`GrassField.ts`, medium and up: reach 22/32/46 m, density 0.45/0.72/1): instanced clumps of curved blades on a jittered world grid, worked out per 8 m tile (three a frame, nearest first, cached), rich clumps within 13 m and sparse ones beyond, the field sinking into the ground at its edge, root and clump-centre occlusion, gusts rolling along the trade wind, back-lit translucency. `IslandSystem.turfAt` decides where it grows (the islands' grass line, thinning into clearings, never on rocks).

Ocean detail gates fragment work: above 0.2 the detail spectrum and one ripple layer are shaded; above 0.5 the finer ripple layer and the metre-scale chop are added; above 0.6 cloud reflections. Sky detail selects three- or five-octave clouds.

The drawing buffer never holds more pixels than the preset's budget (`budgetPixelRatio`): a Retina laptop at full screen renders about 2.6 million pixels on high instead of 4–5 million. Where the browser can time GPU work (`GpuTimer`, Chrome and Edge on desktop), `GpuGovernor` eases the render scale (down to `MIN_RENDER_SCALE`) while a frame costs more than `GPU_TARGET_MS` (8.5 ms, about half a 60 Hz frame) and back up when there is room, at most once every `SCALE_CHANGE_INTERVAL`; a GPU still overloaded at the lowest scale steps the preset down, and only a long idle one steps it up (the frame rate alone no longer raises the preset there, since a GPU can deliver 60 fps working flat out). Without GPU timing (Safari, on iPhone and iPad above all) the render scale follows the frame rate instead (`FrameRateGovernor`): below about 54 fps it steps down in proportion to the shortfall, after four seconds at a full frame rate it creeps back up (never to a scale that was too slow in the last 20 s), and a step that buys no frames is undone and held for 30 s (the CPU is the limit; a blurrier picture would gain nothing). The preset then falls back on the frame rate (`FpsJudge`), and only hears about slow windows once the scale is at its floor (`MIN_RENDER_SCALE`, 0.55): windows during start-up and after a preset change (shader compilation) do not count, nor do windows while the page is paced to 30 fps because another app has the focus; it takes four slow windows in a row to step down. Resizes are coalesced (`requestResize`, applied once the size has held for `RESIZE_SETTLE_MS`) and every resize starts the frame-rate measurement over (`QualityManager.noteDisruption`), so turning a phone neither reallocates the targets for every intermediate size nor counts its slow frames against the GPU; and on a touch device automatic mode never climbs back after stepping down (each preset change recompiles every shader, seconds of frozen picture on a phone: a step down then up after a rotation froze the game twice). Before this, switching to another app (to take a screenshot, say) dropped a session from high to low within seconds and left it there, aliased and flat. The canvas itself is not multisampled when the HDR pipeline will draw (it would only add a full-screen resolve every frame), and the context asks for the default power preference, so a laptop with two GPUs can stay on the efficient one.

Coarse devices start low. Adaptive quality observes FPS windows, steps down quickly when slow, and requires a long stable period above 58 FPS before stepping up. Coarse devices never automatically step to high.

Important implementation caveats:

- changing ocean segments replaces and disposes geometry at runtime;
- shadows can change with quality;
- a preset change resizes the HDR targets and their sample count;
- wake pool and wildlife counts are currently sized at construction and do not rebuild after a preset change;
- the palm shadow map is at least 1024² (2048² on high) and redrawn only when the light moves; the wake field is 512², 384² or 256²;
- `reflectionScale` sizes the planar mirror (`OceanReflection`, off on low, 0.35 on medium, 0.5 on high); it re-renders the scene without the ocean, wake, underwater group and sky, with no shadow pass;
- animation mixers are advanced at approximately 30 Hz while movement remains per-frame;
- all shader programs are compiled during loading against the render target the scene actually uses; nothing should compile during play (check `renderer.info.programs` before and after a day/night cycle);
- wake instance transforms are refreshed at approximately 30 Hz;
- on phones the per-draw-call CPU work of three.js, not the triangle count, is usually what limits the frame rate: the high preset draws about 125 calls per frame including the shadow, mirror and post-processing passes, the low preset about 50 (the archipelago, the ships and the larger flock added about 45 and 12); keep it there by batching fixed parts by material (`StaticBatching`), merging the parts of one rig (`SkinnedMerge`), letting meshes of one animal share their skeleton (`shareSkeletons`, so its bones upload once per frame), and culling instanced groups with a real bounding sphere;
- muting the sound suspends the `AudioContext` once the fade is done, so a muted simulator synthesises nothing; the next press (a trusted gesture) resumes it;
- the duplicate coachroof shells are left out of the planar mirror (`Vessel.mirrorSkipped`, about 90k triangles);
- the render loop and Web Audio suspend when the document is hidden, and `FramePacer` caps rendering at 60 fps (30 fps while the page is visible but unfocused), so a 120 Hz ProMotion display does not render twice as much; the mirror pass skips pixels with nothing mirrored nearby (one coarse tap).

Performance measures in place (keep them when changing these systems):

- loading: the first frame waits only for the yacht, her skipper, the dolphins and the gulls (about 2.7 MB of packed models, fetched from the moment the page's script runs, in parallel with the simulator's code: `startAssets.ts`); everything else follows after the first frame, one model at a time, then the ships one at a time. At 2 Mbit/s the start's downloads take about 21 s instead of 128 s. Every file is fetched by its content hash (`assetUrl`) and kept by the service worker for good (`versionedFirst`): a second visit downloads nothing (the old worker re-downloaded every model in the background on each visit). The worker is registered only once the scene runs, so installing it never competes with the start;
- fixed fields of position read hundreds of times a frame (the depth the animals steer by, `marineDepthAt`; the beach's calming of the waves, `shoreCalmAt`; the storm's shoaling) are read from lazily filled grids (`core/FieldCache.ts`, bilinear): beside an island this took the simulation from about 14 to 4.4 ms a frame in a headless profile. A beach crab re-judges the ground it stands on only after moving (`SeabedCrabs.standsHere`);
- the people (islanders and the skipper, 110k skinned triangles each) have screen-size levels (`FIGURE_LOD_STEPS`: full only within a few metres); the walker's shadow is drawn into the sun's shadow map only (an empty draw range elsewhere) at a permanent 12 %; the islanders are left out of the mirror; the crab models are simplified to about 2,200 triangles (`CRAB_TRIANGLES`; forty instances of the 6–17k-triangle sources cost over a million triangles a frame on a beach);

- `ScreenLod` gives the heavy authored meshes (ships, shark, whale, gulls; registered every 2 s, so new ships join) simplified index buffers by screen size; in a typical view about a quarter of their triangles are drawn, with no visible change. The simplification runs in a web worker (`LodWorker`, `LodSimplify`), one source geometry at a time: on the main thread a ship model arriving in the background stalled the game for a long frame;
- the shore guard's sweeps and the shore contact take one sample at the yacht first and skip the sweep when the nearest shore is far beyond its reach (a 1.3× margin on the first-order clearance), which on open water spares hundreds of coastline evaluations per physics step;
- the HUD's snapshot reaches React as a transition (`startTransition`), so the interface re-renders in short slices that yield to the next animation frame;
- volcanoes are drawn to `VOLCANO_DRAW_DISTANCE` on every preset (their plumes no farther), and the terrain's fog thins with height (the haze lies on the sea), so a far cone fades like its plume instead of turning into a ghost under it;
- the ocean fragment shader skips work that cannot show: sparkles outside the sun's glint lobe or in the distance, the whole foam block on calm open water, lace and patches away from shore, wakes and surf, the horizon haze where it is nil;
- the flat-frame probe reads its pixel column asynchronously (pixel buffer and fence on WebGL 2) and never calls a blocking `readPixels` in the frame;
- the production build skips three.js's per-program shader error check (`renderer.debug.checkShaderErrors`), which otherwise forces a synchronous compile on first use;
- coast distance (`distanceFromWaterline`, used many times a step by the shore guard, contact, ships and animals) evaluates the island with the smallest bound first, so the others are usually skipped exactly by their bound;
- the planar mirror is drawn every other frame (`Simulator.renderReflection`): rippled and blurred, a reflection one frame old cannot be told from a fresh one, and the ocean projects it with the texture matrix it was drawn with, so it stays registered on the water. It is drawn at once when the camera has moved 0.35 m or turned 1.5° since, when its zoom changed, and after a resize, a preset change or a rebuilt view (`mirrorStale`). With the ship shadow atlas redrawn every third frame (`ShipShadows`), this took the medium preset from about 305 to 265 draw calls per frame in a typical view;
- an island is built while the yacht sails (one per frame at most: its build is that frame's hitch), so its builders avoid work and allocations per vertex: the boulders' and shrubs' blobs share one welded unit icosphere per subdivision level and its index (`unitSphere`; `mergeVertices` keys every vertex by a string), the grass writes straight into typed arrays sized once for the most tufts the island can take (`GrassBuffers`, handed over as views when mostly full), the terrain into typed arrays of its final size with the coastline noise taken once per segment, the groves are merged in one pass (`mergeTransformed`), and normals and bounding spheres come from `FastGeometry`. Terrain, grass and groves come out identical value for value, the furniture to 2·10⁻⁵ m (its leaf speckle, hashed from positions, reshuffles). In a headless benchmark of 24 islands built three times each, a build took 68 ms on average instead of 170 (median 59 instead of 146, worst 279 instead of 556);
- each dolphin is one skinned mesh (`DolphinController.createVisual`): body, belly and mouth merge with `mergeSkinnedParts`, and the eyes (loose spheres beside the armature in the source) are first bound to the head bone by `bindToNearestBone`, so they also stay in the head as the spine bends; all dolphins share the merged material. Fittings under `SMALL_PART_RADIUS` (0.4 m: the helm's instruments and compass, cleats, lines) cast no shadow and are left out of the mirror (`Vessel.skipSmallParts`; the navigation lamps keep their reflection), and the bell's and the jib's parts are merged by material. The jib's normals come from `FastGeometry`. In a typical clear-day view this took the high preset from 248 to about 190 draw calls per frame (scene 144 → 118, mirror 70 → 46, shadow map 21 → 15) and the low preset from 139 to 113;
- the chart's fog shapes its edge from the cloud texture's alpha kept as numbers when the texture is made (`chartDraw.clouds`), never read back from the canvas (`getImageData` waits for the GPU).

Before increasing visual cost, measure the current bottleneck (`renderer.info.render.calls` and `.triangles` with `info.autoReset` off across the post-processing passes, texture uploads per frame, and a CPU profile of `render`). Favor shader detail, instancing, LOD, texture compression, smaller shadow casters, and bounded effects over more individual objects. The running simulator is `window.__simulator` in development, and in a production build when the page is opened with `?debug` (for profiling the shipped code; never otherwise).

**Handheld model memory.** `ModelResources` caps imported model textures at a 1024 px edge and approximately 12 MiB of decoded RGBA including mipmaps per model before GPU upload. Shared images are processed once and keep their sampler and colour-space settings. Source images still have to decode. `ScreenLod` drops registrations when a model or its ancestor leaves the scene and frees unused LOD index buffers while preserving shared source attributes. See [the mobile stability notes](docs/mobile-stability.md) for the remaining Safari verification.

**Sand** (`IslandSurface`) also has grain-scale micro-normals (faded below a pixel) and sun sparkle: per-cell facets on a grid sized to the pixel footprint (two levels blended) that flash when they mirror the sun into the eye, none in shade, on the swash or at night.

## 21. Local 3D asset manifest

The authoritative license text is `public/models/README.md`. Keep it synchronized with any asset replacement or modification.

Every model is packed for the web by `scripts/pack-models.mjs` (meshopt-compressed geometry with the exponential, octahedral and quaternion filters, vertices in triangle order, redundant keyframes dropped, WebP textures; decoded by `MeshoptDecoder`, `core/GltfLoading.ts`): 50 MB of models became 17 MB with no visible change (positions to 1/65 000 of a model's size, normals to a fraction of a degree, checked vertex by vertex against the originals). A new model is run through it, then `node scripts/asset-manifest.mjs` (content hashes and sizes, `core/assetManifest.ts`; a unit test fails while it is stale). Every model, texture and sound is fetched as `path?v=<hash>` (`assetUrl`): cached for good by the browser, the CDN (`public/_headers`) and the service worker, never revalidated.

| Runtime key | File | Approx. bytes | Approx. geometry | Stage | Runtime role |
| --- | --- | ---: | ---: | --- | --- |
| `yacht` | `yacht-sailboat-pbr.glb` | 1,030,000 | 165,361 triangles, 26 meshes | start (required) | Primary PBR catamaran |
| `dolphin` | `dolphin-animated.glb` | 60,000 | 3,728 triangles, rigged | start (required) | Swim and breach pod |
| `seagull` | `seagull-animated.glb` | 110,000 | 1,174 triangles, authored clips | start | Aerial flock |
| `traderMan` | `trader-man.glb` | 1,470,000 | 110,000 triangles, rigged | start | The skipper, an islander, the walker's shadow |
| `shark` | `shark-animated.glb` | 820,000 | 51,199 triangles, authored clips | later | Subsurface shark |
| `whale` | `blue-whale-rigged-pbr-v2.glb` | 830,000 | 38,784 triangles, rigged PBR | later | Submerged blue whale tail slap |
| `crabRed`, `crabBlue` | `crab-red.glb`, `crab-blue.glb` | 180,000, 350,000 | 5,988 and 17,004 triangles | later | Seabed and beach crabs |
| `traderWoman`, `traderPirate` | `trader-woman.glb`, `trader-pirate.glb` | 1,510,000, 2,110,000 | 110,000 triangles each, rigged | later | Islanders |
| `fishSchool` | `tropical-fish-school.glb` | 1,450,000 | 8,932 triangles, four species | later | Source of the four instanced reef-fish species |

Unused legacy files currently retained for provenance or possible comparison:

- `dolphin-animated-quaternius.glb`;
- `yacht-quaternius.glb`.

Do not silently switch the runtime manifest to these legacy low-detail assets.

### Asset acceptance checklist

For every new or replacement GLB:

1. verify license permits redistribution and adaptation;
2. add source URL, author, license, and transformations to `public/models/README.md`;
3. inspect byte size, triangle count, texture count, material count, rig, and clips;
4. confirm PBR textures use correct color spaces;
5. normalize pivot, forward axis, and scale exactly once;
6. test animated clone behavior with `SkeletonUtils.clone`;
7. ensure no source camera, light, floor, water plane, giant bounding proxy, or hidden collision mesh remains;
8. compress textures and geometry without destroying normals, tangents, skin weights, or morph targets;
9. add or update an asset test for minimum visual quality and maximum mobile weight;
10. update this manifest.

## 22. Testing requirements

Run these for a browser behavioural change:

```bash
npm test
npm run typecheck
npm run lint
npm run build:web
git diff --check
```

The verified web build runs `npm run test:rendered` before writing its startup marker. The Sites checkpoint performs its own build and rendered verification. For native work, follow Desktop verification above.

### Unit-test expectations by subsystem

- `tests/unit/skipper-hands.test.ts` checks independent finger motion, rigid segment lengths, nail displacement and exact return to the rest pose. In a Yarn PnP checkout run `yarn node --import tsx --test tests/unit/skipper-hands.test.ts`.

- Ocean: finite height/normal samples over a large world range, bounded summed slope, resolvable wavelengths, and a focused grid with a uniform centre and upward-facing triangles.
- Environment: bounded day/night state, the moon at `MOON_NIGHT_ELEVATION` (low enough to be in the usual views), readable night exposure, a finite palette that warms at dusk and stays readable at night.
- Wind: bounded, deterministic gusts and shifts.
- Islands: bathymetry that shoals toward a coast matching the rendered waterline; an archipelago of every size that keeps its channels and the start clear; an indexed coast search identical to the brute-force one; shader slots that always hold the nearest island.
- Ships: lanes clear of every coast that pass within reach of the yacht and start out of sight; ships that never touch land and keep apart over a long run; an anchored ship that stays put; a hull that pushes the yacht out; foam on the Kelvin arms; bounded, finite wake waves, nothing ahead of the bow, nothing from a stopped ship; the danger signal and recycling.
- Gulls: forward flight on coordinated, bounded banks; never in the water except to dive, land or take off; afloat on the swell when resting; every mode reached; an alarmed take-off when the yacht closes.
- Quality: presets that scale cost monotonically, with no post-processing on low.
- Engine: start from neutral selects slow ahead, active throttle is preserved, stop returns neutral.
- Physics: engine produces forward motion with believable inertia, no NaN, comparable outcomes at 60/120 Hz, buoyancy follows sloped samples, a correct sailing polar (no-go zone, fastest on a reach, heel to leeward, bounded leeway), realistic top speed, prop-wash steerage, correct helm sense, shaft spool-down, shoal drag without sticking, a beached yacht that rebounds and turns away, and a long seaway passage that stays finite and on the rendered surface.
- Wake: low-speed hull wake, stationary prop wash, monotonic strength, reverse symmetry, sample spacing that keeps the whole wake in the pool, the Kelvin angle; splash kinds scaled by contact energy, a slap far larger and longer-lived than a dolphin entry.
- Weather and surf: fair most of the time, clear at the start, occasional spells; waves that differ, break, run up and drain, sand that dries; a storm swell several metres high that the yacht rides and that dies out over the shelves.
- Lightning: none below a downpour, distant flashes only in a downpour, several strikes a minute in a storm; a leader, then return strokes that die within a second; thunder delayed by distance; a channel from cloud base to sea with branches above it, the same for the same seed.
- Render budget: the pixel budget caps large canvases; the governor lowers the scale under load, restores it, spaces its changes and asks for a preset change only at its limits; the frame-rate fallback ignores start-up stalls and unfocused pacing.
- Shore guard: under power the yacht turns away before touching and the helm is handed back with speed restored; a helmsman steering into an island never strands her; under sail the sheets are eased.
- Water contact: the sampler returns the displaced surface, motion fades with depth, ring waves spread and stay gentle, crossings have hysteresis.
- Islands and animals: dolphins around a coast never cross the beach or enter very shallow water; sharks and whales keep to deep water; a distant breach is rare, far, continuous and varied.
- Wildlife: forward-only swimmers with a real turning radius and overshoot-free depth holding; whales complete surfacing and lobtail, stay hidden most of the time, never raise the torso, never repeat displays back to back; dolphins never leap when calm or slow, leap only at speed in a continuous arc with the body along the path and re-enter head first, never enter the hull box; sharks stay mostly deep, show the fin rarely, never leave the water, never graze the keels, and beat their tails harder when accelerating; reef fish that swim forward with bounded turns, stay between reef and surface, keep off the beach, flee together and calm down.
- Rig: boom settles at the sheeting angle on the correct side, gybes slam and tacks do not, mirrored pivot pose is exact.
- Underwater light: red absorbed first, nothing above the surface, path bounded by view distance.
- Assets: detailed whale rig/clip/PBR/triangle/byte limits, visible island radius constraint, future model budgets.
- Localization: exactly thirty language entries, complete message keys, locale aliases, manual preference precedence, RTL set.
- Rendering: Loop subdivision keeps flat colours and normalised skin weights and rounds the shape; batching keeps world placement and outward-facing triangles (also for mirrored parts), finds stacked shells only within the tolerance, shares skeletons only for identical bindings, a merged skinned rig deforms exactly as its parts did and refuses textured or inconsistent rigs, distant fish keep their shape with far fewer triangles.

Add a pure helper and a unit test when introducing a new numerical rule. Three.js scene integration can remain in a controller, but thresholds, state transitions, and bounded dynamics should be testable without WebGL.

### Manual acceptance scenarios

When visual/browser testing is requested or available, cover at least:

- initial load on desktop and phone;
- sound enabled but locked, then enabled with one tap;
- page background/foreground followed by audio recovery;
- engine start from neutral and immediate prop wash;
- slow-ahead twin hull wake;
- forward and reverse wake;
- day → night → day repeatedly;
- sun fully behind a sail;
- moon and moon path visible at night;
- island edge through transparent water;
- approach and collision with a beach;
- dolphin cruise, bow ride, breath, leap at speed (low, high, paired, spinner), re-entry and splash; no leaps beside a slow yacht;
- shark silhouette at depth, fin at the surface, pass under the hulls, burst, long turns without reverse/upside-down motion;
- whale hidden at depth, surfacing with blows, fluke rise, physical strike, strong splash with lingering foam and rings, sounding;
- all four camera modes, swipe, pinch, double-tap;
- portrait and landscape safe areas;
- RTL language layout;
- 20–30 minute soak for memory growth, NaN, context loss, or decreasing FPS.

Do not claim browser or visual acceptance if only unit/build checks were run.

## 23. Error handling and lifecycle

Expected failure modes include optional GLB failure, required GLB failure, WebGL context loss, interrupted Web Audio, blocked local storage, resize/orientation changes, backgrounding, and component unmount.

Rules:

- required asset failure must show the React error card;
- optional asset failure must omit the feature and retain the rest of the scene;
- WebGL context loss stops the loop, including during startup. Recovery time counts only in the foreground.
- Context restoration clears the earlier error, resumes on Low, and restarts the loop when initialization is complete.
- audio interruption changes `audioReady` and waits for a trusted gesture;
- local-storage failure must not block the current language or control session;
- `dispose()` must be safe after partial initialization. Discard late async results, release model resources and close owned image bitmaps, and release the WebGL context when the React route unmounts.
- do not leave event handlers from an earlier simulator instance attached after hot reload or navigation.

## 24. Development workflow

### Install and run the browser game

```bash
npm ci
npm run dev
```

Use the URL printed by Vite/Vinext. For a local production preview, use `npm run start:web`. It compares the sources, config, and public assets against the verified build marker, rebuilds stale output, and opens the browser once the server listens.

### Before editing

1. inspect `git status --short`;
2. preserve unrelated user changes;
3. read the system file and its unit tests;
4. check `public/models/README.md` before changing an asset;
5. identify which system owns the state being changed.

### While editing

- use TypeScript types instead of unstructured global state;
- reuse scratch vectors in hot paths;
- avoid per-frame material, geometry, texture, array, or audio-node creation except bounded one-shots;
- add comments for coordinate transforms, browser lifecycle workarounds, and non-obvious rendering order only;
- keep thresholds named or tested;
- update tests and documentation in the same change.

### Before handing off

1. run the checks for the affected runtime and `git diff --check`;
2. inspect `git diff --stat` and the actual diff;
3. verify no generated output or downloaded source archive is staged accidentally;
4. deploy the browser game through the Sites checkpoint workflow when the user expects a published version;
5. commit and push to GitHub only when the user explicitly asks for it;
6. report exactly what was tested and whether the live deployment reached a terminal ready state.

## 25. Web hosting and deployment

`.openai/hosting.json` identifies the ChatGPT Sites project for the browser game. Use `npm run build:web` when selecting an explicit web build command. Desktop releases use the Unreal Shipping and DMG workflow above.

Operational rules for agents:

- initialize an editing session with the Sites edit command before modifying a hosted project;
- use a Sites checkpoint to build, commit to the Sites origin, publish, and verify the hosted version;
- pass user approval only when the user has explicitly requested publishing;
- if the checkpoint is asynchronous, monitor that exact project/deployment until terminal status;
- after monitoring, query deployment status directly from the primary agent before claiming success;
- do not invent or change the requested public slug casually;
- a green local build is not the same as a ready deployment;
- a Sites checkpoint may create the repository commit that is later pushed to GitHub.

The public site is currently expected at:

`https://enhanced-sailing-simulator-pro.anton-chepur.chatgpt.site`

If the deployment is unavailable, inspect the exact Sites project and deployment status. Do not substitute another random URL without user direction.

## 26. Git and remote policy

In this checkout, `origin` points to the GitHub repository at `https://github.com/Chepman32/Sailing-Simulator.git`, and the desktop development branch tracks `origin/desktopVersion`. The Sites project has its own deployment workflow. Confirm remote URLs and the requested target branch before an authorized push.

Fetch the target branch and inspect the commit graph and merge base. Preserve remote-only commits and reconcile with a normal fast-forward, merge, or safe rebase. For an authorized push of the web deployment, use `main` unless the user specifies another branch. Report the resulting hash. Force-push requires an explicit history-replacement request and review of the risk.

Do not commit every exploratory change. The standing project preference is to publish each completed version when requested/authorized, but commit and push GitHub only when the user explicitly asks.

## 27. Subsystem change checklists

### Changing water

- update shared wave definitions rather than duplicating formulas;
- compare CPU samples with visual displacement;
- check buoyancy, camera floor, wake height, and wildlife contact;
- test day/night colors and transparent shallows;
- inspect island aprons and seabed through the water;
- measure mobile FPS before increasing ocean segments or fragment-shader work.

### Changing physics

- keep forces in fixed update;
- bound every new acceleration or torque;
- preserve slow-ahead engine movement;
- verify reverse behavior;
- test NaN recovery and 60/120 Hz similarity;
- check grounding in shoal water and the inelastic shore boundary;
- re-run the sailing-polar, top-speed, and seaway tests after any retune;
- update telemetry only after integration.

### Changing wake or particles

- preserve two hull sources and independent prop source;
- sample primarily by distance;
- show prop wash while engine throttle is active at rest;
- place visuals on sampled water;
- keep materials visible in day and night;
- keep pool sizes bounded by quality;
- verify reset clears all arrays, counts, timers, and particle flags.

### Changing wildlife

- use a licensed rigged GLB;
- normalize the forward axis;
- preserve positive forward speed;
- use bounded turn/vertical dynamics and the shared swimmer, never a sine on the model's height;
- keep behaviour in a pure `*Behavior.ts` module and run it against the real sea in tests;
- avoid random new targets every frame; gate rare events with conditions, probabilities and cooldowns;
- keep state transitions finite;
- derive splash from tracked body points crossing the rendered surface;
- the fair-weather sea is a fresh breeze, matched against an aerial photograph: four sharp-crested wind-sea layers (`chopLayer`, ridged noise squared, 1–11 m, shading only) make the mosaic of bright and dark facets seen from above, steep chop crests spill into small white horses (`whiteHorse`), a big ship under way carries a band of white water along her side that widens aft and runs into her wake (`ShipMath` contact foam, CPU and GLSL twins), churned water glows turquoise under wakes (`bubbles`), and submerged bodies are darkened with depth so animals read as dark shapes;
- let the water hide what is submerged; never mask a body with a clipping plane or alpha cut (the sea is clear: looking down, more than half of what is seen comes from below — `clarity` in the ocean shader — and over the shelf the sand shows through almost as if dry);
- count the new animal's draw calls and bone uploads per frame; merge or share what the source file split;
- test the relevant pure helpers and asset constraints.

### Changing audio

- retain trusted-gesture flow;
- test locked, running, suspended, interrupted, and closed context states;
- preserve WebKit fallback and retry timeout;
- update `audioReady` UI, not just saved preference;
- keep engine mute independent from ambient sound;
- tune for phone speakers and compressor headroom;
- remove every new listener on dispose.

### Changing UI or localization

- keep panel minimized by default;
- retain persistent engine/rudder/throttle access;
- test phone portrait and landscape safe areas;
- keep touch targets large;
- add message keys to all thirty languages;
- test locale aliases and RTL;
- ensure canvas camera gestures do not receive control-panel drags, and that empty parts of layout containers do not swallow them;
- check the layout matrix in §18 with the panel open and closed;
- preserve semantic states and keyboard accessibility.

### Replacing a model

- verify license before download or inclusion;
- remove unwanted embedded floors, lights, cameras, and water;
- record adaptation details and attribution;
- optimize to a measured mobile budget;
- validate animation names, rig, textures, and clone behavior;
- add asset tests;
- check bounding box, pivot, forward axis, and in-scene scale;
- check close, far, and phone camera views.

## 28. Known limitations and deliberate technical debt

The following are known constraints, not invitations to bypass the architecture:

- audio is synthesized rather than based on recorded engine/wave/gull stems (no licensed recordings were reachable from the build environment); the radio's three internet stations need the network and SomaFM's servers, show no track titles (the stream's metadata is not exposed to the page), and on iOS their volume follows the device buttons only;
- the volcano's cone is island terrain and casts no sun shadow; lava, the barge's lights and the monolith's glyphs do not light their surroundings (only flares and lightning do);
- the yacht force model is intentionally lightweight and not a full six-degree-of-freedom naval solver: sails are sheeted automatically, the two engines are not independently controllable, and heave, pitch, and roll are oscillators driven by the water plane rather than integrated hull pressures;
- the volumetric clouds are seen from sea level only: the map is a view from the water, so a camera high above the sea (the drone, a flare shot) sees the same sky, and nothing flies through a cloud; cloud shadows fall on the sea and dim the key light for the whole scene at once, so an island a kilometre off is not shaded separately from the yacht;
- the lens flare knows the sun by its colour in the picture; a sun reddened and dimmed at the horizon gives a weaker flare than a physical lens would;
- ocean reflections combine the analytic sky with a planar mirror of everything above the sea at mean sea level (bent by the ripples, not by the swell's real geometry); there is no refraction or depth-based absorption because the scene depth is not sampled;
- whitecaps are a function of the instantaneous wave field and leave no persistent foam history;
- the wake and the surf only shade the water (normal, foam, colour); like the detail spectrum they do not move the yacht or the camera floor;
- palm shadows ignore the fronds' wind sway (the shadow maps are drawn from the rest pose);
- the ocean's own transparency is a blend rather than a refraction, and underwater absorption uses the uninverted wave height per vertex (a few centimetres of error);
- the yacht's three cabin meshes overlap substantially (about 140k triangles together, only one of them casting shadows); removing two of them changes the cabin's detail, so it needs an asset rework;
- reef fish are lifted from one rigged asset and animated procedurally; they do not use the asset's authored clip;
- the ships are procedural (no licensed ship model was reachable); they do not alter course for the yacht (her shore guard turns her away from their sides, and she rebounds if it cannot), only for shoals and each other, and the wildlife ignores them; ships converging in a tight spot can still pass closer than they should (the keep-apart test uses a fixed seed);
- the yacht's wet band and the underwater absorption use the swell without ship wakes (a few tens of centimetres in a wake);
- gull folding is an approximation by sweep, roll and a scaled hand; the rig has no legs or neck to animate;
- wake and wildlife capacities do not rebuild when changing quality after initialization;
- palms are procedural meshes with two levels (near / far, switched per island grove at `GROVE_DETAIL_DISTANCE`), not impostors; grass tufts and bush leaf cards are alpha-tested cards drawn only near the yacht;
- the steering is named by the simulation's convention (positive rudder and "starboard" turn the bow toward `+X`), which the right-handed renderer shows turning left from behind the yacht (see §5); the instruments follow the view, the names were left as they are;
- lightning bolts are flat ribbons facing the camera, drawn at most at 1.9 km; the lighting capture does not flash with them (the palette, key, hemisphere and environment intensity do);
- the dolphins (three skinned parts plus two eyes, textured) and the shark and whale are still drawn as their source meshes; the shark alone is 51k triangles when it is near enough to be drawn;
- yacht sail deformation is simplified compared with cloth simulation;
- camera collision guards water but does not perform general mesh collision with mast/islands;
- asset loading is parallel but does not yet use Draco, Meshopt, or KTX2 decoders;
- browser-level Playwright visual regression and long soak automation are not yet part of `npm test`.

Address these incrementally inside the owning system. Do not solve them by placing another script layer around the simulator.

## 29. Regression guardrails

Never knowingly ship any of these regressions:

- sound preference says on while there is no clear way to unlock audio;
- engine switch changes visually but leaves throttle neutral and yacht motionless;
- wake is absent at slow ahead or prop wash is absent immediately after throttle engagement;
- wake becomes one giant painted ribbon or a frame-rate-dependent trail;
- yacht heave uses a different surface than the rendered ocean;
- the yacht sticks in the sand or stops dead against a beach instead of rebounding;
- island geometry exposes a large circular underwater edge;
- island terrain is back-face culled from above, or palms stand in the sea;
- a custom shader skips the tone-mapping and colour-space chunks and so differs between the HDR and direct paths;
- sun or moon renders through the opaque sail;
- part of the sky stays dark after returning to day;
- night is unreadably black, or the moon is missing from the sky or out of the chase camera's frame when the yacht heads toward it;
- dolphins or sharks translate backward, flip upside down, pivot instantly, or freeze in place;
- the whale near the yacht shows its torso, repeats a display back to back, or splashes without its fluke contacting water; a breach happens close to the yacht or often;
- the shore guard holds the helm without the course being blocked, or circles in front of a beach;
- the sun or moon is drawn in front of clouds, or clouds cover the sky most of the time;
- with the volumetric map on, clouds are flat blobs again, show dither grain or tile seams, pop from pass to pass, differ between the sky and the sea's mirror, or a fair day's sky fills with cloud;
- the sea shows outlined, cut-paper patches (creased chop crests), or a cloud's shadow is drawn under a closed, stormy sky on top of the palette's own gloom;
- the lens flares for a sun hidden behind a sail, a cloud or an island, or its ghosts are bright enough to read as objects;
- a dolphin leaps at low speed, leaves the water outside a leap, or passes through a hull;
- an animal is hidden or revealed by a material trick instead of the water;
- procedural primitive animals replace failed GLBs;
- mobile settings open over the scene by default;
- engine switch, rudder, wheel indicator, or throttle disappears at a phone breakpoint;
- a manually selected language is overwritten by system auto-detection;
- a new translated string exists in only some languages;
- low FPS causes unlimited fixed-step catch-up or unbounded allocations;
- hidden tabs continue rendering and consuming audio resources;
- a change passes local TypeScript while production Sites build is broken.

## 30. Definition of done

A simulator change is complete only when:

- it is implemented in the correct owning module;
- old conflicting behavior has been removed rather than shadowed;
- state transitions are explicit and bounded;
- related resources dispose cleanly;
- relevant unit/asset/i18n tests are added or updated;
- checks for the affected runtime and diff whitespace checks pass;
- documentation and model licenses remain accurate;
- mobile performance and controls have been considered;
- the authorized Sites checkpoint reaches ready status when publication is requested;
- the exact tested commit is pushed to GitHub when, and only when, the user asks.

When uncertain, prefer a smaller coherent system change with an invariant and test over another isolated visual patch.


## Round notes (storm, steering, night)

- Storm sea: the storm preset's wave scale is 3.9; in a storm sea (`getSeaScale`) the yacht takes up more of the wave slope in pitch and roll (up to about 17° and 15° in a storm, 20° in a hurricane), and the outside cameras ride the swell more slowly than she does (`CameraController.rideY`), so she is seen climbing crests and dropping into troughs.
- Arcade helm (a game convention): `VesselPhysics` takes the yaw rate the helm asks for (`ARCADE_TURN_RATE` at full helm once the rudders bite) within about a tenth of a second and stops turning when it is centred; the keys move the helm at `KEY_HELM_RATE` 2.4 a second, a gamepad stick is the helm itself.
- Never aground: shallow water adds no drag; her way toward the shore is taken off and she is eased toward deep water (`SHALLOWS_PUSH`). Held still against a coast, a ship or the shallows while the player tries to move, she is eased off by herself after `AUTO_FREE_SECONDS` (`VesselPhysics.freeing`) and towed clear after `AUTO_TOW_SECONDS`.
- Night wildlife: swimming animals glow faintly blue-green at night (bioluminescence, `UnderwaterLight.apply(material, { glow: true })`, `uUnderwaterGlow`), and shows (a shark's fin, a breach) come about half as often (`MarineWorld.rarity`).
- Ships at night: an imported model carries its own lights (`modelLights`: lit windows over its accommodation, masthead, sidelights, stern and anchor lights read off its shape) and a grid of lit panes on the accommodation walls (`applyShipWindows`); point lights grow a little as a ship comes near. Model paint is matte (roughness ≥ 0.62) and the ship haze is a little stronger, so a far ship is not a crisp toy. Ship LOD is gentler (`SHIP_LOD_STEPS`).
- The ocean grid reaches 3.3 km each way (`OCEAN_SIZE` 6600, inside the 3.4 km far plane): ships and islands beyond the old 1.8 km edge stood over the painted horizon and seemed to hover.

## Round notes (helm, decks, volcano, economy, ultra)

- Space at the helm starts and stops the engine (with its own starting and dying sounds, a jolt of the camera (no steady tremor: see the helm view round notes) and the propeller wash); C centres the helm.
- Walking pace is the old running pace (`WALK_SPEED` 2.9 m/s), sprinting about 1.55× that; footsteps and head bob follow the stride, not the frame.
- Decks and shore objects are solid: `DeckField` rasterises the yacht's upright faces into walls (`blocked`, swept in small sub-steps so a fast walker cannot tunnel through a rail); on land `stepWalk` is swept the same way round trunks, rocks, buildings and traders. A swimmer is pushed off passing ships (`nearestHullClearance`).
- Jumping in (`plunge`) carries the diver about a metre down, then buoyancy brings him up unless he swims on down.
- Leaving the wheel and taking it back, the camera flies between the two views over `CAMERA_HANDOFF` (0.9 s, eased), never cutting.
- Volcanoes erupt every 6–10 minutes (randomised per volcano, `eruptionStart`), with a 30 s precursor: the plume thickens and darkens, a low rumble grows and the camera shakes when near (`VolcanoSystem.shakeAt`).
- The diver's sand ripples bend by a warp of their phase, not a rotation about the world origin (whose turn, multiplied by the distance from the origin, packed the crests into moiré stripes a few hundred metres out), and the pattern is worked out relative to a 2 km-snapped origin (`UnderwaterWorld.sandOrigin`).

## Round notes (helm keys, solid world, backpack, pins, life)

- Keys: a steering key turns the yacht only while held (`InputController.keyReturning`, back amidships when let go; the slider keeps its own setting). The sheet moved to Z / X; Q (or N) opens the chart, Tab the backpack, V cycles the yacht's views (also out of cinematic mode; on foot it says the views are at the helm).
- The throttle lever is never reset by the engine switch: a stopped engine drives nothing (`Simulator.drivenControls`), the lever stays where it was.
- Buildings are solid ashore: an island's furniture is rasterised into an `UprightGrid` (upright faces as height spans, sparse, 10 cm cells) the first time the skipper swims or walks near it (`IslandSystem.prepareWalls`); `stepWalk` asks `GroundWorld.blocked`. Rails, the lighthouse cottage and its garden wall, piles, posts and bollards stop him; a low wall can be jumped. Traders block walkers too.
- Volcanoes: the rim can be climbed and looked over, never crossed (`IslandSystem.wallBlocked`); the crater holds a lava lake (`VolcanoSystem.buildLake`: dark crust plates on convection cells, glowing seams, bursting bubbles).
- Whales, sharks and dolphins are capsules a swimmer is pushed out of (`WildlifeSystem.bodyClearance`, `SwimWorld.bodies`). Now and then (`WHALE_PASS_CHANCE`) the whale makes a slow pass right under a stopped yacht at `WHALE_PASS_DEPTH`, clear of her keels.
- The boom rises aft (`Vessel.raiseBoom`, `BOOM_RISE`): boom and mainsail are sheared up so they clear the helm station and the skipper; the steady helm view's eyes lag the heave by at most `STEADY_EYE_LAG`, so they never end up inside a panel.
- Wake and surf spray, and splash crowns, fade out within a metre or two of the camera (no white haze over a swimmer's view).
- Far ships sit on the mean sea level (the far sea cannot show the swell they ride) and never ride so high in ballast that the drawn hull's bottom leaves the water (`ShipSystem.measureDraft`).
- Sunny sky: `FAIR_CLOUD_COVER` 0.19 (a third of the cloud area of the old 0.23). Daytime fireworks are ten times rarer (`DAY_GAP`), night falling during a long daytime wait brings the next show after dark as usual.
- Cinematic mode films a long event once (`PHOTO_EVENT_GAP`) and a kind of subject at most once a minute (`PHOTO_KIND_REST`).
- The backpack is a 10 × 10 grid, a stack of up to 100 finds of one kind per slot (`bagStacks`, `bagHasRoom`); a full backpack takes nothing more (chests still pay into the purse). Stacks can be thrown out (`Simulator.discardStack`).
- Chart: traders appear once the yacht or the skipper has passed within `TRADER_CHART_RANGE` (`EconomyState.knownTraders`); three colour pins of the player's own (`Simulator.setChartPin`, `PINS_KEY`), placed and lifted by clicking the chart, shown on the minimap (at its edge when out of range).
- Seabed life: giant clams, anemones (swaying), tube sponges besides the corals, denser on the open bottom and more bommies (`reefDensity`); crabs scuttle round a diver (`SeabedCrabs`: sideways bursts, leg gait in the vertex shader, claws up and a hurried retreat when he comes close).
- By day the banner tow is the first low pass and every other one (`DAY_PASSES`).
- Ultra was made affordable: 3.4 MP budget, 4× MSAA, GTAO and sun shafts at half resolution with fewer samples (the shafts pass is skipped while the sun is hidden), mirror at 0.6, grass left out of the mirror and its instances written a few times a second at most, `ScreenLod.fullDetail` keeps meshes detailed three times further rather than never simplifying.

## Round notes (islanders, crabs, reef, underwater light, body sounds)

- Traders are the rigged models `public/models/trader-{man,woman,pirate}.glb` (simplified from the user's character files with glTF-Transform: weld, simplify to ~16 %, 1K textures), handed out by island id (`TRADER_MODEL_KEYS`). The models have only `walk`/`run` clips and no facial blendshapes, so everything is posed procedurally (`RiggedFigure`: per-frame reset to the bind pose, world-space bone turns, two-bone IK for arms and legs, feet kept flat). Behaviour (`Traders.poseRigged`): alone, at ease (weight shifts, breathing, glances, hands on hips now and then); a visitor within 12 m ashore is turned to and greeted (right hand raised and waved for `WAVE_TIME`, a nod, the head tilted); while he stands near, weight shifts every 2–4 s, glances aside and back, nods. No smile: the models have no face rig. The procedural `HumanFigure` stands in if the models fail to load.
- Crabs (`SeabedCrabs`, two habitats): the crab models (`crab-red.glb`, CC0 `crab-blue.glb`) turned legs-sideways/front +z by `crabKit`, instanced per material, legs stepping in the vertex shader (lateral vertices are legs; pair from position along the body; alternating sets). Seabed crabs round a diver (rear up when he comes close); beach crabs on the dry sand by the sea round a walker, dashing for the water when he comes within 4.5 m and vanishing into it.
- Bushes are no longer in the solid furniture: leafy masses (`leafMass`: a shadowed core from the atlas's solid strip and dozens of leaf-clump cards with spherical normals, `leafSway` attribute for the breeze), walked through with a rustle (`IslandSystem.bushAt`). None on a volcano.
- The crater's lip is rounded on both sides (`volcanoHeight`), and a walker may stand on the crest but not past it (`wallBlocked`, `VOLCANO_RIM * 1.005`). The lava lake is domain-warped convection: black glassy crust rafts, ridged-noise glowing cracks, incandescent lanes (blackbody ramp), a bright margin at the walls, gas bursts.
- Turf: `public/textures/grass.webp` (the user's photo, made seamless) and `grass-normal.webp` (derived), two layers (0.72 m, and 0.97 m turned 36°) blended by noise, structure laid over the island's own greens (`uGrassMap`, `uGrassReady`); the blocky hashed blade cells are gone. Grass blades darker and greener to match.
- Footsteps by surface (`BodySounds`, `IslandSystem.groundKind`): dry sand, wet sand, grass, pier planks (hollow knock, creaks), rock (volcano, boulders), deck; wading sloshes; swimming strokes (hand entry, bubble "bloops", pull, falling drops; sprint harder with kick churn); fin kicks under water; leaves rustling in a bush.
- Underwater: sunlight as a volume (`UnderwaterRaysPass`, half-resolution ray march through the water against the scene's depth, beams decided at the surface along the refracted sun, Henyey-Greenstein phase), replacing the billboard slabs whenever post-processing runs (depth textures are now always kept then). Brighter, bluer water; a diver's view of submerged things is less dimmed than the view from above; stronger caustics. Bigger, more colourful corals (`PALETTES`), coral heads (big reef rock crowned with colonies).
- Wildlife round a swimmer (`VesselState.swimmer`): dolphins roam ~9 m off and take turns diving to his depth; sharks patrol 9–16 m off at about his depth.
- Chart on foot: centred on the skipper, minimap 100 × 100 m, the full chart opening at 100 m across (`AFOOT_SPAN`), a walker marker with his view cone, piers drawn when zoomed in; Q opens it anywhere.
- The banner tow flies 38–52 m up, 70–140 m off, at 30–34 m/s, a 40 × 6.4 m banner readable from both sides; low passes are planned round the viewer (who may be ashore) and climb over any island on their track.

## Round notes (pause menu, chart afoot, beach swash, helm view, recorded body sounds)

- Pause menu (`app/components/PauseMenu.tsx`, words in `pauseMessages.ts`, all thirty languages): on foot or in the water Esc opens it (with the mouse held, the browser takes the Esc and only lets the mouse go: `DiverController` reports a pointer lock lost by the browser, not by a deliberate `releasePointer`, through `SimulatorOptions.onPointerLost`), and so does the ≡ button under the backpack. The world holds still behind it (`Simulator.setPaused` → `RenderLoop.held`: the last frame is drawn again, no update runs; `AudioSystem.setHeld` takes the master down). Pages: Resume, Graphics (the quality presets), Controls (key bindings, mouse sensitivity, invert vertical look; not on touch screens), Language, Sound, Back to the helm.
- Key bindings (`src/simulator/input/KeyBindings.ts`, one shared `keyBindings`, kept in `localStorage`): forward, back, left, right, jump, sprint, crouch, interact, torch, chart, backpack, helm. A key taken by another action is swapped onto that action's old key; Esc, M and H can not be bound. The arrow keys, right Shift, the Ctrl keys and N stay fixed alternates. On foot the interface's own keys (Q, Tab, T) follow the bindings and any other bound key belongs to the skipper alone.
- Jump: a press is held for `JUMP_BUFFER` (0.18 s) and a walker who has just stepped off a bump or a ledge may still spring for `COYOTE_TIME` (0.14 s); on deck too. A walker running down a slope keeps his feet on it (the follow reach grows with speed).
- The chart and its minimap live outside the sailing interface (which is hidden on foot): on foot the minimap shows the 100 m round the skipper, bottom left (top left under the gauges on touch screens), and Q opens the chart at 100 m across; the skipper stands still and lets the mouse go while it is open.
- The sea's own waves die on the beach (`SurfMath.shoreCalm`, `SHORE_CALM_NEAR`…`SHORE_CALM_FAR`, applied to every wave component on the GPU and in `OceanMath` through `setShoreCalmField`): a swell crest no longer floods metres of dry sand and then vanishes; the swash sheet drawn by the sand (`sheet`, a tinted, glossy film with streaming wavelets) is the water on the beach, running up and draining back alike.
- Shore guard: the hull keeps `GUARD_MARGIN` 0.5 m off the waterline; the guard looks ahead only as far as she needs to stop (`GUARD_BRAKING`), an approach governor slows her as the room runs out (`APPROACH_BRAKING`), and a pinch check takes the swing or the way off any hull point about to reach the margin (`hullPinch`). `SHORE_CONTACT_CLEARANCE` 0.45, `SHORE_CUSHION` 1.8, the shallows' push starts at 0.55 m of water. Lying bows-on to a beach with the throttle on is not "stuck" (`watchStuck` only frees her when the player drives away from the obstacle).
- Helm view: the head is braced against the boat (every quick movement shared, so the wheel, pod and compass stand still in the view), only her slow pitch and roll (`HEAD_SWING_RATE`) are taken out by the neck; the old heave lag (`STEADY_EYE_LAG`) is gone.
- The skipper at the wheel is the rigged man (`RiggedSkipper`, the `traderMan` asset scaled to the helm eye height, posed like the traders: hands riding the rim by IK, feet planted, balance spring, glances, gestures, the leap over the side); the procedural `Skipper` stands in when the model is missing.
- Recorded body sounds (`SampleBank`, `public/audio/*.mp3`, licences in `public/audio/README.md`): footsteps on sand, wet sand, grass, planks, rock and the deck, wading, swimming strokes, fin swirl, bubbles; the synthesis stays as the fallback. Going under (`Simulator.eyesUnder`, with hysteresis) brings a cloud of bubbles round the mask and the rush of the water closing over the head (`BodySounds.submerge`); coming up, the water streaming off (`emerge`). In-mask sounds are heard as soon as the head is under.
- Turf: the photo in its own colours (the island's green nudges the hue by a fifth), deeper between the blades, little sky sheen; blades lit on both faces; a few clumps round the feet on the low preset too.
- Bushes: clusters of four to seven leafy heads at different heights; sprays standing out of each mass, normals half the spray's plane, bigger leaves in the atlas.
- Lava lake: mostly crust (ropy grey-black) with orange cracks and lanes, colours kept under the bloom's blow-out; the lake's outer rings sag under the crater floor. Smoke puffs thin away round the eye (`LitPuffs`, `vNear`).
- Banner tow: 24–32 m up, 45–90 m off, 26–29 m/s, banner 58 × 9.5 m.
- Reef: staghorn as welded, tapering, branching limbs (no flat facets), corallite relief in the shader (`UnderwaterWorld.corallites`), saturated colony colours over brown bases, bigger colonies. A diver's view loses the reds with depth (the light came down the whole depth). The pod and the sharks are brought to the edge of a swimmer's sight (22 and ~30 m) when he goes in.

## Round notes (shadows ashore, look kept, round prices, favicon, recorded steps, lava, fireworks)

- Shadows ashore: the sun's shadow camera follows the walker (`shadowFocus`: the camera when afoot, the yacht otherwise; `EnvironmentSystem.setShadowReach`, 26 m ashore, 17 m aboard), so palms, islanders and crabs cast shadows round him. The walker himself is seen from his eyes and never drawn; his shadow is `WalkerShadow`, the rigged man (invisible: no colour, no depth) walking with him (IK stride, arm swing, bob).
- Mouse look after the chart or the pause menu: a click that closes either (outside the sheet, or a button) takes the mouse back at once; an Esc can not (the browser does not count it as a gesture), so the first key or press after it does (`DiverController.resumeLook`, `retakeLook`). The chart and the pause menu close on a click outside them; on a desktop the full chart is a framed sheet over a dimmed backdrop.
- No photo (cinematic) mode afoot or swimming: only from the helm.
- Prices: every upgrade price, decor price and find value is a multiple of 5 gold (25 past a thousand, `roundGold`), on the same 1.65× curve.
- Favicon and app icons from the user's picture (`public/favicon.ico`, `favicon-16/32.png`, `icon-192/512.png`, `icon-maskable-512.png`, `apple-touch-icon.png`); the service worker's cache is `v1-icon2`.
- Dolphins and sharks keep 6 m off the waterline (`MARINE_SHORE_KEEP`: the depth they see near the beach is squeezed to nothing).
- Steps, wading and swimming use the user's recordings (`step-ground-*`, `step-wood-*`, `step-water-*`, `swim-stroke-*`), varied per surface by pitch, filter and layered sand.
- Time of day: automatic by default, starting in the day; a saved choice is kept only once the player has made one (`autoTimeChosen`).
- Helm displays: read from the wheel they are redrawn at 30 Hz (`LIVE_INTERVAL`), not every 0.18–0.25 s, so the heading-up chart and the readouts no longer jump in steps under way.
- Lava: a walker is kept off the lava tongues as off the crater (`onLavaFlow`, the same course `VolcanoSystem` drapes its ribbons on: `lavaFlowPoint`).
- Fireworks: thirteen colours chosen in harmonies (`harmony`: hues at least three steps apart), shells in two and three colours (peonies that change colour or burst in halves, willows with coloured tips, coloured palms and strobes, double rings, pistils in a third colour), new shells (rainbow, dahlia, cluster of blooming bomblets, a heart turned to the onlookers), volleys with a colour per rocket, denser shells (`CAPACITY` 16000), and each burst's smoke lit in its colours (`haze`).
- Crabs on the seabed are bigger (0.45–0.95 m across); the traders' models were re-simplified from the originals at about 110k triangles with their own normals.

## Round notes (load time and frame rate)

- Models packed (`scripts/pack-models.mjs`): 50 MB → 17 MB, verified vertex by vertex against the originals; textures WebP; icons palette PNGs (580 KB → 130 KB each).
- Start split from the rest (`AssetManager` stages, `loadLater`, `adoptLateAssets`, `buildCrabs`, `Traders.setModels`, `ShipSystem.loadModelsInBackground`); the start's models prefetched with the page's script (`startAssets.ts`); the loading bar follows bytes.
- Content-hashed URLs (`scripts/asset-manifest.mjs` → `core/assetManifest.ts`, `assetUrl`), `public/_headers` (a year, immutable), service worker `v2-packed` (cache-first for hashed files, streamed to the page while stored; registered once the scene runs).
- Frame rate: `cachedField` grids for the animals' depth and the shore calm, crabs judge their ground only after moving, levels of detail for the people, the walker's shadow shadow-only and simple, islanders out of the mirror, crab models simplified.

## Round notes (what a second look found: crabs, figures, look, shadows, edge steps, helm, fireworks, night sky)

Most of this list had been "done" a round earlier and was reported again; each item was looked at in a running game (headless Chrome over the dev server, `window.__simulator`) before and after. What was actually wrong:

- **Shadows ashore** existed only from the medium preset: the low preset (where the automatic mode puts a slow machine by itself) drew none, so palms' neighbours, islanders and the walker had no shadow at all. `sunShadowsOn`: on a computer the sun casts at every preset (low: a 1024 map, the same soft filter; the plain filter hatched the sand). A phone below "high" still has no shadow map; there the islanders and the walker stand on `BlobShadows` (one instanced draw of soft ellipses laid away from the sun, `blobShadowShape`). The walker's shadow figure (`WalkerShadow`) now walks the deck with him too (`DiverController.deckFeetWorld`).
- **Mouse look after a card closes**: a browser grants pointer lock only inside a gesture, does not count Esc as one, and Safari wants the request in the very handler. `DiverController.resumeLook` now (1) asks at once, (2) lets the mouse's plain movement over the view turn the head while the lock is not held (`onMouseMove`, pointer hidden over the canvas, `looksWithMouse`), and (3) asks again at every gesture and on a 250 ms timer while `navigator.userActivation.isActive`. `closeChart` gives the look back inside the closing click or key (not in an effect after the render); every look request in `Simulator` goes through `resumeLook`. The chart sheet has a wider dimmed margin to click on.
- **Prices**: the formulas were round already; a *saved* bag still held finds worth 11 or 24 and the purse could be 137. `restoreEconomy` rounds each saved find with `roundGold`; the purse is rounded up (`roundPurse`).
- **Helm panel jitter at speed**: two causes. The camera's engine tremor grew with the revs (1–2 mm at ~10 Hz against a pod half a metre away, 3–4 px): removed, only the jolt of starting and stopping is left (`updateShake`). And the view was assembled from her angles one by one, which is not her attitude once she rolls: a quick roll swung the station sideways by `roll × (look pitch + neck pitch)`. `camera/HelmView.ts`: `view = yacht · faceForward · neck(slow roll, slow pitch) · look`, so everything quick is carried rigidly; the neck's rate falls with speed (`headSwingRate`, 1.6 → 0.45 1/s). `tests/unit/helmview.test.ts` drives the real hull flat out over the real sea and bounds the station's motion in the view per frame.
- **Figures dull and angular**: at full detail the models are fine; what was angular was their levels of detail (40 % from 4.5 m, 15 % from 15 m: a face with broken cheeks at talking distance) and normals crumpled at triangle scale (8–15° off their faces, seams disagreeing). `FIGURE_LOD_STEPS`: full within about 9 m, 40 % to 30 m. `brightenFigure` now also runs `smoothFigureNormals` (welded across seams, relaxed over neighbours, works on quantised normals), flattens the near-flat normal maps, and grades the texture colours in the shader (`FIGURE_GRADE`, `gradeFigureRgb`: saturation 1.28, darks lifted, a touch warmer).
- **Steps at the water's edge**: the wet-sand layer (`foot-wet-*`, 20–40 % of its energy above 6 kHz, crackling) and a full-level wading splash from 12 cm of water sounded like ice or broken glass. The `foot-wet` takes are gone; wet sand is the dull footfall over a soft synthesised give (`BodySounds.squelch`); a step counts as in water from `WADE_STEP_DEPTH` (5 cm) and the wading take comes in with the depth (`wadeDepthMix`, `wadeTone`: quiet, short and under a 1.3 kHz low-pass in a film of water, as recorded from about knee-deep).
- **Dolphins and sharks**: the band was 6 m for the body's *centre*; a 2.6 m dolphin's nose and a 5.6 m shark's came inside 5 m. `MARINE_SHORE_KEEP` is 10 m (`ShoreAvoidance.marineDepthExact`), and `keepOffShore` holds a hard line at `MARINE_MIN_SHORE` (5 m) plus half the body's length.
- **Crabs of the seabed**: 1.2–2.2 m across (were 0.45–0.95), fewer and spread wider (`CRAB_SETTINGS`).
- **Lava**: tongues and crater were already closed to a walker (a fuzz of 465 sprinting, jumping walks over the volcano never reached either); the keep-off round a tongue is now 0.9 m (`LAVA_KEEP_OFF`).
- **Fireworks**: every star draws its own path (`Star.tx/ty/tz`, a point following `streak` seconds behind: spokes from the burst that shorten into embers); shells a good third bigger and higher; a 15-hue palette of saturated colours (one strong channel: the old 5–6 in every channel summed to white-gold blobs), a show walking round the wheel cue by cue (`harmony(…, turn)`); and the deck fires between the shells (`groundEffect`: fans of seven comets on glittering tails, mines of two colours in crackle, mines along the deck in the finale).
- **Night sky**: no light plane sets out from dusk (`lowPassesFly`), one still up when night falls is gone (`LOW_PASS_NIGHT_END`); contrails fade smoothly to 0.24 of their daytime opacity (`contrailNightDim`; they used to step to 0.35).

## Round notes (far ships, fine particles, volcano spacing, handhelds, no desktop slider)

- **Ships near the horizon hung in the air.** The sea faded entirely into the sky's horizon colour between 640 and 1250 m, while a ship (hazed far less, on purpose) stood crisp at 2 km: a dark hull over a band of "sky". The sea now stays sea out to the ships (`HORIZON_FADE_START`/`END` 2500–3250 m, a gentler air term), and its haze is one shared GLSL function, `SEA_HAZE_GLSL` (`seaHazeAmount`), which `ShipSystem.applyShipHaze` also applies to a hull at its waterline (thinning over 11 m of height; `setSeaHaze` carries the weather's haze).
- **Particles.** Eruption: 110 bombs about a metre wide and up to 5200 cinders a hand's breadth wide (`SPARKS`, `sparkCount(detail)`, `sparkLife`), `EmberStreaks` keeps a spark at least 1.5 px; 400 smaller ash billows. Fireworks: shells of 300–660 stars drawn at `STAR_FINENESS` (0.42) of their size, twice the glitter, a faint smoke glow and a blink of a flash; fresh stars kindle (`starKindle`) and a streak carries no light at its tail's end, so a shell just burst is points, not a white ball. Both scale with the preset (`QualitySettings.particleDetail`: 0.35 / 0.6 / 1 / 1).
- **Volcanoes** were a single one (cell 1, 0). They now recur: one to every 8 × 8 cells (`VOLCANO_BLOCK`), never nearer than `VOLCANO_MIN_SPACING` (7.7 km) to another, over three times the range one is drawn at, so two are never in sight together. The first is still the one east of the start.
- **Handhelds.** `isHandheld()` is the main pointer being a finger (a touch-screen laptop used to count as a phone: no shadows, capped at medium). A handheld draws at 1.5 device pixels at least (`maxDprFor`; the low preset's 1 was a blur on a 3× screen; budget and governor still apply). The walking stick floats: its pad is the lower-left corner and it appears under the thumb (`DiverHud.Stick`, `steering.stickDeflection`: dead centre 12 %, full at 46 px). Layout, found by screenshots of 375×667, 568×320, 844×390 and 820×1180 with touch emulation: the afoot hint lay across the stick and buttons in portrait (now under the status row); the rotate note sat on the action column; at 568×320 the rudder slider had no track, the action row ran under the throttle (now wraps), the chart's pins sat on the zoom buttons and the shop's head left its goods 40 px; key caps (Esc, T, 1–4) are hidden on touch; the chart's hint speaks of taps on touch (`chartHintTouch`); pin chips are 44 px.
- **No rudder slider on a computer** (`coarsePointer` false): the card is the wheel (still draggable), the angle and "Center rudder" (`.rudder-control.no-slider`). Phones and tablets keep the slider.

## Round notes (the black screen behind the interface)

Now and then the whole scene vanished for up to several seconds, leaving the interface over the page's dark background (`#061923`), on computers and phones alike. Cause: the canvas was resized *after* its frame had been drawn. Giving a canvas a size empties it, and `RenderLoop.tick` calls `onFps` after `render`: the frame-rate governor changing the resolution, the automatic quality changing the preset, and the watchdog's `rebuildView` (from `watchFrame`, also after the draw) all resized then. The emptied canvas was shown until the next draw: one frame usually, but seconds after a preset change (every shader compiles before the next frame). `CanvasSizeGate` (`core/RenderHealth.ts`): `Simulator.resize()` applies at once only between a frame's start and its draw (or while loading); otherwise it waits for the start of the next frame (`render` → `applySize`). Verified in the browser: preset changes, `resize()` and `rebuildView()` between frames now cause no `setSize` outside a drawing task. A lost WebGL context looks the same and is still handled by `onContextLost`/`checkRecovery`.


## Round notes (fast travel, torch, thunder, storm swimming, crates, low-preset look)

- **Fast travel** (`map/TravelMath.ts`, `Simulator.travelDestinations` / `fastTravel`, the chart's "Fast travel" list): every place in the logbook and every trader the yacht has sailed past. A place on the water (barge, wreck, monolith) is reached aboard: the yacht lies in the nearest open water off it (`findOpenWater` with the shore, ships' hulls and the places' footprints), bow toward it, the skipper at the wheel. A place ashore is reached on foot: a volcano's beach `LANDING_INLAND` (7 m) in from the water on the side the traveller comes from, clear of the lava (`beachLanding`), or a few steps before a trader's porch facing him (`traderLanding`); the yacht lies at anchor in the nearest open water off that spot (`DiverController.placeAshore` stands him there from the wheel, the deck or the water). A click on a destination on the chart picks it (ringed, `ChartStyle.selected`); the page fades through `.travel-veil` while the world is moved.
- **Torch** (F, on foot, on deck and in the water): `UnderwaterWorld.updateTorch` drives the one `DiveTorch` spot light everywhere (weaker in air). It comes on by itself whenever the skipper goes under at night or night falls while he is down (`Simulator.autoTorch`); once the player switches it himself it is his until the next dive; at dawn a torch the dark put on goes off; back at the wheel it is pocketed.
- **Thunder** (`audio/ThunderSynth.ts`, `AudioSystem.strikeThunder`): synthesised from the bolt, after Few and Ribner & Roy: a tortuous channel (main leader homed onto the strike point, branches, a discharge spreading along the cloud base) of 9 m pieces, each an N-wave whose width grows with range and whose edges the air rounds off, radiated square to the piece (so pieces across the line of sight are the claps), plus the sea's mirror image; heard from where each piece is, so the sound starts when the nearest part arrives, cracks close by and only rolls far off. Compressed against a zero-phase level, played through a distance low-pass and a low shelf into a shared convolution echo (`thunderReverb`). The eruption's boom keeps the old `thunder()`.
- **Swimming in a storm**: the water carries a swimmer (`SwimWorld.drift` → `OceanSystem.orbital` → `oceanOrbitalVelocity`, linear-theory orbital velocity of every wave component, fading as e^(−k·depth)): forward under a crest, back in a trough, metres in a storm swell; the floating body is rolled and pitched by the slope under it over a body length, a little behind it (`waveRoll`, `wavePitch`).
- **Web dive input.** A tap on the dive control or the C/Ctrl binding schedules the first fin stroke even when the press and release land between frames. In `stepSwim`, explicit ascend or descend input controls vertical movement when the view is pitched. Releasing vertical input restores pitch-based swimming.
- **Crates** hold gold (40–220, rounded as a trader would) or, two times in five, the next level of an upgrade not yet at its top, cheaper ones likelier, fitted at once (`lootContents(item, unlocked, upgrades)`, `CrateReward`). The old cargo texts are gone.
- **Bigger finds**: floating bottle ×2.7, crate 1.85 m, flamingo ×1.65 (drafts and the bottle's glow to match); sea-floor finds are laid bigger than life by kind (`FIND_SHOWN_SCALE`: small things most, a chest hardly), their glints bigger and higher, the reach measured to the scaled top.
- **Whales** keep twice as far off a coast: their own depth field (`whaleDepthExact`, cached as `whaleDepthAt`) squeezes the shelf within `WHALE_SHORE_KEEP` (57 m) to under the 13.5 m they steer by; the hard line is ~43 m out (was ~21 m).
- **Tilt steering** puts the camera behind the yacht (chase) and gives back the previous view when it is switched off.
- **Engine sound toggle** shows muted (and a press asks for sound) while all sound is off.
- **The row of actions** is measured against the screen (`actionsFit`): it drops its labels when they do not fit (a tablet in landscape ran it off the edge) and wraps only if even the icons do not.
- **Cinematic view** ends whenever the skipper leaves the helm by any way (T used to leave it on for a walker).
- **Low and medium look**: on the low preset, frames drawn straight to the screen get the finish's colour through three's custom tone mapping (`DIRECT_FINISH_GLSL`: ACES, the finish's saturation and a touch of S-curve in every material's last line, no extra pass) and the vignette from the page (`.scene-vignette`). From the medium preset the sea mirrors the clouds (the ocean's `uDetail > 0.5`, the cheap unshaded cloud), and medium's bloom is 0.24 (its passes run anyway).
- **The floating triangle at the helm** was the brass cap of the cockpit lantern, "hung under the cockpit roof" of an earlier model: this yacht has no roof there, and the lantern itself shows only at night, so by day the cap hung alone in the air before the helm. The lantern now hangs from the boom on a lanyard (`Vessel.hangLantern`: ring, cap, glass between brass posts, foot; the light inside; it swings a little), its glass glowing at night.

## Story campaign "Aquilon" (src/simulator/story, src/simulator/combat, app/components/story)

Only **`/story` opens the main menu** (`MainMenu`: new game, continue, load, free sailing, settings) over a camera drifting round the yacht in a held low sun (`Simulator.enterMainMenu`/`setMenuView`; `StorySystem.enterMenu` stops the story without losing it). The root route `/` starts free sailing directly, regardless of `sailing-mode` in storage. `SimulatorOptions.storyEnabled` defaults to false and gates campaign entry commands; only `/story` passes true. The main menu’s free-sailing button navigates to `/`, and the free-sailing pause menu’s main-menu button navigates to `/story`. The first-visit controls card opens once the free scene is ready. The service worker caches each route’s HTML separately, including offline launches with query strings or a trailing slash. Two modes are played: the **campaign** (a story with missions, Vanguard's crewed patrol boats and armed people on foot, damage, guns) and **free sailing** (the sandbox as before: no story, no drones). The campaign's live progress is kept under `sailing-campaign-v1`; the pause menu (Esc, at the helm too, or the "Menu" scene action) saves to three slots and the story autosaves after each step at a quiet moment (`SaveGames`, pure and tested: campaign state, yacht and skipper pose, hour, weather, a 320×180 JPEG). Saving is refused during a cut scene, under fire and in a fade (`saveBlock`).

The living design document is `docs/campaign/` (Russian, the owner's language). It is the spec: when the owner sends new notes, update the document first, then the data. `docs/campaign/map.svg` is drawn from the game's own data by `npm run campaign:map`; regenerate it whenever a border or a place moves.

- **Data, not code.** Everything the story is made of lives in `src/simulator/story/content/` as typed data (`StoryTypes.ts`): factions and characters (`cast.ts`), the sectors as rings of shared borders and the story's places (`geography.ts`), the missions (`prologue.ts`, `m01.ts`), M01's people (`m01Cast.ts`) and their clothes (`looks.ts`), items and world rules (`index.ts`); the built places are in `src/simulator/story/levels/` (`stvor9.ts`, `m01Places.ts`). A plot change is a data change. Code changes only for a new kind of objective, effect or presence.
- **Coordinates in content are chart points**: metres east and north of the origin (`toWorld` makes x = −east, z = north). Places are fitted to the procedural sea by `AtlasMath.resolvePlace` (`island`: nearest island and a beach landing; `pier`: nearest porch; `water`: nearest open water; `point`: exact).
- **The engine is pure** (`CampaignMath`): progress by mission and step **id**; `advance` moves one step per mission per call and returns effects; `restoreCampaign` drops unknown missions, restarts a mission whose step vanished, and forgets a checkpoint that no longer exists, so the story can be rewritten under a saved game. `presenceNow` is declarative: what the world must hold now (drones, items, people) follows from progress, and `StorySystem.reconcile` makes it so (and puts it back after a reload).
- **`tests/unit/campaign-content.test.ts` is the guard for story edits**: unique ids, every reference resolvable, text in both languages, no mission loops, the sectors tiling the zone with no gaps or overlaps, every place in its sector and found in the sea, the Zodiac within a dive, and the whole story played through by synthetic facts. Run it after every content change.
- **No compulsory stealth** (a design rule): detection (`CombatMath.yachtSignature` + `stepSuspicion`) only decides when a drone attacks; nothing fails a mission for being seen. The sail's low signature is an advantage (first shot, intact salvage).
- **Cut scenes** (`Cutscene` in `StoryTypes`, `CutsceneMath`): shots anchored to `yacht`, `helm`, `skipper`, `drone:<group>`, `npc:<id>` or `place:<id>`, offsets `[right, up, ahead]` in the anchor's frame, eased moves, shake, effects cued as a shot begins, `hold` for a scene ended by a later `{do:"cut"}`. A step waits for a scene with `objective: {kind:"watch"}`; events like a ram with `{kind:"event", event:"rammed:<group>", after}`. While a scene runs the simulator directs the camera (`story.sceneCamera()` → `CameraController.direct`), holds the controls (`applyStoryHold`), and the interface letterboxes everything but subtitles and titles (`CinemaLayer`, `.is-cinematic`); holding Space/Enter (or the button) skips, firing the cues still to come; Esc opens the pause menu over the scene. Other story effects: `instruments` (her screens taken over by the alert, `HelmStation.setLockdown`; the HUD shows NO SIGNAL), `rig` (mast shot away: `Vessel.setRigBroken`, `VesselPhysics.sailPower`), `sound`, `wake` (eyes opening), `look`, `freeze`, `steer`, `time` (`cycleTimeForHour` sets the day cycle's clock).
- **Combat**: `DroneSystem` (behaviours `patrol`, `pass`, `strike`, `ram`; exact spawns and speeds for scripted moments; bursts; hits on the yacht reported to the story), `DroneModel` (procedural; its frame matches `CombatMath`'s hit zones: dome, jets only from astern, armoured hull), `CombatEffects` (on `effects/FxParticles`: one GPU particle pool, motion solved in the vertex shader — drag, gravity, a floor to bounce on — with additive glow and lit smoke in one premultiplied draw; tracers as stretched ribbons, muzzle flash and smoke, impacts by material (`metal`, `wood`, `fabric`, `stone`, `sand`, `flesh`), explosions with fireball, black smoke, embers, a dust ring, tracked debris with smoke trails, a light through `EnvironmentSystem.setFlare` and a screen-space shock ring in `PostProcessing.setShock`), `WeaponView` (the gun in his hands in first person: the authored pistol and rifle (`view-pistol.glb`, `view-rifle.glb`, `setModels`) or the procedural ones until they load, hands built in code, recoil springs, sway, bob, raise and lower, spent cases, reload driven through the rifle's own clip, and `inspect`: the look over a gun just handed over, in a straight arm; a story `draw` effect puts a gun in his hands after the line before it has been spoken), shots climb the view (`recoilClimb`) and come back down, `CombatAudio` (synthesised on `AudioSystem.mixer`, the story's sounds too), `Firearms` (the pistol: close range, `power` 0 so it never hurts a drone; the rifle; key **1** cycles holstered → pistol → rifle). The hull leaks below half (`VesselPhysics.leakDrag`), smokes below a quarter; at zero the story fades and resumes at the checkpoint.
- **Interface**: `StoryHud` (objective, hull and alarm, the voice, title cards, fade, the helm action, the rifle), `StoryOverlay` (waypoint and drone brackets moved every frame straight in the DOM from `SimulatorOptions.onOverlay`; never through React state), `CinemaLayer`, `MainMenu`, `SaveSlots`, `JournalModal`, and the chart's sectors, quarantine line and waypoint (`chartDraw.drawSectors`/`drawStoryOverlay`; the sectors only once the story's `map` is held). Keys: **1** guns, **E** the story's action at the helm (winch, patch; on foot the interact key covers talk), **L** journal.
- **Canon (the M01 scenario of 11 Nov 2026)**: no drones or robots anywhere in the prologue and M01. Aquilon is a surveillance network and pass regime; the shooting is done by Vanguard Naval's people, on crewed patrol boats (`DroneSystem` with `crewed: true` builds `PatrolBoatModel` and seats a crew of story figures, `BoatFigures.PatrolCrew`; behaviour `chase` follows from astern until `withdraw`). The prologue is a fast sport motor yacht that ends wrecked on the reef; M01 gives the skiff. The catamaran stays for free sailing and later missions.
- **Crafts**: `Vessel.setCraft("catamaran" | "sport" | "skiff")` hides the catamaran (model, rig, helm, skipper; her lamps' lights kept dark so the light count never changes) and shows a `CraftModels` boat; `VesselPhysics.handling` (`CRAFT_HANDLING`) sets her speed and turning. In the story's boats the skipper and passengers are `BoatParty` figures (flags `aboard:<id>`). `CampaignState.craft` persists it.
- **Boat models and story sound**: the sport yacht and the skiff come from `/models/sport-yacht.glb` and `/models/skiff-center-console.glb` (`AssetManager` keys `sportYacht`, `skiff`, loaded first among the later assets); `ModelCrafts` fits them to the craft frame (waterline, bow +Z, seats, the yacht's whitened livery and flybridge helm with the lockdown display, the skiff's turning outboard) and `Vessel.refreshCrafts` swaps the drawn stand-ins (`CraftModels`) for them when they arrive. `StoryAudio` plays the story's recordings (`/audio/story/…`): the voice of the line on screen (matched by its Russian words in `content/voices.ts`, or `Line.voice`; the subtitle lasts as long as the recording), one-shot effects (`{ do: "sfx" }`) and the step's looped bed (`Step.bed`, crossfaded takes). Cut scenes keep their eye out of terrain and level walls (`Simulator.clearShot`), except hand-placed `spot:` and `helm` eyes. Crewed boats get no screen brackets. The menus move with the arrow keys and tick softly (`menuNavigation`, `menuSound`).
- **Built levels** (`src/simulator/level`): `LevelSystem` stands a `LevelDefinition` while the story wants it (`presence: level`) and the camera is near; `TerrainPads` level the ground under it from the start; `LevelBuilder` lays boxes, walls with openings, slabs, stairs, props (`LevelProps`), named spots/areas/covers/interactables/switches and a walk graph; `LevelCollision` answers floors, walls, headroom, sight and rays for the walker, the guards and bullets. Sea rocks (`obstacle`) hold boats off.
- **People on foot** (`src/simulator/actors`): `ActorSystem` runs a roster (`Campaign.actors`, `presence: actors`), each with a brain (`ActorBrain`: routine, suspicious, search, combat, surrender, scripted, follow), a rigged body (`ActorBody`: recoloured trader models with kit, `ActorLooks`; Mark and the Vanguard men are the authored characters `fig-mark`, `fig-guard-a`, `fig-guard-b`, adapted when they load by `FigureAdapt` (`standFigure`, `retargetGait`) and drawn as made; a contractor man is one of the two soldiers by a hash of his look; walking and running are phase-locked to the ground speed, and empty hands hang by the sides (`hangArms`) so no figure stands in its bind pose), sight through the levels, hearing, radio, cover, bursts. The player's `PlayerHealth` (four self-healing segments, a bandage on B), crouch on C, reload on R, quiet takedown on E from behind. A fall fades to black and restores the campaign as it was at the checkpoint (`StorySystem.playerDown`).
- **M02/M03 machinery**: the prologue yacht is `/models/motoryacht-35.glb` (`ModelCrafts`: helm seat under the hardtop, the chart screen showing `HelmDisplay`, a `deck` region the skipper scrambles over in the flood scene). The **Albatross** (`CraftKind "albatross"`) is drawn in code (`CraftModels.albatross`) with a stern 12.7 mm gun on a pintle (`mount`); story flag `gunner` hands the player that gun (`Simulator.directGunner`, `fireMountedGun`, heat in the overlay) while the story **pilot** (`{do:"pilot", route}`, `Simulator.updatePilot`) steers. Chase boats with `vulnerable: true` can be stopped (`stopped:<group>`). **GantryCrane** (`src/simulator/level/GantryCrane.ts`) is M03's yard crane: travel/cross/hoist axes with eased speeds and a swinging load, driven while flag `crane` is set (W/S, A/D, R/F, Space), reporting `crane:<load>:<zone>` events. A story `draw` with `inspect` puts the gun away again once it has been looked over.
- **Story conditions**: `Condition` (flags, areas, spots, people's positions, alert, health, stillness, crouch, quiet, events, `any`), `Trigger`s (fire once or `every` s), `Use`s (things worked with E, optionally held), `Optional` side goals, objectives `flag`/`use`/`when`, flags in `CampaignState.flags` (`down:`, `used:`, `t:`, `sw:` switch values restored when a level is rebuilt). Effects `actor`, `alarm`, `switch`, `craft`, `board`, `put`, `heal`, `ammo`, `withdraw`, `flag`, `time` with `hold` (the day held at a real day's pace, `CampaignState.clock`). Cut-scene anchors also `actor:<id>` and `spot:<level>:<name>`.
- Story people stand on a trader's porch (`presence: npc`), replacing that island's trader while the story keeps them there (`StorySystem.castIslands`), or on a spot of their own facing a place (`face`); they use the trader models, with `kit: "armed"` adding Holloway's open vest and slung rifle (`StoryKit`). `presence: props` lays out scenery sets (`flotsam`, `tracks`: `StoryProps.placeSet`).
