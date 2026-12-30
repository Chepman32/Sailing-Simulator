"""Import the seabed communities and refresh the continuous submerged terrain finish."""

from pathlib import Path
import sys

import unreal

sys.path.insert(0,str(Path(__file__).resolve().parent))
import coastal_materials as mat
import world_surfaces as surfaces


def benthic_material():
    asset = mat.material("M_BenthicLife")
    paint = mat.expression(asset,unreal.MaterialExpressionVertexColor)
    world = surfaces.position(asset)
    uv = surfaces.projected_uv(asset,world,32.)
    grain = surfaces.sample(asset,"coral_ground_02","color",uv)
    base = mat.shader(asset,"""
        float3 mottling=lerp(.74,clamp(Grain/.21,.33,1.38),.57);
        float3 light=.20+.59*exp(-max(0.,-P.z)*float3(.0012,.00052,.00037));
        return Paint.rgb*mottling*light;
        """,{"Paint":paint,"Grain":grain,"P":world},mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(base,mat.PROP.MP_BASE_COLOR)
    normal=surfaces.sample(asset,"coral_ground_02","normal",uv)
    normal=surfaces.combine_normal(asset,mat.number(asset,(0.,0.,1.)),normal,mat.number(asset,.69),uv,world)
    mat.assign(normal,mat.PROP.MP_NORMAL)
    mat.assign(mat.number(asset,.83),mat.PROP.MP_ROUGHNESS)
    mat.assign(mat.number(asset,.17),mat.PROP.MP_SPECULAR)
    for usage in (unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,unreal.MaterialUsage.MATUSAGE_NANITE):
        mat.EDIT.set_material_usage(asset,usage)
    return mat.save(asset)


def build_life(import_mesh):
    asset=benthic_material()
    grass = mat.ASSETS.load_asset(f"{mat.ROOT}/Materials/M_SeaGrass")
    import_mesh("SeaFronds",grass,foliage=True)
    import_mesh("ReefHead",asset)
    import_mesh("RockUrchin",asset)


if __name__=="__main__":
    from create_coral_pass import import_mesh
    build_life(import_mesh)
    for path in (f"{mat.ROOT}/Materials/M_CoastalGround",f"{mat.ROOT}/Materials/M_VolcanicRock",
                 "/Game/MegaIsland/Materials/M_Ground"):
        asset=mat.ASSETS.load_asset(path)
        if surfaces.apply(asset):
            mat.EDIT.recompile_material(asset)
            if not mat.ASSETS.save_loaded_asset(asset,only_if_is_dirty=False):
                raise RuntimeError(f"Could not save the seabed finish in {path}")
