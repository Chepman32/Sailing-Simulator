"""Read the unique, licensed tower shell attached to each high-rise lot."""

from pathlib import Path


# Authored material slots that need a distinct architectural finish. London's
# facade atlas carries the mullion coverage in alpha. Its glass uses the same
# surface as the mullions, so duplicated glazing meshes can be omitted.
SUPPLIED_FINISHES = {
    "Sky_London": {
        "Building_Facade": ("Facade", "alpha_glass"),
        "Building_Elements_Trim": ("Trim", "metal"),
        "Building_Maintenance_Unit": ("Crane", "paint"),
        "Concrete_Pillar": ("Pillar", "concrete"),
        "Lobby_Floor": ("Floor", "stone"),
        "Top_Piece": ("Crown", "concrete"),
    },
    "Sky_Modern_Office": {"Material_0": ("Facade", "blue_atlas")},
    "Sky_Setback": {"skyscraper_body_pbr": ("Facade", "blue_atlas")},
    "Sky_Art_Deco": {
        "art-deco-skyscraper_body_pbr": ("Limestone", "stone"),
        "art-deco-skyscraper_pilaster_cream_x": ("Pilaster", "stone"),
        "art-deco-skyscraper_gold_x": ("Brass", "metal"),
        "art-deco-skyscraper_roof_concrete_x": ("Roof", "concrete"),
        "art-deco-skyscraper_metal_dark_x": ("Steel", "metal"),
        "art-deco-skyscraper_glass_blue_x": ("Window", "glass"),
        "art-deco-skyscraper_spandrel_slate_x": ("Spandrel", "stone"),
    },
    "Sky_Meridian_Plaza": {
        "Clear_Glass": ("Clear_Glass", "glass"),
        "Blue_Glass": ("Blue_Glass", "glass"),
        "Aluminum": ("Aluminum", "metal"),
        "Dark_Metal": ("Dark_Metal", "metal"),
        "Limestone": ("Limestone", "stone"),
        "Concrete": ("Concrete", "concrete"),
        "Render": ("Render", "plaster"),
        "Timber": ("Timber", "wood"),
        "Roof": ("Roof", "concrete"),
    },
}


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
