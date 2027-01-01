"""Import the Mac start screen's one-shots for the Unreal save browser and title."""
from pathlib import Path
import unreal

source = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())) / "Menu"
tools = unreal.AssetToolsHelpers.get_asset_tools()
for cue in ("Hover", "Select", "Back"):
    task = unreal.AssetImportTask()
    task.filename = str(source / f"{cue}.wav")
    task.destination_path = "/Game/MenuSounds"
    task.automated = task.replace_existing = True
    tools.import_asset_tasks([task])
    sound, = task.get_objects()
    sound.set_editor_property("looping", False)
    sound.set_editor_property("compression_quality", 100)
    sound.set_editor_property("loading_behavior", unreal.SoundWaveLoadingBehavior.FORCE_INLINE)
    if not unreal.EditorAssetLibrary.save_loaded_asset(sound, only_if_is_dirty=False):
        raise RuntimeError(f"Unable to save {cue}")
