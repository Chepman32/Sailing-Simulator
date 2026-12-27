"""Bake the opaque shadow casters for the walkable house meshes in Unreal."""

import unreal


def bake(part):
    assets = unreal.EditorAssetLibrary
    path = "/Game/MegaIsland/IslandHouses/" + part
    source = assets.load_asset(path)
    shadow_path = path + "Shadow"
    if assets.does_asset_exist(shadow_path):
        shadow = assets.load_asset(shadow_path)
    else:
        shadow = assets.duplicate_asset(path, shadow_path)
    if not source or not shadow or not unreal.CoralMaterialAuthoring.build_house_shadow(source, shadow):
        raise RuntimeError(f"Could not extract opaque sections from {path}")
    if shadow.get_num_sections(0) != 1 or not assets.save_loaded_asset(shadow):
        raise RuntimeError(f"Failed to save single-section caster {shadow_path}")
    unreal.log(f"{part} shadow sections {source.get_num_sections(0)} -> 1")


for part in ("Shell", "Interior"):
    bake(f"Haus/Haus/StaticMeshes/SM_SuppliedHaus{part}")
    bake(f"PilotHouse/SM_PilotHouse{part}/StaticMeshes/SM_PilotHouse{part}")
    bake(f"Modern15/StaticMeshes/SM_M15_{part}")
