"""Run in Unreal with -ExecutePythonScript after prepare_phone.py and phone_art.cjs."""
from pathlib import Path
import os
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_materials import ASSETS, TOOLS
from create_coral_pass import import_mesh, SOURCES

for name in ("PhoneAtlas", "PhoneHorizon"):
    task = unreal.AssetImportTask()
    task.filename = str(SOURCES / (name + ".png"))
    task.destination_path = "/Game/Coastal/Interface"
    task.automated = task.replace_existing = task.save = True
    TOOLS.import_asset_tasks([task])
    art, = task.get_objects()
    art.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    art.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    art.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    art.set_editor_property("never_stream", True)
    ASSETS.save_loaded_asset(art, only_if_is_dirty=False)

if not os.environ.get("SAILING_PHONE_ART_ONLY"):
    import phone_materials
    glass = phone_materials.glass
    case = ASSETS.load_asset("/Engine/EngineMaterials/DefaultMaterial")
    phone = import_mesh("Durianphone", case, nanite=False)
    phone.set_editor_property("allow_cpu_access", True)
    slots = [str(m.get_editor_property("material_slot_name")) for m in phone.get_editor_property("static_materials")]
    slot = slots.index("screen")
    phone.set_material(slot, glass)
    ASSETS.save_loaded_asset(phone, only_if_is_dirty=False)
    unreal.log(f"Durianphone slots: {slots}")
