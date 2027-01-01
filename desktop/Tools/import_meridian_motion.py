"""Import the retargeter's output as native UE animation sequences and foot contacts."""
from pathlib import Path
import json
import os
import struct
import unreal as u

directory=Path(os.environ['MERIDIAN_MOTION_BAKE'])
source=Path(__file__).resolve().parents[2]/'assets/mega-island'
roles=json.loads((source/'animations/cmu/rigs.json').read_text())
street=source/'characters/meridian/rigs.json'
if street.is_file():
    roles.update(json.loads(street.read_text()))
island=Path(__file__).resolve().parents[1]/'Saved/IslandCast/rigs.json'
island_rigs=json.loads(island.read_text()) if island.is_file() else {}
roles.update(island_rigs)
tools=u.AssetToolsHelpers.get_asset_tools()
lib=u.EditorAssetLibrary
animation=u.AnimationLibrary
only=os.environ.get('MERIDIAN_MOTION_FILTER','')
recording_settings=None
written=0
for file in sorted(directory.glob('*/*/*.mtn')):
    role,group,stem=file.relative_to(directory).parts
    key=f'{role}/{group}/{file.stem}'
    if only and only not in key:continue
    target=f'/Game/MegaIsland/People/Motion/{role}/{group}'
    with file.open('rb') as stream:
        def read(fmt):
            return struct.unpack(fmt,stream.read(struct.calcsize(fmt)))
        magic,frames,bones,marks,speed=read('<4sHHHf')
        if magic not in (b'MTN1',b'MTN2'):raise ValueError(file)
        rate=read('<H')[0] if magic==b'MTN2' else 30
        if rate not in (30,60):raise ValueError(f'Unexpected motion sample rate {rate} in {file}')
        contacts=[read('<HB') for _ in range(marks)]
        factory=u.AnimSequenceFactory()
        path=target+'/'+file.stem
        folder='People/Street' if role.startswith('Street') else 'People'
        if role in island_rigs:
            folder='People/Island'
        skeleton=lib.load_asset(f'/Game/MegaIsland/{folder}/SK_{role}_Skeleton')
        if not skeleton:
            raise ValueError(f'Missing skeleton for {role}')
        factory.set_editor_property('target_skeleton',skeleton)
        sequence=lib.load_asset(path) if lib.does_asset_exist(path) else tools.create_asset(file.stem,target,u.AnimSequence,factory)
        if magic==b'MTN2':
            # Keep each captured sample. Tiny independent rotation errors
            # along the spine amplify into visible world-space head jitter.
            if recording_settings is None:
                recording_settings=lib.load_asset('/Engine/Animation/DefaultRecorderBoneCompression')
                if not recording_settings:
                    raise ValueError('Missing engine recorder bone compression settings')
            sequence.set_editor_property('bone_compression_settings',recording_settings)
            sequence.set_editor_property('allow_frame_stripping',False)
        controller=sequence.get_editor_property('controller')
        known={str(n).casefold() for n in animation.get_animation_track_names(sequence)}
        controller.open_bracket('Bake optical performance',False)
        controller.set_frame_rate(u.FrameRate(rate,1),False)
        controller.set_number_of_frames(u.FrameNumber(frames-1),False)
        for _ in range(bones):
            size,hip=read('<BB');name=stream.read(size).decode('ascii')
            rot=[u.Quat(*q) for q in struct.iter_unpack('<4f',stream.read(frames*16))]
            _,rest,_,scale=roles[role][name]
            pos=[u.Vector(*p) for p in struct.iter_unpack('<3f',stream.read(frames*12))] if hip else [u.Vector(*rest)]*frames
            if name.casefold() not in known:
                controller.add_bone_curve(name,False)
            if not controller.set_bone_track_keys(name,pos,rot,[u.Vector(*scale)]*frames,False):
                raise ValueError((file,name))
        if magic==b'MTN2':
            if not u.SailingMotionAuthoring.commit_performance(sequence,rate,frames):
                raise ValueError(f'Sampled track differs from {frames} source keys at {rate} Hz on {key}')
        else:
            controller.close_bracket(False)
        if stream.read(1):raise ValueError('trailing data '+str(file))
        sequence.set_editor_property('rate_scale',1./speed if group=='Walk' else 1.)
        if contacts:
            track='MeridianContacts'
            if not animation.is_valid_anim_notify_track_name(sequence,track):animation.add_animation_notify_track(sequence,track)
            animation.remove_animation_notify_events_by_track(sequence,track)
            for contact,right in contacts:
                notify=animation.add_animation_notify_event(sequence,track,max(.005,contact/rate),u.SailingFootContactNotify)
                notify.set_editor_property('right',bool(right))
        if not lib.save_loaded_asset(sequence,False):raise ValueError(path)
        written+=1
        if written%32==0:u.log('MERIDIAN MOTION SAVED '+str(written)+' latest '+key)
        if written%128==0:u.SystemLibrary.collect_garbage()
u.log('MERIDIAN MOTION TOTAL '+str(written))
