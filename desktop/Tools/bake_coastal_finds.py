"""Fit the licensed beach and reef finds to metre scale and export the game meshes."""

import math
from pathlib import Path
import random
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_geometry import Mesh, OUT, clear_scene, dolphin, export, freeze, material_slot, save_maps


SOURCES = Path(__file__).resolve().parents[2] / "assets" / "coastal-finds"
TURN = math.pi / 2


def load(filename):
    clear_scene()
    bpy.ops.import_scene.gltf(filepath=str(SOURCES / filename))
    return {obj.name: freeze(obj, obj.name, Matrix.Identity(4))
            for obj in list(bpy.context.scene.objects) if obj.type == "MESH"}


def only(filename):
    model, = load(filename).values()
    return model


def bounds(points):
    points = list(points)
    lo = Vector([min(p[i] for p in points) for i in range(3)])
    hi = Vector([max(p[i] for p in points) for i in range(3)])
    return (lo + hi) * .5, hi - lo


def fit(objects, length):
    center, size = bounds(v.co for obj in objects for v in obj.data.vertices)
    center.z -= size.z * .5
    transform = Matrix.Scale(length / max(size), 4) @ Matrix.Translation(-center)
    for obj in objects:
        obj.data.transform(transform)


def split(obj):
    """Weld UV seams for connectivity while keeping per-corner texture coordinates."""
    mesh = bmesh.new()
    mesh.from_mesh(obj.data)
    bmesh.ops.remove_doubles(mesh, verts=mesh.verts[:], dist=.000006)
    groups = []
    seen = set()
    for start in mesh.verts:
        if start in seen:
            continue
        seen.add(start)
        vertices = [start]
        for vert in vertices:
            for edge in vert.link_edges:
                other = edge.other_vert(vert)
                if other not in seen:
                    seen.add(other)
                    vertices.append(other)
        groups.append((*bounds(v.co for v in vertices), vertices))
    return mesh, groups


def keep(obj, select):
    mesh, groups = split(obj)
    retained = {v for group in select(groups) for v in group[2]}
    if not retained:
        raise ValueError(f"No source geometry selected on {obj.name}")
    bmesh.ops.delete(mesh, geom=[v for v in mesh.verts if v not in retained], context="VERTS")
    mesh.normal_update()
    mesh.to_mesh(obj.data)
    mesh.free()


def paint(obj, name, resolution=None):
    material = material_slot(name)
    if resolution:
        save_maps(obj.data.materials[0], name, size_limit=resolution)
    else:
        # A UV basis is still needed for mesh tangents on the untextured parts.
        mesh = obj.data
        uv = mesh.uv_layers[0] if mesh.uv_layers else mesh.uv_layers.new(name="Surface")
        for face in mesh.polygons:
            axis = max(range(3), key=lambda i: abs(face.normal[i]))
            u, v = [i for i in range(3) if i != axis]
            for index in face.loop_indices:
                point = mesh.vertices[mesh.loops[index].vertex_index].co
                uv.data[index].uv = (point[u], point[v])
    obj.data.materials.clear()
    obj.data.materials.append(material)
    for face in obj.data.polygons:
        face.material_index = 0


def save_find(name, parts, length):
    fit(parts, length)
    bpy.ops.object.select_all(action="DESELECT")
    for part in parts:
        part.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    if len(parts) > 1:
        bpy.ops.object.join()
    model = bpy.context.object
    model.name = f"Find{name}"
    export(model.name, [model])


def driftwood():
    branch = only("driftwood/dead_quiver_branch_02_1k.gltf")
    branch.data.transform(Matrix.Rotation(TURN, 4, "Y"))
    paint(branch, "FindDriftwood", 1024)
    save_find("Driftwood", [branch], .54)


def fibre():
    husk = only("coconut.glb")
    keep(husk, lambda groups: [g for g in groups if g[0].y > 0])
    fit([husk], .19)
    for vert in husk.data.vertices:
        p = vert.co
        p.y *= .63 + .21 * math.sin(32 * p.x + .7)
        p.z *= .23 + .14 * math.sin(38 * p.x + 72 * p.y)
    paint(husk, "FindFibre", 512)
    fragment = bpy.data.objects.new("Split husk", husk.data.copy())
    bpy.context.collection.objects.link(fragment)
    fragment.data.transform(Matrix.Translation((.012,.044,.011)) @ Matrix.Rotation(.42,4,"Z") @ Matrix.Scale(.61,4))

    # Short coir strands project from the torn edges of the husk.
    strands = Mesh()
    rng = random.Random(247)
    for _ in range(41):
        angle = rng.uniform(0, math.tau)
        x, y = math.cos(angle), math.sin(angle)
        distance = rng.uniform(.66, .95)
        start = Vector((x * .083 * distance, y * .055 * distance, rng.uniform(.008, .021)))
        end = start + Vector((x * rng.uniform(.014, .036), y * rng.uniform(.014, .030), -.012))
        radius = rng.uniform(.00043, .00088)
        rings = []
        for step in range(4):
            t = step / 3
            centre = start.lerp(end, t) + Vector((0, 0, .008 * math.sin(math.pi * t)))
            rings.append([strands.vertex(centre + radius * (1. - .65 * t) * Vector((
                -y * math.cos(a * math.tau / 4), x * math.cos(a * math.tau / 4), math.sin(a * math.tau / 4))))
                for a in range(4)])
        for lower, upper in zip(rings, rings[1:]):
            for i in range(4):
                j = (i + 1) % 4
                strands.face((lower[i], lower[j], upper[j], upper[i]))
    coir = strands.create("Coir", ["FindCoirStrands"])
    paint(coir, "FindCoirStrands")
    save_find("Fibre", [husk, fragment, coir], .23)


def sailcloth():
    fabric = only("beach-towel.glb")
    for vert in fabric.data.vertices:
        p = vert.co
        x, y = p.x, p.y
        p.x += (.078 * math.sin(y * 17. + x * 2.) + .09 * y) * abs(x)
        p.y += .14 * x + .037 * math.sin(x * 16.)
        p.z += .08 * math.sin(10. * (x + .36 * y)) ** 2 + .19 * max(0., x + y - .6)
    paint(fabric, "FindSailcloth", 512)
    save_find("Sailcloth", [fabric], .39)


def salt():
    grains = next(obj for name, obj in load("salt-tray.glb").items() if name.endswith("_1"))
    keep(grains, lambda groups: [min(groups, key=lambda g: g[0].length_squared + 10. * len(g[2]))])
    fit([grains], 1.)
    paint(grains, "FindSalt")
    rng = random.Random(4672)
    pile = []
    for index in range(94):
        # Coarse salt left on the strand as an irregular, low mound.
        bearing = rng.uniform(0, math.tau)
        radius = rng.random() ** .63
        extent = rng.uniform(.005, .018) * (1.1 if index % 6 == 0 else 1.)
        at = Vector((math.cos(bearing) * radius * .083, math.sin(bearing) * radius * .06,
                     (1 - radius ** 1.7) * .037 - .002))
        fragment = bpy.data.objects.new("Salt grain", grains.data.copy())
        bpy.context.collection.objects.link(fragment)
        fragment.data.transform(Matrix.Translation(at) @ Matrix.Rotation(bearing, 4, "Z") @ Matrix.Scale(extent, 4))
        pile.append(fragment)
    save_find("Salt", pile, .18)


def kelp():
    blades = only("seaweed.glb")
    keep(blades, lambda groups: [g for g in groups if g[0].z > .22])
    blades.data.transform(Matrix.Rotation(TURN, 4, "Y"))
    for vert in blades.data.vertices:
        vert.co.z *= .42
    paint(blades, "FindKelp", 512)
    save_find("Kelp", [blades], .42)


def tumbled_piece(name, where, length, flatness):
    pebble = only("pebble-scatter.glb")
    keep(pebble, lambda groups: [min(groups, key=lambda g: (g[0] - where).length_squared)])
    for vert in pebble.data.vertices:
        vert.co.z *= flatness
    paint(pebble, f"Find{name}", 512)
    save_find(name, [pebble], length)


def cork():
    stopper = load("message-in-a-bottle.glb")["message-in-a-bottle_cork"]
    paint(stopper, "FindCork", 512)
    save_find("Cork", [stopper], .087)


def wire():
    winding = only("rope-coil.glb")
    for vert in winding.data.vertices:
        vert.co.z *= .63
    paint(winding, "FindWire", 512)
    save_find("Wire", [winding], .19)


def cylinder():
    parts = list(load("scuba-rig.glb").values())
    for part in parts:
        name = part.name.rsplit("-", 1)[-1].split(".")[0]
        keep(part, lambda groups: [g for g in groups if .09 < g[0].x < .19 and g[1].x < .30])
        part.data.transform(Matrix.Rotation(TURN, 4, "Y"))
        paint(part, {"dark": "FindCylinderRubber", "yellow": "FindCylinder", "pale": "FindCylinderValve"}[name])
    save_find("Cylinder", parts, .47)


def nacre():
    shell = only("seashell.glb")
    keep(shell, lambda groups: [max((g for g in groups if g[0].x < -.05 and g[0].y > 0),
                                    key=lambda g: len(g[2]))])
    paint(shell, "FindNacre", 512)
    save_find("Nacre", [shell], .13)


def token():
    coin = only("ancient-coin.glb")
    keep(coin, lambda groups: [g for g in groups if (g[0].xy - Vector((.020, .009))).length < .0118])
    paint(coin, "FindToken", 512)
    save_find("Token", [coin], .069)


def pearl():
    bead = only("necklace.glb")
    keep(bead, lambda groups: [next(g for g in groups if len(g[2]) == 146 and .008 < min(g[1]) < .013)])
    # Retain the cut-out bead before loading the clam in the same scene.
    bead_mesh = bead.data
    shell = list(load("open-clam-shell.glb").values())
    fit(shell, .14)
    for part in shell:
        paint(part, "FindPearlShell", 512)
    bead = bpy.data.objects.new("Black pearl", bead_mesh)
    bpy.context.collection.objects.link(bead)
    fit([bead], .027)
    bead.data.transform(Matrix.Translation(Vector((.010, -.011, .011))))
    paint(bead, "FindPearl")
    save_find("Pearl", [*shell, bead], .14)


def pendant():
    jewel = only("pendant.glb")
    keep(jewel, lambda groups: [g for g in groups if .021 < g[0].z < .158 and max(g[1]) < .045 and len(g[2]) < 650])
    jewel.data.transform(Matrix.Rotation(-TURN, 4, "X"))
    paint(jewel, "FindPendant", 512)
    save_find("Pendant", [jewel], .18)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    dolphin()
    driftwood()
    fibre()
    sailcloth()
    salt()
    kelp()
    tumbled_piece("Resin", Vector((-.181, .519, .037)), .092, .91)
    cork()
    wire()
    cylinder()
    tumbled_piece("SeaGlass", Vector((.486, -.531, .035)), .103, .44)
    nacre()
    token()
    pearl()
    pendant()


if __name__ == "__main__":
    main()
