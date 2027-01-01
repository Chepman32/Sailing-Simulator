"""Retarget selected, verified CMU performances to the four Meridian skeletons.

Run with Python and NumPy: prepare_meridian_motion.py BVH_CACHE BAKE_DIRECTORY
Pass --fetch to populate the cache from the pinned, per-take source manifest.
The editor's SailingMotionBake commandlet turns the result into AnimSequences.
"""
from pathlib import Path
import argparse
import hashlib
import json
import math
import re
import struct
import urllib.request

import numpy as np

SOURCE = Path(__file__).resolve().parents[2] / 'assets/mega-island/animations/cmu'
FPS = 30
IDENTITY = np.eye(3)
# Source X points to anatomical left, Y up, Z forward. Our meshes face +Y in UE.
BASIS = IDENTITY[[0, 2, 1]]
BONE_MAP = {'hips':'Hips', 'spine':'LowerBack', 'spine1':'Spine', 'chest':'Spine1',
            'neck':'Neck1', 'head':'Head'}
for side, prefix in [('l', 'Left'), ('r', 'Right')]:
    for target, source in [('shoulder','Shoulder'), ('upperarm','Arm'), ('forearm','ForeArm'),
                           ('lowerarm','ForeArm'), ('hand','Hand'), ('thigh','UpLeg'), ('upperleg','UpLeg'),
                           ('calf','Leg'), ('lowerleg','Leg'), ('foot','Foot'), ('toe','ToeBase')]:
        BONE_MAP[target+'_'+side] = prefix+source


def unit(v):
    return v / np.maximum(1.e-9, np.linalg.norm(v, axis=-1, keepdims=True))


def apply(m, v):
    return (m @ v[..., None])[..., 0]


def axial(axis, a):
    a = np.asarray(a)
    c, s = np.cos(a), np.sin(a)
    m = np.broadcast_to(IDENTITY, a.shape+(3,3)).copy()
    x, y = (axis+1)%3, (axis+2)%3
    m[...,x,x], m[...,y,y] = c,c
    m[...,x,y], m[...,y,x] = -s,s
    return m


def align(a, b):
    a,b = unit(a),unit(b)
    v = np.cross(a,b)
    c = np.clip(a@b,-1.,1.)
    if c < -.99999:
        normal = unit(np.cross(a, IDENTITY[np.argmin(np.abs(a))]))
        return 2*np.outer(normal,normal)-IDENTITY
    x,y,z = v
    skew = np.array([[0,-z,y],[z,0,-x],[-y,x,0]])
    return IDENTITY+skew+(skew@skew)/(1.+c)


def qmatrix(q):
    q=unit(np.asarray(q))
    x,y,z,w=np.moveaxis(q,-1,0)
    return np.stack((1-2*(y*y+z*z),2*(x*y-w*z),2*(x*z+w*y),
                     2*(x*y+w*z),1-2*(x*x+z*z),2*(y*z-w*x),
                     2*(x*z-w*y),2*(y*z+w*x),1-2*(x*x+y*y)),axis=-1).reshape(q.shape[:-1]+(3,3))


def quaternion(matrices):
    # Select the best conditioned row for each rotation, including near half turns.
    m = matrices
    d = np.diagonal(m, axis1=-2, axis2=-1)
    w2 = 1.+d.sum(axis=-1)
    diag = np.concatenate([1.+2*d-d.sum(axis=-1,keepdims=True),w2[:,None]],axis=-1)
    x,y,z = m[:,2,1]-m[:,1,2],m[:,0,2]-m[:,2,0],m[:,1,0]-m[:,0,1]
    xy,xz,yz = m[:,1,0]+m[:,0,1],m[:,2,0]+m[:,0,2],m[:,2,1]+m[:,1,2]
    rows = np.stack([np.stack([diag[:,0],xy,xz,x],1),np.stack([xy,diag[:,1],yz,y],1),
                     np.stack([xz,yz,diag[:,2],z],1),np.stack([x,y,z,w2],1)],1)
    q = unit(rows[np.arange(len(m)),diag.argmax(axis=1)])
    q[1:] *= np.cumprod(np.where((q[1:]*q[:-1]).sum(axis=1)<0.,-1.,1.))[:,None]
    return q


def read_capture(path, fps=FPS, interval=None):
    header, motion = path.read_text().split('MOTION')
    names, parents, offsets, channels = [], {}, {}, {}
    stack = []
    for line in header.splitlines():
        parts = line.split()
        if not parts: continue
        if parts[0] in ('ROOT','JOINT','End'):
            name = parts[1] if parts[0]!='End' else stack[-1]+'_tip'
            parents[name] = stack[-1] if stack else None
            names.append(name)
            stack.append(name)
        elif parts[0] == 'OFFSET':
            offsets[stack[-1]] = np.array(parts[1:],float)
        elif parts[0] == 'CHANNELS':
            channels[stack[-1]] = parts[2:]
        elif parts[0] == '}':
            stack.pop()
    head = re.search(r'Frame Time:\s*([.\d]+)[^\S\n]*\n', motion)
    dt = float(head[1])
    width = sum(map(len,channels.values()))
    raw = np.fromstring(motion[head.end():],sep=' ').reshape(-1,width)
    # Frame zero is the BVH converter's inserted calibration pose.
    if interval is None:
        samples = np.rint(1+np.arange(0,(len(raw)-2)*dt,1/fps)/dt).astype(int)
    else:
        begin,end=interval
        samples=np.rint(np.linspace(begin,end,round((end-begin)*fps)+1)/dt).astype(int)
        if samples[0]<1 or samples[-1]>=len(raw):
            raise ValueError(f'Capture range outside {path}: {samples[0]}..{samples[-1]}')
    keys = raw[samples]
    span, rest, pos, rot = 0, {}, {}, {}
    for name in names:
        par = parents[name]
        rest[name] = (rest[par] if par else np.zeros(3))+BASIS@offsets[name]
        p = offsets[name].copy()
        angles = np.broadcast_to(IDENTITY,(len(keys),3,3))
        for ch in channels.get(name,[]):
            axis = 'XYZ'.index(ch[0])
            if ch.endswith('rotation'):
                angles = angles@axial(axis,np.radians(keys[:,span]))
            else:
                if p.ndim==1: p=np.tile(p,(len(keys),1))
                p[:,axis]+=keys[:,span]
            span+=1
        rot[name] = (rot[par] if par else IDENTITY) @ BASIS @ angles @ BASIS.T
        pos[name] = (pos[par] if par else 0.)+apply(rot[par] if par else IDENTITY,apply(BASIS,p))
    side = pos['LeftArm']-pos['RightArm'] + pos['LeftUpLeg']-pos['RightUpLeg']
    side[:,2] = 0.
    side = unit(side)
    front = np.column_stack((-side[:,1],side[:,0],np.zeros(len(side))))
    return rest,pos,rot,side,front,dt


def gait_windows(pos,front):
    feet = {k:np.sum((pos[k+'Foot']-pos['Hips'])*front,axis=-1) for k in ('Left','Right')}
    sig = np.convolve(np.pad(feet['Left'],2,mode='edge'),[1/9,2/9,3/9,2/9,1/9],mode='valid')
    peaks = [i for i in range(2,len(sig)-2) if sig[i]==max(sig[i-2:i+3])]
    results = []
    for a,b in zip(peaks,peaks[1:]):
        if not 21<=b-a<=52: continue
        right = a+int(feet['Right'][a:b].argmax())
        if not .28<(right-a)/(b-a)<.72: continue
        if np.ptp(sig[a:b])<3: continue
        error = sum(np.linalg.norm((pos[k][a]-pos['Hips'][a])-(pos[k][b]-pos['Hips'][b])) for k in ('LeftFoot','RightFoot','LeftHand','RightHand'))
        results.append((error,a,b,right))
    return sorted(results)


def choose_segments(group, motions, source_ids, count=32):
    choices=[]
    for key in source_ids:
        rest,pos,rot,side,front,dt=motions(key)
        n=len(side)
        if group=='Walk':
            leg=np.linalg.norm(rest['LeftLeg']-rest['LeftUpLeg'])+np.linalg.norm(rest['LeftFoot']-rest['LeftLeg'])
            candidates=[(a,b,[(0,False),(r-a,True)]) for _,a,b,r in gait_windows(pos,front)
                        if .68<np.linalg.norm(pos['Hips'][b,:2]-pos['Hips'][a,:2])*.83/leg*FPS/(b-a)<1.95]
        else:
            size={'Wait':145,'Converse':111,'Welcome':78,'Workshop':130,'Counter':101,'Dance':160}[group]
            size=min(size,n-5)
            if size<27: continue
            # Preserve separate phrases from long performances; additional variants never reuse frames.
            windows=[(int(s),int(s)+size,[]) for s in np.linspace(2,n-size-2,max(1,(n-3)//(size+5)))]
            if group=='Welcome':
                base=(pos['LeftHand']+pos['RightHand'])*.5-pos['Hips']
                windows.sort(key=lambda w:-np.linalg.norm(np.ptp(base[w[0]:w[1]],axis=0)))
            elif group=='Wait':
                windows.sort(key=lambda w:np.mean(np.linalg.norm(np.diff(pos['Hips'][w[0]:w[1]],axis=0),axis=1)))
            else:
                middle=(n-size)*.5
                windows.sort(key=lambda w:abs(w[0]-middle))
            candidates=windows
        if candidates:choices.append((key,candidates))
    output=[]
    for depth in range(max(len(c) for _,c in choices)):
        for key,candidates in choices:
            if depth<len(candidates):
                start,end,contacts=candidates[depth]
                if any(k==key and min(e,end)>max(s,start) for k,s,e,_ in output):continue
                output.append((key,start,end,contacts))
                if len(output)==count:return output
    raise ValueError(f'{group} only has {len(output)} distinct phrases')


class Rig:
    def __init__(self,bones):
        self.bones=bones
        self.names=list(bones)
        self.mapping={n:BONE_MAP[n.lower()] for n in bones if n.lower() in BONE_MAP}
        self.rest,self.restrot,self.scale={},{},{}
        self.child={}
        for n,(p,t,q,s) in bones.items():
            self.rest[n]=self.rest.get(p,0.)+self.scale.get(p,1.)*apply(self.restrot.get(p,IDENTITY),np.asarray(t))
            self.restrot[n]=self.restrot.get(p,IDENTITY)@qmatrix(q)
            self.scale[n]=self.scale.get(p,1.)*np.asarray(s).mean()
            if n in self.mapping and p in self.mapping and p not in self.child:self.child[p]=n
        self.by_source={s:n for n,s in self.mapping.items()}
        for sa,sb in [('Hips','LowerBack'),('Spine1','Neck1')]:
            self.child[self.by_source[sa]]=self.by_source[sb]

    def fit_locomotion(self, world, walk, role):
        """Constrain marker noise and retarget in each resident's anatomical frame.

        The mocap rest pose has horizontal shoulders and forward wrists. The
        residents include T poses, A poses and fitted scans. Transport the
        actual limb axes, without copying the capture rig's axial twist.
        Units are centimetres and radians, with component +Y facing forward.
        """
        def delta(name):
            return world[name] @ self.restrot[name].T

        def segment(name, child):
            return apply(delta(name), self.rest[child]-self.rest[name])

        def bounded(name, limits, neutral=(0,0,0)):
            # Relative intrinsic XYZ rotations with a soft limit at each end.
            d = delta(name)
            angles = np.stack((np.arctan2(d[:,2,1],d[:,2,2]),
                               np.arcsin(np.clip(-d[:,2,0],-1.,1.)),
                               np.arctan2(d[:,1,0],d[:,0,0])), axis=0)
            limit = np.radians(limits)[:,None]
            x,y,z = limit*np.tanh(angles/limit) + np.radians(neutral)[:,None]
            return axial(2,z) @ axial(1,y) @ axial(0,x)

        def aim(name, child, pitch, out):
            # Aim the bind segment down first, then recover the captured
            # forward swing. Flexion takes place in the plane of travel.
            down = align(self.rest[child]-self.rest[name],np.array([0.,0.,-1.]))
            return axial(1,-out) @ axial(0,pitch) @ down

        feet = {}
        for suffix in ('_L','_R'):
            feet[suffix] = segment('thigh'+suffix,'calf'+suffix)+segment('calf'+suffix,'foot'+suffix)
        stride = np.clip((feet['_L'][:,1]-feet['_R'][:,1])/61.,-1.,1.) if walk else 0.
        for n,limits in [('hips',(6,5,11)),('spine',(6,4,10)),('spine1',(6,4,10)),
                         ('chest',(6,4,11)),('neck',(6,4,12)),('head',(9,5,19))]:
            # Remove the fixed marker offset from the upper body while
            # retaining cadence, weight transfer and small changes of gaze.
            rot = bounded(n,limits)
            if n in ('chest','spine1'):
                rot = axial(2,-.038*stride) @ rot
            world[n] = rot @ self.restrot[n]

        for suffix,sign in [('_L',1),('_R',-1)]:
            thigh,shin,foot,toe = [name+suffix for name in ('thigh','calf','foot','toe')]
            shoulder,arm,fore,hand = [name+suffix for name in ('shoulder','upperarm','forearm','hand')]
            if walk:
                up,lo = segment(thigh,shin),segment(shin,foot)
                flex = np.arctan2(up[:,1],-up[:,2])
                bend = np.arctan2(lo[:,1],-lo[:,2])
                # Keep the swing ankle in its lane. Use the same lateral
                # angle for the femur and tibia so the knee follows the toe.
                separation = self.rest[thigh][0]*sign
                stance = 8.7 + 2.5*np.tanh((feet[suffix][:,0]*sign+3.)/8.)
                out = sign*(stance-separation)/np.maximum(50.,-up[:,2]-lo[:,2])
                world[thigh] = aim(thigh,shin,flex,out) @ self.restrot[thigh]
                world[shin] = aim(shin,foot,np.minimum(bend,flex-.035),out) @ self.restrot[shin]
                for n in (foot,toe):
                    world[n] = bounded(n,(65,7,10),(0,0,-sign*3.)) @ self.restrot[n]
            else:
                # The capture actor may lean on a rail or stand cross-legged.
                # Keep small weight shifts but settle onto two planted feet.
                up,lo = segment(thigh,shin),segment(shin,foot)
                out = sign*(10.-sign*self.rest[thigh][0])/np.maximum(50.,-up[:,2]-lo[:,2])
                shift = .075*np.tanh((up[:,1]+lo[:,1])/14.)
                bend = .055 + .035*np.tanh((up[:,1]-lo[:,1])/16.)
                world[thigh] = aim(thigh,shin,shift+bend,out) @ self.restrot[thigh]
                world[shin] = aim(shin,foot,shift-bend,out) @ self.restrot[shin]
                for n in (foot,toe):
                    world[n] = bounded(n,(4,4,8),(0,0,-sign*4.)) @ self.restrot[n]

            # Preserve the different captured swings. The hand on the same
            # side trails the forward foot, and the elbow never hyperextends.
            upper,lower = segment(arm,fore),segment(fore,hand)
            pitch = np.arctan2(upper[:,1],-upper[:,2])
            elbow = np.arctan2(lower[:,1],-lower[:,2])-pitch
            if walk:
                # A fitted coat can place the shoulder behind the hip.
                # Centre swing around its wearer rather than the marker origin.
                centre = -.10 + np.clip((self.rest['hips'][1]-self.rest[arm][1])*.012,-.08,.12)
                swing = centre+.137*np.tanh((pitch-pitch.mean())/.30)-.238*sign*stride
                flexion = .375+.105*np.tanh((elbow-.32)/.26)+.04*np.sin(swing)
            else:
                swing = -.10+.09*np.tanh((pitch+.10)/.25)
                flexion = .23+.065*np.tanh((elbow-.23)/.25)
            # Width of the coat and trousers varies between scans. Keep
            # the palms clear of the hip instead of drawing them through it.
            clearance = np.clip(23.-sign*self.rest[arm][0],3.7,9.5)
            spread = sign*(clearance/np.linalg.norm(self.rest[fore]-self.rest[arm])+
                           .028*np.tanh(upper[:,0]*sign/6.))
            clavicle = delta('chest')
            world[shoulder] = clavicle @ self.restrot[shoulder]
            world[arm] = aim(arm,fore,swing,spread) @ self.restrot[arm]
            reach = aim(fore,hand,swing+flexion,sign*.025)
            world[fore] = reach @ self.restrot[fore]
            # The cap scan was photographed with the wrists turned back.
            # Its fingertip axis is offset from the line of the forearm.
            rest_angle = .59 if role=='StreetScan' else -.16
            world[hand] = axial(0,rest_angle) @ reach @ self.restrot[hand]

    def retarget(self,capture,start,end,walk,contacts,travel_limit=29.,plant_soles=False,fit_body=None):
        ref,sp,sr,side,front,dt=capture
        sl=slice(start,end+1)
        frames=end+1-start
        lateral=unit(np.mean(side[start:min(end+1,start+12)],axis=0))
        yaw=axial(2,-math.atan2(lateral[1],lateral[0]))
        world,loc,positions = {},{},{}
        for n,(p,t,q,s) in self.bones.items():
            if n not in self.mapping:
                world[n]=world.get(p,IDENTITY)@qmatrix(q)
                continue
            src=self.mapping[n]
            resting=self.restrot[n]
            if n in self.child:
                child=self.child[n]
                a=self.rest[child]-self.rest[n]
                b=ref[self.mapping[child]]-ref[src]
            elif src.endswith('Foot'):
                a=np.array([0.,.86,-.42]); b=ref[src.replace('Foot','ToeBase')]-ref[src]
            elif src.endswith('Hand'):
                fore=self.by_source[src.replace('Hand','ForeArm')]
                finger=next((k for k,(parent,*_) in self.bones.items() if parent==n and 'middle' in k.lower()),None)
                a=(self.rest[finger]-self.rest[n]) if finger else self.rest[n]-self.rest[fore]
                b=ref[src.replace('Hand','HandIndex1')]-ref[src]
            else:
                a=b=np.array([0.,0.,1.])
            correction=align(a,b) if min(np.linalg.norm(a),np.linalg.norm(b))>.01 else IDENTITY
            world[n]=yaw@sr[src][sl]@correction@resting
        if fit_body:
            self.fit_locomotion(world,walk,fit_body)
        for n,(p,*_) in self.bones.items():
            if n not in self.mapping:continue
            local=np.swapaxes(world.get(p,IDENTITY),-2,-1)@world[n]
            loc[n]=quaternion(local)
        hips=self.by_source['Hips']
        # Keep the body's natural sway and vertical motion while path following owns translation.
        travel=apply(yaw,sp['Hips'][sl])
        xf=np.linspace(0.,1.,frames)[:,None]
        offset=travel-(travel[0]*(1.-xf)+travel[-1]*xf)
        source_leg=np.linalg.norm(ref['LeftLeg']-ref['LeftUpLeg'])+np.linalg.norm(ref['LeftFoot']-ref['LeftLeg'])
        factor=(np.linalg.norm(self.rest[self.by_source['LeftLeg']]-self.rest[self.by_source['LeftUpLeg']])+np.linalg.norm(self.rest[self.by_source['LeftFoot']]-self.rest[self.by_source['LeftLeg']]))/source_leg
        offset*=factor
        bound=16. if walk else travel_limit
        offset[:,:2]=np.clip(offset[:,:2],-bound,bound)
        if walk:
            # Match the two ends of the stride before calculating contact height.
            ramp=np.clip((xf-.72)/.28,0,1)
            ramp=ramp*ramp*(3-2*ramp)
            for bone,qs in loc.items():
                target=qs[0] if qs[-1]@qs[0]>0 else -qs[0]
                loc[bone]=unit(qs+ramp*(target-qs[-1]))
        if fit_body:
            # Smooth two frames either side of every key, including the loop
            # seam. Keep the final key identical to the first, with continuous
            # quaternion signs, without altering contact times or cycle length.
            for bone,qs in loc.items():
                samples=qs[:-1].copy()
                if not walk:
                    ramp=np.clip((xf[:-1]-.78)/.22,0.,1.)
                    samples+=ramp*ramp*(3.-2.*ramp)*(qs[0]-samples)
                filtered=unit(sum(np.roll(samples,i,axis=0)*w for i,w in enumerate((1,4,6,4,1),-2)))
                loc[bone]=np.vstack([filtered,filtered[0]])
        for n,(p,t,q,s) in self.bones.items():
            if plant_soles and (walk or fit_body) and n in loc:
                world[n]=world.get(p,IDENTITY)@qmatrix(loc[n])
            positions[n]=positions.get(p,0.)+self.scale.get(p,1.)*apply(world.get(p,IDENTITY),np.asarray(t))
        heels=[]
        source_heels=[]
        for leg in ('Left','Right'):
            foot=self.by_source[leg+'Foot']; base=self.rest[foot]
            toe=self.by_source.get(leg+'ToeBase')
            tip= self.rest[toe]-base if toe else np.array([0.,13.,-6.])
            if plant_soles:
                forward=unit(np.array([tip[0],tip[1],0.]))
                length=np.linalg.norm(tip[:2])
                # Test the heel and the forefoot at the sole plane, using their
                # independent rotations so support passes smoothly onto the toe.
                for joint,shift in ((foot,-np.clip(.35*length,3.5,6.5)),
                                    (toe or foot,np.clip(.37*length,3.,6.))):
                    rest=self.rest[joint]
                    pad=forward*shift-np.array([0.,0.,rest[2]])
                    point=positions[joint]+apply(world[joint]@self.restrot[joint].T,pad)
                    heels.append(point[:,2])
            else:
                sole=positions[foot]+apply(world[foot]@self.restrot[foot].T,tip)
                heels.extend([positions[foot][:,2]-base[2],sole[:,2]-(base+tip)[2]])
            source_heels.append(sp[leg+'ToeBase'][sl,2])
        ground=np.min(heels,axis=0)
        raw_height=np.min(source_heels,axis=0)
        lift=np.clip((raw_height-np.percentile(raw_height,8)) *factor,0.,22.)
        offset[:,2]=np.clip(-ground+(0. if plant_soles else lift),-48.,36.)
        if walk or fit_body:
            offset-=xf*(offset[-1]-offset[0])
        parent=self.bones[hips][0]
        trans=np.asarray(self.bones[hips][1])+apply(self.restrot.get(parent,IDENTITY).T,offset)/self.scale.get(parent,1.)
        meters=np.linalg.norm(travel[-1,:2]-travel[0,:2])*factor/100.
        return loc,trans,(meters*FPS/(frames-1) if walk else 0.)


def write_motion(destination, role, group, number, rig, loc, trans, speed, contacts, sample_rate=FPS):
    dest=destination/role/group/f'A_{group}_{number:02}.mtn'
    dest.parent.mkdir(parents=True,exist_ok=True)
    with dest.open('wb') as f:
        f.write(struct.pack('<4sHHHf',b'MTN1' if sample_rate==FPS else b'MTN2',len(trans),len(loc),len(contacts),speed))
        if sample_rate!=FPS:
            f.write(struct.pack('<H',sample_rate))
        for idx,right in contacts:
            f.write(struct.pack('<HB',idx,right))
        for n,qs in loc.items():
            has_trans=n==rig.by_source['Hips']
            name=n.encode('ascii')
            f.write(struct.pack('<BB',len(name),has_trans)+name)
            f.write(qs.astype('<f4').tobytes())
            if has_trans:
                f.write(trans.astype('<f4').tobytes())


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('cache',type=Path);p.add_argument('destination',type=Path)
    p.add_argument('--fetch',action='store_true')
    args=p.parse_args()
    manifest=json.loads((SOURCE/'takes.json').read_text())
    args.cache.mkdir(parents=True,exist_ok=True)
    for key,meta in manifest['sources'].items():
        file=args.cache/(key+'.bvh')
        if not file.exists() and args.fetch:
            file.write_bytes(urllib.request.urlopen(meta['url'],timeout=75).read())
        data=file.read_bytes()
        if hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()!=meta['git_blob']:
            raise ValueError('source integrity: '+key)
    from functools import lru_cache
    @lru_cache(maxsize=5)
    def motion(key):return read_capture(args.cache/(key+'.bvh'))
    rigs={k:Rig(v) for k,v in json.loads((SOURCE/'rigs.json').read_text()).items()}
    baked=[]
    for group,ids in manifest['groups'].items():
        portions=choose_segments(group,motion,ids)
        for number,(key,start,end,contacts) in enumerate(portions,1):
            take=motion(key)
            # Some "Story" and handshake recordings were acted while crossing the
            # studio. A player speaking to a stationary person must see planted feet.
            # Use a real standing weight shift under those upper-body performances.
            leg=np.linalg.norm(take[0]['LeftLeg']-take[0]['LeftUpLeg'])+np.linalg.norm(take[0]['LeftFoot']-take[0]['LeftLeg'])
            leg_shift=max(np.linalg.norm(np.ptp(take[1][f+'Foot'][start:end+1,:2],axis=0))*.83/leg for f in ('Left','Right'))
            support=None
            if group in ('Wait','Converse','Welcome','Counter') and leg_shift>.37:
                calm=('40_10','40_11','77_02','111_28','113_21','137_28','140_06','140_07')
                for off in range(len(calm)):
                    support_id=calm[(number+off)%len(calm)]
                    support_motion=motion(support_id)
                    possible=len(support_motion[3])-(end-start)-4
                    if possible<=0:continue
                    options=np.linspace(2,possible,min(12,possible)).astype(int)
                    j=min(options,key=lambda i:sum(np.linalg.norm(np.ptp(support_motion[1][side+'Foot'][i:i+end-start+1,:2],axis=0)) for side in ('Left','Right')))
                    support=(support_id,support_motion,int(j))
                    break
            speeds=[]
            for role,rig in rigs.items():
                loc,trans,speed=rig.retarget(take,start,end,group=='Walk',contacts,64. if group=='Dance' else 29.)
                if support:
                    _,calm,j=support
                    balance,trans,_=rig.retarget(calm,j,j+end-start,False,[])
                    for n,source in rig.mapping.items():
                        if source=='Hips' or any(b in source for b in ('Leg','Foot','Toe')):
                            loc[n]=balance[n]
                speeds.append(speed)
                write_motion(args.destination,role,group,number,rig,loc,trans,speed,contacts)
            baked.append(dict(action=group,variant=number,take=key,start_s=round(take[-1]+start/FPS,4),
                              end_s=round(take[-1]+end/FPS,4),speed_mps=round(float(np.mean(speeds)),3),
                              contacts=[round(i/FPS,4) for i,_ in contacts]))
            if support:
                baked[-1]['standing_support']={'take':support[0],'start_s':round(support[1][-1]+support[2]/FPS,4)}
        print(group,len(portions),'performances baked',flush=True)
    (args.destination/'performances.json').write_text(json.dumps(baked,indent=2))
if __name__=='__main__':main()
