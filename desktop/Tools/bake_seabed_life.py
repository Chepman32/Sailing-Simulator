"""Bake low tropical algae, a limestone reef head and a long-spined urchin."""

import math
from pathlib import Path
import random
import sys

from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_geometry import Mesh, TAU, clear_scene, export


def rings(mesh, levels, slot=0):
    for lower, upper in zip(levels, levels[1:]):
        for i in range(len(lower)):
            j = (i+1) % len(lower)
            mesh.face((lower[i], lower[j], upper[j], upper[i]), slot)
    mesh.face(levels[-1], slot)


def fronds(rng):
    mesh = Mesh()
    # A patch of fan-shaped, forked blades with folded midribs. Current bends
    # the tips using the same vertex weighting as the native seagrass.
    for tuft in range(8):
        root = Vector((rng.uniform(-.48,.48),rng.uniform(-.43,.43),-.035))
        for blade in range(6):
            az = blade*2.4+tuft*.81+rng.uniform(-.3,.3)
            axis = Vector((math.cos(az),math.sin(az),0.))
            side = Vector((-axis.y,axis.x,0.))
            height, width = rng.uniform(.22,.61), rng.uniform(.055,.10)
            tone = rng.uniform(.32,.92)
            for fork in (-1,1):
                previous = None
                for row in range(8):
                    t = row/7
                    tip = max(0.,(t-.51)/.49)
                    mid = root+axis*(height*(.07*t+.54*t*t))+Vector((0.,0.,height*(1.18*t-.25*t*t)))
                    across = width*(.12+.88*math.sin(2.04*t))*fork
                    inner = tip*tip*.75
                    outer = 1.-.43*tip**3
                    strip = []
                    for j in range(3):
                        u = inner+(outer-inner)*j*.5
                        p = mid+side*(across*u)+axis*(.026*math.sin(9*t+az)*t-.035*u*u*t)
                        strip.append(mesh.vertex(p,(.5+.5*u*fork,t),(tone,t,.85,t)))
                    if previous:
                        for j in (0,1):
                            face = (previous[j],previous[j+1],strip[j+1],strip[j])
                            mesh.face(face if fork>0 else face[::-1])
                    previous = strip
    return mesh.create("SeaFronds",["SeaGrass"])


def reef_head(rng):
    mesh = Mesh()
    # The mound is buried below its lowest rim. Mounded corals, plates and
    # open sponge tubes sit on this same crown in every scaled instance.
    def bump(a):
        return 1.+.12*math.sin(3*a+.4)+.08*math.cos(5*a)+.05*math.sin(9*a)

    def crust(center, radius, height, color, plate=False):
        levels = []
        profile = ((1.,-.15),(.96,.09),(.83,.46),(.60,.78),(.26,.96),(.04,1.))
        if plate:
            profile = ((.10,-.24),(.43,.12),(1.,.57),(.97,.76),(.70,.69),(.28,.80),(.04,.86))
        for r,z in profile:
            ring = []
            for i in range(32):
                a=TAU*i/32.
                edge=bump(a+center.x)
                x,y=radius*r*edge*math.cos(a),radius*r*.83*edge*math.sin(a)
                lift=height*(z+.075*r*math.sin(6.*a+center.y)+.064*math.sin(x*15.+y*8.))
                c=tuple(k*(.85+.12*z+.07*math.sin(7.*a+11.*r)) for k in color)
                ring.append(mesh.vertex(center+Vector((x,y,lift)),(x*.85,y*.85),(*c,1.)))
            levels.append(ring)
        rings(mesh,levels)

    crust(Vector((0.,0.,-.09)),1.06,.72,(.22,.215,.14))
    for i in range(7):
        a=i*2.4
        r=rng.uniform(.42,.70)
        c=Vector((r*math.cos(a),r*.75*math.sin(a),rng.uniform(.24,.41)))
        if i%2:
            crust(c,rng.uniform(.25,.39),.32,(.32,.19,.103))
        else:
            for j in range(3):
                crust(c+Vector((.035*j,-.025*j,.105*j)),.34-.05*j,.14,(.265,.14,.102),True)
    for i in range(8):
        a=i*2.4
        base=Vector((.26*math.cos(a),.22*math.sin(a),.50))
        h,rad=rng.uniform(.23,.53),rng.uniform(.054,.092)
        levels=[]
        # Fold the lip inward to a dark, recessed cavity.
        for z,r,color in ((0.,.66,(.18,.09,.043)),(.63,.86,(.39,.21,.076)),
                          (1.,1.,(.47,.32,.14)),(.98,.70,(.30,.15,.056)),(.49,.48,(.065,.041,.023))):
            ring=[]
            for j in range(12):
                v=TAU*j/12.
                p=base+Vector((rad*r*math.cos(v)+.10*z*z*math.cos(a),
                               rad*r*math.sin(v)+.10*z*z*math.sin(a),h*z))
                ring.append(mesh.vertex(p,(j/12.,z),(*color,1.)))
            levels.append(ring)
        rings(mesh,levels)
    return mesh.create("ReefHead",["BenthicLife"])


def urchin(rng):
    mesh=Mesh()
    body=(.055,.028,.050,1.)
    levels=[]
    for z,r in ((-.008,.047),(.018,.067),(.045,.057),(.062,.033),(.069,.006)):
        levels.append([mesh.vertex((r*math.cos(a),r*math.sin(a),z),color=body)
                       for a in (TAU*i/20. for i in range(20))])
    rings(mesh,levels)
    for i in range(118):
        a=i*2.39996+rng.uniform(-.06,.06)
        z=(i+.5)/118.
        d=math.sqrt(1.-z*z)
        axis=Vector((d*math.cos(a),d*math.sin(a),z))
        root=axis*.052+Vector((0.,0.,.010))
        tip=root+axis*rng.uniform(.058,.127)
        side=Vector((-math.sin(a),math.cos(a),0.))
        other=axis.cross(side)
        rim=[]
        for j in range(5):
            v=TAU*j/5.
            rim.append(mesh.vertex(root+.0034*(side*math.cos(v)+other*math.sin(v)),color=body))
        point=mesh.vertex(tip,color=(.125,.082,.103,1.))
        for j in range(5):
            mesh.face((rim[j],rim[(j+1)%5],point))
    return mesh.create("RockUrchin",["BenthicLife"])


if __name__=="__main__":
    for make in (fronds,reef_head,urchin):
        clear_scene()
        obj=make(random.Random(781202))
        export(obj.name,[obj])
