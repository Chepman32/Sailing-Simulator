"""Bake six native AudioVolumes in an independent streaming level using the island heightfield."""
import json
from pathlib import Path
import struct
import unreal as u

project=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir()))
layout=json.loads((project/'Tools/data/MegaIslandLayout.json').read_text())
field=(project/'Content/MegaIsland/Data/CoastField.rgba16').read_bytes()
folder='/Game/Audio/MegaIsland'
path=folder+'/L_MeridianAcoustics'
rooms={'harbor-office':'Room','boat-yard':'LargeHall','meridian-tower':'Room','passage-gallery':'LargeHall','island-garage':'Room','quay-lounge':'Room'}
level=u.get_editor_subsystem(u.LevelEditorSubsystem)
actors=u.get_editor_subsystem(u.EditorActorSubsystem)
if u.EditorAssetLibrary.does_asset_exist(path):level.load_level(path)
elif not level.new_level(path,False):raise RuntimeError('Cannot create acoustic level')
known={a.get_actor_label():a for a in actors.get_all_level_actors() if isinstance(a,u.AudioVolume)}
def ground(x,y):
    cx,cy=(x+1023)/2,(y+1023)/2
    ix,iy=int(cx),int(cy)
    def h(dx,dy):return struct.unpack_from('<e',field,8*((iy+dy)*1024+ix+dx))[0]
    fx,fy=cx-ix,cy-iy
    return (1-fy)*((1-fx)*h(0,0)+fx*h(1,0))+fy*((1-fx)*h(0,1)+fx*h(1,1))

count=0
for name,x,y,width,depth,height,*_ in layout['buildings']:
    if name not in rooms:continue
    label='Meridian '+name
    origin=layout['origin']
    base=max(1.05,ground(x,y)+.03)
    pos=u.Vector((origin[0]+x)*100,(origin[1]+y)*100,(base+(height-.5)/2)*100)
    volume=known.get(label) or actors.spawn_actor_from_class(u.AudioVolume,pos)
    volume.set_actor_label(label);volume.set_actor_scale3d(u.Vector(1,1,1));volume.set_actor_location(pos,False,True)
    bounds=volume.get_actor_bounds(False)[1]
    if min(bounds.x,bounds.y,bounds.z)<1:raise RuntimeError('Volume factory did not produce a solid brush: '+str(bounds))
    volume.set_actor_scale3d(u.Vector((width-.32)*50/bounds.x,(depth-.32)*50/bounds.y,(height-.30)*50/bounds.z))
    volume.set_priority(12.)
    volume.set_interior_settings(u.InteriorSettings(exterior_volume=.28,exterior_lpf=500.,exterior_time=.75,exterior_lpf_time=.75,
        interior_volume=.30,interior_lpf=750.,interior_time=.75,interior_lpf_time=.75))
    sub=u.load_asset(folder+'/Routing/Submix_Reverb_'+rooms[name])
    send=u.SoundSubmixSendInfo(sound_submix=sub,send_level=.23 if rooms[name]=='LargeHall' else .16)
    volume.set_submix_send_settings([u.AudioVolumeSubmixSendSettings(listener_location_state=u.AudioVolumeLocationState.INSIDE_THE_VOLUME,submix_sends=[send])])
    volume.set_reverb_settings(u.ReverbSettings(apply_reverb=False))
    u.log('MERIDIAN VOLUME '+name+' '+str(volume.get_actor_bounds(False)))
    count+=1
if count!=6 or not level.save_current_level():raise RuntimeError('Failed to bake all six volumes')
