"""Build the two shared skeletons and the resident skeletal meshes in Unreal."""
import json
import os
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0,str(Path(__file__).resolve().parent))
import coastal_materials as mat
from import_meridian_people import (import_human_mesh, import_texture, reference_pose,
                                    save, LIB, TOOLS, EDIT, MESHEditor, PROP)
from island_cast import CAST, WORK

ROOT='/Game/MegaIsland/People/Island'


def finish(name,section,maps):
    folder=ROOT+'/Materials'
    label=f'M_{name}_{section}'
    path=folder+'/'+label
    if LIB.does_asset_exist(path):
        material=LIB.load_asset(path)
        EDIT.delete_all_material_expressions(material)
    else:
        material=TOOLS.create_asset(label,folder,u.Material,u.MaterialFactoryNew())
    skin=section=='Skin'
    hair=section=='Hair'
    material.set_editor_property('two_sided',not skin)
    if skin:
        material.set_editor_property('shading_model',mat.MAT.MSM_SUBSURFACE_PROFILE)
        mat.assign(mat.number(material,.62),PROP.MP_OPACITY)
    if hair:
        material.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
        material.set_editor_property('opacity_mask_clip_value',.29)
    nodes=mat.texture_nodes(material,dict(color=maps['Skin' if skin else 'Color'],
                                          normal=maps['Dermis' if skin else 'Normal']))
    color=nodes['color']
    normal=nodes['normal']
    uv=mat.expression(material,u.MaterialExpressionTextureCoordinate)
    specular=mat.number(material,.32)
    if section=='Cloth':
        dye=mat.expression(material,u.MaterialExpressionVertexColor)
        # The eye globes share the opaque atlas with fabric. Their vertex alpha
        # stores the corneal roughness and selects the two iris islands.
        color=mat.shader(material,"""
            float2 p=(UV*2048.-float2(772,1284))/504.;
            p-=p.x>p.y ? float2(.708,.297) : float2(.290,.710);
            float2 d=p-float2(.038,-.049);
            float glint=1.-smoothstep(.007,.020+min(.01,fwidth(d.x)),length(d));
            float eye=1.-smoothstep(.28,.65,Gloss);
            float iris=1.-smoothstep(.092,.116,length(p));
            float luma=dot(RGB,float3(.2126,.7152,.0722));
            float3 pigment=lerp(RGB,luma.xxx,.38*iris);
            float3 globe=pigment*lerp(.89,.76,iris)+.82*glint;
            return lerp(RGB*Tint,saturate(globe),eye);
            """,dict(RGB=color,Tint=dye,Gloss=(dye,'A'),UV=uv),mat.OUTPUT.CMOT_FLOAT3)
        mat.assign(dye,PROP.MP_ROUGHNESS,'A')
        specular=mat.shader(material,'return lerp(.55,.28,Finish);',
                            dict(Finish=(dye,'A')),mat.OUTPUT.CMOT_FLOAT1)
    elif skin:
        # Vary surface finish with the underlying skin and pore detail. Attenuate
        # the small relief before it becomes subpixel in a moving shot.
        pores=mat.shader(material,"""
            float2 p=UV*1850.;
            float fade=1.-smoothstep(.5,1.8,length(fwidth(p)));
            float3 h=frac(floor(p).xyx*float3(.1031,.1030,.0973));
            h+=dot(h,h.yxz+33.33);
            return fade*(frac((h.xxy+h.yzz)*h.zyx)-.5);
            """,dict(UV=uv),mat.OUTPUT.CMOT_FLOAT3)
        normal=mat.shader(material,'return normalize(float3(Base.xy*1.35+Detail.xy*.15,Base.z));',
                          dict(Base=normal,Detail=pores),mat.OUTPUT.CMOT_FLOAT3)
        color=mat.shader(material,"""
            float3 warm=RGB*float3(1.035,.96,.93);
            return saturate(warm*(1.+.135*Detail.z));
            """,dict(RGB=color,Detail=pores),mat.OUTPUT.CMOT_FLOAT3)
        rough=mat.shader(material,'return .51+.105*Detail.z+.08*saturate(RGB.r-RGB.g);',
                         dict(RGB=color,Detail=pores),mat.OUTPUT.CMOT_FLOAT1)
        mat.assign(rough,PROP.MP_ROUGHNESS)
    else:
        # Use the authored locks and strand normals on the cutout cards, keeping
        # the fine brow and lash islands on the same pass.
        color=mat.shader(material,'return saturate(RGB*(.86+.44*sqrt(max(RGB.r,.001))));',
                         dict(RGB=color),mat.OUTPUT.CMOT_FLOAT3)
        mat.assign(mat.number(material,.62),PROP.MP_ROUGHNESS)
        mat.assign(nodes['color'],PROP.MP_OPACITY_MASK,'A')
    mat.assign(color,PROP.MP_BASE_COLOR)
    mat.assign(normal,PROP.MP_NORMAL)
    mat.assign(specular,PROP.MP_SPECULAR)
    for usage in (u.MaterialUsage.MATUSAGE_SKELETAL_MESH,u.MaterialUsage.MATUSAGE_MORPH_TARGETS):
        EDIT.set_base_material_usage(material,usage)
    EDIT.recompile_material(material)
    save(material)
    return material


def build(actor):
    name=actor.name
    target='SK_'+name
    path=f'{ROOT}/SK_{actor.frame}_Skeleton'
    skeleton=LIB.load_asset(path) if LIB.does_asset_exist(path) else None
    mesh=import_human_mesh(WORK/(name+'.fbx'),ROOT,target,skeleton,morphs=True)
    if mesh.skeleton.get_path_name().split('.')[0]!=path:
        raise ValueError(f'Unexpected skeleton on {name}: {mesh.skeleton}')
    keys=[str(k.get_name()) for k in mesh.get_editor_property('morph_targets')]
    u.log(f'Island {name} morph targets {keys}')
    if set(keys)!={'Blink','Speak'}:
        raise ValueError(name)
    maps={k:import_texture(name,k,WORK,ROOT) for k in ('Color','Normal','Skin','Dermis')}
    slots=mesh.get_editor_property('materials')
    if len(slots)!=3:
        raise ValueError(f'Invalid material count on {name}')
    for i,slot in enumerate(slots):
        section=str(slot.get_editor_property('imported_material_slot_name'))
        if section not in ('Skin','Cloth','Hair'):
            raise ValueError(section)
        slot.set_editor_property('material_interface',finish(name,section,maps))
        slots[i]=slot
    mesh.set_editor_property('materials',slots)
    if not MESHEditor.regenerate_lod(mesh,4):
        raise ValueError(f'Missing LODs on {name}')
    body=mesh.get_editor_property('physics_asset')
    mesh.set_editor_property('shadow_physics_asset',body)
    save(body)
    if not skeleton:
        save(mesh.skeleton)
    save(mesh)
    u.log(f'ISLAND CAST SAVED {name}')
    return mesh.skeleton


if __name__=='__main__':
    u.SystemLibrary.execute_console_command(None,'Interchange.FeatureFlags.Import.FBX 0')
    parents=json.loads((WORK/'parents.json').read_text())
    selected=os.environ.get('ISLAND_PEOPLE','').split(',')
    poses=WORK/'rigs.json'
    rigs=json.loads(poses.read_text()) if poses.exists() else {}
    for actor in CAST:
        if selected!=[''] and actor.name not in selected:
            continue
        if os.environ.get('ISLAND_FINISHES_ONLY')=='1':
            maps={k:LIB.load_asset(f'{ROOT}/Textures/{actor.name}_{k}') for k in ('Color','Normal','Skin','Dermis')}
            for section in ('Skin','Cloth','Hair'):
                finish(actor.name,section,maps)
            continue
        skeleton=build(actor)
        if actor.frame==actor.name:
            rigs[actor.frame]=reference_pose(skeleton,parents,actor.name)
            poses.write_text(json.dumps(rigs,indent=2))
