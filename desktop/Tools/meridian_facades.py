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
    "curtain_silver": ((.037,.065,.082), "Metal050B", .028,.065,4.8, .114),
    "curtain_dark":   ((.022,.037,.051), "Metal050B", .037,.10,3.75, .139),
    "curtain_green":  ((.027,.065,.053), "Metal050B", .025,.07,4., .119),
    "curtain_aqua":   ((.023,.069,.089), "Metal050B", .027,.045,5., .113),
    "curtain_bronze": ((.068,.046,.031), "Metal050B", .034,.09,3.8, .145),
    "stone_deco":     ((.035,.054,.066), "granite_tile_04", .19,.19,3.1, .15),
    "ribbon_white":   ((.033,.065,.079), "white_plaster_02", .07,.205,3.8, .14),
    "brick_tower":    ((.035,.053,.064), "brick_wall_09", .205,.205,3.1, .17),
    "window":         ((.034,.065,.077), "Metal050B", .04,.045,4., .133),
}

SCANS = {
    "stone": "granite_tile_04", "concrete": "concrete_panels", "plaster": "white_plaster_02",
    "metal": "Metal050B", "paint": "Metal050B", "wood": "european_walnut_veneer_04",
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
    coverage*=1.-smoothstep(.56,.86,abs(N.z));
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


def weather_film(asset):
    weather = mat.expression(asset,unreal.MaterialExpressionCollectionParameter,
                             collection=mat.coastal_weather_collection(),parameter_name="WindAndRain")
    return scalar(asset,"return Weather.z;",{"Weather":weather})


def glass_roughness(asset, world, dry, moisture, grain):
    # Keep the large, coherent reflections. Minify the small change in the
    # glass normal into roughness once a pixel spans multiple panes.
    return scalar(asset,"""
        float footprint=max(length(ddx(P)),length(ddy(P)));
        float resolved=1.-smoothstep(29.,190.,footprint);
        float clean=lerp(.69*Dry,.057,Moisture*.76);
        return clamp(clean+.026*Grain+.052*(1.-resolved),.055,.215);
        """,{"P":world,"Dry":dry,"Moisture":moisture,"Grain":grain})


def night_level(asset):
    return mat.expression(asset,unreal.MaterialExpressionScalarParameter,parameter_name="Night",
                          default_value=0.,use_custom_primitive_data=True,primitive_data_index=0)


def window(asset):
    world = scans.position(asset)
    bay_finish(asset,"window",world,scans.projected_uv(asset,world,690.))


def bay_finish(asset, key, world, uv):
    glass,source,bx,by,columns,roughness = BAYS[key]
    glass_tint = mat.number(asset,glass)
    pane_normal=scans.vector_space(asset,mat.number(asset,(0.,0.,1.)),True)
    panel = mat.shader(asset,PANELS,
        {"Tex":uv,"Pos":world,"Border":mat.number(asset,(bx,by,0.)),
         "Columns":mat.number(asset,columns),"N":pane_normal},OUT.CMOT_FLOAT4)
    trim_uv,trim = finish_samples(asset,source,world)
    is_metal=source=="Metal050B"
    frame = trim["color"]
    if is_metal:
        frame=vector(asset,"return lerp(float3(.16,.19,.205),Scan*.50,.48);",{"Scan":frame})
    # Recessed ceiling, frame reveals and roller blinds remain behind the
    # reflecting surface as the viewer moves. Fade them into the measured pane area at distance.
    eye=mat.expression(asset,unreal.MaterialExpressionCameraVectorWS)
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
    wet=weather_film(asset)
    mat.assign(vector(asset,"return lerp(Frame*(1.-.13*Wet),Glass*(.73+.45*Bays.y)*Room,Bays.x);",
                      {"Frame":frame,"Glass":glass_tint,"Bays":panel,"Room":room,"Wet":wet}),PROP.MP_BASE_COLOR)
    grime = scans.sample(asset,"SurfaceImperfections003","surface",scans.projected_uv(asset,world,125.))
    channel="G" if scans.record(source)["maps"]["surface"]["channel"]=="arm" else "R"
    dry=scalar(asset,"return Rough+.035*(Bays.y-.5);",{"Rough":mat.number(asset,roughness),"Bays":panel})
    glass_rough=glass_roughness(asset,world,dry,wet,(grime,"R"))
    mat.assign(scalar(asset,"return lerp(clamp(Frame*(1.-.16*Wet),.24,.96),Glass,Bays.x);",
                      {"Frame":(trim["surface"],channel),"Glass":glass_rough,"Bays":panel,"Wet":wet}),PROP.MP_ROUGHNESS)
    # Glazing is a dielectric. The scene's reflection pass supplies its
    # Fresnel response, including reflections of nearby trees and buildings.
    mat.assign(scalar(asset,"return Frame*(1.-Bays.x);",
                      {"Frame":mat.number(asset,.89 if is_metal else 0.),"Bays":panel}),PROP.MP_METALLIC)
    mat.assign(scalar(asset,"return lerp(.33,.532,Bays.x);",{"Bays":panel}),PROP.MP_SPECULAR)
    # Small pane-to-pane changes break the sun highlight into individual sheets.
    grain=vector(asset,"return normalize(float3((Bays.yw-.5)*.015*Bays.x,1.));",{"Bays":panel})
    weight=scalar(asset,"return (1.-Bays.x)*.32;",{"Bays":panel})
    mat.assign(scans.combine_normal(asset,grain,trim["normal"],weight,trim_uv,world),PROP.MP_NORMAL)
    mat.assign(vector(asset,"""
        float floorZ=Pos.z/348.;
        float band=1.-smoothstep(.12,.29,abs(frac(floorZ)-.78));
        // A lit ceiling is visible above a darker sill. When a floor is below
        // one pixel its mean radiance is retained as the camera moves away.
        float ceiling=lerp(.48+.99*band,.83,smoothstep(.16,.94,fwidth(floorZ)));
        float3 color=lerp(float3(1.,.65,.37),float3(.66,.82,1.),smoothstep(.55,.89,Bays.w));
        return Bays.x*color*Bays.z*Room*Night*ceiling*4.65;
        """,{"Night":night_level(asset),"Bays":panel,"Room":room,"Pos":world}),PROP.MP_EMISSIVE_COLOR)


def mapped_finish(asset, desc, texture):
    """Use the source UVs for panels and trim and let the scene light the finish."""
    profile=desc["finish"]
    world=scans.position(asset)
    wet=weather_film(asset)
    images={role:texture(desc[key],role) for key,role in
            (("color","color"),("normal","normal"),("roughness_map","roughness")) if key in desc}
    samples=mat.texture_nodes(asset,images)
    if "emission" in desc:
        samples["emission"]=mat.texture_nodes(asset,{"color":texture(desc["emission"],"color")})["color"]
    for role,(channel,scale,offset) in desc.get("mapping",{}).items():
        uv=mat.expression(asset,unreal.MaterialExpressionTextureCoordinate,coordinate_index=channel)
        mapped=mat.shader(asset,"return UV * Scale.xy + Offset.xy;",
                          {"UV":uv,"Scale":mat.number(asset,(*scale,0.)),"Offset":mat.number(asset,(*offset,0.))},OUT.CMOT_FLOAT2)
        mat.link(mapped,samples["roughness" if role=="roughness_map" else role],"UVs")
    tint=mat.number(asset,tuple(desc["tint"]))
    pigment=vector(asset,"return Pigment*Tint;",{"Pigment":samples["color"],"Tint":tint}) if "color" in samples else tint
    rough=mat.number(asset,desc["roughness"])
    metal=mat.number(asset,desc["metal"])
    packed=samples.get("roughness")
    if packed:
        rough=scalar(asset,"return G*Scale;",{"G":(packed,"G"),"Scale":rough})
        metal=scalar(asset,"return B*Scale;",{"B":(packed,"B"),"Scale":metal})
        if desc.get("packed_ao"):
            mat.assign(packed,PROP.MP_AMBIENT_OCCLUSION,"R")
    flat=mat.number(asset,(0.,0.,1.))
    normal=samples.get("normal",flat)

    if profile in {"alpha_glass","blue_atlas","roughness_glass","glass"}:
        if profile=="alpha_glass":
            mask=scalar(asset,"return 1.-Alpha;",{"Alpha":(samples["color"],"A")})
        elif profile=="blue_atlas":
            # The opaque atlases paint blue glass separately from the neutral
            # parapets and stonework. Filter that coverage with the atlas mips.
            mask=scalar(asset,"""
                return smoothstep(.065,.17,C.b-C.r)*smoothstep(.024,.081,C.b-C.g);
                """,{"C":pigment})
        elif profile=="roughness_glass":
            front=scans.vector_space(asset,flat,True)
            mask=scalar(asset,"return (1.-smoothstep(.18,.39,Rough))*(1.-smoothstep(.48,.83,abs(N.z)));",
                        {"Rough":rough,"N":front})
        else:
            mask=mat.number(asset,1.)
        clear_glazing(asset,world,pigment,normal,rough,metal,mask,wet,profile)
        if "emission" in samples:
            mat.assign(vector(asset,"return E * Night * 2.7;",{"E":samples["emission"],"Night":night_level(asset)}),
                       PROP.MP_EMISSIVE_COLOR)
        return

    source=SCANS[profile]
    tile, scan=finish_samples(asset,source,world)
    channel="G" if scans.record(source)["maps"]["surface"]["channel"]=="arm" else "R"
    mat.assign(vector(asset,"return Pigment * lerp(1.,.53+.69*Scan,Detail) * (1.-.15*Wet);",{
        "Pigment":pigment,"Scan":scan["color"],"Detail":mat.number(asset,.18 if "color" in samples else .40),
        "Wet":wet}),PROP.MP_BASE_COLOR)
    mat.assign(scalar(asset,"return clamp(lerp(Rough,Scan,.27)*(1.-.21*Wet),Min,.94);",{
        "Rough":rough,"Scan":(scan["surface"],channel),"Wet":wet,
        "Min":mat.number(asset,.22 if profile in {"metal","paint"} else .37)}),PROP.MP_ROUGHNESS)
    mat.assign(metal,PROP.MP_METALLIC)
    mat.assign(mat.number(asset,.44 if profile in {"metal","paint"} else .38),PROP.MP_SPECULAR)
    mat.assign(scans.combine_normal(asset,normal,scan["normal"],mat.number(asset,.27),tile,world),PROP.MP_NORMAL)
    if profile=="metal":
        mat.assign(mat.number(asset,.28),PROP.MP_ANISOTROPY)
    if "emission" in samples:
        mat.assign(vector(asset,"return E * Night * 2.7;",{"E":samples["emission"],"Night":night_level(asset)}),
                   PROP.MP_EMISSIVE_COLOR)


def clear_glazing(asset, world, pigment, normal, rough, metal, mask, wet, profile):
    tile=scans.projected_uv(asset,world,133.)
    grime=scans.sample(asset,"SurfaceImperfections003","surface",tile)
    front=scans.vector_space(asset,mat.number(asset,(0.,0.,1.)),True)
    eye=mat.expression(asset,unreal.MaterialExpressionCameraVectorWS)
    # Vary the backing and the normal by pane. The small shift with angle
    # places blinds and ceiling colour behind the reflective surface.
    room=mat.shader(asset,"""
        float3 side=normalize(float3(N.y,-N.x,.0001));
        float2 cell=float2(dot(P,side)/181.,P.z/353.);
        float2 id=floor(cell);
        float2 seed=frac(sin(float2(dot(id,float2(25.17,7.73)),dot(id,float2(11.61,35.19))))*1879.73);
        float detail=1.-smoothstep(.17,.74,max(fwidth(cell.x),fwidth(cell.y)));
        float2 offset=.13*float2(dot(EyeDir,side),EyeDir.z)/max(.32,abs(dot(EyeDir,N)));
        float2 room=frac(cell)+clamp(offset,-.32,.32);
        float h=room.y;
        float blind=smoothstep(.60-.34*seed.y,.69-.34*seed.y,h)*smoothstep(.62,.86,seed.x);
        float ceiling=smoothstep(.66,.95,h);
        float recess=smoothstep(-.18,.22,min(room.x,1.-room.x));
        float behind=lerp(.82,.45+.29*seed.y+.29*ceiling+.24*blind+.10*recess,detail);
        float lit=lerp(.18,smoothstep(.64,.84,seed.x)*(.35+.65*ceiling),detail);
        return float4(behind,lit,(seed-.5)*detail);
        """,{"P":world,"N":front,"EyeDir":eye},OUT.CMOT_FLOAT4)
    multiplier={
        "alpha_glass":(.91,.97,1.), "blue_atlas":(.36,.47,.52),
        "roughness_glass":(.81,.91,.98), "glass":(.69,.77,.82),
    }[profile]
    # London encodes clear panes as transparent black. Preserve the blue-green
    # backing behind those panes without tinting the opaque frame pixels.
    glass=vector(asset,"""
        float3 backing=clamp(Pigment*Tint,float3(.016,.039,.058),float3(.091,.123,.15));
        return backing*Room.x;
        """,{
        "Pigment":pigment,"Tint":mat.number(asset,multiplier),"Room":room})
    mat.assign(vector(asset,"return lerp(Pigment*(1.-.14*Wet),Glass,Mask);",{
        "Pigment":pigment,"Wet":wet,"Glass":glass,"Mask":mask}),PROP.MP_BASE_COLOR)
    dry=scalar(asset,"return .093+.043*Rough+.049*Room.x+Room.z*.023;",{"Rough":rough,"Room":room})
    reflecting=glass_roughness(asset,world,dry,wet,(grime,"R"))
    mat.assign(scalar(asset,"return lerp(clamp(Rough*(1.-.18*Wet),.28,.91),Glass,Mask);",{
        "Rough":rough,"Wet":wet,"Glass":reflecting,"Mask":mask}),PROP.MP_ROUGHNESS)
    mat.assign(scalar(asset,"return lerp(Metal,0.,Mask);",{"Metal":metal,"Mask":mask}),PROP.MP_METALLIC)
    # Air/glass IOR 1.52 gives F0=0.04258. UE maps Specular to F0/0.08.
    mat.assign(scalar(asset,"return lerp(.39,.532,Mask);",{"Mask":mask}),PROP.MP_SPECULAR)
    mat.assign(vector(asset,"return normalize(lerp(Source,normalize(float3(.027*Room.zw,1.)),Mask*.91));",{
        "Source":normal,"Room":room,"Mask":mask}),PROP.MP_NORMAL)
    mat.assign(vector(asset,"""
        float3 temperature=lerp(float3(1.,.71,.46),float3(.69,.83,1.),smoothstep(-.02,.42,Room.w));
        return temperature*Mask*Room.y*Night*2.7;
        """,{"Room":room,"Mask":mask,"Night":night_level(asset)}),PROP.MP_EMISSIVE_COLOR)


def author(asset,key,desc,texture):
    if "finish" in desc:
        mapped_finish(asset,desc,texture)
        return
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
            return lerp(float3(.13,.30,.28),tile,joint.x*joint.y)*(.95+.065*ripple*ripple);
            """,{"P":world,"T":clock}),PROP.MP_BASE_COLOR)
        mat.assign(vector(asset,"""
            float2 q=P.xy*.01;
            float a=dot(q,float2(5.7,3.1))+T*1.46;
            float b=dot(q,float2(-2.9,6.8))-T*1.27;
            float x=sin(a)*(1.-smoothstep(.38,2.5,fwidth(a)));
            float y=sin(b+.38*x)*(1.-smoothstep(.38,2.5,fwidth(b)));
            return normalize(float3(.048*x+.022*y,.039*y-.016*x,1.));
            """,{"P":world,"T":clock}),PROP.MP_NORMAL)
        mat.assign(mat.number(asset,.124),PROP.MP_ROUGHNESS)
        mat.assign(mat.number(asset,.255),PROP.MP_SPECULAR)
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
    wet=weather_film(asset)
    if key in ("lobby_glass","balustrade","lamp_red"):
        mat.assign(mat.number(asset,{"lobby_glass":(.025,.057,.065),"balustrade":(.10,.22,.24),"lamp_red":(.32,.009,.002)}[key]),PROP.MP_BASE_COLOR)
        rough=glass_roughness(asset,world,mat.number(asset,.12),wet,(samples["surface"],"R"))
        mat.assign(rough,PROP.MP_ROUGHNESS)
        mat.assign(mat.number(asset,.532),PROP.MP_SPECULAR)
        if key=="lamp_red":
            mat.assign(mat.number(asset,(13.,.11,.035)),PROP.MP_EMISSIVE_COLOR)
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
    mat.assign(vector(asset,"return Base*(1.-.13*Wet);",{"Base":color,"Wet":wet}),PROP.MP_BASE_COLOR)
    channel="G" if scans.record(source)["maps"]["surface"]["channel"]=="arm" else "R"
    roughness_code="return clamp((.17+.58*R)*(1.-.18*Wet),.23,.72);" if metal else "return clamp(R*(1.-.22*Wet),.32,.96);"
    mat.assign(scalar(asset,roughness_code,{"R":(samples["surface"],channel),"Wet":wet}),PROP.MP_ROUGHNESS)
    mat.assign(mat.number(asset,metal),PROP.MP_METALLIC)
    if metal:
        mat.assign(mat.number(asset,.28 if key=="gold_trim" else .38),PROP.MP_ANISOTROPY)
    if "normal" in samples:
        mat.assign(scans.combine_normal(asset,mat.number(asset,(0.,0.,1.)),samples["normal"],mat.number(asset,.48),tile,world),PROP.MP_NORMAL)
