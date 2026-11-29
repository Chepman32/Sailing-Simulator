"""Import measured Meridian WAVs and author native UE5 routing presets. Run in UnrealEditor."""
from pathlib import Path
import json
import unreal as u

ROOT=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).parent/'RawAssets/Audio/MegaIsland'
GAME='/Game/Audio/MegaIsland'
ROUTE=GAME+'/Routing'
tools=u.AssetToolsHelpers.get_asset_tools()
assets=u.EditorAssetLibrary
edits=json.loads((ROOT/'EDITS.json').read_text())
measured=json.loads((ROOT/'MASTERING.json').read_text())


def make(name, cls, factory, folder=ROUTE):
    path=folder+'/'+name
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    assets.make_directory(folder)
    if isinstance(factory,type):
        factory=factory()
    obj=tools.create_asset(name,folder,cls,factory)
    if not obj:raise RuntimeError('Create failed: '+path)
    return obj


def change(obj, **kwargs):
    for k,v in kwargs.items():obj.set_editor_property(k,v)
    return obj


def save(obj):
    if not assets.save_loaded_asset(obj,only_if_is_dirty=True):
        raise RuntimeError('Save failed: '+obj.get_name())


def audio_bus(name,edit):
    if name.startswith('SW_Music'):return 'Music'
    return {'Ambience':'Ambience','Vehicles':'Vehicles','NPCs':'NPC','UI_Economy':'UI'}.get(edit['category'],'Ambience' if name.startswith('SW_Room') else 'SFX')


def group(name,edit):
    if edit['category']=='Footsteps':return 'Footsteps'
    return {'Vehicles':'Traffic','UI_Economy':'UI','NPCs':'Crowd'}.get(edit['category'])


def attenuation(name,edit):
    if edit['channels']==2:return None
    if edit['category']=='Vehicles':return 'Vehicle'
    if edit['category']=='NPCs':return 'NPC'
    if any(x in name for x in ('PortCrane','LighthouseHorn','PortSiren','RockBreaker')):return 'LargeIndustrial'
    return 'CloseProp'


def main():
    assert len(edits)==len(measured)==398
    classes={b:make('SC_'+b,u.SoundClass,u.SoundClassFactory) for b in ('Master','Ambience','SFX','Vehicles','NPC','UI','Music')}
    for b,sc in classes.items():
        prop=sc.get_editor_property('properties')
        change(prop,apply_ambient_volumes=b in ('Ambience','SFX','Vehicles','NPC'),is_ui_sound=b=='UI',is_music=b=='Music')
        change(sc,properties=prop)
        if b!='Master':change(sc,parent_class=classes['Master'])
    change(classes['Master'],child_classes=[v for k,v in classes.items() if k!='Master'])
    for sc in classes.values():save(sc)
    mix=make('Mix_Meridian',u.SoundMix,u.SoundMixFactory)
    change(mix,duration=-1.0,fade_in_time=.15,fade_out_time=.15)
    save(mix)
    att={}
    for name,radius,fall in [('CloseProp',120,1850),('NPC',100,2100),('Vehicle',350,8700),('LargeIndustrial',650,23000)]:
        a=make('SA_'+name,u.SoundAttenuation,u.SoundAttenuationFactory)
        props=a.get_editor_property('attenuation')
        change(props,attenuate=True,spatialize=True,enable_occlusion=True,occlusion_low_pass_filter_frequency=950.,occlusion_volume_attenuation=.31,occlusion_interpolation_time=.17,attenuation_shape_extents=u.Vector(radius,0,0),falloff_distance=fall)
        change(a,attenuation=props);save(a);att[name]=a
    conc={}
    for name,cap in [('Crowd',5),('Traffic',5),('Footsteps',6),('UI',4)]:
        a=make('SCY_'+name,u.SoundConcurrency,u.SoundConcurrencyFactory)
        props=a.get_editor_property('concurrency')
        change(props,max_count=cap,resolution_rule=u.MaxConcurrentResolutionRule.STOP_QUIETEST,voice_steal_release_time=.045)
        change(a,concurrency=props);save(a);conc[name]=a
    for name,duration in [('Room',.68),('LargeHall',2.05)]:
        f=u.SoundSubmixEffectFactory();f.set_editor_property('sound_effect_submix_preset_class',u.SubmixEffectReverbPreset)
        preset=make('FX_Reverb_'+name,u.SubmixEffectReverbPreset,f)
        settings=preset.get_editor_property('settings')
        change(settings,decay_time=duration,decay_hf_ratio=.72,dry_level=0.,wet_level=1.,reflections_delay=.009 if name=='Room' else .029,late_delay=.014 if name=='Room' else .038)
        change(preset,settings=settings);save(preset)
        sub=make('Submix_Reverb_'+name,u.SoundSubmix,u.SoundSubmixFactory)
        change(sub,submix_effect_chain=[preset]);save(sub)
    for i,name in enumerate(('Asphalt','WoodPier','Sand','Grass','InteriorTile','Metal'),1):
        physical=make('PM_'+name,u.PhysicalMaterial,u.PhysicalMaterialFactoryNew,GAME+'/Surfaces')
        change(physical,surface_type=getattr(u.PhysicalSurface,'SURFACE_TYPE'+str(i)));save(physical)
    for off in range(0,len(edits),24):
        chunk=list(edits)[off:off+24]
        tasks=[]
        for name in chunk:
            edit=edits[name]
            folder=GAME+'/'+edit['category'];path=folder+'/'+name[:-4]
            wave=assets.load_asset(path) if assets.does_asset_exist(path) else None
            if wave and assets.get_metadata_tag(wave,'MeridianPCM')==measured[name]['sha256']:continue
            task=u.AssetImportTask()
            change(task,filename=str(ROOT/edit['category']/name),destination_path=folder,destination_name=name[:-4],automated=True,replace_existing=True,save=False)
            tasks.append(task)
        if tasks:tools.import_asset_tasks(tasks)
        for name in chunk:
            edit=edits[name]
            wave=assets.load_asset(GAME+'/'+edit['category']+'/'+name[:-4])
            if not wave or wave.get_editor_property('num_channels')!=edit['channels']:raise RuntimeError('Missing or channel mismatch: '+name)
            agrp=attenuation(name,edit); cgrp=group(name,edit)
            change(wave,looping=edit['kind']=='Loop',sound_class_object=classes[audio_bus(name,edit)],attenuation_settings=att.get(agrp),
                   concurrency_set={conc[cgrp]} if cgrp else set(),compression_quality=82 if edit['kind']=='Loop' else 76)
            assets.set_metadata_tag(wave,'MeridianPCM',measured[name]['sha256'])
            save(wave)
        u.log('MERIDIAN IMPORT %d/%d'%(min(off+24,len(edits)),len(edits)))
    u.log('MERIDIAN VERIFIED 398 WAVES')


if __name__=='__main__':main()
