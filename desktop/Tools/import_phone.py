"""Run in Unreal with -ExecutePythonScript after prepare_phone.py and phone_art.cjs."""
from pathlib import Path
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_materials import ASSETS, TOOLS, MAT, OUTPUT, PROP, assign, expression, material, save, shader
from create_coral_pass import import_mesh, SOURCES

for name in ("PhoneAtlas", "PhoneHorizon"):
    task = unreal.AssetImportTask()
    task.filename = str(SOURCES / (name + ".png"))
    task.destination_path = "/Game/Coastal/Interface"
    task.automated = task.replace_existing = task.save = True
    TOOLS.import_asset_tasks([task])
    art, = task.get_objects()
    art.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    art.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    art.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    art.set_editor_property("never_stream", True)
    ASSETS.save_loaded_asset(art, only_if_is_dirty=False)

# Evaluate the display after scene tonemapping so exposure and TSR cannot wash out small type.
glass = material("M_PhoneGlass", MAT.MSM_UNLIT, two_sided=True)
screen = expression(glass, unreal.MaterialExpressionTextureSampleParameter2D,
                    parameter_name="Display", texture=art)
spec = expression(glass, unreal.MaterialExpressionVectorParameter, parameter_name="Highlight",
                  default_value=unreal.LinearColor(.5, .5, 0, 1))
uv = expression(glass, unreal.MaterialExpressionTextureCoordinate)
assign(shader(glass, """
    float2 d = (UV - Glint.xy) * float2(1., 2.262);
    float r2 = dot(d,d);
    float sun = Glint.z * (.52*exp(-r2*1500.) + .29*exp(-r2*105.) + .105*exp(-r2*12.));
    float sky = saturate(1.-UV.y-.32*UV.x);
    float reflection = .045*sky*sky + .028*smoothstep(.41,.435,sky);
    float edge = min(min(UV.x, 1.-UV.x), 2.262*min(UV.y, 1.-UV.y));
    reflection += .15*exp(-edge*400.);
    // The unlit canvas material writes into the post-tonemap HUD.
    float3 display = pow(saturate(Pixels.rgb), .72);
    return display + reflection*float3(.64,.83,1.) + sun*float3(1.,.89,.67);
    """, {"Pixels": screen, "Glint": spec, "UV": uv}, OUTPUT.CMOT_FLOAT3), PROP.MP_EMISSIVE_COLOR)
save(glass)
case = ASSETS.load_asset("/Engine/EngineMaterials/DefaultMaterial")
phone = import_mesh("Durianphone", case, nanite=False)
phone.set_editor_property("allow_cpu_access", True)
slots = [str(m.get_editor_property("material_slot_name")) for m in phone.get_editor_property("static_materials")]
slot = slots.index("screen")
phone.set_material(slot, glass)
ASSETS.save_loaded_asset(phone, only_if_is_dirty=False)
unreal.log(f"Durianphone slots: {slots}")
