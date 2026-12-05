"""Fit the Rocketbox beagle to the harbour and bake in-place locomotion."""

import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from meridian_skin_atlas import pack
from prepare_meridian_people import bounds, select


def prepare(source, output):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source))
    rig, = [obj for obj in bpy.context.scene.objects if obj.type == 'ARMATURE']
    parts = [obj for obj in bpy.context.scene.objects if obj.type == 'MESH']
    low, high = bounds(parts)
    middle = (low + high) * .5
    middle.z = low.z
    factor = .52 / (high.z - low.z)
    resize = Matrix.Scale(factor, 4) @ Matrix.Translation(-middle)
    positions = [resize @ obj.matrix_world for obj in parts]
    rig.matrix_world = resize @ rig.matrix_world
    bpy.context.view_layer.update()
    for obj, transform in zip(parts, positions):
        obj.matrix_world = transform
    select(parts)
    bpy.ops.object.join()
    body = bpy.context.object
    pack(body.data, 'Beagle', output)
    body.name = 'BeagleMesh'
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.render.fps = 30
    args = dict(use_selection=True, axis_forward='-Y', axis_up='Z', apply_unit_scale=True, add_leaf_bones=False)
    select([body, rig])
    bpy.ops.export_scene.fbx(filepath=str(output/'Beagle.fbx'), object_types={'MESH','ARMATURE'}, bake_anim=False, **args)

    names = {bone.name.removeprefix('beagle '): bone for bone in rig.pose.bones}
    heading = rig.matrix_world.to_quaternion().inverted() @ Vector((1.,0.,0.))

    def pose(bone, angle, frame):
        if bone not in names:
            return
        joint = names[bone]
        axis = joint.bone.matrix_local.to_quaternion().inverted() @ heading
        joint.rotation_mode = 'AXIS_ANGLE'
        joint.rotation_axis_angle = (angle, *axis)
        joint.keyframe_insert(data_path='rotation_axis_angle', frame=frame)

    select([rig])
    for clip, length in (('Walk', 32), ('Idle', 112)):
        rig.animation_data_clear()
        for frame in range(length + 1):
            t = math.tau * frame / length
            walking = clip == 'Walk'
            pose('Spine1', .035 * math.sin(2.*t), frame)
            pose('Neck2', -.058 * math.sin(t), frame)
            pose('Head', (.042 if walking else .14) * math.sin(t), frame)
            for side, offset in (('L', 0.), ('R', math.pi)):
                swing = math.sin(t + offset)
                lift = max(0., math.cos(t + offset))
                for bone, angle in (
                    ('Thigh', .27*swing), ('Calf', -.27*lift), ('Foot', .18*lift),
                    ('UpperArm', -.23*swing), ('Forearm', .25*max(0., -math.cos(t+offset))),
                    ('Hand', -.14*lift),
                ):
                    pose(f'{side} {bone}', angle if walking else 0., frame)
            for name in names:
                if name.startswith('Tail'):
                    pose(name, .13*math.sin(3.*t), frame)
        scene.frame_start, scene.frame_end = 0, length
        bpy.ops.export_scene.fbx(filepath=str(output/f'Beagle_{clip}.fbx'), object_types={'ARMATURE'},
            bake_anim=True, bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False, **args)


if __name__ == '__main__':
    source, destination = map(Path, sys.argv[sys.argv.index('--')+1:])
    destination.mkdir(parents=True, exist_ok=True)
    prepare(source, destination)
