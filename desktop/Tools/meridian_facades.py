"""Build opaque architectural finishes for the imported skyline in Unreal Editor."""

import unreal

import coastal_materials as mat
import world_surfaces as scans

PROP = unreal.MaterialProperty
OUT = mat.OUTPUT

CELL = "float2 cell = float2(Tex.x*Columns, Pos.z/348.);"

# Measured in fractions of a facade bay, horizontal then vertical.
# Each building keeps its original unwrap around its corners and curved walls.
BAYS = {
    "curtain_silver": ((.047,.083,.104), "Metal050B", .028,.065,4.8, .115),
    "curtain_dark":   ((.024,.044,.062), "Metal050B", .037,.10,3.75, .16),
    "curtain_green":  ((.032,.093,.078), "Metal050B", .025,.07,4., .125),
    "curtain_aqua":   ((.026,.098,.119), "Metal050B", .027,.045,5., .115),
    "curtain_bronze": ((.099,.060,.039), "Metal050B", .034,.09,3.8, .155),
    "stone_deco":     ((.042,.056,.061), "granite_tile_04", .19,.19,3.1, .18),
    "ribbon_white":   ((.042,.084,.091), "white_plaster_02", .07,.205,3.8, .165),
    "brick_tower":    ((.046,.065,.072), "brick_wall_09", .205,.205,3.1, .20),
}

# Box-filter the periodic pane all the way down to its mean area. Ordinary
# smoothstep borders turn into dashed lines when several bays share a pixel.
PANELS = CELL + """
    float2 fp = clamp(abs(ddx(cell))+abs(ddy(cell)),.002,8.);
    float2 f = frac(cell), lo=f-.5*fp, hi=f+.5*fp;
    float2 span=1.-2.*Border.xy;
    float2 covered=(floor(hi)-floor(lo))*span+
        clamp(frac(hi)-Border.xy,0.,span)-clamp(frac(lo)-Border.xy,0.,span);
    float width=max(fp.x,fp.y);
    float resolved=1.-smoothstep(.19,.85,width);
    float coverage=lerp(span.x*span.y,
                        saturate(covered.x/fp.x)*saturate(covered.y/fp.y),1.-smoothstep(.5,1.45,width));
    float2 id=floor(cell);
    float h=frac(sin(dot(fmod(id,4096.),float2(13.17,57.73)))*1357.37);
    float other=frac(sin(dot(fmod(id,4096.),float2(35.19,3.717)))*3171.91);
    float2 suite=float2(floor((id.x+fmod(id.y,3.))/3.),id.y);
    float office=frac(sin(dot(fmod(suite,4096.),float2(19.71,7.13)))*1264.37);
    float fitted=lerp(.008,.98,smoothstep(.55,.82,office))*(.43+.57*other);
    float lit=lerp(.23,fitted,resolved);
    return float4(coverage,lerp(.5,h,resolved),lit,lerp(.5,other,resolved));
"""


def scalar(asset, code, ins):
    return mat.shader(asset, code, ins, OUT.CMOT_FLOAT1)


def vector(asset, code, ins):
    return mat.shader(asset, code, ins, OUT.CMOT_FLOAT3)


def finish_samples(asset, source, world):
    info = scans.record(source)
    uv = scans.projected_uv(asset, world, info["tile_cm"])
    return uv, {role:scans.sample(asset,source,role,uv) for role in info["maps"] if role!="height"}


def sky_in_glass(asset, eye, normal, roughness):
    world_normal=scans.vector_space(asset,normal,True)
    reflection=vector(asset,"return reflect(-normalize(Eye),normalize(N));",{"Eye":eye,"N":world_normal})
    # From a deck the upper panes face down toward the bay. The ray can pick up
    # the sky via the water there. The skylight cubemap supplies the live weather.
    source=vector(asset,"return normalize(float3(Ray.xy,max(abs(Ray.z),.045)));",{"Ray":reflection})
    sky=mat.expression(asset,unreal.MaterialExpressionSkyLightEnvMapSample)
    mat.link(source,sky,"Direction")
    mat.link(roughness,sky,"Roughness")
    return vector(asset,"""
        float nDotV=saturate(dot(normalize(N),normalize(Eye)));
        float fresnel=.055+.57*pow(1.-nDotV,5.);
        float seaward=1.-smoothstep(-.25,.55,normalize(N).y);
        float ocean=.26+.37*pow(saturate(1.+Ray.z),5.);
        float visible=lerp(ocean*seaward,1.,smoothstep(-.07,.07,Ray.z));
        return Sky*fresnel*visible;
        """,{"Eye":eye,"N":world_normal,"Ray":reflection,"Sky":sky})


def bay_finish(asset, key, world, uv):
    glass,source,bx,by,columns,roughness = BAYS[key]
    glass_tint = mat.number(asset,glass)
    panel = mat.shader(asset,PANELS,{"Tex":uv,"Pos":world,"Border":mat.number(asset,(bx,by,0.)),
                       "Columns":mat.number(asset,columns)},OUT.CMOT_FLOAT4)
    trim_uv,trim = finish_samples(asset,source,world)
    is_metal=source=="Metal050B"
    frame = trim["color"]
    if is_metal:
        frame=vector(asset,"return lerp(float3(.16,.19,.205),Scan*.50,.48);",{"Scan":frame})
    # Recessed ceiling, frame reveals and roller blinds remain behind the
    # reflecting surface as the viewer moves. Fade them into the measured pane area at distance.
    eye=mat.expression(asset,unreal.MaterialExpressionCameraVectorWS)
    flat=mat.number(asset,(0.,0.,1.))
    pane_normal=scans.vector_space(asset,flat,True)
    room=scalar(asset,CELL+"""
        float keep=1.-smoothstep(.14,.63,max(fwidth(cell.x),fwidth(cell.y)));
        float3 n=normalize(N);
        float3 side=normalize(float3(n.y,-n.x,.0001));
        float2 delta=.115*float2(dot(EyeDir,side),EyeDir.z)/max(.32,abs(dot(EyeDir,n)));
        float2 inner=frac(cell)+clamp(delta,-.28,.28);
        float reveal=smoothstep(0.,.09,min(inner.x,1.-inner.x));
        float ceiling=smoothstep(.71,.95,inner.y);
        float blind=smoothstep(.82-.50*Panes.y,.87-.50*Panes.y,inner.y)*smoothstep(.53,.79,Panes.w);
        return lerp(1.,.58+.32*reveal+.33*ceiling+.68*blind,keep);
        """,{"Tex":uv,"Columns":mat.number(asset,columns),"Pos":world,"Panes":panel,"EyeDir":eye,"N":pane_normal})
    mat.assign(vector(asset,"return lerp(Frame,Glass*(.70+.52*Bays.y)*Room,Bays.x);",
                      {"Frame":frame,"Glass":glass_tint,"Bays":panel,"Room":room}),PROP.MP_BASE_COLOR)
    grime = scans.sample(asset,"SurfaceImperfections003","surface",scans.projected_uv(asset,world,125.))
    channel="G" if scans.record(source)["maps"]["surface"]["channel"]=="arm" else "R"
    glass_rough=scalar(asset,CELL+"""
        float footprint=max(fwidth(cell.x),fwidth(cell.y));
        return clamp(Rg+.042*Film+.025*(Bays.y-.5)+.15*smoothstep(.17,1.3,footprint),.085,.34);
        """,{"Tex":uv,"Pos":world,"Columns":mat.number(asset,columns),"Rg":mat.number(asset,roughness*.7),
             "Film":(grime,"R"),"Bays":panel})
    mat.assign(scalar(asset,"return lerp(clamp(Frame,.28,.96),Glass,Bays.x);",
                      {"Frame":(trim["surface"],channel),"Glass":glass_rough,"Bays":panel}),PROP.MP_ROUGHNESS)
    mat.assign(scalar(asset,"return lerp(Frame,Coating,Bays.x);",
                      {"Frame":mat.number(asset,.87 if is_metal else 0.),"Coating":mat.number(asset,.19 if is_metal else .065),"Bays":panel}),PROP.MP_METALLIC)
    mat.assign(scalar(asset,"return lerp(.32,.72,Bays.x);",{"Bays":panel}),PROP.MP_SPECULAR)
    # Small pane-to-pane changes break the sun highlight into individual sheets.
    grain=vector(asset,"return normalize(float3((Bays.yw-.5)*.028*Bays.x,1.));",{"Bays":panel})
    weight=scalar(asset,"return (1.-Bays.x)*.32;",{"Bays":panel})
    mat.assign(scans.combine_normal(asset,grain,trim["normal"],weight,trim_uv,world),PROP.MP_NORMAL)
    night=mat.expression(asset,unreal.MaterialExpressionScalarParameter,parameter_name="Night",
                         default_value=0.,use_custom_primitive_data=True,primitive_data_index=0)
    mat.assign(vector(asset,"""
        float floorZ=Pos.z/348.;
        float band=1.-smoothstep(.12,.29,abs(frac(floorZ)-.78));
        // A lit ceiling is visible above a darker sill. When a floor is below
        // one pixel its mean radiance is retained as the camera moves away.
        float ceiling=lerp(.48+.99*band,.83,smoothstep(.16,.94,fwidth(floorZ)));
        float3 color=lerp(float3(1.,.65,.37),float3(.66,.82,1.),smoothstep(.55,.89,Bays.w));
        return Bays.x*(Reflect*lerp(.76,1.19,Bays.y) + color*Bays.z*Room*Night*ceiling*4.65);
        """,{"Night":night,"Bays":panel,"Room":room,"Pos":world,
             "Reflect":sky_in_glass(asset,eye,grain,glass_rough)}),PROP.MP_EMISSIVE_COLOR)


def author(asset,key,desc,texture):
    key=key.removeprefix("sky_")
    world=scans.position(asset)
    uv=mat.expression(asset,unreal.MaterialExpressionTextureCoordinate)
    if key in BAYS:
        bay_finish(asset,key,world,uv)
        return
    if key=="basin":
        # Shallow ceramic reflecting pools: tile joints remain visible through
        # the coloured film while the moving water normal reflects the real sky.
        clock=mat.expression(asset,unreal.MaterialExpressionTime)
        mat.assign(vector(asset,"""
            float2 p=P.xy/19.;
            float2 w=clamp(fwidth(p),.002,.5);
            float2 joint=smoothstep(.017-w,.017+w,.5-abs(frac(p)-.5));
            float ripple=.5+.5*sin(P.x*.071+P.y*.093+T*1.47+sin(P.y*.044-T*.8));
            float3 tile=lerp(float3(.035,.34,.34),float3(.050,.29,.32),.5+.5*sin(floor(p.x)*3.11+floor(p.y)*6.14));
            return lerp(float3(.13,.30,.28),tile,joint.x*joint.y)*(.91+.13*ripple*ripple);
            """,{"P":world,"T":clock}),PROP.MP_BASE_COLOR)
        mat.assign(vector(asset,"""
            float2 q=P.xy*.01;
            float x=sin(dot(q,float2(5.7,3.1))+T*1.46);
            float y=sin(dot(q,float2(-2.9,6.8))-T*1.27+.38*x);
            return normalize(float3(.042*x+.021*y,.037*y-.014*x,1.));
            """,{"P":world,"T":clock}),PROP.MP_NORMAL)
        mat.assign(mat.number(asset,.065),PROP.MP_ROUGHNESS)
        mat.assign(mat.number(asset,.34),PROP.MP_SPECULAR)
        return
    if key in ("amber","cove","rose"):
        rgb={"amber":(1.,.50,.19),"cove":(.30,.78,1.),"rose":(1.,.24,.38)}[key]
        color=mat.number(asset,rgb)
        mat.assign(mat.number(asset,(.55,.54,.49)),PROP.MP_BASE_COLOR)
        mat.assign(mat.number(asset,.29),PROP.MP_ROUGHNESS)
        night=mat.expression(asset,unreal.MaterialExpressionScalarParameter,parameter_name="Night",
                             default_value=0.,use_custom_primitive_data=True,primitive_data_index=0)
        mat.assign(vector(asset,"return Tint*Night*6.8;",{"Tint":color,"Night":night}),PROP.MP_EMISSIVE_COLOR)
        return
    material={
        "concrete":("concrete_panels",0.), "canopy":("Metal050B",.8),
        "stone_plain":("granite_tile_04",0.), "roof":("brushed_concrete",0.),
        "gold_trim":("Metal050B",.93), "spire":("Metal050B",.92), "steel":("Metal050B",.90),
        "helipad":("concrete_panels",0.), "plant":("Leaf001",0.),
        "lobby_glass":("SurfaceImperfections003",0.), "lamp_red":("SurfaceImperfections003",0.),
        "balustrade":("SurfaceImperfections003",0.), "pearl":("white_plaster_02",0.), "shell":("concrete_panels",0.)
    }
    source,metal=material[key]
    tile,samples=finish_samples(asset,source,world)
    if key in ("lobby_glass","balustrade","lamp_red"):
        mat.assign(mat.number(asset,{"lobby_glass":(.025,.057,.065),"balustrade":(.10,.22,.24),"lamp_red":(.32,.009,.002)}[key]),PROP.MP_BASE_COLOR)
        rough=scalar(asset,"return .105+.15*Film;",{"Film":(samples["surface"],"R")})
        mat.assign(rough,PROP.MP_ROUGHNESS)
        mat.assign(mat.number(asset,.68),PROP.MP_SPECULAR)
        if key=="lamp_red":
            mat.assign(mat.number(asset,(13.,.11,.035)),PROP.MP_EMISSIVE_COLOR)
        else:
            eye=mat.expression(asset,unreal.MaterialExpressionCameraVectorWS)
            mat.assign(sky_in_glass(asset,eye,mat.number(asset,(0.,0.,1.)),rough),PROP.MP_EMISSIVE_COLOR)
        return
    if key=="helipad":
        # Retain the author's landing markings at their original UVs.
        color=mat.texture_nodes(asset,{"color":texture(desc["color"],"color")})["color"]
    elif key in ("shell","pearl"):
        tint=(.70,.48,.34) if key=="shell" else (.74,.75,.70)
        color=vector(asset,"return Tint*(.77+.24*Scan);",{"Tint":mat.number(asset,tint),"Scan":samples["color"]})
    elif key=="plant":
        color=mat.number(asset,(.055,.115,.046))
    elif metal:
        tint=(.81,.54,.18) if key=="gold_trim" else (.61,.66,.69)
        color=vector(asset,"return Paint*(.55+.45*Scan);",{"Paint":mat.number(asset,tint),"Scan":samples["color"]})
    else:
        color=samples["color"]
    mat.assign(color,PROP.MP_BASE_COLOR)
    channel="G" if scans.record(source)["maps"]["surface"]["channel"]=="arm" else "R"
    mat.assign(scalar(asset,"return clamp(R,MinR,.96);",{"R":(samples["surface"],channel),"MinR":mat.number(asset,.21 if metal else .32)}),PROP.MP_ROUGHNESS)
    mat.assign(mat.number(asset,metal),PROP.MP_METALLIC)
    if "normal" in samples:
        mat.assign(scans.combine_normal(asset,mat.number(asset,(0.,0.,1.)),samples["normal"],mat.number(asset,.48),tile,world),PROP.MP_NORMAL)
