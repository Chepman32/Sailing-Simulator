"""Bake cyclic, distance-calibrated animations on the imported resident skeletons (cm, +Y forward)."""
import json
import numpy as np
from scipy.interpolate import CubicHermiteSpline
from scipy.ndimage import gaussian_filter1d

from island_cast import TAKES, WORK
from prepare_meridian_motion import FPS, IDENTITY, Rig, align, apply, axial, quaternion, unit, write_motion

UP=np.array([0.,0.,1.])
FRONT=np.array([0.,1.,0.])
SIDES=(('_L',1),('_R',-1))


def rotate(axis,degrees):
    return axial(axis,np.deg2rad(degrees))


def ease(x):
    t=np.clip(x,0.,1.)
    return t*t*(3.-2.*t)


def frame(direction,hint):
    x=unit(direction)
    z=unit(np.cross(x,hint))
    return np.stack((x,np.cross(z,x),z),axis=-1)


def gait(t,side,ankle,ball,stride,width):
    # The anchor moves backward exactly one stride per cycle. Rotate around the
    # heel during loading, then the metatarsal joint during push-off.
    u=(t+(0 if side==1 else .5))%1.
    yaw=rotate(2,-side*4.)
    height=ankle[2]
    reach=ball[1]-ankle[1]
    foot=CubicHermiteSpline([0,.09,.38,.50,.61,.67,.81,.94,1.],
                            [14,0,0,-13,-44,-49,-9,17,14],[-120,0,0,-268,-227,72,270,0,-120])(u)
    toe=foot*(1.-ease((u-.35)/.09)*(1.-ease((u-.57)/.16)))
    pitch=rotate(0,foot)
    hinge=np.stack([u*0,np.where(u<.25,-5.,reach),u*0-height],axis=1)
    roll=hinge-apply(pitch,hinge)
    position=np.stack([side*(width+0*u),stride*(.243-u),height+0*u],axis=1)+apply(yaw,roll)
    # Continuous toe-off, knee recovery and late-swing deceleration. Match
    # the position and velocity of the next heel strike across the seam.
    swing=u>.585
    if swing.any():
        start=.585
        def anchor(angle,pivot,phase):
            h=np.array([0.,pivot,-height])
            return np.array([side*width,stride*(.243-phase),height])+yaw@(h-rotate(0,angle)@h)
        angle=CubicHermiteSpline([.50,.61],[-13,-44],[-268,-227])
        a=anchor(angle(start),reach,start)
        va=(anchor(angle(start+.0001),reach,start+.0001)-a)*10000.
        b=anchor(14,-5.,0.)
        vb=(anchor(14-.012,-5.,.0001)-b)*10000.
        transfer=CubicHermiteSpline([start,.695,.835,.96,1.],
            [a,[side*(width+1.6),-.21*stride,height+13.8],
             [side*(width+1.1),.101*stride,height+5.5],[b[0],b[1]+2.0,b[2]+2.1],b],
            [va,[side*17,1.37*stride,0],[-side*18,2.13*stride,-52],[0,32,-66],vb])
        position[swing]=transfer(u[swing])
    # Filter the release across the cycle boundary, without disturbing the
    # constant-speed contact interval or shifting the heel-strike marker.
    smooth=gaussian_filter1d(position[:-1],1.06,axis=0,mode='wrap')
    weight=(ease((u-.44)/.11)*ease((1.-u)/.06))[:,None]
    position+=weight*(np.vstack([smooth,smooth[0]])-position)
    return position,yaw@pitch,yaw@rotate(0,toe)


def solve_leg(r,delta,base,suffix,side,goal):
    thigh,shin,foot=[n+suffix for n in ('thigh','calf','foot')]
    a,b=r[shin]-r[thigh],r[foot]-r[shin]
    ray=goal-base
    d=np.linalg.norm(ray,axis=1,keepdims=True)
    along=(a@a-b@b+d*d)/(2.*d)
    pole=FRONT+np.array([.055*side,0.,0.])
    bend=unit(pole-unit(ray)*(unit(ray)@pole)[:,None])
    upper=unit(ray)*along+bend*np.sqrt(np.maximum(0.,a@a-along**2))
    lower=ray-upper
    delta[thigh]=frame(upper,pole)@frame(a,FRONT).T
    delta[shin]=frame(lower,pole)@frame(b,FRONT).T
    assert np.max(abs(np.linalg.norm(lower,axis=1)-np.linalg.norm(b)))<.001


def arm(r,delta,suffix,side,phase,beat,action,style):
    upper,fore,hand=[n+suffix for n in ('upperarm','forearm','hand')]
    delta['shoulder'+suffix]=delta['chest']
    repose=-7.+style*1.6
    sway=np.sin(phase+.3*side+style)
    flex=15.+1.7*sway
    lift=repose+1.4*sway
    out=np.full_like(phase,np.degrees(np.arcsin((23.8-abs(r[upper][0]))/np.linalg.norm(r[upper]-r[fore]))))
    turn=0.*phase
    wrist=-6.+1.3*sway
    curl=1.+.04*sway
    roll=-side*11.+0.*phase
    spread=.70+0.*phase
    if action=='Walk':
        swing=-side*np.cos(phase-.24)
        lift=repose+(14.2+style*2.7)*swing
        flex=19.+5.7*swing+1.4*side*np.sin(phase)
        out+=1.3*np.sin(phase*2.-.6)
        wrist-=side*2.7*np.sin(phase-.5)
    elif action=='Welcome' and side<0:
        lift+=43*beat
        out+=24*beat
        flex+=96*beat
        turn=beat*(5.+13.*np.sin(phase*3.+style))
        wrist+=beat*16.
        curl-=.88*beat
        roll-=65.*beat
        spread-=.52*beat
    elif action in ('Converse','Counter'):
        # Offer the open palm, letting the other hand rest. Vary handedness
        # and accent placement independently of the duration of a take.
        lead=side==(1 if style<-.45 else -1)
        if lead:
            accent=np.sin(phase*2.+style*1.7)
            offer=beat*(.84+.16*accent)
            lift+=((32 if action=='Counter' else 21)+5.*style)*offer
            flex+=(66.+8.*sway)*offer
            turn=side*(6.+10.*sway)*offer
            wrist-=7.*offer
            curl-=.79*offer
            roll-=side*(55.+11.*accent)*offer
        else:
            lift+=5.*beat
            flex+=9.*beat
    elif action=='Workshop':
        # Brace with one hand and turn the working wrist. Offset the two
        # elbows in height and reach to keep the fingertips from crossing.
        working=side==(1 if style<0. else -1)
        pulse=np.sin(phase*3.+style)
        lift+=(33.+6.*pulse if working else 20.)*beat
        flex+=(52.-9.*pulse if working else 53.)*beat
        turn=side*(12.+3.*sway)*beat
        wrist-=5.*beat
        curl+=beat*(.37+.24*pulse if working else -.24)
        roll+=side*(39.+26.*pulse if working else -34.)*beat
    elif action=='Dance':
        lift+=21+17*side*sway
        flex+=37+21*np.sin(phase*2+style+side*.8)
        out+=11+8*np.cos(phase*2+side)
        turn=side*(9.*sway-5.)
        curl+=.44+.19*sway
    # Resolve bone axes in the bind pose rather than imposing a T-pose on
    # bent elbows. Carry palm roll from the index-to-pinky line.
    down=rotate(1,-side*out)@rotate(0,lift)
    delta[upper]=down@align(r[fore]-r[upper],-UP)
    reach=rotate(2,turn)@rotate(1,side*1.6)@rotate(0,lift+flex)
    delta[fore]=reach@align(r[hand]-r[fore],-UP)
    palm=r['middle_01'+suffix]-r[hand]
    cross=r['index_01'+suffix]-r['pinky_01'+suffix]
    bind=frame(palm,cross)
    natural=frame(-UP,FRONT)
    palm_pose=reach@rotate(0,wrist)@rotate(2,roll)@natural
    delta[hand]=palm_pose@bind.T
    delta['thumb_01'+suffix]=delta[hand]@bind@rotate(2,-13.*spread)@bind.T
    for i,finger in enumerate(('index','middle','ring','pinky')):
        # Reduce the fan of the open bind hand about each individual knuckle.
        axis=bind.T@(r[finger+'_02'+suffix]-r[finger+'_01'+suffix])
        gather=rotate(2,-np.degrees(np.arctan2(axis[1],axis[0]))*spread)
        for j,degrees in enumerate((7,16,8),1):
            name=f'{finger}_0{j}{suffix}'
            # Local flexion about the knuckle line, accumulated down the digit.
            parent=hand if j==1 else f'{finger}_0{j-1}{suffix}'
            angle=side*(degrees+1.3*i)*curl
            delta[name]=delta[parent]@bind@(gather if j==1 else IDENTITY)@rotate(1,angle)@bind.T


def performance(rig,action,take):
    r=rig.rest
    walking=action=='Walk'
    style=np.sin(take*2.4+.3)
    steps=32+(take%3-1)*2 if walking else (150+6*(take%5) if action=='Wait' else 90+6*(take%4))
    t=np.linspace(0,1,steps+1)
    phase=2.*np.pi*t
    beat=ease((t-.05)/.25)*ease((.97-t)/.26)
    rhythm=np.sin(phase+style)
    stride=(r['thigh_L'][2]-r['foot_L'][2])*(1.49+.067*style)
    body=r['hips']+np.zeros((steps+1,3))
    if walking:
        body[:,0]+=(2.65+.25*style)*np.sin(phase+.08)
        body[:,1]+=.52*np.sin(phase*2.-.4)
        body[:,2]-=3.45+2.10*np.cos(phase*2.-.53)
        yaw=(4.9+.9*style)*np.cos(phase)
        tilt=2.15*np.sin(phase-.65)
        lean=-2.2+.65*np.sin(phase*2.)
        look=(1.8+style)*rhythm
    else:
        body[:,0]+=2.7*rhythm+.6*style
        body[:,1]+=.6*np.sin(phase*2)
        body[:,2]-=1.05+.2*np.sin(phase*2)
        yaw=2.6*rhythm
        tilt=.96*rhythm
        lean=-.9+.68*np.sin(phase*2-.25)
        look=(5.+3.*style)*rhythm+2.*np.sin(phase*2+.6)
        if action in ('Workshop','Counter'):
            lean-=beat*((10. if action=='Workshop' else 4.)+2.*style)
            look+=beat*5.*style
        if action=='Dance':
            body[:,0]+=5.*rhythm
            body[:,2]-=3.4+3.1*np.cos(phase*4.)
            yaw+=10*rhythm
            tilt+=4*np.cos(phase*2.)
    delta=dict(hips=rotate(2,yaw)@rotate(1,tilt),spine=rotate(2,.42*yaw)@rotate(0,.35*lean),
               spine1=rotate(2,-.26*yaw)@rotate(0,.65*lean),
               chest=rotate(2,-.89*yaw)@rotate(1,-.48*tilt)@rotate(0,lean),
               neck=rotate(2,.38*look)@rotate(0,lean*.41),
               head=rotate(2,look)@rotate(1,.42*tilt)@rotate(0,lean*.25+1.07*np.sin(phase*2.+style)))
    if action=='Workshop':
        delta['head']=delta['head']@rotate(0,-14.*beat)
    legs=[]
    for suffix,side in SIDES:
        ankle,ball,hip,shin=[n+suffix for n in ('foot','toe','thigh','calf')]
        if walking:
            goal,delta[ankle],delta[ball]=gait(t,side,r[ankle],r[ball],stride,6.6+.5*style)
        else:
            width=18. if action=='Dance' else 12.5
            goal=np.tile([side*width,r[hip][1]+side*3.1,r[ankle][2]],(steps+1,1))
            delta[ankle]=delta[ball]=rotate(2,-side*7.+t*0)
        offset=apply(delta['hips'],r[hip]-r['hips'])
        legs.append((offset,suffix,side,goal))
        reach=np.linalg.norm(r[shin]-r[hip])+np.linalg.norm(r[ankle]-r[shin])-.19
        horizontal=goal[:,:2]-body[:,:2]-offset[:,:2]
        limit=goal[:,2]-offset[:,2]+np.sqrt(reach**2-(horizontal**2).sum(1))
        # Smooth minimum keeps the knees soft even at maximum extension.
        body[:,2]=limit-.36*np.logaddexp(0.,(limit-body[:,2])/.36)
        arm(r,delta,suffix,side,phase,beat,action,style)
    for offset,suffix,side,goal in legs:
        solve_leg(r,delta,body+offset,suffix,side,goal)
    poses={}
    for bone,(parent,*_) in rig.bones.items():
        if bone not in delta:
            continue
        parent_pose=delta.get(parent,IDENTITY)@rig.restrot[parent]
        local=np.swapaxes(parent_pose,-1,-2)@delta[bone]@rig.restrot[bone]
        poses[bone]=quaternion(local)
        assert np.allclose(poses[bone][0],poses[bone][-1],atol=1.e-6),bone
    parent,rest,*_=rig.bones['hips']
    translation=rest+apply(rig.restrot[parent].T,body-r['hips'])/rig.scale[parent]
    contacts=[(0,False),(steps//2,True)] if walking else []
    speed=stride*.01*FPS/steps if walking else 0.
    return poses,translation,speed,contacts


if __name__=='__main__':
    for name,bones in json.loads((WORK/'rigs.json').read_text()).items():
        rig=Rig(bones)
        for family,count in TAKES.items():
            for take in range(count):
                write_motion(WORK/'motion',name,family,take+1,rig,*performance(rig,family,take))
            print(name,family,count)
