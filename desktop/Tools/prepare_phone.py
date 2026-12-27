"""Blender -b -t 4 -P prepare_phone.py -- path/to/durianphone_i_-_a_phone_concept.glb"""
from pathlib import Path
import sys

import bpy

source = Path(sys.argv[sys.argv.index("--") + 1])
output = Path(__file__).resolve().parents[1] / "Saved/CoastalSources/Durianphone.fbx"
output.parent.mkdir(parents=True, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=str(source))
parts = [o for o in bpy.context.scene.objects if o.type == "MESH"]
bpy.ops.object.select_all(action="DESELECT")
for part in parts:
    part.select_set(True)
    if any(m.name == "screen" for m in part.data.materials):
        bpy.context.view_layer.objects.active = part
bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
bpy.ops.object.join()
phone = bpy.context.object
phone.name = "Durianphone"
mesh = phone.data
screen = next(i for i, mat in enumerate(mesh.materials) if mat.name == "screen")
# Derive full-bleed display UVs from the actual glass rim, including the curved corners.
points = [mesh.vertices[i].co for p in mesh.polygons if p.material_index == screen for i in p.vertices]
left, right = min(v.x for v in points), max(v.x for v in points)
bottom, top = min(v.z for v in points), max(v.z for v in points)
print("Glass bounds", left, right, bottom, top, points[0].y, "Body", phone.dimensions[:])
assert 0.069 < right-left < 0.070 and 0.156 < top-bottom < 0.157 and points[0].y < 0
while mesh.uv_layers:
    mesh.uv_layers.remove(mesh.uv_layers[0])
uv = mesh.uv_layers.new(name="Display")
for face in mesh.polygons:
    # Box-map the rim too. A front projection degenerates on the vertical sides.
    axis = max(range(3), key=lambda i: abs(face.normal[i]))
    for index in face.loop_indices:
        v = mesh.vertices[mesh.loops[index].vertex_index].co
        if face.material_index == screen:
            uv.data[index].uv = ((v.x-left)/(right-left), (v.z-bottom)/(top-bottom))
        else:
            uv.data[index].uv = (.5 + 5*v[(axis+1)%3], .5 + 5*v[(axis+2)%3])
# Do not export the concept lock screen or its image links.
for mat in mesh.materials:
    mat.node_tree.nodes.clear()
bpy.ops.export_scene.fbx(filepath=str(output), use_selection=True, object_types={"MESH"},
                         use_triangles=True, use_mesh_modifiers=False, bake_anim=False)
