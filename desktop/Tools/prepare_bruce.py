"""Trim the supplied Bruce performance to a short, repeatable Alembic sequence."""

import json
from pathlib import Path
import sys

import bpy
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
from meridian_skin_atlas import fit_pixels, write_image


def prepare(output):
    output.mkdir(parents=True,exist_ok=True)
    scene=bpy.context.scene
    body=next(o for o in scene.objects if o.type=='MESH' and len(o.data.vertices)>10000)
    positions=np.empty(len(body.data.vertices)*3,dtype=np.float32)
    frames={}
    for frame in range(0,211,3):
        scene.frame_set(frame)
        mesh=body.evaluated_get(bpy.context.evaluated_depsgraph_get()).data
        mesh.vertices.foreach_get('co',positions)
        frames[frame]=positions.reshape(-1,3)[::36].copy()
    _,first,last=min((np.sqrt(np.mean(np.square(a-b))),start,end)
                     for start,a in frames.items() for end,b in frames.items()
                     if start<90 and 76<=end-start<=150)
    scene.frame_set(first)
    print('BRUCE CLIP',first,last,scene.render.fps,flush=True)

    surfaces={}
    for obj in scene.objects:
        if obj.type!='MESH':
            continue
        for material in obj.data.materials:
            name='Bruce'+material.name.split('_')[-2] if material.name.endswith('_Material') else 'BruceGlasses'
            material.name=name
            images=[node.image for node in material.node_tree.nodes if node.type=='TEX_IMAGE' and node.image]
            surfaces[name]={}
            for image in images:
                kind='Normal' if '_N_' in image.name else 'Color'
                if not min(image.size):
                    raise ValueError(f'Missing Bruce texture {image.filepath}')
                file=f'{name}_{kind}.png'
                write_image(name+'_'+kind,output/file,fit_pixels(image,2048,2048),kind=='Color')
                surfaces[name][kind]=file
    (output/'materials.json').write_text(json.dumps(surfaces,indent=2)+'\n')
    bpy.ops.wm.alembic_export(filepath=str(output/'Bruce.abc'),start=first,end=last,
                             face_sets=True,uvs=True,triangulate=True,as_background_job=False)


if __name__=='__main__':
    prepare(Path(sys.argv[sys.argv.index('--')+1]))
