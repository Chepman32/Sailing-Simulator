"""Import the source road surfaces with paint in the pavement material."""

import json
import unreal

import coastal_materials as mat
import world_surfaces as surfaces
from build_mega_island import WORK, PROP, finish, import_model, island_ground, material, settings, street_surface, texture


def source_texture(asset, file, role, uv):
    kind = {"color":"color","normal":"normal","roughness":"linear"}[role]
    sampler = {"color":unreal.MaterialSamplerType.SAMPLERTYPE_COLOR,
               "normal":unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL,
               "roughness":unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR}[role]
    node = mat.expression(asset,unreal.MaterialExpressionTextureSample,texture=texture(file,kind),sampler_type=sampler,
                          sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS,
                          automatic_view_mip_bias=False)
    mat.link(uv,node,"UVs")
    return node


def paint_road(asset, maps, samples, world):
    layout = mat.expression(asset,unreal.MaterialExpressionTextureCoordinate)
    drawing = mat.expression(asset,unreal.MaterialExpressionVertexColor)
    gates = {}
    for index in (0,1):
        gate = mat.expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name=f"Crossing{index}",
                              default_value=unreal.LinearColor(-99999.,-99999.,1.,0.))
        gates[f"Gate{index}"] = (gate,"RGBA")
    stripe_uv = mat.shader(asset,"""
        float2 q=P.xy*.01;
        float4 crossing=dot(q-Gate0.xy,q-Gate0.xy)<dot(q-Gate1.xy,q-Gate1.xy) ? Gate0 : Gate1;
        float2 d=q-crossing.xy;
        float2 v=float2(dot(d,crossing.zw),dot(d,float2(-crossing.w,crossing.z)));
        return float4(saturate(v.x/13.25+.5),.025+.435*saturate(v.y/2.75+.5),v);
        """,{"P":world,**gates},mat.OUTPUT.CMOT_FLOAT4)
    atlas_uv = mat.shader(asset,"return UV.xy;",{"UV":stripe_uv},mat.OUTPUT.CMOT_FLOAT2)
    worn = source_texture(asset,maps["Crossing"]["color"],"color",atlas_uv)
    samples["color"] = mat.shader(asset,"""
        float width=Paint.r*20.;
        float pixels=clamp(fwidth(UV.x),.015,.36);
        float along=frac(UV.y/7.2);
        float dash=smoothstep(.025,.07,along)*(1.-smoothstep(.39,.45,along));
        float centre=1.-smoothstep(.055-pixels,.055+pixels,abs(UV.x));
        float edges=1.-smoothstep(.044-pixels,.044+pixels,abs(abs(UV.x)-(.5*width-.22)));
        float lanes=1.-smoothstep(.046-pixels,.046+pixels,abs(abs(UV.x)-3.65));
        float cross=(1.-smoothstep(6.53,6.63,abs(Cross.z)))*(1.-smoothstep(1.29,1.375,abs(Cross.w)));
        float stops=(1.-smoothstep(.062,.115,abs(abs(Cross.w)-2.18)))*
            (1.-smoothstep(6.61,6.75,abs(Cross.z)))*smoothstep(.12,.28,-Cross.z*sign(Cross.w));
        float stripes=cross*smoothstep(.065,.30,dot(Marking,float3(.21,.72,.07)));
        float wear=lerp(.62,.95,saturate(3.1*Pigment.g));
        float track=exp(-pow((abs(UV.x)-width*.248)/(.28+width*.108),2.));
        float3 asphalt=Pigment*(.96-.14*track);
        float gold=centre*dash*Paint.g*wear*(1.-cross);
        float white=saturate(((width>10. ? lanes*dash*.88 : 0.)+edges*.79)*Paint.g*wear*(1.-cross)+stripes+stops*.82);
        return lerp(lerp(asphalt,float3(.56,.37,.085),gold),float3(.61,.595,.52),white);
        """,{"UV":layout,"Paint":drawing,"Pigment":samples["color"],"Cross":stripe_uv,"Marking":worn},mat.OUTPUT.CMOT_FLOAT3)


def street(name,maps):
    asset = material(f"M_{name}")
    world = surfaces.position(asset)
    if name=="Roadway":
        uv = mat.shader(asset,"return (P.xy+8.*float2(cos(P.y*.0007),sin(P.x*.0011)))/620.;",
                        {"P":world},mat.OUTPUT.CMOT_FLOAT2)
    else:
        uv = mat.shader(asset,"""
            float3 N=abs(cross(ddx(P),ddy(P)));
            float2 q=N.z>=max(N.x,N.y) ? P.xy : float2(N.x>N.y ? P.y : P.x,P.z);
            return float2(q.x/278.,.125+.84*frac(q.y/278.));
            """,{"P":world},mat.OUTPUT.CMOT_FLOAT2)
    key = "Roadway" if name=="Roadway" else "Sidewalk"
    nodes={role:source_texture(asset,file,role,uv) for role,file in maps[key].items()}
    nodes["normal"] = surfaces.combine_normal(asset,mat.number(asset,(0.,0.,1.)),nodes["normal"],
        mat.number(asset,.77 if name=="Roadway" else .67),uv,world)
    if name=="Roadway":
        paint_road(asset,maps,nodes,world)
    elif name=="StreetKerb":
        nodes["color"]=mat.shader(asset,"return Stone*.83;",{"Stone":nodes["color"]},mat.OUTPUT.CMOT_FLOAT3)
    street_surface(asset,name,world,nodes)
    finish(asset)


def lawn():
    asset = material("M_LawnBlades")
    settings(asset,shading_model=unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE,two_sided=True)
    paint=mat.expression(asset,unreal.MaterialExpressionVertexColor)
    pos=surfaces.position(asset)
    clock=mat.expression(asset,unreal.MaterialExpressionTime)
    wind=mat.expression(asset,unreal.MaterialExpressionCollectionParameter,
                        collection=mat.coastal_weather_collection(),parameter_name="WindAndRain")
    blade=mat.shader(asset,"""
        float height=smoothstep(0.,.95,Paint.g);
        float shade=.80+.20*sin(P.x*.019+P.y*.012);
        return lerp(float3(.020,.047,.015),lerp(float3(.036,.111,.024),float3(.076,.168,.043),Paint.r),height)
               *shade*(1.-.13*Wind.z);
        """,{"Paint":paint,"P":pos,"Wind":wind},mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(blade,PROP.MP_BASE_COLOR)
    mat.assign(mat.shader(asset,"return Leaf*.67;",{"Leaf":blade},mat.OUTPUT.CMOT_FLOAT3),PROP.MP_SUBSURFACE_COLOR)
    mat.assign(mat.number(asset,.81),PROP.MP_ROUGHNESS)
    mat.assign(mat.number(asset,.22),PROP.MP_SPECULAR)
    offset=mat.shader(asset,"""
        float sway=sin(T*2.9+P.x*.021+P.y*.013);
        return Tip*Tip*float3((.135*Wind.xy+float2(sway,.55*sway)), -.16*abs(sway));
        """,{"P":pos,"T":clock,"Tip":(paint,"G"),"Wind":wind},mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(offset,PROP.MP_WORLD_POSITION_OFFSET)
    settings(asset,max_world_position_offset_displacement=5.)
    mat.apply_distance_visibility(asset)
    finish(asset)
    import_model("LawnBlades","Meshes",desc={"animated":False,"materials":{"lawnblades":{"asset":"M_LawnBlades"}}})


def build_streets(refresh_ground=True):
    maps = json.loads((WORK/"street_maps.json").read_text())
    for name in ("Roadway","Sidewalk","StreetKerb"):
        street(name,maps)
    lawn()
    if refresh_ground:
        island_ground()
    unreal.log("Meridian street surfaces, crossing paint and lawn imported")
