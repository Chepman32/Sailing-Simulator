"""Calibrated motion channels from the project's original CMU recordings.

Use the subject's own upper-body and weight-transfer timing. The island rig
owns bone lengths, elbow limits, contacts and the player-facing direction.
"""
from functools import lru_cache
import hashlib
import json
import os
from pathlib import Path

import numpy as np
from scipy.interpolate import CubicSpline
from scipy.ndimage import gaussian_filter1d

from island_cast import WORK
from prepare_meridian_motion import SOURCE, read_capture, apply, axial, unit

RATE=60
CACHE=Path(os.environ.get('MERIDIAN_BVH_CACHE',WORK.parent/'Verification/RealisticCrowd/bvh'))
SOURCES=json.loads((SOURCE/'takes.json').read_text())['sources']
INTERVALS={(a['action'],a['variant']):a for a in json.loads((SOURCE/'performances.json').read_text())}
# Indices in the pinned performance catalogue. In particular, use the actual
# storytelling and wave takes instead of the marching and handshake variants.
SELECTION={
    'Walk':(1,3,5,7,9,11,13,15,17,19,21,23,25,27,29,31),
    'Wait':(1,2,3,4,5,7,9,11,12,13,14,15,16,17,19,28),
    'Converse':(6,9,12,15,18,21,26,29),
    'Welcome':(1,2,3,4,5,6,9,10),
    'Workshop':(1,5,9,13,17,21,25,29),
    'Counter':(1,5,9,13,17,21,25,29),
    'Dance':(1,5,9,13,17,21,25,29)
}


def unwrap(y,x):
    return np.unwrap(np.arctan2(y,x))


def bend(a,b):
    return np.degrees(np.arccos(np.clip(np.sum(unit(a)*unit(b),axis=1),-1.,1.)))


def smooth_cap(x,limit):
    return limit*np.tanh(x/limit)


@lru_cache(maxsize=72)
def capture(action,index):
    spec=INTERVALS[action,SELECTION[action][index]]
    key=spec['take']
    path=CACHE/(key+'.bvh')
    data=path.read_bytes()
    if hashlib.sha1(f'blob {len(data)}\0'.encode()+data).hexdigest()!=SOURCES[key]['git_blob']:
        raise ValueError(f'CMU source differs from the project manifest: {path}')
    start,end=spec['start_s'],spec['end_s']
    ref,pos,rot,side,_,_=read_capture(path,RATE,(start,end))
    walk=action=='Walk'
    # Face down the route in the game. Remove path translation and the large
    # turns of travelling takes while preserving twist between shoulders/hips.
    heading=unwrap(side[:,1],side[:,0])
    turn=gaussian_filter1d(heading,RATE*.24)
    basis=axial(2,-turn)
    def segment(a,b):
        return apply(basis,pos[b]-pos[a])
    length=sum(np.linalg.norm(ref[a]-ref[b]) for a,b in
               [('LeftUpLeg','LeftLeg'),('LeftLeg','LeftFoot')])
    travel=pos['Hips']
    frames=len(travel)
    phase=np.linspace(0,1,frames)
    signals={}
    if walk:
        # Put both recorded contacts on the same phase grid for crossfading
        # walks from different performers. Preserve the swing between them.
        contact=spec['contacts'][1]/(end-start)
        remap=phase+(contact-.5)*np.sin(phase*np.pi)**2
    else:
        remap=phase
    def track(name,values,limit,centre=True,cut=1.6):
        x=gaussian_filter1d(values,cut,axis=0,mode='nearest')
        if centre:
            x=x-np.median(x,axis=0)
        x=smooth_cap(x,limit)
        # Match value and derivative at the loop boundary. Walk cycles
        # preserve the heel strike. Other takes have a longer settle.
        margin=.105 if walk else .16
        distance=np.minimum(phase,1.-phase)
        weight=np.clip(distance/margin,0.,1.)
        weight=weight**3*(10.-15.*weight+6.*weight*weight)
        x=weight*x+(1.-weight)*.5*(x[0]+x[-1])
        # Reject the short spikes produced by marker reconstruction,
        # especially when a subject turns in place. Keep the high-frequency
        # gesture in the wrist, progressively less toward the spine.
        axial=name in ('pelvis','tilt','chest','lean','roll','look','nod','sway','surge','rise')
        width=(.048 if walk else .079) if axial else (.047 if walk else .061)
        if action=='Wait':
            width=.103 if axial else .088
        x=gaussian_filter1d(x[:-1],width*RATE,mode='wrap')
        curve=CubicSpline(phase,np.r_[x,x[0]],bc_type='periodic')
        # Save only the clean channels, not a second copy of the raw BVH.
        signals[name]=curve(remap)
    pelvis=segment('RightUpLeg','LeftUpLeg')
    chest=segment('RightArm','LeftArm')
    up=segment('Hips','Neck1')
    forward=apply(basis@rot['Head'],np.array([0.,1.,0.]))
    track('pelvis',np.degrees(unwrap(pelvis[:,1],pelvis[:,0])),10. if walk else 16.)
    track('tilt',-np.degrees(np.arcsin(unit(pelvis)[:,2].clip(-1,1))),6.)
    track('chest',np.degrees(unwrap(chest[:,1],chest[:,0])),13. if walk else 26.)
    track('lean',-np.degrees(unwrap(up[:,1],up[:,2])),10.)
    track('roll',np.degrees(unwrap(up[:,0],up[:,2])),9.)
    track('look',np.degrees(unwrap(-forward[:,0],forward[:,1])),13. if walk else 29.)
    track('nod',np.degrees(np.arcsin(forward[:,2].clip(-1,1))),13.)
    # Hips in units of the actor's leg length; reject drift from walking or
    # dancing across the capture volume. Keep the actual rise over each foot.
    if walk:
        pathline=travel[0]+phase[:,None]*(travel[-1]-travel[0])
    else:
        pathline=gaussian_filter1d(travel,RATE*.68,axis=0,mode='nearest')
    hips=apply(basis,travel-pathline)*88./length
    track('sway',hips[:,0],3.7 if walk else 5.2)
    track('surge',hips[:,1],1.5 if walk else 3.2)
    track('rise',hips[:,2],2.65 if walk else 4.7)
    for prefix,sign in [('Left',1),('Right',-1)]:
        arm=segment(prefix+'Arm',prefix+'ForeArm')
        radius=segment(prefix+'ForeArm',prefix+'Hand')
        hand=segment(prefix+'Hand',prefix+'HandIndex1')
        upper=unit(arm)
        # Shoulder elevation and abduction are measured separately. The
        # reduction in projection near vertical avoids Euler flips overhead.
        lift=np.degrees(np.arctan2(upper[:,1],np.maximum(.12,-upper[:,2])))
        out=sign*np.degrees(np.arcsin(upper[:,0].clip(-1,1)))
        fore=unit(radius)
        track(prefix+'Lift',lift,64.,False)
        track(prefix+'Out',out,56.,False)
        track(prefix+'Bend',bend(arm,radius),146.,False)
        track(prefix+'Across',-np.degrees(np.arcsin(fore[:,0].clip(-1,1))),49.,False)
        track(prefix+'Wrist',bend(radius,hand),21.)
        track(prefix+'Reach',segment(prefix+'Arm',prefix+'Hand')[:,2]/length,1.,False)
        sole=pos[prefix+'ToeBase'][:,2]
        track(prefix+'Foot',(sole-np.percentile(sole,6))*88./length,14.,False)
        if action=='Dance':
            step=segment(prefix+'UpLeg',prefix+'Foot')*88./length
            track(prefix+'Step',step[:,1],26.)
            track(prefix+'Side',step[:,0],13.)
    signals['take']=key
    return signals


def sampled(action,index,t):
    # Evaluate at the destination cadence. Durations remain in seconds.
    source=capture(action,index)
    return {name:CubicSpline(np.linspace(0,1,len(v)),v,bc_type='periodic')(t)
            for name,v in source.items() if name!='take'}
