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
    for scan in ("concrete_panels","granite_tile_04"):
        expected.update(f"WorldSurfaces/{scan}/{role}.uasset" for role in ("color","normal","surface"))
    for pattern in ("Audio/MegaIsland/**/*.uasset", "MegaIsland/People/Motion/**/*.uasset", "MegaIsland/Materials/M_sky_*.uasset"):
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
