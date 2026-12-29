"""Bake the right hand of Arunthayan into local grip coordinates. Run with Blender.
Only the skin islands used by the hand are copied to the Unreal import directory.
"""
from pathlib import Path
import struct
import zlib

import bmesh
import bpy
import numpy as np


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'Saved/CoastalSources'
OUT.mkdir(parents=True, exist_ok=True)
body = bpy.data.objects['Body Lp']
arm = bpy.data.objects['Arunthayan']
bones = arm.data.bones


def head(name):
    return np.array(arm.matrix_world @ bones[name+'.r'].head_local) * 100


def unit(x):
    return x / np.linalg.norm(x)


wrist = head('hand')
forward = unit(wrist - head('forearm_twist'))
# Remove the character and the hidden parts of the forearm before subdivision.
obj = bpy.data.objects.new('Skipper grip', body.data.copy())
bpy.context.scene.collection.objects.link(obj)
for group in body.vertex_groups:
    obj.vertex_groups.new(name=group.name)
obj.shape_key_clear()
obj.matrix_world = body.matrix_world.copy()
bpy.context.view_layer.objects.active = obj
bm = bmesh.new()
bm.from_mesh(obj.data)
drop = []
for v in bm.verts:
    p = np.array(obj.matrix_world @ v.co) * 100 - wrist
    if np.linalg.norm(p) > 24 or p @ forward < -6 or abs(p[0]) > 14:
        drop.append(v)
bmesh.ops.delete(bm, geom=drop, context='VERTS')
bm.to_mesh(obj.data)
bm.free()
print('hand cage', len(obj.data.vertices), len(obj.data.polygons))

# Source pixels are already encoded in sRGB (albedo) and linear data (other channels).
def pixels(key):
    img = next(i for i in bpy.data.images if i.name.startswith('Body_'+key+'.png'))
    assert tuple(img.size) == (4096,4096)
    buf = np.empty(4096*4096*4, np.float32)
    img.pixels.foreach_get(buf)
    rgb = buf.reshape((4096,4096,4))[y0:y0+size, x0:x0+size, :3].copy()
    if img.colorspace_settings.name == 'sRGB':
        # Blender's byte-backed image pixels retain the file's gamma encoding.
        assert not img.is_float
    return np.clip(rgb*255+.5, 0, 255).astype('uint8')


def png(name, rgb):
    def chunk(tag, data):
        return struct.pack('>I', len(data))+tag+data+struct.pack('>I', zlib.crc32(tag+data))
    rgb[~mask] = 0
    data = b''.join(b'\0'+row.tobytes() for row in rgb[::-1])
    (OUT / (name+'.png')).write_bytes(b'\x89PNG\r\n\x1a\n'+
        chunk(b'IHDR', struct.pack('>IIBBBBB', size,size,8,2,0,0,0)) +
        chunk(b'IDAT', zlib.compress(data, 6))+chunk(b'IEND', b''))


size = 2048
coords = np.array([l.uv for l in obj.data.uv_layers.active.data]) * 4096
print('uv bounds',coords.min(0),coords.max(0))
x0, y0 = np.clip(np.round(coords.mean(0)-size/2),np.ceil(coords.max(0))-size+12,
                 np.minimum(np.floor(coords.min(0))-12,4096-size)).astype(int)
assert np.all(coords.max(0)-[x0,y0] < size-8)
mask = np.zeros((size,size),bool)
for face in obj.data.polygons:
    xy = coords[list(face.loop_indices)]-[x0,y0]
    x,y = np.floor(xy.min(0)).astype(int)
    a,b = np.ceil(xy.max(0)).astype(int)
    mask[y-9:b+9,x-9:a+9] = True
albedo = pixels('Base_color')
print('mean rgb', albedo[mask].mean(0))
png('T_SkipperSkin',albedo)
detail = pixels('Normal_OpenGL')
detail[:,:,1] = 255-detail[:,:,1]
detail[:,:,2] = pixels('Roughness')[:,:,0]
print('mean n/rough', detail[mask].mean(0))
png('T_SkipperDermis', detail)

mod = obj.modifiers.new('Smooth grip', 'SUBSURF')
mod.levels = 1
mod.uv_smooth = 'PRESERVE_BOUNDARIES'
bpy.ops.object.modifier_apply(modifier=mod.name)
mesh = obj.data
mesh.calc_loop_triangles()
points = np.array([obj.matrix_world @ v.co for v in mesh.vertices])*100
print('subdivided',len(points),len(mesh.loop_triangles))
names = ['index','middle','ring','pinky','thumb']
# The five nail beds in the dorsal UV island. Fit each end frame to its own
# plate normal, including the rotated, opposed thumb. No added nail shells.
nails = np.array([(1661,584,13,10),(1547,737,13,11),(1368,772,12,10),
                  (1209,696,9,7),(1646,401,18,14)])
uv = (np.array([l.uv for l in mesh.uv_layers.active.data])*4096-[x0,y0])*[1,-1]+[0,size]
normals = np.array([v.normal for v in mesh.vertices])
loops = np.array([l.vertex_index for l in mesh.loops])
nail = np.zeros(len(mesh.vertices),dtype=int)
frames = {}


def bind(name, index, root, tip, dorsal):
    vector = tip-root
    axis = unit(vector)
    width = unit(np.cross(dorsal,axis))
    back = np.cross(axis,width)
    frames[name+'.r'] = index,root,np.array([axis/np.linalg.norm(vector),width,back]).T


middle = np.mean([head(n+'1') for n in names[:4]],axis=0)
dorsal = unit(np.cross(middle-wrist, head('index1')-head('pinky1')))
bind('hand',0,wrist,middle,dorsal)
bind('forearm_twist',20,wrist,wrist-forward,dorsal)
for i,name in enumerate(names):
    x,y,a,b = nails[i]
    bed = loops[np.sum(((uv-[x,y])/[a,b])**2,axis=1)<1.]
    assert len(bed) > 3
    nail[bed] = i+1
    back = unit(normals[bed].mean(0))
    joints = [head(name+'1'),head('c_'+name+'2'),head('c_'+name+'3')]
    if i != 4:
        bind('c_'+name+'1_base',16+i,wrist,joints[0],dorsal)
    else:
        # The source rig places its short thumb control inside the palm.
        # Extend its lever to the base of the thenar eminence for opposition.
        joints[0] = wrist*.62+joints[0]*.38
    tip = np.array(bones['c_'+name+'3.r'].tail_local)*100
    axis = unit(tip-joints[2])
    last = obj.vertex_groups['c_'+name+'3.r'].index
    end = points[[any(g.group==last and g.weight>.85 for g in v.groups) for v in mesh.vertices]]
    joints.append(joints[2] + axis * max((end-joints[2])@axis))
    print(name,len(bed), 'nail normal',np.round(back,2))
    for j in range(3):
        bind(('c_' if j else '')+name+str(j+1),1+3*i+j,joints[j],joints[j+1],back)

# Four normalized weights in the inverse bind frames, in cm (longitudinal
# coordinate is a fraction of a segment). Seams share the same skin vertex.
skin = bytearray()
for v,p in zip(mesh.vertices,points):
    groups = [(g.weight,frames[obj.vertex_groups[g.group].name]) for g in v.groups
              if obj.vertex_groups[g.group].name in frames and g.weight>1e-5]
    influences = sorted(groups,key=lambda pair:-pair[0])[:4]
    assert influences
    total = sum(w for w,_ in influences)
    indices = [f[0] for _,f in influences]
    skin += bytes(indices+[0]*(4-len(indices)))
    skin += struct.pack('<I',int(nail[v.index]))
    for w,(_,root,axes) in influences:
        skin += struct.pack('<4f',*((p-root)@axes),w/total)
    skin += bytes(16*(4-len(indices)))

corners,faces = {},[]
for tri in mesh.loop_triangles:
    for l in tri.loops:
        key = (int(loops[l]),*np.round(uv[l]/size,6))
        faces.append(corners.setdefault(key,len(corners)))
dest = ROOT/'Content/Coastal/Hands/Digits.bin'
dest.parent.mkdir(exist_ok=True,parents=True)
with dest.open('wb') as out:
    out.write(struct.pack('<4sIII',b'HND2',len(points),len(corners),len(faces)))
    out.write(skin)
    for vertex,u,v in corners:
        out.write(struct.pack('<Iff',vertex,u,v))
    out.write(np.asarray(faces,dtype='<u4').tobytes())
print('Wrote',dest,len(points),len(corners),len(faces)//3)
