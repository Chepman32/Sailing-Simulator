"""Import the fitted finds and dolphin into the playable Unreal packages."""

import os
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_materials import (OUTPUT, PROP, WATER_EXTINCTION_CM, assign, baked_maps, dolphin_skin, expression,
                               material, number, save, shader, texture_nodes)


# Linear colours and surface properties for the materials added or retouched here.
# An empty colour uses the author's albedo without colouring it.
FINISHES = {
    "FindDriftwood": (True, None, .76, 0.),
    "FindFibre": (True, None, .83, 0.),
    "FindCoirStrands": (False, (.21, .092, .029), .81, 0.),
    "FindSailcloth": (True, (.67, .59, .45), .87, 0.),
    "FindSalt": (False, (.73, .76, .74), .57, 0.),
    "FindKelp": (True, (.23, .30, .085), .42, 0.),
    "FindResin": (True, (.57, .153, .018), .31, 0.),
    "FindCork": (True, None, .79, 0.),
    "FindWire": (True, (.42, .17, .057), .33, .78),
    "FindCylinder": (False, (.085, .25, .29), .46, .16),
    "FindCylinderRubber": (False, (.022, .034, .036), .70, 0.),
    "FindCylinderValve": (False, (.41, .35, .21), .42, .66),
    "FindSeaGlass": (True, (.045, .34, .25), .34, 0.),
    "FindNacre": (True, (.72, .68, .65), .31, .09),
    "FindToken": (True, (.48, .48, .45), .42, .76),
    "FindPearlShell": (True, None, .56, 0.),
    "FindPearl": (False, (.041, .061, .076), .17, .18),
    "FindPendant": (True, None, .34, .40),
}
PARTS = {
    "Fibre": ["FindFibre", "FindCoirStrands"],
    "Cylinder": ["FindCylinder", "FindCylinderRubber", "FindCylinderValve"],
    "Pearl": ["FindPearlShell", "FindPearl"],
}
FINDS = ("Driftwood", "Fibre", "Sailcloth", "Salt", "Kelp", "Resin", "Cork", "Wire", "Cylinder",
         "SeaGlass", "Nacre", "Token", "Pearl", "Pendant")


def finish(source, name):
    textured, tint, roughness, metallic = FINISHES[name]
    asset = material(f"M_{name}", two_sided=name in ("FindCoirStrands", "FindKelp", "FindSailcloth", "FindNacre",
                                                     "FindPearlShell"))
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    rough = number(asset, roughness)
    if textured:
        if name == "FindDriftwood":
            from world_surfaces import sample
            unreal.MaterialEditingLibrary.set_base_material_usage(asset,unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
            uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
            maps = {label: sample(asset, "dead_quiver_branch_02", role, uv) for label, role in
                    (("color", "color"), ("normal", "normal"), ("roughness", "surface"))}
            assign(maps["roughness"], PROP.MP_AMBIENT_OCCLUSION, "R")
        else:
            maps = texture_nodes(asset, baked_maps(source, name))
        color = maps["color"]
        assign(maps["normal"], PROP.MP_NORMAL)
        rough = shader(asset, "return saturate(Rough + (Map-.5)*.34);",
                       {"Rough": rough, "Map": (maps["roughness"], "G")}, OUTPUT.CMOT_FLOAT1)
        if tint:
            color = shader(asset, "return Tint * lerp(.38, 1.26, sqrt(saturate(dot(Color, float3(.30,.59,.11)))));",
                           {"Color": color, "Tint": number(asset, tint)}, OUTPUT.CMOT_FLOAT3)
    else:
        color = shader(asset, """
            // Break up the finish at the scale of the grain and the worn paint.
            float3 cell = floor(P*13.5);
            float grain = frac(sin(dot(cell,float3(11.17,47.11,17.57))) * 4173.1);
            float stains = sin(P.x*1.87+P.z*.91) * sin(P.y*2.27-P.z*1.54);
            return Tint * (.86 + .16*grain + .09*stains);
            """, {"P": world, "Tint": number(asset, tint)}, OUTPUT.CMOT_FLOAT3)
    assign(color, PROP.MP_BASE_COLOR)
    assign(rough, PROP.MP_ROUGHNESS)
    assign(number(asset, metallic), PROP.MP_METALLIC)
    assign(number(asset, .36), PROP.MP_SPECULAR)
    # The same material is readable in direct daylight, water shadow and torchlight.
    fill = shader(asset, """
        float depth = max(0., -P.z);
        float light = (1.-smoothstep(-16.,5.,P.z)) * (.065+.05*saturate(.5+.5*N.z));
        return Sun * Albedo * exp(-Extinction*depth) * light;
        """, {"Albedo": color, "P": world, "N": expression(asset, unreal.MaterialExpressionPixelNormalWS),
              "Sun": expression(asset, unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
              "Extinction": number(asset, WATER_EXTINCTION_CM)}, OUTPUT.CMOT_FLOAT3)
    assign(fill, PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def main():
    os.environ["SAILING_REIMPORT_MESHES"] = ",".join([f"Find{name}" for name in FINDS] + ["Dolphin"])
    textured = [name for name, settings in FINISHES.items() if settings[0]]
    os.environ["SAILING_REIMPORT_TEXTURES"] = ",".join(f"{name}_{channel}" for name in [*textured, "BottlenoseDolphin"]
                                                      for channel in ("diff", "normal", "arm"))
    from create_coral_pass import SOURCES, import_mesh

    for name in FINDS:
        materials = {part.lower(): finish(SOURCES, part) for part in PARTS.get(name, [f"Find{name}"])}
        import_mesh(f"Find{name}", materials, nanite=False, subfolder="/Finds")
    # FBX reimport can retain unused material slots from the earlier mesh.
    import_mesh("Dolphin", dolphin_skin("M_DolphinSkin", SOURCES), nanite=False)
    unreal.log("Coastal finds and bottlenose dolphin imported")


if __name__ == "__main__":
    main()
