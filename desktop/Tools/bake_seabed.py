"""Bake the offshore tiles, cave and adjoining Coral Pass shelves in Blender."""

import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_geometry import Mesh, OUT, cay_mesh, clear_scene, export, reef_shelf, volcano
from coastal_layout import CAYS, terrain_noise
from seabed_relief import HALF_TILE, STEP, TYPES, depth, join, sediment, smooth


def face_strip(mesh, rings, stride, inward=False):
    for row, next_row in zip(rings, rings[1:]):
        for j in range(stride - 1):
            face = (row[j], next_row[j], next_row[j+1], row[j+1])
            mesh.face(face[::-1] if inward else face, 1)


def cave_arch(mesh):
    """A walkable cavity with solid walls and roof, one open mouth and a rock back."""
    inner, outer = [], []
    segments = 30
    sections = list(range(-7,12)) + [11.+i*.25 for i in range(1,73)]
    for x in sections:
        i = x + 7.
        bend = .51*math.sin(x*.29)
        # Behind both treasure pockets the vault settles into the floor. The
        # last ring closes underground so the outcrop has no flat cut end.
        cap = 1. - smooth((x-11.)/18.)
        rise = .05 + cap*(4.25 + .44*math.cos(x*.31) + .73*smooth(i/12.))
        width = .10 + cap*(3.15 + .49*math.sin(x*.49) + .64*smooth(i/10.))
        floor = depth("Cave", x, bend) - .58 - 2.7*(1.-cap)
        a, b = [], []
        for j in range(segments + 1):
            bearing = math.pi*j/segments
            rough = terrain_noise(x*.43 + 382, j*.34 + 46)
            c, s = math.cos(bearing), math.sin(bearing)
            wall = width + .36*rough*cap
            y = bend + wall*c
            z = floor + (rise + .40*rough*cap)*s**.86
            rim = (.03+.97*cap)*(1.30 + .75*terrain_noise(x*.23, j*.21))
            a.append(mesh.vertex((x,-y,z),(x*.62,j*.23),(.75,.06,.05,1)))
            # Weathered talus flares at the feet and tucks under the sand.
            toe = (1.-s)**3
            outside = y + (rim+3.3*cap*toe)*c
            sand = depth("Cave",x,outside)
            rock = (1.-toe)*(z+rim*s) + toe*(sand-2.)
            surface, _ = join(rock,1.,sand,0.,band=1.1+1.1*smooth((x-11.)/6.))
            b.append(mesh.vertex((x,-outside,surface),(x*.47,j*.23),(.87,.10,.08,1)))
        inner.append(a)
        outer.append(b)
    face_strip(mesh, inner, segments + 1, inward=True)
    face_strip(mesh, outer, segments + 1)
    # A rounded lip connects the roof and the underside at the entrance.
    lip = []
    for a, b in zip(outer[0],inner[0]):
        p, q = mesh.points[a], mesh.points[b]
        lip.append(mesh.vertex(((p[0]+q[0])*.5-.48,(p[1]+q[1])*.5,(p[2]+q[2])*.5),
                               mesh.uv[b],(.81,.08,.06,1)))
    face_strip(mesh, [outer[0], lip, inner[0]], segments + 1)
    face_strip(mesh, [inner[-1], outer[-1]], segments + 1)
    end_x = mesh.points[inner[-1][0]][0]
    back = mesh.vertex((end_x, -bend, floor-.16), (0.,0.),(.79,.08,.07,1))
    for j in range(segments):
        mesh.face((back,inner[-1][j+1],inner[-1][j]), 1)


def build(kind):
    mesh = Mesh()
    side = round(2*HALF_TILE/STEP) + 1
    normals = []
    for row in range(side):
        y = row*STEP - HALF_TILE
        for col in range(side):
            x = col*STEP - HALF_TILE
            z = depth(kind,x,y)
            # The same derivative on both sides of a border, including rotated cells.
            nx = (depth(kind,x-.25,y)-depth(kind,x+.25,y))*2.
            ny = (depth(kind,x,y+.25)-depth(kind,x,y-.25))*2.
            length = math.sqrt(nx*nx+ny*ny+1.)
            normals.append((nx/length,ny/length,1./length))
            stone = sediment(kind,x,y)
            v = mesh.vertex((x,-y,z),(x*.22,-y*.22),(stone,0,0,1))
            if row and col:
                mesh.face((v-side-1,v-1,v,v-side))
    if kind == "Cave":
        cave_arch(mesh)
    normals.extend([(0.,0.,0.)]*(len(mesh.points)-len(normals)))
    slots = ["CoastalGround", "Boulder"] if kind == "Cave" else ["CoastalGround"]
    return mesh.create(f"Seabed{kind}", slots, normals=normals)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    clear_scene()
    for kind in TYPES:
        export(f"Seabed{kind}", [build(kind)])
    for cay in CAYS:
        clear_scene()
        export(cay.name,[cay_mesh(cay)])
    clear_scene()
    export("ReefShelf",[reef_shelf()])
    clear_scene()
    export("Volcano",[volcano()])
