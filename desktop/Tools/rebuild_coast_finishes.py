"""Recompile the in-use shore and pier finishes without replacing actors in Coral Pass."""

import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_mega_island as island
import coastal_materials as coast


def main():
    source = Path(__file__).resolve().parents[1] / "Saved/CoastalSources"
    coast.airborne()
    coast.storm_spindrift(source)
    if os.environ.get("SAILING_COAST_AIR_ONLY") == "1":
        return
    coast.coastal_pane()
    coast.distant_sky(source)
    maps = coast.import_textures(source)
    coast.ground(maps, coast.forest_floor_maps(source))
    coast.pbr("M_TidalRock", maps["coast_rocks_03"], arm=True, wet=True)
    coast.pbr("M_Boulder", maps["boulder_01"], arm=True, wet=True)
    coast.shore_blades("M_DuneGrass", False)
    coast.foliage()
    if (source / "CoastalModels/materials.json").exists():
        os.environ["SAILING_REFRESH_COASTAL_MATERIALS"] = "CoconutPalm"
        coast.downloaded_coastal_materials(source, ["CoconutPalm"])
    else:
        unreal.log_warning("Keeping the imported coconut atlas. Prepare CoastalModels to rebuild it.")
    island.city_materials({"Timber", "Concrete", "Rail"})
    unreal.log("Coastal finishes saved")


if __name__ == "__main__":
    main()
