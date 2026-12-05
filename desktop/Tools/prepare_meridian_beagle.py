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
    prepared = source.suffix.lower() == '.fbx'
    if prepared:
        bpy.ops.import_scene.fbx(filepath=str(source))
    else:
        bpy.ops.import_scene.gltf(filepath=str(source))
    rig, = [obj for obj in bpy.context.scene.objects if obj.type == 'ARMATURE']
    scene = bpy.context.scene
    scene.unit_settings.system = 'METRIC'
    scene.render.fps = 30
    args = dict(use_selection=True, axis_forward='-Y', axis_up='Z', apply_unit_scale=True, add_leaf_bones=False)
    if not prepared:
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
        select([body, rig])
        bpy.ops.export_scene.fbx(filepath=str(output/'Beagle.fbx'), object_types={'MESH','ARMATURE'}, bake_anim=False, **args)

    names = {bone.name.removeprefix('beagle ').replace('_',' '): bone for bone in rig.pose.bones}
    if not {'L Thigh','R Thigh','L UpperArm','R UpperArm'} <= names.keys():
        raise ValueError('Missing beagle limb joints')
    heading = rig.matrix_world.to_quaternion().inverted() @ Vector((1.,0.,0.))

    def pose(bone, angle, frame):
        joint = names.get(bone)
        if not joint:
            return
        axis = joint.bone.matrix_local.to_quaternion().inverted() @ heading
        joint.rotation_mode = 'AXIS_ANGLE'
        joint.rotation_axis_angle = (angle, *axis)
        joint.keyframe_insert(data_path='rotation_axis_angle', frame=frame)

    select([rig])
    clips = [('Run', 16)] if prepared else [('Walk', 32), ('Idle', 112), ('Run', 16)]
    for clip, length in clips:
        rig.animation_data_clear()
        for frame in range(length + 1):
            t = math.tau * frame / length
            walking = clip == 'Walk'
            pose('Spine1', .035 * math.sin(2.*t), frame)
            pose('Neck2', -.058 * math.sin(t), frame)
            pose('Head', (.042 if walking else .14) * math.sin(t), frame)
            if clip == 'Run':
                pose('Spine1', .21 * math.sin(t), frame)
                pose('Neck2', -.10 * math.sin(t), frame)
                pose('Head', -.055 * math.sin(t), frame)
            for side, offset in (('L', 0.), ('R', math.pi)):
                swing = math.sin(t + offset)
                lift = max(0., math.cos(t + offset))
                if clip == 'Run':
                    # The leading forepaw lands just after its partner. The hind
                    # pair extends as the spine opens and gathers under the chest.
                    phase = t + (0. if side == 'L' else .67)
                    hind, fore = phase, phase + 2.6
                    joints = (
                        ('Thigh', .59*math.sin(hind)), ('Calf', -.67*max(0.,math.cos(hind))),
                        ('Foot', .42*max(0.,math.cos(hind))),
                        ('UpperArm', -.67*math.sin(fore)), ('Forearm', .78*max(0.,math.cos(fore))),
                        ('Hand', -.44*max(0.,math.cos(fore))),
                    )
                else:
                    joints = (
                        ('Thigh', .27*swing), ('Calf', -.27*lift), ('Foot', .18*lift),
                        ('UpperArm', -.23*swing), ('Forearm', .25*max(0., -math.cos(t+offset))),
                        ('Hand', -.14*lift),
                    )
                for bone, angle in joints:
                    pose(f'{side} {bone}', angle if clip != 'Idle' else 0., frame)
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
