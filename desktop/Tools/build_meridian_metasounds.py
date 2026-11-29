"""Build the four Meridian source graphs with the native MetaSound Builder API."""
import unreal as u

BASE='/Game/Audio/MegaIsland'
BUILDER=u.get_engine_subsystem(u.MetaSoundBuilderSubsystem)
EDITOR=u.get_editor_subsystem(u.MetaSoundEditorSubsystem)
LIB=u.EditorAssetLibrary
L=u.MetasoundFrontendLiteralBlueprintAccess


def checked(result,label):
    if isinstance(result,tuple):
        *value,status=result
    else:
        value,status=[],result
    if status!=u.MetaSoundBuilderResult.SUCCEEDED:raise RuntimeError('MetaSound builder failed: '+str(label)+' '+str(status))
    return value[0] if len(value)==1 else value


def wave(category,name):
    obj=LIB.load_asset(BASE+'/'+category+'/SW_'+name)
    if obj is None:raise RuntimeError('Missing wave '+name)
    return obj


class Graph:
    def __init__(self,name,stereo,shot):
        self.name=name
        self.b,self.start,self.finished,self.outputs=checked(BUILDER.create_source_builder(name+'Builder',u.MetaSoundOutputAudioFormat.STEREO if stereo else u.MetaSoundOutputAudioFormat.MONO,shot),name)
        self.count=0

    def node(self,namespace,name,variant=''):
        n=checked(self.b.add_node_by_class_name(u.MetasoundFrontendClassName(namespace=namespace,name=name,variant=variant)),(namespace,name,variant))
        EDITOR.set_node_location(self.b,n,u.Vector2D((self.count%5)*320,(self.count//5)*320))
        self.count+=1
        return n

    def param(self,name,t,value):
        return checked(self.b.add_graph_input_node(name,t,value),name)

    def inlet(self,n,p):
        return checked(self.b.find_node_input_by_name(n,p),p)

    def outlet(self,n,p):
        return checked(self.b.find_node_output_by_name(n,p),p)

    def link(self,src,dst,port=None):
        checked(self.b.connect_nodes(src,self.inlet(dst,port) if port else dst),'connect '+str(port))

    def default(self,n,port,value):
        checked(self.b.set_node_input_default(self.inlet(n,port),value),port)

    def blend(self,t,index,values):
        n=self.node('Crossfade','Trigger Route (%s, %d)'%(t,len(values)),t)
        self.link(index,n,'Crossfade Value')
        for i,v in enumerate(values):
            if isinstance(v,(float,int)):self.default(n,'In '+str(i),L.create_meta_sound_literal_from_float(v))
            else:self.link(v,n,'In '+str(i))
        return self.outlet(n,'Out')

    def player(self,stereo,start,asset,loop=False,pitch=None):
        n=self.node('UE','Wave Player','Stereo' if stereo else 'Mono')
        self.link(start,n,'Play');self.link(asset,n,'Wave Asset')
        if loop:self.default(n,'Loop',L.create_meta_sound_literal_from_boolean(True))
        if pitch:self.link(pitch,n,'Pitch Shift')
        return n

    def asset(self,name,cat,wav):
        return self.param(name,'WaveAsset',L.create_meta_sound_literal_from_object(wave(cat,wav)))

    def value(self,name,default):
        return self.param(name,'Float',L.create_meta_sound_literal_from_float(default))

    def random(self,trig,low,high):
        n=self.node('UE','RandomFloat')
        self.link(trig,n,'Next')
        for port,v in [('Min',low),('Max',high)]:self.default(n,port,L.create_meta_sound_literal_from_float(v))
        return self.outlet(n,'Value')

    def pick(self,node_input,trigger):
        n=self.node('Array','Random Get','WaveAsset:Array')
        self.link(node_input,n,'In Array');self.link(trigger,n,'Next')
        self.default(n,'No Repeats',L.create_meta_sound_literal_from_integer(2))
        self.default(n,'Enable Shared State',L.create_meta_sound_literal_from_boolean(True))
        return self.outlet(n,'On Next'),self.outlet(n,'Value')

    def save(self,bus,concurrency=None,attenuation=None):
        obj=checked(EDITOR.build_to_asset(self.b,'Sailing Simulator Pro',self.name,BASE+'/MetaSounds'),self.name)
        path=BASE+'/MetaSounds/'+self.name
        obj=LIB.load_asset(path)
        obj.set_editor_property('sound_class_object',LIB.load_asset(BASE+'/Routing/SC_'+bus))
        if concurrency:obj.set_editor_property('concurrency_set',{LIB.load_asset(BASE+'/Routing/SCY_'+concurrency)})
        if attenuation:obj.set_editor_property('attenuation_settings',LIB.load_asset(BASE+'/Routing/SA_'+attenuation))
        LIB.save_loaded_asset(obj)
        u.log('MERIDIAN GRAPH '+self.name+' '+str(self.count)+' operators')


def steps():
    g=Graph('MS_Footstep_Surface',False,True)
    mats=('Asphalt','WoodPier','Sand','Grass','InteriorTile','Metal')
    sel=g.node('UE','Trigger Select (6)')
    g.link(g.start,sel,'In');g.link(g.param('SurfaceType','Int32',L.create_meta_sound_literal_from_integer(0)),sel,'Index')
    mixer=g.node('AudioMixer','Audio Mixer (Mono, 6)')
    done=g.node('TriggerAny','Trigger Any (6)')
    gain=g.random(g.start,.90,1.10)
    pitch=g.random(g.start,-1.07,1.01)
    for i,surf in enumerate(mats):
        sounds=[wave('Footsteps','Step_%s_%02d'%(surf,j)) for j in range(1,7)]
        bank=g.param(surf,'WaveAsset:Array',L.create_meta_sound_literal_from_object_array(sounds))
        trigger,choice=g.pick(bank,g.outlet(sel,'Out '+str(i)))
        player=g.player(False,trigger,choice,pitch=pitch)
        g.link(g.outlet(player,'Out Mono'),mixer,'In '+str(i));g.link(gain,mixer,'Gain '+str(i))
        g.link(g.outlet(player,'On Finished'),done,'In '+str(i))
    g.link(g.outlet(mixer,'Out'),g.outputs[0]);g.link(g.outlet(done,'Out'),g.finished)
    g.save('SFX','Footsteps','CloseProp')


def engine():
    g=Graph('MS_Vehicle_Engine',False,False)
    rpm=g.value('RPM',.0);throttle=g.value('Throttle',.0)
    # Normalized RPM spans the three recordings. Throttle under load raises
    # pitch within each band before the next recording takes over.
    shift=g.blend('Float',throttle,[-1.2,2.35])
    tracks=[]
    for layer in ('Idle','Low','High'):
        a=g.asset(layer,'Vehicles','Engine_Sport_'+layer+'_Loop')
        n=g.player(False,g.start,a,loop=True,pitch=shift)
        tracks.append(g.outlet(n,'Out Mono'))
    g.link(g.blend('Audio',rpm,tracks),g.outputs[0]);g.save('Vehicles','Traffic','Vehicle')


def zone():
    g=Graph('MS_Zone_Ambience',True,False)
    night=g.value('Night',0.);district=g.value('DistrictBlend',0.)
    beds=[]
    for slot,dist in [('A','Downtown'),('B','CargoPort')]:
        sides=[]
        for time in ('Day','Night'):
            a=g.asset(slot+time,'Ambience','Amb_'+dist+'_'+time+'_Loop')
            sides.append(g.player(True,g.start,a,loop=True))
        beds.append([g.blend('Audio',night,[g.outlet(n,'Out '+ch) for n in sides]) for ch in ('Left','Right')])
    trigger=g.node('UE','TriggerRepeat')
    g.link(g.start,trigger,'Start')
    period=g.param('AccentPeriod','Time',L.create_meta_sound_literal_from_float(53.))
    g.link(period,trigger,'Period')
    accents=g.param('Accents','WaveAsset:Array',L.create_meta_sound_literal_from_object_array([wave('Spatial','Pos_BrakeDistant_%02d'%i) for i in range(1,4)]))
    trig,choice=g.pick(accents,g.outlet(trigger,'RepeatOut'));p=g.player(False,trig,choice)
    mix=g.node('AudioMixer','Audio Mixer (Stereo, 2)')
    for c,suffix in enumerate(('L','R')):
        g.link(g.blend('Audio',district,[beds[0][c],beds[1][c]]),mix,'In 0 '+suffix)
        g.link(g.outlet(p,'Out Mono'),mix,'In 1 '+suffix)
        g.link(g.outlet(mix,'Out '+suffix),g.outputs[c])
    g.default(mix,'Gain 1',L.create_meta_sound_literal_from_float(.075))
    g.save('Ambience')


def feedback():
    g=Graph('MS_UI_Feedback',True,True)
    a=g.asset('Feedback','UI_Economy','UI_Click_01')
    p=g.player(True,g.start,a,pitch=g.random(g.start,-.38,.38))
    for c,ch in enumerate(('Left','Right')):g.link(g.outlet(p,'Out '+ch),g.outputs[c])
    g.link(g.outlet(p,'On Finished'),g.finished);g.save('UI','UI')


for build in (steps,engine,zone,feedback):build()
