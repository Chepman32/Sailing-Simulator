"""Author metric-scale surface detail without changing the underlying material's other inputs."""

import json
from functools import lru_cache
from pathlib import Path

import unreal
import coastal_materials as mat
from world_surface_bindings import finish_for

EDIT = unreal.MaterialEditingLibrary
PROP = unreal.MaterialProperty
SOURCE = Path(__file__).resolve().parents[2] / "assets/world-surfaces"
ROOT = "/Game/WorldSurfaces"
MARK = "World surface detail"
SEABED_MARK = "Sand, shell gravel and algal turf"
OFFSHORE_SWITCH = "OffshoreSediment"
SAMPLER = unreal.MaterialSamplerType
EXISTING = {
    "wooden_planks": (250., .23, .72, {"color":"diff_4k", "normal":"nor_dx_4k", "surface":"rough_4k"}),
    "palm_tree_bark": (100., .15, .75, {"color":"diff_4k", "normal":"nor_dx_4k", "surface":"rough_4k"}),
    "rock_face": (300., .19, .78, {"color":"diff_4k", "normal":"nor_dx_4k", "surface":"rough_4k"}),
    "aerial_beach_01": (700., .48, .76, {"color":"diff_4k", "normal":"nor_dx_4k", "surface":"rough_4k"}),
}


@lru_cache(maxsize=1)
def catalogue():
    return {item["id"]: item for item in json.loads((SOURCE / "catalog.json").read_text())}


def record(source):
    if source in EXISTING:
        span, colour, rough, maps = EXISTING[source]
        return {"tile_cm":span, "mean_luminance":colour, "mean_roughness":rough,
                "maps":{role:{"channel":role} for role in maps}}
    return catalogue()[source]


@lru_cache(maxsize=None)
def texture(source, role):
    if source in EXISTING:
        suffix = EXISTING[source][3][role]
        name = f"{source}_{suffix}" if suffix else source
        path = f"/Game/Coastal/Textures/{name}"
    else:
        path = f"{ROOT}/{source}/{role}"
    asset = unreal.load_asset(path)
    if not isinstance(asset, unreal.Texture2D):
        raise RuntimeError(f"Missing 4K surface map {path}. Run import_world_surfaces.py first.")
    return asset


def sample(asset, source, role, uv, y=0):
    tex = texture(source, role)
    if role == "color":
        sampler = SAMPLER.SAMPLERTYPE_COLOR
    elif role == "normal":
        sampler = SAMPLER.SAMPLERTYPE_NORMAL
    elif tex.get_editor_property("compression_settings") == unreal.TextureCompressionSettings.TC_MASKS:
        sampler = SAMPLER.SAMPLERTYPE_MASKS
    elif tex.get_editor_property("compression_settings") == unreal.TextureCompressionSettings.TC_GRAYSCALE:
        sampler = SAMPLER.SAMPLERTYPE_LINEAR_GRAYSCALE
    else:
        sampler = SAMPLER.SAMPLERTYPE_LINEAR_COLOR
    node = mat.expression(asset, unreal.MaterialExpressionTextureSample, x=-520, y=y, texture=tex,
                          sampler_type=sampler, sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    mat.link(uv, node, "UVs")
    return node


def projected_uv(asset, position, span):
    return mat.shader(asset, """
        float3 n = abs(cross(ddx(P), ddy(P)));
        float2 uv = n.z >= max(n.x,n.y) ? P.xy : (n.x > n.y ? float2(P.y,-P.z) : float2(P.x,-P.z));
        return uv * InvSpan;
        """, {"P":position, "InvSpan":mat.number(asset,1./span)}, mat.OUTPUT.CMOT_FLOAT2)


def position(asset):
    return mat.expression(asset, unreal.MaterialExpressionWorldPosition,
                          world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)


def coordinates(asset, source, span, anchored, world):
    if source == "blue_whale_skin":
        # The 18 m mesh has about 11 m of skin per unit of UV0 (area-weighted).
        # Follow that unwrap through the fluke stroke and around the curved flanks.
        repeats = 1100. / span
        return mat.expression(asset,unreal.MaterialExpressionTextureCoordinate,
                              coordinate_index=0,u_tiling=repeats,v_tiling=repeats)
    if source == "hair_strands":
        uv = mat.expression(asset,unreal.MaterialExpressionTextureCoordinate)
        return mat.shader(asset,"return float2(UV.x,.15+.64*saturate(UV.y));",{"UV":uv},mat.OUTPUT.CMOT_FLOAT2)
    if source == "Leaf001":
        # Both sides of the scan are on black. Keep the whole blade inside the front leaf.
        uv = mat.expression(asset,unreal.MaterialExpressionTextureCoordinate)
        return mat.shader(asset,"return float2(.75+(saturate(UV.y)-.5)*.13,.71-.37*saturate(UV.x));",
                          {"UV":uv},mat.OUTPUT.CMOT_FLOAT2)
    if anchored:
        p = world
    else:
        # Bind microstructure to rest geometry on moving hulls and skinned clothes.
        p = mat.expression(asset,unreal.MaterialExpressionVertexInterpolator)
        mat.link(mat.expression(asset,unreal.MaterialExpressionPreSkinnedPosition),p,"")
    return projected_uv(asset,p,span)


def input_pin(asset, prop, default):
    node = EDIT.get_material_property_input_node(asset, prop)
    if not node:
        return mat.number(asset,default)
    out = EDIT.get_material_property_input_node_output_name(asset, prop)
    return (node,out) if out else node


def vector_space(asset, value, to_world):
    src = unreal.MaterialVectorCoordTransformSource
    dst = unreal.MaterialVectorCoordTransform
    node = mat.expression(asset,unreal.MaterialExpressionTransform,
                          transform_source_type=src.TRANSFORMSOURCE_TANGENT if to_world else src.TRANSFORMSOURCE_WORLD,
                          transform_type=dst.TRANSFORM_WORLD if to_world else dst.TRANSFORM_TANGENT)
    if isinstance(value,tuple):
        mat.link(value[0],node,"",value[1])
    else:
        mat.link(value,node,"")
    return node


def combine_normal(asset, original, grain, strength, uv, world):
    tangent = asset.get_editor_property("tangent_space_normal")
    normal = vector_space(asset,original,True) if tangent else original
    # Reconstruct the actual mapping frame. A tangent-space normal map pasted onto
    # a differently oriented wall/UV island would otherwise light from the wrong side.
    combined = mat.shader(asset, """
        float3 N = normalize(Base);
        float3 px=ddx(P), py=ddy(P);
        float2 ux=ddx(UV), uy=ddy(UV);
        float det=ux.x*uy.y-ux.y*uy.x;
        float3 T=(px*uy.y-py*ux.y)*sign(det), B=(py*ux.x-px*uy.x)*sign(det);
        T-=N*dot(N,T); B-=N*dot(N,B);
        T*=rsqrt(max(1.e-15,dot(T,T))); B*=rsqrt(max(1.e-15,dot(B,B)));
        return normalize(N + (T*Grain.x+B*Grain.y)*(Strength/max(.35,Grain.z)));
        """, {"Base":normal, "P":world, "UV":uv, "Grain":grain, "Strength":strength},
        mat.OUTPUT.CMOT_FLOAT3)
    return vector_space(asset,combined,False) if tangent else combined


def detail(asset, finish, anchored=False):
    source = finish.source
    info = record(source)
    reference_pin = PROP.MP_ROUGHNESS if "surface" in info["maps"] else PROP.MP_NORMAL
    current = EDIT.get_material_property_input_node(asset, reference_pin)
    if current and current.get_editor_property("desc") == MARK:
        return False
    world = position(asset)
    coords = coordinates(asset,source,finish.span or info["tile_cm"],anchored,world)
    area_mask = None
    if asset.get_name().lower() in ("m_worker_0", "m_walker_0"):
        # These two characters have a single atlas for skin, eyes, footwear and clothes.
        rest = mat.expression(asset,unreal.MaterialExpressionVertexInterpolator)
        mat.link(mat.expression(asset,unreal.MaterialExpressionPreSkinnedPosition),rest,"")
        bounds = mat.expression(asset,unreal.MaterialExpressionPreSkinnedLocalBounds)
        area_mask = mat.shader(asset,"""
            float h=(P.z-Low.z)/max(.001,High.z-Low.z);
            float skin=smoothstep(.015,.075,Base.r-Base.g)*smoothstep(.005,.045,Base.g-Base.b);
            return smoothstep(.07,.16,h)*(1.-smoothstep(.78,.88,h))*(1.-skin);
            """,{"P":rest,"Low":(bounds,"Min"),"High":(bounds,"Max"),
                 "Base":input_pin(asset,PROP.MP_BASE_COLOR,(.18,.18,.18))},mat.OUTPUT.CMOT_FLOAT1)
    elif asset.get_name() == "M_SirensTrim":
        # The second half of this atlas is a painted decal, the first holds the lanterns.
        atlas = mat.expression(asset,unreal.MaterialExpressionTextureCoordinate,coordinate_index=1)
        area_mask = mat.shader(asset,"return 1.-step(.25,Slot.x);",{"Slot":atlas},mat.OUTPUT.CMOT_FLOAT1)
    def strength(value):
        constant = mat.number(asset,value)
        if area_mask:
            return mat.shader(asset,"return Amount*Mask;",{"Amount":constant,"Mask":area_mask},mat.OUTPUT.CMOT_FLOAT1)
        return constant
    if source == "lee_perry_smith":
        # Mirror a cheek patch of the measured displacement field, away from lids, mouth and UV seams.
        coords = mat.shader(asset,"return float2(.337,.417)+abs(frac(UV*.5)*2.-1.)*float2(.062,.046);",
                            {"UV":coords},mat.OUTPUT.CMOT_FLOAT2)
        heights = []
        for du,dv in [(0,0),(1,0),(0,1)]:
            shifted = coords if not (du or dv) else mat.shader(asset,f"return UV+float2({du},{dv})/4096.;",
                                                {"UV":coords},mat.OUTPUT.CMOT_FLOAT2)
            heights.append((sample(asset,source,"height",shifted),"R"))
        grain = mat.shader(asset,"return normalize(float3(18.*(H-X),18.*(H-Y),1.));",
                           dict(zip(("H","X","Y"),heights)),mat.OUTPUT.CMOT_FLOAT3)
    else:
        grain = sample(asset,source,"normal",coords,160) if "normal" in info["maps"] else None
    if grain:
        n = combine_normal(asset,input_pin(asset,PROP.MP_NORMAL,(0.,0.,1.)),grain,strength(finish.relief),coords,world)
        mat.assign(n,PROP.MP_NORMAL)
    if "color" in info["maps"]:
        colour_code = """
            float luma = dot(Pigment,float3(.2126,.7152,.0722));
            float grain = luma / max(.012,Mean);
            float3 result = Base * lerp(1.,clamp(grain,.42,1.76),Strength);
            """
        if source == "abalone_nacre":
            colour_code += "result *= lerp(1.,clamp(Pigment/max(.02,luma),.65,1.42),.45);"
        colour = mat.shader(asset,colour_code + "return result;", {"Base":input_pin(asset,PROP.MP_BASE_COLOR,(.18,.18,.18)),
                  "Pigment":sample(asset,source,"color",coords), "Mean":mat.number(asset,info["mean_luminance"]),
                  "Strength":strength(finish.colour)},mat.OUTPUT.CMOT_FLOAT3)
        mat.assign(colour,PROP.MP_BASE_COLOR)
    if "surface" in info["maps"]:
        channel = "G" if info["maps"]["surface"]["channel"] == "arm" else "R"
        rough = mat.shader(asset,"return saturate(Base.r + Strength*(Grain-Mean));",
                           {"Base":input_pin(asset,PROP.MP_ROUGHNESS,.5),
                            "Grain":(sample(asset,source,"surface",coords,320),channel),
                            "Mean":mat.number(asset,info["mean_roughness"]),
                            "Strength":strength(finish.roughness)}, mat.OUTPUT.CMOT_FLOAT1)
        mat.assign(rough,PROP.MP_ROUGHNESS)
    EDIT.get_material_property_input_node(asset,reference_pin).set_editor_property("desc",MARK)
    return True


def seabed_sediment(asset):
    """World-anchored tidal sand, algal turf and shell gravel across adjoining meshes."""
    world = position(asset)
    uv = mat.shader(asset,"return P.xy/450.;",{"P":world},mat.OUTPUT.CMOT_FLOAT2)
    rubble_uv = mat.shader(asset,"return (P.xy + 11.*float2(sin(P.y*.0017),cos(P.x*.0023)))/200.;",
                           {"P":world},mat.OUTPUT.CMOT_FLOAT2)
    flat = mat.number(asset,(0.,0.,1.))
    up = vector_space(asset,flat,True)
    gravel = {k:sample(asset,"coral_ground_02",k,rubble_uv) for k in ("color","normal","surface")}
    weights = mat.shader(asset,"""
        float2 m=P.xy*.01;
        float2 w=m+2.7*float2(sin(m.y*.15+m.x*.07),cos(m.x*.13-m.y*.04));
        float bank=.48+.24*sin(dot(w,float2(.21,.17)))+.19*cos(w.y*.47-w.x*.08)
                       +.12*sin(w.x*1.17+w.y*.91);
        float turf=smoothstep(.26,.73,bank+.32*(Grain.g-.25));
        float chips=smoothstep(.26,.82,bank+.36*length(normalize(N).xy)+.19*sin(w.x*.72-w.y*.31));
        return float2(chips,turf*(1.-.58*smoothstep(2300.,4200.,-P.z)));
        """,{"P":world,"N":up,"Grain":gravel["color"]},mat.OUTPUT.CMOT_FLOAT2)
    colour = mat.shader(asset,"""
        float3 sediment=lerp(Sand*float3(.74,.68,.54),Gravel*.89,Mask.x);
        return sediment*lerp(1.,float3(.34,.49,.26),Mask.y);
        """,{"Sand":sample(asset,"aerial_beach_01","color",uv),"Gravel":gravel["color"],
             "Mask":weights},mat.OUTPUT.CMOT_FLOAT3)
    grain = mat.shader(asset,"return normalize(lerp(Sand,Gravel,.12+.80*Mask.x));",
                       {"Sand":sample(asset,"aerial_beach_01","normal",uv),"Gravel":gravel["normal"],
                        "Mask":weights},mat.OUTPUT.CMOT_FLOAT3)
    rough = mat.shader(asset,"return lerp(.81,Gravel.g,.6*Mask.x)+.06*Mask.y;",
                       {"Gravel":gravel["surface"],"Mask":weights},mat.OUTPUT.CMOT_FLOAT1)
    water = mat.shader(asset,"""
        float day = .82*smoothstep(4.,400.,dot(Sun,float3(.21,.72,.07)));
        float cosine = saturate(Dir.z);
        float path = max(0.,-P.z)/sqrt(1.-(1.-cosine*cosine)/(1.333*1.333));
        return float4(day*Sun*cosine*exp(-Extinction*path)/3.141593,1.-day);
        """,{"Sun":mat.expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
             "Dir":mat.expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection),
             "Extinction":mat.number(asset,mat.WATER_EXTINCTION_CM),"P":world},mat.OUTPUT.CMOT_FLOAT4)
    weight = mat.shader(asset,"return smoothstep(27.,115.,-P.z);",{"P":world},mat.OUTPUT.CMOT_FLOAT1)
    # Keep shallow ground lit by the scene so sunlight is cut off under the pier.
    deep = mat.shader(asset,"return smoothstep(820.,1750.,-P.z);",{"P":world},mat.OUTPUT.CMOT_FLOAT1)
    pigment = mat.shader(asset,"return Color*.75*lerp(1.,Water.a,Deep);",
                         {"Color":colour,"Water":water,"Deep":deep},mat.OUTPUT.CMOT_FLOAT3)
    emission = mat.shader(asset,"return Color*.75*Water.rgb*Deep;",
                          {"Color":colour,"Water":water,"Deep":deep},mat.OUTPUT.CMOT_FLOAT3)
    normal = combine_normal(asset,flat,grain,mat.number(asset,.87),rubble_uv,world)
    for prop, new, default in ((PROP.MP_BASE_COLOR,pigment,(.18,.18,.18)),
                               (PROP.MP_NORMAL,normal,(0.,0.,1.)), (PROP.MP_ROUGHNESS,rough,.7),
                               (PROP.MP_SPECULAR,mat.number(asset,.018),.5),
                               (PROP.MP_EMISSIVE_COLOR,emission,(0.,0.,0.))):
        blend = EDIT.get_material_property_input_node(asset,prop)
        if not blend or blend.get_editor_property("desc") != "Continuous seabed sediment":
            original = input_pin(asset,prop,default)
            blend = mat.expression(asset,unreal.MaterialExpressionLinearInterpolate)
            if isinstance(original,tuple):
                mat.link(original[0],blend,"A",original[1])
            else:
                mat.link(original,blend,"A")
        mat.link(new,blend,"B")
        mat.link(weight,blend,"Alpha")
        blend.set_editor_property("desc",SEABED_MARK)
        mat.assign(blend,prop)


def specialize_seabed(asset):
    """Keep the original graph at the shore and compile only its sediment branch at depth."""
    props = (PROP.MP_BASE_COLOR, PROP.MP_NORMAL, PROP.MP_SPECULAR,
             PROP.MP_EMISSIVE_COLOR, PROP.MP_ROUGHNESS)
    roots = [EDIT.get_material_property_input_node(asset, prop) for prop in props]
    if all(isinstance(node, unreal.MaterialExpressionStaticSwitchParameter) and
           str(node.get_editor_property("parameter_name")) == OFFSHORE_SWITCH for node in roots):
        return
    if not all(isinstance(node, unreal.MaterialExpressionLinearInterpolate) and
               node.get_editor_property("desc") == SEABED_MARK for node in roots):
        raise RuntimeError("Rebuild the coastal ground sediment layers before specializing them")

    def select(shallow, deep, y):
        node = mat.expression(asset, unreal.MaterialExpressionStaticSwitchParameter,
                              -180, y, parameter_name=OFFSHORE_SWITCH, default_value=False, desc=SEABED_MARK)
        mat.link(deep, node, "True")
        mat.link(shallow, node, "False")
        return node

    # Below -115 cm all five shoreline lerps select their B input.
    # Leave the parent's coat pins alone. Only the offshore instance
    # omits that lobe, on meshes which never reach the wet sand.
    for i, (prop, node) in enumerate(zip(props, roots)):
        deep = EDIT.get_inputs_for_material_expression(asset, node)[1]
        mat.assign(select(node, deep, 1800 + 190*i), prop)


def save_seabed_instance(ground):
    name = "MI_OffshoreSediment"
    folder = f"{mat.ROOT}/Materials"
    path = f"{folder}/{name}"
    instance = (mat.ASSETS.load_asset(path) if mat.ASSETS.does_asset_exist(path) else
                mat.TOOLS.create_asset(name,folder,unreal.MaterialInstanceConstant,
                                       unreal.MaterialInstanceConstantFactoryNew()))
    EDIT.set_material_instance_parent(instance,ground)
    overrides = instance.get_editor_property("base_property_overrides")
    overrides.set_editor_property("override_shading_model", True)
    overrides.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    instance.set_editor_property("base_property_overrides", overrides)
    EDIT.set_material_instance_static_switch_parameter_value(instance,OFFSHORE_SWITCH,True)
    if not EDIT.get_material_instance_static_switch_parameter_value(instance,OFFSHORE_SWITCH):
        raise RuntimeError("The offshore material did not select the sediment branch")
    if not mat.ASSETS.save_loaded_asset(instance,only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {path}")


def apply(asset):
    folder, _, filename = asset.get_path_name().split(".")[0].rpartition("/")
    name = filename.removeprefix("M_")
    seabed = (folder == "/Game/Coastal/Materials" and name in ("CoastalGround","VolcanicRock")
              or folder == "/Game/MegaIsland/Materials" and name == "Ground")
    if seabed:
        colour = EDIT.get_material_property_input_node(asset,PROP.MP_BASE_COLOR)
        if colour and colour.get_editor_property("desc") == SEABED_MARK:
            return False
    finish = finish_for(folder,name)
    changed = False
    if finish:
        static = folder == "/Game/Materials" or (folder.endswith("MegaIsland/Materials") and "_" not in name)
        changed = detail(asset,finish,anchored=static)
    if seabed:
        seabed_sediment(asset)
    return changed or seabed


def street_samples(asset, source, world):
    uv = projected_uv(asset,world,record(source)["tile_cm"])
    nodes = {label:sample(asset,source,role,uv,180*i)
            for i,(label,role) in enumerate((("color","color"),("normal","normal"),("roughness","surface")))}
    nodes["normal"] = combine_normal(asset,mat.number(asset,(0.,0.,1.)),nodes["normal"],mat.number(asset,1.),uv,world)
    return nodes
