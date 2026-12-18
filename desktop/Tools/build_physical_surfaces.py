"""Create or update the physical materials used by Coral Pass, preserving asset references."""

import math

import unreal


# Surface index in DefaultEngine, density in g/cm³, sliding and static friction,
# restitution, coastal and settlement materials. Values are simulation tuning.
SURFACES = {
    "Asphalt": (1, 2.30, .74, .88, .05, "", "Asphalt Roadway"),
    "WoodPier": (2, .68, .41, .56, .12, "CoastalTimber StationWood FindDriftwood", "Timber"),
    "Sand": (3, 1.65, .69, .83, .01, "CoastalGround", ""),
    "Grass": (4, .38, .59, .75, .03, "DuneGrass", "LawnBlades"),
    "InteriorTile": (5, 2.55, .48, .62, .08, "", "Marble"),
    "Metal": (6, 7.85, .32, .45, .12, "MarineSteel StationIron StationBrass", "Rail"),
    "Concrete": (7, 2.40, .64, .81, .07, "QuayConcrete", "Concrete Paving Sidewalk StreetKerb"),
    "WetRock": (8, 2.65, .28, .39, .06, "TidalRock Boulder", ""),
    "Soil": (9, 1.48, .66, .80, .02, "", "Ground"),
    "Seawater": (10, 1.025, .0, .0, .0, "CoralWater", ""),
    "Gelcoat": (11, 1.55, .24, .32, .04, "SaltwaterGelcoat", ""),
    "DryRock": (12, 2.65, .68, .84, .09, "StationRock StationGranite VolcanicRock LighthouseStone", ""),
}


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {asset.get_path_name()}")


def main():
    assets = unreal.EditorAssetLibrary
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    folder = "/Game/Coastal/Physics"
    for name, (index, density, friction, grip, bounce, coast, city) in SURFACES.items():
        path = f"{folder}/PM_{name}"
        changed = not assets.does_asset_exist(path)
        if changed:
            physical = tools.create_asset(f"PM_{name}", folder, unreal.PhysicalMaterial, unreal.PhysicalMaterialFactoryNew())
        else:
            physical = assets.load_asset(path)
        fields = dict(density=density, friction=friction, static_friction=grip, restitution=bounce,
                      surface_type=getattr(unreal.PhysicalSurface, f"SURFACE_TYPE{index}"))
        # A wet surface limits grip. A soft hull limits rebound against hard piles.
        if name in ("WetRock", "Seawater"):
            fields.update(override_friction_combine_mode=True, friction_combine_mode=unreal.FrictionCombineMode.MIN)
        if name in ("Gelcoat", "Seawater"):
            fields.update(override_restitution_combine_mode=True, restitution_combine_mode=unreal.FrictionCombineMode.MIN)
        for key, value in fields.items():
            current = physical.get_editor_property(key)
            if current != value and not (isinstance(value, float) and math.isclose(current, value, abs_tol=1e-6)):
                physical.set_editor_property(key, value)
                changed = True
        if changed:
            save(physical)
        for group, names in (("Coastal", coast), ("MegaIsland", city)):
            for material in names.split():
                asset = assets.load_asset(f"/Game/{group}/Materials/M_{material}")
                if not isinstance(asset, unreal.Material):
                    raise RuntimeError(f"Missing material {group}/{material}")
                changed = asset.get_editor_property("phys_material") != physical
                if changed:
                    asset.set_editor_property("phys_material", physical)
                if material == "FindDriftwood" and not asset.get_editor_property("used_with_instanced_static_meshes"):
                    unreal.MaterialEditingLibrary.set_base_material_usage(
                        asset, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
                    changed = True
                if changed:
                    save(asset)
        unreal.log(f"Physical surface {index} {name}")


if __name__ == "__main__":
    main()
