"""Check dynamically loaded Meridian assets against a Shipping IoStore directory."""

import csv
import sys
from pathlib import Path


def verify(content, listing):
    with listing.open(encoding="utf-8-sig", newline="") as stream:
        cooked = {
            row["Filename"].partition("SailingSimulatorDesktop/Content/")[2]
            for row in csv.DictReader(stream, skipinitialspace=True)
            if row["ChunkType"] == "ExportBundleData"
        }

    import json
    from meridian_skyline import bay_buildings, towers
    layout=json.loads((Path(__file__).parent/"data/MegaIslandLayout.json").read_text())
    expected = {f"MegaIsland/Meshes/SM_{model}.uasset" for model in towers(layout)}
    expected.update(f"MegaIsland/Meshes/SM_{model}.uasset" for model in bay_buildings(layout))
    expected.update(f"MegaIsland/Meshes/SM_{model}.uasset" for model in layout["actors"] if model.startswith("Marina"))
    expected.add("Audio/MegaIsland/L_MeridianAcoustics.umap")
    expected.update(f"MegaIsland/Materials/M_{name}.uasset" for name in ("Roadway","Sidewalk","StreetKerb","LawnBlades"))
    expected.add("MegaIsland/Meshes/SM_LawnBlades.uasset")
    expected.update(f"Coastal/Meshes/SM_{name}.uasset" for name in ("SeaFronds","ReefHead","RockUrchin"))
    expected.update(f"Coastal/Materials/M_{name}.uasset" for name in ("ClimbHands","DiffusingPlume"))
    expected.update(("Coastal/People/SK_Castaway.uasset","Coastal/People/SK_Castaway_PhysicsAsset.uasset",
                     "Coastal/Materials/M_Castaway.uasset","Coastal/Meshes/SM_SirensLight.uasset"))
    expected.update(f"Coastal/Textures/Castaway_{kind}.uasset" for kind in ("Color","Normal","Surface"))
    for scan in ("concrete_panels","granite_tile_04"):
        expected.update(f"WorldSurfaces/{scan}/{role}.uasset" for role in ("color","normal","surface"))
    cast_path=Path(__file__).resolve().parents[2]/"assets/mega-island/characters/meridian/meshes.json"
    for person, manifest in json.loads(cast_path.read_text()).items():
        model=f"Street{person}"
        for suffix in ("","_Skeleton","_PhysicsAsset"):
            expected.add(f"MegaIsland/People/Street/SK_{model}{suffix}.uasset")
        actions = (("Walk",1),("Wait",1)) if manifest.get("locomotion_only") else (
            ("Walk",16),("Wait",16),("Converse",8),("Welcome",8),("Workshop",8),("Counter",8),("Dance",8))
        for action,count in actions:
            expected.update(f"MegaIsland/People/Motion/{model}/{action}/A_{action}_{take:02}.uasset"
                            for take in range(1,count+1))
    for pattern in ("Audio/MegaIsland/**/*.uasset", "MegaIsland/People/Motion/**/*.uasset",
                    "MegaIsland/People/Street/**/*.uasset", "MegaIsland/People/Fauna/*.uasset",
                    "MegaIsland/People/Skipper/*.uasset", "MegaIsland/People/Performers/*.uasset", "MegaIsland/Materials/M_sky_*.uasset",
                    "MegaIsland/Textures/Sky_*.uasset"):
        assets = {path.relative_to(content).as_posix() for path in content.glob(pattern)}
        if not assets:
            raise SystemExit(f"No source assets matched {pattern}")
        expected.update(assets)

    missing = sorted(expected - cooked)
    if missing:
        raise SystemExit("Meridian packages missing from the game:\n" + "\n".join(missing))
    print(f"Verified {len(expected)} Meridian packages in the Shipping container.")


if __name__ == "__main__":
    verify(Path(sys.argv[1]), Path(sys.argv[2]))
