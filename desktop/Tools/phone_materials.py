"""Materials for the isolated, depth-tested first person pass."""
import sys
import os
from pathlib import Path
import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_materials import MAT, OUTPUT, PROP, assign, expression, link, material, parameter, save, shader


from coastal_materials import ASSETS, TOOLS, hand_texture, hand_colour, climbing_hands

def import_skin(name):
    detail_path = Path(__file__).resolve().parents[1] / "Saved/CoastalSources" / (name+".png")
    task = unreal.AssetImportTask()
    task.filename = str(detail_path)
    task.destination_path = "/Game/Coastal/Textures"
    task.automated = task.replace_existing = task.save = True
    TOOLS.import_asset_tasks([task])
    skin, = task.get_objects()
    skin.set_editor_property("srgb", False)
    skin.set_editor_property("never_stream", True)
    skin.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    skin.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    ASSETS.save_loaded_asset(skin, only_if_is_dirty=False)

if os.environ.get("SAILING_REBUILD_HANDS") or not ASSETS.does_asset_exist("/Game/Coastal/Textures/T_SkipperSkin"):
    import_skin("T_SkipperSkin")
    import_skin("T_SkipperDermis")
    climbing_hands("M_ClimbHands")


def vector(asset, name):
    return expression(asset, unreal.MaterialExpressionVectorParameter, parameter_name=name,
                      default_value=unreal.LinearColor(0, 0, 0, 1))


def surface(asset):
    return dict(Norm=expression(asset, unreal.MaterialExpressionPixelNormalWS),
                EyeRay=expression(asset, unreal.MaterialExpressionCameraVectorWS),
                Beam=vector(asset, "Beam"), Sky=vector(asset, "Sky"))


finish = material("M_PhoneFinish", MAT.MSM_UNLIT, two_sided=True)
paint = expression(finish, unreal.MaterialExpressionVertexColor)
uv=expression(finish,unreal.MaterialExpressionTextureCoordinate)
detail=hand_texture(finish)
base_colour=hand_colour(finish,paint,uv,detail)
space=unreal.MaterialPositionTransformSource
local=expression(finish, unreal.MaterialExpressionTransformPosition,
                 transform_source_type=space.TRANSFORMPOSSOURCE_WORLD, transform_type=space.TRANSFORMPOSSOURCE_LOCAL)
link(expression(finish,unreal.MaterialExpressionWorldPosition),local,"")
local_normal=expression(finish, unreal.MaterialExpressionTransform,
                        transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                        transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
link(expression(finish,unreal.MaterialExpressionPixelNormalWS),local_normal,"")
assign(shader(finish, """
    float3 N=normalize(Norm), V=normalize(EyeRay);
    N*=dot(N,V)<0?-1:1;
    float3 R=reflect(-V,N);
    float facing=saturate(dot(N,V));
    float fresnel=pow(1-facing,5);
    float3 sun=normalize(Beam+float3(0,0,.001));
    float3 H=normalize(V+sun);
    float spec=saturate(dot(N,H));
    float wrap=saturate(.38+.62*dot(N,sun));
    float light=Sky.x, direct=Sky.y;
    float grain=frac(52.982*frac(dot(UV*float2(2100,700),float2(.06711,.005837))))-.5;
    float3 diffuse=light*float3(.65,.71,.83)*(.95+.22*N.z)+direct*float3(.79,.73,.68)*wrap;
    if(Kind<.5) {
        float skin=smoothstep(.71,.86,Mask);
        float nail=smoothstep(.941,.96,Mask);
        // Reconstruct tangent directions in the actual capture view. The skin
        // detail follows the joints through flexion, pronation and regripping.
        float3 tx=cross(ddy(-V),N), ty=cross(N,ddx(-V));
        float3 T=tx*ddx(UV.x)+ty*ddy(UV.x), B=tx*ddx(UV.y)+ty*ddy(UV.y);
        float inv=rsqrt(max(1.e-16,max(dot(T,T),dot(B,B))));
        float2 delta=(Micro.rg-.5)*skin*lerp(2.15,1.05,nail);
        N=normalize(N+(T*delta.x+B*delta.y)*inv);
        float3 pigment=pow(saturate(Paint),1.08);
        float nl=dot(N,sun);
        float3 scattered=light*float3(.59,.66,.77)*(.95+.22*N.z);
        scattered+=direct*float3(.81,.75,.70)*saturate((nl+.38)/1.38);
        float3 result=pigment*lerp(diffuse,scattered,skin);
        float rough=lerp(.71,lerp(clamp(.21+.78*Micro.b,.46,.82),.4,nail),skin);
        float a2=rough*rough*rough*rough;
        float nh=saturate(dot(N,H));
        float distribution=a2/max(.0001,pow(1.+nh*nh*(a2-1.),2.));
        float sheen=lerp(.002,.0033+.0007*nail,skin);
        result+=direct*max(nl,0.)*distribution*sheen*float3(1.,.92,.8);
        // The soft sky strip on curved keratin is broader than a sun glint.
        float3 mirror=reflect(-V,N);
        float horizon=mirror.z+.18*mirror.y;
        float strip=exp(-pow(abs(horizon-.48)*6.8,2.));
        float rim=pow(1.-saturate(dot(N,V)),3.);
        result+=light*(.009+.044*nail)*pow(saturate(mirror.z),4.);
        result+=light*float3(.78,.88,1.)*(strip*.037+rim*.018)*nail;
        result*=1.-.058*skin*(1.-nail)*(1.-saturate(N.z+.46));
        result+=light*fresnel*.022*float3(.72,.86,1.);
        result+=skin*direct*float3(.064,.021,.011)*pow(saturate(-nl),2.);
        // Cool fill from the luminous display. In handset space the case
        // shields the palm and light falls away past the edge of the glass.
        float dark=1.-smoothstep(.2,.82,light);
        float3 toPanel=float3(clamp(Pos.x,-2.8,2.8),0.,clamp(Pos.z,-7.,7.))-Pos;
        float falloff=smoothstep(-.45,.64,Pos.y)/(1.+.21*dot(toPanel,toPanel));
        float incident=saturate(.38+.62*dot(LocalN,normalize(toPanel+float3(0.,-.001,0.))));
        result+=pigment*dark*float3(.67,.84,1.)*(.11+falloff*(.16+.48*incident));
        return result;
    }
    // Brushed anodised rail, dark graphite surround and polished side switches.
    float3 base=Kind<1.5 ? float3(.065,.124,.173) : Kind<2.5 ? float3(.013,.018,.024) : float3(.23,.26,.31);
    float3 environment=lerp(float3(.018,.035,.038),float3(.47,.67,.91),smoothstep(-.17,.23,R.z));
    float band=R.z+.17*R.y+.06*R.x;
    environment+=float3(.94,.96,1.)*(.92*exp(-pow(abs(band-.39)*13.,2.))+.68*exp(-pow(abs(band+.48)*24.,2.)));
    float3 metal=lerp(base,1.,.07+.85*fresnel);
    float3 sheen=environment*metal*light*(Kind==2?.19:1.55);
    float edge=pow(1-facing,2)*.24*light;
    return (base*diffuse*.57+sheen+edge+direct*(Kind==2?.09:1.)*pow(spec,170.)*float3(1.7,1.48,1.3))*(1.+grain*.07);
    """, dict(**surface(finish), Paint=base_colour, Micro=detail, Mask=(paint,"A"), Kind=parameter(finish,"Kind",1.),
              UV=uv, Pos=local, LocalN=local_normal), OUTPUT.CMOT_FLOAT3),
       PROP.MP_EMISSIVE_COLOR)
save(finish)

glass=material("M_PhoneGlass", MAT.MSM_UNLIT, two_sided=True)
screen=expression(glass, unreal.MaterialExpressionTextureSampleParameter2D, parameter_name="Display",
                  texture=unreal.load_asset("/Game/Coastal/Interface/PhoneHorizon"))
assign(shader(glass, """
    float2 d=(UV-Glint.xy)*float2(1.,2.262);
    float r2=dot(d,d);
    float sun=Glint.z*(.8*exp(-r2*1500.)+.31*exp(-r2*105.)+.1*exp(-r2*12.));
    float3 R=reflect(-normalize(EyeRay),normalize(Norm));
    float band=.68-UV.y-.39*UV.x+.22*R.z-.16*R.y;
    float reflectedSky=.045*saturate(band+.06)+.024*smoothstep(.22,.234,band);
    float edge=min(min(UV.x,1.-UV.x),2.262*min(UV.y,1.-UV.y));
    float reflection=Sky.x*(reflectedSky+.018*saturate(R.z+.42)+.09*exp(-edge*250.));
    // The thumb casts a soft contact shadow and obscures the reflected sky.
    float2 p=UV*float2(1.,2.262), a=Pad.xy*float2(1.,2.262);
    float2 v=Joint.xy*float2(1.,2.262)-a;
    float dist=length(p-a-v*saturate(dot(p-a,v)/max(dot(v,v),.001)));
    float shadow=Pad.z*exp(-dist*dist*31.);
    float y=(UV.y-.445)*2.262+Joint.z;
    float tips=exp(-92.*(UV.x*UV.x+y*y))+exp(-90.*(UV.x*UV.x+(y-.29)*(y-.29)))
        +exp(-100.*(UV.x*UV.x+(y-.61)*(y-.61)));
    shadow=max(shadow,tips*.88);
    return (pow(saturate(Pixels.rgb),.78)*(1.-shadow*.35)
        +(reflection*float3(.64,.83,1.)+sun*float3(1.,.89,.67))*(1.-shadow));
    """, dict(**surface(glass),Pixels=screen,Glint=vector(glass,"Highlight"),Pad=vector(glass,"Pad"),
              Joint=vector(glass,"Joint"),UV=expression(glass, unreal.MaterialExpressionTextureCoordinate)),
       OUTPUT.CMOT_FLOAT3), PROP.MP_EMISSIVE_COLOR)
save(glass)

layer=material("M_PhoneLayer", MAT.MSM_UNLIT, unreal.BlendMode.BLEND_TRANSLUCENT, True)
frame=expression(layer,unreal.MaterialExpressionTextureSampleParameter2D,parameter_name="Frame",
                 texture=unreal.load_asset("/Engine/EngineResources/Black"),
                 sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
assign(frame, PROP.MP_EMISSIVE_COLOR)
assign(shader(layer,"return saturate(1.-Coverage);",dict(Coverage=(frame,"A")),OUTPUT.CMOT_FLOAT1),PROP.MP_OPACITY)
save(layer)
