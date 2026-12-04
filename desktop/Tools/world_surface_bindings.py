"""Physical finishes for the desktop world's material slots, including glTF part names."""

from typing import NamedTuple


class Finish(NamedTuple):
    source: str
    colour: float
    relief: float
    roughness: float
    # Zero uses the measured tile size in the source catalogue, in centimetres.
    span: float = 0.


PAINT = Finish("Plastic010", .20, .13, .19)
STEEL = Finish("Metal050B", .37, .26, .33)
HULL_PLATE = Finish("blue_metal_plate", .29, .33, .30)
RUBBER = Finish("Rubber004", .43, .53, .34, 35)
GLASS = Finish("SurfaceImperfections003", 0, 0, .075)
CANVAS = Finish("rough_linen", .50, .56, .35)
DENIM = Finish("denim_fabric_05", .50, .54, .32)
LEATHER = Finish("brown_leather", .46, .48, .33)
COIR = Finish("hessian_230", .48, .56, .28, 19)
WOOD = Finish("european_walnut_veneer_04", .72, .53, .45)
PLANKS = Finish("wooden_planks", .64, .55, .37)
STONE = Finish("rock_face", .65, .72, .41, 148)
CORAL = Finish("coral_ground_02", .58, .72, .42, 29)
PLASTER = Finish("white_plaster_02", .61, .70, .45)
CONCRETE = Finish("brushed_concrete", .64, .75, .45)
MASONRY = Finish("sandstone_blocks_04", .49, .63, .39)
IRON_ROOF = Finish("corrugated_iron_03", .51, .76, .48)
SLATE = Finish("roof_slates_02", .44, .68, .38)
LEAF = Finish("Leaf001", .43, .48, .22)
SKIN = Finish("lee_perry_smith", 0, .12, 0, 5)
HAIR = Finish("hair_strands", .42, .24, 0)
NACRE = Finish("abalone_nacre", .56, .32, .31, 7)


def by_slot(groups):
    return {name: finish for finish, names in groups for name in names.split()}


COASTAL = by_slot([
    (CANVAS, "CoralSailcloth DeckShirt FlightBanner FindSailcloth"),
    (PAINT, "SaltwaterGelcoat Gelcoat AircraftPaint MarkerRed MarkerGreen FindCylinder"),
    (STEEL, "MarineSteel StationBrass StationIron FindCylinderValve FindWire FindToken"),
    (RUBBER, "MarineRubber FindCylinderRubber"), (GLASS, "SmokedGlazing LanternGlass StationLens SirensTrim"),
    (HULL_PLATE, "ShipBridge ShipContainers ShipHull OceanBuoy_0 GreenBuoy_0"),
    (LEAF, "PalmFronds CoastalCanopy SeaGrass DuneGrass FindKelp"),
    (CORAL, "ReefCoral"), (COIR, "FindFibre FindCoirStrands"),
    (WOOD, "StationWood StationTrim"),
    (Finish("palm_tree_bark", .30,.38,.26,17), "FindCork"),
    (STONE, "StationRock StationGranite"), (PLASTER, "StationRender"), (SLATE, "StationSlate"),
    (NACRE, "FindPearl FindNacre FindPearlShell FindPendant"),
    (Finish("baltic_amber", .58,.31,.42), "FindResin"),
    (Finish("rock_salt", .62,.68,.47), "FindSalt"),
    (Finish("SurfaceImperfections003", 0,0,.16,9), "FindSeaGlass"),
    (Finish("red_rock_crab", .56,.48,.38), "CrabBlue CrabRed"), (SKIN, "Skipper"),
    (Finish("bottlenose_skin", .34,.31,.31), "DolphinSkin"),
    (Finish("blue_whale_skin", 0,.54,.31), "BlueWhale"),
    (Finish("shark_skin", .44,.40,.34), "ReefShark"),
])

TRIAL = by_slot([(PAINT, "TrialGelcoat TrialRed"), (PLANKS, "TrialTeak"), (CANVAS, "TrialFabric"),
                 (Finish("aerial_beach_01", .85,.75,.72,380), "TrialSand"),
                 (Finish("grass_ground", .87,.72,.70), "TrialVegetation")])

# These replace the old street tiles at their physical size, upstream of the rain/puddle graph.
STREETS = {"Asphalt": "clean_asphalt", "Paving": "concrete_pavement_03", "Timber": "wooden_planks",
           "Stucco": "white_plaster_02", "Brick": "brick_wall_09", "Marble": "marble_01"}

CITY = by_slot([(CONCRETE, "Concrete"), (Finish("brushed_concrete", .36,.46,.35), "Apron"),
                (PLASTER, "Coral Blue White Yellow Olive"),
                (STEEL, "Rail"), (Finish("wood_charcoal", .71,.63,.40,19), "BrazierCoals")])

BUILDING_FINISHES = {
    "apartment_0": "roughness_glass",
    "townhall_3": "paint",
    "townhall_16": "roughness_glass",
    "warehouse_2": "glass",
    "warehouse_8": "paint",
    "warehouse_10": "paint",
    "warehouse_11": "glass",
}

# Material splits are sorted by source name by Blender. The one unused duplicate
# of a finish can remain in an older FBX slot after reimport.
MODEL_PARTS = {
    "warehouse": [CONCRETE, RUBBER, GLASS, CONCRETE, STEEL, None, PAINT, PAINT, STEEL,
                  CONCRETE, IRON_ROOF, GLASS, RUBBER, IRON_ROOF, STEEL, HULL_PLATE, IRON_ROOF],
    "townhall": [MASONRY, HULL_PLATE, PAINT, GLASS, STEEL, WOOD, STEEL, None, STEEL,
                 CONCRETE, None, MASONRY, PAINT, PLASTER, STEEL, PLASTER, GLASS],
    "lighthouse": [STEEL, RUBBER, GLASS, STONE, STEEL, None, GLASS, PLASTER, STONE, SLATE, PAINT, WOOD],
    "crane": [None, GLASS, HULL_PLATE, None, PAINT], "container": [HULL_PLATE, PLANKS, HULL_PLATE],
    "bench": [WOOD], "chair": [WOOD], "cafetable": [WOOD], "counter": [WOOD], "desk": [WOOD, GLASS],
    "shelves": [GLASS, PLASTER], "stall": [None, PAINT, None, WOOD], "umbrella": [CANVAS, CANVAS],
    "lamp": [STEEL, STEEL, None], "streetlamp": [HULL_PLATE, None], "bollard": [HULL_PLATE],
    "apartment": [Finish("white_plaster_02", .16,.16,.17)], "tower": [Finish("white_plaster_02", .12,.12,.12)],
    "worker": [CANVAS], "walker": [DENIM],
    "workboat": [Finish("wooden_planks", .24,.30,.22,85)],
    "launch": [GLASS, None, None, None, GLASS, PAINT],
    "scooter": [STEEL, GLASS, STEEL, STEEL, None, GLASS, PAINT, GLASS, GLASS],
    "buggy": [STEEL, STEEL, PAINT, None, GLASS, STEEL, GLASS, RUBBER],
    "offroad": [None, STEEL, STEEL, GLASS, None, GLASS, PAINT, GLASS, STEEL, GLASS, RUBBER],
    "surveydrone": [GLASS, None, None, PAINT], "submersible": [GLASS, None, HULL_PLATE],
    "resident": [DENIM, SKIN, HAIR, RUBBER, CANVAS, LEATHER, SKIN, RUBBER],
    "office": [SKIN, HAIR, LEATHER, CANVAS, SKIN, RUBBER, STEEL, LEATHER, DENIM, CANVAS],
    "bus": [PAINT, LEATHER, RUBBER, GLASS, PAINT, None, None, None, None, PAINT, GLASS, STEEL, PAINT,
            PAINT, GLASS, LEATHER, RUBBER, PAINT, RUBBER],
    "taxi": [STEEL, STEEL, GLASS, PAINT, None, None, None, None, PAINT, RUBBER, PAINT, STEEL,
             GLASS, STEEL, PAINT, PAINT, LEATHER, RUBBER, PAINT, RUBBER],
    "van": [GLASS, PAINT, None, None, None, None, PAINT, GLASS, STEEL, PAINT, LEATHER, RUBBER, PAINT, RUBBER],
    "car": [STEEL, DENIM, STEEL, STEEL, GLASS, GLASS, STEEL, PAINT, PAINT, LEATHER, LEATHER, GLASS,
            GLASS, None, None, STEEL, GLASS, PAINT, RUBBER, PAINT, GLASS, LEATHER, RUBBER, PAINT, RUBBER, HULL_PLATE],
}


def finish_for(folder, name):
    if folder == "/Game/Coastal/Materials":
        return COASTAL.get(name)
    if folder == "/Game/Materials":
        return TRIAL.get(name)
    if folder != "/Game/MegaIsland/Materials":
        return None
    if name in BUILDING_FINISHES:
        return None
    model, _, index = name.rpartition("_")
    if model in MODEL_PARTS and index.isdigit():
        part = int(index)
        if (model, part) in {("townhall", 101), ("warehouse", 116), ("lamp", 10), ("umbrella", 10)}:
            return {"townhall": PLASTER, "warehouse": IRON_ROOF, "lamp": STEEL, "umbrella": CANVAS}[model]
        return MODEL_PARTS[model][part] if part < len(MODEL_PARTS[model]) else None
    return CITY.get(name)
