"""Generate skinned locks following the actual fitted hairstyle, in MPFB space."""
from math import cos, sin, pi
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree


def groom(actor, hair, eye, scale, seed, shapes):
    # Work in centimetres about an interior point of the cranium. Each ray
    # follows the outside of the fitted hair shell, never the facial surface.
    centre=eye*[0,1,1]+np.array([0.,.65,-7.3])/(scale*100.)
    surface=(hair[0]-centre)*(scale*100.)
    shell=BVHTree.FromPolygons(surface.tolist(),[[v for v,t in f] for f in hair[2]])
    draw=np.random.default_rng(seed+1417)
    vertices,coords,faces=[],[],[]
    guides=[]
    tied=actor.hair.startswith(('braid','ponytail'))
    bob=actor.hair.startswith('bob')
    crop=actor.hair=='short01'
    def contact(theta,phi):
        ray=Vector((sin(theta)*sin(phi),cos(theta),sin(theta)*cos(phi)))
        return shell.ray_cast(ray*30.,-ray,27.)[0]

    fringe=actor.hair in ('short02','short03')
    for k in range(2640):
        edge=k>=1780
        a=draw.uniform(-pi,pi) if k%3 else draw.uniform(-1.3,1.3)
        polar=draw.uniform(.10,1.87 if bob else 1.59)
        arc=draw.uniform(.26,.53) if crop else draw.uniform(.43,.88)
        curl=draw.uniform(-.085,.085)
        sweep= (-.28 if a<.26 else .22) if bob else (-.34 if not crop else -.08)
        if tied:
            polar,arc=polar+arc,-arc
            sweep=.24 if a>=0. else -.24
        fine=edge or k%5==0
        height=draw.uniform(.115,.36) if fine else draw.uniform(.038,.175)
        width=draw.uniform(.053,.136) if fine else draw.uniform(.128,.338)
        centres=[]
        if edge:
            # Follow the outer contour, then continue the last tangent for
            # a few millimetres. Stagger the tips all along the hairline.
            for i in range(48):
                t=i/47.
                p=contact(.36+1.94*t,a+.28*sweep*t)
                if p is None or (centres and (p-centres[-1]).length>1.42):
                    if len(centres)>4: break
                    centres.clear()
                    continue
                centres.append(p)
            centres=centres[-6:]
            if len(centres)<4: continue
            tip=centres[-1]
            d=(tip-centres[-3]).normalized()
            fan=tip.cross(d).normalized()*draw.uniform(-.32,.32)
            if fringe and abs(a)<1.17:
                # The narrow tufts cross the cut edge obliquely. Longer
                # tufts follow the parting, shorter ones bend back into it.
                rake=-.72+.35*sin(a*12.)+draw.uniform(-.24,.24)
                d=(d+Vector((rake,0.,-.19))).normalized()
                for j in range(len(centres)-1):
                    q=1.-j/(len(centres)-1)
                    centres[j]-=Vector((.46*rake*q,0.,0.))
            length=draw.uniform(.21,1.14) if not tied else draw.uniform(.18,.71)
            if fringe and abs(a)<1.17:
                length*=.78 if actor.hair=='short02' else 1.28
            for t in (.33,.66,1.):
                centres.append(tip+(d+fan*t)*length*t-tip.normalized()*(.19*t*t))
        else:
            for i in range(10):
                t=i/9.
                theta=polar+t*arc
                phi=a+(sweep*t+curl*sin(pi*t))*min(1.,abs(sin(theta))*1.6)
                p=contact(theta,phi)
                if p is None or (centres and (p-centres[-1]).length>1.72):
                    if len(centres)>1: break
                    centres.clear()
                    continue
                centres.append(p)
        if len(centres)<4: continue
        # Smooth the low-poly guide without pulling the ends away from it.
        centres=[centres[0]]+[(l+2*m+r)*.25 for l,m,r in zip(centres,centres[1:],centres[2:])]+[centres[-1]]
        # Resample the guide at a uniform interval for the outer fibres.
        line=np.array(centres)
        if edge or fine or k%2 or abs(a)<1.17:
            t=np.linspace(0,1,len(line))
            guides.append([np.interp(np.linspace(0,1,10),t,axis) for axis in line.T])
        row=len(vertices)
        # Each lock has a distinct texture lane, root colour and taper.
        lane=int(draw.integers(6,8) if fine else draw.integers(0,6))
        for i,p in enumerate(centres):
            t=i/(len(centres)-1)
            tangent=centres[min(i+1,len(centres)-1)]-centres[max(0,i-1)]
            lateral=p.cross(tangent).normalized()
            lift=height*sin(t*pi*.82)-.12*max(0.,1.-t*4.)
            mid=p+lift*p.normalized()
            for side in (-1,1):
                vertices.append(tuple(mid+lateral*(side*width*(1.-.91*t*t))))
                coords.append(((lane+.5+.475*side)/8.,1.-t))
            if i:
                j=row+i*2
                faces.append((j-2,j,j+1,j-1))
    if len(faces)<150:
        raise ValueError(f'Sparse hair surface for {actor.name}')
    count=len(vertices)
    locks=(centre+np.asarray(vertices)/(scale*100.), np.array(coords),faces,
           np.zeros((shapes,count,3),np.float32))
    fringe_guides=parting(actor,shell,draw)
    return locks,flyaways(np.array(guides).transpose(0,2,1),centre,scale,draw,shapes,bob or tied,fringe_guides)


def parting(actor,shell,rng):
    """Follow the lower lip of a swept fringe. Radial rays from inside
    the skull miss the overhang where the part folds back over itself."""
    styles={'braid01':(-6.8,3.37,2.42,1.16),'bob02':(-8.1,2.5,2.7,.98),
            'bob01':(-6.9,2.47,2.4,.78),'short02':(-5.,5.,1.47,1.15),
            'short03':(-5.4,4.,1.97,.94),'short04':(-5.,4.,.97,.81)}
    if actor.hair not in styles:
        return None
    left,right,sweep,drop=styles[actor.hair]
    samples=[]
    back=Vector((0.,0.,-1.))
    for x in np.linspace(left,right,130):
        for y in np.arange(.14,6.85,.065):
            pt=shell.ray_cast(Vector((x,y,22.)),back,15.2)[0]
            if pt is not None:
                samples.append(pt)
                break
    if len(samples)<80:
        raise ValueError(f'Incomplete fringe fit on {actor.name}')
    x,y,z=np.array(samples).T
    n=460
    end=rng.uniform(max(left,min(x)),min(right,max(x)),(n,1))
    t=np.linspace(0.,1.,10)
    s=t-.78
    # Dense, aligned locks and a sparse outer feather cut across the
    # boundary. Project the roots back onto the crown to prevent floating.
    amount=.78+.27*np.sin(1.34*end)+rng.uniform(-.17,.19,(n,1))
    xx=end-sweep*s*amount+.18*np.sin(s*3.4+end*1.6)
    wisps=.22*np.sin(2.87*end)+.112*np.sin(7.7*end)+rng.normal(0.,.16,(n,1))
    yy=np.interp(end,x,y)-drop*s*(2.15+amount)+.88*s*s+wisps*t*t
    zz=np.interp(end,x,z)+.16+.38*np.sin(t*np.pi)-.13*t
    for j in range(n):
        for k in range(8):
            # At the high side part of the braid the roots sit further
            # back than the fringe. Keep them under the crown even when
            # the short forehead ray would miss the sloping temple.
            inset=k<6
            p=shell.ray_cast(Vector((xx[j,k],yy[j,k],22.)),back,22. if inset else 15.4)[0]
            if inset and p is None:
                p=shell.find_nearest(Vector((xx[j,k],yy[j,k],7.3)))[0]
                xx[j,k],yy[j,k]=p.x,p.y
            if p is not None:
                zz[j,k]=p.z+.22*np.sin(t[k]*np.pi)-.11*(k==0)
                if inset:
                    zz[j,k]-=.49*max(0.,1.-k/4.)
    zz[:,-2:]=zz[:,7:8]-np.array([.025,.16])
    front=np.stack((xx,yy,zz),axis=-1)
    if actor.hair!='bob02':
        return front
    # The tucked front of the bob occludes both return surfaces from
    # radial sampling. Trace the folds down from the temples to the jaw.
    panels=[front]
    for sign in (-1,1):
        f=rng.uniform(0.,1.,(340,1))
        wave=(.28*np.sin(f*12.)+rng.uniform(-.19,.19,f.shape))*np.sin(pi*t*1.53+f*10.)
        arc=np.sin(pi*t)
        if sign<0:
            x=-6.12-3.10*f-.5*arc+1.23*t**3+wave
            y=1.94-f-t*(12.44-1.47*f)
            z=-2.69+4.71*f-.57*(1.-t)+.39*arc
        else:
            x=5.55+3.08*f+.58*arc-1.42*t**3+wave
            y=4.2-1.5*f-t*(14.54-1.71*f)
            z=.18-2.67*f*f-.93*(1.-t)**4+.36*arc
        y+=(rng.uniform(-.59,.49,f.shape)+.48*np.sin(f*27.))*t*t-.65
        z+=7.3+.28*np.sin(f*13.+t*4.)
        panels.append(np.stack((x,y,z),axis=-1))
    return np.concatenate(panels)


def flyaways(guides,centre,scale,rng,shapes,long,fringe):
    """Layer separate tapered fibres over the opaque mass and textured tufts."""
    def norm(v):
        return v/np.maximum(np.linalg.norm(v,axis=-1,keepdims=True),1.e-7)
    count=5700 if long else 4960
    chosen=guides[rng.integers(len(guides),size=count)]
    loose_count=count
    if fringe is not None:
        chosen=np.concatenate((chosen,np.repeat(fringe,5,axis=0)))
        count=len(chosen)
    n=chosen.shape[1]
    t=np.linspace(0.,1.,n)[None,:,None]
    normal=norm(chosen)
    side=norm(np.cross(normal,np.gradient(chosen,axis=1)))
    def rand(lo,hi):
        return rng.uniform(lo,hi,(count,1,1))
    # A few long, high loose hairs break up the silhouette. Anchor the
    # roots just under the cap, and curl the ends back into the cut.
    loose=rand(0,1)<.115
    lift=rand(.125,.41)+loose*rand(.12,.75)
    wave=rand(.08,.39)+loose*.33
    phase=rand(0.,2*pi)
    lateral=rand(-.34,.34)+wave*np.sin(phase+t*rand(3.35,7.85))
    bend=lift*np.sin(t*rand(1.63,3.54))-.13*np.exp(-t*18.)
    if fringe is not None:
        # Short fringe hairs must have much less lateral displacement than
        # the long outer fibres, or they cross each other in a lattice.
        fringe_slice=slice(loose_count,None)
        lateral[fringe_slice]=(.13*np.sin(phase+2.7*t)+rand(-.135,.135))[fringe_slice]
        bend[fringe_slice]*=.38
        lateral[:loose_count]*=.65
    curve=chosen+normal*bend+side*lateral
    tangent=norm(np.gradient(curve,axis=1))
    extra=rand(-.24,.56)
    if fringe is not None:
        extra[loose_count:]*=.52
    curve+=tangent*extra*t**3
    # Smooth any kink introduced by the low resolution of the fitted cap.
    for _ in range(2):
        curve[:,1:-1]=.25*curve[:,:-2]+.5*curve[:,1:-1]+.25*curve[:,2:]
    tangent=norm(np.gradient(curve,axis=1))
    side=norm(np.cross(normal,tangent))
    twist=rand(-.56,.56)+.24*np.sin(phase+t*4.)
    width=rand(.005,.012)*(1.-.92*t**2.5)
    across=(side*np.cos(twist)+np.cross(tangent,side)*np.sin(twist))*width
    pos=centre+np.stack([curve-across,curve+across],axis=2).reshape(-1,3)/(scale*100.)
    uv=np.empty((count,n,2,2))
    uv[:,:,:,0]=rand(.03,.97)+np.array([-.002,.002])
    uv[:,:,:,1]=1.-t
    j=np.arange(0,len(pos),2).reshape(count,n)[:,:-1].ravel()
    faces=np.stack([j,j+2,j+3,j+1],axis=1).tolist()
    return pos,uv.reshape(-1,2),faces,np.zeros((shapes,len(pos),3),np.float32)
