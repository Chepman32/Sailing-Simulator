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
    expected.update(f"Audio/MegaIsland/Dialogue/SW_Talk_{actor}_{line:02}.uasset"
                    for actor in ("June", "Miles", "Rae", "Finn") for line in range(1, 70))
    expected.update(f"Coastal/Audio/Footsteps/{gait}_{surface}_{take:02}.uasset"
                    for gait in ("Walk", "Run")
                    for surface in ("Deck", "Wood", "Sand", "WetSand", "Grass", "Rock", "Water", "Asphalt", "Tile", "Metal")
                    for take in range(1, 7))
    expected.update(f"MegaIsland/Materials/M_{name}.uasset" for name in ("Roadway","Sidewalk","StreetKerb","LawnBlades"))
    expected.add("MegaIsland/Meshes/SM_LawnBlades.uasset")
    expected.update(f"Coastal/Meshes/SM_{name}.uasset" for name in ("SeaFronds","ReefHead","ReefCoral","RockUrchin"))
    expected.update(f"Coastal/Materials/M_{name}.uasset" for name in ("ClimbHands","LooseSand","PhoneFinish","DiffusingPlume","ReefCoral","BenthicLife","FlightBanner"))
    expected.update(f"Coastal/Textures/T_{name}.uasset" for name in ("SkipperSkin","SkipperDermis","FlightBanner"))
    expected.update(("Coastal/People/SK_Castaway.uasset","Coastal/People/SK_Castaway_PhysicsAsset.uasset",
                     "Coastal/Materials/M_Castaway.uasset","Coastal/Meshes/SM_SirensLight.uasset"))
    expected.update(f"Coastal/Textures/Castaway_{kind}.uasset" for kind in ("Color","Normal","Surface"))
    for scan in ("concrete_panels","granite_tile_04"):
        expected.update(f"WorldSurfaces/{scan}/{role}.uasset" for role in ("color","normal","surface"))
    from island_cast import CAST, TAKES, FACE_TEXTURES
    expected.update(f"MegaIsland/People/Island/Textures/{name}.uasset" for name in FACE_TEXTURES)
    for actor in CAST:
        expected.update(f"MegaIsland/People/Island/SK_{actor.name}{suffix}.uasset"
                        for suffix in ("","_PhysicsAsset"))
        expected.update(f"MegaIsland/People/Island/Materials/M_{actor.name}_{layer}.uasset"
                        for layer in ("Skin","Cloth","Hair"))
        expected.update(f"MegaIsland/People/Island/Textures/{actor.name}_{layer}.uasset"
                        for layer in ("Skin","Color","Dermis","Normal"))
    for frame in {actor.frame for actor in CAST}:
        expected.add(f"MegaIsland/People/Island/SK_{frame}_Skeleton.uasset")
        for action,count in TAKES.items():
            expected.update(f"MegaIsland/People/Motion/{frame}/{action}/A_{action}_{take:02}.uasset"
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
