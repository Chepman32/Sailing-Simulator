"""Cook the mastered mono effects and uninterrupted engine loops."""
from pathlib import Path
import unreal

source = Path(__file__).resolve().parents[2] / "RawAssets/Audio/Coastal"
loops = {"MarineDiesel", "JetSkiEngine", "Outboard", "BannerEngine", "AerobaticEngine"}
tools = unreal.AssetToolsHelpers.get_asset_tools()
for path in sorted(source.glob("*.wav")):
    task = unreal.AssetImportTask()
    task.filename = str(path)
    task.destination_path = "/Game/Coastal/Audio"
    task.automated = task.replace_existing = True
    tools.import_asset_tasks([task])
    sound, = task.get_objects()
    looping = path.stem in loops
    sound.set_editor_property("looping", looping)
    sound.set_editor_property("compression_quality", 94 if looping else 86)
    if looping:
        sound.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT)
        sound.set_editor_property("loading_behavior", unreal.SoundWaveLoadingBehavior.FORCE_INLINE)
    if not unreal.EditorAssetLibrary.save_loaded_asset(sound, only_if_is_dirty=False):
        raise RuntimeError(f"Unable to save {path.stem}")
