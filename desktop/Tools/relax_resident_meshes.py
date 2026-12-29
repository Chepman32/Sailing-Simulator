"""Generate fitted mesh variants from the retained Meridian FBXs, without rebinding the skeleton."""
from pathlib import Path
import sys

import bpy
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
from prepare_meridian_people import SOURCE, load_source, export_rig, select


def unit(v):
    return v/np.linalg.norm(v)


def soften_sleeve(obj):
    # The scan has no source rig. Smooth changes in its nearest-bone
    # assignment over connected faces, without leaking into the torso.
    vertices=obj.data.vertices
    weights=np.zeros((len(vertices),len(obj.vertex_groups)))
    for v in vertices:
        for g in v.groups:
            weights[v.index,g.group]=g.weight
    links=np.array([e.vertices for e in obj.data.edges])
    a,b=np.vstack((links,links[:,::-1])).T
    count=np.maximum(1,np.bincount(a,minlength=len(vertices)))[:,None]
    sleeve=np.array([.15<abs(v.co.x)<.60 and v.co.z>1.08 for v in vertices])
    for _ in range(6):
        adjacent=np.zeros_like(weights)
        np.add.at(adjacent,a,weights[b])
        weights[sleeve]=(.35*weights+.65*adjacent/count)[sleeve]
    for i in np.flatnonzero(sleeve):
        indices=[k for k in weights[i].argsort()[-4:] if weights[i,k]>.001]
        if not indices:
            continue
        total=weights[i,indices].sum()
        for g in [g.group for g in vertices[int(i)].groups]:
            obj.vertex_groups[g].remove([int(i)])
        for k in indices:
            obj.vertex_groups[int(k)].add([int(i)],weights[i,k]/total,'REPLACE')


def relax(obj,rig,name):
    # Use the wrist and the four knuckles, rather than a world-space bend.
    # This leaves sleeve cuffs, thumb opposition, UV seams and nail beds intact.
    assert obj.matrix_world.to_translation().length < 1e-4
    vertices=obj.data.vertices
    xyz=np.array([v.co for v in vertices])
    for side,sign in [('L',1),('R',-1)]:
        label='hand_'+side
        group=obj.vertex_groups[label].index
        hand=np.array([any(g.group==group and g.weight>.3 for g in v.groups) for v in vertices])
        wrist=np.array(rig.matrix_world@rig.data.bones[label].head_local)
        limb=xyz[hand]-wrist
        length=np.linalg.norm(limb,axis=1)
        along=unit(limb[length>np.percentile(length,90)].mean(0))
        forward=unit(np.cross(along,[0,0,-1]))*sign
        inward=unit(np.cross(forward,along))*sign
        distance=limb@along
        across=limb@forward
        # The knuckles fan out. The index is less curled than the little
        # finger. Apply a circular bend so the tips retain their thickness.
        extent=np.percentile(distance,99.5)
        offset=np.maximum(0,distance-.47*extent)
        bend=(1.03+.34*np.clip(across/.048,-1.,1.))/(extent*.53)
        angle=offset*bend
        radius=1./bend-limb@inward
        delta=(radius*np.sin(angle)-offset)[:,None]*along
        delta+=(radius*(1.-np.cos(angle)))[:,None]*inward
        xyz[hand]+=delta
        print(name,side,'palm axis',along.round(2),'finger arc (cm)',round(100*np.linalg.norm(delta,axis=1).max(),1))
    vertices.foreach_set('co',xyz.astype(np.float32).reshape(-1))
    if obj.data.has_custom_normals:
        select([obj])
        bpy.context.view_layer.objects.active=obj
        bpy.ops.mesh.customdata_custom_splitnormals_clear()
    obj.data.update()


def prepare(role):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    load_source(SOURCE/(role+'.fbx'))
    rig=next(o for o in bpy.context.scene.objects if o.type=='ARMATURE')
    obj,=[o for o in bpy.context.scene.objects if o.type=='MESH']
    if role=='Scan':
        soften_sleeve(obj)
    relax(obj,rig,role)
    output=Path(__file__).resolve().parents[1]/'Saved/CoastalSources/Residents'
    output.mkdir(exist_ok=True,parents=True)
    export_rig([obj],rig,output/(role+'.fbx'))


if __name__=='__main__':
    for role in ('Jacket','Standing','Mike','Scan'):
        prepare(role)
