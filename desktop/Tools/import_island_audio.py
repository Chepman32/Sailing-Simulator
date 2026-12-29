"""Import the player's individual shoe contacts and the four resident voices."""
from pathlib import Path

import unreal


source = Path(__file__).resolve().parents[2] / "RawAssets/Audio/Island"
surfaces = ("Deck", "Wood", "Sand", "WetSand", "Grass", "Rock", "Water", "Asphalt", "Tile", "Metal")
steps = [f"{gait}_{surface}_{i:02}" for gait in ("Walk", "Run") for surface in surfaces for i in range(1, 7)]
lines = [f"SW_Talk_{actor}_{i:02}" for actor in ("June", "Miles", "Rae", "Finn") for i in range(1, 14)]
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
routing = "/Game/Audio/MegaIsland/Routing/"
npc = assets.load_asset(routing + "SC_NPC")
attenuation = assets.load_asset(routing + "SA_NPC")
if not npc or not attenuation:
    raise RuntimeError("Import Meridian audio routing first")

for names, folder in ((steps, "/Game/Coastal/Audio/Footsteps"), (lines, "/Game/Audio/MegaIsland/Dialogue")):
    tasks = []
    for name in names:
        task = unreal.AssetImportTask()
        task.filename = str(source / (name + ".wav"))
        task.destination_path = folder
        task.automated = task.replace_existing = True
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    for task, name in zip(tasks, names):
        sound, = task.get_objects()
        if sound.get_name() != name or sound.get_editor_property("num_channels") != 1:
            raise RuntimeError(f"Expected mono SoundWave {name}")
        sound.set_editor_property("looping", False)
        sound.set_editor_property("compression_quality", 92)
        sound.set_editor_property("loading_behavior", unreal.SoundWaveLoadingBehavior.FORCE_INLINE)
        if names is lines:
            sound.set_editor_property("sound_class_object", npc)
            sound.set_editor_property("attenuation_settings", attenuation)
        if not assets.save_loaded_asset(sound, only_if_is_dirty=False):
            raise RuntimeError(f"Unable to save {name}")
    unreal.log(f"Saved {len(tasks)} island recordings in {folder}")
