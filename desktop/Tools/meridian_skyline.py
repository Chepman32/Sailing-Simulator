"""Read the unique, licensed tower shell attached to each high-rise lot."""

from pathlib import Path


def bay_buildings(layout):
    return {"Bay_"+lot[0][4:].replace("-"," ").title().replace(" ","_"): lot
            for lot in layout["buildings"] if lot[0].startswith("bay-")}


def towers(layout):
    found = {}
    for lot in layout["buildings"]:
        if not lot[0].startswith("tower-"):
            continue
        slug = lot[7]
        target = "Sky_" + "_".join(word.title() for word in slug.split("-")[:-1])
        if target in found or not slug.endswith("-tower"):
            raise ValueError(f"Expected a distinct skyline model for {lot[0]}: {slug}")
        podium = 6.05 if lot[0] == "tower-spire" else 0.
        found[target] = (lot[0], Path("skyscrapers") / (slug + ".glb"), (lot[3], lot[4], lot[5]-podium))
    return found
