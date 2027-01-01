"""Recompile the in-use shore and pier finishes without replacing actors in Coral Pass."""

import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mega_island as island
import coastal_materials as coast


def main():
    if os.environ.get("SAILING_GROUND_LIGHTING_ONLY") == "1":
        coast.save(coast.ASSETS.load_asset(f"{coast.ROOT}/Materials/M_CoastalGround"))
        return
    source = Path(__file__).resolve().parents[1] / "Saved/CoastalSources"
    if os.environ.get("SAILING_BEACH_ONLY") == "1":
        os.environ["SAILING_REBUILD_MATERIALS"] = "ground,loose_sand"
        coast.create_materials(source)
        os.environ["SAILING_REFRESH_COASTAL_MATERIALS"] = "M_IslandTree02_1,M_JacarandaTree_2,M_CoconutPalm_0"
        coast.downloaded_coastal_materials(source, ["IslandTree02", "JacarandaTree", "CoconutPalm"])
        return
    if os.environ.get("SAILING_CRABS_ONLY") == "1":
        for kind in ("Red", "Blue"):
            coast.crab_material(kind, source)
        return
    if os.environ.get("SAILING_FOAM_ONLY") == "1":
        coast.storm_spindrift(source)
        coast.water(source)
        return
    if os.environ.get("SAILING_REEF_ONLY") == "1":
        from import_seabed_life import benthic_material
        benthic_material()
        coast.reef_coral_skin("M_ReefCoral")
        return
    if os.environ.get("SAILING_REBUILD_MATERIALS"):
        coast.create_materials(source)
        return
    if os.environ.get("SAILING_DENOISE_ONLY") == "1":
        coast.scene_denoise()
        return
    if os.environ.get("SAILING_SURFACE_FILTERS_ONLY") == "1":
        coast.scene_denoise()
        coast.shore_blades("M_DuneGrass", False)
        coast.shore_blades("M_SeaGrass", True)
        coast.water(source)
        return
    if os.environ.get("SAILING_BARK_ONLY") == "1":
        os.environ["SAILING_REFRESH_COASTAL_MATERIALS"] = "IslandTree02,JacarandaTree"
        coast.downloaded_coastal_materials(source, ["IslandTree02","JacarandaTree"])
        return
    if os.environ.get("SAILING_SHORE_CONTACT_ONLY") == "1":
        coast.shore_blades("M_DuneGrass", False)
        for name in ("M_TidalRock", "M_Boulder"):
            asset = coast.ASSETS.load_asset(f"{coast.ROOT}/Materials/{name}")
            if not asset.get_editor_property("used_with_instanced_static_meshes"):
                coast.save(asset)
        island.city_materials({"Timber", "Concrete", "Rail"})
        return
    coast.airborne()
    coast.storm_spindrift(source)
    if os.environ.get("SAILING_COAST_AIR_ONLY") == "1":
        return
    coast.scene_denoise()
    coast.coastal_pane()
    coast.distant_sky(source)
    maps = coast.import_textures(source)
    coast.ground(maps, coast.forest_floor_maps(source))
    coast.pbr("M_TidalRock", maps["coast_rocks_03"], arm=True, wet=True)
    coast.pbr("M_Boulder", maps["boulder_01"], arm=True, wet=True)
    coast.shore_blades("M_DuneGrass", False)
    coast.foliage()
    if (source / "CoastalModels/materials.json").exists():
        trees = ["CoconutPalm", "IslandTree02", "JacarandaTree"]
        os.environ["SAILING_REFRESH_COASTAL_MATERIALS"] = ",".join(trees)
        coast.downloaded_coastal_materials(source, trees)
    else:
        unreal.log_warning("Keeping the imported coconut atlas. Prepare CoastalModels to rebuild it.")
    island.city_materials({"Timber", "Concrete", "Rail"})
    unreal.log("Coastal finishes saved")


if __name__ == "__main__":
    main()
