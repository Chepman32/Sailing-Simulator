"""Import Meridian Island's baked terrain, PBR models and water material in Unreal Editor."""

import json
import os
from pathlib import Path
import re
import sys

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
PILOT_HOUSE_STAGE = os.environ.get("SAILING_PILOT_HOUSE_STAGE")
if not PILOT_HOUSE_STAGE:
    import coastal_materials as mat
    import world_surfaces as surfaces
    import meridian_facades
    from meridian_skyline import bay_buildings, towers
    from world_surface_bindings import BUILDING_FINISHES, STREETS

DESKTOP = Path(__file__).resolve().parents[1]
WORK = DESKTOP / "Saved/MegaIsland"
ROOT = "/Game/MegaIsland"
ASSETS = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EDIT = unreal.MaterialEditingLibrary
PROP = unreal.MaterialProperty
MOVING_HULLS = {"Buggy", "Bus", "Car", "Launch", "Offroad", "Scooter", "Taxi", "Van", "Workboat", "Submersible"}


def settings(obj, **values):
    for key,value in values.items():
        obj.set_editor_property(key,value)


def save(asset):
    if not ASSETS.save_loaded_asset(asset,only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {asset.get_path_name()}")


def fit_vehicle_collision(mesh):
    """Give moving vehicles a closed Chaos body from their actual geometry."""
    editor = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    body = mesh.get_editor_property("body_setup")
    mode = unreal.CollisionTraceFlag.CTF_USE_SIMPLE_AS_COMPLEX
    if body.get_editor_property("collision_trace_flag") == mode and editor.get_convex_collision_count(mesh) > 0:
        return False
    if not editor.set_convex_decomposition_collisions(mesh, 6, 24, 100000) or editor.get_convex_collision_count(mesh) < 1:
        raise RuntimeError(f"Could not fit a moving hull to {mesh.get_path_name()}")
    mesh.get_editor_property("body_setup").set_editor_property("collision_trace_flag", mode)
    return True


def material(name):
    path = f"{ROOT}/Materials/{name}"
    if ASSETS.does_asset_exist(path):
        asset = ASSETS.load_asset(path)
        unreal.CoralMaterialAuthoring.reset_graph(asset)
    else:
        asset = TOOLS.create_asset(name,f"{ROOT}/Materials",unreal.Material,unreal.MaterialFactoryNew())
    return asset


def finish(asset, *, skeletal=False):
    surfaces.apply(asset)
    for flag in (unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH if skeletal else
                 unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,):
        EDIT.set_material_usage(asset,flag)
    EDIT.recompile_material(asset)
    save(asset)
    return asset


def texture(file, kind):
    name = Path(file).stem
    path = f"{ROOT}/Textures/{name}"
    if not ASSETS.does_asset_exist(path):
        task = unreal.AssetImportTask()
        settings(task,filename=str(WORK/file),destination_path=f"{ROOT}/Textures",automated=True,save=False)
        TOOLS.import_asset_tasks([task])
        if not task.get_objects():
            raise RuntimeError(f"Could not import {file}")
    asset = ASSETS.load_asset(path)
    settings(asset,srgb=kind=="color",max_texture_size=4096)
    if kind == "normal":
        settings(asset,compression_settings=unreal.TextureCompressionSettings.TC_NORMALMAP,flip_green_channel=True)
    save(asset)
    return asset


def surface(name, desc, skeletal=False):
    asset = material(name)
    profile = BUILDING_FINISHES.get(name.removeprefix("M_"))
    if profile:
        meridian_facades.mapped_finish(asset,dict(desc,finish=profile),texture)
        return finish(asset)
    if "opacity" in desc:
        settings(asset,blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT,
                 translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
        mat.assign(mat.number(asset,desc["opacity"]),PROP.MP_OPACITY)
    inputs = {role:texture(desc[role],role) for role in ("color","normal","roughness_map") if role in desc}
    samples = mat.texture_nodes(asset,{("roughness" if role=="roughness_map" else role):tex for role,tex in inputs.items()})
    if "color" in samples and "uv_scale" in desc:
        uv=mat.expression(asset,unreal.MaterialExpressionTextureCoordinate)
        transformed=mat.shader(asset,"return UV*Scale.xy+Offset.xy;",
            {"UV":uv,"Scale":mat.number(asset,(*desc["uv_scale"],0.)),
             "Offset":mat.number(asset,(*desc["uv_offset"],0.))},mat.OUTPUT.CMOT_FLOAT2)
        mat.link(transformed,samples["color"],"UVs")
    tint = tuple(desc["tint"])
    color = mat.number(asset,tint)
    if "color" in samples:
        color=mat.shader(asset,"return Pigment*Tint;",{"Pigment":samples["color"],"Tint":color},mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(color,PROP.MP_BASE_COLOR)
    if "normal" in samples:
        mat.assign(samples["normal"],PROP.MP_NORMAL)
    if "roughness" in samples:
        for channel,factor,prop in (("G","roughness",PROP.MP_ROUGHNESS),("B","metal",PROP.MP_METALLIC)):
            value=mat.shader(asset,"return Value*Scale;",{"Value":(samples["roughness"],channel),
                             "Scale":mat.number(asset,desc[factor])},mat.OUTPUT.CMOT_FLOAT1)
            mat.assign(value,prop)
    else:
        mat.assign(mat.number(asset,desc["roughness"],150),PROP.MP_ROUGHNESS)
        mat.assign(mat.number(asset,desc["metal"],300),PROP.MP_METALLIC)
    return finish(asset,skeletal=skeletal)


def street_surface(asset, name, world, samples=None):
    if samples is None:
        source = STREETS[name]
        samples = surfaces.street_samples(asset,source,world)
        packed = surfaces.record(source)["maps"]["surface"]["channel"] == "arm"
    else:
        packed = True
    channel = "G" if packed else "R"
    if name in ("Asphalt","Paving","Roadway","Sidewalk"):
        rain=mat.parameter(asset,"RainAmount",0.)
        wet=mat.parameter(asset,"RainFilm",0.)
        film=mat.shader(asset,"""
            struct Depressions {
                float hash(float2 v) {
                    float3 q=frac(v.xyx*float3(.1031,.1030,.0973));
                    q+=dot(q,q.yzx+33.33);
                    return frac((q.x+q.y)*q.z);
                }
                float height(float2 p) {
                    float2 i=floor(p), f=frac(p);
                    f=f*f*(3.-2.*f);
                    return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
                                lerp(hash(i+float2(0,1)),hash(i+1),f.x),f.y);
                }
            };
            Depressions ground;
            float3 p=World*.01;
            float terrain=.62*ground.height(p.xy*.37)+.28*ground.height(p.xy*.93+17.)+.10*Grain;
            float3 normal=cross(ddx(p),ddy(p));
            float grade=length(normal.xy)/max(1.e-8,abs(normal.z));
            float collect=1.-smoothstep(.045,.145,grade);
            float depth=.15+.43*Wet-terrain;
            float edge=clamp(fwidth(depth),.008,.065);
            return Wet*collect*smoothstep(-edge,.095+edge,depth);
            """,{"World":world,"Wet":wet,"Grain":(samples["roughness"],channel)},mat.OUTPUT.CMOT_FLOAT1)
        clock=mat.expression(asset,unreal.MaterialExpressionTime)
        ripples=mat.shader(asset,"""
            float2 p=World.xy*.020;
            float visible=1.-smoothstep(.034,.165,max(fwidth(p.x),fwidth(p.y)));
            float2 rings=0.;
            [unroll] for (int i=0;i<2;++i) {
                float2 grid=p+float(i)*float2(.47,.53);
                float2 cell=floor(grid);
                float seed=frac(dot(frac(cell*float2(.1031,.0973)),float2(19.19,41.73)));
                float2 delta=frac(grid)-(.31+.38*frac((seed+.07)*float2(43.12,88.92)));
                float r=length(delta);
                float t=frac(T*(1.38+seed*.63)+seed*77.+.39*i);
                float band=(r-.31*t)*55.;
                float pulse=sin(band)*exp(-abs(band)*.32)*(1.-t)*(1.-t)*smoothstep(.025,.16,t);
                rings+=pulse*delta/max(.028,r);
            }
            return normalize(float3(N.xy*(1.-.87*Film)+.16*Rain*Film*visible*rings,max(.24,N.z)));
            """,{"World":world,"T":clock,"N":samples["normal"],"Rain":rain,"Film":film},mat.OUTPUT.CMOT_FLOAT3)
        mat.assign(ripples,PROP.MP_NORMAL)
        mat.assign(mat.shader(asset,"return Base*(1.-Wet*.18-Film*.19);",
            {"Base":samples["color"],"Wet":wet,"Film":film},mat.OUTPUT.CMOT_FLOAT3),PROP.MP_BASE_COLOR)
        mat.assign(mat.shader(asset,"return lerp(clamp(R*(1.-Wet*.20),.36,.96),.118+.076*Rain+.045*R,Film);",
            {"R":(samples["roughness"],channel),"Wet":wet,"Film":film,"Rain":rain},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
        mat.assign(mat.shader(asset,"return lerp(.36,.255,Film);",{"Film":film},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_SPECULAR)
        mat.assign(mat.number(asset,0.),PROP.MP_METALLIC)
    elif name=="Timber":
        # Pile feet and deck boards share colour, grain and the same rain film.
        film=mat.shader(asset,"""
            float3 n=cross(ddx(P),ddy(P));
            float level=abs(n.z)*rsqrt(max(dot(n,n),1.e-10));
            float tide=1.-smoothstep(8.,94.,P.z+18.*(Grain-.5));
            float grainPores=smoothstep(.25,.80,Grain);
            float runoff=lerp(.28+.48*M.y,.84+.16*grainPores,level*level);
            float wet=max(tide,M.z*runoff);
            float algae=tide*smoothstep(.22,.76,M.x+.18*Grain);
            float bleach=smoothstep(.44,.85,M.x+.17*grainPores)*(1.-tide);
            return float3(wet,algae,bleach);
            """,{"P":world,"M":mat.weathering(asset),"Grain":(samples["roughness"],channel)},mat.OUTPUT.CMOT_FLOAT3)
        mat.assign(mat.shader(asset,"""
            float grey=dot(Base,float3(.213,.715,.072));
            float3 wood=clamp(lerp(Base,grey*1.18,.38*Film.z),.012,.69)*(1.-.36*Film.x);
            return wood*lerp(1.,float3(.55,.76,.46),Film.y);
            """,{"Base":samples["color"],"Film":film},mat.OUTPUT.CMOT_FLOAT3),PROP.MP_BASE_COLOR)
        mat.assign(samples["normal"],PROP.MP_NORMAL)
        mat.assign(mat.shader(asset,"return lerp(clamp(Dry+.08*Film.z,.43,.91),.18+.16*Dry,Film.x);",
            {"Dry":(samples["roughness"],channel),"Film":film},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
        mat.assign(mat.number(asset,.43),PROP.MP_SPECULAR)
    else:
        mat.assign(samples["color"],PROP.MP_BASE_COLOR)
        mat.assign(samples["normal"],PROP.MP_NORMAL)
        mat.assign(samples["roughness"],PROP.MP_ROUGHNESS,channel)
    if packed:
        mat.assign(samples["roughness"],PROP.MP_AMBIENT_OCCLUSION,"R")
        if name not in ("Asphalt","Paving"):
            mat.assign(samples["roughness"],PROP.MP_METALLIC,"B")


def harbour_particles():
    asset=material("M_HarbourParticles")
    settings(asset,shading_model=unreal.MaterialShadingModel.MSM_UNLIT,
             blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT,two_sided=True)
    uv=mat.expression(asset,unreal.MaterialExpressionTextureCoordinate)
    vertex=mat.expression(asset,unreal.MaterialExpressionVertexColor)
    light=unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround
    effect=mat.shader(asset,"""
        struct Billows {
            float hash(float2 p) {
                float3 v=frac(float3(p.xyx)*float3(.1031,.1030,.0973));
                v+=dot(v,v.yzx+33.33);
                return frac((v.x+v.y)*v.z);
            }
            float n(float2 p) {
                float2 i=floor(p), f=frac(p); f=f*f*(3.-2.*f);
                return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),lerp(hash(i+float2(0,1)),hash(i+1.),f.x),f.y);
            }
            float fbm(float2 p) {return .57*n(p)+.28*n(p*2.08+3.7)+.15*n(p*4.27-2.1);}
        };
        Billows b;
        float2 p=UV*2.-1.;
        float h=1.-UV.y;
        float type=floor(Type*6.+.5);
        float r=length(p);
        float3 day=max(float3(.2,.26,.36),Sun+Moon);
        float2 flow=float2(Seed*73.-Age*.37,Seed*31.+Age*1.8);
        float grain=b.fbm(p*2.45+flow);
        float a=0;
        float3 rgb=0;
        if (type<2.5) {
            float2 curl=float2(b.n(p*2.1+flow+1.7),b.n(p*2.1+flow-3.2))-.5;
            float body=1.-length(p+curl*.45)-(.57-grain)*.76;
            a=smoothstep(.03,.49,body)*(.36+.64*grain);
            float edge=1.-smoothstep(.04,.32,abs(body-.27));
            float side=saturate(.52-p.x*.23-p.y*.26+(grain-.5)*.85);
            float3 tone=type<.5 ? lerp(float3(.005,.007,.009),float3(.037,.043,.048),side) :
                 type<1.5 ? lerp(float3(.055,.036,.021),float3(.20,.14,.083),side) :
                            lerp(float3(.12,.18,.22),float3(.33,.38,.39),side);
            rgb=day*(tone*(.65+.35*grain)+.005*edge);
        } else if (type<3.5) {
            float2 draft=float2(p.x*3.7+Seed*41.,h*5.4-Age*5.5);
            float folds=b.fbm(draft);
            float curl=b.n(float2(h*5.7-Age*3.6,Seed*79.))-.5;
            float x=p.x+curl*(.18+.72*h)+.11*sin(h*9.+Seed*32.)*h;
            float width=(.32+.43*sin(h*3.14))*(1.-h)+.035;
            float contour=width-abs(x)+(folds-.52)*(.21+.44*h);
            float tip=1.-smoothstep(.68,.95,h+(folds-.48)*.36);
            a=smoothstep(-.08,.15,contour)*smoothstep(0.,.085,h)*tip;
            float heat=saturate(.14+contour*1.2+(folds-.5)*.66-h*.46);
            rgb=lerp(float3(1150.,39.,3.),float3(6600.,1500.,93.),smoothstep(.06,.68,heat));
            rgb=lerp(rgb,float3(10300.,5140.,690.),smoothstep(.67,.98,heat));
        } else if (type<4.5) {
            a=exp(-p.x*p.x*22.)*saturate(1.-abs(p.y))*(1.-Age*.55);
            rgb=lerp(float3(18300.,7400.,850.),float3(4800.,430.,32.),Age);
        } else if (type<5.5) {
            float rim=abs(r-(.28+.58*Age));
            float jag=.025*sin(atan2(p.y,p.x)*11.+Seed*24.)*(1.-Age);
            a=(1.-smoothstep(.018,.085,abs(rim+jag)))*smoothstep(0.,.13,Age)*(1.-Age);
            rgb=day*float3(.27,.32,.36);
        } else {
            a=exp(-11.*r*r)+.37*exp(-abs(p.x)*24.-abs(p.y)*3.)+.16*exp(-abs(p.y)*31.-abs(p.x)*3.);
            a=saturate(a)*(1.-smoothstep(.78,1.,r));
            rgb=float3(18700.,28600.,54000.);
        }
        return float4(rgb,saturate(a*Opacity*Contact));
        """,{"UV":uv,"Type":(vertex,"R"),"Age":(vertex,"B"),"Seed":(vertex,"G"),"Opacity":(vertex,"A"),
             "Contact":mat.expression(asset,unreal.MaterialExpressionDepthFade,fade_distance_default=6.),
             "Sun":mat.expression(asset,light),"Moon":mat.expression(asset,light,light_index=1)},mat.OUTPUT.CMOT_FLOAT4)
    mat.assign(effect,PROP.MP_EMISSIVE_COLOR)
    mat.assign(mat.shader(asset,"return Pixel.a;",{"Pixel":effect},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_OPACITY)
    mat.save(asset)


def brazier_coals():
    asset=material("M_BrazierCoals")
    world=mat.expression(asset,unreal.MaterialExpressionWorldPosition)
    clock=mat.expression(asset,unreal.MaterialExpressionTime)
    embers=mat.shader(asset,"""
        float3 p=frac(P/2048.)*2048.;
        float2 joint=float2(p.x+p.z*.38,p.y+p.z*.69)*.13;
        joint+=.21*sin(joint.yx*2.6)+.08*sin(joint.yx*6.7);
        float2 seam=.5-abs(frac(joint)-.5);
        float crack=1.-smoothstep(.015,.088,min(seam.x,seam.y));
        float sector=sin(dot(floor(joint),float2(17.1,9.7)));
        float breath=.76+.19*sin(T*2.2+sector*8.0)+.05*sin(T*5.1+sector);
        float coal=saturate(.37+.40*sector+.17*cos(joint.x*5.+joint.y));
        return (crack*(.36+coal*.64)+pow(coal,5.)*.18)*breath;
        """,{"P":world,"T":clock},mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(mat.shader(asset,"return lerp(float3(.021,.015,.012),float3(.087,.067,.055),Glow);",
                          {"Glow":embers},mat.OUTPUT.CMOT_FLOAT3),PROP.MP_BASE_COLOR)
    mat.assign(mat.shader(asset,"return float3(1380.,155.,9.)*Glow*Glow;",
                          {"Glow":embers},mat.OUTPUT.CMOT_FLOAT3),PROP.MP_EMISSIVE_COLOR)
    mat.assign(mat.number(asset,.96),PROP.MP_ROUGHNESS)
    finish(asset)


def freight_apron():
    asset=material("M_Apron")
    textures={role:texture(file,role) for role,file in (("color","Apron_base_color.png"),
              ("normal","Apron_normal_gl.png"),("roughness","Apron_orm.png"))}
    nodes=mat.texture_nodes(asset,textures)
    mat.assign(nodes["color"],PROP.MP_BASE_COLOR)
    mat.assign(nodes["normal"],PROP.MP_NORMAL)
    mat.assign(nodes["roughness"],PROP.MP_ROUGHNESS,"G")
    mat.assign(nodes["roughness"],PROP.MP_AMBIENT_OCCLUSION,"R")
    finish(asset)


def city_materials(only=None):
    if only is None or "Window" in only:
        glass = material("M_Window")
        meridian_facades.window(glass)
        finish(glass)
    palette = {
        "Concrete":((.51,.49,.42),.68,0), "Stucco":((.66,.63,.52),.76,0),
        "Coral":((.52,.24,.16),.72,0), "Blue":((.12,.32,.41),.61,0),
        "Asphalt":((.058,.066,.067),.91,0), "Paving":((.32,.30,.26),.84,0),
        "Marble":((.50,.54,.55),.32,0), "Timber":((.24,.133,.065),.63,0),
        "Rail":((.075,.098,.102),.38,0),
        "White":((.86,.82,.74),.63,0), "Yellow":((.78,.44,.069),.62,0),
        "Olive":((.25,.32,.20),.76,0), "Brick":((.36,.139,.098),.75,0),
    }
    for name,(color,rough,metal) in palette.items():
        if only is not None and name not in only:
            continue
        asset = material(f"M_{name}")
        world = mat.expression(asset,unreal.MaterialExpressionWorldPosition)
        if name in STREETS:
            street_surface(asset,name,world)
            finish(asset)
            continue
        code = """
            float3 p=World*.01;
            float fade=saturate(1.-length(fwidth(p))*12.);
            return Finish*(1.+.045*fade*sin(dot(floor(p*27.),float3(9.17,13.21,25.14))));
            """
        base = mat.shader(asset,code,{"World":world,"Finish":mat.number(asset,color)},mat.OUTPUT.CMOT_FLOAT3)
        metallic=mat.number(asset,metal) if name!="Rail" else None
        if name in ("Rail","Concrete"):
            # Retain the measured microstructure added by finish() downstream.
            masks=mat.weathering(asset)
            rail=mat.number(asset,float(name=="Rail"))
            age=mat.shader(asset,"""
                float splash=1.-smoothstep(20.,135.,P.z+M.x*24.);
                float3 n=cross(ddx(P),ddy(P));
                float level=abs(n.z)*rsqrt(max(dot(n,n),1.e-10));
                float streak=M.y*(1.-level);
                float dirt=saturate(streak*.40+splash*.43+.26*M.x);
                float rust=smoothstep(.43,.82,dirt)*Rail;
                float film=M.z*lerp(.32+.62*streak,1.,level*level);
                return float3(dirt,rust,max(film,splash));
                """,{"P":world,"M":masks,"Rail":rail},mat.OUTPUT.CMOT_FLOAT3)
            base=mat.shader(asset,"""
                float3 dry=lerp(C*(1.-.24*Age.x),float3(.21,.068,.021),Age.y);
                return dry*(1.-.24*Age.z);
                """,{"C":base,"Age":age},mat.OUTPUT.CMOT_FLOAT3)
            mat.assign(mat.shader(asset,"return lerp(Dry+.10*Age.x+.23*Age.y,.24+.14*Age.y,Age.z);",
                       {"Dry":mat.number(asset,rough),"Age":age},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
            mat.assign(mat.number(asset,.46),PROP.MP_SPECULAR)
            if name=="Rail":
                # Expose steel where runoff has removed the coating. Oxide is dielectric.
                exposed=mat.shader(asset,"return smoothstep(.68,.95,M.y)*(1.-Age.y);",
                    {"M":masks,"Age":age},mat.OUTPUT.CMOT_FLOAT1)
                metallic=mat.shader(asset,"return .96*Bare;",{"Bare":exposed},mat.OUTPUT.CMOT_FLOAT1)
                base=mat.shader(asset,"return lerp(Paint,float3(.50,.52,.53),Bare);",
                    {"Paint":base,"Bare":exposed},mat.OUTPUT.CMOT_FLOAT3)
        else:
            mat.assign(mat.number(asset,rough),PROP.MP_ROUGHNESS)
        mat.assign(base,PROP.MP_BASE_COLOR)
        mat.assign(metallic,PROP.MP_METALLIC)
        finish(asset)
    if only is not None:
        return
    for name,color in {"Warm":(1.,.56,.24),"Red":(1.,.04,.023),"Green":(.025,.75,.28)}.items():
        asset = material(f"M_Light{name}")
        mat.assign(mat.number(asset,color),PROP.MP_BASE_COLOR)
        intensity=mat.parameter(asset,"Intensity",0.2)
        light=mat.shader(asset,"return Color*Strength;",{"Color":mat.number(asset,color),"Strength":intensity},mat.OUTPUT.CMOT_FLOAT3)
        mat.assign(light,PROP.MP_EMISSIVE_COLOR)
        finish(asset)
    return island_ground()


def island_ground():
    asset = material("M_Ground")
    paint = mat.expression(asset,unreal.MaterialExpressionVertexColor)
    world = surfaces.position(asset)
    channels = {}
    grass_scale=1./surfaces.record("grass_ground")["tile_cm"]
    for label,source,scale in (("Beach","aerial_beach_01",.0014),("Stone","rock_face",.0007),
                               ("Grass","grass_ground",grass_scale)):
        uv = mat.shader(asset,"return (P.xy+P.z*float2(.27,.42))*Scale;",
                        {"P":world,"Scale":mat.number(asset,scale)},mat.OUTPUT.CMOT_FLOAT2)
        channels[label] = {role:surfaces.sample(asset,source,role,uv) for role in ("color","surface","normal")}
        if label=="Grass":
            for node in channels[label].values():
                node.set_editor_property("automatic_view_mip_bias",False)
            grass_detail=mat.shader(asset,"""
                float2 footprint=fwidth(UV);
                return 1.-smoothstep(.22,1.15,max(footprint.x,footprint.y));
                """,{"UV":uv},mat.OUTPUT.CMOT_FLOAT1)
    def layer(role):
        return {label:nodes[role] for label,nodes in channels.items()}
    terrain_normal=surfaces.vector_space(asset,mat.number(asset,(0.,0.,1.)),True)
    cover=mat.shader(asset,"""
        float2 m=P.xy*.01;
        float2 q=m+2.1*float2(sin(m.y*.052),cos(m.x*.071));
        float pockets=.5+.22*sin(q.x*.047+q.y*.019)+.15*cos(q.y*.096-q.x*.023)+.11*sin(q.x*.14+q.y*.08);
        float ledge=1.-smoothstep(.59,.89,abs(normalize(N).z));
        float rock=saturate(Paint.r*(.07+.64*ledge+.32*smoothstep(.60,.92,pockets)));
        return float3(saturate(Paint.g*1.92),rock,pockets);
        """,{"P":world,"Paint":paint,"N":terrain_normal},mat.OUTPUT.CMOT_FLOAT3)
    base = mat.shader(asset,"""
        float3 sand = Beach*float3(.96,.91,.73)*lerp(.74,1.12,smoothstep(-500.,120.,P.z));
        float2 m=P.xy*.01;
        float city=(1.-smoothstep(23.,68.,P.z*.01))*smoothstep(2.5,4.3,P.z*.01);
        float blade=lerp(.124,dot(Grass,float3(.24,.61,.15)),Detail);
        float3 meadow=lerp(float3(.034,.069,.022),float3(.064,.109,.036),Cover.z);
        float3 lawn=lerp(float3(.023,.056,.018),float3(.047,.096,.028),Cover.z);
        float stripe=sin(dot(m,float2(1.33,.24)));
        float mow=1.+.085*stripe*(1.-smoothstep(.4,1.5,fwidth(stripe)))*city;
        float2 q=m+1.67*float2(cos(m.y*.31),sin(m.x*.20));
        float worn=smoothstep(.40,.87,.46+.22*sin(q.x*.36+q.y*.33)+.19*cos(q.x*.59-q.y*.47)+.10*sin(q.x*1.27+q.y*.89));
        float3 grass=lerp(lerp(meadow,lawn,city)*mow,float3(.082,.059,.031),.39*worn);
        float3 individual=clamp(Grass/float3(.104,.130,.056),.42,1.67);
        grass*=lerp(1.,individual,.61*Detail)*lerp(.74,1.22,saturate(blade*5.1));
        return lerp(lerp(sand,grass,Cover.x),Stone*float3(.74,.78,.72),Cover.y);
        """,{"P":world,"Cover":cover,"Detail":grass_detail,**layer("color")},mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(base,PROP.MP_BASE_COLOR)
    mat.assign(mat.shader(asset,"return lerp(.34,.18,Cover.x);",{"Cover":cover},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_SPECULAR)
    mat.assign(mat.shader(asset,"return lerp(lerp(Beach.r,lerp(.939,Grass.g,Detail),Cover.x),Stone.r,Cover.y);",
                          {"Cover":cover,"Detail":grass_detail,**layer("surface")},mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    mat.assign(mat.shader(asset,"""
        float3 turf=normalize(lerp(float3(0.,0.,1.),Grass,Detail*.72));
        return normalize(lerp(lerp(Beach,turf,Cover.x),Stone,Cover.y));
        """,{"Cover":cover,"Detail":grass_detail,**layer("normal")},mat.OUTPUT.CMOT_FLOAT3),PROP.MP_NORMAL)
    return finish(asset)


def people_surface_path(mesh, slot):
    # Match the per-resident slots authored by import_island_cast.finish.
    # The surface pass and its verifier must address the same package.
    if mesh.get_path_name().startswith(f"{ROOT}/People/Island/SK_"):
        section=str(slot.get_editor_property("imported_material_slot_name"))
        name=mesh.get_name().removeprefix("SK_")
        return f"{ROOT}/People/Island/Materials/M_{name}_{section}"
    key=str(slot.get_editor_property("material_slot_name"))
    # The street atlas combines clothing and skin. Only hair has a separate atlas.
    if mesh.get_name().startswith("SK_Street") or mesh.get_name()=="SK_Beagle":
        return f"{ROOT}/People/Street/Materials/M_{key.removesuffix('Clothes')}"
    return f"{ROOT}/Materials/M_{key.lower()}"


def bind_people(mesh):
    slots=list(mesh.get_editor_property("materials"))
    changed=False
    for index, slot in enumerate(slots):
        path=people_surface_path(mesh,slot)
        if not ASSETS.does_asset_exist(path):
            raise RuntimeError(f"No authored material {path} for {mesh.get_name()}")
        surface=ASSETS.load_asset(path)
        if slot.get_editor_property("material_interface") != surface:
            slot.set_editor_property("material_interface",surface)
            slots[index]=slot
            changed=True
    if changed:
        mesh.set_editor_property("materials",slots)
    return changed


SKY_MATERIALS = {}

def skyline_material(key, desc, texture_loader=texture):
    if key not in SKY_MATERIALS:
        asset = material("M_" + key)
        meridian_facades.author(asset,key,desc,texture_loader)
        EDIT.set_material_usage(asset,unreal.MaterialUsage.MATUSAGE_NANITE)
        SKY_MATERIALS[key] = finish(asset)
    return SKY_MATERIALS[key]


def import_model(name, zone, desc=None, terrain=None):
    skyline = name.startswith(("Sky_","Bay_"))
    skeletal = desc and desc["animated"]
    path = f"{ROOT}/{zone}"
    target = f"{path}/{'SK' if skeletal else 'SM'}_{name}"
    refresh_list = os.environ.get("SAILING_REIMPORT_MERIDIAN", "").split(",")
    refresh = "1" in refresh_list or name in refresh_list or (terrain is not None and "Terrain" in refresh_list)
    if not refresh and ASSETS.does_asset_exist(target):
        if desc and os.environ.get("SAILING_REBUILD_MERIDIAN_SURFACES")=="1":
            for key, parameters in desc["materials"].items():
                if skyline:
                    skyline_material("sky_curtain_aqua" if name=="Sky_Twisted" and key=="sky_curtain_green" else key,parameters)
                else:
                    surface(f"M_{key}",parameters,skeletal=bool(skeletal))
        if name in MOVING_HULLS:
            mesh=ASSETS.load_asset(target)
            if fit_vehicle_collision(mesh):
                save(mesh)
        if skeletal:
            mesh=ASSETS.load_asset(target)
            if bind_people(mesh):
                save(mesh)
        return
    ui = unreal.FbxImportUI()
    settings(ui,import_as_skeletal=bool(skeletal),import_mesh=True,import_materials=False,import_textures=False,
             import_animations=False,automated_import_should_detect_type=False,
             mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH if skeletal else unreal.FBXImportType.FBXIT_STATIC_MESH)
    if skeletal:
        settings(ui.skeletal_mesh_import_data,import_morph_targets=False,convert_scene=True,convert_scene_unit=True,
                 normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    else:
        settings(ui.static_mesh_import_data,combine_meshes=True,auto_generate_collision=False,
                 generate_lightmap_u_vs=False,convert_scene=True,convert_scene_unit=True,
                 build_nanite=skyline,vertex_color_import_option=unreal.VertexColorImportOption.REPLACE,
                 normal_import_method=(unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS if skyline
                                       else unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS))
    task = unreal.AssetImportTask()
    settings(task,filename=str(WORK/f"{name}.fbx"),destination_path=path,destination_name=target.rsplit('/',1)[1],
             factory=unreal.FbxFactory(),options=ui,automated=True,replace_existing=refresh,
             replace_existing_settings=True,save=bool(skeletal))
    TOOLS.import_asset_tasks([task])
    assets = task.get_objects()
    mesh_type = unreal.SkeletalMesh if skeletal else unreal.StaticMesh
    mesh = next((item for item in assets if isinstance(item,mesh_type)),None)
    if mesh is None:
        raise RuntimeError(f"Missing imported mesh {name}")
    if mesh.get_name() != target.rsplit('/',1)[1] and not ASSETS.rename_loaded_asset(mesh,target):
        raise RuntimeError(f"Could not rename {mesh.get_path_name()} to {target}")
    if terrain:
        mesh.set_material(0,terrain)
        settings(mesh.get_editor_property("body_setup"),collision_trace_flag=unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
    else:
        slots = mesh.get_editor_property("materials" if skeletal else "static_materials")
        skyline_finishes = []
        for index,slot in enumerate(slots):
            key = str(slot.get_editor_property("imported_material_slot_name")).lower()
            key = re.sub(r"_ncl\d*_\d+$","",key)
            if key not in desc["materials"]:
                if skyline or name.startswith("Marina"):
                    raise RuntimeError(f"Unassigned finish {name} / {key}")
                unreal.log_warning(f"No PBR parameters for {name} slot {key}")
                continue
            if skyline:
                finish_key = "sky_curtain_aqua" if name=="Sky_Twisted" and key=="sky_curtain_green" else key
                asset = skyline_material(finish_key,desc["materials"][key])
                skyline_finishes.append(asset)
            else:
                mapped = desc["materials"][key]
                asset = ASSETS.load_asset(f"{ROOT}/Materials/{mapped['asset']}") if "asset" in mapped else surface(
                    f"M_{key}",mapped,skeletal=bool(skeletal))
                if not asset:
                    raise RuntimeError(f"Missing material for {name} / {key}")
            if not skeletal and not skyline:
                mesh.set_material(index,asset)
        if skeletal:
            bind_people(mesh)
        # At the scale of a midrise, a 128-voxel distance field resolves the
        # silhouette. Full Nanite geometry supplies the finer balcony shadows.
        if skyline and not unreal.CoralMaterialAuthoring.build_skyline_mesh(
                mesh,skyline_finishes,1.0 if name.startswith("Bay_") else 1.5):
            raise RuntimeError(f"Could not bind all architectural finishes for {name}")
    if name in MOVING_HULLS:
        fit_vehicle_collision(mesh)
    if name.startswith("Marina"):
        from create_coral_pass import reduction_lods
        settings(mesh.get_editor_property("body_setup"),collision_trace_flag=unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        reduction_lods(mesh,((1.,1.),(.38,.15),(.13,.055)),refresh=True)
    if skeletal:
        skeleton=mesh.get_editor_property("skeleton")
        save(skeleton)
        if physics := mesh.get_editor_property("physics_asset"):
            save(physics)
        for role in ("walk","idle"):
            animation = unreal.FbxImportUI()
            settings(animation,import_as_skeletal=True,import_mesh=False,import_animations=True,
                automated_import_should_detect_type=False,mesh_type_to_import=unreal.FBXImportType.FBXIT_ANIMATION,
                skeleton=skeleton)
            job = unreal.AssetImportTask()
            settings(job,filename=str(WORK/f"{name}_{role}.fbx"),destination_path=path,destination_name=f"A_{name}_{role}",
                factory=unreal.FbxFactory(),options=animation,automated=True,replace_existing=True,save=False)
            TOOLS.import_asset_tasks([job])
            clips = [obj for obj in job.get_objects() if isinstance(obj,unreal.AnimSequence)]
            if len(clips)!=1:
                raise RuntimeError(f"Could not import {role} for {name}")
            clip, = clips
            target_clip = f"A_{name}_{role}"
            if clip.get_name()!=target_clip and not ASSETS.rename_loaded_asset(clip,f"{path}/{target_clip}"):
                raise RuntimeError(f"Could not label {role} for {name}")
            save(clip)
    for item in assets:
        save(item)
    unreal.log(f"Meridian imported {target}")


def refresh_building_finishes():
    city_materials({"Window"})
    manifest=WORK/"models.json"
    if manifest.is_file():
        models=json.loads(manifest.read_text())
        for name in ("Apartment","TownHall","Warehouse"):
            for key,desc in models[name]["materials"].items():
                if key in BUILDING_FINISHES:
                    surface(f"M_{key}",desc)



def import_pilot_house(stage):
    """Import just the three Moon Shell meshes and their source materials."""
    root = f"{ROOT}/IslandHouses/PilotHouse"
    finishes = {}
    for key, desc in json.loads((stage/"materials.json").read_text()).items():
        name = f"M_PilotHouse_{key}"
        path = f"{root}/Materials/{name}"
        if ASSETS.does_asset_exist(path):
            base = ASSETS.load_asset(path)
            EDIT.delete_all_material_expressions(base)
        else:
            base = TOOLS.create_asset(name,f"{root}/Materials",unreal.Material,unreal.MaterialFactoryNew())
        if base is None:
            raise RuntimeError(f"Could not create pilot material {key}")
        tint = EDIT.create_material_expression(base,unreal.MaterialExpressionConstant3Vector,-480,0)
        settings(tint,constant=unreal.LinearColor(*desc["tint"],1.))
        if "color" in desc:
            file = desc["color"]
            task = unreal.AssetImportTask()
            settings(task,filename=str(stage/file),destination_path=f"{root}/Textures",
                     automated=True,replace_existing=True,save=False)
            TOOLS.import_asset_tasks([task])
            image = next(iter(task.get_objects()),None)
            if image is None:
                raise RuntimeError(f"Could not import pilot texture {file}")
            settings(image,srgb=True)
            save(image)
            sample = EDIT.create_material_expression(base,unreal.MaterialExpressionTextureSample,-480,-180)
            settings(sample,texture=image)
            multiply = EDIT.create_material_expression(base,unreal.MaterialExpressionMultiply,-240,0)
            if not EDIT.connect_material_expressions(sample,"",multiply,"A") or not EDIT.connect_material_expressions(tint,"",multiply,"B"):
                raise RuntimeError(f"Could not connect pilot texture for {key}")
            tint = multiply
        if not EDIT.connect_material_property(tint,"",PROP.MP_BASE_COLOR):
            raise RuntimeError(f"Could not connect pilot base color for {key}")
        parameters = [(PROP.MP_ROUGHNESS,desc["roughness"]), (PROP.MP_METALLIC,desc["metal"])]
        if "opacity" in desc:
            settings(base,blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT,
                     translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING,
                     two_sided=True)
            parameters.append((PROP.MP_OPACITY,desc["opacity"]))
        for i,(prop,value) in enumerate(parameters):
            node = EDIT.create_material_expression(base,unreal.MaterialExpressionConstant,-300,120+i*70)
            settings(node,r=value)
            if not EDIT.connect_material_property(node,"",prop):
                raise RuntimeError(f"Could not connect pilot material {key}/{prop}")
        EDIT.recompile_material(base)
        save(base)
        finishes[key] = base

    interchange = unreal.InterchangeManager.get_interchange_manager_scripted()
    for role in ("Shell","Interior","FrontDoor"):
        name = f"SM_PilotHouse{role}"
        source = unreal.InterchangeManager.create_source_data(str(stage/f"{name}.glb"))
        params = unreal.ImportAssetParameters(is_automated=True,replace_existing=True,destination_name=name)
        if not interchange.import_asset(root,source,params):
            raise RuntimeError(f"Could not import pilot mesh {name}")
        mesh = ASSETS.load_asset(f"{root}/{name}/StaticMeshes/{name}")
        if not isinstance(mesh,unreal.StaticMesh):
            raise RuntimeError(f"Missing pilot mesh {name}")
        nanite = mesh.get_editor_property("nanite_settings")
        if nanite.get_editor_property("enabled"):
            settings(nanite,enabled=False)
            settings(mesh,nanite_settings=nanite)
        slots = mesh.get_editor_property("static_materials")
        for i, slot in enumerate(slots):
            key = str(slot.get_editor_property("imported_material_slot_name")).lower()
            match = re.search(r"material_?(\d+)",key)
            key = f"material{match.group(1)}" if match else key
            if key not in finishes:
                raise RuntimeError(f"Unknown pilot slot {name}/{key}")
            mesh.set_material(i,finishes[key])
        # The hinged leaf is queryable and moves without physics simulation.
        settings(mesh.get_editor_property("body_setup"),
                 collision_trace_flag=unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE,
                 double_sided_geometry=True)
        save(mesh)
        bounds = mesh.get_bounding_box()
        unreal.log(f"Pilot house {role} bounds {bounds.min} .. {bounds.max}, slots={len(slots)}, "
                   f"collision={mesh.get_editor_property('body_setup').get_editor_property('collision_trace_flag')}")
    unreal.log("Pilot house assets imported")


def main():
    if PILOT_HOUSE_STAGE:
        import_pilot_house(Path(PILOT_HOUSE_STAGE))
        return
    unreal.SystemLibrary.execute_console_command(None,"Interchange.FeatureFlags.Import.FBX 0")
    chosen = os.environ.get("SAILING_MODELS_ONLY", "").split(",")
    if any(chosen):
        manifest = json.loads((WORK/"models.json").read_text())
        for name in filter(None, chosen):
            desc = manifest[name]
            import_model(name,"People" if desc["animated"] else "Meshes",desc=desc)
        return
    if os.environ.get("SAILING_STREETS_ONLY")=="1":
        from import_meridian_streets import build_streets
        build_streets()
        return
    from import_world_surfaces import import_maps
    import_maps()
    skyline = json.loads((WORK/"skyline.json").read_text())
    layout = json.loads((DESKTOP/"Tools/data/MegaIslandLayout.json").read_text())
    if set(skyline) != set(towers(layout)):
        raise RuntimeError("Rebuild Skyline FBX files from the current city lots")
    bay=json.loads((WORK/"bay.json").read_text())
    if set(bay)!=set(bay_buildings(layout)):
        raise RuntimeError("Rebuild waterfront meshes from the current city lots")
    skyline.update(bay)
    for name,desc in skyline.items():
        import_model(name,"Meshes",desc=desc)
    skyline_material("sky_basin",{})
    if os.environ.get("SAILING_SKYLINE_ONLY")=="1":
        refresh_building_finishes()
        unreal.log(f"Meridian skyline import complete: {len(skyline)} distinct meshes")
        return
    terrain = city_materials()
    from import_meridian_streets import build_streets
    build_streets(refresh_ground=False)
    harbour_particles()
    brazier_coals()
    freight_apron()
    for name in json.loads((WORK/"terrain.json").read_text()):
        import_model(name,"Terrain",terrain=terrain)
    for name,desc in json.loads((WORK/"models.json").read_text()).items():
        import_model(name,"People" if desc["animated"] else "Meshes",desc=desc)
    for name in ("Boulder","OceanBuoy","GreenBuoy","CoconutPalm","IslandTree02"):
        mesh=ASSETS.load_asset(f"/Game/Coastal/Meshes/SM_{name}")
        for slot in mesh.get_editor_property("static_materials"):
            base=slot.get_editor_property("material_interface").get_base_material()
            if base and not base.get_editor_property("used_with_instanced_static_meshes"):
                EDIT.set_material_usage(base,unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
                save(base)
    mat.water(DESKTOP/"Saved/CoastalSources")
    unreal.log("Meridian Island import complete")


if __name__ == "__main__":
    main()
