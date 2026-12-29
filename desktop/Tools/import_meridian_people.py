"""Import the prepared residents, their distance levels and reference poses into Unreal."""

import json
import os
from pathlib import Path
import sys

import unreal as u

sys.path.insert(0,str(Path(__file__).resolve().parent))
import coastal_materials as mat

SOURCE=Path(__file__).resolve().parents[2]/'assets/mega-island/characters/meridian'
ROOT='/Game/MegaIsland/People/Street'
LIB=u.EditorAssetLibrary
TOOLS=u.AssetToolsHelpers.get_asset_tools()
EDIT=u.MaterialEditingLibrary
MESHEditor=u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
PROP=u.MaterialProperty


def save(asset):
    if not LIB.save_loaded_asset(asset,only_if_is_dirty=False):
        raise RuntimeError(f'Failed to save {asset.get_path_name()}')


def asset_task(file, folder, name):
    task=u.AssetImportTask()
    for key,value in dict(filename=str(file),destination_path=folder,destination_name=name,
                          automated=True,replace_existing=True,replace_existing_settings=True,save=False).items():
        task.set_editor_property(key,value)
    return task


def import_texture(role, suffix, source=SOURCE, root=ROOT):
    folder=root+'/Textures'
    name=f'{role}_{suffix}'
    path=folder+'/'+name
    task=asset_task(source/(name+'.png'),folder,name)
    TOOLS.import_asset_tasks([task])
    texture=LIB.load_asset(path)
    if not texture:
        raise RuntimeError(path)
    is_color=suffix in ('BaseColor','Skin','Color')
    texture.set_editor_property('srgb',is_color)
    texture.set_editor_property('lod_group',u.TextureGroup.TEXTUREGROUP_CHARACTER if is_color
                                else u.TextureGroup.TEXTUREGROUP_CHARACTER_NORMAL_MAP)
    texture.set_editor_property('compression_settings',u.TextureCompressionSettings.TC_BC7 if is_color
                                else u.TextureCompressionSettings.TC_NORMALMAP)
    if not is_color:
        texture.set_editor_property('flip_green_channel',True)
    save(texture)
    return texture


def finish(role, color, normal, hair):
    name=f'M_{role}'+('Hair' if hair else '')
    folder=ROOT+'/Materials'
    path=folder+'/'+name
    if LIB.does_asset_exist(path):
        asset=LIB.load_asset(path)
        if not os.environ.get('MERIDIAN_FINISHES_ONLY'):
            return asset
        EDIT.delete_all_material_expressions(asset)
    else:
        asset=TOOLS.create_asset(name,folder,u.Material,u.MaterialFactoryNew())
    asset.set_editor_property('two_sided',hair)
    if hair:
        asset.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
        asset.set_editor_property('opacity_mask_clip_value',.34)
    nodes=mat.texture_nodes(asset,dict(color=color,**({'normal':normal} if normal else {})))
    paint=mat.expression(asset,u.MaterialExpressionVertexColor)
    color_node=nodes['color']
    if role=='Jacket':
        # The source contains grey placeholder tiles for scalp cards,
        # skin below the sleeves and nail beds. Keep the face and the
        # textured wardrobe untouched.
        uv=mat.expression(asset,u.MaterialExpressionTextureCoordinate)
        shader="""
            float2 tile=floor(float2(UV.x,1.-UV.y)/.1875);
            if (tile.y==1. && tile.x==2.) return C*float3(.62,.34,.22);
            if (tile.y==1. && tile.x==4.) return C*float3(.73,.40,.31);
            if (tile.y==0. && tile.x==0.) return C*float3(.065,.039,.025);
            if (tile.y==2. && tile.x==0.) return C*.033;
            return C;
        """
        color_node=mat.shader(asset,shader,{'C':color_node,'UV':uv},mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(color_node,PROP.MP_BASE_COLOR)
    if normal:
        mat.assign(nodes['normal'],PROP.MP_NORMAL)
    if hair:
        mat.assign(nodes['color'],PROP.MP_OPACITY_MASK,'A')
    # Several GLBs supply an unconnected default metallic factor of 1
    # even on fabric. Treat the street wardrobe as dielectric and give
    # dyed cloth a broader lobe than a lacquered or polished surface.
    mat.assign(mat.shader(asset,'return clamp(.43+.48*R,.55,.90);',{'R':(paint,'R')},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    mat.assign(mat.number(asset,.0),PROP.MP_METALLIC)
    mat.assign(mat.number(asset,.30 if hair else .32),PROP.MP_SPECULAR)
    EDIT.set_material_usage(asset,u.MaterialUsage.MATUSAGE_SKELETAL_MESH)
    EDIT.recompile_material(asset)
    save(asset)
    return asset


def import_human_mesh(file, folder, target, skeleton=None, physics_body=True, morphs=False):
    task=asset_task(file,folder,target)
    task.set_editor_property('factory',u.FbxFactory())
    ui=u.FbxImportUI()
    for key,value in dict(import_as_skeletal=True,import_mesh=True,import_animations=False,import_textures=False,
                          import_materials=False,mesh_type_to_import=u.FBXImportType.FBXIT_SKELETAL_MESH,
                          automated_import_should_detect_type=False,create_physics_asset=physics_body).items():
        ui.set_editor_property(key,value)
    if skeleton:
        ui.set_editor_property('skeleton',skeleton)
    skeletal=ui.skeletal_mesh_import_data
    skeletal.set_editor_property('import_morph_targets',morphs)
    skeletal.set_editor_property('convert_scene',True)
    skeletal.set_editor_property('convert_scene_unit',True)
    skeletal.set_editor_property('normal_import_method',u.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS)
    skeletal.set_editor_property('vertex_color_import_option',u.VertexColorImportOption.REPLACE)
    task.set_editor_property('options',ui)
    TOOLS.import_asset_tasks([task])
    mesh=next((obj for obj in task.get_objects() if isinstance(obj,u.SkeletalMesh)),None)
    if not mesh or mesh.get_name()!=target:
        raise RuntimeError(f'Failed to import {target}')
    return mesh


def import_person(role, entry):
    target='SK_Street'+role
    mesh=import_human_mesh(SOURCE/(role+'.fbx'),ROOT,target)
    color=import_texture(role,'BaseColor')
    normal=import_texture(role,'Normal') if entry['normal'] else None
    slots=mesh.get_editor_property('materials')
    for index,slot in enumerate(slots):
        hair='hair' in str(slot.get_editor_property('imported_material_slot_name')).lower()
        slot.set_editor_property('material_interface',finish(role,color,normal,hair))
        slots[index]=slot
    mesh.set_editor_property('materials',slots)
    if not MESHEditor.regenerate_lod(mesh,4):
        raise RuntimeError(f'No distance levels for {target}')
    skeleton=mesh.get_editor_property('skeleton')
    physics=mesh.get_editor_property('physics_asset')
    if physics:
        mesh.set_editor_property('shadow_physics_asset',physics)
        save(physics)
    save(skeleton)
    save(mesh)
    return reference_pose(skeleton,entry['parents'],role)


def reference_pose(skeleton,parents,role):
    pose=u.AnimPoseExtensions.get_reference_pose(skeleton)
    reference={}
    names=pose.get_bone_names()
    for index,bone in enumerate(names):
        name=str(bone)
        transform=pose.get_bone_pose(bone,u.AnimPoseSpaces.LOCAL)
        parent=parents.get(name)
        if name=='root' and index:
            parent=str(names[0])
        elif not parent and index and name!='root':
            raise ValueError(f'Unexpected joint {name} on {role}')
        t=transform.translation
        q=transform.rotation
        s=transform.scale3d
        reference[name]=[parent or '',[t.x,t.y,t.z],[q.x,q.y,q.z,q.w],[s.x,s.y,s.z]]
    u.log(f'MERIDIAN STREET MESH {role}, {len(reference)} joints')
    return reference


def update_fit(role):
    # Reuse the shipped skeleton, materials, physics assets and animation
    # references. Only the render mesh and its LODs change.
    target='SK_Street'+role
    old=LIB.load_asset(f'{ROOT}/{target}')
    skeleton=old.get_editor_property('skeleton')
    physics=old.get_editor_property('physics_asset')
    slots=list(old.get_editor_property('materials'))
    source=Path(__file__).resolve().parents[1]/'Saved/CoastalSources/Residents'
    mesh=import_human_mesh(source/(role+'.fbx'),ROOT,target,skeleton,False)
    if mesh.get_editor_property('skeleton')!=skeleton or len(mesh.get_editor_property('materials'))!=len(slots):
        raise RuntimeError(f'Incompatible mesh for {role}')
    mesh.set_editor_property('materials',slots)
    mesh.set_editor_property('physics_asset',physics)
    mesh.set_editor_property('shadow_physics_asset',physics)
    if not MESHEditor.regenerate_lod(mesh,4):
        raise RuntimeError(f'No distance levels for {target}')
    save(mesh)
    u.log(f'Updated the fitted skin of {role}')


if __name__=='__main__':
    u.SystemLibrary.execute_console_command(None,'Interchange.FeatureFlags.Import.FBX 0')
    selected=set(os.environ.get('MERIDIAN_PEOPLE','').split(','))-{''}
    record=SOURCE/'rigs.json'
    references=json.loads(record.read_text()) if record.exists() else {}
    for name,entry in json.loads((SOURCE/'meshes.json').read_text()).items():
        if selected and name not in selected:
            continue
        if os.environ.get('MERIDIAN_FITTED_ONLY'):
            if name in ('Jacket','Mike','Scan','Standing'):
                update_fit(name)
            continue
        if os.environ.get('MERIDIAN_FINISHES_ONLY'):
            color=LIB.load_asset(f'{ROOT}/Textures/{name}_BaseColor')
            normal=LIB.load_asset(f'{ROOT}/Textures/{name}_Normal') if entry['normal'] else None
            if not color or (entry['normal'] and not normal):
                raise ValueError(f'Missing maps for {name}')
            finish(name,color,normal,False)
            if LIB.does_asset_exist(f'{ROOT}/Materials/M_{name}Hair'):
                finish(name,color,normal,True)
            continue
        references['Street'+name]=import_person(name,entry)
        record.write_text(json.dumps(references,indent=2)+'\n')
