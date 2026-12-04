"""Extract the building shells from the supplied Untitled.glb with Blender."""

from pathlib import Path
import sys

import bpy


# The atlas-free slots use the same architectural scans as the other city lots.
FINISHES = {
    "Clear_Glass": ((.047, .077, .099), .15, 0.),
    "Blue_Glass": ((.035, .095, .159), .15, 0.),
    "Aluminum": ((.42, .46, .49), .31, .85),
    "Dark_Metal": ((.073, .081, .088), .34, .72),
    "Limestone": ((.62, .54, .42), .69, 0.),
    "Concrete": ((.46, .45, .41), .82, 0.),
    "Render": ((.76, .69, .56), .78, 0.),
    "Timber": ((.35, .145, .066), .55, 0.),
    "Roof": ((.105, .112, .114), .85, 0.),
}


def finish(name):
    key = name.lower()
    if "glass" in key:
        return "Blue_Glass" if "blue" in key else "Clear_Glass"
    if "aluminum" in key:
        return "Aluminum"
    if any(word in key for word in ("black", "steel", "shine", "beveled", "pvc")):
        return "Dark_Metal"
    if any(word in key for word in ("wood", "mahogany")):
        return "Timber"
    if "plaster" in key or "clay" in key:
        return "Render"
    if "roof" in key or key == "ao":
        return "Roof"
    if "concrete" in key:
        return "Concrete"
    return "Limestone"


def material(name, values):
    tint, roughness, metalness = values
    asset = bpy.data.materials.new(name)
    asset.use_nodes = True
    shader = asset.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*tint, 1.)
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metalness
    return asset


def simplify(obj):
    mesh = obj.data
    mesh.calc_loop_triangles()
    count = len(mesh.loop_triangles)
    # Reduce the dense frame extrusions and door hardware. Preserve the two
    # tall curtain walls, columns, cornices and the low buildings' window bays.
    budget = 44000 if obj.name in {"Facade", "Glass.Facade", "Columns", "Columns.001"} else 9200
    if count <= budget:
        return count
    bpy.context.view_layer.objects.active = obj
    modifier = obj.modifiers.new("Exterior geometry", "DECIMATE")
    modifier.ratio = budget / count
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    obj.data.calc_loop_triangles()
    return len(obj.data.loop_triangles)


def main(source, target):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source))
    bpy.ops.object.select_all(action="DESELECT")
    # The source is a presentation scene. Its eight repeated trees alone have
    # over five million triangles. Streets and planting come from Meridian.
    hidden = ("tree.", "venetian", "string.", "box011")
    objects = []
    for obj in bpy.context.scene.objects:
        if obj.type != "MESH" or not obj.data.polygons or obj.name.lower().startswith(hidden):
            continue
        names = [m.name if m else "" for m in obj.data.materials]
        if names and all("road" in name.lower() or name.lower().startswith("curtin") for name in names):
            continue
        objects.append((obj, names))
    if not objects:
        raise RuntimeError("No plaza building meshes in the supplied scene")
    for source_material in bpy.data.materials:
        source_material.name = f"Source_{source_material.name}"
    finishes = {name: material(name, values) for name, values in FINISHES.items()}
    triangles = 0
    for obj, names in objects:
        world = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = world
        if obj.data.users > 1:
            obj.data = obj.data.copy()
        for i, name in enumerate(names):
            obj.data.materials[i] = finishes[finish(name)]
        obj.select_set(True)
        triangles += simplify(obj)
    target.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(target), export_format="GLB", use_selection=True,
                             export_animations=False, export_skins=False, export_cameras=False)
    print(f"Meridian Plaza: {len(objects)} exterior parts, {triangles:,} triangles", flush=True)


if __name__ == "__main__":
    source, target = map(Path, sys.argv[sys.argv.index("--") + 1:])
    main(source.resolve(), target.resolve())
