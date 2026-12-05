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


def import_texture(role, suffix, source=SOURCE):
    folder=ROOT+'/Textures'
    name=f'{role}_{suffix}'
    path=folder+'/'+name
    task=asset_task(source/(name+'.png'),folder,name)
    TOOLS.import_asset_tasks([task])
    texture=LIB.load_asset(path)
    if not texture:
        raise RuntimeError(path)
    is_color=suffix=='BaseColor'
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
        return LIB.load_asset(path)
    asset=TOOLS.create_asset(name,folder,u.Material,u.MaterialFactoryNew())
    asset.set_editor_property('two_sided',hair)
    if hair:
        asset.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
        asset.set_editor_property('opacity_mask_clip_value',.34)
    nodes=mat.texture_nodes(asset,dict(color=color,**({'normal':normal} if normal else {})))
    paint=mat.expression(asset,u.MaterialExpressionVertexColor)
    mat.assign(nodes['color'],PROP.MP_BASE_COLOR)
    if normal:
        mat.assign(nodes['normal'],PROP.MP_NORMAL)
    if hair:
        mat.assign(nodes['color'],PROP.MP_OPACITY_MASK,'A')
    mat.assign(mat.shader(asset,'return clamp(R,.26,.93);',{'R':(paint,'R')},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    mat.assign(paint,PROP.MP_METALLIC,'G')
    mat.assign(mat.number(asset,.36 if hair else .48),PROP.MP_SPECULAR)
    EDIT.set_material_usage(asset,u.MaterialUsage.MATUSAGE_SKELETAL_MESH)
    EDIT.recompile_material(asset)
    save(asset)
    return asset


def import_human_mesh(file, folder, target, skeleton=None, physics_body=True):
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
    pose=u.AnimPoseExtensions.get_reference_pose(skeleton)
    reference={}
    parents=entry['parents']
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
    u.log(f'MERIDIAN STREET MESH {target}, {len(reference)} joints, {len(slots)} materials')
    return reference


if __name__=='__main__':
    u.SystemLibrary.execute_console_command(None,'Interchange.FeatureFlags.Import.FBX 0')
    selected=set(os.environ.get('MERIDIAN_PEOPLE','').split(','))-{''}
    record=SOURCE/'rigs.json'
    references=json.loads(record.read_text()) if record.exists() else {}
    for name,entry in json.loads((SOURCE/'meshes.json').read_text()).items():
        if selected and name not in selected:
            continue
        references['Street'+name]=import_person(name,entry)
        record.write_text(json.dumps(references,indent=2)+'\n')
