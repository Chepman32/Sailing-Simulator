"""Retarget the source reactions and Rocketbox idle to prepared Unreal residents."""

from pathlib import Path
import sys

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prepare_meridian_people import PARENTS, RIGIFY_DEFORM, ROCKETBOX, select, source_name


def bake(mesh_file, motion_file, clips, mapping, destination):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=str(mesh_file))
    target, = [o for o in bpy.context.scene.objects if o.type == 'ARMATURE']
    bpy.ops.import_scene.gltf(filepath=str(motion_file))
    source, = [o for o in bpy.context.scene.objects if o.type == 'ARMATURE' and o != target]
    source_bones = {source_name(b.name): b for b in source.pose.bones}
    tracks = {}
    if source.animation_data:
        for track in source.animation_data.nla_tracks:
            for strip in track.strips:
                tracks[strip.action.name] = (strip.action, strip.action_slot)
        source.animation_data.use_nla = False
    for action in bpy.data.actions:
        if action.name not in tracks:
            tracks[action.name] = (action, action.slots[0] if len(action.slots)==1 else None)
    scene = bpy.context.scene
    fps_source = scene.render.fps / scene.render.fps_base
    src_q = source.matrix_world.to_quaternion()
    dst_q = target.matrix_world.to_quaternion()
    target_names = [name for name in PARENTS if name in target.pose.bones]
    for output, input_clip in clips:
        action, slot = tracks[input_clip]
        source.animation_data.action = action
        if slot:
            source.animation_data.action_slot = slot
        target.animation_data_clear()
        start, end = action.frame_range
        samples = max(2, round((end-start)*30/fps_source))
        for frame in range(samples+1):
            original = start+frame*(end-start)/samples
            scene.frame_set(int(original), subframe=original%1.)
            basis = {}
            for name in target_names:
                pb = target.pose.bones[name]
                bone = pb.bone
                parent = PARENTS[name]
                rest = bone.matrix_local
                local = target.data.bones[parent].matrix_local.inverted() @ rest if parent else rest
                parent_pose = basis[parent] if parent else None
                final = parent_pose @ local if parent else rest.copy()
                if name in mapping:
                    b = source_bones[source_name(mapping[name])]
                    rotation = dst_q.inverted() @ src_q @ b.matrix.to_quaternion() @ b.bone.matrix_local.to_quaternion().inverted() @ src_q.inverted() @ dst_q
                    final = (rotation @ rest.to_quaternion()).to_matrix().to_4x4()
                    final.translation = (parent_pose @ local).translation if parent else rest.translation
                basis[name] = final
                pb.rotation_mode = 'QUATERNION'
                pb.matrix_basis = local.inverted() @ parent_pose.inverted() @ final if parent else rest.inverted() @ final
                if frame and pb.rotation_quaternion.dot(last[name]) < 0.:
                    pb.rotation_quaternion.negate()
                pb.keyframe_insert(data_path='rotation_quaternion', frame=frame)
                if not frame and name == target_names[0]:
                    last = {}
                last[name] = pb.rotation_quaternion.copy()
        scene.render.fps, scene.render.fps_base = 30, 1.
        scene.frame_start, scene.frame_end = 0, samples
        scene.unit_settings.system = 'METRIC'
        select([target])
        bpy.ops.export_scene.fbx(filepath=str(destination/f'{output}.fbx'), use_selection=True, object_types={'ARMATURE'},
            axis_forward='-Y', axis_up='Z', apply_unit_scale=True, add_leaf_bones=False, bake_anim=True,
            bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False, bake_anim_simplify_factor=.15)


if __name__ == '__main__':
    work, neutral, output = map(Path, sys.argv[sys.argv.index('--')+1:])
    output.mkdir(parents=True, exist_ok=True)
    characters = work/'assets/mega-island/characters/meridian'
    bake(characters/'Rocketbox.fbx',neutral,(('Rocketbox_Idle','Animation'),),ROCKETBOX,output)
    universal = work/'assets/mega-island/animations/quaternius-universal-animation-library-standard.glb'
    mapping = {dest:orig for orig,dest in RIGIFY_DEFORM.items()}
    mapping.update(spine='spine_01', spine1='spine_02', chest='spine_03', neck='neck_01')
    bake(characters/'Base.fbx',universal,(('Skipper_Collapse','Death01'),('Skipper_Stand','Sitting_Exit')),mapping,output)
