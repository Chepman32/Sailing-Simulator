"""Construct clothed, subdivided island residents from MPFB anthropometric targets in Blender."""
from functools import lru_cache
import json
from pathlib import Path
import re
import sys

import bpy
import bmesh
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parent))
from island_cast import CAST, DATA, SYSTEM, TILES, WORK, FACE_SHAPES
from island_groom import groom
from island_fibres import bind_fibres, brows, lashes
from island_portrait import portrait, cornea
from prepare_meridian_people import export_rig


@lru_cache(None)
def geometry(path):
    vertices, uv, groups = [], [], {}
    group = ''
    for line in path.read_text().splitlines():
        p = line.split()
        if not p:
            continue
        if p[0]=='v':
            vertices.append(p[1:4])
        elif p[0]=='vt':
            uv.append(p[1:3])
        elif p[0]=='g':
            group = p[1]
        elif p[0]=='f':
            face = [tuple(int(i)-1 for i in v.split('/')[:2]) for v in p[1:]]
            groups.setdefault(group,[]).append(face)
    return np.array(vertices,float), np.array(uv,float), groups


BASE, UV, GROUPS = geometry(DATA/'3dobjs/base.obj')
BONES = json.loads((DATA/'rigs/standard/rig.game_engine.json').read_text())
WEIGHTS = json.loads((DATA/'rigs/standard/weights.game_engine.json').read_text())['weights']
SKIN = np.zeros((len(BASE),len(BONES)))
for index, key in enumerate(BONES):
    for vertex, weight in WEIGHTS[key]:
        SKIN[vertex,index]=weight
SKIN /= np.maximum(SKIN.sum(1,keepdims=True),1.e-9)


def joint_name(key):
    stems = dict(Root='root',pelvis='hips',spine_01='spine',spine_02='spine1',
                 spine_03='chest',neck_01='neck',clavicle='shoulder',lowerarm='forearm',ball='toe')
    if key.endswith(('_l','_r')):
        return stems.get(key[:-2],key[:-2])+key[-2:].upper()
    return stems.get(key,key)


@lru_cache(None)
def target(name):
    if name.endswith('averagemuscle-averageweight'):
        return np.zeros_like(BASE)
    changes=np.loadtxt(DATA/f'targets/{name}.target.gz').reshape(-1,4)
    delta=np.zeros_like(BASE)
    delta[changes[:,0].astype(int)]=changes[:,1:4]
    return delta


def sculpt(actor):
    p=BASE.copy()
    sex=actor.sex
    origin=actor.skin.split('_')[1]
    # Interpolate age, musculature and build independently on the same topology.
    for age,a in [('young',1-actor.age),('old',actor.age)]:
        for ancestry in ('caucasian','asian','african'):
            p+=a*(.88 if origin==ancestry else .06)*target(f'macrodetails/{ancestry}-{sex}-{age}')
        extreme='maxweight' if actor.build>0 else 'minweight'
        for muscle,m in [('averagemuscle',1-actor.muscle),('maxmuscle',actor.muscle)]:
            for mass,w in [('averageweight',1-abs(actor.build)),(extreme,abs(actor.build))]:
                p+=a*m*w*target(f'macrodetails/universal-{sex}-{age}-{muscle}-{mass}')
    rng=np.random.default_rng(438+CAST.index(actor))
    p+=.36*target('head/head-'+actor.shape)
    for feature in ['nose-scale-depth','nose-width2','nose-point-width','mouth-scale-horiz',
                    'mouth-upperlip-volume','chin-width','chin-prominent','chin-height','head-scale-horiz']:
        amount=rng.uniform(-.25,.25)
        p+=abs(amount)*target(feature.split('-')[0]+'/'+feature+('-incr' if amount>0 else '-decr'))
    p+=rng.uniform(.09,.23)*target('mouth/mouth-angles-up')
    p+=.08*target(f'expression/units/{origin}/mouth-corner-puller')
    # Slightly different lid heights, creases and bag volumes on each side.
    for side in ('l','r'):
        p+=rng.uniform(.04,.16)*target(f'eyes/{side}-eye-eyefold-convex')
        p+=(.045+actor.age*.21)*target(f'eyes/{side}-eye-bag-incr')
        p+=rng.uniform(.012,.065)*target(f'eyes/{side}-eye-corner1-up')
    return p


def joints(points):
    def locate(entry):
        if 'cube_name' in entry:
            ids=list({i for face in GROUPS[entry['cube_name']] for i,_ in face})
        else:
            ids=entry['vertex_indices']
        return points[ids].mean(0)
    return np.array([[locate(b[k]) for k in ('head','tail')] for b in BONES.values()])


def conform(actor):
    canonical=sculpt(next(r for r in CAST if r.name==actor.frame))
    ref=joints(canonical)
    points=sculpt(actor)
    scale=(1.77 if actor.sex=='male' else 1.66)/np.ptp(canonical[:13380,1])
    # Transport each joint centre to the shared bind pose before fitting garments.
    # Moving the helper cages with the same weights keeps cuffs aligned.
    points+=SKIN@(ref[:,0]-joints(points)[:,0])
    offset=np.array([0,ref[0,0,1]-.16,0])
    return points,ref,scale,offset


def adjacency(faces,count):
    edges=np.array([(a,b) for face in faces for (a,_),(b,_) in zip(face,face[1:]+face[:1])])
    source,other=np.concatenate([edges,edges[:,::-1]]).T
    degree=np.bincount(source,minlength=count)
    def average(data):
        total=np.zeros_like(data)
        np.add.at(total,source,data[other])
        return np.divide(total,degree[:,None],out=data.copy(),where=degree[:,None]>0)
    return average,degree


def soften(pos,faces,weights,ref,scale,cloth=False):
    # Work on the actual mesh graph so the inner arm cannot borrow weights
    # from the ribs, or the inside of a trouser leg from the other leg.
    average,_=adjacency(faces,len(pos))
    mask=np.zeros(len(pos))
    for k,joint in enumerate(BONES):
        radius={'upperarm':11.,'lowerarm':7.5,'hand':4.7,'calf':8.,'thigh':10.}.get(joint[:-2])
        if radius:
            d=np.linalg.norm(pos-ref[k,0],axis=1)*scale*100.
            mask=np.maximum(mask,np.exp(-(d/radius)**4))
    w=weights.copy()
    for _ in range(3):
        w+=.51*mask[:,None]*(average(w)-w)
    if cloth:
        # Relax sharp changes of slope without collapsing hems or losing
        # material volume. The reverse pass compensates for shrinkage.
        for _ in range(3):
            pos+=.55*(average(pos)-pos)
            pos-=.49*(average(pos)-pos)
    return w


def proxy(key, points, delta,skin=SKIN):
    file=next((SYSTEM/key).glob('*.mhclo'))
    config, _, hidden=file.read_text().partition('delete_verts')
    axes=np.ones(3)
    mapping=[]
    for line in config.splitlines():
        p=line.split()
        if not p:
            continue
        if p[0]=='obj_file':
            path=file.parent/p[1]
        if p[0].endswith('_scale'):
            axis='xyz'.index(p[0][0])
            axes[axis]=abs(points[int(p[1]),axis]-points[int(p[2]),axis])/float(p[3])
        if p[0].isdigit():
            if len(p)==1:
                p=[p[0]]*3+[1,0,0,0,0,0]
            mapping.append(p)
    coords,uv,groups=geometry(path)
    assert len(coords)==len(mapping),key
    table=np.array(mapping,float)
    ids=table[:,:3].astype(int)
    weights=table[:,3:6]
    pos=np.einsum('ij,ijk->ik',weights,points[ids])+table[:,6:]*axes
    shifts=np.einsum('ij,kijl->kil',weights,delta[:,ids])
    influences=np.einsum('ij,ijk->ik',weights,skin[ids]).clip(0,1)
    deleted=set()
    for lo,hi in re.findall(r'(\d+)(?:\s*-\s*(\d+))?',hidden):
        deleted.update(range(int(lo),int(hi or lo)+1))
    faces=[f for group in groups.values() for f in group]
    if key.startswith('hair/'):
        # Some two-sided stock cards are stored twice with different
        # indices but identical geometry and texture coordinates. The
        # material is already two-sided. Do not subdivide a second copy.
        unique={}
        for face in faces:
            signature=tuple(sorted((tuple(coords[i]),tuple(uv[t])) for i,t in face))
            unique.setdefault(signature,face)
        if len(unique)!=len(faces):
            print('Removed coincident hair faces',key,len(faces)-len(unique),flush=True)
            faces=list(unique.values())
    return (pos,uv,faces,influences,shifts),deleted


def panels(faces):
    """Connected islands separate cuffs, trousers and socks independently of pose."""
    adjacent={}
    for face in faces:
        ids=[i for i,t in face]
        for i in ids:
            adjacent.setdefault(i,set()).update(ids)
    while adjacent:
        pending={next(iter(adjacent))}
        panel=set()
        while pending:
            vertex=pending.pop()
            panel.add(vertex)
            pending.update(adjacent.pop(vertex)-panel)
        yield list(panel)


def blender(x):
    return x[..., [0,2,1]]*[1,-1,1]


def armature(ref):
    arm=bpy.data.armatures.new('Island')
    obj=bpy.data.objects.new('Armature',arm)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.mode_set(mode='EDIT')
    for key,(a,b) in zip(BONES,ref):
        bone=arm.edit_bones.new(joint_name(key))
        bone.head=a
        bone.tail=b if key!='Root' else a+[0,0,.1]
    for key,entry in BONES.items():
        if entry['parent']:
            arm.edit_bones[joint_name(key)].parent=arm.edit_bones[joint_name(entry['parent'])]
    bpy.ops.object.mode_set(mode='OBJECT')
    return obj


def linear(code):
    return (np.frombuffer(bytes.fromhex(code),dtype=np.uint8)/255.)**2.2


def store_landmarks(actor,points,scale,offset):
    # Rest-space shader coordinates follow the same three facial planes
    # after fitting, independent of head size or the character's stance.
    x,y,z=((points-offset)*(scale*100.)).T
    brow=(y[6785]+y[6828])*.5
    info=dict(eye=[abs(x[6785]),z[6785],brow],
              face=[brow-y[297],brow-y[474],(y[6785]-y[6828])*.5])
    (WORK/(actor.name+'.json')).write_text(json.dumps(info,indent=2))


def drape(mesh,morphs,actor):
    """Displace the subdivided fabric in bind space. Carry the offset to
    each shape key so facial motion never changes the cut of a shirt."""
    indices=np.empty(len(mesh.loops),dtype=np.int32)
    mesh.loops.foreach_get('vertex_index',indices)
    uv=np.empty((len(indices),2),np.float32)
    mesh.uv_layers.active.data.foreach_get('uv',uv.ravel())
    alpha=np.empty((len(indices),4),np.float32)
    mesh.color_attributes['Dye'].data.foreach_get('color',alpha.ravel())
    slot=np.empty(len(mesh.polygons),np.int32)
    sizes=np.empty_like(slot)
    mesh.polygons.foreach_get('material_index',slot)
    mesh.polygons.foreach_get('loop_total',sizes)
    clothes=(np.repeat(slot,sizes)==1)&(np.maximum(uv[:,0],1.-uv[:,1])<.625)
    if not clothes.any():
        raise ValueError(f'No cloth vertices for {actor.name}')
    selected=np.zeros(len(mesh.vertices),bool)
    selected[indices[clothes]]=True
    top=np.zeros(len(mesh.vertices),bool)
    top[indices[clothes & (alpha[:,3]>.82)]]=True
    pos=np.empty((len(mesh.vertices),3),np.float32)
    normal=np.empty_like(pos)
    mesh.vertices.foreach_get('co',pos.ravel())
    mesh.vertices.foreach_get('normal',normal.ravel())
    x,z,y=(pos[selected]*[100.,-100.,100.]).T
    waist=97. if actor.sex=='male' else 87.6
    phase=CAST.index(actor)*.87
    h=y-waist
    radius=np.abs(x)
    # Diagonal compression fans from each side seam and below the ribcage.
    # Their span dies away before reaching the sleeves and collar.
    centre=np.exp(-((h-11.)/12.)**4)*np.clip((20.-radius)/5.,0.,1.)
    pinch=h+.019*x*x+1.23*np.sin(.29*x+.21*z+phase)+.61*np.cos(.18*z-.7*h)
    crest=.27*np.sin(1.43*pinch)+.095*np.sin(2.17*pinch-.21*x)
    side=np.exp(-((radius-14.)/2.63)**2-((h-22.)/12.)**2)
    cotton=centre*(.31+crest)+side*(.21+.18*np.sin(.86*h+z*.91+phase))
    # Stiffer, shorter creases on the front of the hip and back of the knee.
    hip=np.exp(-((h+8.)/6.7)**2)*np.clip(z*.21,0.,1.)
    knee=np.exp(-((h+waist*.51)/7.6)**2)
    denim=(.178+.15*np.sin(1.53*h+.81*radius+.38*z+phase))*(hip+.86*knee)
    shift=np.where(top[selected],cotton,denim)
    delta=normal[selected]*(shift[:,None]*.01)
    pos[selected]+=delta
    mesh.vertices.foreach_set('co',pos.ravel())
    for flat in morphs:
        flat.reshape(-1,3)[selected]+=delta
    mesh.update()


def build(actor):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    points,ref,scale,offset=conform(actor)
    skin_weights=soften(points,GROUPS["body"],SKIN,ref,scale)
    unit=f"expression/units/{actor.skin.split('_')[1]}/"
    def expression(name):
        return target(unit+name)
    smile=expression('mouth-corner-puller')
    cheek=expression('nose-left-elevation')+.92*expression('nose-right-elevation')
    brow=expression('eyebrows-left-up')+.85*expression('eyebrows-right-up')
    delta=np.array([expression('eye-left-closure')+expression('eye-right-closure'),
                    expression('mouth-open')*.42+expression('mouth-parling')*.24,
                    smile*.55+cheek*.17+expression('mouth-elevation')*.10,
                    brow*.43,expression('neck-platysma')*.36,
                    expression('mouth-pursing')*.45,
                    .54*(expression('eye-left-slit')+expression('eye-right-slit')),
                    .38*expression('eyebrows-left-down')+.47*expression('eyebrows-right-down'),
                    .64*expression('mouth-compression'),
                    .37*expression('mouth-part-later')+.17*expression('mouth-retraction'),
                    .30*cheek+.11*expression('nose-compression'),
                    np.zeros_like(points),np.zeros_like(points),
                    expression('eye-left-closure')-expression('eye-right-closure'),
                    .5*(expression('eyebrows-left-inner-up')+expression('eyebrows-right-inner-up')),
                    smile*.41*np.tanh(points[:,0:1]*8.),
                    .45*(expression('eye-left-opened-up')+expression('eye-right-opened-up')),
                    np.zeros_like(points),
                    .48*(expression('nose-left-dilatation')+expression('nose-right-dilatation')),
                    .4*(expression('eyebrows-left-extern-up')-expression('eyebrows-right-extern-up')),
                    .26*expression('mouth-eversion')+.1*expression('mouth-protusion'),
                    .4*expression('mouth-elevation')-.11*expression('mouth-open'),
                    .29*(expression('eye-left-slit')+expression('eye-right-slit'))+.26*cheek,
                    np.zeros_like(points),np.zeros_like(points),np.zeros_like(points),
                    .19*expression('mouth-depression')+.16*expression('mouth-depression-retraction')])
    assert len(delta)==len(FACE_SHAPES)
    # Thin cartilage and vermilion scatter more strongly. Pack the masks on
    # the skin cage so they follow the facial motion and survive atlas seams.
    eye=points[[i for f in GROUPS['joint-l-eye'] for i,t in f]].mean(0)
    portrait(actor,points,eye,scale,delta)
    store_landmarks(actor,points,scale,offset)
    x,y,z=((points-eye*[0,1,1])*scale*100.).T
    ears=np.clip((abs(x)-5.9)/1.8,0.,1.)*np.exp(-((y+1.)/3.8)**2-((z+8.)/4.5)**2)
    # The oral mark follows the moving vermilion border across every shape.
    mid=y[474]
    half_height=max(.51,(y[455]-y[496])*.5)
    mouth=np.exp(-((y-mid)/half_height)**4-(x/(2.41 if actor.sex=='male' else 2.26))**4)
    lips=np.clip(np.linalg.norm(expression('mouth-pursing'),axis=1)*9.,0.,1.)*np.sqrt(mouth)
    nose=np.clip(np.linalg.norm(expression('nose-left-dilatation')+expression('nose-right-dilatation'),axis=1)*24,0.,1.)
    folds=np.clip(np.linalg.norm(cheek,axis=1)*7,0.,1.)
    parts={}
    hidden=set()
    anatomy=dict(teeth='teeth/teeth_base',tongue='tongue/tongue01')
    for part,key in {**actor.parts(),**anatomy}.items():
        parts[part],remove=proxy(key,points,delta,skin_weights)
        if part in ('suit','shoes'):
            hidden.update(remove)
    cloth,uv,faces,weights,motion=parts['suit']
    parts['suit']=(cloth,uv,faces,soften(cloth,faces,weights,ref,scale,True),motion)
    # Cotton ease over the waist and lower ribs. Keep the arms, seams
    # and hem attachment stable while the torso twists in the clips.
    x,y,z=((cloth-ref[list(BONES).index('pelvis'),0])*scale*100.).T
    band=np.exp(-((y-12.)/9.3)**4)*np.clip((18.-abs(x))*.26,0.,1.)
    phase=.57*CAST.index(actor)
    fold=y+.018*x*x+.67*np.sin(x*.31+phase)+.61*np.cos(z*.32+phase)
    drift=.21*np.sin(1.47*fold)+.094*np.cos(2.46*fold+.21*x)
    cloth[:,2]+=band*np.tanh(z*.35)*(.26+drift)/(scale*100.)
    cloth[:,0]+=band*np.tanh(x*.23)*(.16+drift*.68)/(scale*100.)
    # The outer eye shell is transparent in the authoring package. Keep only
    # the iris and sclera, with a tighter specular lobe for the wet surface.
    _,uv,eyes,_,_=parts['eyes']
    eyes[:]=[f for f in eyes if not all(uv[t,0]>.87 and uv[t,1]<.13 for i,t in f)]
    # Small-angle rotation about each globe centre, including the iris and
    # sclera. Two signed morphs allow both eyes to fixate without moving lids.
    cornea(parts['eyes'],scale)
    globe=parts['eyes'][0]
    parts['eyes'][4][:]=0. # Lid contractions must not squash the eyeball.
    for ids in panels(eyes):
        pivot=(globe[ids].min(0)+globe[ids].max(0))*.5
        relative=globe[ids]-pivot
        for axis,key in (([0,1,0],'GazeX'),([-1,0,0],'GazeY')):
            parts['eyes'][4][FACE_SHAPES.index(key),ids]=np.cross(axis,relative)*.123
        parts['eyes'][4][FACE_SHAPES.index('Converge'),ids]=-np.sign(pivot[0])*np.cross([0,1,0],relative)*.075
    # Taper the sock inside the cuff instead of leaving two coincident layers.
    shoe,_,faces,_,_=parts['shoes']
    for panel in panels(faces):
        if len(panel)==144:
            xyz=shoe[panel]
            xyz[:,[0,2]]=xyz[:,[0,2]]*.78+xyz[:,[0,2]].mean(0)*.22
            if actor.suit!='casualsuit02':
                xyz[:,1]=xyz[:,1].min()+.70*(xyz[:,1]-xyz[:,1].min())
            shoe[panel]=xyz
    if actor.hair.startswith(('bob','braid')) or actor.hair=='short03':
        hair=parts['hair'][0]
        eye=points[[i for f in GROUPS['joint-l-eye'] for i,t in f]].mean(0)
        # Sweep the fringe towards the temple so it clears the eyes.
        a=np.clip((hair[:,2]-eye[2]+.38)/.43,0.,1.)
        b=np.clip((eye[1]+.45-hair[:,1])/.48,0.,1.)
        c=np.exp(-((hair[:,0]+.16)/.65)**2)
        shift,lift=(.25,.34) if actor.hair=='short03' else (.61,.22)
        if actor.hair.startswith('braid'):
            shift,lift=.34,.24
        hair[:,0]-=shift*a*b*c
        hair[:,1]+=lift*a*b*c
    # Let loose hair turn in at the jaw instead of ending in a rigid
    # triangular sheet. The temples remain attached to the scalp.
    if actor.hair.startswith(('bob','braid')):
        x,y,z=((hair-eye*[0,1,1])*scale*100.).T
        fringe=np.clip((1.3-y)/5.,0.,1.)*np.clip((abs(x)-5.25)*.41,0.,1.)
        hair[:,0]+=fringe*(.29*np.sin(.64*y+.38*z)-.22*np.sign(x)*np.clip(abs(x)-7.,0.,3.))/(scale*100.)
        hair[:,1]+=.21*fringe*np.cos(z*1.93+x*1.31)/(scale*100.)
    rng=np.random.default_rng(998+CAST.index(actor))
    fibres=dict(brows=brows(parts.pop('brows'),points,GROUPS['body'],delta,scale,rng),
                lashes=lashes(parts.pop('lashes'),scale,rng))
    fibres['locks'],fibres['wisps']=groom(actor,parts['hair'],eye,scale,CAST.index(actor),len(delta))
    # Keep one ring of skin underneath all hems.
    faces=[face for face in GROUPS['body'] if not all(i in hidden for i,t in face)]
    parts['skin']=(points,UV,faces,skin_weights,delta)
    # All shoes meet the same ground plane.
    parts['shoes'][0][:,1]+=offset[1]-parts['shoes'][0][:,1].min()
    rig=armature(blender((ref-offset)*scale))
    verts,polys,uvs,colors,slots,weights,shapes=[],[],[],[],[],[],[]
    for part,(pos,uv,faces,influences,changes) in parts.items():
        ids=sorted({i for face in faces for i,t in face})
        remap={i:j for j,i in enumerate(ids,len(verts))}
        verts.extend(blender((pos[ids]-offset)*scale))
        shifts=blender(changes[:,ids]*scale)
        if part not in ('skin','eyes','teeth','tongue'):
            shifts[:]=0.
        shapes.append(shifts)
        skin=influences[ids].copy()
        if part in ('eyes','hair','teeth','tongue'):
            skin[:]=0
            skin[:,list(BONES).index('head')]=1.
        weights.extend(skin)
        layers=dict(skin=0,hair=2)
        tint=np.ones((len(pos),3))
        category=np.full(len(pos),.22 if part=='eyes' else .78)
        if part=='skin':
            tint=np.stack([np.maximum.reduce([ears,lips,nose]),lips,folds],axis=1)
        if part=='hair':
            # Opacity falloff at open shell borders, stored separately from
            # the strand atlas. Keep narrow guide strips partially covered.
            from collections import Counter
            edges=Counter(tuple(sorted((a,b))) for face in faces
                          for (a,_),(b,_) in zip(face,face[1:]+face[:1]))
            for (a,b),count in edges.items():
                if count==1:
                    tint[[a,b],1]=.055
        if part=='suit':
            # Split at the waist by garment island to avoid bleeding dye at the belt.
            tint[:]=linear(actor.denim)
            category[:]=.74
            waist=ref[list(BONES).index('pelvis'),0,1]
            for panel in panels(faces):
                if pos[panel,1].mean()>waist+.55:
                    tint[panel]=linear(actor.shirt)
                    category[panel]=.98
            # Encode the distance from a real open hem in the alpha of the
            # garment, independent of UV islands and colour combinations.
            from collections import Counter
            edges=Counter(tuple(sorted((a,b))) for face in faces
                          for (a,_),(b,_) in zip(face,face[1:]+face[:1]))
            boundary=np.zeros((len(pos),1))
            for (a,b),count in edges.items():
                if count==1:
                    boundary[[a,b]]=1.
            mean,_=adjacency(faces,len(pos))
            category-=.124*np.maximum(boundary,.66*mean(boundary))[:,0]
        if part!='skin':
            x,y,size=TILES[part]
            uv=(uv*(size-8)+[x+4,2048-y-size+4])/2048
        for face in faces:
            polys.append([remap[i] for i,t in face])
            uvs.extend(uv[t] for i,t in face)
            colors.extend([*tint[i],category[i]] for i,t in face)
            slots.append(layers.get(part,1))
    mesh=bpy.data.meshes.new(actor.name)
    mesh.from_pydata(verts,[],polys)
    mesh.update()
    body=bpy.data.objects.new(actor.name,mesh)
    bpy.context.collection.objects.link(body)
    bpy.context.view_layer.objects.active=body
    for name in ['Skin','Cloth','Hair']:
        mesh.materials.append(bpy.data.materials.new(name))
    mesh.polygons.foreach_set('material_index',slots)
    mesh.polygons.foreach_set('use_smooth',[True]*len(polys))
    mesh.uv_layers.new().data.foreach_set('uv',np.asarray(uvs,np.float32).ravel())
    paint=mesh.color_attributes.new('Dye','BYTE_COLOR','CORNER')
    paint.data.foreach_set('color',np.asarray(colors,np.float32).ravel())
    w=np.array(weights)
    # Limit influences before subdivision and normalize again on the final cage.
    for col,name in enumerate(BONES):
        group=body.vertex_groups.new(name=joint_name(name))
        for i in np.flatnonzero(w[:,col]>.0001):
            group.add([int(i)],float(w[i,col]),'REPLACE')
    sub=body.modifiers.new('Tailoring','SUBSURF')
    sub.levels=1
    sub.uv_smooth='PRESERVE_BOUNDARIES'
    refine=None
    def surface(p):
        nonlocal refine
        mesh.vertices.foreach_set('co',np.asarray(p,np.float32).ravel())
        mesh.update()
        graph=bpy.context.evaluated_depsgraph_get()
        cage=bpy.data.meshes.new_from_object(body.evaluated_get(graph),preserve_all_data_layers=True,depsgraph=graph)
        # One more local subdivision on the face only. Select the same
        # edges on every shape key, including those near the neck boundary.
        bm=bmesh.new()
        bm.from_mesh(cage)
        bm.edges.ensure_lookup_table()
        if refine is None:
            cut=(eye[1]-offset[1])*scale-.117
            refine=[e.index for e in bm.edges if min(v.co.z for v in e.verts)>cut
                    and all(f.material_index==0 for f in e.link_faces)]
            assert len(refine)>1000
        bmesh.ops.subdivide_edges(bm,edges=[bm.edges[i] for i in refine],cuts=1,
                                  use_grid_fill=True,smooth=.32)
        bmesh.ops.triangulate(bm,faces=[f for f in bm.faces if len(f.verts)>4],ngon_method="EAR_CLIP")
        bm.to_mesh(cage)
        bm.free()
        cage.update()
        return cage
    result=surface(verts)
    morphs=[]
    for shape in np.concatenate(shapes,axis=1):
        variant=surface(verts+shape)
        coords=np.empty(len(result.vertices)*3,np.float32)
        variant.vertices.foreach_get('co',coords)
        morphs.append(coords)
        bpy.data.meshes.remove(variant)
    drape(result,morphs,actor)
    morphs=bind_fibres(result,morphs,fibres,list(BONES).index('head'),offset,scale,TILES,blender)
    body.modifiers.clear()
    body.data=result
    body.select_set(True)
    bpy.ops.object.vertex_group_limit_total(group_select_mode='ALL',limit=4)
    bpy.ops.object.vertex_group_normalize_all(lock_active=False)
    assert all(v.groups and abs(sum(g.weight for g in v.groups)-1)<.001 for v in result.vertices)
    body.shape_key_add(name='Basis')
    for name,coords in zip(FACE_SHAPES,morphs):
        key=body.shape_key_add(name=name,from_mix=False)
        key.data.foreach_set('co',coords)
        key.value=0.
    body.parent=rig
    body.modifiers.new('Skin','ARMATURE').object=rig
    export_rig([body],rig,WORK/f'{actor.name}.fbx')
    result.calc_loop_triangles()
    print('Island resident',actor.name,len(result.loop_triangles),'triangles',flush=True)


def face_landmarks():
    # The cast shares MPFB's body UV topology. Export a neutral centimetre
    # chart so the texture baker can evaluate anatomical masks across seams.
    p,_,scale,_=conform(CAST[0])
    eye=p[[i for f in GROUPS['joint-l-eye'] for i,t in f]].mean(0)
    pairs=sorted({(t,i) for face in GROUPS['body'] for i,t in face})
    tex,vertex=np.asarray(pairs).T
    xyz=(p[vertex]-eye*[0,1,1])*scale*100.
    np.savez(WORK/'face-landmarks.npz',uv=UV[tex]*[1,-1]+[0,1],xyz=xyz)


if __name__=='__main__':
    face_landmarks()
    selected=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else []
    if selected==['--landmarks']:
        sys.exit(0)
    for actor in CAST:
        if not selected or actor.name in selected:
            build(actor)
    parents={joint_name(k):joint_name(b['parent']) for k,b in BONES.items()}
    (WORK/'parents.json').write_text(json.dumps(parents))
