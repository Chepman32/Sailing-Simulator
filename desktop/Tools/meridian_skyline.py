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
    "Sky_Singapore": {
        "GLASS_BUILDING": ("Facade", "roughness_glass"),
        "Trimsheet": ("Podium", "concrete"), "Red_Beam": ("Beacon", "paint"),
        "material_0": ("Lobby", "roughness_glass"),
    },
    "Sky_Shard": {"SimplygonCastMaterial": ("Glazing", "glass")},
    "Sky_Cityscape": {
        "MI_CHC_L04_A_CornerIn_01_0": ("Cladding", "concrete"),
        "MI_CHC_L14_A_Wall_05_2": ("Windows", "glass"),
    },
    "Sky_Exchange_Office": {
        "Modern_Office_Tower_Material01": ("Facade", "roughness_glass"),
        "Modern_Office_Tower_Material02": ("Hardware", "metal"),
        "Modern_Office_Tower_Material03": ("Frames", "metal"),
        "Modern_Office_Tower_Material04": ("Lobby", "glass"),
    },
    "Sky_Pinnacle": {
        "Material.001": ("Glazing", "glass"), "Material.002": ("Band", "concrete"),
        "Material.003": ("Roof", "metal"), "Material.004": ("Columns", "concrete"),
        "Material.005": ("Plant", "paint"),
    },
    "Sky_Glass_Court": {
        key: (key.title().replace("_",""), finish) for finish, keys in {
            "glass": ("glass_curtain_panel","glass_curtain_pattern","Glass","rail_glass_panel_02"),
            "metal": ("door_exterior_frame","door_frame","door_panel","frame_composite_panel",
                      "left_support_type","mullion_curtain_panel","rail_glass_panel_01",
                      "rail_glass_panel_03","rail_metal","run_suport_left"),
            "concrete": ("floor_30cm","riser_stair","roof_30cm_interior_face","roof_30cm",
                         "tread_stair","wall_interior_20cm"),
            "paint": ("face_composite_panel",),
        }.items() for key in keys
    },
    "Sky_Studio": {
        "metal.001": ("Steel","metal"), "Concrete.001": ("Concrete","concrete"),
        "light.001": ("Lighting","paint"), "window.001": ("Glass","glass"),
        "GREY.001": ("Cladding","paint"), "Material.002": ("Frame","metal"),
        "white.003": ("Trim","plaster"), "white.004": ("Fitting","paint"),
    },
    "Sky_Glass_Arc": {
        "Black": ("Plinth","stone"), "aluminum2": ("Metal","metal"),
        "White": ("Cladding","plaster"), "GlassReal": ("Glazing","glass"),
        "Real_glass": ("Crown","glass"), "White.001": ("Ribs","concrete"),
    },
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
