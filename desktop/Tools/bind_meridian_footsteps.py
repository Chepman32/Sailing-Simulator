"""Bind the playable island's materials and authored left/right gait contacts."""
import unreal as u
lib=u.EditorAssetLibrary
base='/Game/Audio/MegaIsland/Surfaces/PM_'
for surface,paths in {
    'Asphalt':['/Game/MegaIsland/Materials/M_Asphalt','/Game/MegaIsland/Materials/M_Concrete','/Game/MegaIsland/Materials/M_Paving'],
    'WoodPier':['/Game/MegaIsland/Materials/M_Timber'],
    'Metal':['/Game/MegaIsland/Materials/M_Rail'],
    'InteriorTile':['/Game/MegaIsland/Materials/M_Marble'],
}.items():
    pm=lib.load_asset(base+surface)
    for path in paths:
        m=lib.load_asset(path)
        m.set_editor_property('phys_material',pm)
        lib.save_loaded_asset(m)
# Natural ground changes from grass to sand on a single coastal collision mesh.
# The explorer samples grade, water depth and slope there; the six named materials
# also remain available to authored room floors, props and the notify trace.
anim=u.AnimationLibrary
for who in ('Resident','Office','Walker','Worker'):
    seq=lib.load_asset('/Game/MegaIsland/People/A_'+who+'_walk')
    track='MeridianContacts'
    if not anim.is_valid_anim_notify_track_name(seq,track):anim.add_animation_notify_track(seq,track)
    anim.remove_animation_notify_events_by_track(seq,track)
    for right,fraction in ((False,.05),(True,.55)):
        n=anim.add_animation_notify_event(seq,track,seq.get_play_length()*fraction,u.SailingFootContactNotify)
        n.set_editor_property('right',right)
    lib.save_loaded_asset(seq)
    u.log('MERIDIAN CONTACTS '+who)
