"""Prepare the supplied people as game-ready skeletal meshes in Blender."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from meridian_skin_atlas import fit_pixels, pack

REPO = Path(__file__).resolve().parents[2]
SOURCE = REPO/'assets/mega-island/characters/meridian'
CATALOG = {
    'Jacket': ('Realistic man.glb', 1.84),
    'Joe': ('joe__realistic_human_3d_model.glb', 1.77),
    'Scan': ('a-pose_-_male_full_body_3d_scan.glb', 1.82),
    'Base': ('man-base-character-rigged.glb', 1.77),
    'Standing': ('standing_man.glb', 1.72),
    'Rigify': ('male-rigify.blend', 1.86),
    'Mike': ('rigged_t-pose_human_male_w_50_face_blendshapes.glb', 1.80),
    'Ruffle': ('rigged_female_fashion_character_in_ruffle_dress.glb', 1.70),
    'PhoneScan': ('human_3d_model_scanned_with_iphone_x.glb', 1.78),
    'Plaid': ('hight_quality_realistic_man_character.glb', 1.81),
    'Leather': ('hight_quality_realistic_girl_character.glb', 1.72),
    'Rocketbox': ('female-adult-01.glb', 1.70),
    'Jessica': ('jessica.glb', 1.71),
    'Ankit': ('businessman_character_ankit_rigged.glb', 1.79),
    'Nathan': ('rp_nathan_animated_003_walking.fbx', 1.81),
    'BlueDress': ('rigged_female_character_in_blue_ruffle_dress.glb', 1.70),
    'Ludovisions': ('ludovisions_FC1.glb', 1.70),
    'BusinessGirl': ('business_girl.fbx', 1.68),
}
LOCOMOTION_ONLY = {'Ruffle','PhoneScan','Plaid','Leather','Rocketbox','Jessica','Ankit','Nathan','BlueDress','Ludovisions','BusinessGirl'}
PARENTS = {'root': None, 'hips': 'root', 'spine': 'hips', 'spine1': 'spine',
           'chest': 'spine1', 'neck': 'chest', 'head': 'neck'}
for side in ('L','R'):
    for bone, parent in (('shoulder','chest'), ('upperarm','shoulder'), ('forearm','upperarm'), ('hand','forearm'),
                         ('thigh','hips'), ('calf','thigh'), ('foot','calf'), ('toe','foot')):
        PARENTS[f'{bone}_{side}'] = parent if parent in ('chest','hips') else f'{parent}_{side}'

MIXAMO = {'hips': 'Hips', 'spine': 'Spine', 'spine1': 'Spine1', 'chest': 'Spine2', 'neck': 'Neck', 'head': 'Head'}
JACKET = {'hips': 'root.x', 'spine': 'spine_01.x', 'spine1': 'spine_02.x',
          'chest': 'spine_03.x', 'neck': 'neck.x', 'head': 'head.x'}
RIGIFY = {'hips': 'DEF-spine', 'spine': 'DEF-spine.001', 'spine1': 'DEF-spine.002',
          'chest': 'DEF-spine.004', 'neck': 'DEF-spine.005', 'head': 'DEF-spine.006'}
CHARACTER_CREATOR = dict(zip(('hips','spine','spine1','chest','neck','head'),
    ('CC_Base_Pelvis','CC_Base_Waist','CC_Base_Spine01','CC_Base_Spine02','CC_Base_NeckTwist01','CC_Base_Head')))
ROCKETBOX = dict(zip(('hips','spine','spine1','chest','neck','head'),
    ('Bip01 Pelvis','Bip01 Spine','Bip01 Spine1','Bip01 Spine2','Bip01 Neck','Bip01 Head')))
PHONE_SCAN = dict(zip(('hips','spine','spine1','chest','neck','head'),
    ('pelvis','spine1','spine2','spine3','neck','head')))
JESSICA = dict(zip(('hips','spine','spine1','chest','neck','head'),
    ('spine05','spine04','spine03','spine01','neck01','head')))
RENDERPEOPLE = dict(zip(('hips','spine','spine1','chest','neck','head'),
    ('hip','spine_01','spine_02','spine_03','neck','head')))
BUSINESS_GIRL = dict(zip(('hips','spine','spine1','chest','neck','head'),
    ('pelvis','spine_01','spine_03','spine_05','neck_01','head')))
RIGIFY_DEFORM = {'pelvis':'hips', 'spine_01':'spine', 'spine_02':'spine',
                 'spine_03':'spine1', 'spine_04':'chest', 'spine_05':'chest',
                 'neck_01':'neck', 'neck_02':'neck', 'head':'head'}
for side, prefix in (('L','Left'),('R','Right')):
    for target, mixamo, jacket, rigify in (
        ('shoulder','Shoulder','shoulder','shoulder'), ('upperarm','Arm','arm_stretch','upper_arm'),
        ('forearm','ForeArm','forearm_stretch','forearm'), ('hand','Hand','hand','hand'),
        ('thigh','UpLeg','thigh_stretch','thigh'), ('calf','Leg','leg_stretch','shin'),
        ('foot','Foot','foot','foot'), ('toe','ToeBase','toes_01','toe'),
    ):
        key=f'{target}_{side}'
        MIXAMO[key]=prefix+mixamo
        JACKET[key]=f'{jacket}.{side.lower()}'
        RIGIFY[key]=f'DEF-{rigify}.{side}'
    for source,target in (('clavicle','shoulder'),('upperarm','upperarm'),('lowerarm','forearm'),
                          ('hand','hand'),('thigh','thigh'),('calf','calf'),('foot','foot'),('ball','toe')):
        RIGIFY_DEFORM[f'{source}_{side.lower()}']=f'{target}_{side}'
        BUSINESS_GIRL[f'{target}_{side}']=f'{source}_{side.lower()}'
    for target, biped, scan in (
        ('shoulder','Clavicle','collar'), ('upperarm','UpperArm','shoulder'),
        ('forearm','Forearm','elbow'), ('hand','Hand','wrist'), ('thigh','Thigh','hip'),
        ('calf','Calf','knee'), ('foot','Foot','ankle'), ('toe','Toe0','ankle_end')):
        key=f'{target}_{side}'
        CHARACTER_CREATOR[key]=f'CC_Base_{side}_{biped if target!="toe" else "ToeBase"}'
        ROCKETBOX[key]=f'Bip01 {side} {biped}'
        PHONE_SCAN[key]=f'{prefix.lower()}_{scan}'
    for target, makehuman, renderpeople in (
        ('shoulder','clavicle','shoulder'), ('upperarm','upperarm01','upperarm'),
        ('forearm','lowerarm01','lowerarm'), ('hand','wrist','hand'), ('thigh','upperleg01','upperleg'),
        ('calf','lowerleg01','lowerleg'), ('foot','foot','foot'), ('toe','toe','toe')):
        JESSICA[f'{target}_{side}']=f'{makehuman}.{side}'
        RENDERPEOPLE[f'{target}_{side}']=f'{renderpeople}_{side.lower()}'

# Metres in the source scan's rest pose. Asymmetrical scans are fitted at each hinge.
FITTED = {
    'BlueDress': [(0,.025,.013),(0,.018,.15),(0,.018,.29),(0,.019,.47),(0,.012,.636),(0,-.018,.712),
                  (.071,.023,.574),(.152,.025,.574),(.23,.046,.336),(.339,-.016,.06),
                  (.102,.029,-.02),(.127,.014,-.345),(.128,.042,-.837),(.14,-.076,-.922)],
    'Joe': [(0,.016,.944),(0,.02,1.036),(0,.027,1.145),(0,.034,1.269),(0,.035,1.422),(0,.013,1.508),
            (.054,.04,1.39),(.176,.026,1.386),(.305,.027,1.158),(.413,-.069,.941),
            (.084,.015,.889),(.105,.004,.5),(.113,.043,.098),(.131,-.101,.025)],
    'Scan': [(-.025,.07,1.159),(-.024,.085,1.285),(-.021,.097,1.40),(-.021,.105,1.58),(-.024,.078,1.779),(-.02,.038,1.864),
             (.052,.112,1.75),(.188,.092,1.698),(.419,.03,1.515),(.622,-.051,1.33),
             (.091,.059,1.102),(.111,.016,.730),(.124,.027,.414),(.156,-.138,.280)],
}


# Hinge positions measured in metres from the prepared, weighted meshes.
COLLAPSED_LIMBS = {
    'Plaid': {'upperarm':(.183,.063,1.458), 'forearm':(.423,.083,1.318),
              'thigh':(.085,.016,.928), 'calf':(.083,.019,.535), 'toe':(.080,-.108,.033)},
    'Leather': {'upperarm':(.145,.045,1.408), 'forearm':(.362,.057,1.278),
                'thigh':(.079,.020,.948), 'calf':(.079,.023,.568), 'toe':(.074,-.070,.035)},
}


def restore_limb_joints(role, points):
    for side, sign in (('L', 1.), ('R', -1.)):
        for bone, (x, y, z) in COLLAPSED_LIMBS.get(role, {}).items():
            name = f'{bone}_{side}'
            if points[name].z < .01:
                points[name] = Vector((sign*x, y, z))


def repair_prepared(role, source, output):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    load_source(source/(role+'.fbx'))
    old = next(obj for obj in bpy.context.scene.objects if obj.type == 'ARMATURE')
    objects = [obj for obj in bpy.context.scene.objects if obj.type == 'MESH']
    points = {bone.name:old.matrix_world@bone.head_local for bone in old.data.bones}
    restore_limb_joints(role, points)
    freeze(objects, Matrix.Identity(4))
    bpy.data.objects.remove(old, do_unlink=True)
    rig = create_rig(role, points)
    for obj in objects:
        obj.parent = rig
        obj.modifiers.new('Deform', 'ARMATURE').object = rig
    export_rig(objects, rig, output/(role+'.fbx'))


def load_source(path):
    if path.suffix=='.blend':
        bpy.ops.wm.open_mainfile(filepath=str(path), load_ui=False, use_scripts=False)
    elif path.suffix=='.fbx':
        bpy.ops.import_scene.fbx(filepath=str(path))
    else:
        bpy.ops.import_scene.gltf(filepath=str(path))


def bare_meshes(role):
    meshes=[obj for obj in bpy.context.scene.objects if obj.type=='MESH' and obj.data.polygons and not obj.hide_render]
    if role not in FITTED:
        meshes=[obj for obj in meshes if any(m.type=='ARMATURE' and m.object for m in obj.modifiers)]
    return meshes


def bounds(meshes):
    corners=[obj.matrix_world@Vector(c) for obj in meshes for c in obj.bound_box]
    return [Vector(func(c[i] for c in corners) for i in range(3)) for func in (min,max)]


def source_name(name):
    if name.startswith('rp_nathan_animated_003_walking_'):
        return name.removeprefix('rp_nathan_animated_003_walking_').lower()
    if name.startswith('ludovisions_FC1_'):
        name='CC_Base_'+name.removeprefix('ludovisions_FC1_')
    return re.sub(r'_\d+$','',re.sub(r'^mixamorig[:_]','',name)).lower()


def fitted_joints(role, objects, matrix):
    if role in FITTED:
        data = FITTED[role]
        middle = dict(zip(list(PARENTS)[1:7], data[:6]))
        points = {key:matrix@Vector(p) for key,p in middle.items()}
        for side in ('L','R'):
            for key, p in zip(list(PARENTS)[7:15], data[6:]):
                x,y,z=p
                if side=='R':
                    x=2*data[0][0]-x
                points[f'{key[:-2]}_{side}']=matrix@Vector((x,y,z))
        return points, {}
    source = next(m.object for obj in objects for m in obj.modifiers if m.type=='ARMATURE' and m.object)
    pose=role=='Jessica'
    source_bones=source.pose.bones if pose else source.data.bones
    lookup={(b.name.lower() if role=='BusinessGirl' else source_name(b.name)):b for b in source_bones}
    names = {'Jacket':JACKET,'Rigify':RIGIFY,'Plaid':CHARACTER_CREATOR,'Leather':CHARACTER_CREATOR,'Ludovisions':CHARACTER_CREATOR,
             'Rocketbox':ROCKETBOX,'PhoneScan':PHONE_SCAN,'Jessica':JESSICA,'Nathan':RENDERPEOPLE,
             'BusinessGirl':BUSINESS_GIRL}.get(role,MIXAMO).copy()
    if role=='Base':
        names.update(spine='Spine02',spine1='Spine01',chest='Spine')
    points={}
    reverse={}
    for key, original in names.items():
        bone=lookup.get(original.lower())
        if role=='PhoneScan' and key.startswith('toe_'):
            bone=None
        if bone is None and role=='Jacket' and key.startswith('shoulder_'):
            for candidate in (f'collar.{key[-1].lower()}',f'clavicle.{key[-1].lower()}'):
                if bone := lookup.get(candidate):
                    break
        if bone is None and key.startswith('shoulder_'):
            upper=lookup[names[f'upperarm_{key[-1]}'].lower()]
            shoulder=source.matrix_world@upper.head_local
            chest=source.matrix_world@lookup[names['chest'].lower()].head_local
            points[key]=matrix@chest.lerp(shoulder,.28)
            continue
        if bone is None and key.startswith('toe_'):
            points[key]=points[f'foot_{key[-1]}']+Vector((0.,-.12,-.035))
            continue
        if bone is None:
            raise ValueError(f'{role} is missing joint {original}')
        points[key]=matrix@source.matrix_world@(bone.head if pose else bone.head_local)
        if key.startswith('toe_') and (points[key]-points[f'foot_{key[-1]}']).length<.025:
            points[key]=points[f'foot_{key[-1]}']+Vector((0.,-.12,-.035))
        reverse[bone.name]=key
    if role=='Rigify':
        # The skin is weighted to the MetaHuman deform chains driven by Rigify.
        for bone in source.data.bones:
            name=bone.name.removeprefix('DEF-MB-').lower()
            if name in RIGIFY_DEFORM and bone.name.startswith('DEF-MB-'):
                reverse[bone.name]=RIGIFY_DEFORM[name]
            elif name.startswith('facial_'):
                reverse[bone.name]='neck' if 'neck' in name else 'head'
    remap={}
    for bone in source.data.bones:
        nearest=bone
        while nearest and nearest.name not in reverse:
            nearest=nearest.parent
        remap[bone.name]=reverse[nearest.name] if nearest else 'hips'
    restore_limb_joints(role, points)
    return points, remap


def create_rig(role, points):
    data=bpy.data.armatures.new(role)
    obj=bpy.data.objects.new('Armature', data)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active=obj
    obj.select_set(True)
    points=dict(points,root=Vector((0,0,0)))
    bpy.ops.object.mode_set(mode='EDIT')
    for name, parent in PARENTS.items():
        bone=data.edit_bones.new(name)
        bone.head=points[name]
        child=next((n for n,p in PARENTS.items() if p==name), None)
        if child and name!='root':
            bone.tail=points[child]
        elif name.startswith('hand_'):
            direction=(points[name]-points[parent]).normalized()
            bone.tail=bone.head+direction*.105
        elif name.startswith('toe_'):
            bone.tail=bone.head+Vector((0,-.06,0))
        else:
            bone.tail=bone.head+Vector((0,0,.11))
        if parent:
            bone.parent=data.edit_bones[parent]
        bone.use_deform=name!='root'
    bpy.ops.object.mode_set(mode='OBJECT')
    return obj


def select(objects):
    bpy.ops.object.select_all(action='DESELECT')
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active=objects[0]


def freeze(objects, matrix):
    positions=[matrix@obj.matrix_world for obj in objects]
    for obj, pose in zip(objects,positions):
        obj.animation_data_clear()
        if obj.data.users>1:
            obj.data=obj.data.copy()
        if obj.data.shape_keys:
            obj.shape_key_clear()
        obj.modifiers.clear()
        obj.parent=None
        obj.matrix_world=Matrix.Identity(4)
        obj.data.transform(pose)
        obj.data.update()


def reduce(obj, triangles):
    select([obj])
    obj.data.calc_loop_triangles()
    if len(obj.data.loop_triangles)>triangles:
        modifier=obj.modifiers.new('Street mesh budget', 'DECIMATE')
        modifier.ratio=triangles/len(obj.data.loop_triangles)
        bpy.ops.object.modifier_apply(modifier=modifier.name)


def transfer_weights(obj, rig, remap):
    original = [remap.get(group.name) for group in obj.vertex_groups]
    weights = defaultdict(list)
    for vertex in obj.data.vertices:
        combined=defaultdict(float)
        for weight in vertex.groups:
            if target := original[weight.group]:
                combined[target] += weight.weight
        if combined:
            ranked=sorted(combined.items(),key=lambda p:-p[1])[:4]
        else:
            ranked=[('head' if vertex.co.z>rig.data.bones['neck'].head_local.z else 'hips',1.)]
        total=sum(value for _,value in ranked)
        for group,value in ranked:
            if value>1.e-6:
                weights[group,round(value/total,4)].append(vertex.index)
    obj.vertex_groups.clear()
    groups={name:obj.vertex_groups.new(name=name) for name in PARENTS if name!='root'}
    for (name,value), indices in weights.items():
        groups[name].add(indices,value,'REPLACE')


def remove_invisible_shells(obj):
    hidden={i for i,mat in enumerate(obj.data.materials)
            if mat.name=='M_Hide' or any(tag in mat.name.lower() for tag in ('eyeshell','eye_occlusion','tearline','cornea'))}
    if hidden:
        bm=bmesh.new()
        bm.from_mesh(obj.data)
        bmesh.ops.delete(bm,geom=[face for face in bm.faces if face.material_index in hidden],context='FACES')
        bm.to_mesh(obj.data)
        bm.free()


def restore_unreal_finishes(objects, folder):
    materials={m for obj in objects for m in obj.data.materials}
    for material in materials:
        nodes=material.node_tree.nodes
        links=material.node_tree.links
        shader=next(n for n in nodes if n.type=='BSDF_PRINCIPLED')
        key=re.sub(r'_(?:B\d+_Inst|Inst_\d+|Inst|00\d)$','',material.name)
        if material.name.startswith('M_EYES_Inst'):
            key='Std_Eye_L'
        for texture in (n for n in nodes if n.type=='TEX_IMAGE' and n.image):
            file=folder/(Path(texture.image.filepath).stem+'.tga')
            if file.is_file():
                texture.image=bpy.data.images.load(str(file),check_existing=True)
        color_file=folder/(key+'_Diffuse.tga')
        if color_file.is_file():
            color=nodes.new('ShaderNodeTexImage')
            color.image=bpy.data.images.load(str(color_file),check_existing=True)
            links.new(color.outputs['Color'],shader.inputs['Base Color'])
        else:
            color=next((link.from_node for link in shader.inputs['Base Color'].links if link.from_node.type=='TEX_IMAGE'),None)
            shader.inputs['Base Color'].default_value=(.057,.064,.080,1.)
        normal_file=folder/(key+'_Normal.tga')
        if normal_file.is_file():
            detail=nodes.new('ShaderNodeTexImage')
            detail.image=bpy.data.images.load(str(normal_file),check_existing=True)
            detail.image.colorspace_settings.name='Non-Color'
            normal=nodes.new('ShaderNodeNormalMap')
            links.new(detail.outputs['Color'],normal.inputs['Color'])
            links.new(normal.outputs['Normal'],shader.inputs['Normal'])
        opacity_file=folder/(key+'_Opacity.tga')
        if color and min(color.image.size)>0 and opacity_file.is_file() and any(s in key.lower() for s in ('hair','scalp','lash')):
            opacity=bpy.data.images.load(str(opacity_file),check_existing=True)
            opacity.colorspace_settings.name='Non-Color'
            pixels=fit_pixels(color.image,1024,1024)
            pixels[:,:,3]=fit_pixels(opacity,1024,1024)[:,:,0]
            albedo=bpy.data.images.new(key+'_Cutout',1024,1024,alpha=True)
            albedo.pixels.foreach_set(pixels.ravel())
            color.image=albedo
            links.new(color.outputs['Alpha'],shader.inputs['Alpha'])


def bind_scan(obj, rig):
    # Scans and layered clothes often have open seams. Blend distances along
    # each fitted limb so the two sides of a seam get the same weights.
    bones=[b for b in rig.data.bones if b.use_deform]
    pos=np.empty(len(obj.data.vertices)*3,dtype=np.float32)
    obj.data.vertices.foreach_get('co',pos)
    pos=pos.reshape(-1,3)
    dist=np.empty((len(pos),len(bones)),dtype=np.float32)
    neighbours=np.eye(len(bones),dtype=bool)
    indices={b.name:i for i,b in enumerate(bones)}
    for i,bone in enumerate(bones):
        start=np.asarray(bone.head_local)
        line=np.asarray(bone.tail_local)-start
        delta=pos-start
        along=np.clip((delta@line)/max(1.e-8,line@line),0.,1.)
        dist[:,i]=np.sum((delta-along[:,None]*line)**2,axis=1)
        if bone.parent and bone.parent.name in indices:
            j=indices[bone.parent.name]
            neighbours[i,j]=neighbours[j,i]=True
    nearest=dist.argmin(axis=1)
    weights=np.exp(-(dist-dist.min(axis=1,keepdims=True))/.0045)*neighbours[nearest]
    face=pos[:,2]>rig.data.bones['head'].head_local.z+.025
    weights[face]=0.
    weights[face,indices['head']]=1.
    selected=np.argsort(weights,axis=1)[:,-4:]
    selected_weights=np.take_along_axis(weights,selected,axis=1)
    selected_weights/=selected_weights.sum(axis=1,keepdims=True)
    batches=defaultdict(list)
    for vertex,(ids,values) in enumerate(zip(selected,selected_weights)):
        for index,weight in zip(ids,values):
            if weight>.001:
                batches[int(index),round(float(weight),4)].append(vertex)
    groups=[obj.vertex_groups.new(name=b.name) for b in bones]
    for (index,weight), vertices in batches.items():
        groups[index].add(vertices,weight,'REPLACE')


def dress_rigify(objects, source_folder, rig, normalizing):
    # Refit Joe's authored tee and shorts to the larger body, keeping the fabric folds.
    old=set(bpy.context.scene.objects)
    load_source(source_folder/CATALOG['Joe'][0])
    garments=[obj for obj in bpy.context.scene.objects if obj not in old and obj.type=='MESH'
              and obj.name.lower().startswith(('tshirt','shorts'))]
    if not garments:
        raise RuntimeError('Joe garment meshes are needed to dress Rigify')
    body=objects[0]
    bpy.context.view_layer.update()
    tree=BVHTree.FromObject(body,bpy.context.evaluated_depsgraph_get())
    freeze(garments,Matrix.Identity(4))
    for obj in garments:
        tee=obj.name.lower().startswith('tshirt')
        cloth=bpy.data.materials.new('Sea green cotton') if tee else obj.data.materials[0]
        if tee:
            cloth.use_nodes=True
            shader=cloth.node_tree.nodes.get('Principled BSDF')
            shader.inputs['Base Color'].default_value=(.064,.24,.23,1.)
            shader.inputs['Roughness'].default_value=.72
            obj.data.materials[0]=cloth
        for v in obj.data.vertices:
            x,y,z=v.co
            point=Vector((x*(1.17 if tee else 1.2), y*(1.41 if tee else 1.15)-.019,
                          (z-.89)*1.12+1.012 if tee else (z-.69)*1.13+.684))
            point=normalizing@point
            hit, normal, _, _ = tree.find_nearest(point)
            if hit is not None and (point-hit).dot(normal)<.012:
                point=hit+normal*.014
            v.co=point
        obj.data.update()
        modifier=obj.modifiers.new('Follow fitted body weights','DATA_TRANSFER')
        modifier.object=body
        modifier.use_vert_data=True
        modifier.data_types_verts={'VGROUP_WEIGHTS'}
        modifier.vert_mapping='POLYINTERP_NEAREST'
        for group in body.vertex_groups:
            obj.vertex_groups.new(name=group.name)
        select([obj])
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    return garments


def prepare(role, source_folder, output):
    file,height=CATALOG[role]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    load_source(source_folder/file)
    objects=bare_meshes(role)
    for obj in bpy.context.scene.objects:
        if obj.type=='ARMATURE' and role!='Jessica':
            obj.data.pose_position='REST'
    if role=='PhoneScan':
        rotate=Matrix.Rotation(np.pi/2.,4,'X')
        for obj in bpy.context.scene.objects:
            if not obj.parent:
                obj.matrix_world=rotate@obj.matrix_world
    bpy.context.view_layer.update()
    if role=='Jessica':
        depsgraph=bpy.context.evaluated_depsgraph_get()
        meshes=[bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph),preserve_all_data_layers=True,
                                              depsgraph=depsgraph) for obj in objects]
        for obj, mesh in zip(objects,meshes):
            obj.data=mesh
        posed=[obj.matrix_world@v.co for obj in objects for v in obj.data.vertices]
        lo,hi=[Vector(func(v[axis] for v in posed) for axis in range(3)) for func in (min,max)]
    else:
        lo,hi=bounds(objects)
    factor=height/(hi.z-lo.z)
    center=Vector(((hi.x+lo.x)*.5,0.,lo.z))
    matrix=Matrix.Scale(factor,4)@Matrix.Translation(-center)
    points, remap=fitted_joints(role,objects,matrix)
    freeze(objects,matrix)
    if role=='BusinessGirl':
        restore_unreal_finishes(objects,source_folder)
    if role in ('Rigify','Plaid','Leather','Ankit','Jacket','BusinessGirl'):
        for obj in objects:
            remove_invisible_shells(obj)
    select(objects)
    if role!='Rigify':
        bpy.ops.object.join()
        objects=[bpy.context.object]
    if role=='Scan':
        # The GLB splits one continuous surface into many buffer primitives.
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.mesh.remove_doubles(threshold=.0001)
        bpy.ops.object.mode_set(mode='OBJECT')
    for obj in objects:
        reduce(obj, 48000 if role=='Joe' else 57000 if role!='Rigify' else 29000)
    rig=create_rig(role,points)
    for obj in objects:
        if remap:
            transfer_weights(obj,rig,remap)
        else:
            bind_scan(obj,rig)
    if role=='Rigify':
        objects+=dress_rigify(objects,source_folder,rig,matrix)
        select(objects)
        bpy.ops.object.join()
        objects=[bpy.context.object]
    body=objects[0]
    weighted={body.vertex_groups[w.group].name for vertex in body.data.vertices for w in vertex.groups if w.weight>.3}
    missing=set(PARENTS)-weighted-{'root','shoulder_L','shoulder_R','neck','spine','spine1','chest','toe_L','toe_R'}
    if missing:
        raise ValueError(f'{role} is missing body weights for {sorted(missing)}')
    body.name=f'Pedestrian{role}'
    body.parent=rig
    body.modifiers.clear()
    body.modifiers.new('Deform','ARMATURE').object=rig
    finish=pack(body.data,role,output)
    # Unreal binds the persisted atlas by slot name. Texture nodes in the FBX
    # duplicate the same texture when opaque and masked sections share an atlas.
    for material in body.data.materials:
        material.use_nodes=False
    export_rig([body], rig, output/f'{role}.fbx')
    body.data.calc_loop_triangles()
    finish.update(height_m=height,triangles=len(body.data.loop_triangles),parents=PARENTS)
    if role in LOCOMOTION_ONLY:
        finish['locomotion_only']=True
    print('Prepared',role,finish,flush=True)
    return finish


def export_rig(objects, rig, destination):
    select([*objects,rig])
    bpy.context.scene.unit_settings.system='METRIC'
    bpy.ops.export_scene.fbx(filepath=str(destination),use_selection=True,object_types={'MESH','ARMATURE'},
        axis_forward='-Y',axis_up='Z',apply_unit_scale=True,mesh_smooth_type='FACE',
        use_tspace=True,add_leaf_bones=False,bake_anim=False)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,default=Path.home()/'Downloads')
    parser.add_argument('--repair-prepared',action='store_true',help='Repair collapsed joints in prepared Plaid/Leather FBX meshes')
    parser.add_argument('--output',type=Path,default=SOURCE)
    parser.add_argument('roles',nargs='*',metavar='ROLE',help='Subset of '+', '.join(CATALOG))
    args=parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    for role in args.roles:
        if role not in CATALOG:
            parser.error(f'Unknown role: {role}')
    args.output.mkdir(parents=True,exist_ok=True)
    manifest_path=args.output/'meshes.json'
    manifest=json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
    if args.repair_prepared:
        if not args.roles or any(name not in COLLAPSED_LIMBS for name in args.roles):
            parser.error('--repair-prepared requires Plaid or Leather')
        for name in args.roles:
            repair_prepared(name,args.source,args.output)
        sys.exit(0)
    for name in args.roles or CATALOG:
        manifest[name]=prepare(name,args.source,args.output)
        manifest_path.write_text(json.dumps(manifest,indent=2)+'\n')
