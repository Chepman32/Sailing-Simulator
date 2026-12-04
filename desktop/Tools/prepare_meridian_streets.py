"""Extract the supplied street finishes and bake short, tufted lawn geometry."""

import json
import math
from pathlib import Path
import random
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import coastal_geometry as geometry
from coastal_geometry import Mesh, TAU

DESKTOP = Path(__file__).resolve().parents[1]
WORK = DESKTOP/"Saved/MegaIsland"
SOURCE = DESKTOP.parent/"assets/mega-island/roads/free_city_road_layout_mockup.glb"


def street_maps():
    source = SOURCE.read_bytes()
    size, kind = struct.unpack_from("<II",source,12)
    if source[:8] != b"glTF\x02\0\0\0" or kind != 0x4e4f534a:
        raise ValueError(f"Invalid road model {SOURCE}")
    gltf = json.loads(source[20:20+size])
    data = memoryview(source)[28+size:]
    materials = {m["name"]:m for m in gltf["materials"]}
    maps = {}
    for name, material in (("Roadway","ASPHALT_BARE"),("Sidewalk","GENERIC_SIDEWALKS"),("Crossing","CROSSINGS")):
        desc = materials[material]
        pbr = desc["pbrMetallicRoughness"]
        roles = [("color",pbr["baseColorTexture"])]
        if name != "Crossing":
            roles += [("normal",desc["normalTexture"]),("roughness",pbr["metallicRoughnessTexture"])]
        maps[name] = {}
        for role, tex in roles:
            image = gltf["images"][gltf["textures"][tex["index"]]["source"]]
            view = gltf["bufferViews"][image["bufferView"]]
            start = view.get("byteOffset",0)
            ext = {"image/jpeg":"jpg","image/png":"png"}[image["mimeType"]]
            filename = f"Street_{name}_{role}.{ext}"
            (WORK/filename).write_bytes(data[start:start+view["byteLength"]])
            maps[name][role] = filename
    (WORK/"street_maps.json").write_text(json.dumps(maps))


def lawn():
    mesh = Mesh()
    rng = random.Random(52912)
    # An irregular patch with low cut blades and occasional wider leaf tips.
    for tuft in range(71):
        a = rng.uniform(0,TAU)
        r = .97*math.sqrt(rng.random())
        x,y = r*math.cos(a),.84*r*math.sin(a)
        tuft_height = rng.uniform(.046,.129)
        tone = rng.uniform(.15,.97)
        for blade in range(4):
            b = blade*2.39996+a
            vx,vy = math.cos(b),math.sin(b)
            h,w = tuft_height*rng.uniform(.55,1.37),rng.uniform(.0035,.011)
            x1,y1 = x+vx*.018,y+vy*.018
            root = (.68*tone,0.,0.,1.)
            rim = mesh.vertex((x1-vy*w,y1+vx*w,-.017),(.0,0.),root)
            mesh.vertex((x1+vy*w,y1-vx*w,-.017),(1.,0.),root)
            mesh.vertex((x1+.17*h*vx+vy*w*.68,y1+.17*h*vy-vx*w*.68,h*.57),(1.,.57),(tone,.57,0.,1.))
            mesh.vertex((x1+.17*h*vx-vy*w*.68,y1+.17*h*vy+vx*w*.68,h*.57),(0.,.57),(tone,.57,0.,1.))
            mesh.vertex((x1+.60*h*vx,y1+.60*h*vy,h),(.5,1.),(tone,1.,0.,1.))
            mesh.face((rim,rim+1,rim+2,rim+3))
            mesh.face((rim+2,rim+4,rim+3))
    geometry.export("LawnBlades",[mesh.create("LawnBlades",["LawnBlades"])])


if __name__=="__main__":
    WORK.mkdir(parents=True,exist_ok=True)
    geometry.OUT = WORK
    geometry.clear_scene()
    street_maps()
    lawn()
