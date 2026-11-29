"""Reimport the joined seabed, island aprons and their collision without rewriting the level."""

import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_materials import ASSETS, ROOT
from coastal_layout import CAYS
from seabed_relief import TYPES
from world_surfaces import apply


coasts = [cay.name for cay in CAYS] + ["ReefShelf","Volcano"]
os.environ["SAILING_REIMPORT_MESHES"] = ",".join([f"Seabed{kind}" for kind in TYPES]+coasts)
from create_coral_pass import enable_mesh_collision, import_mesh

materials = {"coastalground": ASSETS.load_asset(f"{ROOT}/Materials/M_CoastalGround"),
             "boulder": ASSETS.load_asset(f"{ROOT}/Materials/M_Boulder")}
for name in TYPES:
    asset = import_mesh(f"Seabed{name}", materials, nanite=False, subfolder="/Seabed")
    enable_mesh_collision(asset, double_sided=name == "Cave")
    if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError(f"Could not save collision for {asset.get_name()}")
for name in coasts:
    surface = ASSETS.load_asset(f"{ROOT}/Materials/M_VolcanicRock") if name == "Volcano" else materials["coastalground"]
    import_mesh(name,surface,collision=True)
for path in (f"{ROOT}/Materials/M_CoastalGround", f"{ROOT}/Materials/M_VolcanicRock", "/Game/MegaIsland/Materials/M_Ground"):
    surface = ASSETS.load_asset(path)
    if apply(surface):
        unreal.MaterialEditingLibrary.recompile_material(surface)
        if not ASSETS.save_loaded_asset(surface,only_if_is_dirty=False):
            raise RuntimeError(f"Could not save {path}")
unreal.log("Seabed, cave, reef and island shelf geometry imported")
