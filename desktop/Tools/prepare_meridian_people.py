"""Prepare the seven supplied people as game-ready skeletal meshes in Blender."""

import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from meridian_skin_atlas import pack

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
}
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

# Metres in the source scan's rest pose. Asymmetrical scans are fitted at each hinge.
FITTED = {
    'Joe': [(0,.016,.944),(0,.02,1.036),(0,.027,1.145),(0,.034,1.269),(0,.035,1.422),(0,.013,1.508),
            (.054,.04,1.39),(.176,.026,1.386),(.305,.027,1.158),(.413,-.069,.941),
            (.084,.015,.889),(.105,.004,.5),(.113,.043,.098),(.131,-.101,.025)],
    'Scan': [(-.025,.07,.998),(-.024,.085,1.086),(-.021,.097,1.2),(-.021,.105,1.336),(-.024,.078,1.526),(-.02,.038,1.635),
             (.055,.112,1.481),(.171,.107,1.447),(.351,.041,1.245),(.535,-.038,1.132),
             (.081,.059,.961),(.104,.016,.543),(.124,.027,.128),(.156,-.138,.039)],
}


def load_source(path):
    if path.suffix=='.blend':
        bpy.ops.wm.open_mainfile(filepath=str(path), load_ui=False, use_scripts=False)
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
    return re.sub(r'_0\d+$','',re.sub(r'^mixamorig[:_]','',name)).lower()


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
    lookup={source_name(b.name):b for b in source.data.bones}
    names = JACKET if role=='Jacket' else RIGIFY if role=='Rigify' else MIXAMO.copy()
    if role=='Base':
        names.update(spine='Spine02',spine1='Spine01',chest='Spine')
    points={}
    reverse={}
    for key, original in names.items():
        bone=lookup.get(original.lower())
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
        if bone is None:
            raise ValueError(f'{role} is missing joint {original}')
        points[key]=matrix@source.matrix_world@bone.head_local
        reverse[bone.name]=key
    remap={}
    for bone in source.data.bones:
        nearest=bone
        while nearest and nearest.name not in reverse:
            nearest=nearest.parent
        remap[bone.name]=reverse[nearest.name] if nearest else 'hips'
    if role=='Rigify':
        # The separate facial skin has many expression drivers. Follow its head.
        for bone in source.data.bones:
            if any(word in bone.name.lower() for word in ('face','brow','jaw','eye','cheek','lid','chin','teeth','tongue')):
                remap[bone.name]='head'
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
    original = [remap.get(group.name,'hips') for group in obj.vertex_groups]
    weights = defaultdict(list)
    for vertex in obj.data.vertices:
        combined=defaultdict(float)
        for weight in vertex.groups:
            combined[original[weight.group]] += weight.weight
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
        if obj.type=='ARMATURE':
            obj.data.pose_position='REST'
    bpy.context.view_layer.update()
    lo,hi=bounds(objects)
    factor=height/(hi.z-lo.z)
    center=Vector(((hi.x+lo.x)*.5,0.,lo.z))
    matrix=Matrix.Scale(factor,4)@Matrix.Translation(-center)
    points, remap=fitted_joints(role,objects,matrix)
    freeze(objects,matrix)
    select(objects)
    if role!='Rigify':
        bpy.ops.object.join()
        objects=[bpy.context.object]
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
    body.name=f'Pedestrian{role}'
    body.parent=rig
    body.modifiers.clear()
    body.modifiers.new('Deform','ARMATURE').object=rig
    finish=pack(body.data,role,output)
    select([body,rig])
    bpy.context.scene.unit_settings.system='METRIC'
    bpy.ops.export_scene.fbx(filepath=str(output/f'{role}.fbx'),use_selection=True,object_types={'MESH','ARMATURE'},
        axis_forward='-Y',axis_up='Z',apply_unit_scale=True,mesh_smooth_type='FACE',
        use_tspace=True,add_leaf_bones=False,bake_anim=False)
    body.data.calc_loop_triangles()
    finish.update(height_m=height,triangles=len(body.data.loop_triangles),parents=PARENTS)
    print('Prepared',role,finish,flush=True)
    return finish


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,default=Path.home()/'Downloads')
    parser.add_argument('--output',type=Path,default=SOURCE)
    parser.add_argument('roles',nargs='*',choices=[*CATALOG],default=list(CATALOG))
    args=parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    args.output.mkdir(parents=True,exist_ok=True)
    manifest_path=args.output/'meshes.json'
    manifest=json.loads(manifest_path.read_text()) if manifest_path.exists() else {}
    for name in args.roles:
        manifest[name]=prepare(name,args.source,args.output)
        manifest_path.write_text(json.dumps(manifest,indent=2)+'\n')
