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
    tied=actor.hair.startswith(('braid','ponytail'))
    bob=actor.hair.startswith('bob')
    crop=actor.hair=='short01'
    for k in range(940):
        # Denser sections at the fringe, and a smaller group of flyaways.
        a=draw.uniform(-pi,pi) if k%3 else draw.uniform(-1.3,1.3)
        polar=draw.uniform(.10,1.87 if bob else 1.59)
        arc=draw.uniform(.26,.53) if crop else draw.uniform(.43,.88)
        curl=draw.uniform(-.11,.11)
        sweep= (-.28 if a<.26 else .22) if bob else (-.34 if not crop else -.08)
        if tied:
            polar,arc=polar+arc,-arc
            sweep=.24 if a>=0. else -.24
        fine=k%6==0
        height=draw.uniform(.16,.42) if fine else draw.uniform(.055,.185)
        width=draw.uniform(.14,.28) if fine else draw.uniform(.28,.65)
        centres=[]
        for i in range(7):
            t=i/6.
            theta=polar+t*arc
            phi=a+(sweep*t+curl*sin(pi*t))*min(1.,abs(sin(theta))*1.6)
            ray=Vector((sin(theta)*sin(phi),cos(theta),sin(theta)*cos(phi)))
            p,_,_,_=shell.ray_cast(ray*30.,-ray,27.)
            if p is None or (centres and (p-centres[-1]).length>2.65):
                if len(centres)>1: break
                centres.clear()
                continue
            centres.append(p)
        if len(centres)<4: continue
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
                vertices.append(tuple(mid+lateral*(side*width*(1.-.52*t))))
                coords.append(((lane+.5+.475*side)/8.,1.-t))
            if i:
                j=row+i*2
                faces.append([(n,n) for n in (j-2,j-1,j+1,j)])
    if len(faces)<150:
        raise ValueError(f'Sparse hair surface for {actor.name}')
    count=len(vertices)
    return (centre+np.asarray(vertices)/(scale*100.), np.array(coords),faces,
            np.zeros((count,hair[3].shape[1])),np.zeros((shapes,count,3)))
