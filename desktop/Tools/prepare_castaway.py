"""Convert the project's unpacked trader-pirate GLB to the existing human animation rig."""
from pathlib import Path
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prepare_meridian_people import (bare_meshes, bounds, create_rig, fitted_joints, freeze,
                                     load_source, reduce, select, transfer_weights)
from meridian_skin_atlas import write_image


def main():
    source = Path(__file__).resolve().parents[1] / "Saved/CoastalSources"
    bpy.ops.wm.read_factory_settings(use_empty=True)
    load_source(source / "Castaway.glb")
    for name, suffix in (("rig_basecolor", "Color"), ("rig_normal", "Normal"),
                         ("rig_metallic-rig_roughness", "Surface")):
        image = bpy.data.images[name]
        color = suffix == "Color"
        image.colorspace_settings.name = "sRGB" if color else "Non-Color"
        width, height = image.size
        pixels = np.empty((height, width, 4), dtype=np.float32)
        image.pixels.foreach_get(pixels.ravel())
        write_image(f"Castaway_{suffix}", source / f"Castaway_{suffix}.png", pixels, color)

    meshes = bare_meshes("Base")
    body, = meshes
    armature = body.find_armature()
    armature.data.pose_position = "REST"
    bpy.context.view_layer.update()
    lo, hi = bounds(meshes)
    origin = Vector(((hi.x + lo.x) * .5, 0., lo.z))
    placement = Matrix.Scale(1.82 / (hi.z - lo.z), 4) @ Matrix.Translation(-origin)
    points, weights = fitted_joints("Base", meshes, placement)
    freeze(meshes, placement)
    reduce(body, 57000)
    rig = create_rig("Castaway", points)
    # Match the FBX root of the StreetBase skeleton used by the captured standing poses.
    armature.name = "SourceArmature"
    rig.name = "Armature.001"
    transfer_weights(body, rig, weights)
    body.parent = rig
    body.modifiers.new("Deform", "ARMATURE").object = rig
    select([body, rig])
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.ops.export_scene.fbx(filepath=str(source / "Castaway.fbx"), use_selection=True,
        object_types={"MESH", "ARMATURE"}, axis_forward="-Y", axis_up="Z", apply_unit_scale=True,
        mesh_smooth_type="FACE", use_tspace=True, add_leaf_bones=False, bake_anim=False)


if __name__ == "__main__":
    main()
