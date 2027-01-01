"""Author the Coral Pass material graphs in the Unreal Editor."""

import json
import math
import os
from pathlib import Path

import unreal

from coastal_layout import LAYOUT, VOLCANO_RIM, VOLCANO_X, VOLCANO_Y
from pirate_ship import ATLASES, CELL, GUTTER


ROOT = "/Game/Coastal"
ASSETS = unreal.EditorAssetLibrary
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EDIT = unreal.MaterialEditingLibrary
PROP = unreal.MaterialProperty
OUTPUT = unreal.CustomMaterialOutputType
MAT = unreal.MaterialShadingModel
WATER_EXTINCTION_CM = (.00384, .00103, .00068)
FOAM_ALBEDO = (.80, .86, .90)
# The folded film atlas spans about three metres at the surface. Its
# second layer resolves the smaller bubbles inside the pockets.
FOAM_GRAIN_SCALE = 2.85
CHANNEL_BUOY_MODELS = ("OceanBuoy", "GreenBuoy")


def expression(material, cls, x=-480, y=0, **properties):
    create = (EDIT.create_material_expression_in_function if isinstance(material, unreal.MaterialFunction)
              else EDIT.create_material_expression)
    node = create(material, cls, x, y)
    for name, value in properties.items():
        node.set_editor_property(name, value)
    return node


def number(material, value, y=0):
    if isinstance(value, tuple):
        return expression(material, unreal.MaterialExpressionConstant3Vector, y=y,
                          constant=unreal.LinearColor(*value, 1))
    return expression(material, unreal.MaterialExpressionConstant, y=y, r=value)


def parameter(material, name, value):
    return expression(material, unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)


def yacht_wetness(asset):
    return expression(asset, unreal.MaterialExpressionScalarParameter, parameter_name="SurfaceWetness",
                      use_custom_primitive_data=True, primitive_data_index=0)


def link(source, target, pin, output=""):
    if not EDIT.connect_material_expressions(source, output, target, pin):
        raise RuntimeError(f"Could not connect {source.get_name()} {output!r} to {target.get_name()} {pin!r}")


def assign(node, prop, output=""):
    if not EDIT.connect_material_property(node, output, prop):
        raise RuntimeError(f"Could not connect {node.get_name()} to {prop}")


def shader(material, code, inputs, out, y=0):
    node = expression(material, unreal.MaterialExpressionCustom, -120, y, code=code, output_type=out)
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    for pin, source in inputs.items():
        if isinstance(source, tuple):
            link(source[0], node, pin, source[1])
        else:
            link(source, node, pin)
    return node


def material(name, shading=MAT.MSM_DEFAULT_LIT, blend=unreal.BlendMode.BLEND_OPAQUE, two_sided=False):
    path = f"{ROOT}/Materials/{name}"
    if ASSETS.does_asset_exist(path):
        asset = ASSETS.load_asset(path)
        # The editor can compile immediately while detaching the graph. Retire the
        # single-layer model before removing its required optical output.
        if asset.get_editor_property("shading_model") in (MAT.MSM_SINGLE_LAYER_WATER, MAT.MSM_FROM_MATERIAL_EXPRESSION):
            asset.set_editor_property("shading_model", MAT.MSM_DEFAULT_LIT)
        unreal.CoralMaterialAuthoring.reset_graph(asset)
    else:
        asset = TOOLS.create_asset(name, f"{ROOT}/Materials", unreal.Material, unreal.MaterialFactoryNew())
    asset.set_editor_property("shading_model", shading)
    asset.set_editor_property("blend_mode", blend)
    asset.set_editor_property("two_sided", two_sided)
    return asset


def apply_distance_visibility(asset):
    name = asset.get_name()
    # At seabed visibility ranges, scattering hides the final grass cull.
    foliage_start = {"M_DuneGrass": 6500/10800,
                     "M_Fern02_0": 10500/14500, "M_Anthurium_0": 10500/14500, "M_LawnBlades": 2100/3900}
    if name not in foliage_start and name not in ("M_CrabRed", "M_CrabBlue", "M_ReefCoral", "M_BenthicLife") and not name.startswith("M_Find"):
        return False
    mask = PROP.MP_OPACITY_MASK
    original = EDIT.get_material_property_input_node(asset, mask)
    marker = "Coastal distance coverage"
    if original and original.get_editor_property("desc") == marker:
        return False
    output = EDIT.get_material_property_input_node_output_name(asset, mask) if original else ""
    eye = expression(asset, unreal.MaterialExpressionCameraPositionWS)
    position = expression(asset, unreal.MaterialExpressionWorldPosition)
    if name in foliage_start:
        # Conventional instances supply their own fade. The Nanite proxy supplies the
        # scalability-adjusted draw limit, but its material has no per-instance fade interpolator.
        coverage = shader(asset, """
            #if IS_NANITE_PASS
              float endSq = GetPrimitiveData(Parameters).InstanceDrawDistanceMinMaxSquared.y;
              if (endSq > 0.) {
                float endCm = sqrt(endSq);
                return 1. - smoothstep(StartFraction * endCm, .98 * endCm, distance(Eye, P));
              }
            #endif
            return Fade;
            """, {"Eye": eye, "P": position, "StartFraction": number(asset, foliage_start[name]),
                  "Fade": expression(asset, unreal.MaterialExpressionPerInstanceFadeAmount)}, OUTPUT.CMOT_FLOAT1)
    else:
        limit = expression(asset, unreal.MaterialExpressionScalarParameter, parameter_name="CoastalDetailRange",
                           use_custom_primitive_data=True, primitive_data_index=12, default_value=0.)
        coverage = shader(asset, """
            if (RangeCm <= 0.) return 1.;
            return 1. - smoothstep(.60 * RangeCm, RangeCm, distance(Eye, P));
            """, {"Eye": eye, "P": position, "RangeCm": limit}, OUTPUT.CMOT_FLOAT1)

    dither = expression(asset, unreal.MaterialExpressionMaterialFunctionCall)
    function = unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA.DitherTemporalAA")
    if not dither.set_material_function(function):
        raise RuntimeError(f"Could not bind distance dithering on {name}")
    link(coverage, dither, "Alpha Threshold")
    final = dither
    if original:
        final = expression(asset, unreal.MaterialExpressionMultiply)
        link(original, final, "A", output)
        link(dither, final, "B")
    final.set_editor_property("desc", marker)
    asset.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    assign(final, mask)
    return True


def save(asset):
    from world_surfaces import apply, specialize_seabed, save_seabed_instance
    apply(asset)
    apply_distance_visibility(asset)
    if asset.get_name() == "M_CoastalGround":
        # A per-pixel change of shading model leaves a visible seam where
        # the wet sand dries. Keep the entire shore on the same BRDF.
        asset.set_editor_property("shading_model", MAT.MSM_CLEAR_COAT)
        specialize_seabed(asset)
    if asset.get_name() in ("M_TidalRock", "M_Boulder", "M_DuneGrass"):
        EDIT.set_base_material_usage(asset, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    EDIT.recompile_material(asset)
    if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {asset.get_path_name()}")
    if asset.get_name() == "M_CoastalGround":
        save_seabed_instance(asset)
    return asset


def import_texture(directory, name, semantic):
    png = directory / f"{name}.png"
    tga = directory / f"{name}.tga"
    path = png if png.is_file() else tga if tga.is_file() else directory / f"{name}.jpg"
    target = f"{ROOT}/Textures/{name}"
    texture = ASSETS.load_asset(target) if ASSETS.does_asset_exist(target) else None
    refresh = name in os.environ.get("SAILING_REIMPORT_TEXTURES","").split(",")
    if not texture or refresh:
        task = unreal.AssetImportTask()
        task.filename = str(path)
        task.destination_path = f"{ROOT}/Textures"
        task.automated = True
        task.save = True
        task.replace_existing = refresh
        TOOLS.import_asset_tasks([task])
        texture = ASSETS.load_asset(target)
    if not texture:
        raise RuntimeError(f"Could not import {path}")
    if semantic == "normal" and texture.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_NORMALMAP:
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
    if semantic == "height" and texture.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_GRAYSCALE:
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_GRAYSCALE)
    if semantic in ("normal", "linear", "height") and texture.get_editor_property("srgb"):
        texture.set_editor_property("srgb", False)
    ASSETS.save_loaded_asset(texture)
    unreal.log(f"Coral Pass texture {name}: {texture.blueprint_get_size_x()} × {texture.blueprint_get_size_y()}")
    return texture


def import_textures(source):
    assets = {}
    for name in ("aerial_beach_01", "boulder_01", "coast_rocks_03", "palm_tree_bark", "rock_face", "wooden_planks"):
        data = {"color": ("diff", "color"), "normal": ("nor_dx", "normal")}
        data["roughness"] = ("arm" if name in ("coast_rocks_03", "boulder_01") else "rough", "linear")
        assets[name] = {kind: import_texture(source / name, f"{name}_{suffix}_4k", semantic)
                        for kind, (suffix, semantic) in data.items()}
    return assets


def baked_maps(source, name):
    folder = source / "model_maps"
    normal = import_texture(folder, f"{name}_normal", "normal")
    if not normal.get_editor_property("flip_green_channel"):
        normal.set_editor_property("flip_green_channel", True)
        ASSETS.save_loaded_asset(normal, only_if_is_dirty=False)
    return {"color": import_texture(folder, f"{name}_diff", "color"), "normal": normal,
            "roughness": import_texture(folder, f"{name}_arm", "linear")}


def texture_nodes(asset, textures):
    sampler = unreal.MaterialSamplerType
    types = {"color": sampler.SAMPLERTYPE_COLOR, "emissive": sampler.SAMPLERTYPE_COLOR,
             "normal": sampler.SAMPLERTYPE_NORMAL,
             "roughness": sampler.SAMPLERTYPE_LINEAR_COLOR, "opacity": sampler.SAMPLERTYPE_LINEAR_GRAYSCALE}
    return {kind: expression(asset, unreal.MaterialExpressionTextureSample, y=i * 175, texture=texture,
                             sampler_type=types[kind])
            for i, (kind, texture) in enumerate(textures.items())}


def submerged_specular(asset, world):
    # At a mineral/water interface the index contrast is small (1.5 vs 1.333).
    # The reflected sunlight has also crossed the water column on its way in.
    reflectance = shader(asset, """
        float depth=max(0,-P.z);
        return lerp(.50,.024*exp(-depth*.0013),smoothstep(0.,52.,depth));
        """, {"P":world}, OUTPUT.CMOT_FLOAT1)
    assign(reflectance,PROP.MP_SPECULAR)


def weathering(asset):
    """Shared, world-anchored exposure, vertical runoff and retained rain film."""
    name = "MF_CoastalWeathering"
    path = f"{ROOT}/Materials/{name}"
    if ASSETS.does_asset_exist(path):
        function = ASSETS.load_asset(path)
    else:
        function = TOOLS.create_asset(name, f"{ROOT}/Materials", unreal.MaterialFunction,
                                      unreal.MaterialFunctionFactoryNew())
        world = expression(function, unreal.MaterialExpressionWorldPosition,
                           world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
        wind = expression(function, unreal.MaterialExpressionCollectionParameter, y=200,
                          collection=coastal_weather_collection(), parameter_name="WindAndRain")
        masks = shader(function, """
            struct Field {
                float hash(float2 v) {
                    float3 q=frac(v.xyx*float3(.1031,.1030,.0973));
                    q+=dot(q,q.yzx+33.33);
                    return frac((q.x+q.y)*q.z);
                }
                float noise(float2 p) {
                    float2 i=floor(p), f=frac(p);
                    f=f*f*(3.-2.*f);
                    return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
                                lerp(hash(i+float2(0,1)),hash(i+1),f.x),f.y);
                }
            };
            Field field;
            float3 m=P*.01;
            float2 p=m.xy+float2(.21,-.13)*m.z;
            float macro=.64*field.noise(p*.18)+.36*field.noise(p*.71+4.32);
            float drip=field.noise(m.xy*5.4+float2(.14,.21)*m.z+macro);
            float streak=smoothstep(.48,.83,drip)*(1.-smoothstep(.05,.32,length(fwidth(p))));
            return float3(macro,streak,saturate(Weather.z*(.66+.35*macro+.28*streak)));
            """, {"P":world,"Weather":wind}, OUTPUT.CMOT_FLOAT3)
        out = expression(function, unreal.MaterialExpressionFunctionOutput, x=210, output_name="Masks")
        link(masks,out,"")
        EDIT.update_material_function(function)
        if not ASSETS.save_loaded_asset(function, only_if_is_dirty=False):
            raise RuntimeError(f"Could not save {path}")
    call = expression(asset, unreal.MaterialExpressionMaterialFunctionCall)
    if not call.set_material_function(function):
        raise RuntimeError(f"Could not bind {path}")
    return call


def pbr(name, textures, arm=False, wet=False, two_sided=False, rain_on_timber=False, skin=False):
    asset = material(name, MAT.MSM_SUBSURFACE_PROFILE if skin else MAT.MSM_DEFAULT_LIT, two_sided=two_sided)
    nodes = texture_nodes(asset, textures)
    color = nodes["color"]
    rough, channel = nodes["roughness"], "G" if arm else "R"
    if wet:
        world = expression(asset, unreal.MaterialExpressionWorldPosition)
        submerged_specular(asset,world)
        wet_line = shader(asset, ROCK_MODEL + """
            float3 p=P*.01;
            [branch] if (p.z<-.90 || p.z>1.6) return p.z<0 ? 1 : 0;
            SailingWaterMath w;
            float4 coast=w.Coast(p.x,p.y);
            [branch] if (coast.x<=-8 || coast.x>=38) return 1-smoothstep(-.24,.48,p.z);
            TidalRocks rocks;
            float4 bend, flow=rocks.Read(RockFlow,p.xy,coast.w,bend);
            float2 unused;
            float4 wash=rocks.Wash(RockWash,RockWashSampler,w.RockTile(p.x,p.y,coast.w),T,unused,false);
            float index=w.ProfileIndex(coast.x);
            int2 i=int2((int)index,2*(int)coast.w);
            float4 a=Profile.Load(int3(i,0)), b=Profile.Load(int3(i+int2(1,0),0));
            float4 da=Profile.Load(int3(i+int2(0,1),0)), db=Profile.Load(int3(i+1,0));
            float clock=T+w.Peel(p.x,p.y,coast.w).x+flow.x;
            float level=w.Roller(coast.x,clock,Scale,coast.w,a,b,da,db,frac(index)).x
                       +.84*sqrt(min(Scale,2.5))*w.BoreWindow(coast.x).x*wash.x;
            float behind=w.Roller(coast.x,clock-.82,Scale,coast.w,a,b,da,db,frac(index)).x;
            float wet=smoothstep(-.065,.025,level-p.z);
            float draining=smoothstep(-.08,.06,behind-p.z)*(.53+.18*wash.a);
            return max(wet,draining);
            """,{"P":world,"T":parameter(asset,"SeaTime",0),"Scale":parameter(asset,"SeaScale",1),
                 "RockFlow":survey_texture(asset,"RockFlow"),"RockWash":survey_texture(asset,"RockWash"),
                 "Profile":survey_texture(asset,"SurfProfile")},OUTPUT.CMOT_FLOAT1)
        from world_surfaces import projected_uv, sample, combine_normal
        # Permanent growth follows tidal height and pockets in the scan.
        # The specular film follows the live breaker and rainfall instead.
        aging = shader(asset, """
            float height=P.z*.01+.27*(Masks.x-.5)+.09*(Grain-.5);
            float salt=smoothstep(-.42,.02,height)*(1.-smoothstep(.12,.73,height));
            float growth=salt*smoothstep(.25,.74,.64*Masks.x+.27*(1.-AO)+.32*Grain);
            return float3(growth,max(Wash,Masks.z),.86+.18*Masks.x-.11*Masks.y);
            """, {"P":world,"Masks":weathering(asset),"AO":(rough,"R"),"Grain":(rough,channel),
                  "Wash":wet_line},OUTPUT.CMOT_FLOAT3)
        color = shader(asset, """
            float3 stone=Albedo*Age.z*lerp(1.,float3(.42,.67,.28),Age.x);
            return clamp(stone*(1.-.40*Age.y),.008,.78);
            """,{"Albedo":color,"Age":aging},OUTPUT.CMOT_FLOAT3)
        rough = shader(asset,"return lerp(clamp(Value+.08*Age.x,.40,.95),.17+.18*Value,Age.y);",
                       {"Value":(rough,channel),"Age":aging},OUTPUT.CMOT_FLOAT1,180)
        uv = projected_uv(asset,world,47.)
        grain = sample(asset,"rock_face","normal",uv)
        nodes["normal"] = combine_normal(asset,nodes["normal"],grain,number(asset,.21),uv,world)
        if name == "M_Boulder":
            # Break the hard intersection along the lower rim only. Depth in cm,
            # scaled down for pebbles. Leave the surveyed wave barrier unchanged.
            offset = shader(asset, """
                float lower=1.-smoothstep(-.24,.04,(P.z-Centre.z)/max(Radius,1.));
                float close=1.-smoothstep(520.,960.,length(P-Eye));
                return min(.018*Radius,1.25)*lower*close*saturate(.18+1.65*(1.-AO));
                """, {"P":world, "Centre":expression(asset,unreal.MaterialExpressionObjectPositionWS),
                      "Radius":expression(asset,unreal.MaterialExpressionObjectRadius),
                      "Eye":expression(asset,unreal.MaterialExpressionCameraPositionWS),
                      "AO":(nodes["roughness"],"R")},OUTPUT.CMOT_FLOAT1)
            unreal.CoralMaterialAuthoring.set_pixel_depth_offset(asset,offset)
        channel = ""
    if rain_on_timber:
        film = yacht_wetness(asset)
        color = shader(asset,"return Grain*lerp(1.,.60,Film);",{"Grain":color,"Film":film},OUTPUT.CMOT_FLOAT3)
        rough = shader(asset,"return lerp(Dry,.17+.12*Dry,Film);",
                       {"Dry":(rough,channel),"Film":film},OUTPUT.CMOT_FLOAT1)
        channel = ""
    assign(color, PROP.MP_BASE_COLOR)
    assign(nodes["normal"], PROP.MP_NORMAL)
    assign(rough, PROP.MP_ROUGHNESS, channel)
    if arm:
        assign(nodes["roughness"], PROP.MP_AMBIENT_OCCLUSION, "R")
        if not skin and not wet:
            assign(nodes["roughness"], PROP.MP_METALLIC, "B")
    if skin:
        assign(number(asset, .78), PROP.MP_OPACITY)
    return save(asset)


def pirate_finish(source, atlas):
    cols, rows, _ = ATLASES[atlas]
    masked = atlas == "Trim"
    blend = unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE
    asset = material(f"M_Sirens{atlas}", blend=blend, two_sided=True)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate, coordinate_index=0)
    origin = expression(asset, unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    footprint = f"float2({(1-2*GUTTER/CELL)/cols:.9f}, {(1-2*GUTTER/CELL)/rows:.9f})"
    inset = f"float2({GUTTER/CELL/cols:.9f}, {GUTTER/CELL/rows:.9f})"
    coords = shader(asset, f"return Origin + {inset} + frac(UV)*{footprint};", {"Origin":origin, "UV":uv}, OUTPUT.CMOT_FLOAT2)
    # Differentiate before the wrap so tiled tarred rope and spars keep the correct mip across seams.
    dx = shader(asset, f"return ddx(UV)*{footprint};", {"UV":uv}, OUTPUT.CMOT_FLOAT2)
    dy = shader(asset, f"return ddy(UV)*{footprint};", {"UV":uv}, OUTPUT.CMOT_FLOAT2)
    sampler = unreal.MaterialSamplerType
    samples = {}
    for key, semantic, kind in (("Color", "color", sampler.SAMPLERTYPE_COLOR),
                                ("Normal", "normal", sampler.SAMPLERTYPE_NORMAL),
                                ("Finish", "linear", sampler.SAMPLERTYPE_LINEAR_COLOR),
                                ("Glow", "color", sampler.SAMPLERTYPE_COLOR)):
        tex = import_texture(source / "model_maps", f"T_Sirens{atlas}_{key}", semantic)
        if semantic == "normal" and not tex.get_editor_property("flip_green_channel"):
            tex.set_editor_property("flip_green_channel", True)
            ASSETS.save_loaded_asset(tex, only_if_is_dirty=False)
        node = expression(asset, unreal.MaterialExpressionTextureSample, texture=tex, sampler_type=kind,
                          mip_value_mode=unreal.TextureMipValueMode.TMVM_DERIVATIVE)
        link(coords, node, "UVs")
        link(dx, node, "DDX(UVs)")
        link(dy, node, "DDY(UVs)")
        samples[key] = node
    assign(samples["Color"], PROP.MP_BASE_COLOR)
    assign(samples["Normal"], PROP.MP_NORMAL)
    assign(samples["Finish"], PROP.MP_ROUGHNESS, "R")
    assign(samples["Finish"], PROP.MP_METALLIC, "G")
    assign(samples["Glow"], PROP.MP_EMISSIVE_COLOR)
    if masked:
        assign(samples["Color"], PROP.MP_OPACITY_MASK, "A")
    return save(asset)


CAUSTICS = """
    float3 m = Position * .01;
    float depth = max(0.0, -m.z);
    float3 ray = refract(-SunDir,float3(0,0,1),1./1.333);
    float2 p = m.xy - ray.xy*(depth/max(.22,-ray.z));
    p += .32*float2(sin(p.y*1.66 - T*.83), cos(p.x*1.73 - T*.92));
    float a = sin(p.x*6.7 + sin(p.y*4.9 + T*.96)*.91 - T*1.9);
    float b = cos(p.y*6.3 + sin(p.x*4.3 - T*.75)*.87 + T*1.47);
    float c = abs(a + b + .33*sin(dot(p,float2(4.5,-5.4)) - T*1.2));
    float focus = (1 - smoothstep(.014,.21,c)) * (.38 + .62*abs(a*b));
    return focus * smoothstep(.02,.45,depth) * exp(-depth*.25) * (1-smoothstep(2,8,depth))
                 * smoothstep(.02,.22,SunDir.z);
"""


def caustics(asset, world):
    time = expression(asset, unreal.MaterialExpressionTime)
    sun = expression(asset, unreal.MaterialExpressionSkyAtmosphereLightDirection)
    return shader(asset, CAUSTICS, {"Position": world, "T": time, "SunDir": sun}, OUTPUT.CMOT_FLOAT1, 650)


def scene_denoise(name="M_CoastalDenoise"):
    """Suppress small luminance fluctuations on the resolved scene, before Slate."""
    asset = material(name, MAT.MSM_UNLIT)
    asset.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    asset.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)
    scene = expression(asset, unreal.MaterialExpressionSceneTexture,
                       scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    color = shader(asset, """
        // One 3x3 neighbourhood in display space, shared by the edge filter
        // and the isolated-pixel test. Do not feed the result back into TSR.
        float3 centre = Image.rgb;
        const float3 luma = float3(.2126,.7152,.0722);
        float lo = 1.e5, hi = -1.e5;
        float3 change = 0.;
        float weight = 2.;
        const float2 axes[4] = {float2(1,0),float2(0,1),float2(1,1),float2(1,-1)};
        [unroll] for (int axis=0; axis<4; ++axis)
        {
            // A matched pair along a strand can carry more contrast than
            // a single tap across it. Reuse the same eight texture fetches.
            float3 a = SceneTextureFetchFunc(Parameters, PPI_PostProcessInput0, axes[axis]).rgb;
            float3 b = SceneTextureFetchFunc(Parameters, PPI_PostProcessInput0, -axes[axis]).rgb;
            float3 reach = max(abs(a-centre),abs(b-centre));
            float extent = max(reach.r,max(reach.g,reach.b));
            float along = 1.-smoothstep(30./255.,84./255.,extent);
            [unroll] for (int side=0; side<2; ++side)
            {
                float3 tap = side==0 ? a : b;
                float value = dot(tap,luma);
                lo = min(lo,value);
                hi = max(hi,value);
                float3 delta = tap-centre;
                float3 d = abs(delta);
                // Flat response near zero so a noisy pixel cannot isolate
                // itself. Reject neighbours across colour edges as well.
                float contrast = max(d.r,max(d.g,d.b))*(255./42.);
                float range = saturate(1.-contrast*contrast);
                float w = max(range*range,.70*along)*(axis<2 ? 1. : .5);
                change += w*delta;
                weight += w;
            }
        }
        // The resolved image has already passed through temporal AA. Average
        // only nearly flat regions. Keep the local contrast of foliage, sail
        // silhouettes and long reflected streaks without sharpening the sky.
        float flat=1.-smoothstep(4./255.,23./255.,hi-lo);
        float3 result = centre + change/weight*lerp(.08,.56,flat);
        // A strand normally continues into a neighbour. Only pull a spike
        // back if all eight samples disagree and the surround is coherent.
        // Leave bright signals, stars and silhouettes against the sky alone.
        float y0 = dot(result,luma);
        float outlier = clamp(y0,lo,hi)-y0;
        float confidence = (1.-smoothstep(.055,.19,hi-lo))
                         * (1.-smoothstep(.15,.34,abs(outlier)));
        return max(0.,result+.78*confidence*outlier);
        """, {"Image": (scene, "Color")}, OUTPUT.CMOT_FLOAT3)
    assign(color, PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def underwater_optics(name):
    asset = material(name, MAT.MSM_UNLIT)
    asset.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    # Extinction and shafts depend on scene depth. Integrate at that resolution
    # after DOF, then reconstruct both the scene and its underwater lighting.
    asset.set_editor_property("blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_DOF)
    scene = expression(asset, unreal.MaterialExpressionSceneTexture,
                       scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    depth = expression(asset, unreal.MaterialExpressionSceneTexture,
                       scene_texture_id=unreal.SceneTextureId.PPI_SCENE_DEPTH)
    color = shader(asset, """
        float3 ray = -normalize(ViewRay);
        float meters = min(350., DepthCm.r*.01/max(.15,dot(ray,ResolvedView.ViewForward)));
        // Keep grazing rays in the water column. A hard elevation cutoff
        // abruptly exposes the sky between the sea mesh and the horizon.
        float exitPath = (max(0.,EyeDepth)+.018)/max(ray.z,.00001);
        float upward = smoothstep(.015,.23,ray.z);
        meters = lerp(meters,min(meters,exitPath),upward);
        // Camera-to-object extinction in inverse metres. Clear water transmits
        // about 70% of green light across 20 m of reef. Storms stir up sediment.
        float murk = lerp(1.,2.8,Weather) * (1.+.22*smoothstep(8.,35.,EyeDepth));
        // At shallow angles the underside reflects the submerged surroundings.
        // The first depth sample ends at the interface, before that reflected
        // light has crossed the water. Fade its extra path out at Snell's window.
        float reflected = smoothstep(-.035,.055,ray.z)*(1.-smoothstep(.56,.74,ray.z));
        float interfaceHit = smoothstep(-.12,.04,meters*ray.z-max(0.,EyeDepth));
        float opticalPath = meters + 9.*reflected*interfaceHit;
        float3 transmission = exp(-opticalPath*murk*float3(.096,.025,.012));
        float3 waterLight = Lighting * exp(-EyeDepth*.040) * float3(.035,.170,.245);
        float3 fromSun = refract(-SunDir,float3(0,0,1),1./1.333);
        float sunUp = smoothstep(.013,.21,SunDir.z);
        float phase = .72+.28*pow(saturate(dot(ray,-fromSun)),5)*sunUp;
        float shafts = 0.;
        [branch] if (Detail > .5)
        {
            // Project each sample in the water column back along the refracted
            // light direction. As the surface moves, the illuminated columns bend.
            float reach = min(meters,26.);
            [branch] if (sunUp > .01 && reach > .45)
            {
                int samples = Detail > 1.5 ? 14 : 8;
                [loop] for (int i=0; i<samples; ++i)
                {
                    float along = reach*(i+.5)/samples;
                    float z = max(0.,EyeDepth-along*ray.z);
                    float2 p = Eye.xy*.01 + along*ray.xy - fromSun.xy*z/max(.2,-fromSun.z);
                    p += .22*float2(sin(p.y*.8-T*.77),cos(p.x*.9-T*.62));
                    // Broad groups of converging surface facets cast distinct
                    // moving shafts, with darker channels between them.
                    float group = .5+.5*cos(.31*p.x+.14*p.y+.46*sin(.3*p.y)-T*.26);
                    float cells = abs(sin(dot(p,float2(.74,.46))+T*.79)
                                + .83*cos(dot(p,float2(-.63,.86))-T*.53));
                    float focus = (1.-smoothstep(.08,.48,cells))*smoothstep(.16,.88,group);
                    shafts += focus*exp(-.094*z-.064*along);
                }
                shafts *= (.78+2.4*pow(saturate(dot(ray,-fromSun)),4))*sunUp
                          * (1.-exp(-reach*.13))*(1.-.6*Weather)/samples;
            }
        }
        float3 volume = waterLight*phase*(1.-transmission);
        volume += Lighting * float3(.070,.224,.245) * shafts * (1.-transmission);
        // A wave can cover the near plane a frame before the eye crosses.
        // Begin with downward rays and finish on the upper part of the view.
        float submerged = smoothstep(-.09,-.015,EyeDepth-.12*max(0.,ray.z));
        return lerp(Image.rgb,Image.rgb*transmission + volume,submerged);
        """, {"Image": (scene, "Color"), "DepthCm": (depth,"Color"),
              "ViewRay": expression(asset,unreal.MaterialExpressionCameraVectorWS),
              "Eye": expression(asset,unreal.MaterialExpressionCameraPositionWS),
              "T": expression(asset,unreal.MaterialExpressionTime),
              "EyeDepth": parameter(asset,"EyeDepth",0), "Weather": parameter(asset,"Turbidity",0),
              "Detail": parameter(asset,"VolumeDetail",1), "Lighting": parameter(asset,"WaterLight",2500),
              "SunDir": expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection)}, OUTPUT.CMOT_FLOAT3)
    assign(color, PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def forest_floor_maps(source):
    name = "forest_leaves_04"
    folder = source / name
    normal = import_texture(folder, f"{name}_nor_gl_4k", "normal")
    if not normal.get_editor_property("flip_green_channel"):
        normal.set_editor_property("flip_green_channel", True)
        ASSETS.save_loaded_asset(normal)
    return {"color": import_texture(folder, f"{name}_diff_4k", "color"), "normal": normal,
            "roughness": import_texture(folder, f"{name}_rough_4k", "linear")}


GROVE_GRID = (4096, 2048)
GROVE_METRES = (-432., -530., .5)
GROVE_TEXTURE = "T_GroveFloor"


def sand_grains(asset, uv, span):
    # Keep a close layer of shell dust and small mineral clusters when
    # texture streaming has only loaded the large-scale beach mips.
    return shader(asset, """
        float2 p=UV*Span;
        float footprint=max(length(ddx(p)),length(ddy(p)));
        float nearFade=1.-smoothstep(.55,1.8,footprint);
        if (nearFade<=0.) return 0.;
        struct SandGrains
        {
            // Return the analytic slopes and tone of the same granular field.
            float3 SampleCell(float2 q)
            {
                float2 i=floor(q), f=frac(q);
                float4 ix=i.x+float4(0,1,0,1);
                float4 iy=i.y+float4(0,0,1,1);
                float4 x=frac(ix*.1031), y=frac(iy*.1030), z=frac(ix*.0973);
                float4 d=x*(y+33.33)+y*(z+33.33)+z*(x+33.33);
                float4 h=frac((x+y+2.*d)*(z+d))-.5;
                float2 s=f*f*(3.-2.*f);
                float2 rows=lerp(h.xz,h.yw,s.x);
                float2 slope=float2(lerp(h.y-h.x,h.w-h.z,s.y),rows.y-rows.x)*6.*f*(1.-f);
                return float3(slope,lerp(rows.x,rows.y,s.y));
            }
        };
        SandGrains grit;
        float3 shell=grit.SampleCell(p*.19+2.17);
        p+=.56*shell.xy;
        float2 rotated=float2(.8*p.x+.6*p.y,.8*p.y-.6*p.x);
        float3 grains=grit.SampleCell(rotated*.72+.37);
        float3 flecks=grit.SampleCell(p*1.72)*(1.-smoothstep(.18,.56,footprint));
        float2 slope=float2(.8*grains.x-.6*grains.y,.6*grains.x+.8*grains.y);
        float2 gradient=.076*flecks.xy+.049*slope+.026*shell.xy;
        float pigment=.42*flecks.z+.26*grains.z+.16*shell.z;
        return nearFade*float3(gradient,pigment);
        """, {"UV":uv,"Span":number(asset,span)}, OUTPUT.CMOT_FLOAT3)


def loose_sand(name):
    # The load and airborne grains move with the blade. Keep the same beach
    # scan in object UVs so highlights don't swim across the turning shovel.
    from world_surfaces import sample
    asset = material(name)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    paint = expression(asset, unreal.MaterialExpressionVertexColor)
    detail = sand_grains(asset,uv,24.)
    grain = {role: sample(asset, "aerial_beach_01", role, uv) for role in ("color", "normal", "surface")}
    assign(shader(asset, """
        float grit=dot(Albedo,float3(.21,.72,.07));
        float3 tint=lerp(float3(.45,.343,.193),float3(.319,.226,.122),Damp);
        float light=clamp(1.+1.45*(grit-.25)+.85*(R-.61),.74,1.28);
        return tint*light*lerp(.57,1.1,Exposure)*(1.+Grit.z);
        """, {"Albedo":grain["color"], "R":(grain["surface"],"R"), "Damp":(paint,"R"),
              "Exposure":(paint,"G"),"Grit":detail}, OUTPUT.CMOT_FLOAT3), PROP.MP_BASE_COLOR)
    assign(shader(asset, "return clamp(.31+.68*R-.14*Damp,.43,.93);",
                  {"R":(grain["surface"],"R"),"Damp":(paint,"R")}, OUTPUT.CMOT_FLOAT1), PROP.MP_ROUGHNESS)
    assign(shader(asset, "return normalize(float3(N.xy*.64-Grit.xy,N.z));",
                  {"N":grain["normal"],"Grit":detail}, OUTPUT.CMOT_FLOAT3), PROP.MP_NORMAL)
    assign(number(asset,.22), PROP.MP_SPECULAR)
    return save(asset)


def ground(textures, litter_maps):
    from world_surfaces import sample, record, combine_normal
    asset = material("M_CoastalGround", MAT.MSM_CLEAR_COAT)
    sand = texture_nodes(asset, textures["aerial_beach_01"])
    stone = texture_nodes(asset, textures["rock_face"])
    litter = texture_nodes(asset, litter_maps)
    paint = expression(asset, unreal.MaterialExpressionVertexColor)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    # The islands' tidal flats are sand. Rock outcrops use scanned geometry
    # with their own materials. Coarse terrain colours must not bleed those
    # upland and deep-bed pigments onto the flooded sand.
    substrate = shader(asset, """
        float flat=smoothstep(-420.,-140.,P.z)*(1.-smoothstep(52.,145.,P.z));
        return 1.-flat;
        """, {"P":world}, OUTPUT.CMOT_FLOAT1)
    rock_weight = shader(asset,"return Paint*Substrate;",{"Paint":(paint,"R"),"Substrate":substrate},OUTPUT.CMOT_FLOAT1)
    grass_weight = shader(asset,"return Paint*Substrate;",{"Paint":(paint,"G"),"Substrate":substrate},OUTPUT.CMOT_FLOAT1)
    stone_uv = shader(asset, """
        float2 p = P.xy*.01 + P.z*.0017*float2(.7,-.54);
        // Keep one continuous mapping for stone colour, normal and roughness.
        // Broad domain variation breaks the grid without UV jumps or new samples.
        float2 q=float2(dot(p,float2(.83,.56)),dot(p,float2(-.56,.83)));
        float2 warp=float2(sin(.17*q.y+.041*q.x),cos(.19*q.x-.036*q.y));
        warp+=.31*float2(sin(.47*q.x-.29*q.y),cos(.43*q.y+.23*q.x));
        return q*.32+.32*warp;
        """, {"P":world}, OUTPUT.CMOT_FLOAT2)
    for node in stone.values():
        link(stone_uv,node,"UVs")
    masks = weathering(asset)
    litter_uv = shader(asset, """
        float2 p=P.xy/150.;
        return p+.14*float2(M.x,M.x*.63);
        """, {"P":world,"M":masks}, OUTPUT.CMOT_FLOAT2)
    for node in litter.values():
        link(litter_uv, node, "UVs")
    grass_uv = shader(asset, """
        float2 p=P.xy*Scale;
        return float2(.8*p.x-.6*p.y,.6*p.x+.8*p.y)+.25*M.x;
        """, {"P":world,"Scale":number(asset,1./record("grass_ground")["tile_cm"]),"M":masks}, OUTPUT.CMOT_FLOAT2)
    meadow = {role:sample(asset,"grass_ground",role,grass_uv) for role in ("color","normal","surface")}
    # The woodland on the six original cays is planted in world space.
    # Clamp outside the survey so the layer cannot repeat on other islands.
    x, y, step = GROVE_METRES
    width, height = GROVE_GRID
    coord = shader(asset, f"return saturate((P.xy*.01-float2({x},{y}))/float2({width*step},{height*step}));",
                   {"P":world}, OUTPUT.CMOT_FLOAT2)
    roots = expression(asset, unreal.MaterialExpressionTextureSample,
                       texture=unreal.load_asset(f"{ROOT}/Textures/{GROVE_TEXTURE}"),
                       sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    link(coord, roots, "UVs")
    forest = shader(asset, """
        float edge=.36*(M.x-.5)+.42*(Leaf-.58);
        float patch=smoothstep(.33,.75,M.x+.14*(Leaf-.5));
        float fall=smoothstep(.12,.63,Root+edge*smoothstep(0.,.22,Root));
        float cover=max((.11+.65*patch)*smoothstep(.16,.63,Grass),fall);
        return cover*smoothstep(125.,270.,P.z)*(1.-.86*Rock);
        """, {"P":world,"Grass":grass_weight,"Rock":rock_weight,"M":masks,"Root":(roots,"R"),
              "Leaf":(litter["roughness"],"R")}, OUTPUT.CMOT_FLOAT1)
    submerged_specular(asset,world)
    light = caustics(asset, world)
    swash = shader(asset, ROCK_MODEL + """
        float3 p = P*.01;
        if (p.z < -.65) return float4(1,0,0,0);
        if (p.z > 1.45) return 0;
        SailingWaterMath water;
        float4 coast = water.Coast(p.x,p.y);
        if (abs(coast.x)>13) return float4(1-smoothstep(-.2,.6,p.z),0,0,0);
        TidalRocks rocks;
        float4 bend;
        float t = T+water.Peel(p.x,p.y,coast.w).x+rocks.Read(RockFlow,p.xy,coast.w,bend).x;
        float4 tip = water.SwashTip(t,Scale,coast.w);
        float last = water.SwashTip(t-tip.z,Scale,coast.w).x;
        float shore = 1-smoothstep(.23,.78*sqrt(Scale)+.16,p.z);
        float d = coast.x-tip.x;
        float wash = smoothstep(-.06,.26,d)*shore;
        float passed = smoothstep(.13,2.1,tip.x-last);
        float seep = exp(-.20*tip.z)*smoothstep(-.16,.47,coast.x-last)*shore;
        // The thin film drains through channels in the sand. The high-water
        // mark stays damp while individual fingers still reflect the sky.
        float2 offshore = normalize(coast.yz+float2(.00001,0));
        float2 grain = p.xy + .14*float2(sin(p.y*2.2),cos(p.x*2.5));
        float channel = .5+.5*sin(dot(grain,float2(-offshore.y,offshore.x))*5.3+sin(p.x*.61));
        float film = max(wash*.72, seep*passed*(1-smoothstep(.15,2.1+1.7*channel,-d)));
        // Focus the transmitted light on the bed. At the thin leading edge the
        // optical path vanishes, so the dry grains keep their diffuse colour.
        float path=wash*saturate((.14*wash-p.z)/.14);
        float2 ray=p.xy + path*.13*float2(sin(p.y*5.1+t*1.7),cos(p.x*4.2-t*1.6));
        float lenses=sin(ray.x*10.3+sin(ray.y*8.6-t*.7)+t*.88)
                   +cos(ray.y*13.2+.83*sin(ray.x*6.7+t*.91)-t*1.33);
        float focus=path*(1.-smoothstep(.01,.17,abs(lenses)))*(.35+.65*channel);
        return float4(max(wash,.91*seep),film,0,focus);
        """, {"P": world, "T": parameter(asset,"SeaTime",0), "Scale": parameter(asset,"SeaScale",1),
              "RockFlow":survey_texture(asset,"RockFlow")}, OUTPUT.CMOT_FLOAT4)
    # The surveyed meshes retain a film after the shower. Procedural cays also
    # receive rainfall through the shared weather collection.
    rain = shader(asset,"return max(Film,M.z);",
                  {"Film":parameter(asset,"RainWetness",0),"M":masks},OUTPUT.CMOT_FLOAT1)
    # Shell fragments collect in small patches near the high-water mark.
    chip_uv = shader(asset, """
        float2 p=P.xy/86.;
        return float2(.8*p.x+.6*p.y,.8*p.y-.6*p.x)+.31*M.x;
        """, {"P":world,"M":masks}, OUTPUT.CMOT_FLOAT2)
    chips = {role:sample(asset,"coral_ground_02",role,chip_uv) for role in ("color","normal","surface")}
    sediment = shader(asset, """
        float footprint=max(length(ddx(P.xy)),length(ddy(P.xy)));
        float beach=smoothstep(-48.,-5.,P.z)*(1.-smoothstep(110.,190.,P.z))
                  * (1.-smoothstep(.0,.60,max(Rock,Vegetation)));
        float nearMask=beach*(1.-smoothstep(.55,3.8,footprint));
        float patch=smoothstep(.29,.80,M.x+.28*M.y+.60*(.76-Sand));
        // Old swash lines follow elevation, not a straight texture stripe.
        float wrack=beach*exp2(-abs(P.z-(24.+55.*M.y))/19.)
                   *smoothstep(.38,.75,.70*M.x+.49*M.y);
        float rubble=nearMask*(.045+.15*patch*patch+.20*wrack);
        // Retention: concave aggregate pockets and level sand hold water;
        // steep faces drain. Use geometric derivatives, not the detail normal.
        float3 area=cross(ddx(P),ddy(P));
        float up=abs(area.z)*rsqrt(max(dot(area,area),1.e-12));
        float level=smoothstep(.72,.98,up);
        float pores=saturate(.19+1.80*(1.-ARM.r)+.32*M.y+.38*(M.x-.5));
        return float4(rubble,pores,beach*lerp(.30,1.,level),wrack);
        """, {"P":world,"M":masks,"ARM":chips["surface"],"Sand":(sand["roughness"],"R"),
              "Rock":rock_weight,"Vegetation":grass_weight}, OUTPUT.CMOT_FLOAT4)
    swash = shader(asset, """
        float retention=lerp(1.,lerp(.22,1.,smoothstep(.25,.73,D.y)),D.z);
        float damp=max(W.x*lerp(retention,1.,smoothstep(.68,1.,W.x)),.72*Rain*D.z*retention);
        // Keep the wave front continuous; only the rain film beads into pockets.
        float film=max(W.y,.50*Rain*D.z*smoothstep(.48,.82,D.y));
        return float4(damp,saturate(film),W.zw);
        """, {"W":swash,"Rain":rain,"D":sediment}, OUTPUT.CMOT_FLOAT4)
    upland = shader(asset, """
        float2 p=P.xy*.01;
        // The frequencies match SailingGroundCover::MeadowPatch in metres.
        float broad=sin(.37*p.x+.22*p.y+.74*sin(.31*p.y))*cos(.28*p.y-.19*p.x);
        float fine=sin(1.37*p.x-.83*p.y)*cos(.91*p.y+.51*p.x);
        float cover=smoothstep(.24,.68,saturate(.50+.30*broad+.16*fine));
        float dryGround=smoothstep(100.,300.,P.z);
        float moss=dryGround*smoothstep(.30,.73,.60*M.y+.46*cover)
                  * smoothstep(.10,.74,Rock)*(1-.76*Litter);
        float duff=dryGround*smoothstep(.19,.62,Vegetation)*lerp(.38,.09,cover)*(1-.77*Rock);
        // The roughness and albedo share a moisture mask. Over exposed slopes
        // rain drains; sheltered silty ground retains water between the roots.
        float3 area=cross(ddx(P),ddy(P));
        float upright=abs(area.z)*rsqrt(max(dot(area,area),1.e-12));
        float basin=smoothstep(.72,.99,upright);
        // Same elevations and exposure as the new pioneer grass band.
        // Old grass fibres form a thin mattress on the sand, not a green strip.
        float dune=smoothstep(60.,112.,P.z)*(1.-smoothstep(112.,176.,P.z))
                  *smoothstep(.89,.99,upright)*(.10+.19*cover)*(1.-Rock);
        duff=max(duff,.21*dune);
        float seep=smoothstep(.24,.69,.50*M.y+.31*M.x+.36*duff);
        float retain=dryGround*lerp(.18,.93,basin)*lerp(.53,1.,seep)*(1.-.52*Rock);
        return float4(cover,moss,duff,retain);
        """, {"P":world,"M":masks,"Rock":rock_weight,"Vegetation":grass_weight,"Litter":forest},OUTPUT.CMOT_FLOAT4)
    # The original 4 m scan describes the broad swash patterns. A second,
    # rotated 54 cm mapping carries the fine grain across island UV seams.
    grain_uv = shader(asset, """
        float2 p=P.xy/54.;
        return float2(.8*p.x+.6*p.y,.8*p.y-.6*p.x);
        """, {"P":world}, OUTPUT.CMOT_FLOAT2)
    grain_map = sample(asset,"aerial_beach_01","surface",grain_uv)
    grain_normal = sample(asset,"aerial_beach_01","normal",grain_uv)
    grit = sand_grains(asset,grain_uv,54.)
    # Only the editable terrain writes a negative tag to UV3.y. UV3.x is
    # signed displacement in cm, including slumped banks and overlapping cuts.
    offsets = expression(asset, unreal.MaterialExpressionTextureCoordinate, coordinate_index=3)
    disturbed = shader(asset, """
        float footprint=max(length(ddx(P)),length(ddy(P)));
        float moved=smoothstep(.15,3.8,abs(Edit.x))*saturate(-Edit.y-4.);
        float close=moved*(1.-smoothstep(.44,1.8,footprint));
        float cut=1.-smoothstep(-2.,.1,Edit.x);
        float2 q=UV*54.;
        float rake=1.72*q.y+.051*q.x+.46*sin(.36*q.x+.07*q.y)+.83*M.y;
        float lines=sin(rake)+.32*sin(2.12*rake+.3*q.y);
        float stria=close*cut*(1.-smoothstep(.19,.62,footprint))*smoothstep(.22,.75,M.x+.26*M.y);
        float damp=cut*smoothstep(1.,23.,-Edit.x);
        return float4(close,lines*stria,damp*moved,moved);
        """, {"P":world,"Edit":offsets,"UV":grain_uv,"M":masks}, OUTPUT.CMOT_FLOAT4)
    # Wind ripples have rounded crests and a slightly steeper lee side.
    # Break them up with the weather map and fade them on the cut faces.
    sand_detail = shader(asset, """
        float footprint=max(length(ddx(P)),length(ddy(P)));
        float2 q=UV*54.;
        float drift=sin(.026*q.y+.008*q.x)+.54*sin(.051*q.y-.014*q.x);
        float phase=.354*q.x+1.64*drift+.56*sin(.071*q.x+.017*q.y);
        float wave=sin(phase);
        float crest=cos(phase);
        float exposure=D.z*(1.-.86*Wash.x)*(1.-.72*Wash.y)*(1.-Cut.w);
        float field=exposure*smoothstep(.22,.74,.66*M.x+.44*M.y+.11*drift)
                    *(1.-smoothstep(.85,3.8,footprint));
        float fine=max((1.-smoothstep(.22,1.35,footprint))*D.z,Cut.x);
        float speck=(clamp(Grain-.61,-.13,.14)+Grit.z*(1.-.38*Wash.x))*fine*(1.+.47*Cut.x);
        return float4(field*wave*(1.+.32*crest),field*(crest+.32*(1.-2.*wave*wave)),speck,fine);
        """, {"P":world,"UV":grain_uv,"M":masks,"D":sediment,"Wash":swash,
              "Grain":(grain_map,"R"),"Cut":disturbed,"Grit":grit}, OUTPUT.CMOT_FLOAT4)
    base = shader(asset, """
        float3 p = Position * 0.01;
        float damp = max(Rain*.78*(1.-D.z),max(.23*(1-smoothstep(0,1.35,p.z)),Wash.x));
        // Keep the deeper bed's colour. Compress the darkest crevices in the
        // exposed scan and let warm shell dust pick up the daylight.
        float3 bed=lerp(Sand,float3(.46,.38,.26),.15)
                 *lerp(float3(.87,.85,.74),float3(.59,.49,.36),damp);
        float shore=smoothstep(-.55,.04,p.z);
        float grit=dot(Sand,float3(.2126,.7152,.0722));
        float tone=1.+clamp(1.7*(grit-.25),-.14,.18)+.035*Detail.x+.82*Detail.z;
        float3 dune=lerp(float3(.435,.332,.184),float3(.235,.161,.078),damp);
        // A fresh face exposes denser sand below a thin sun-bleached crust.
        // Break up the bands at the scale of shell fragments, not whole dunes.
        float layer=sin(.96*Position.z+.14*Position.x+.08*Position.y+Detail.z*3.);
        tone+=.055*Cut.y+.041*Cut.x*layer+.032*Cut.x;
        float3 beach=lerp(bed,tone*dune,shore)*lerp(float3(1.,1.,1.),float3(.89,.865,.84),Cut.z);
        float pigment=clamp(dot(Chip,float3(.2126,.7152,.0722))/.2214,.76,1.34);
        beach*=lerp(1.,pigment,.55*D.x)*(1.+.12*Wash.w)*(1.-.026*D.w);
        float3 grass=Grass*lerp(float3(.78,.84,.59),float3(.57,.81,.51),Upland.x);
        float3 humus=Litter*float3(.53,.58,.48)*(1.-.31*Rain);
        // Dark mineral seams and exposed ridges remain coherent at distances
        // where the scanned grains have already faded into their mipmaps.
        float strata=.5+.5*sin(dot(p,float3(.12,-.17,.48))+.77*sin(dot(p.xy,float2(.21,.08))));
        float weathered=smoothstep(.22,.78,strata);
        float3 mineral=Stone*lerp(float3(.82,.83,.85),float3(1.05,1.02,.96),weathered);
        float3 stone=lerp(mineral,lerp(mineral,grass,.62),.44*Upland.y);
        float plants=smoothstep(.06,.88,Vegetation)*lerp(.66,1.,Upland.x);
        float3 ground=lerp(lerp(beach,grass,plants),stone,Rock*.88);
        float soilWet=Rain*Upland.w;
        ground*=lerp(float3(1.,1.,1.),float3(.70,.74,.78),soilWet);
        ground*=1.-.12*Rain*Upland.y;
        return clamp(lerp(ground,humus,saturate(Forest+Upland.z*(1.-Forest)))*(1.+Light*.66),.006,.82);
        """, {"Position":world,"Detail":sand_detail,"Cut":disturbed,"Chip":chips["color"],"D":sediment,"Sand":sand["color"],"Stone":stone["color"],
              "Vegetation": grass_weight, "Rock": rock_weight, "Light": light, "Wash": swash,
              "Rain":rain, "Forest":forest, "Litter":litter["color"],"Grass":meadow["color"],"Upland":upland}, OUTPUT.CMOT_FLOAT3)
    rough = shader(asset, """
        float dry=lerp(lerp(saturate(Sand*.75+.19),Grass,smoothstep(.06,.88,Vegetation)),Stone,Rock);
        dry=saturate(dry+.28*D.x*(ChipR-.7673)+.03*D.w+.54*Detail.z+.052*Detail.w);
        float tidal=1.-smoothstep(.0,.30,Upland.w);
        float substrate=lerp(lerp(dry,.31+.15*Sand,max(Wash.x,.78*Rain*(1.-D.z)*tidal)),.23+.10*Sand,Wash.y);
        substrate=lerp(substrate,.43+.14*Sand,.64*Rain*Upland.w);
        float cover=saturate(Forest+Upland.z*(1.-Forest));
        substrate=lerp(substrate,lerp(.72,.49,Rain),.43*Upland.y);
        return lerp(substrate,lerp(clamp(Litter,.48,.90),.33,Rain*.78),cover);
        """, {"D":sediment,"Detail":sand_detail,"ChipR":(chips["surface"],"G"),
              "Wash": swash, "Rain":rain, "Sand": (sand["roughness"], "R"), "Stone": (stone["roughness"], "R"),
              "Rock":rock_weight,"Forest":forest,"Litter":(litter["roughness"],"R"),
              "Grass":(meadow["surface"],"G"),"Vegetation":grass_weight,"Upland":upland}, OUTPUT.CMOT_FLOAT1, 240)
    normals = shader(asset, """
        float3 mineral=lerp(Sand,Stone,Rock*.84);
        mineral.xy*=lerp(.34-.27*Wash.y,1.,Rock);
        mineral.xy*=1.-.26*Upland.y;
        return normalize(lerp(mineral,Litter,saturate(Forest+.72*Upland.z*(1.-Forest))));
        """,
                     {"Sand": sand["normal"], "Stone": stone["normal"], "Rock": rock_weight,
                      "Litter": litter["normal"], "Forest": forest, "Wash": swash,"Upland":upland}, OUTPUT.CMOT_FLOAT3, 470)
    relief = shader(asset, "return .62*Grass*(1.-Litter)*(1.-Rock);",
                    {"Grass":grass_weight,"Litter":forest,"Rock":rock_weight}, OUTPUT.CMOT_FLOAT1)
    normals = combine_normal(asset,normals,meadow["normal"],relief,grass_uv,world)
    chip_strength = shader(asset, "return D.x*(.62-.49*Wash.y);",
                           {"D":sediment,"Wash":swash}, OUTPUT.CMOT_FLOAT1)
    normals = combine_normal(asset,normals,chips["normal"],chip_strength,chip_uv,world)
    fine_relief = shader(asset, """
        float2 slope=(Grain.xy*(.42*Detail.w+.37*Cut.x)-Grit.xy*Detail.w)*(1.-.75*Wash.y);
        slope.x-=.081*Detail.y;
        slope.y+=.091*Cut.y;
        return normalize(float3(slope,1.));
        """, {"Detail":sand_detail,"Grain":grain_normal,"Wash":swash,"Cut":disturbed,"Grit":grit}, OUTPUT.CMOT_FLOAT3)
    normals = combine_normal(asset,normals,fine_relief,number(asset,1.),grain_uv,world)
    # Diffuse daylight reaching submerged sand is spread over the sky hemisphere.
    # Attenuate incident sunlight on its refracted path to the bed. The water
    # renderer separately attenuates light returning from the bed to the camera.
    bed_light = shader(asset, """
        float depthCm = max(0, -P.z);
        float share = (.30*smoothstep(3,55,depthCm) + .52*smoothstep(25,410,depthCm))
                    * smoothstep(4,400,dot(Sun,float3(.21,.72,.07)));
        float refractedCos = sqrt(1-(1-saturate(SunDir.z)*saturate(SunDir.z))/(1.333*1.333));
        float3 transmission = exp(-Extinction * depthCm / refractedCos);
        return float4(share * Sun * saturate(SunDir.z) * transmission / 3.14159265, 1-share);
        """, {"P":world,
              "Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
              "SunDir":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection),
              "Extinction":number(asset,WATER_EXTINCTION_CM)}, OUTPUT.CMOT_FLOAT4)
    assign(shader(asset, "return Base * Bed.a;", {"Base":base,"Bed":bed_light}, OUTPUT.CMOT_FLOAT3),
           PROP.MP_BASE_COLOR)
    assign(shader(asset, "return Base * Bed.rgb;", {"Base":base,"Bed":bed_light}, OUTPUT.CMOT_FLOAT3),
           PROP.MP_EMISSIVE_COLOR)
    # A drained patch retains a dark, rough substrate after the smooth surface
    # film has broken. Only the sheet still present carries the sky reflection.
    finish = shader(asset,"return float3(lerp(R,.34,Wash.y),.34*Wash.y,.15+.12*(1-Wash.y));",
                    {"R":rough,"Wash":swash},OUTPUT.CMOT_FLOAT3)
    unreal.CoralMaterialAuthoring.set_coat_finish(asset,finish)
    assign(normals, PROP.MP_NORMAL)
    return save(asset)


def foliage():
    asset = material("M_PalmFronds", MAT.MSM_TWO_SIDED_FOLIAGE, two_sided=True)
    asset.set_editor_property("max_world_position_offset_displacement", 45)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    paint = expression(asset, unreal.MaterialExpressionVertexColor)
    world = expression(asset, unreal.MaterialExpressionWorldPosition,
                       world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    weather = expression(asset, unreal.MaterialExpressionCollectionParameter,
                         collection=coastal_weather_collection(), parameter_name="WindAndRain")
    time = expression(asset, unreal.MaterialExpressionTime)
    leaf = shader(asset, """
        float rib = exp(-pow((UV.y - .5)*24, 2));
        float lines = 0.83 + .17*sin((UV.x + abs(UV.y-.5)*.26)*200);
        float3 light = float3(.102,.168,.042);
        float3 dark = float3(.028,.066,.022);
        float3 green = lerp(dark, light, Age * .76 + UV.x * .16) * Tint;
        return (green*lines+float3(.052,.061,.012)*rib)*(1.-.18*Wind.z);
        """, {"UV":uv,"Tint":(paint,"R"),"Age":(paint,"G"),"Wind":weather}, OUTPUT.CMOT_FLOAT3)
    wpo = shader(asset, """
        float speed=length(Wind.xy);
        float2 direction=Wind.xy/max(.1,speed);
        float gust=sin(T*.86-dot(Position.xy,direction)*.002);
        float flex=17.+12.*gust+5.*sin(T*3.3+UV.x*3.+Position.y*.004);
        return Weight*saturate(speed/17.)*float3(direction*flex,sin(T*1.65+UV.x*4+Position.y*.003)*14.);
        """, {"T":time,"Position":world,"Weight":(paint,"A"),"UV":uv,"Wind":weather}, OUTPUT.CMOT_FLOAT3, 220)
    assign(leaf, PROP.MP_BASE_COLOR)
    assign(shader(asset,"return Leaf*float3(.74,.68,.51);",{"Leaf":leaf},OUTPUT.CMOT_FLOAT3),PROP.MP_SUBSURFACE_COLOR)
    assign(number(asset, .22), PROP.MP_SPECULAR)
    assign(shader(asset,"return lerp(.67,.34,Wind.z);",{"Wind":weather},OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    assign(number(asset,.83), PROP.MP_OPACITY)
    assign(wpo, PROP.MP_WORLD_POSITION_OFFSET)
    return save(asset)


def coastal_canopy():
    asset = material("M_CoastalCanopy", MAT.MSM_TWO_SIDED_FOLIAGE, two_sided=True)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    paint = expression(asset, unreal.MaterialExpressionVertexColor)
    base = shader(asset, """
        float3 p = P * .01;
        float leaves = .5 + .25*sin(p.x*6.1+p.z*5.8+sin(p.y*4)) + .25*cos(p.y*8.3-p.z*4.1);
        float3 canopy = lerp(float3(.012,.049,.020),float3(.065,.203,.037),Tint*Lightness);
        return canopy * (.65+.44*leaves+.15*Leaf);
        """, {"P": world, "Tint": (paint,"R"), "Lightness": (paint,"G"), "Leaf": (paint,"B")}, OUTPUT.CMOT_FLOAT3)
    assign(base, PROP.MP_BASE_COLOR)
    assign(number(asset,(.032,.14,.019)), PROP.MP_SUBSURFACE_COLOR)
    assign(number(asset,.17), PROP.MP_SPECULAR)
    assign(number(asset,.78), PROP.MP_ROUGHNESS)
    return save(asset)


def coastal_weather_collection():
    name = "MPC_CoastalWeather"
    path = f"{ROOT}/Materials/{name}"
    collection = ASSETS.load_asset(path) if ASSETS.does_asset_exist(path) else TOOLS.create_asset(
        name, f"{ROOT}/Materials", unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    vectors = list(collection.get_editor_property("vector_parameters"))
    names = {str(p.get_editor_property("parameter_name")) for p in vectors}
    for name, value in {"WindAndRain": (5.,3.,0.,1.), "Walker": (0.,0.,0.,0.),
                        "PreviousWalker": (0.,0.,0.,0.)}.items():
        if name not in names:
            vector = unreal.CollectionVectorParameter()
            vector.set_editor_property("parameter_name",name)
            vector.set_editor_property("default_value",unreal.LinearColor(*value))
            vectors.append(vector)
    if len(vectors) != len(names):
        collection.set_editor_property("vector_parameters",vectors)
        ASSETS.save_loaded_asset(collection)
    return collection


def shore_blades(name, submerged):
    asset = material(name, MAT.MSM_TWO_SIDED_FOLIAGE, two_sided=True)
    world = expression(asset, unreal.MaterialExpressionWorldPosition,
                       world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    leaf = expression(asset, unreal.MaterialExpressionVertexColor)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    collection = coastal_weather_collection()
    wind = expression(asset, unreal.MaterialExpressionCollectionParameter, collection=collection, parameter_name="WindAndRain")
    time = expression(asset, unreal.MaterialExpressionTime)
    base = shader(asset, """
        // Once the midrib or a fibre falls below the pixel footprint, fade
        // to its mean coverage. A moving subpixel blade keeps its pigment.
        float2 footprint = fwidth(UV);
        float rib = lerp(exp(-pow(11.*(UV.x-.50),2)),.161,smoothstep(.045,.28,footprint.x));
        float phase = PerBlade*35.8+UV.x*35.+.8*sin(UV.y*68.);
        float fibers = .5+.5*sin(phase)*(1.-smoothstep(.8,3.14,35.*footprint.x+54.*footprint.y));
        float2 p = P.xy*.01;
        float dry = smoothstep(.27,.74,PerBlade)*smoothstep(.53,1.,UV.y);
        float3 leaf = lerp(float3(.040,.077,.018),float3(.129,.179,.047),PerBlade);
        leaf = lerp(leaf,float3(.237,.207,.079),dry*.65);
        if (Sea > .5) leaf = lerp(float3(.009,.037,.024),float3(.055,.157,.047),PerBlade);
        float mix = .71+.11*fibers+.16*rib;
        mix += Sea > .5 ? .18*(PerBlade-.50) : .16*sin(dot(p,float2(.55,-.69)));
        return leaf*mix*(.80+.20*UV.y)*(1.-.23*Wind.z);
        """, {"P":world,"UV":uv,"PerBlade":(leaf,"R"),"Wind":wind,"Sea":number(asset,float(submerged))}, OUTPUT.CMOT_FLOAT3)
    walker = expression(asset,unreal.MaterialExpressionCollectionParameter,collection=collection,parameter_name="Walker")
    if not submerged:
        old = expression(asset,unreal.MaterialExpressionCollectionParameter,collection=collection,parameter_name="PreviousWalker")
        walker = previous_frame(asset,walker,old)
    move = shader(asset, """
        float2 m = P.xy*.01;
        float weight = Tip*Tip;
        // Advect broad waves with the breeze. Dry tips flutter independently.
        float speed = length(Wind.xy);
        float2 heading = Wind.xy/max(.1,speed);
        float phase = dot(m,heading)*.83 - T*min(4.,.31*speed);
        float wave = .43+.21*sin(phase)+.10*cos(dot(m,float2(.8,.55))-T*3.4);
        float flutter = sin(Blade*29.+phase*1.7-T*4.2)*Tip;
        float2 gust = (Wind.xy*wave + float2(-heading.y,heading.x)*flutter*min(1.8,.17*speed))
                      * (1.-.30*Wind.z);
        float2 water = float2(10*sin(m.x*.29+m.y*.33-T*1.7),6.8*cos(m.x*.30-m.y*.25+T*1.4));
        float2 offset = lerp(gust,water,Sea);
        float2 fromWalker = m-Walker.xy;
        float near = (1.-smoothstep(.27,.85,length(fromWalker)))*Walker.w*(1.-Sea);
        near *= 1.-smoothstep(.50,1.,abs(P.z*.01-Walker.z));
        offset += 19.*near*fromWalker/max(.20,length(fromWalker));
        float bend = length(offset);
        // Limit the tip travel continuously in gales. A pressed stem loses
        // height as it bends. The painted root stays fixed.
        float limit = rsqrt(1.+bend*bend/900.);
        return weight*float3(offset*limit,-bend*limit*(.16+.36*near)-6.*near);
        """, {"P":world,"Tip":(leaf,"A"),"Wind":wind,"T":time,"Sea":number(asset,float(submerged)),
              "Walker":walker,"Blade":(leaf,"R")}, OUTPUT.CMOT_FLOAT3)
    assign(base, PROP.MP_BASE_COLOR)
    assign(shader(asset,"return Base*.58;",{"Base":base},OUTPUT.CMOT_FLOAT3),PROP.MP_SUBSURFACE_COLOR)
    assign(move,PROP.MP_WORLD_POSITION_OFFSET)
    assign(shader(asset,"""
        float dry = .78-.12*Tip+.08*(Blade-.5);
        float drops = Wind.z*smoothstep(.04,.72,Tip+.17*Blade);
        return lerp(dry,.32+.09*Blade,drops);
        """, {"Wind":wind,"Tip":(leaf,"A"),"Blade":(leaf,"R")},OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    assign(number(asset,.22),PROP.MP_SPECULAR)
    asset.set_editor_property("max_world_position_offset_displacement", 52)
    return save(asset)


def reef_coral_skin(name):
    asset = material(name)
    paint = expression(asset, unreal.MaterialExpressionVertexColor)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    focus = caustics(asset,world)
    pigment = shader(asset, """
        float3 p = P*.63;
        float pits = abs(sin(p.x+sin(p.z*.96)) + cos(p.y+cos(p.z*1.12)) + .34*sin(p.x-p.y));
        float encrust = smoothstep(.32,.75,.5+.22*sin(dot(P,float3(.059,-.062,.026)))+.20*cos(P.z*.09));
        float3 warm = lerp(float3(.232,.074,.036),float3(.43,.29,.155),Tone);
        float3 purple = lerp(float3(.18,.073,.135),float3(.34,.152,.243),Tone);
        float3 body = lerp(purple,warm,smoothstep(.18,.74,Tone));
        float3 tips = lerp(body, float3(.54,.43,.295),smoothstep(.72,.99,Tip)*.78);
        return lerp(tips,float3(.099,.124,.071),.28*encrust)*Grain*(.62+.38*smoothstep(.06,.47,pits));
        """, {"P":world,"Tone":(paint,"R"),"Tip":(paint,"G"),"Grain":(paint,"B")},OUTPUT.CMOT_FLOAT3)
    assign(shader(asset,"return .56*Pigment;",
                  {"Pigment":pigment},OUTPUT.CMOT_FLOAT3),PROP.MP_BASE_COLOR)
    filtered_sun = shader(asset, """
        float3 light = Sun*exp(-Extinction*max(0.,-P.z)/.74);
        return Pigment*light*(.054+.21*Caustic);
        """,{"Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
            "Pigment":pigment,"P":world,"Extinction":number(asset,WATER_EXTINCTION_CM),"Caustic":focus},OUTPUT.CMOT_FLOAT3)
    assign(filtered_sun,PROP.MP_EMISSIVE_COLOR)
    assign(number(asset,.64),PROP.MP_ROUGHNESS)
    assign(number(asset,.18),PROP.MP_SPECULAR)
    return save(asset)


def channel_beacon(asset, model, nodes, weather):
    phase = expression(asset, unreal.MaterialExpressionScalarParameter, parameter_name="SignalPhase",
                       use_custom_primitive_data=True, primitive_data_index=0)
    tint = number(asset, (.025, .77, .16) if model == "GreenBuoy" else (.95, .024, .006))
    lens = (nodes["emissive"], "R") if "emissive" in nodes else (expression(asset, unreal.MaterialExpressionVertexColor), "A")
    assign(shader(asset, """
        float pulse=1.-smoothstep(.12,.19,frac((T+Phase)/4.));
        return Color*Lens*(1.-Weather.w)*pulse*6.;
        """, {"Color": tint, "Lens": lens, "Phase": phase,
              "Weather": weather,
              "T": expression(asset, unreal.MaterialExpressionTime)}, OUTPUT.CMOT_FLOAT3), PROP.MP_EMISSIVE_COLOR)


def downloaded_coastal_materials(source, models):
    folder = source / "CoastalModels"
    collection = coastal_weather_collection()
    definitions = json.loads((folder / "materials.json").read_text())
    refresh = set(os.environ.get("SAILING_REFRESH_COASTAL_MATERIALS", "").split(","))
    result = {}
    for model in models:
        slots = definitions[model]
        result[model] = {}
        buoy = model in CHANNEL_BUOY_MODELS
        usages = [] if buoy else [unreal.MaterialUsage.MATUSAGE_NANITE,
                                  unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES]
        for index, (slot, finish) in enumerate(slots.items()):
            name = f"M_{model}_{index}"
            path = f"{ROOT}/Materials/{name}"
            if ASSETS.does_asset_exist(path) and not ({"1", model, name} & refresh):
                asset = ASSETS.load_asset(path)
                missing = [usage for usage in usages if not EDIT.has_material_usage(asset, usage)]
                if missing:
                    for usage in missing:
                        EDIT.set_material_usage(asset, usage)
                    save(asset)
                result[model][slot] = asset
                continue
            textures = {kind: import_texture(folder / "Textures", texture,
                        {"roughness": "linear", "opacity": "height"}.get(kind, kind)) for kind, texture in finish["textures"].items()}
            if "normal" in textures:
                normal = textures["normal"]
                normal.set_editor_property("flip_green_channel", True)
                ASSETS.save_loaded_asset(normal)
            leaf = finish["leaf"]
            masked = "opacity" in textures
            blend = unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE
            asset = material(name, MAT.MSM_TWO_SIDED_FOLIAGE if leaf else MAT.MSM_DEFAULT_LIT, blend, two_sided=True)
            nodes = texture_nodes(asset, textures)
            if masked:
                asset.set_editor_property("opacity_mask_clip_value", .48)
                assign(nodes["opacity"], PROP.MP_OPACITY_MASK, "R")
            if finish["uv"]:
                offset = finish["uv"].get("offset", [0., 0.])
                scale = finish["uv"].get("scale", [1., 1.])
                uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
                mapped = shader(asset, f"return UV * float2({scale[0]},{scale[1]}) + float2({offset[0]},{offset[1]});",
                                {"UV": uv}, OUTPUT.CMOT_FLOAT2)
                for node in nodes.values():
                    link(mapped, node, "UVs")
            world = expression(asset, unreal.MaterialExpressionWorldPosition)
            weather = expression(asset, unreal.MaterialExpressionCollectionParameter,
                                 collection=collection, parameter_name="WindAndRain")
            film = shader(asset, "return Weather.z;", {"Weather": weather}, OUTPUT.CMOT_FLOAT1)
            base = nodes["color"]
            rough = nodes["roughness"]
            if "normal" in nodes:
                normal = nodes["normal"]
                if finish["normal_strength"] < 1.:
                    normal = shader(asset, "return normalize(float3(N.xy*Strength,N.z));",
                                    {"N": normal, "Strength": number(asset, finish["normal_strength"])}, OUTPUT.CMOT_FLOAT3)
                assign(normal, PROP.MP_NORMAL)

            if buoy:
                base = shader(asset, "return C*lerp(.68,1.,smoothstep(-30.,30.,P.z));",
                              {"C": base, "P": world}, OUTPUT.CMOT_FLOAT3)
                gloss = shader(asset, """
                    float wet=max(Film,1.-smoothstep(-18.,43.,P.z));
                    return lerp(clamp(R,.16,.94),.20,.56*wet);
                    """, {"R": (rough, "G"), "Film": film, "P": world}, OUTPUT.CMOT_FLOAT1)
                assign(rough, PROP.MP_METALLIC, "B")
                channel_beacon(asset, model, nodes, weather)
            else:
                variance = expression(asset, unreal.MaterialExpressionPerInstanceRandom)
                paint = expression(asset, unreal.MaterialExpressionVertexColor)
                finish_roughness = (rough, "G")
                if model in ("IslandTree02","JacarandaTree") and not leaf:
                    # Keep the authored colour/normal atlas on the whole tree.
                    # A second metric bark layer restores the scale of fissures
                    # near the viewer even on branches with compressed UVs.
                    from world_surfaces import position, projected_uv, sample, combine_normal
                    trunk = position(asset)
                    bark_uv = projected_uv(asset,trunk,68.)
                    bark = {role:sample(asset,"palm_tree_bark",role,bark_uv)
                            for role in ("normal","color","surface")}
                    detail = shader(asset, """
                        float close=1.-smoothstep(580.,2100.,distance(P,Eye));
                        return close*(1.-.32*Flex);
                        """, {"P":trunk,"Eye":expression(asset,unreal.MaterialExpressionCameraPositionWS),
                              "Flex":(paint,"A")}, OUTPUT.CMOT_FLOAT1)
                    assign(combine_normal(asset,normal,bark["normal"],detail,bark_uv,trunk),PROP.MP_NORMAL)
                    base = shader(asset, """
                        float light=dot(Bark,float3(.21,.72,.07));
                        float3 fibre=lerp(Bark,light.xxx,.26)*float3(.64,.52,.43);
                        float3 wood=lerp(C*.68,fibre,.89*Detail);
                        float cavity=saturate((.145-light)*6.)*(1.-AO*.65);
                        float moss=Detail*cavity*smoothstep(.33,.72,M.x+.21*M.y);
                        return clamp(wood*lerp(1.,float3(.54,.88,.35),moss),.012,.29);
                        """, {"C":base,"Bark":bark["color"],"Detail":detail,"AO":(rough,"R"),
                              "M":weathering(asset)}, OUTPUT.CMOT_FLOAT3)
                    finish_roughness = shader(asset,"return lerp(R,clamp(Bark,.46,.92),.74*Detail);",
                        {"R":finish_roughness,"Bark":(bark["surface"],"R"),"Detail":detail},OUTPUT.CMOT_FLOAT1)
                if model == "CoconutPalm":
                    from world_surfaces import position, projected_uv, sample, combine_normal
                    # The palm has one atlas for bark and fronds. Use relative
                    # chroma so that sun-bleached grey bark stays opaque.
                    trunk = position(asset)
                    bark_uv = projected_uv(asset,trunk,100.)
                    bark = {role:sample(asset,"palm_tree_bark",role,bark_uv)
                            for role in ("normal","color","surface")}
                    wood = shader(asset, """
                        float green=(C.g-max(C.r,C.b))/max(.025,C.g);
                        return (1.-smoothstep(.05,.26,green))*(1.-smoothstep(.24,.52,Flex));
                        """, {"C":base,"Flex":(paint,"A")},OUTPUT.CMOT_FLOAT1)
                    assign(combine_normal(asset,number(asset,(0.,0.,1.)),bark["normal"],wood,bark_uv,trunk),PROP.MP_NORMAL)
                    base = shader(asset, """
                        float gray=dot(C,float3(.22,.68,.10));
                        float3 foliage=lerp(gray*float3(.52,1.36,.28),C,.46);
                        float3 fibre=lerp(C,Bark*clamp(.68+gray, .72,1.24),.78);
                        return clamp(lerp(foliage,fibre,Wood),.009,.63);
                        """, {"C":base,"Bark":bark["color"],"Wood":wood}, OUTPUT.CMOT_FLOAT3)
                    finish_roughness = shader(asset, "return lerp(R,Bark,Wood);",
                        {"R":finish_roughness,"Bark":(bark["surface"],"R"),"Wood":wood},OUTPUT.CMOT_FLOAT1)
                elif leaf and model in ("IslandTree02", "JacarandaTree"):
                    # Black atlas gutters bleed into the lower mips of these
                    # opaque leaf meshes. Retain vein contrast at close range.
                    base = shader(asset, """
                        float luma=dot(C,float3(.22,.70,.08));
                        float green=.082+.46*sqrt(max(0.,luma));
                        return lerp(green*float3(.38,1.,.19),C,.24);
                        """, {"C":base}, OUTPUT.CMOT_FLOAT3)
                base = shader(asset, "return Color*lerp(.94,1.06,Seed)*lerp(1.,.79,Film);",
                              {"Color": base, "Seed": variance, "Film": film}, OUTPUT.CMOT_FLOAT3)
                gloss = shader(asset, "return lerp(clamp(R*Factor,.34,.94),.24,.48*Film);",
                               {"R": finish_roughness, "Factor": number(asset, finish["roughness_factor"]),
                                "Film": film}, OUTPUT.CMOT_FLOAT1)
                motion = shader(asset, """
                    float speed=length(Wind.xy);
                    float2 heading=Wind.xy/max(.1,speed);
                    float amplitude=saturate(speed/20.);
                    float phase=dot(P.xy,float2(.0021,.0017));
                    float gust=.65+.35*sin(Time*.92-phase)+.18*sin(Time*2.07+phase*.6);
                    float flutter=sin(Time*3.8+phase*1.4+P.z*.013);
                    float falloff=1.-smoothstep(.68*Range,Range,distance(P,Eye));
                    return float3(heading*amplitude*(13.+22.*gust),flutter*6.*amplitude)*Flex*falloff*Bend;
                    """, {"Wind": weather, "P": world, "Flex": (paint, "A"),
                          "Eye": expression(asset, unreal.MaterialExpressionCameraPositionWS),
                          "Time": expression(asset, unreal.MaterialExpressionTime), "Range": number(asset, 3800 if masked else 8000),
                          "Bend": number(asset, .24 if masked else 1.)}, OUTPUT.CMOT_FLOAT3)
                asset.set_editor_property("max_world_position_offset_displacement", 12. if masked else 48.)
                assign(motion, PROP.MP_WORLD_POSITION_OFFSET)
                if leaf:
                    tree = model in ("IslandTree02", "JacarandaTree", "CoconutPalm")
                    glow = shader(asset, """
                        float chlorophyll=smoothstep(.004,.045,C.g-max(C.r,C.b)*.86);
                        return C*(Amount*chlorophyll*(1.-Wood))*float3(1.,.98,.74);
                        """, {"C":base,"Amount":number(asset,.85 if tree else .42),
                              "Wood":wood if model=="CoconutPalm" else number(asset,0.)},OUTPUT.CMOT_FLOAT3)
                    assign(glow, PROP.MP_SUBSURFACE_COLOR)
                    if tree:
                        # Approximate daylight scattered between overlapping leaves.
                        # Follow the actual sun so the canopy goes dark at night.
                        scatter = shader(asset, """
                            return Transmission*Sun*(.055/3.14159265)*saturate(SunDir.z);
                            """, {"Transmission":glow,
                                  "Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
                                  "SunDir":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection)},
                            OUTPUT.CMOT_FLOAT3)
                        assign(scatter, PROP.MP_EMISSIVE_COLOR)
                        assign(number(asset, .24), PROP.MP_SPECULAR)
                    assign(number(asset, .86), PROP.MP_OPACITY)
            assign(base, PROP.MP_BASE_COLOR)
            assign(gloss, PROP.MP_ROUGHNESS)
            if model not in ("CoconutPalm", "GreenBuoy"):
                assign(rough, PROP.MP_AMBIENT_OCCLUSION, "R")
            for usage in usages:
                EDIT.set_material_usage(asset, usage)
            result[model][slot] = save(asset)
    return result


def tropical_clouds():
    asset = material("M_CoralCloudVolume", blend=unreal.BlendMode.BLEND_ADDITIVE)
    asset.set_editor_property("material_domain", unreal.MaterialDomain.MD_VOLUME)
    position = expression(asset, unreal.MaterialExpressionWorldPosition)
    time = expression(asset, unreal.MaterialExpressionTime)
    shape = unreal.load_object(None, "/Engine/EngineSky/VolumetricClouds/VT_PerlinWorley_Balanced.VT_PerlinWorley_Balanced")
    if not isinstance(shape, unreal.VolumeTexture):
        raise RuntimeError("Could not load Unreal's Perlin–Worley volume texture")
    noise = expression(asset, unreal.MaterialExpressionTextureObject, texture=shape,
                       sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    coverage = parameter(asset, "Cloud_GlobalCoverage", -.48)
    density = parameter(asset, "Cloud_GlobalDensity", 0)
    glow = parameter(asset, "CloudFlash", 0)
    origin = expression(asset, unreal.MaterialExpressionVectorParameter, parameter_name="StrikeOriginKm",
                        default_value=unreal.LinearColor(0, 0, 1.1, 0))
    extinction = shader(asset, """
        float3 p = Position * .00001;
        float rangeKm=length(p.xy-Eye.xy*.00001);
        [branch] if (Density==0 || rangeKm>=28 || p.z<.88 || p.z>3.85) return 0;
        float2 drift = float2(.00052,.00995)*T;
        float2 weather = p.xy * .175 + float2(.53, .82) + drift * .175;
        float wide = sin(weather.x*2.2 + sin(weather.y*1.2))*cos(weather.y*1.38 - weather.x*.22);
        float broken = sin(weather.x*4.13 - weather.y*1.39)*sin(weather.y*3.2 + weather.x*.54);
        float local = .52 + wide*.22 + broken*.14;
        float shape = Texture3DSampleLevel(Noise,NoiseSampler,frac(float3((p.xy+drift)*.19,p.z*.29)+.31),0).r;
        float2 bankUV = (p.xy - float2(6.1,-1.8)) / float2(4.1,3.7);
        float bank = exp(-dot(bankUV,bankUV)) * lerp(.11,.32,smoothstep(-.1,.12,Coverage));
        float base = 1.01 + .47*(1-local) + .27*(1-shape);
        float massBase = local + Coverage*.46 + (shape-.42)*1.27 + bank;
        // With both remaining noise channels in [0,1], even their extremes
        // cannot put participating media outside these bounds.
        [branch] if (massBase+.09<=.39 || p.z<base-.17-.025*2.25 ||
                     p.z>base+.39+(.80+local*.12)*2.25) return 0;
        float erosion = Texture3DSampleLevel(Noise,NoiseSampler,frac(p*.57+float3(.13,.63,.22)),0).g;
        // The ragged underside rises between rain cells. Across a long grazing
        // ray the high-resolution local volume dissolves into the distant sky.
        float tuft=Texture3DSampleLevel(Noise,NoiseSampler,frac(float3((p.xy+drift)*1.05,p.z*.81)),0).r;
        float bottom = base + .39*erosion-.17*tuft;
        float h = (p.z - bottom) / 2.25;
        float pillar = smoothstep(-.025,.112,h) * (1-smoothstep(.34+local*.25,.80+local*.12,h));
        float mass = smoothstep(.39,.78,massBase - erosion*.23 + (tuft-.5)*.18);
        float distant=1-smoothstep(9,28,rangeKm);
        return mass*pillar*Density*.13*distant;
        """, {"Position": position, "T": time, "Noise": noise, "Coverage": coverage,
              "Density": density,"Eye":expression(asset,unreal.MaterialExpressionCameraPositionWS)}, OUTPUT.CMOT_FLOAT1)
    # The cloud marcher evaluates ConservativeDensity before lighting. Feed
    # it the actual extinction, then read back that same scalar for occupied
    # samples. Empty samples have neither extinction nor flash emission.
    # Keep StepSizeOnZeroConservativeDensity at one: never skip a neighbour.
    medium = expression(asset, unreal.MaterialExpressionVolumetricAdvancedMaterialOutput, x=-100, y=360,
                        multi_scattering_approximation_octave_count=1, const_phase_g=.42,
                        ground_contribution=True, ray_march_volume_shadow=False)
    link(extinction, medium, "ConservativeDensity")
    sample = expression(asset, unreal.MaterialExpressionVolumetricAdvancedMaterialInput)
    densities = shader(asset, "return SampleData.x;",
                       {"SampleData":(sample,"ConservativeDensity as Float3")}, OUTPUT.CMOT_FLOAT1)
    assign(densities, PROP.MP_SUBSURFACE_COLOR)
    # Rain cloud bases receive little sky through the layer overhead. Gaps
    # and thinner billows still reflect a bright sky into the wave faces.
    occlusion = shader(asset,"return 1-.79*smoothstep(.00015,.0024,D)*smoothstep(.006,.028,R);",
                       {"D":densities,"R":density},OUTPUT.CMOT_FLOAT1)
    assign(occlusion, PROP.MP_AMBIENT_OCCLUSION)
    assign(number(asset, (.94,.965,.99)), PROP.MP_BASE_COLOR)
    emissive = shader(asset, """
        [branch] if (Flash==0) return 0;
        float3 d = Position * .00001 - StrikeOrigin;
        return float3(.30,.56,1.0) * Air * Flash * exp(-dot(d*d, float3(.58,.58,1.1))) * 520;
        """, {"Position": position, "StrikeOrigin": origin, "Air": densities, "Flash": glow}, OUTPUT.CMOT_FLOAT3)
    assign(emissive, PROP.MP_EMISSIVE_COLOR)
    EDIT.set_material_usage(asset, unreal.MaterialUsage.MATUSAGE_VOLUMETRIC_CLOUD)
    return save(asset)


def eruption_column():
    # Integrate only the occupied vent volume. A global cloud march can cross the entire
    # base of this plume in a single step when viewed along the horizon from the yacht.
    asset = material("M_EruptionColumn", MAT.MSM_UNLIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    shape = unreal.load_asset("/Engine/EngineSky/VolumetricClouds/VT_PerlinWorley_Balanced")
    volume = expression(asset, unreal.MaterialExpressionTextureObject, texture=shape,
                        sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    inputs = {
        "Noise": volume, "P": expression(asset, unreal.MaterialExpressionWorldPosition),
        "Eye": expression(asset, unreal.MaterialExpressionCameraPositionWS),
        "Center": expression(asset, unreal.MaterialExpressionObjectPositionWS),
        "Extent": expression(asset, unreal.MaterialExpressionObjectBounds),
        "BackgroundZ": expression(asset, unreal.MaterialExpressionSceneDepth),
        "SurfaceZ": expression(asset, unreal.MaterialExpressionPixelDepth),
        "Sun": expression(asset, unreal.MaterialExpressionSkyAtmosphereLightDirection),
        "Light": expression(asset, unreal.MaterialExpressionSkyAtmosphereLightIlluminance),
        "Summit": number(asset, (VOLCANO_X,VOLCANO_Y,VOLCANO_RIM-10)),
        "T": expression(asset, unreal.MaterialExpressionTime),
    }
    result = shader(asset, """
        struct Plume {
            float Density(float3 p, float t, Texture3D tex, SamplerState smp) {
                float z = max(0,p.z);
                float h = saturate(z/600);
                float2 axis = float2(.12,.24)*z*h + float2(6*sin(z*.022-t*.12),4*sin(z*.035-t*.15));
                float width = 22 + .23*z + 16*smoothstep(70,165,z) + (4 + .026*z)*sin(z*.046-t*.16);
                float2 across = p.xy-axis;
                if (p.z < -10 || p.z > 615 || dot(across,across) > 2.7*width*width) return 0;
                float3 q = float3(across,p.z-t*2.3);
                float3 warp = Texture3DSampleLevel(tex,smp,q*.0037+.34,0).rgb-.5;
                float3 rolls = Texture3DSampleLevel(tex,smp,q*.0096+warp*.65,0).rgb;
                float wisps = Texture3DSampleLevel(tex,smp,q*.030+warp*.36+.71,0).r;
                float tip = 1-smoothstep(490,605,z);
                // Buoyant billows roll up the outer edge of the ash column.
                float layer = (z-t*2.3)/55;
                float shell = .82-length(across)/width;
                [unroll] for(int j=-1;j<=1;j++) {
                    float id = floor(layer)+j;
                    float a = id*2.39996;
                    float2 rollCenter = width*.48*float2(cos(a),sin(a));
                    float3 local = float3((across-rollCenter)/(.69*width),(layer-id-.5)*55/(33+width*.12));
                    shell = max(shell,1-length(local));
                }
                float edge = shell + (rolls.r-.50)*1.27 + (wisps-.5)*.33;
                return .063*smoothstep(-.075,.40,edge)*(.47+.65*rolls.g)*tip*smoothstep(-10,2,p.z);
            }
        };
        Plume ash;
        float3 ray = normalize(P-Eye);
        float3 exitFace = (Center-P + sign(ray)*Extent)*.01;
        float3 exitDistance = exitFace / (ray+float3(.000001,.000001,.000001));
        float travel = min(exitDistance.x,min(exitDistance.y,exitDistance.z));
        travel = min(travel,(BackgroundZ-SurfaceZ)*length(P-Eye)/max(SurfaceZ,1)*.01);
        if (travel <= 0) return 0;
        // The reflected light varies more slowly than the turbulent outline.
        // Integrate at the pixel footprint when the vent is distant.
        float footprint = .01*max(length(ddx(P)),length(ddy(P)));
        float stride = clamp(1.4*footprint,5.,15.);
        int steps = clamp((int)ceil(travel/stride),12,72);
        float stepLength = travel/steps;
        float3 relative = P*.01-Summit + ray*stepLength*.5;
        float transmittance = 1;
        float3 radiance = 0;
        float3 skyFill = float3(.25,.35,.49) + Light*float3(.0025,.0036,.0050);
        float lighting = 1.;
        int lastLight = -2;
        [loop] for(int i=0;i<steps && transmittance>.012;i++) {
            float d = ash.Density(relative,T,Noise,NoiseSampler);
            if(d>.0001) {
                if (footprint<4. || i-lastLight>=2) {
                    float d1 = ash.Density(relative+Sun*16,T,Noise,NoiseSampler);
                    float d2 = ash.Density(relative+Sun*46,T,Noise,NoiseSampler);
                    float d3 = ash.Density(relative+Sun*94,T,Noise,NoiseSampler);
                    lighting = exp(-(d1*23+d2*36+d3*49));
                    lastLight = i;
                }
                float3 lit = skyFill + Light*float3(.040,.036,.031)*lighting;
                float hot = exp(-max(0,relative.z)*.049-dot(relative.xy,relative.xy)*.0018);
                lit += float3(6800,1160,98)*hot;
                float scatter = 1-exp(-stepLength*d);
                radiance += transmittance*scatter*lit;
                transmittance *= 1-scatter;
            }
            relative += ray*stepLength;
        }
        return float4(radiance/max(.001,1-transmittance),1-transmittance);
        """, inputs, OUTPUT.CMOT_FLOAT4)
    assign(shader(asset, "return V.rgb;", {"V": result}, OUTPUT.CMOT_FLOAT3), PROP.MP_EMISSIVE_COLOR)
    assign(shader(asset, "return V.a;", {"V": result}, OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    return save(asset)


# Cook the exact shoreline, breaker and hull-wave functions used by the native sampler.
WATER_MODEL = (LAYOUT.parent / "SailingWaterMath.inl").read_text().replace(
    '#include "CoralPassLayout.inl"', LAYOUT.read_text()).replace('#include "CoralSurfTiles.inl"',
    (LAYOUT.parent/"CoralSurfTiles.inl").read_text()).replace("Real4", "float4").replace("Real ", "float ").replace("UInt", "uint")
MERIDIAN_LAYOUT = (LAYOUT.parent / "MegaIslandLayout.inl").read_text().splitlines()
MERIDIAN_CONST = {line.removeprefix("inline ").split()[2].split("(")[0]:line.removeprefix("inline ")
                  for line in MERIDIAN_LAYOUT[1:6]}
MERIDIAN_FIELD = """
struct MeridianField {
    float4 Read(Texture2D Field, float2 P, float Enabled, out float3 Shelter) {
        Shelter=float3(1,0,0);
        [branch] if (Enabled<.5) return float4(1000,0,0,0);
        $CONSTANTS
        float2 cell=(P-OriginM-FieldFirstM)/FieldCellM;
        [branch] if (any(cell<0) || any(cell>=FieldWidth-1)) return float4(1000,0,0,0);
        int2 i=(int2)cell;
        float2 f=frac(cell);
        float4 a=Field.Load(int3(i,0)), b=Field.Load(int3(i+int2(1,0),0));
        float4 c=Field.Load(int3(i+int2(0,1),0)), d=Field.Load(int3(i+1,0));
        float4 s=lerp(lerp(a,b,f.x),lerp(c,d,f.x),f.y);
        float2 dx=lerp(b.gb-a.gb,d.gb-c.gb,f.y)/FieldCellM;
        float2 dy=lerp(c.gb-a.gb,d.gb-b.gb,f.x)/FieldCellM;
        Shelter=float3(s.b,dx.y,dy.y);
        return float4(s.g,dx.x,dy.x,s.a);
    }
    float4 Coast(float4 Existing, float4 Survey) {
        return Survey.w>0 && Survey.x<Existing.x && Existing.x>=0
            ? float4(Survey.xyz,$ROW) : Existing;
    }
};
""".replace("$CONSTANTS", "\n".join(MERIDIAN_CONST[name] for name in ("OriginM","FieldWidth","FieldFirstM","FieldCellM"))
    .replace("const FVector2D OriginM(","const float2 OriginM=float2(")
    .replace("constexpr int32", "const int").replace("constexpr double", "const float")) \
    .replace("$ROW",MERIDIAN_CONST["CoastRow"].split("=")[1].strip(" ;"))
ROCK_MODEL = WATER_MODEL + """
struct TidalRocks {
    // The staggered-grid bake is 8 surveyed tiles across and 64 phases down.
    float4 Wash(Texture2D atlas, SamplerState samp, float4 grid, float clock, out float2 slope, bool normals) {
        slope=0;
        [branch] if (grid.z==0) return 0;
        float phase=frac(clock*(1.16/12.56637061436))*64;
        float2 cell=float2(grid.x+128*floor(grid.y/128),fmod(grid.y,128));
        const float2 invSize=float2(1./1024.,1./8192.);
        float2 uv=(cell+.5)*invSize;
        float2 uv0=uv+float2(0,floor(phase)/64), uv1=uv+float2(0,fmod(floor(phase)+1,64)/64);
        float4 a=Texture2DSampleLevel(atlas,samp,uv0,0), b=Texture2DSampleLevel(atlas,samp,uv1,0);
        float4 wash=lerp(a,b,frac(phase));
        if (normals) {
            // Bilinear interpolation within the four texels, just as in the CPU sampler.
            int2 i=int2(floor(cell)), j=i+int2(0,128*(int)floor(phase));
            int2 k=i+int2(0,128*((1+(int)floor(phase))%64));
            float4 h0=float4(atlas.Load(int3(j,0)).r,atlas.Load(int3(j+int2(1,0),0)).r,
                             atlas.Load(int3(j+int2(0,1),0)).r,atlas.Load(int3(j+1,0)).r);
            float4 h1=float4(atlas.Load(int3(k,0)).r,atlas.Load(int3(k+int2(1,0),0)).r,
                             atlas.Load(int3(k+int2(0,1),0)).r,atlas.Load(int3(k+1,0)).r);
            float4 h=lerp(h0,h1,frac(phase));
            slope=grid.z*(255./128.)*float2(lerp(h.y-h.x,h.w-h.z,frac(cell.y)),lerp(h.z-h.x,h.w-h.y,frac(cell.x)));
        }
        return float4((wash.rgb*255.-128.)/float3(128,48,48),wash.a);
    }
    float4 Read(Texture2D atlas, float2 p, float row, out float4 slope) {
        SailingWaterMath w;
        float4 grid = w.RockTile(p.x,p.y,row);
        slope=0;
        [branch] if (grid.z==0) return 0;
        int2 i=int2(grid.xy);
        float2 f=frac(grid.xy);
        float4 a=atlas.Load(int3(i,0)), b=atlas.Load(int3(i+int2(1,0),0));
        float4 c=atlas.Load(int3(i+int2(0,1),0)), d=atlas.Load(int3(i+1,0));
        slope=grid.z*float4(lerp(b.x-a.x,d.x-c.x,f.y),lerp(c.x-a.x,d.x-b.x,f.x),
                            lerp(b.w-a.w,d.w-c.w,f.y),lerp(c.w-a.w,d.w-b.w,f.x));
        return lerp(lerp(a,b,f.x),lerp(c,d,f.x),f.y);
    }
};
"""

def survey_texture(asset, name):
    return expression(asset,unreal.MaterialExpressionTextureObjectParameter,parameter_name=name,
        texture=unreal.load_asset("/Engine/EngineResources/Black"),sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)

WAVE_MATH = ROCK_MODEL + """
struct Surface {
    float4 Shape(float2 k, float waveNumber, float amplitude, float a, float sn, float cs) {
        float sharpness = waveNumber * amplitude;
        return float4(a*(cs+sharpness*(cs*cs-.5)), -a*sn*(1+2*sharpness*cs)*k, a*waveNumber*cs);
    }
    float4 Wave(float2 mode, float2 k, float waveNumber, float omega, float previousAmplitude,
                float2 p, float cell, float2 history) {
        float wavelength = 6.2831853 / waveNumber;
        float amplitude = lerp(mode.x, previousAmplitude, history.y);
        float a = amplitude * (1 - smoothstep(wavelength*.25, wavelength*.50, cell));
        if (a==0) return 0;
        float phase = dot(k,p) + mode.y + omega*history.x;
        float s,c;
        sincos(phase,s,c);
        // The last channel is the convergence of the wave's horizontal orbital displacement.
        return Shape(k,waveNumber,amplitude,a,s,c);
    }
    float4 Unresolved(float2 mode, float2 k, float waveNumber, float omega, float previousAmplitude,
                      float2 p, float pixel, float2 history, float cell) {
        float wavelength = 6.2831853 / waveNumber;
        float missing = smoothstep(wavelength*.25, wavelength*.50, cell);
        if (missing==0) return 0;
        return missing * Wave(mode,k,waveNumber,omega,previousAmplitude,p,pixel,history);
    }
};
Surface s;
SailingWaterMath water;
float2 p = Position.xy * .01;
"""
LONG_WIND_COUNT = 6
WIND_WAVE_COUNT = 14
# Only amplitude and phase change as the yacht sails. Cook the constant wave
# vectors directly from the native sampler for the surface and its depth pass.
WAVE_VECTORS = list(unreal.CoralMaterialAuthoring.get_sea_wave_vectors())
WAVE_COUNT = len(WAVE_VECTORS)


def wave_terms(indices, unresolved=False):
    terms = []
    for i in indices:
        k = WAVE_VECTORS[i]
        length = math.hypot(k.x,k.y)
        omega = math.sqrt(9.81*length)
        method = "Unresolved" if unresolved else "Wave"
        cell = ",Grid.x" if unresolved else ""
        terms.append(f"s.{method}(Wave{i}.zw,float2({k.x:.10g},{k.y:.10g}),{length:.10g},{omega:.10g},"
                     f"PrevAmp{i//4}.{'xyzw'[i%4]},p,Footprint.x,History{cell})")
    return " + ".join(terms)


def vertex_spectrum(indices, field, orbit, storm=False):
    """Accumulate displacement, slope, drift and foam history from one phasor per mode."""
    terms = []
    for i in indices:
        k = WAVE_VECTORS[i]
        length = math.hypot(k.x, k.y)
        omega = math.sqrt(9.81*length)
        # Foam drifts at 1.35 m/s. Rotate today's phase back by 0.75 and
        # 2.1 seconds. The birth compression is independent of mesh filtering.
        history = ""
        if storm and 2*math.pi/length <= 60:
            frequency = omega - 1.35*(-.052336*k.x-.99863*k.y)
            a, b = .75*frequency, 2.1*frequency
            history = f"""
                compressionHistory+=Wave{i}.z*{length:.10g}*(
                    cs*float2({math.cos(a):.10g},{math.cos(b):.10g})-
                    sn*float2({math.sin(a):.10g},{math.sin(b):.10g}));"""
        condition = "weight>0. || Footprint.x<3.8" if history else "weight>0."
        terms.append(f"""
        {{
            const float2 k=float2({k.x:.10g},{k.y:.10g});
            const float wavelength=6.2831853/{length:.10g};
            float weight=1.-smoothstep(wavelength*.25,wavelength*.50,Footprint.x);
            if ({condition}) {{
                float amplitude=lerp(Wave{i}.z,PrevAmp{i//4}.{'xyzw'[i%4]},History.y);
                float sn,cs;
                sincos(dot(k,p)+Wave{i}.w+{omega:.10g}*History.x,sn,cs);
                {field}+=s.Shape(k,{length:.10g},amplitude,amplitude*weight,sn,cs);
                {orbit}+=Wave{i}.z*sn*float2({k.x/length:.10g},{k.y/length:.10g})*weight;
                {history}
            }}
        }}""")
    return "".join(terms)


LONG_WAVES = f"""
Height=0;
Motion=0;
[branch] if (Coast.x<=-8) return 0;
float4 sea=0;
float2 orbit=0;
{vertex_spectrum(range(LONG_WIND_COUNT), "sea", "orbit")}
float swell=water.Swell(Coast.x);
orbit*=swell;
""" + """
float foam = 0;
if (Coast.x < 38) {
    float4 peel = water.Peel(p.x,p.y,Coast.w);
    TidalRocks rocks;
    float4 bend;
    float4 flow=rocks.Read(RockFlow,p,Coast.w,bend);
    peel.xyz+=float3(flow.x,bend.xy);
    float index=water.ProfileIndex(Coast.x);
    int2 texel=int2((int)index,2*(int)Coast.w);
    float4 lo=Profile.Load(int3(texel,0)), hi=Profile.Load(int3(texel+int2(1,0),0));
    float4 dlo=Profile.Load(int3(texel+int2(0,1),0)), dhi=Profile.Load(int3(texel+int2(1,1),0));
    float4 roller=water.Roller(Coast.x,T+peel.x,SeaScale,Coast.w,lo,hi,dlo,dhi,frac(index));
    float2 flankSlope=0;
    [branch] if (flow.w>.035) {
        float4 travel=water.Curve(lo.x,hi.x,dlo.x,dhi.x,frac(index));
        float4 bore=water.RockBore(flow.w,T+peel.x+travel.x/water.BreakerFrequency(),SeaScale,Coast.w);
        float4 gate=water.BoreWindow(Coast.x);
        roller.xyz+=gate.x*float3(bore.x,bore.z*travel.y/water.BreakerFrequency(),bore.z);
        roller.y+=gate.y*bore.x;
        flankSlope=gate.x*bend.zw*bore.y;
    }
    float2 washSlope;
    float4 wash=rocks.Wash(RockWash,RockWashSampler,water.RockTile(p.x,p.y,Coast.w),T,washSlope,true);
    float4 window=water.BoreWindow(Coast.x);
    float washSize=.84*sqrt(min(SeaScale,2.5));
    roller.x+=washSize*window.x*wash.x;
    roller.y+=washSize*window.y*wash.x;
    flankSlope+=washSize*window.x*washSlope;
    float lod = 1-smoothstep(2.5,6.0,Footprint.x);
    sea.yz = sea.yz*swell + Coast.yz*(roller.y*lod+sea.x*water.SwellSlope(Coast.x)) + (peel.yz*roller.z+flankSlope)*lod;
    sea.x = sea.x*swell + roller.x*lod;
    sea.w *= swell;
    foam = roller.w;
}
float residue=0;
[branch] if (SeaScale>1.6) {
    float4 storm=0;
    float2 stormOrbit=0, compressionHistory=0;
""" + vertex_spectrum(range(WIND_WAVE_COUNT,WAVE_COUNT), "storm", "stormOrbit", storm=True) + """
    float3 transfer=water.StormTransfer(p.x,p.y,Coast,SeaScale).xyz;
    sea += storm*transfer.x;
    sea.yz += transfer.yz*storm.x;
    orbit+=stormOrbit*transfer.x;
    float2 wash=smoothstep(.11,.29,compressionHistory*transfer.x);
    residue=max(.72*wash.x,.40*wash.y)*(1.-smoothstep(.8,3.8,Footprint.x));
}
Motion=Shelter.x*float3(orbit,residue);
sea.w*=Shelter.x;
foam*=Shelter.x;
"""

SHORT_WAVES = f"""
[branch] if (Coast.x<=-8 || Footprint.x>={math.ceil(max(math.pi/math.hypot(k.x,k.y) for k in WAVE_VECTORS[LONG_WIND_COUNT:WIND_WAVE_COUNT]))}) return 0;
float4 chop = {wave_terms(range(LONG_WIND_COUNT, WIND_WAVE_COUNT))};
""" + """
if (Coast.x < 38) {
    float swell = water.Swell(Coast.x);
    chop.yz = chop.yz*swell + Coast.yz*(chop.x*water.SwellSlope(Coast.x));
    chop.xw *= swell;
}
chop.w*=Shelter.x;
"""

CONTACT_MATH = WATER_MODEL + """
SailingWaterMath water;
float2 p = Position.xy*.01;
float3 sea = 0;
float foam = 0;
float2 dir = WakePose.zw, right = float2(-dir.y,dir.x);
float2 relative = p-WakePose.xy;
float a = -dot(relative,dir), b = dot(relative,right);
if (Footprint.x<2.5 && WakeSpeed>.35 && a>-10 && a<=24 && abs(b)<=16) {
    float4 h = water.HullWave(a,b,WakeSpeed,WakeBias);
    float lod = 1-smoothstep(.7,2.5,Footprint.x);
    sea.x += h.x*lod;
    sea.yz += (-dir*h.y+right*h.z)*lod;
    // A free gravity wave changes the reflecting normal without entraining air.
}
float4 rings = water.Impact(p.x-Ring0.x,p.y-Ring0.y,T-Ring0.z,Ring0.w)
             + water.Impact(p.x-Ring1.x,p.y-Ring1.y,T-Ring1.z,Ring1.w)
             + water.Impact(p.x-Ring2.x,p.y-Ring2.y,T-Ring2.z,Ring2.w)
             + water.Impact(p.x-Ring3.x,p.y-Ring3.y,T-Ring3.z,Ring3.w);
sea += rings.xyz*(1-smoothstep(.6,1.9,Footprint.x));
foam = max(foam,smoothstep(.08,.22,rings.x)*.48);
[branch] if (Footprint.x<5 && max(NearWhalePrint.w,FarWhalePrint.w)>0) {
    float4 whaleRings=water.WhaleRing(p.x-NearWhalePrint.x,p.y-NearWhalePrint.y,T-NearWhalePrint.z,NearWhalePrint.w)
                    + water.WhaleRing(p.x-FarWhalePrint.x,p.y-FarWhalePrint.y,T-FarWhalePrint.z,FarWhalePrint.w);
    sea += whaleRings.xyz*(1-smoothstep(1.6,5.,Footprint.x));
}
"""


TRAFFIC_WATER = WATER_MODEL + """
struct Tracks {
    float4 Sample(Texture2D chart, int row, float4 box, float2 p, float time, float footprint) {
        [branch] if (any(p<box.xy) || any(p>box.zw) || box.z<=box.x) return 0;
        float3 size=chart.Load(int3(0,row,0)).rgb;
        float4 m=chart.Load(int3(1,row,0)), axis=chart.Load(int3(2,row,0));
        float2 group=m.xy+.40*axis.xy*m.a*(time-m.z);
        float best=1e28, foam=0;
        float4 source=0;
        float3 heading=0;
        [loop] for (int j=1; j<8; ++j) {
            float4 older=chart.Load(int3(1+2*j,row,0)), nextAxis=chart.Load(int3(2+2*j,row,0));
            if (nextAxis.a<=0) break;
            float2 g=older.xy+.40*nextAxis.xy*older.a*(time-older.z);
            float2 segment=g-group, offset=p-group;
            float u=saturate(dot(offset,segment)/max(.001,dot(segment,segment)));
            float2 near=offset-u*segment;
            float distance2=dot(near,near);
            if (distance2<best) {
                best=distance2;
                source=lerp(m,older,u);
                heading=lerp(axis.xyw,nextAxis.xyw,u);
            }
            // Bubbles are carried by the slower water left behind the stern.
            // Project onto the actual emission path, independently of wave group velocity.
            [branch] if (max(axis.z,nextAxis.z)>.02) {
                float2 route=older.xy-m.xy, fromStern=p-m.xy;
                float v=saturate(dot(fromStern,route)/max(.001,dot(route,route)));
                float seconds=max(0,time-lerp(m.z,older.z,v));
                float width=max(.24,.14*size.y+sqrt(seconds)*(.16+.040*size.y));
                float2 wake=fromStern-v*route;
                float r2=dot(wake,wake)/(width*width);
                [branch] if (r2<1) {
                    float air=lerp(axis.z,nextAxis.z,v)*(1-smoothstep(.035,1.,r2));
                    foam=max(foam,air*exp(-seconds/(1.5+.25*size.y)));
                }
            }
            m=older; axis=nextAxis; group=g;
        }
        // The slow bubble trail can outlive the gravity wave packet.
        [branch] if (heading.z<=1.) return float4(0,0,0,foam);
        float2 direction=heading.xy*rsqrt(max(.001,dot(heading.xy,heading.xy)));
        float2 delta=p-source.xy;
        float along=dot(delta,direction), speed=source.w, age=time-source.z;
        float aft=speed*age-along;
        float lateral=dot(delta,float2(-direction.y,direction.x));
        float span=max(2.,.42*size.x+1.3*speed);
        float lag=.4*speed*age-along;
        float envelope=(heading.z-1.)*(1.-smoothstep(.22*span,span,max(lag,-lag-.92*size.x)));
        [branch] if (envelope==0.) return float4(0,0,0,foam);
        SailingWaterMath w;
        float4 h=w.Kelvin(aft,lateral,speed,size.x,size.y,footprint,size.z>.5)*envelope;
        return float4(h.x,-direction*h.y+float2(-direction.y,direction.x)*h.z,max(foam,h.a));
    }
};
Tracks tracks;
float2 p=Position.xy*.01;
// The vertex pass supplies the mesh pitch; the pixel pass supplies its
// projected footprint. Short crests must not displace undersampled triangles.
float wakeFootprint=max(0.,Footprint.x);
float4 sum=tracks.Sample(Map,0,B0,p,T,wakeFootprint)+tracks.Sample(Map,1,B1,p,T,wakeFootprint)+tracks.Sample(Map,2,B2,p,T,wakeFootprint);
[branch] if (ActiveRows>0 && all(p>=B3.xy) && all(p<=B3.zw)) {
    // With one powered craft the aggregate box already is its exact box.
    [branch] if (ActiveRows==1)
        sum+=tracks.Sample(Map,3,B3,p,T,wakeFootprint);
    else {
        [loop] for (int row=3; row<3+(int)ActiveRows; ++row)
            sum+=tracks.Sample(Map,row,Map.Load(int3(17,row,0)),p,T,wakeFootprint);
    }
}
return sum;
"""


def previous_frame(asset, now, previous):
    switch = expression(asset,unreal.MaterialExpressionPreviousFrameSwitch)
    for pin, value in (("Current Frame",now),("Previous Frame",previous)):
        node, output = value if isinstance(value,tuple) else (value,"")
        link(node,switch,pin,output)
    return switch


def interpolate_water(asset, node, output=""):
    interpolator = expression(asset,unreal.MaterialExpressionVertexInterpolator)
    link(node,interpolator,"",output)
    return interpolator


def water_fields(asset, world, grid, pixel, time, scale):
    previous = expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name="SeaHistory",
                          default_value=unreal.LinearColor(0,1,0,1))
    backward = expression(asset,unreal.MaterialExpressionAppendVector)
    link(previous,backward,"A","B")
    link(previous,backward,"B","A")
    present = expression(asset,unreal.MaterialExpressionConstant2Vector,r=0,g=0)
    history = previous_frame(asset,present,backward)
    time = previous_frame(asset,time,(previous,"R"))
    scale = previous_frame(asset,scale,(previous,"G"))
    step = expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name="GridStep",
                      default_value=unreal.LinearColor(0,0,0,0))
    shift = previous_frame(asset,number(asset,(0,0,0)),step)
    world = shader(asset,"return World+Step;",{"World":world,"Step":shift},OUTPUT.CMOT_FLOAT3)
    waves = {"Position": world, "T": time, "SeaScale": scale,
             "History":history}
    waves["Profile"] = survey_texture(asset,"SurfProfile")
    waves["RockFlow"] = survey_texture(asset,"RockFlow")
    waves["RockWash"] = survey_texture(asset,"RockWash")
    contacts = {"Position": world, "T": time, "WakeSpeed": parameter(asset,"WakeSpeed",0),
                "WakeBias": parameter(asset,"WakeBias",0), "Footprint": grid}
    spectrum = [f"Wave{i}" for i in range(WAVE_COUNT)] + [f"PrevAmp{i}" for i in range((WAVE_COUNT+3)//4)]
    marks = [f"Mark{i}" for i in range(8)]
    axes = [f"Axes{i}" for i in range(4)]
    biases = [f"MarkBias{i}" for i in range(2)]
    for i, name in enumerate(spectrum + ["WakePose", "NearWhalePrint", "FarWhalePrint"] + [f"Ring{i}" for i in range(4)] + marks + axes + biases):
        vector = expression(asset, unreal.MaterialExpressionVectorParameter, y=i*125,
                            parameter_name=name, default_value=unreal.LinearColor(0,0,0,0))
        full = expression(asset, unreal.MaterialExpressionAppendVector, x=-240, y=i*125)
        link(vector,full,"A")
        link(vector,full,"B","A")
        (waves if name in spectrum else contacts)[name] = full
    coast_enabled = parameter(asset,"CoralCoast",0)
    city_inputs = {"CityField":survey_texture(asset,"MeridianCoast"),
                   "CityEnabled":parameter(asset,"MeridianEnabled",0)}
    def survey(interpolated=None):
        # Coast distance and pier shelter come from the same four texels.
        # Coarse triangles may need a fresh shelter even if their coast can
        # be interpolated. Fine triangles already carry the sheltered slope.
        inputs = {"P":world,"Enabled":coast_enabled,**city_inputs}
        code = ""
        if interpolated is not None:
            inputs.update(Grid=grid,Shore=interpolated,Footprint=pixel)
            code = """
                bool reuse=Grid.x<1.4 || Shore.x>100.+4.*Grid.x;
                [branch] if (reuse && (CityEnabled<.5 || Grid.x<=.65 || Shore.x<=-8 || Footprint.x>=2.001*Grid.x)) {
                    Pier=float3(1,0,0);
                    return Shore;
                }
                """
        code += """
            MeridianField city;
            float2 worldXY=P.xy*.01;
            float4 surveyed=city.Read(CityField,worldXY,CityEnabled,Pier);
            """
        if interpolated is not None:
            code += "[branch] if (reuse) return Shore;\n"
        code += """
            if (Enabled<.5) return float4(1000,0,0,-1);
            SailingWaterMath w;
            return city.Coast(w.Coast(worldXY.x,worldXY.y),surveyed);
            """
        node = shader(asset,WATER_MODEL+MERIDIAN_FIELD+code,inputs,OUTPUT.CMOT_FLOAT4)
        pin = unreal.CustomOutput()
        pin.set_editor_property("output_name","Pier")
        pin.set_editor_property("output_type",OUTPUT.CMOT_FLOAT3)
        node.set_editor_property("additional_outputs",[pin])
        return node, (node,"Pier")

    coast, shelter = survey()
    vertex_inputs = {**waves,"Footprint":grid,"Coast":coast,"Shelter":shelter}

    # Packet position, direction and speed are fixed when the sterns pass. The
    # expression runs on vertices, including when the fragment shader reads it.
    packets = []
    for i in range(len(marks)):
        direction = f"Axes{i//2}." + ("xy" if i%2 == 0 else "zw")
        packets.append(f"""
        {{
            float4 mark = Mark{i};
            float2 direction = {direction}, beam = float2(-direction.y,direction.x);
            float2 d = p-mark.xy;
            float4 h = water.ShedWake(dot(d,direction),dot(d,beam),T-mark.z,mark.w,MarkBias{i//4}.{"xyzw"[i%4]});
            trail += float3(h.x,direction*h.y+beam*h.z);
        }}""")
    # Coarse vertices cannot represent a shed packet. The filter is exactly
    # zero there, including in the previous-frame displacement pass.
    local = shader(asset, CONTACT_MATH + """
        [branch] if (Footprint.x>=3.2) return float4(sea,foam);
        float3 trail = 0;
        """ + "".join(packets) + """
        sea += trail*(1-smoothstep(.85,3.2,Footprint.x));
        return float4(sea,foam);
        """, contacts, OUTPUT.CMOT_FLOAT4)
    # The displacement and the interpolator share the long-wave and shore-breaker result.
    long_vertex = shader(asset,WAVE_MATH+LONG_WAVES+"Height=sea.x; return float4(sea.w,sea.yz,foam);",
                         vertex_inputs,OUTPUT.CMOT_FLOAT4)
    height_pin = unreal.CustomOutput()
    height_pin.set_editor_property("output_name","Height")
    height_pin.set_editor_property("output_type",OUTPUT.CMOT_FLOAT1)
    motion_pin = unreal.CustomOutput()
    motion_pin.set_editor_property("output_name","Motion")
    motion_pin.set_editor_property("output_type",OUTPUT.CMOT_FLOAT3)
    long_vertex.set_editor_property("additional_outputs",[height_pin,motion_pin])
    short_vertex = shader(asset,WAVE_MATH+SHORT_WAVES+"return chop;",vertex_inputs,OUTPUT.CMOT_FLOAT4)
    tracks = {"Position":world, "T":time, "Map":survey_texture(asset,"TrainTracks"),
              "ActiveRows":parameter(asset,"ActiveWakeRows",8)}
    for i in range(4):
        box = expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name=f"TrainBox{i}",
                         default_value=unreal.LinearColor(1,1,-1,-1))
        bounds = expression(asset,unreal.MaterialExpressionAppendVector)
        link(box,bounds,"A")
        link(box,bounds,"B","A")
        tracks[f"B{i}"] = bounds
    fleet = shader(asset,TRAFFIC_WATER,{**tracks,"Footprint":grid},OUTPUT.CMOT_FLOAT4)
    # Apply the pier shelter once to the entire crest, including overlapping wakes.
    # The same transfer and its derivatives drive buoyancy and the lighting normal.
    transfer = shader(asset, WATER_MODEL+"""
        SailingWaterMath water;
        return water.PierTransfer(LongHeight+Chop.x+Local.x+Fleet.x,Shelter.x).xyz;
        """, {"LongHeight":(long_vertex,"Height"),"Chop":short_vertex,"Fleet":fleet,
              "Local":local,"Shelter":shelter},OUTPUT.CMOT_FLOAT3)
    # World-aligned shallow water on excavated beaches. X is premultiplied
    # elevation (m), YZ current (m/s). W blends the apron from 0 to 1,
    # then carries entrained air above 1 in the interior.
    pool = expression(asset,unreal.MaterialExpressionTextureObjectParameter,
                      parameter_name="SandFlow",texture=unreal.load_asset("/Engine/EngineResources/Black"),
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    window = expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name="SandWindow",
                        default_value=unreal.LinearColor(0,0,0,0))
    channel = shader(asset, """
        float2 uv=(P.xy-Window.xy)*Window.z;
        [branch] if (Window.z<=0 || any(uv<=0) || any(uv>=1)) return 0;
        return Texture2DSampleLevel(Pool,PoolSampler,uv,0);
        """, {"P":world,"Pool":pool,"Window":window},OUTPUT.CMOT_FLOAT4)
    offset = shader(asset, "return float3(Step.xy,100*(Transfer.x*(1-saturate(C.w))+C.x));",
                    {"Transfer":transfer,"Step":shift,"C":channel},OUTPUT.CMOT_FLOAT3)
    # Sub-metre vertices already resolve the surveyed shore profile. Farther
    # out, recompute it on coarse triangles that may cross an island's coast.
    pixel_coast, pixel_shelter = survey(interpolate_water(asset,coast))
    # Motion is computed by the displacement node. Previous-frame velocity
    # uses its height output only, so the compiler can drop the drift there.
    orbital = (long_vertex,"Motion")
    # Pack the height derivative with the foam to stay within eight UV channels on Metal.
    local_film = interpolate_water(asset,shader(asset,"return float3(Motion.z,Transfer.y,Fleet.a);",
        {"Motion":orbital,"Transfer":transfer,"Fleet":fleet},OUTPUT.CMOT_FLOAT3))
    resolved=interpolate_water(asset,shader(asset,"""
        float wakeWeight=1-smoothstep(.65,1.30,Grid.x);
        float2 slope=Water.yz+Chop.yz+Gust.yz+wakeWeight*Fleet.yz;
        return float4(Water.x+Chop.w,Transfer.y*slope+Transfer.z*Shelter.yz,Water.w+Gust.w);
        """,{"Water":long_vertex,"Chop":short_vertex,"Gust":local,"Fleet":fleet,"Grid":grid,
             "Transfer":transfer,"Shelter":shelter},OUTPUT.CMOT_FLOAT4))
    orbit_xy = interpolate_water(asset,shader(asset,"return Motion.xy;",{"Motion":orbital},OUTPUT.CMOT_FLOAT2))
    film = shader(asset,"return float3(Orbit,Local.x);",{"Orbit":orbit_xy,"Local":local_film},OUTPUT.CMOT_FLOAT3)
    # Reuse the surface already solved for displacement in the fine foreground mesh.
    # Only coarse triangles need the short crests and gravity waves restored per pixel.
    distant_fleet=shader(asset, "[branch] if (Cell.x<=.65) return float4(0,0,0,Local.z);\n"+TRAFFIC_WATER,
                         {**tracks,"Cell":grid,"Local":local_film,"Footprint":pixel},OUTPUT.CMOT_FLOAT4)
    # The mesh already carries the long swell, surf profile and impact gradients.
    # Restore only the fraction of each wind wave removed by the mesh filter.
    # The expensive surveyed breaker and rock solve stays on the vertices.
    # A missing mode needs both a coarse cell (> wavelength / 4) and a
    # fine pixel (< wavelength / 2). Round the group bounds outwards.
    wavelengths = [2*math.pi/math.hypot(k.x,k.y) for k in WAVE_VECTORS]
    long_cell = .2499*min(wavelengths[:LONG_WIND_COUNT])
    short_pixel = .5001*max(wavelengths[LONG_WIND_COUNT:WIND_WAVE_COUNT])
    storm_pixel = .5001*max(wavelengths[WIND_WAVE_COUNT:])
    surface = shader(asset,WAVE_MATH+f"""
        float restore=smoothstep(.65,1.30,Grid.x);
        float4 result=Resolved+float4(0,Local.y*restore*Fleet.yz,0);
        [branch] if (restore<=0 || Coast.x<=-8 || Footprint.x>=2.001*Grid.x) return result;
        float4 wind=0;
        [branch] if (Grid.x>{long_cell:.9g})
            wind={wave_terms(range(LONG_WIND_COUNT), unresolved=True)};
        [branch] if (Footprint.x<{short_pixel:.9g})
            wind=wind+{wave_terms(range(LONG_WIND_COUNT, WIND_WAVE_COUNT), unresolved=True)};
        float swell=water.Swell(Coast.x);
        float3 unresolved=float3(wind.w*swell,wind.yz*swell+wind.x*Coast.yz*water.SwellSlope(Coast.x));
        float height=wind.x*swell;
        [branch] if (SeaScale>1.6 && Grid.x>{min(wavelengths[WIND_WAVE_COUNT:])*.25:.6g} && Footprint.x<{storm_pixel:.9g}) {{
            float4 storm={wave_terms(range(WIND_WAVE_COUNT,WAVE_COUNT), unresolved=True)};
            float3 transfer=water.StormTransfer(p.x,p.y,Coast,SeaScale).xyz;
            unresolved+=float3(storm.w*transfer.x,storm.yz*transfer.x+storm.x*transfer.yz);
            height+=storm.x*transfer.x;
        }}
        result.xyz+=restore*float3(Pier.x*unresolved.x,Local.y*unresolved.yz+height*Pier.yz);
        return result;
        """,{**waves,"Pier":pixel_shelter,"Coast":pixel_coast,"Footprint":pixel,"Grid":grid,"Resolved":resolved,"Local":local_film,"Fleet":distant_fleet},OUTPUT.CMOT_FLOAT4)
    return surface, pixel_coast, offset, film, distant_fleet, contacts["WakePose"], {name:contacts[name] for name in ("NearWhalePrint","FarWhalePrint")}, channel


def sample_texture(asset, texture, coordinates, *, normal=False, linear=False):
    if not texture:
        raise RuntimeError("Missing a Coral Pass water texture")
    sampler = unreal.MaterialSamplerType
    node = expression(asset, unreal.MaterialExpressionTextureSample, texture=texture,
                      sampler_type=sampler.SAMPLERTYPE_NORMAL if normal else
                      sampler.SAMPLERTYPE_LINEAR_COLOR if linear else sampler.SAMPLERTYPE_COLOR)
    link(coordinates, node, "")
    return node


FOAM_TEXTURE = "/Water/Textures/Foam/T_WaterFlow_03_Foam_Tiled"


def wave_volume(source, name):
    path = f"{ROOT}/Textures/VT_{name}"
    if ASSETS.does_asset_exist(path):
        volume = ASSETS.load_asset(path)
        if f"VT_{name}" not in os.environ.get("SAILING_REIMPORT_TEXTURES","").split(","):
            return volume
    else:
        volume = TOOLS.create_asset(f"VT_{name}",f"{ROOT}/Textures",unreal.VolumeTexture,unreal.VolumeTextureFactory())
    if not unreal.CoralMaterialAuthoring.import_wave_volume(volume,str(source/f"{name}.bgra"),128,128):
        raise RuntimeError(f"Could not import the Fourier wave sequence for {name}")
    ASSETS.save_loaded_asset(volume,only_if_is_dirty=False)
    return volume


def water(source):
    asset = material("M_CoralWater", two_sided=True)
    asset.set_editor_property("tangent_space_normal", False)
    asset.set_editor_property("has_pixel_animation", True)
    world = expression(asset, unreal.MaterialExpressionWorldPosition,
                       world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    grid = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    time = parameter(asset, "SeaTime", 0)
    scale = parameter(asset, "SeaScale", 1)
    rainfall = parameter(asset, "RainIntensity", 0)
    # Cull sub-grid displacement in the vertex stage. Sub-grid slopes still reflect light
    # until the wavelength falls below a pixel, including beyond the last displaced ring.
    pixel = shader(asset, "return max(length(ddx(P.xy)),length(ddy(P.xy)))*.005;",
                   {"P": world}, OUTPUT.CMOT_FLOAT1)
    sea, coast, offset, orbit, fleet, wake_pose, whale_prints, sand_flow = water_fields(asset,world,grid,pixel,time,scale)
    view = expression(asset, unreal.MaterialExpressionCameraVectorWS)
    side = expression(asset, unreal.MaterialExpressionTwoSidedSign)
    eye_distance = expression(asset, unreal.MaterialExpressionPixelDepth)
    depth = shader(asset, """
        // From below, water lies between the camera and the surface.
        float path = Side < 0 ? Surface : max(0.,Bed-Surface);
        return float2(path,path*.01*max(.08,abs(View.z)));
        """, {"Bed": expression(asset, unreal.MaterialExpressionSceneDepthWithoutWater),
               "Surface": eye_distance, "View": view, "Side": side}, OUTPUT.CMOT_FLOAT2)
    shore = shader(asset, ROCK_MODEL+"""
        Backwash=0; Front=40;
        [branch] if (Coast.x>=38 || Coast.x<=-8) return 0;
        SailingWaterMath water;
        TidalRocks rocks;
        float2 p=P.xy*.01;
        float4 bend;
        float4 rock=rocks.Read(RockFlow,p,Coast.w,bend);
        float t = T+water.Peel(p.x,p.y,Coast.w).x+rock.x;
        float index=water.ProfileIndex(Coast.x);
        int2 i=int2((int)index,2*(int)Coast.w);
        float travel=lerp(Profile.Load(int3(i,0)).x,Profile.Load(int3(i+int2(1,0),0)).x,frac(index));
        float local=t+travel/water.BreakerFrequency();
        float2 offshore = Coast.yz/max(.1,length(Coast.yz));
        float2 tangent = float2(-offshore.y,offshore.x);
        // Rock walls turn both strokes along the scanned contour. Foam trapped
        // in a pocket releases later than the exposed water on either flank.
        float4 tip=water.SwashTip(t,Scale,Coast.w);
        float4 lag=water.SwashTip(max(t,local)-.62*saturate(rock.w),Scale,Coast.w);
        Front=Coast.x-tip.x;
        float2 current=offshore+rock.yz;
        current*=min(1.,1.8/max(.01,length(current)));
        float across = (lag.x-1.25)*.60;
        float2 unused;
        float4 tile=water.RockTile(p.x,p.y,Coast.w);
        float4 wash=rocks.Wash(RockWash,RockWashSampler,tile,T,unused,false);
        float along = .24*sin(.27*t+.07*p.x-.03*p.y);
        Backwash.z = travel/6.2831853;
        Backwash.w = (water.BreakerFrequency()*t+Coast.w)/6.2831853;
        Backwash.x=wash.a;
        float2 inTile=float2(tile.x,fmod(tile.y,128.));
        float2 margin=min(inTile,127.-inTile);
        Backwash.y=tile.z>0 ? smoothstep(1.,8.,min(margin.x,margin.y))*smoothstep(.025,.70,rock.w) : 0.;
        float weight = smoothstep(-8.,-5.,Coast.x)*(1-smoothstep(7.,35.,Coast.x));
        return float4(current*across+tangent*along+1.12*wash.yz,weight,tip.y);
        """, {"P": world, "Coast": coast, "T": time, "Scale": scale,
              "Profile":survey_texture(asset,"SurfProfile"),"RockFlow":survey_texture(asset,"RockFlow"),"RockWash":survey_texture(asset,"RockWash")}, OUTPUT.CMOT_FLOAT4)
    drain_pin=unreal.CustomOutput()
    drain_pin.set_editor_property("output_name","Backwash")
    drain_pin.set_editor_property("output_type",OUTPUT.CMOT_FLOAT4)
    front_pin=unreal.CustomOutput()
    front_pin.set_editor_property("output_name","Front")
    front_pin.set_editor_property("output_type",OUTPUT.CMOT_FLOAT1)
    shore.set_editor_property("additional_outputs",[drain_pin,front_pin])
    drift = shader(asset, """
        float2 p = Position.xy*.01;
        return p+Orbit.xy+.36*float2(sin(.065*p.y+.047*p.x-.17*T),cos(.078*p.x-.031*p.y-.13*T));
        """, {"Position":world, "Orbit":orbit, "T":time}, OUTPUT.CMOT_FLOAT2)
    volumes = {name:expression(asset,unreal.MaterialExpressionTextureObject,texture=wave_volume(source,name),
                               sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
               for name in ("WindChop","Capillary")}
    detail = shader(asset, """
        struct WindField {
            // A grazing pixel spans a long strip across the waves. Isotropic 3D
            // mips also average several phases in time, erasing the cross-strip
            // detail. Integrate the long axis explicitly at the current phase.
            float4 Sample(Texture3D field, SamplerState state, float2 pos, float phase,
                          float2 axis, float width, float area, float period) {
                float span=max(1e-6,width/period);
                float minor=area/(period*period*span);
                float3 q=float3(pos/period,phase);
                // A pixel smaller than one texel is already filtered by the
                // texture unit. Save the extra taps for grazing footprints.
                [branch] if (span*128<=1 || span<1.5*minor)
                    return Texture3DSampleLevel(field,state,q,max(0,log2(span*128)));
                float lod=max(0,log2(128*max(minor,span*.25)));
                float3 d=float3(axis*(.125/period),0);
                return .25*(Texture3DSampleLevel(field,state,q-3*d,lod)+Texture3DSampleLevel(field,state,q-d,lod)
                           +Texture3DSampleLevel(field,state,q+d,lod)+Texture3DSampleLevel(field,state,q+3*d,lod));
            }
        };
        WindField field;
        float2 wind=float2(-.052336,-.998630), across=float2(-wind.y,wind.x);
        float2 q=float2(dot(P,wind),dot(P,across));
        // Both fields are uniform scalings of the same advected coordinates.
        // Evaluate the footprint once in metres and scale it into each volume.
        float2 dx=ddx(q), dy=ddy(q);
        float2 major=dot(dx,dx)>dot(dy,dy) ? dx : dy;
        float footprint=length(major);
        float area=abs(dx.x*dy.y-dx.y*dy.x);
        float4 chop=field.Sample(WindChop,WindChopSampler,q,T/8+.5/128,major,footprint,area,16.);
        float4 fine=field.Sample(Capillary,CapillarySampler,q,T/4.55+.5/128,major,footprint,area,2.8);
        float2 oblique=float2(.573576,.819152), beam=float2(-oblique.y,oblique.x);
        float2 qr=float2(dot(q,oblique),dot(q,beam));
        float4 crossing=Texture3DSample(WindChop,WindChopSampler,float3(qr/10.4+.27,T/6.45+.41));
        float2 lateral=(crossing.rg*2-1)*.76;
        float2 crossDir=float2(.8660254,.5), crossBeam=float2(-crossDir.y,crossDir.x);
        float2 crossed=float2(dot(q,crossDir),dot(q,crossBeam));
        float4 small=Texture3DSample(Capillary,CapillarySampler,float3(crossed/1.4+.37,T/3.22+.29));
        float2 a=(chop.rg*2-1)*.76, b=(fine.rg*2-1)*.43;
        float2 c=(small.rg*2-1)*.43;
        float gale=smoothstep(2.4,4.5,Scale);
        // Long, intermittent gust fronts leave smooth windows between patches
        // of capillaries. Advection follows the same wind axes as the wave bake.
        float downwind=q.x-2.7*T;
        float crosswind=q.y+1.6*sin(.094*downwind+.09*q.y);
        float patch=.5+.31*sin(.32*crosswind+.045*downwind)*cos(.067*downwind)
                        +.19*sin(.107*crosswind-.083*downwind+.58*sin(.54*crosswind));
        // Maintain a cross sea between gusts in the trade winds. Otherwise
        // the larger swells reflect entire clouds like sheets of glass.
        float trade=smoothstep(.35,.94,Scale)*(1.-smoothstep(1.2,2.4,Scale));
        float gust=lerp(.45+.12*trade,1.26,smoothstep(.10,.85,patch));
        float energy=gust*pow(min(Scale,1.94),.34)*(lerp(.66,1.18,smoothstep(1.,3.9,Scale))+.32*trade);
        float fineGain=.85+.38*trade;
        float crossGain=.52+.28*trade;
        float variance=1.28*max(0,chop.b*.76*.76-dot(a,a))+fineGain*fineGain*max(0,fine.b*.43*.43-dot(b,b))
                      +crossGain*crossGain*max(0,small.b*.43*.43-dot(c,c));
        // The crest's upwind face steepens as the short gravity wave passes;
        // its opposing direction and the secondary train interrupt long glints.
        // A pixel can cover several ripples on a receding wave. Transfer
        // unresolved slope energy into roughness instead of sparkling normals.
        // Very short waves also move between samples in time. Keep some of
        // their energy in the specular lobe even at sub-centimetre footprints.
        float fineWeight=.90*(1.-smoothstep(.009,.059,footprint));
        float smallWeight=.74*(1.-smoothstep(.004,.029,footprint));
        // Keep the shorter train visible between long glints. At grazing
        // angles use the small dimension of the pixel footprint so the
        // crest can still break up reflections across its length.
        float narrow=area/max(.00001,footprint);
        float acrossWeight=1.-smoothstep(.006,.026,max(narrow,.34*footprint));
        fineWeight=max(fineWeight,.79*acrossWeight);
        float2 slope=(1.13*a*(1+.52*(fine.a-.5)*fineWeight)+fineGain*b*fineWeight
                      +crossGain*(crossDir*c.x+crossBeam*c.y)*smallWeight
                      +.62*(oblique*lateral.x+beam*lateral.y))*energy;
        variance+=fineGain*fineGain*dot(b,b)*(1.-fineWeight*fineWeight)
                 +crossGain*crossGain*dot(c,c)*(1.-smallWeight*smallWeight);
        variance+=.3844*max(0,crossing.b*.76*.76-dot(lateral,lateral));
        // At the waterline the camera resolves centimetre ripples between
        // the larger wavelets. Rotate the capillary spectrum into the wind
        // and shorten its period with the square root of the tile length.
        float rippleWeight=1.-smoothstep(.002,.012,max(narrow,.57*footprint));
        float rippleVariance=.095*.095; // baked RMS slope at full minification
        [branch] if (rippleWeight>0.) {
            float2 along=float2(.906308,-.422618), normalToWind=float2(-along.y,along.x);
            float2 uv=float2(dot(q,along),dot(q,normalToWind))/.48;
            float4 ripple=Texture3DSampleLevel(Capillary,CapillarySampler,float3(uv,T/1.88+.61),
                                               max(0.,log2(max(.001,footprint)*128./.48)));
            float2 r=(ripple.rg*2-1)*.43;
            slope+=.66*energy*rippleWeight*(along*r.x+normalToWind*r.y);
            rippleVariance=lerp(rippleVariance,max(0.,ripple.b*.43*.43-dot(r,r)),rippleWeight*rippleWeight);
        }
        variance+=.66*.66*rippleVariance;
        return float4(wind*slope.x+across*slope.y,variance*energy*energy,.83*chop.a+.17*crossing.a);
        """, {**volumes,"P":drift,"T":time,"Scale":scale},OUTPUT.CMOT_FLOAT4)
    field_view = expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name="WakeFieldView",
                            default_value=unreal.LinearColor(0,0,0,0))
    field_inputs = {"P":world,"Flow":drift,"View":field_view,"Blend":(field_view,"A"),"Fleet":fleet}
    for channel in ("A","B"):
        field_inputs[channel] = expression(asset,unreal.MaterialExpressionTextureObjectParameter,
            parameter_name=f"WakeField{channel}",texture=unreal.load_asset("/Engine/EngineResources/Black"),
            sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    history = shader(asset, """
        float2 p = P.xy*.01, box = abs((p-View.xy)*View.z);
        float4 other=float4(0,0,saturate(Fleet.a),0);
        if (View.z<=0 || max(box.x,box.y)>=.5) return other;
        // Surface orbits bend the bubble lanes. The stored chart remains fixed
        // in the emission frame, including after a turn or throttle change.
        // The chart stores births in world space. A full storm orbit can be
        // wider than a hull. Bend strand edges at sub-metre scale so a newly
        // deposited sheet stays connected to the actual point of impact.
        float2 bend = Flow-p;
        float2 parcel=p+bend*(.68/max(1.,length(bend)));
        // Shear the advected boundary of the wake below the 45 cm field spacing.
        // Keep the distortion smaller than a cell at the source.
        float2 curl=float2(sin(3.9*parcel.y+1.7*parcel.x+.74*T),cos(3.3*parcel.x-1.3*parcel.y-.63*T));
        float2 uv = (parcel+.105*curl)*View.z;
        // At a field handoff the zero-weight snapshot contributes nothing.
        float4 field;
        [branch] if (Blend==1.) field=Texture2DSampleLevel(B,BSampler,uv,0);
        else {
            field=Texture2DSampleLevel(A,ASampler,uv,0);
            [branch] if (Blend!=0.) field=lerp(field,Texture2DSampleLevel(B,BSampler,uv,0),Blend);
        }
        [branch] if (all(field==0.)) return other;
        // Older bubbles disperse in patches along their original course.
        float eddy = .5+.5*sin(dot(p,float2(.53,-.24))+.8*sin(dot(p,float2(.13,.40))));
        float dilute = 1-smoothstep(.16,.78,max(field.r,max(field.g,field.b)));
        field.rgb *= 1-.28*dilute*eddy;
        return max(other,field*(1-smoothstep(.45,.5,max(box.x,box.y))));
        """,{**field_inputs,"T":time},OUTPUT.CMOT_FLOAT4)
    churn = shader(asset, """
        // Each channel tracks a different source of aerated water. The
        // disturbed surface persists in the gaps between visible foam cells.
        float wash=max(max(Trail.r*.79,Trail.g*.76), max(Trail.b,Trail.a*.85));
        return smoothstep(.025,.76,wash);
        """, {"Trail":history}, OUTPUT.CMOT_FLOAT1)
    lace_uv = shader(asset, """
        float gale = smoothstep(2.4,4.5,Scale);
        // Never blend elapsed time by a spatial mask. Its gradient would
        // stretch cells across the entire wake after a few minutes of play.
        float2 p = P - float2(-.052336,-.998630)*(.105*T) - Shore.z*Shore.xy;
        [branch] if (Wake>0.) p+=.16*Wake*float2(sin(1.7*p.y-.93*T),cos(1.3*p.x+.82*T));
        [branch] if (gale>0.) p+=.28*gale*float2(cos(.51*p.x-.72*T),sin(.62*p.y+.86*T));
        float2 eddy = float2(sin(.46*p.y-.37*T),cos(.40*p.x+.28*T));
        p+=(.34+.28*Shore.z)*eddy;
        p+=.12*float2(cos(2.4*p.y+.83*p.x-.41*T),sin(1.9*p.x-.74*p.y+.48*T));
        return float2(.91*p.x+.415*p.y,.91*p.y-.415*p.x)*.114;
        """, {"P":drift,"T":time,"Shore":shore,"Scale":scale,"Wake":churn}, OUTPUT.CMOT_FLOAT2)
    foam_texture = import_texture(source,"T_BreakerFoam","linear")
    grain = number(asset,FOAM_GRAIN_SCALE)
    # Roll and stretch the foam at decimetre scale while the whole raft travels
    # with the wash. Two crossing eddies shear the same material coordinates.
    strand_uv = shader(asset, """
        float2 p = UV*8.77;
        p += .23*float2(sin(2.3*p.y+.62*T+sin(p.x*1.6)),cos(2.8*p.x-.51*T));
        p += .065*float2(cos(6.3*p.y-.70*T),sin(7.2*p.x+.65*T));
        return float2(.28*p.x+.13*p.y,-.08*p.x+.17*p.y);
        """,{"UV":lace_uv,"T":time},OUTPUT.CMOT_FLOAT2)
    windrows = shader(asset, """
        float2 wind=float2(-.052336,-.998630), across=float2(-wind.y,wind.x);
        float along=dot(P,wind)-1.35*T, side=dot(P,across);
        // Stretch old foam along the wind. Vary its direction and spacing over each wave group.
        float bend=1.7*sin(.053*along+.067*side)+.65*sin(.12*along-.095*side+.23*sin(.09*side));
        return Grain*float2(along*.075+(side+bend)*.018,(side+bend)*.15);
        """, {"P":drift,"T":time,"Grain":grain},OUTPUT.CMOT_FLOAT2)
    froth_uv = shader(asset, """
        // Use the same advected parcel as the larger cells so the smaller
        // bubbles follow the uprush and reverse with it during backwash.
        float2 p = UV*8.77;
        p+=.043*float2(sin(5.1*p.y+.66*T),cos(6.2*p.x-.54*T));
        return (.29*Grain)*float2(dot(p,float2(.8,.6)),dot(p,float2(-.6,.8)));
        """, {"UV":lace_uv,"T":time,"Grain":grain}, OUTPUT.CMOT_FLOAT2)
    # At a low camera angle a horizontal projection smears foam across the
    # front of a breaker. Sample its actual displaced height on that face.
    surface_position = expression(asset,unreal.MaterialExpressionWorldPosition)
    face_uv = shader(asset, """
        float alongRidge=dot(Position.xy*.01,float2(.99863,-.052336));
        return Grain*float2(alongRidge*.37+.035*T,Position.z*.0041-.18*T);
        """,{"Position":surface_position,"T":time,"Grain":grain},OUTPUT.CMOT_FLOAT2)
    films_map = expression(asset, unreal.MaterialExpressionTextureObject, texture=foam_texture,
                           sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    foam_flow = expression(asset,unreal.MaterialExpressionTextureObject,texture=unreal.load_asset(FOAM_TEXTURE))
    pores = shader(asset, """
        // Resolve pores in the same material frame as the transported foam.
        // Subtract the broad bias to retain holes in a dense sheet.
        float2 uv=UV*1.41+float2(.17,.23);
        float2 dx=ddx(uv),dy=ddy(uv);
        float footprint=max(length(dx),length(dy));
        [branch] if (footprint>=.039 || (Scale<=2.4 && Shore.z<.05 && Wake<.015)) return .65;
        float foam=Texture2DSampleGrad(Map,MapSampler,uv,dx,dy).r;
        float neighbourhood=Texture2DSampleGrad(Map,MapSampler,uv,dx*6,dy*6).r;
        float resolved=1-smoothstep(.010,.039,footprint);
        return lerp(.65,smoothstep(.21,.66,foam+2.2*(foam-neighbourhood)),resolved);
        """,{"UV":froth_uv,"Map":foam_flow,"Scale":scale,"Shore":shore,"Wake":churn},OUTPUT.CMOT_FLOAT1)
    whale_wash = shader(asset, """
        struct Footprint {
            float2 Coverage(float4 mark, float2 p, float time, float pores) {
                float age=time-mark.z;
                if (mark.w<=0 || age<0 || age>=16) return 0;
                float2 delta=p-mark.xy;
                if (dot(delta,delta)>36*36) return 0;
                float radius=length(delta);
                float edge=radius-2.5*age+.47*(pores-.5);
                float patch=smoothstep(.18,.74,pores+.18*sin(dot(delta,float2(.34,-.28))));
                float collar=exp(-edge*edge/(.42+.16*age))*exp(-.30*age)*(.12+.88*patch);
                float boil=(1-smoothstep(.24,1.,radius/(2.3+.24*age)))*exp(-.18*age);
                float wet=mark.w*smoothstep(0,.16,age)*(1-smoothstep(12,16,age));
                float slick=(1-smoothstep(.35,1.,radius/(2.6+.4*age)))*smoothstep(.4,2.,age);
                return wet*float2(.80*collar+.69*boil*(.35+.65*patch),slick);
            }
        }; Footprint wake;
        return max(wake.Coverage(NearWhalePrint,P.xy*.01,T,Pores),wake.Coverage(FarWhalePrint,P.xy*.01,T,Pores));
        """, {**whale_prints,"P":world,"T":time,"Pores":pores}, OUTPUT.CMOT_FLOAT2)
    transport_map=expression(asset,unreal.MaterialExpressionTextureObject,texture=wave_volume(source,"SurfTransport"),
        sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    transport=shader(asset,"""
        if (Shore.z<=.001) return 0;
        // Periodic surface transport is sampled in the same travelling phase as the breaker.
        // A smooth world-space coordinate keeps the tracer continuous around headlands.
        float2 p=P.xy*.01;
        float along=dot(p,float2(.88,.47))/19.+.16*sin(.047*p.y-.034*p.x+.08*T);
        return Texture3DSampleLevel(Map,MapSampler,float3(Phase.z,along,Phase.w),0);
        """,{"P":world,"T":time,"Map":transport_map,"Phase":(shore,"Backwash"),"Shore":shore},OUTPUT.CMOT_FLOAT4)
    foam = shader(asset, """
        Relief=0;
        float gale = smoothstep(2.4,4.5,SeaScale);
        float face = -dot(Sea.yz,float2(-.052336,-.998630));
        float compression = Sea.x;
        // Take derivatives before any divergent branches. At full texture
        // intensity Density and bubbles add at most .17 to the front.
        float2 mainDx=ddx(LaceUV), mainDy=ddy(LaceUV);
        float2 fineDx=ddx(FrothUV), fineDy=ddy(FrothUV);
        float2 faceDx=ddx(FaceUV), faceDy=ddy(FaceUV);
        float2 strandDx=ddx(StrandUV), strandDy=ddy(StrandUV);
        float2 windDx=ddx(WindUV), windDy=ddy(WindUV);
        bool noResidue=gale==0 || (Detail.w<=.34 && Orbit.z==0.);
        bool noWake=Trail.r<=.12 && Trail.g<=.03 && Trail.b<=.10 && Trail.a<=0;
        [branch] if (noResidue && compression+.44*face<=.25-.25*gale && Sea.w<=0 && Shore.z<=0 &&
                      WhaleWash.x<=0 && noWake) return 0;
        float Density=Texture2DSampleGrad(Films,FilmsSampler,LaceUV,mainDx,mainDy).g;
        float3 Lace=Texture2DSampleGrad(Films,FilmsSampler,LaceUV*Grain,mainDx*Grain,mainDy*Grain).rgb;
        float3 Fine=Texture2DSampleGrad(Films,FilmsSampler,FrothUV,fineDx,fineDy).rgb;
        float3 Strands=Texture2DSampleGrad(Films,FilmsSampler,StrandUV,strandDx,strandDy).rgb;
        float3 Streak=Texture2DSampleGrad(Wind,WindSampler,WindUV,windDx,windDy).rgb;
        float faceMix=.83*smoothstep(.17,.65,abs(face));
        float3 bubbles=Fine;
        [branch] if (faceMix>0.) {
            float3 FaceFroth=Texture2DSampleGrad(Films,FilmsSampler,FaceUV,faceDx,faceDy).rgb;
            bubbles=lerp(Fine,FaceFroth,faceMix);
        }
        float surviving = smoothstep(.34,.74,Detail.w);
        float froth = smoothstep(.25,.72,Streak.r+.14*(bubbles.r-.5));
        float front = compression+.44*face+.22*(Density-.5)+.12*(bubbles.g-.5);
        float breaker = smoothstep(lerp(.43,.18,gale),lerp(.73,.58,gale),front);
        // A spilling lip fills into an opaque sheet. Its thinner edge reveals
        // individual holes, with a raft of connected filaments behind the lip.
        float raft = smoothstep(.14,.84,.76*Lace.r+.48*bubbles.r);
        float cover = smoothstep(.55,.90,breaker+.46*(Density-.5)+.22*(bubbles.g-.5));
        // The newly broken lip contains milky sheets with sharply bounded
        // holes. As the water drains, only the rims of the holes stay white.
        float airPocket=smoothstep(.39,.64,.55*Density+.45*bubbles.b);
        float dense = saturate(.05+.54*raft+.42*airPocket*(.3+.7*bubbles.b));
        float crestFilm=lerp(.62*raft,dense,cover)*smoothstep(.22,.69,Density+.22*(Strands.g-.5));
        float cap = breaker*lerp(.59*crestFilm,lerp(raft,dense,cover)*(.13+1.09*froth),gale);
        // Long breakers throw the lip. Bubbles in the short wind waves travel
        // on under it, leaving rafts in the trough after compression subsides.
        float back = smoothstep(-.23,.38,compression-.65*face+.25*(Density-.5));
        float afterwash = gale*surviving*(.08+.92*back*back)*froth*(.28+.72*max(bubbles.b,raft));
        float local = saturate(Sea.w);
        float localFoam = local*lerp(.83*raft,dense,smoothstep(.42,.95,local));
        float network=smoothstep(.19,.62,.56*Lace.r+.29*Strands.r+.25*Fine.r);
        float veins=smoothstep(.15,.64,.52*Lace.r+.26*Strands.r+.30*Fine.r+.16*(Fine.b-.5));
        // Keep derivatives above the branches. A zero shore weight removes
        // both the resolved breaker and the transported backwash exactly.
        float rims=0, spilling=0, beading=0, residueAir=0;
        [branch] if (Shore.z>0.) {
            // New air enters only where a portion of the crest overtakes its face.
            // The transported fraction survives the impact and thins on the outward stroke.
            float fine = smoothstep(.25,.75,.64*bubbles.b+.36*Strands.g);
            spilling = Transport.g * smoothstep(.12,.64,local);
            // The advected field retains bubbles after the crest has passed.
            // Let that sheet drain while fresh air is still tied to the lip.
            residueAir = Transport.r * (.24+.76*smoothstep(.04,.37,local));
            // A dense packet at the toe breaks into narrow filaments as it drains.
            float contact = Backwash.x*.92*smoothstep(.28,.65,Strands.g+.22*(Density-.5));
            // Entrained air collects between patches of clear water. Use the
            // transported, decimetre-sized films here; the fine bubbles alone
            // average to an opaque-looking stripe even at standing eye height.
            float parcel=.72*Strands.g+.28*Density+.035*(Strands.r-.5);
            float clumps=smoothstep(.46,.69,parcel);
            float drainage=smoothstep(.50,.70,parcel+.025*(Lace.r-.5));
            float surf = spilling*lerp(.20*raft,.34+.61*fine,clumps)
                       +residueAir*lerp(.31*network,.56*fine,drainage)
                       +contact*clumps*(.18+.54*fine);
            float roller=smoothstep(.19,.74,local)*(.36+.64*clumps);
            surf=max(surf,roller*(.21+.53*network+.22*bubbles.b));
            // A thin aerated toe follows the actual bed intersection, including individual
            // rock faces. As water recedes the wider foam fraction breaks into patches.
            float cm=max(0.,Depth.y*100.);
            float wetEdge=smoothstep(.06,.72,cm)*(1.-smoothstep(1.45,4.1,cm));
            float spillingToe=smoothstep(.12,1.45,-Shore.w);
            beading=smoothstep(.24,.71,.56*bubbles.r+.27*Strands.g+.17*Streak.r);
            float toe=0.;
            [branch] if (wetEdge*Shore.z>.001) {
                // Decimetre-scale patches of entrained air leave open windows along
                // the leading edge. The same patches travel back with the thin sheet.
                float2 bed=Pshore.xy*.01-Shore.xy;
                float parcel=.5+.24*sin(6.1*bed.x-2.5*bed.y+.84*sin(4.7*bed.y))
                               +.26*sin(6.5*bed.y+.9*sin(7.1*bed.x));
                float patches=smoothstep(.28,.72,parcel+.19*(Strands.g-.5));
                toe=wetEdge*(.52*spillingToe*saturate(Backwash.x+.40*local)+.10*residueAir)*beading*(.08+.92*patches);
            }
            // Clear windows open between the draining cells. The foam field
            // moves their borders back through the channels around the stone.
            rims=smoothstep(.18,.73,Pores+.23*(Strands.r-.5));
            localFoam = lerp(localFoam,max(surf,toe)*lerp(.38,1.10,rims),Shore.z);
        }
        // Outside a supplied wake each of the three smoothsteps and the
        // impact weight are zero. Do not shade the individual cells there.
        float wake=0, impact=0;
        [branch] if (!noWake) {
            // Most bubbles rise through the wake in patches. The broad turquoise
            // plume belongs to the water column; only fresh clusters whiten its surface.
            // Dense boils near the screws join the two transom lanes. In older
            // water only the stretched cell walls and isolated rafts survive.
            float packet=.40*Density+.37*Strands.g+.23*Fine.g;
            float gaps=smoothstep(.36,.64,packet+.24*(Lace.g-.5));
            float stern=smoothstep(.12,.98,Trail.r);
            float propeller=smoothstep(.10,.94,Trail.b);
            float stem=smoothstep(.03,.59,Trail.g);
            float supply=1.-(1.-.83*stern)*(1.-.96*propeller)*(1.-.87*stem);
            // Even at full thrust, water shows through between adjacent boils.
            // Let fresh foam bridge some rims without filling the entire lane.
            float filmsOpen=smoothstep(.34,.67,.47*Lace.g+.33*Strands.g+.20*Fine.b);
            float tornEdge=smoothstep(.41,.79,.36*supply+.64*packet+.26*(Fine.g-.5));
            float drainedWake=max(veins,network)*(.16+.84*gaps);
            float boil=lerp(.14+.53*veins,.56+.24*Fine.b+.19*veins,tornEdge);
            // Young boils join into a broken sheet. The coarser carried supply
            // controls its perimeter while the small-scale film tears from within.
            float young=smoothstep(.22,.91,supply+.66*(packet-.5));
            // A pocket of clear water opens within a boil before its thin rim
            // drains. Keep the subsurface plume intact below the opening.
            float pocket=.55*Strands.g+.28*Lace.g+.17*Fine.g;
            float opening=1.-smoothstep(.24,.43,pocket+.12*propeller);
            float collar=1.-smoothstep(.013,.072,abs(pocket+.12*propeller-.36));
            wake=supply*lerp(drainedWake,boil,young)
                       *lerp(.46+.54*max(filmsOpen,veins),.81+.22*Pores,young);
            wake=wake*(1.-.72*opening)+.19*collar*veins*supply;
            // A narrow tongue of air is trapped where the low bow fan meets
            // the surface. The thin rim outlives its centre as the hull passes.
            float bowRim=smoothstep(.05,.34,Trail.g)*(.06+.42*veins)*(.30+.70*gaps);
            wake=max(wake,bowRim+stem*(.15+.31*filmsOpen));
            // At re-entry the stem ventilates a dense sheet. As its air fraction
            // falls the wet holes join up and only irregular bubble rims remain.
            float wash=Trail.a;
            float patch=.50*Density+.32*bubbles.g+.18*Streak.r;
            float filled=smoothstep(.50,.79,wash+.52*(patch-.5));
            float strands=smoothstep(.23,.65,raft+.28*(patch-.5));
            impact=wash*lerp(strands*(.20+.80*Pores),.65+.30*bubbles.b,filled)
                         *lerp(.30+.70*gaps,1.,filled);
        }
        float coverage=max(max(localFoam,wake),(1-(1-cap)*(1-afterwash))*(1-.84*Shore.z));
        // Thick young foam covers the centres of cells. As the film thins,
        // drainage opens holes and breaks their outlines at a second scale.
        float torn=smoothstep(.24,.70,.57*bubbles.g+.43*Streak.r);
        float drained=(.12+1.18*Pores)*(.46+.54*torn);
        float films=lerp(1.,lerp(drained,.73+.43*bubbles.b,cover*froth),gale);
        // Old rafts increasingly consist of disconnected films in the trough.
        float residue=.14*gale*surviving*Pores*Pores*(.23+.77*raft);
        // In the wake of a spilling crest the air is concentrated in the
        // stretched borders of draining films. Leave their interiors open.
        float filmEdges=smoothstep(.16,.72,max(Lace.r,.58*bubbles.r));
        float filmClumps=smoothstep(.27,.64,Density+.24*(Streak.r-.5));
        float oldFoam=gale*Orbit.z*filmEdges*(.25+.75*filmClumps)*(.35+.65*torn);
        float windFoam=max(oldFoam*(1-Shore.z),coverage*films+(1-coverage)*residue*(1-Shore.z));
        float breaking=windFoam;
        float swashZone=Shore.z*(1-smoothstep(.15,.56,Depth.y));
        [branch] if (swashZone>0.) {
            // In the swash, a few centimetres of moving water can carry an open
            // lace of air over clear sand. The rising bore entrains new bubbles;
            // in backwash only its detached, draining filaments persist.
            float moving=smoothstep(.19,1.5,-Shore.w);
            float thin=smoothstep(.002,.023,Depth.y)*(1-smoothstep(.09,.24,Depth.y));
            float frontDistance=Front+.17*(Density-.5)+.074*(Strands.g-.5);
            // The fresh bore carries a narrow, aerated lip. Behind it the bubbles
            // stretch into open cells; most of the water ahead remains transparent.
            float lip=(1-smoothstep(.055,.29,abs(frontDistance-.29)))*moving;
            float apron=smoothstep(.18,.48,frontDistance)*(1-smoothstep(.49,1.18,frontDistance));
            float lace=smoothstep(.28,.74,.61*Lace.r+.23*bubbles.g+.16*Pores);
            float lipPatch=smoothstep(.27,.75,.54*Density+.46*Strands.g);
            float lipAir=lip*(.45+.55*lipPatch)*(.39+.61*lace);
            float receding=smoothstep(.16,1.12,Shore.w)*residueAir;
            float tailAir=(.63*moving*apron+(.26+.56*receding)*thin)*max(lace,network)
                         *(.22+.78*lipPatch)*(.31+.69*Pores);
            // Air laid down by the bore moves with the retreating water. Its
            // centre collapses first, leaving cell borders on the thin sheet.
            float carried=thin*saturate(.91*residueAir+.52*spilling);
            float retreat=smoothstep(.04,.84,Shore.w);
            float skeleton=max(veins*Pores,network*beading);
            float remnant=carried*lerp(.46*raft+.31*lace,.88*skeleton,retreat)
                           *(.32+.68*lipPatch);
            // The animated water plane and surveyed sand actually meet at
            // different points along the lip. Follow that contact on wet sand,
            // opening holes in the advancing fringe as it starts to drain.
            float fringe=(1.-smoothstep(.025,.092,Depth.y))*(.21+.79*moving);
            float fringeAir=fringe*max(network,beading*lipPatch)*(.38+.62*Pores);
            float edgeFoam=max(max(lipAir+tailAir,remnant),fringeAir)*smoothstep(.001,.016,Depth.y);
            // Preserve the overturning lip as it passes through ankle and knee
            // depth. Only the film running out over sand uses the thin-water mask.
            float support=max(thin,smoothstep(.052,.15,Depth.y));
            breaking=lerp(windFoam,max(edgeFoam,localFoam*support),swashZone);
        }
        [branch] if (Backwash.y*Shore.z>0.) {
            // In a surveyed rock pool the solver already knows exactly where the
            // water has compressed and carried air. Depth contours by themselves
            // must never paint a solid ribbon around a bare stone.
            float air=smoothstep(.018,.42,Backwash.x);
            float islands=smoothstep(.38,.78,.48*Density+.32*Strands.g+.20*bubbles.b+.20*air);
            float poreFilm=smoothstep(.25,.72,.50*Lace.r+.32*bubbles.b+.18*Pores);
            float film=air*(.012+.52*islands*poreFilm+.26*network*rims)*smoothstep(.003,.036,Depth.y);
            breaking=lerp(breaking,film,Backwash.y*Shore.z);
        }
        breaking=max(breaking,wake);
        // Young, sheared water consists of islands of opaque film separated
        // by deeper aerated water. Thin the film along empty cell interiors
        // without removing the volume of entrained bubbles below them.
        float porous=smoothstep(.15,.80,max(Trail.r,Trail.b)+.66*Trail.g);
        float hollow=(1.-smoothstep(.27,.58,Fine.g+.25*(Lace.g-.5)))*(1.-veins);
        float fraction=saturate(max(impact,max(WhaleWash.x*(.27+1.25*raft),breaking)))
                       *(1.-porous*(.54*hollow+.16*(1.-Pores)));
        // Foam thickness in metres. Only the normal is perturbed by this
        // sub-centimetre relief, leaving the buoyancy surface unchanged.
        Relief=fraction*(.0018+.0042*network+.0023*bubbles.b+.0014*Pores);
        return fraction;
        """, {"WhaleWash":whale_wash,"Sea":sea,"Orbit":orbit,"Detail":detail,"Trail":history,
              "Films":films_map,"Wind":foam_flow,"LaceUV":lace_uv,"FrothUV":froth_uv,"FaceUV":face_uv,
              "StrandUV":strand_uv,"WindUV":windrows,"Grain":grain,"Pores":pores,"SeaScale":scale,"Shore":shore,"Depth":depth,
              "Transport":transport,"Pshore":world,"Backwash":(shore,"Backwash"),"Front":(shore,"Front")},OUTPUT.CMOT_FLOAT1,600)
    relief_pin=unreal.CustomOutput()
    relief_pin.set_editor_property("output_name","Relief")
    relief_pin.set_editor_property("output_type",OUTPUT.CMOT_FLOAT1)
    foam.set_editor_property("additional_outputs",[relief_pin])
    relief = (foam,"Relief")
    # Crossfade two short advections so foam filaments ride the local
    # current, including recirculation, without a visible UV reset.
    stream = shader(asset, """
        [branch] if (C.w<=0) return 0;
        float2 phase=frac(T*1.55+float2(0,.5))-.5;
        float2 p=P.xy*.01;
        float2 a=p-.645*phase.x*C.yz, b=p-.645*phase.y*C.yz;
        float4 A=Texture2DSampleLevel(Film,FilmSampler,a*1.37,0);
        float4 B=Texture2DSampleLevel(Film,FilmSampler,b*1.37,0);
        float4 lace=lerp(A,B,abs(phase.x)*2);
        float air=saturate(C.w-1), speed=saturate(length(C.yz));
        float small=1-smoothstep(.008,.034,Pixel);
        float2 ripple=lerp(sin(64*a+sin(39*a.yx)),sin(64*b+sin(39*b.yx)),abs(phase.x)*2);
        return float3((.063*ripple+.16*(lace.gb-.5))*small*(speed+.65*air),
                      air*lerp(.36,smoothstep(.13,.79,lace.r+.28*lace.b),small));
        """, {"C":sand_flow,"P":world,"T":time,"Film":films_map,"Pixel":pixel},OUTPUT.CMOT_FLOAT3)
    foam = shader(asset,"return lerp(Surf,Stream.z,saturate(C.w));",
                  {"Surf":foam,"Stream":stream,"C":sand_flow},OUTPUT.CMOT_FLOAT1)
    wake_faces = shader(asset, """
        // The coherent gravity-wave faces leave less small-scale slope variance.
        return smoothstep(.0025,.035,dot(Fleet.yz,Fleet.yz))*smoothstep(.65,1.3,Grid.x);
        """, {"Fleet":fleet,"Grid":grid}, OUTPUT.CMOT_FLOAT1)
    normal = shader(asset, """
        float slick=max(WhaleWash.y,saturate(Trail.r*.7+Trail.g*.53+Trail.b*.4+Sea.w*.44+.65*Trail.a));
        // Shelter behind the breaking ridge leaves broader reflecting facets.
        // The exposed face still carries the full crossing capillary field.
        float exposure=-dot(Sea.yz,float2(-.052336,-.998630));
        float shelter=lerp(.42,1.,smoothstep(2.4,4.5,Scale))*smoothstep(.08,.67,-exposure);
        // Thick foam damps the capillary waves that reflect a sharp sky highlight.
        float film = Shore.z*(1-smoothstep(.08,.90,Depth.y));
        float grazing = 1-smoothstep(.045,.26,abs(View.z));
        float2 breakerRipple=(Transport.ba-.5)*float2(.072,.063)*Shore.z*smoothstep(.08,.58,Sea.w);
        float2 slopes=breakerRipple+Detail.xy*(1-.50*shelter)*(1-.56*max(slick,Foam))
            *(1-.38*film)*(1-.26*grazing)*(1-.44*WakeFaces)*(1+.36*Churn);
        // SurfTransport is zero outside the surveyed shelves. In open
        // water shear the short waves around the moving boundaries of boils.
        slopes+=(Transport.ba-.5)*(.094*Shore.z*Churn*(1-Foam));
        slopes+=float2(-Detail.y,Detail.x)*(.68*Churn*(1.-Foam));
        // Convert screen differences of the film into metres of relief per
        // metre of sea. Bound both the grazing footprint and the steepest rim.
        float2 dx=ddx(Position.xy)*.01,dy=ddy(Position.xy)*.01;
        float det=dx.x*dy.y-dx.y*dy.x;
        float2 grad=ddx(Relief)*float2(dy.y,-dy.x)+ddy(Relief)*float2(-dx.y,dx.x);
        grad*=sign(det)/max(1.e-9,abs(det));
        slopes+=grad*min(1.,.34/max(.001,length(grad)))*(1.-smoothstep(.007,.036,Pixel));
        [branch] if (Rain>0 && Pixel<.045) {
            // Short dispersing wave packets from independent impacts, in metres.
            // A ring fits inside its cell throughout its lifetime.
            float2 grid=P*3.2, tile=floor(grid);
            float seed=frac(dot(frac(tile*float2(.1031,.0973)),float2(19.19,41.73)));
            float clock=T*(1.35+.75*seed)+seed;
            float cycle=floor(clock);
            float2 center=.35+.30*frac(float2(seed*19.7+.618*cycle,seed*41.3+.382*cycle));
            float2 dp=frac(grid)-center;
            float r=length(dp), age=frac(clock), wave=r-.34*age;
            float envelope=exp(-wave*wave*950)*(1-age)*smoothstep(0,.12,age);
            slopes+=dp/max(.025,r)*cos(wave*82)*envelope*.23*Rain*(1-Foam)*(1-smoothstep(.004,.045,Pixel));
        }
        // A perturbed microfacet facing away from the eye is hidden behind
        // the wave. Ease it towards the visible face to avoid black streaks.
        float2 bedGrad=ddx(C.x)*float2(dy.y,-dy.x)+ddy(C.x)*float2(-dx.y,dx.x);
        bedGrad*=sign(det)/max(1.e-9,abs(det));
        bedGrad*=min(1.,.32/max(.001,length(bedGrad)));
        float2 localSlope=bedGrad+Stream.xy+.31*slopes;
        float3 n=normalize(float3(-lerp(Sea.yz+slopes,localSlope,saturate(C.w)),1));
        float facing=dot(n,View)*Side;
        float lift=.5*(sqrt(facing*facing+.0036)-facing);
        return normalize(n+Side*View*lift);
        """,{"Transport":transport,"WhaleWash":whale_wash,"Sea":sea,"Detail":detail,"Trail":history,"Foam":foam,"Churn":churn,"P":drift,"Rain":rainfall,
              "Pixel":pixel,"T":time,"Scale":scale,"Shore":shore,"Depth":depth,"View":view,"Side":side,
              "Position":world,"Relief":relief,"WakeFaces":wake_faces,"C":sand_flow,"Stream":stream},OUTPUT.CMOT_FLOAT3)
    opacity = shader(asset, "return lerp(.026+.052*smoothstep(.14,1.8,Depth.y),.96,Foam);",
                     {"Foam": foam, "Depth": depth}, OUTPUT.CMOT_FLOAT1)
    base = shader(asset, """
        // Single Layer Water multiplies this diffuse colour by coverage. Apply
        // the foam fraction once. Bubbles below it belong to the water volume.
        return lerp(float3(.003,.006,.010),FoamColor,saturate(Foam/Opacity));
        """, {"Foam":foam,"Opacity":opacity,"FoamColor":number(asset,FOAM_ALBEDO)},OUTPUT.CMOT_FLOAT3)
    rough = shader(asset, """
        // Slopes lost to minification become a wider specular lobe on the horizon.
        float distanceFilter=smoothstep(.045,1.8,Pixel);
        float grazing=1-smoothstep(.045,.23,abs(View.z));
        float film=Shore.z*(1-smoothstep(.05,.50,Depth.y));
        float trade=smoothstep(.35,.94,Scale)*(1.-smoothstep(1.2,2.4,Scale));
        float base=lerp(.117+.038*distanceFilter+.028*grazing+.034*trade,.131,film)+.048*Rain;
        // Accumulate in GGX alpha squared. Only the storm adjustment and
        // final foam blend operate in perceptual roughness.
        float width=base*base;
        float variance=width*width+.115*max(0,Detail.z)*(1-.68*film)*(1-.34*WakeFaces);
        float gale=smoothstep(2.4,4.5,Scale);
        [branch] if (gale>0.) {
            float shelter=smoothstep(.08,.67,dot(Sea.yz,float2(-.052336,-.998630)));
            float storm=sqrt(sqrt(variance));
            storm=lerp(storm,storm*(1-.30*shelter)+.016*(1-shelter),gale);
            float spread=storm*storm;
            variance=spread*spread;
        }
        // Broaden only facets whose normals change appreciably across one
        // pixel. The coherent part of a pier or hull reflection stays sharp
        // while sub-pixel crests stop behaving like individual mirrors.
        float2 facets=Sea.yz+.60*Detail.xy;
        float2 dx=ddx(facets),dy=ddy(facets);
        float microvariance=min(.0022,.24*max(dot(dx,dx),dot(dy,dy)));
        float ridge=smoothstep(.08,.47,length(Sea.yz));
        variance+=microvariance*lerp(.48,1.,ridge)*(1.-.52*film);
        // At swimmer height the footprint of a nearby reflection is much
        // wider than a single traced ray. Spread reflected hulls and sky
        // across the capillary facets, retaining the distant sun track.
        float nearWater=(1.-smoothstep(150.,1350.,EyeDistance))*(1.-.82*film);
        // Leave resolved wavelets glossy. At grazing incidence their
        // anisotropic pixel footprint still broadens the solar path.
        float rippleWidth=lerp(.152,.255,1.-smoothstep(.04,.58,abs(View.z)));
        rippleWidth*=lerp(.84,1.10,smoothstep(.002,.022,Detail.z));
        float rippleAlpha=rippleWidth*rippleWidth;
        variance+=nearWater*(rippleAlpha*rippleAlpha);
        // Overlapping capillary wakes spread the lobe before the bubbles reach
        // the surface. A continuous foam raft is wider and mostly diffuse.
        float churnAlpha=(.39*Churn)*(.39*Churn);
        float rough=sqrt(sqrt(variance+churnAlpha*churnAlpha));
        return lerp(rough,.76,smoothstep(.06,.90,Foam));
        """, {"Foam":foam,"Churn":churn,"Detail":detail,"Sea":sea,"Pixel":pixel,"Scale":scale,"Rain":rainfall,
              "Shore":shore,"Depth":depth,"View":view,"EyeDistance":eye_distance,"WakeFaces":wake_faces}, OUTPUT.CMOT_FLOAT1)
    assign(offset, PROP.MP_WORLD_POSITION_OFFSET)
    assign(normal, PROP.MP_NORMAL)
    assign(base, PROP.MP_BASE_COLOR)
    assign(rough, PROP.MP_ROUGHNESS)
    assign(opacity, PROP.MP_OPACITY)
    assign(shader(asset, """
        // Clear seawater reflects about 2% head-on. In the aerated wake,
        // only the uncovered fraction contributes a coherent surface reflection.
        float contact=1.-.72*Shore.z*(1.-smoothstep(.001,.039,Depth.y));
        return .255*contact*(1-.70*Churn)*(1-.92*smoothstep(.05,.91,Foam));
        """, {"Churn":churn,"Foam":foam,"Shore":shore,"Depth":depth}, OUTPUT.CMOT_FLOAT1), PROP.MP_SPECULAR)
    # Use the wave's refracted ray relative to calm water. The bounded offset
    # keeps a steep crest from dragging the unwarped shore across the screen.
    asset.set_editor_property("refraction_method", unreal.RefractionMode.RM_2D_OFFSET)
    refraction = shader(asset, """
        float eta = Side < 0 ? 1.333 : 1./1.333;
        float3 flat = refract(-View,float3(0,0,Side),eta);
        float3 bent = refract(-View,N*Side,eta);
        float2 offset = TransformWorldVectorToView(bent-flat).xy;
        float visible = smoothstep(.02,.18,Side*View.z)*(1-smoothstep(.04,.82,Foam));
        // A given lateral ray displacement subtends more pixels directly
        // below the observer. For deep water cap the screen-space lookup at
        // the existing horizon scale to avoid sampling past silhouettes.
        float thickness=1.-exp(-max(0.,Path.x)*.012);
        float2 shallow=offset*(max(0.,Path.x)/max(32.,EyeDistance))*.56;
        float2 deep=clamp(offset*.057,-.016,.016)*thickness;
        // Across a piling or hull silhouette adjacent rays stop at different
        // depths. Refracting the background over that edge paints water on wood.
        float edge=fwidth(Path.x)/max(8.,Path.x);
        float contact=smoothstep(0.,18.,Path.x)*(1.-smoothstep(.06,.42,edge));
        float2 uv=lerp(shallow,deep,smoothstep(28.,105.,Path.x));
        return clamp(uv,-.012,.012)*visible*contact;
        """, {"View":view,"N":normal,"Foam":foam,"Side":side,"Path":depth,
              "EyeDistance":eye_distance}, OUTPUT.CMOT_FLOAT2)
    assign(refraction, PROP.MP_REFRACTION)
    # Let the engine shadow the sunlit surface layer near the yacht. Keep the
    # deeper diffuse column so the sail shadow cannot extend to the seabed.
    # WakePose is valid even at rest and reverses about the hull centre.
    sun_share = shader(asset, """
        float2 d=P.xy*.01-(Pose.xy+4.7*Pose.zw);
        float nearBoat=1.-smoothstep(10.,28.,length(d));
        // A narrow sail blocks direct light at the surface. The refracted
        // light cone samples progressively more open sky with depth. Only
        // the top part of the column follows the sharp surface shadow.
        float depth=max(.001,Path.y);
        float k=.75+.96*(1.-saturate(SunDir.z));
        float x=k*depth;
        float shadowed=(1.-exp(-x))/x;
        return Side>0 ? nearBoat*(.115+.42*shadowed) : 0.;
        """, {"P":world,"Pose":wake_pose,"Side":side,"Path":depth,
               "SunDir":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection)},OUTPUT.CMOT_FLOAT1)
    scattering = (.000031, .000104, .000143)
    diffuse_albedo = tuple(.94*s/e for s,e in zip(scattering,WATER_EXTINCTION_CM))
    # Bubbles and suspended sediment shorten the visible path below gale crests.
    # Apply the same extinction to the separate diffuse and refraction paths.
    turbidity = shader(asset, """
        float gale=smoothstep(1.5,4.2,Scale);
        return (1+.8*gale+1.2*gale*smoothstep(-.3,.7,Sea.x));
        """,{"Scale":scale,"Sea":sea},OUTPUT.CMOT_FLOAT1)
    view_cos = shader(asset, "return saturate(dot(N,View)*Side);",
                      {"N":normal,"View":view,"Side":side}, OUTPUT.CMOT_FLOAT1)
    bubble_depth = shader(asset, """
        float air=saturate(.55*Trail.r+.61*Trail.g+.84*Trail.b+.72*Trail.a);
        air=lerp(air,saturate(C.w-1),saturate(C.w));
        [branch] if (air==0. && Shore.z==0.) return 0.;
        float pockets=lerp(.44,1.,smoothstep(.23,.77,Detail.w+.21*(Pores-.5)));
        float spent=Shore.z*saturate(.46*Transport.r+.65*Backwash.x+.54*Sea.w);
        // The suspended bubble plume is shallow. It scatters only the light
        // that crosses it, using the same optical depth on both sides.
        float refractedCos=sqrt(.4375+.5625*Cosine*Cosine);
        float path=max(0.,Depth.x);
        float jet=.0082*air*min(path,74./refractedCos);
        float mixed=.010*spent*min(path,38./refractedCos);
        return pockets*max(jet,mixed*(1.-saturate(C.w)));
        """, {"Trail":history,"Detail":detail,"Cosine":view_cos,"Depth":depth,"Sea":sea,"Shore":shore,
              "Backwash":(shore,"Backwash"),"Transport":transport,"Pores":pores,"C":sand_flow}, OUTPUT.CMOT_FLOAT1)
    window = shader(asset, """
        // At the critical angle for a water-to-air ray, the moving surface
        // reflects the water column. Allow a pixel of transition as it ripples.
        const float criticalCos = .661;
        float width = clamp(fwidth(Cosine),.012,.07);
        return Side > 0 ? 1. : smoothstep(criticalCos-width,criticalCos+width,Cosine);
        """, {"Cosine":view_cos,"Side":side}, OUTPUT.CMOT_FLOAT1)
    extinction = number(asset, WATER_EXTINCTION_CM)
    # A rough surface admits light from a distribution of facet angles.
    # Use the same Fresnel transmission for the bottom and the water column.
    transmission = shader(asset, """
        float skyCos=lerp(Cosine,max(Cosine,abs(ViewDir.z)),.42);
        float alpha=Roughness*Roughness;
        skyCos=sqrt(saturate(skyCos*skyCos+alpha*alpha));
        return .98*(1.-pow(1.-skyCos,5));
        """, {"Cosine":view_cos,"ViewDir":view,"Roughness":rough},OUTPUT.CMOT_FLOAT1)
    sediment = shader(asset, """
        // Turbulence suspends fine mineral grains on the sandy toe. Their
        // extinction is nearly neutral beside the red absorption of seawater.
        float stirred=.00003+.00026*saturate(Sea.w)+.00005*max(0.,Shore.w);
        float shelf=Shore.z*(1.-smoothstep(2.5,18.,Coast.x))*stirred*.60;
        // In the cut, the advancing bore lifts fines from the loose bed.
        // Apply their path length to the transmitted and scattered light.
        float suspension=.0035+.009*saturate(length(C.yz))+.014*saturate(C.w-1);
        return lerp(shelf,suspension,saturate(C.w))+.000065*max(Rain,.61*smoothstep(1.55,3.8,Scale));
        """,{"Coast":coast,"Shore":shore,"Sea":sea,"Rain":rainfall,"Scale":scale,"C":sand_flow},OUTPUT.CMOT_FLOAT1)
    behind = shader(asset, """
        if (Side > 0) return Transmission*exp(-BubbleDepth);
        return lerp(.025,1.,Window)*exp(-(Extinction*Turbidity+Sediment)*Depth.x-BubbleDepth);
        """, {"Side":side,"Window":window,"Extinction":extinction,"Turbidity":turbidity,"Depth":depth,
              "BubbleDepth":bubble_depth,"Sediment":sediment,"Transmission":transmission}, OUTPUT.CMOT_FLOAT3)
    ground_light = unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround
    fill = shader(asset, """
        float pathCm = Depth.x;
        float3 waterK=Extinction*Turbidity, totalK=waterK+Sediment;
        float transmission = Transmission*(1.-Opacity);
        float3 incident = Sun*saturate(SunDir.z) + Moon*saturate(MoonDir.z);
        float thinShelf=Shore.z*(1.-smoothstep(.8,5.5,Depth.y));
        // In-scattered light is attenuated on the way down and on the ray to
        // the observer. Refraction limits the in-water ray angle at grazing incidence.
        float refractedCos=sqrt(.4375+.5625*Cosine*Cosine);
        float lightCos=.74+.26*saturate(max(SunDir.z,MoonDir.z));
        float3 opticalK=totalK*(1+refractedCos/lightCos);
        float3 mineral=lerp(float3(.23,.24,.24),float3(.34,.31,.24),thinShelf);
        // Fine carbonate suspended above the reef redirects light normally
        // absorbed in the column. Fade continuously into pelagic water and
        // leave the underwater camera, deep sea and storm response intact.
        float shelf=step(0.,Side)*(1.-smoothstep(2.,13.,Depth.y))*(1.-smoothstep(1.35,3.6,Scale));
        float3 albedo=DiffuseAlbedo+shelf*float3(.014,.22,.15);
        float3 volume=((1.-SunShare)*albedo*waterK+mineral*Sediment)/opticalK*(1-exp(-opticalK*pathCm));
        // Mix the forward transmission with scattering in a shallow bubble
        // layer. The wake receives a fraction of daylight, as the clear sea does.
        float clear=exp(-BubbleDepth);
        float3 waterAndBubbles=volume*clear+float3(.116,.294,.307)*(1.-clear);
        float3 diffuseVolume=incident*(1./(4*3.14159265))*waterAndBubbles*transmission;
        // Light traversing a thin, aerated crest escapes on its shaded face.
        // A compressed ridge has a shorter light path across it than down
        // through a trough. Use its gravity-wave slope, not the sparkle normal.
        float3 facet=normalize(float3(-Sea.yz,1));
        float facing=dot(facet,SunDir);
        float lip=smoothstep(.055,.43,Sea.x)*smoothstep(.035,.41,length(Sea.yz));
        float forward=saturate(dot(-ViewDir,SunDir));
        float through=(.14+.86*forward*forward*forward)*(.58+.42*saturate(SunDir.z-facing+.18));
        float crestAir=(.49+.51*smoothstep(1.6,4.5,Scale))*lip+.48*Sea.w*Shore.z;
        float lit=smoothstep(-.02,.16,SunDir.z)*step(0.,Side)*(1.-.72*SunShare);
        // Short paths keep blue-green light. The diffuse source is the
        // attenuated sky sun, so a squall and night both extinguish the rim.
        float3 rim=float3(.0008,.0092,.0096)*crestAir*through*lit;
        diffuseVolume+=Sun*rim*transmission;
        float3 reflectedWater = (.6 + .4*Cosine) * incident * float3(.00007,.00043,.00055) * (1-Window);
        return diffuseVolume + reflectedWater;
        """, {"Sun": expression(asset, ground_light), "Moon": expression(asset, ground_light, light_index=1),
              "SunDir": expression(asset, unreal.MaterialExpressionSkyAtmosphereLightDirection),
              "MoonDir": expression(asset, unreal.MaterialExpressionSkyAtmosphereLightDirection, light_index=1),
              "DiffuseAlbedo": number(asset, diffuse_albedo), "SunShare":sun_share, "Extinction": extinction,"Turbidity":turbidity,"Sediment":sediment,
              "Depth": depth, "Opacity": opacity, "Shore": shore, "Cosine":view_cos, "Window":window,"Transmission":transmission,
              "ViewDir": view, "Sea":sea,"Scale":scale,"Side":side,"BubbleDepth":bubble_depth}, OUTPUT.CMOT_FLOAT3)
    output = expression(asset, unreal.MaterialExpressionSingleLayerWaterMaterialOutput, -95, 1190)
    # Single Layer Water integrates the view path only. Account for attenuation
    # down from the surface as in the diffuse integral, and conserve extinction.
    direct = shader(asset, """
        [branch] if (Side<=0.) return 0.;
        [branch] if (SunShare==0.) return Base*Turbidity;
        float3 k=Extinction*Turbidity+Sediment;
        float ratio=1.+sqrt(.4375+.5625*Cosine*Cosine)/(.74+.26*saturate(SunDir.z));
        float3 path=max(.001,k*Depth.x);
        float3 gain=(1.-exp(-ratio*path))/(ratio*(1.-exp(-path)));
        float shelf=(1.-smoothstep(2.,13.,Depth.y))*(1.-smoothstep(1.35,3.6,Scale));
        float3 albedo=DiffuseAlbedo+shelf*float3(.014,.22,.15);
        return (Base+gain*SunShare*albedo*Extinction)*Turbidity;
        """, {"Base":number(asset,tuple(.06*s for s in scattering)), "DiffuseAlbedo":number(asset,diffuse_albedo),
              "Extinction":extinction,"Turbidity":turbidity,"Sediment":sediment,"SunShare":sun_share,
              "Cosine":view_cos,"SunDir":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection),
              "Depth":depth,"Scale":scale,"Side":side},OUTPUT.CMOT_FLOAT3)
    absorption = shader(asset,"return Side>0 ? Extinction*Turbidity+Sediment-Direct : 0.;",
                        {"Extinction":extinction,"Turbidity":turbidity,"Sediment":sediment,
                         "Direct":direct,"Side":side},OUTPUT.CMOT_FLOAT3)
    # UE compiles each SLW output as a separate function. Resolve the optics
    # alongside emissive so the surface graph (including foam derivatives) is
    # evaluated just once. Hit shaders can override TwoSidedSign after material
    # evaluation, so keep their independent, original expressions.
    optics_header = ["/Project/CoralWaterOptics.ush"]
    surface = shader(asset, """
        #if PIXELSHADER && !RAYHITGROUPSHADER
            CoralScattering = Scattering;
            CoralAbsorption = Absorption;
            CoralTransmission = Transmission;
        #endif
        return Radiance;
        """, {"Radiance":fill, "Scattering":direct, "Absorption":absorption,
              "Transmission":behind}, OUTPUT.CMOT_FLOAT3)
    surface.set_editor_property("include_file_paths", optics_header)
    for pin, name, value in (("ScatteringCoefficients", "CoralScattering", direct),
                             ("AbsorptionCoefficients", "CoralAbsorption", absorption),
                             ("ColorScaleBehindWater", "CoralTransmission", behind)):
        read = shader(asset, f"""
            #if PIXELSHADER && !RAYHITGROUPSHADER
                return {name};
            #else
                return Independent;
            #endif
            """, {"Independent":value}, OUTPUT.CMOT_FLOAT3)
        read.set_editor_property("include_file_paths", optics_header)
        link(read, output, pin)
    link(number(asset,.25), output, "PhaseG")
    # The single-layer model compiles only once all four optical inputs exist.
    asset.set_editor_property("shading_model", MAT.MSM_SINGLE_LAYER_WATER)
    assign(surface, PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def transparent_effect(name, alpha_code, luminosity, blend=unreal.BlendMode.BLEND_TRANSLUCENT):
    asset = material(name, MAT.MSM_UNLIT, blend, two_sided=True)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    color = expression(asset, unreal.MaterialExpressionVertexColor)
    fade = parameter(asset, "Flash", 1) if name == "M_Lightning" else number(asset, 1.)
    eye = expression(asset, unreal.MaterialExpressionEyeAdaptation)
    inputs = {"UV": uv, "Strength": (color, "A"), "Flash": fade, "Eye": eye}
    if name == "M_SquallRain":
        # Each drop keeps one seed and a fall rate in the static vertex buffer.
        # Reconstruct its camera-relative streak without streaming a mesh per frame.
        rain_vectors = {key:expression(asset,unreal.MaterialExpressionVectorParameter,parameter_name="Rain"+key)
                        for key in ("Eye","Travel","Drift","Right","Roof","RoofSize")}
        rest = expression(asset,unreal.MaterialExpressionWorldPosition,
                          world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
        flight = expression(asset,unreal.MaterialExpressionTextureCoordinate,coordinate_index=1)
        streak = shader(asset,"""
            float3 Seed=P-Eye;
            float r=Flight.y, rate=Flight.x;
            float3 span=float3(2*r,2*r,1.44*r), center=float3(0,0,.25*r);
            float3 local=(frac((Seed+Travel*rate-Eye-center)/span+.5)-.5)*span+center;
            float distanceCm=length(local);
            // The fast near drops cross more of the exposure in a gale.
            float squall=Rain*smoothstep(520.,1080.,length(Drift.xy));
            float shutter=min(.016+.024*Rain+.016*squall,(.065+.034*squall)*distanceCm/(length(Drift)*rate+.001));
            float3 corner=Right*((2*UV.x-1)*r*(.00060+.00017*squall)*rate) - Drift*(1-UV.y)*shutter*rate;
            float visibility=Rain*smoothstep(40,210,distanceCm)*(1-smoothstep(.58*r,r,distanceCm));
            if (all(abs(Eye+local-Roof)<RoofSize)) visibility=0;
            return float4(local+corner-Seed,visibility);
            """,{**rain_vectors,"P":rest,"Flight":flight,"UV":uv,"Rain":(rain_vectors["Right"],"A")},
                       OUTPUT.CMOT_FLOAT4)
        assign(shader(asset,"return Streak.xyz;",{"Streak":streak},OUTPUT.CMOT_FLOAT3), PROP.MP_WORLD_POSITION_OFFSET)
        inputs["Strength"]=interpolate_water(asset,shader(asset,"return Streak.w;",{"Streak":streak},OUTPUT.CMOT_FLOAT1))
        inputs["Contact"] = expression(asset,unreal.MaterialExpressionDepthFade,fade_distance_default=32.)
        illuminance = unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround
        inputs["Sun"] = expression(asset, illuminance)
        inputs["Moon"] = expression(asset, illuminance, light_index=1)
        inputs["SunDir"] = expression(asset, unreal.MaterialExpressionSkyAtmosphereLightDirection)
        inputs["ToCamera"] = expression(asset, unreal.MaterialExpressionCameraVectorWS)
    assign(shader(asset, alpha_code, inputs, OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    assign(shader(asset, luminosity, inputs, OUTPUT.CMOT_FLOAT3, 250), PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def breaker_lip(name, source):
    asset = material(name, MAT.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True)
    asset.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    uv = expression(asset,unreal.MaterialExpressionTextureCoordinate)
    paint = expression(asset,unreal.MaterialExpressionVertexColor)
    flow = shader(asset, """
        float2 q=float2(UV.x*1.42+Seed*8, UV.y*.18-.37*Age);
        return q+.058*float2(sin(q.y*17+q.x*4),cos(q.x*8+Age*3));
        """,{"UV":uv,"Seed":(paint,"G"),"Age":(paint,"B")},OUTPUT.CMOT_FLOAT2)
    film = sample_texture(asset,import_texture(source,"T_BreakerFoam","linear"),flow,linear=True)
    aeration = shader(asset, """
        float tip=smoothstep(.58,.98,UV.y);
        float impact=smoothstep(.32,.76,Age);
        return tip*(.15+.85*impact)*Air*smoothstep(.15,.84,.62*Film.g+.54*Film.r);
        """,{"UV":uv,"Age":(paint,"B"),"Air":(paint,"R"),"Film":film},OUTPUT.CMOT_FLOAT1)
    assign(shader(asset,"return lerp(float3(.014,.13,.14),float3(.77,.85,.84),Air);",
                  {"Air":aeration},OUTPUT.CMOT_FLOAT3), PROP.MP_BASE_COLOR)
    assign(shader(asset,"return .085+.39*Air;",{"Air":aeration},OUTPUT.CMOT_FLOAT1), PROP.MP_ROUGHNESS)
    assign(shader(asset,"return Weight*(.085+.68*Air+.34*pow(1-abs(dot(N,V)),3))*Edge;",
                  {"Weight":(paint,"A"),"Air":aeration,
                   "N":expression(asset,unreal.MaterialExpressionPixelNormalWS),"V":expression(asset,unreal.MaterialExpressionCameraVectorWS),
                   "Edge":expression(asset,unreal.MaterialExpressionDepthFade,fade_distance_default=3.)},OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    asset.set_editor_property("refraction_method", unreal.RefractionMode.RM_2D_OFFSET)
    assign(shader(asset,"return TransformWorldVectorToView(N).xy*(.013*Weight*(1-Air));",
        {"Weight":(paint,"A"),"Air":aeration,"N":expression(asset,unreal.MaterialExpressionPixelNormalWS)},OUTPUT.CMOT_FLOAT2),PROP.MP_REFRACTION)
    return save(asset)


def flight_banner(name, source):
    # The print covers both faces. Keep the small sign resident even between passes.
    asset=material(name,MAT.MSM_UNLIT,two_sided=True)
    texture=import_texture(source,"T_FlightBanner","color")
    texture.set_editor_property("never_stream",True)
    texture.set_editor_property("mip_gen_settings",unreal.TextureMipGenSettings.TMGS_SHARPEN2)
    texture.set_editor_property("lod_group",unreal.TextureGroup.TEXTUREGROUP_WORLD)
    texture.set_editor_property("filter",unreal.TextureFilter.TF_DEFAULT)
    texture.set_editor_property("compression_settings",unreal.TextureCompressionSettings.TC_BC7)
    texture.set_editor_property("address_x",unreal.TextureAddress.TA_CLAMP)
    texture.set_editor_property("address_y",unreal.TextureAddress.TA_CLAMP)
    ASSETS.save_loaded_asset(texture)
    uv=expression(asset,unreal.MaterialExpressionTextureCoordinate)
    face=expression(asset,unreal.MaterialExpressionTwoSidedSign)
    both=shader(asset,"return float2(Face>0?UV.x:1-UV.x,UV.y);",{"Face":face,"UV":uv},OUTPUT.CMOT_FLOAT2)
    ink=sample_texture(asset,texture,both)
    ink.set_editor_property("automatic_view_mip_bias",False)
    # Diffuse transmission through thin fabric follows daylight on either side.
    light=expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround)
    colour=shader(asset,"return Ink.rgb*lerp(.055,1.15,smoothstep(0.,15000.,Sun.g));",
                  {"Ink":ink,"Sun":light},OUTPUT.CMOT_FLOAT3)
    exposure=expression(asset,unreal.MaterialExpressionEyeAdaptationInverse)
    link(colour,exposure,"")
    assign(exposure,PROP.MP_EMISSIVE_COLOR,"EyeAdaptationInverse")
    return save(asset)


def display_smoke(name):
    asset=material(name,MAT.MSM_DEFAULT_LIT,unreal.BlendMode.BLEND_TRANSLUCENT,two_sided=True)
    uv=expression(asset,unreal.MaterialExpressionTextureCoordinate)
    paint=expression(asset,unreal.MaterialExpressionVertexColor)
    assign(number(asset,(.83,.86,.87)),PROP.MP_BASE_COLOR)
    assign(number(asset,.96),PROP.MP_ROUGHNESS)
    assign(shader(asset,"""
        float cloud=.67+.19*sin(24*UV.x+6*UV.y)+.14*cos(55*UV.x-11*UV.y);
        return Density*cloud*(1-smoothstep(.06,.97,abs(UV.y*2.-1.)));
        """,{"UV":uv,"Density":(paint,"A")},OUTPUT.CMOT_FLOAT1),PROP.MP_OPACITY)
    return save(asset)


def crab_material(kind, source):
    asset=material(f"M_Crab{kind}")
    asset.set_editor_property("dithered_lod_transition", True)
    coat=expression(asset,unreal.MaterialExpressionTextureSample,
                    texture=import_texture(source,f"T_Crab{kind}Color","color"))
    paint=expression(asset,unreal.MaterialExpressionVertexColor)
    # Wet carapace values in daylight. The source photo contains baked highlights.
    color=shader(asset,"float3 shell=lerp(dot(Coat,float3(.21,.72,.07)).xxx,Coat,.76); return lerp(Flat,.60*shell,saturate(Mask));",
                 {"Coat":coat,"Flat":paint,"Mask":(paint,"A")},OUTPUT.CMOT_FLOAT3)
    assign(color,PROP.MP_BASE_COLOR)
    if kind=="Blue":
        normal=import_texture(source,"T_CrabBlueNormal","normal")
        normal.set_editor_property("flip_green_channel",True)
        ASSETS.save_loaded_asset(normal)
        assign(expression(asset,unreal.MaterialExpressionTextureSample,texture=normal,
                          sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL),PROP.MP_NORMAL)
    assign(number(asset,.49 if kind=="Red" else .38),PROP.MP_ROUGHNESS)
    rest=expression(asset,unreal.MaterialExpressionPreSkinnedPosition)
    def motion(index):
        return expression(asset,unreal.MaterialExpressionPerInstanceCustomData,data_index=index)
    phase=previous_frame(asset,motion(0),motion(2))
    moving=previous_frame(asset,motion(1),motion(3))
    # Foot positions on the two 100 cm source meshes differ. Separate the leg
    # pairs at the gaps between their tips and leave the pincers on the thorax.
    gaps = (9.,-10.,-24.) if kind=="Red" else (-3.,-22.,-38.)
    gait=shader(asset,"""
        float span=abs(P.y);
        float3 joints=1.-smoothstep(Gaps-1.7,Gaps+1.7,P.xxx);
        float pair=dot(joints,float3(1.,1.,1.));
        float leg=smoothstep(20.,39.,span)*(1.-smoothstep(Front,Front+6.,P.x));
        float distal=leg*(1.-smoothstep(3.,23.,P.z));
        float cycle=frac(Phase/6.2831853+.5*step(0.,P.y)+.46*pair);
        // Stance counters exactly half a 36 cm stride. Cubic recovery joins
        // both ends with matching velocity and zero vertical velocity at contact.
        float swing=saturate(2.*cycle-1.);
        float sweep=9.-36.*cycle+36.*smoothstep(0.,1.,swing);
        float lift=4.*swing*(1.-swing);
        float ride=.42*(1.-cos(2.*Phase))+.012*P.y*sin(Phase);
        float3 offset=float3(0.,sweep*(.15*leg+.85*distal),
            ride*(1.-distal)+(1.8*leg+3.1*distal)*lift*lift);
        return TransformLocalVectorToWorld(Parameters,offset*Moving);
        """,{"P":rest,"Phase":phase,"Moving":moving,"Gaps":number(asset,gaps),
              "Front":number(asset,19. if kind=="Red" else 10.)},OUTPUT.CMOT_FLOAT3)
    assign(gait,PROP.MP_WORLD_POSITION_OFFSET)
    EDIT.set_material_usage(asset,unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    return save(asset)


def aircraft_paint(name):
    asset=material(name)
    assign(expression(asset,unreal.MaterialExpressionVertexColor),PROP.MP_BASE_COLOR)
    assign(number(asset,.39),PROP.MP_ROUGHNESS)
    return save(asset)


def hand_texture(asset):
    skin = unreal.load_asset("/Game/Coastal/Textures/T_SkipperDermis")
    return expression(asset, unreal.MaterialExpressionTextureSample, texture=skin,
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)


HAND_ALBEDO = """
    float skin=smoothstep(.71,.86,Layer);
    float2 p=UV*float2(450.,240.);
    float weave=.5+.3*sin(p.x+p.y)*cos(p.y)+.16*cos(1.91*p.y-2.41*p.x);
    float filter=1.-smoothstep(.8,3.4,length(fwidth(p)));
    float3 fabric=Tint*(1.+(weave-.5)*.15*filter);
    float3 skinTone=Albedo*Tint;
    return lerp(fabric,skinTone,skin);
"""


def hand_colour(asset, paint, uv, detail):
    albedo=expression(asset,unreal.MaterialExpressionTextureSample,
                      texture=unreal.load_asset("/Game/Coastal/Textures/T_SkipperSkin"),
                      sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    return shader(asset,HAND_ALBEDO,{"Tint":paint,"Layer":(paint,"A"),"UV":uv,
                  "Albedo":albedo},OUTPUT.CMOT_FLOAT3)


def climbing_hands(name):
    asset=material(name)
    paint=expression(asset,unreal.MaterialExpressionVertexColor)
    uv=expression(asset,unreal.MaterialExpressionTextureCoordinate)
    detail=hand_texture(asset)
    # The world pass needs linear reflectance. The phone capture handles
    # its display-space palette in its own lighting calculation.
    colour=hand_colour(asset, paint, uv, detail)
    assign(shader(asset,"return pow(saturate(Pigment),2.15);",
                  {"Pigment":colour},OUTPUT.CMOT_FLOAT3),PROP.MP_BASE_COLOR)
    assign(shader(asset,"""
        float skin=smoothstep(.71,.86,Layer);
        float nail=smoothstep(.941,.96,Layer);
        return lerp(.76,lerp(clamp(.22+D.b*.75,.45,.82),.39,nail),skin);
        """,{"Layer":(paint,"A"),"D":detail},OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    assign(shader(asset,"""
        float strength=smoothstep(.71,.86,Layer)*(1.-.91*smoothstep(.941,.96,Layer));
        return normalize(float3((D.rg-.5)*1.95*strength,1.));
        """,{"Layer":(paint,"A"),"D":detail},OUTPUT.CMOT_FLOAT3),PROP.MP_NORMAL)
    assign(number(asset,.31),PROP.MP_SPECULAR)
    return save(asset)


def coastal_pane():
    """Clear architectural glass. Thin Translucent supplies Fresnel at both interfaces."""
    import world_surfaces as scans
    asset = material("M_CoastalPane", MAT.MSM_THIN_TRANSLUCENT, unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True)
    asset.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    source = "SurfaceImperfections003"
    # Use rest coordinates so deposits follow the hinges when either glass door opens.
    uv = scans.coordinates(asset, source, scans.record(source)["tile_cm"], False, None)
    deposits = scans.sample(asset, source, "surface", uv)
    inputs = {"Salt": (deposits, "R"), "Film": weathering(asset)}
    assign(shader(asset, """
        float residue=saturate(Salt*1.35+.17*Film.y);
        return lerp(.060+.18*residue,.042+.12*Film.y,Film.z);
        """, inputs, OUTPUT.CMOT_FLOAT1), PROP.MP_ROUGHNESS)
    # Opacity covers only dirt over the clear substrate. The glass itself has full coverage.
    assign(shader(asset, "return (.007+.070*Salt+.022*Film.y)*(1.-.7*Film.z);",
                  inputs, OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    assign(number(asset, (.23,.24,.22)), PROP.MP_BASE_COLOR)
    assign(number(asset, .50), PROP.MP_SPECULAR)
    output = expression(asset, unreal.MaterialExpressionThinTranslucentMaterialOutput, x=250)
    link(number(asset, (.956,.983,.975)), output, "")
    return save(asset)


def scattering_medium(name, tint):
    """Lit particles receive the direct-light shadow at their world position."""
    asset = material(name, MAT.MSM_DEFAULT_LIT, unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True)
    asset.set_editor_property("translucency_lighting_mode",unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)
    asset.set_editor_property("tangent_space_normal",False)
    # A spherical scatterer has the same cross-section from every direction.
    # Orient its diffuse response to the incident beam, never to the billboard.
    sun = expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection)
    assign(sun,PROP.MP_NORMAL)
    assign(number(asset,tint),PROP.MP_BASE_COLOR)
    assign(number(asset,1.),PROP.MP_ROUGHNESS)
    assign(number(asset,0.),PROP.MP_SPECULAR)
    return asset


def airborne():
    asset = scattering_medium("M_CoastalAir",(.88,.80,.61))
    paint = expression(asset,unreal.MaterialExpressionVertexColor)
    assign(shader(asset,"""
        float2 p=UV*2.-1.;
        float r2=dot(p,p);
        float disk=exp(-5.8*r2)*(1.-smoothstep(.60,1.,r2));
        float forward=saturate(dot(-View,Sun));
        float phase=.23+.73*pow(forward,5.);
        return disk*phase*Fade*Soft;
        """, {"UV":expression(asset,unreal.MaterialExpressionTextureCoordinate),
              "Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection),
              "View":expression(asset,unreal.MaterialExpressionCameraVectorWS),
              "Fade":(paint,"A"), "Soft":expression(asset,unreal.MaterialExpressionDepthFade,fade_distance_default=6.)},
        OUTPUT.CMOT_FLOAT1),PROP.MP_OPACITY)
    return save(asset)


def storm_spindrift(source):
    asset = scattering_medium("M_StormSpindrift",(.46,.52,.55))
    uv = expression(asset,unreal.MaterialExpressionTextureCoordinate)
    color = expression(asset,unreal.MaterialExpressionVertexColor)
    atlas_uv = shader(asset, """
        float variant=min(3,floor(Seed*4));
        float2 p=UV;
        if (frac(Seed*13.7)>.5) p.x=1-p.x;
        // Shear the fan as lighter drops are swept away from its foot.
        p.x+=.09*(Age-.35)*(1-p.y);
        return .5*(clamp(p,.002,.998)+float2(fmod(variant,2),floor(variant*.5)));
        """,{"UV":uv,"Seed":(color,"G"),"Age":(color,"B")},OUTPUT.CMOT_FLOAT2)
    plume = sample_texture(asset,import_texture(source,"T_BreakerSpray","linear"),atlas_uv,linear=True)
    films = expression(asset,unreal.MaterialExpressionTextureObject,
                       texture=import_texture(source,"T_BreakerFoam","linear"),
                       sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    depth = expression(asset,unreal.MaterialExpressionDepthFade,fade_distance_default=28.)
    eye_depth = expression(asset,unreal.MaterialExpressionPixelDepth)
    opacity = shader(asset, """
        float forward=pow(saturate(dot(-View,Sun)),6.);
        float2 dx=ddx(UV),dy=ddy(UV);
        // White tags are short ballistic drops in the same mesh. Shade each
        // as a soft bead with a narrow sunlit core along its stretch axis.
        if (Sheet>.985) {
            float2 p=UV*2.-1.;
            float r2=dot(p,p);
            float bead=1.-smoothstep(.10,.99,r2);
            float thread=1.-smoothstep(.01,.25,r2+1.5*p.x*p.x);
            return saturate(Contact*Strength*(.78*bead+.44*thread)*(.94+.31*forward));
        }
        // FSpraySheet distributes small spray clusters along a curved sheet.
        // A radial envelope must reach zero on all four bounds, even where
        // several neighbouring trajectories cross in a tight turn.
        [branch] if (Sheet>.95) {
            float2 jitter=frac(Seed*float2(5.41,7.23));
            float2 uv=UV*float2(.3125,.48)+float2(.13*UV.y,.16*Age)+jitter;
            float3 cells=Texture2DSampleGrad(Films,FilmsSampler,uv,
                dx*float2(.3125,.48),dy*float2(.3125,.48)).rgb;
            float2 streak=UV*float2(1.25,.36)+float2(.12*cells.b,-.27*Age)+jitter.yx;
            float3 threads=Texture2DSampleGrad(Films,FilmsSampler,streak,
                dx*float2(1.25,.36),dy*float2(1.25,.36)).rgb;
            float2 radius=2.*UV-1.;
            float taper=1.-smoothstep(.015,.98,dot(radius,radius));
            float pores=.42*cells.g+.35*threads.b+.23*cells.r;
            float holes=smoothstep(.12,.58,pores-.22*Age-.16*UV.y);
            float froth=lerp(.19+.69*holes,.16+.62*threads.r,Age);
            return saturate(Strength*taper*froth*(.86+.44*forward)*saturate(2.4*Contact));
        }
        float mist=(.18*Plume.g+.21*Plume.b)*(1.+.89*forward);
        float sheet=(.68*Plume.r+.46*Plume.b)*(1.+.35*forward);
        // Taper each moving fan independently of the atlas gutter. At
        // grazing angles the outer jets break up before reaching the edge.
        float2 fan=UV*2.-1.;
        fan.x+=.12*(Plume.g-.5)*(1.-fan.y);
        float falloff=1.-smoothstep(.20,.97,dot(fan,fan)+.15*(.5-Plume.b));
        float detached=1-smoothstep(.53,.91,UV.y)*smoothstep(.12,.52,Age);
        float carried=(1-smoothstep(.002,.048,Sheet))*smoothstep(.07,.36,Age);
        // As the cloud expands the same mass of water covers a larger area.
        // Near the eye the line of sight crosses only a fraction of its depth.
        float airborne=.37*Veil/(1+1.85*Age)*smoothstep(45,320,EyeDepth);
        float erosion=lerp(1.,.22+1.26*Plume.b,smoothstep(.08,.80,Age)*Sheet);
        return Contact*Strength*lerp(falloff*detached*erosion*lerp(mist,sheet,Sheet),airborne,carried);
        """,{"Films":films,"Plume":plume,"Veil":(plume,"A"),"Strength":(color,"A"),"Sheet":(color,"R"),"Contact":depth,
              "Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection),
              "View":expression(asset,unreal.MaterialExpressionCameraVectorWS),
              "UV":uv,"Seed":(color,"G"),"Age":(color,"B"),"EyeDepth":eye_depth},OUTPUT.CMOT_FLOAT1)
    assign(opacity,PROP.MP_OPACITY)
    return save(asset)


def distant_sky(source):
    asset = material("M_TradeWindSky", MAT.MSM_UNLIT, two_sided=True)
    asset.set_editor_property("is_sky", True)
    direction = expression(asset, unreal.MaterialExpressionCameraVectorWS)
    atmosphere = expression(asset, unreal.MaterialExpressionSkyAtmosphereViewLuminance)
    time = expression(asset, unreal.MaterialExpressionTime)
    weights = expression(asset, unreal.MaterialExpressionVectorParameter, parameter_name="TimeOfDayWeights",
                         default_value=unreal.LinearColor(0, 1, 0, 0))
    # View luminance contains scattered light only. The engine disk samples
    # atmospheric transmittance and is excluded from reflection captures.
    inputs = {"EyeVector": direction, "Air": atmosphere, "Weights": weights, "T": time,
              "TwilightBank":(weights,"A"), "Disc":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDiskLuminance)}
    gain = import_texture(source/"skies","T_DaylightGain","linear")
    inputs["DayGain"] = expression(asset,unreal.MaterialExpressionTextureObject,texture=gain,
                                   sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    for role, name in (("Day", "kloofendal_48d_partly_cloudy_puresky"),
                       ("Evening", "qwantani_sunset_puresky"), ("Storm", "wasteland_clouds_puresky")):
        image = import_texture(source / "skies", name, "color")
        if image.get_editor_property("max_texture_size") != 8192:
            image.set_editor_property("max_texture_size",8192)
            ASSETS.save_loaded_asset(image)
        inputs[role] = expression(asset, unreal.MaterialExpressionTextureObject, texture=image)
    for flight in ("Jet", "Crossing"):
        inputs[flight] = expression(asset, unreal.MaterialExpressionVectorParameter,
                                    parameter_name=flight+"Track", default_value=unreal.LinearColor(0,0,0,0))
        inputs[flight+"Age"] = (inputs[flight],"A")
        inputs[flight+"Route"] = expression(asset, unreal.MaterialExpressionVectorParameter,
                                            parameter_name=flight+"Route", default_value=unreal.LinearColor(0,0,0,0))
    inputs["Eye"] = expression(asset,unreal.MaterialExpressionCameraPositionWS)
    sky = shader(asset, """
        float total = dot(Weights,float3(1,1,1));
        [branch] if (total<=0.) return Air;
        float3 gaze = normalize(-EyeVector);
        float u = atan2(gaze.y,gaze.x) * .15915494 + T*.000011;
        float latitude = asin(clamp(gaze.z,-1,1))*.63661977;
        float v = .5 - sign(latitude)*pow(abs(latitude),.72)*.5;
        float2 uv=float2(frac(u+.55),v);
        // Longitude wraps once per turn. Implicit gradients across the seam
        // pick the coarsest mip, drawing bright dashes through the blue sky.
        // Use the shortest angular delta for every panorama and its gain map.
        float2 skyDx=ddx(float2(u,v)), skyDy=ddy(float2(u,v));
        skyDx.x-=round(skyDx.x);
        skyDy.x-=round(skyDy.x);
        float3 day=0., evening=0., storm=0.;
        [branch] if (Weights.r>0.) {
            float3 photograph=Texture2DSampleGrad(Day,DaySampler,uv,skyDx,skyDy).rgb;
            float saturation=max(max(photograph.r,photograph.g),photograph.b)-min(min(photograph.r,photograph.g),photograph.b);
            float logGain=Texture2DSampleGrad(DayGain,DayGainSampler,uv,skyDx,skyDy).r*3-1;
            day=photograph*lerp(float3(.75,.93,1.02),float3(.53,.81,1.1),smoothstep(.10,.48,saturation))*exp2(logGain);
        }
        [branch] if (Weights.g>0.) evening=Texture2DSampleGrad(Evening,EveningSampler,float2(frac(u+.16),v),skyDx,skyDy).rgb;
        [branch] if (Weights.b>0.) {
            storm=Texture2DSampleGrad(Storm,StormSampler,uv,skyDx,skyDy).rgb;
            float gray=dot(storm,float3(.2126,.7152,.0722));
            // The reference has a warm break on the horizon. An overcast hides
            // that direct sun while the open sky still colours the cloud shadows.
            float sunBreak=smoothstep(.03,.32,(storm.r-storm.b)/max(gray,.01));
            storm=lerp(storm,gray.xxx,lerp(.26,.93,sunBreak))*float3(.83,.96,1.10);
        }
        float3 mix = Weights/max(total,.001);
        // Interpolate sky illuminance in stops; otherwise a little remaining
        // blue daylight overpowers the whole storm panorama during a downpour.
        float radiance=exp2(dot(mix,log2(float3(6180,2100,340))));
        float3 panorama = (day*mix.r + evening*mix.g + storm*mix.b)*radiance;
        float nearHorizon = smoothstep(-.029,.038,gaze.z);
        float3 background=lerp(Air,panorama,nearHorizon*dot(Weights,float3(.96,.91,.99)));
        // Retain the unlit sky below the cloud deck when the sun has set.
        background=lerp(background,storm*12.+Air*.055,TwilightBank*nearHorizon);
        float clear=1.-smoothstep(.10,.43,mix.b);
        // Limit the camera's response to the small solar core, preserving
        // spectral balance and keeping bloom within the HDR scene range.
        float peak=max(Disc.r,max(Disc.g,Disc.b));
        background+=Disc*(clear*clear/(1.+peak/1800000.));
        // Noise follows the shed ice rather than scrolling with the plane.
        struct IceField {
            float hash(float2 v) {
                float3 q=frac(v.xyx*float3(.1031,.1030,.0973));
                q+=dot(q,q.yzx+33.33);
                return frac((q.x+q.y)*q.z);
            }
            float sampleField(float2 p) {
                float2 i=floor(p), f=frac(p);
                f=f*f*(3.-2.*f);
                return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
                            lerp(hash(i+float2(0,1)),hash(i+1),f.x),f.y)-.5;
            }
            // Route stores horizontal velocity (m/s) and pass duration (s).
            float depth(float3 jet, float jetAge, float3 route, float3 eye, float3 gaze) {
                float speed=max(length(route.xy),.001);
                float2 heading=route.xy/speed;
                float distance=(jet.z-eye.z*.01)/max(.025,gaze.z);
                float2 parcel=eye.xy*.01+gaze.xy*distance;
                float2 rel=parcel-jet.xy;
                float age=-dot(rel,heading)/speed;
                float2 side=float2(-heading.y,heading.x);
                float across=dot(rel,side);
                // Convert distances on the horizontal plane to distances normal to
                // the viewing ray and jet axis. A round plume keeps its depth side-on.
                float projection=max(.025,gaze.z)/length(float2(max(.025,gaze.z),dot(gaze.xy,side)));
                // Take derivatives before the per-pixel branches. Integrate subpixel
                // trails across the pixel footprint, conserving their optical depth.
                float2 span=float2(ddx(across),ddy(across))*projection;
                [branch] if (gaze.z<=.025 || distance<=0. || jet.z<1. || age<=.12 || age>=min(jetAge,92.))
                    return 0.;
                float drift=age*(1.6+8.*(1.-exp(-age*.09))+.038*age);
                // Project the same high-altitude wind onto both routes.
                float offset=(across-drift*dot(side,float2(-.361615,.932327)))*projection;
                [branch] if (abs(offset)>64.+12.*age) return 0.;

                float along=dot(parcel,heading);
                float shear=sampleField(float2(along*.0016,age*.016+5.7));
                float roll=sampleField(float2(along*.0074,age*.041+2.4));
                float spread=smoothstep(.35,9.,age);
                offset-=age*(3.5*shear+1.9*roll);
                float2 cell=float2(along*.028,offset*.082+age*.048);
                float eddy=sampleField(cell+roll*1.8);
                float wisp=sampleField(cell*2.37+float2(eddy,age*.07));
                float sigma=1.5+age*(.88+.46*spread+.68*roll+.35*shear);
                float center=offset-sigma*(.66*eddy+.26*wisp)*spread;
                float variance=sigma*sigma+min(dot(span,span)/12.,144.);
                // Two engines 11.6 m apart. Their wakes overlap and diffuse into
                // a wider veil as the cores lose definition.
                float separation=(5.8+spread*(2.3+4.*roll))*projection;
                float2 d=center+float2(-separation,separation);
                float2 cores=exp(-.5*d*d/variance);
                float veil=exp(-.18*center*center/(variance+18.));
                float density=lerp(cores.x+cores.y,veil,.13+.35*spread)*sigma*rsqrt(variance);
                density*=1.+spread*(.54*roll+.83*eddy+.41*wisp);
                float formation=smoothstep(.12,1.25,age);
                float dispersal=exp(-.024*age)*(1.-smoothstep(23.,82.+16.*shear,age));
                float flight=smoothstep(0.,8.,jetAge-age)*(1.-smoothstep(route.z-20.,route.z,jetAge));
                return max(0.,density)*formation*dispersal*flight;
            }
        };
        IceField ice;
        float iceDepth=ice.depth(Jet,JetAge,JetRoute,Eye,gaze)
                      +ice.depth(Crossing,CrossingAge,CrossingRoute,Eye,gaze);
        float daylight=dot(Weights,float3(1,.52,.18));
        float opacity=1.-exp(-1.18*iceDepth*daylight);
        float3 iceLight=lerp(float3(.99,1.06,1.16),float3(.85,.63,.47),mix.g);
        return lerp(background,iceLight*radiance,opacity*clear);
        """, inputs, OUTPUT.CMOT_FLOAT3)
    assign(sky, PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def simple(name, color, roughness, *, metal=0.0, specular=None, anisotropy=0., two_sided=False, emissive=None):
    asset = material(name, two_sided=two_sided)
    assign(number(asset, color), PROP.MP_BASE_COLOR)
    assign(number(asset, roughness, 150), PROP.MP_ROUGHNESS)
    assign(number(asset, metal, 300), PROP.MP_METALLIC)
    if specular is not None:
        assign(number(asset, specular), PROP.MP_SPECULAR)
    if anisotropy:
        assign(number(asset, anisotropy), PROP.MP_ANISOTROPY)
    if emissive:
        assign(number(asset, emissive, 450), PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def canvas():
    asset = material("M_CoralSailcloth", MAT.MSM_TWO_SIDED_FOLIAGE, two_sided=True)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    wet = yacht_wetness(asset)
    base = shader(asset, """
        float u = UV.x, v = 1-UV.y; // FBX V runs from the head of the sail to the foot.
        float panel = 10.0*v+.27*u*(1-v)+.12*sin(u*3.14159);
        float aa = min(.13,fwidth(panel));
        float seamDistance = abs(frac(panel+.5)-.5);
        float seam = 1-smoothstep(.010,.024+aa,seamDistance);
        float doubler = 1-smoothstep(.018,.050+aa,abs(seamDistance-.06));
        float batten = (1-smoothstep(.015,.070+aa,seamDistance))*smoothstep(.55,.99,u);
        float patches = max(saturate(1-length(float2(u*.94,v*5.5))),
                        max(saturate(1-length(float2((1-u)*1.4,v*4.5))),smoothstep(.84,.995,v)));
        float edge = max(1-smoothstep(.012,.031+fwidth(u),u),smoothstep(.974,.993,u));
        float translucency = 1-.11*floor(patches*4)/4-.10*doubler-.22*seam-.13*batten;
        float fan = atan2(v*1.29,max(.001,(1-u)*(1-v)));
        float wrinkle = sin(fan*43+v*2.5)*exp(-v*3.7)*.045;
        float gores = fan*4.7;
        float radial = 1-smoothstep(.016,.046+min(.12,fwidth(gores)),abs(frac(gores+.5)-.5));
        radial *= 1-smoothstep(.35,1.18,length(float2((1-u)*(1-v),v)));
        float age = .93+.07*cos(fan*17+v*13)*sin(v*25+u*5);
        float3 canvas = float3(.57,.57,.54)*(.95+.047*sin(floor(panel)*29.72)+wrinkle)
                        *translucency*(1-.17*radial)*age*(1-.19*Wet);
        return lerp(canvas,float3(.21,.25,.24),edge*.78);
        """, {"UV": uv,"Wet":wet}, OUTPUT.CMOT_FLOAT3)
    assign(base, PROP.MP_BASE_COLOR)
    # Backlit Dacron transmits fairly neutral light. The doubled panels and
    # heavily reinforced corners pass less light than the working cloth.
    assign(shader(asset,"""
        float2 corner=float2(min(UV.x,1.-UV.x),UV.y);
        float reinforcement=max(1.-smoothstep(.03,.26,length(float2(corner.x,3.*(1.-corner.y)))),
                                1.-smoothstep(.02,.18,corner.y));
        return Color*float3(.76,.74,.68)*(1.-.36*reinforcement);
        """,{"Color":base,"UV":uv},OUTPUT.CMOT_FLOAT3),PROP.MP_SUBSURFACE_COLOR)
    cloth_normal = shader(asset, """
        float v = 1-UV.y;
        float fan = atan2(v*1.29,max(.001,(1-UV.x)*(1-v)));
        float folds = .11*cos(fan*43+v*2.5)*exp(-v*2.7);
        float p = 10.0*v+.27*UV.x*(1-v)+.12*sin(UV.x*3.14159);
        return normalize(float3(folds,.051*sin(6.283*p)+folds*.58,1));
        """, {"UV":uv}, OUTPUT.CMOT_FLOAT3)
    assign(cloth_normal, PROP.MP_NORMAL)
    assign(shader(asset,"return lerp(.79,.48,Wet);",{"Wet":wet},OUTPUT.CMOT_FLOAT1),PROP.MP_ROUGHNESS)
    assign(number(asset,.58),PROP.MP_OPACITY)
    time = expression(asset, unreal.MaterialExpressionTime)
    flutter = shader(asset, """
        float free = sin(saturate(UV.y)*3.1415926) * smoothstep(.16,1,UV.x);
        return float3(1.2,1.1,.26) * free * sin(T*5.1-UV.y*15.8+UV.x*11);
        """, {"UV": uv, "T": time}, OUTPUT.CMOT_FLOAT3)
    # Object-pivot subtraction keeps this displacement in world space even
    # while the boom turns and the sail changes tack. Only the mainsail receives reefing.
    pos = expression(asset,unreal.MaterialExpressionWorldPosition,
                     world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    local_origin = expression(asset,unreal.MaterialExpressionTransformPosition,
                              transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL,
                              transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
    link(number(asset,(0.,0.,0.)),local_origin,"")
    reef = expression(asset,unreal.MaterialExpressionScalarParameter,parameter_name="ReefSpanReduction",
                      use_custom_primitive_data=True,primitive_data_index=1)
    last_reef = expression(asset,unreal.MaterialExpressionScalarParameter,parameter_name="PreviousReefSpanReduction",
                           use_custom_primitive_data=True,primitive_data_index=2)
    offset = shader(asset,"return (Pivot-P)*Reef + Flutter*(1-Reef);",
                    {"Pivot":local_origin,"P":pos,"Reef":previous_frame(asset,reef,last_reef),"Flutter":flutter},OUTPUT.CMOT_FLOAT3)
    asset.set_editor_property("max_world_position_offset_displacement", 0)
    assign(offset, PROP.MP_WORLD_POSITION_OFFSET)
    return save(asset)


def gelcoat():
    asset = material("M_SaltwaterGelcoat", MAT.MSM_CLEAR_COAT)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    space = unreal.MaterialPositionTransformSource
    local = expression(asset, unreal.MaterialExpressionTransformPosition,
                       transform_source_type=space.TRANSFORMPOSSOURCE_WORLD, transform_type=space.TRANSFORMPOSSOURCE_LOCAL)
    link(world, local, "")
    base = shader(asset, """
        float3 p = Local*.01;
        float weather = smoothstep(.28,.79,.5+.17*sin(p.x*19+p.y*2)+.21*sin(p.x*7.2+p.y*33))
                        * exp(-abs(p.z-.08)*2.1);
        float band = smoothstep(.062,.080,p.z)*(1-smoothstep(.135,.15,p.z));
        float3 glass = float3(.82,.845,.813) * (1-.12*weather);
        float3 dry = lerp(glass,float3(.019,.047,.060),band);
        return lerp(float3(.020,.039,.040),dry,smoothstep(-.30,-.24,p.z));
        """, {"Local": local}, OUTPUT.CMOT_FLOAT3)
    assign(base, PROP.MP_BASE_COLOR)
    wet = yacht_wetness(asset)
    vertex_normal = expression(asset,unreal.MaterialExpressionVertexInterpolator)
    link(expression(asset,unreal.MaterialExpressionVertexNormalWS),vertex_normal,"")
    finish = shader(asset, """
        // Non-skid grain on the upward-facing deck. Integrate the fine
        // diamond pattern to its mean beyond the resolution of a pixel.
        float2 q=float2(P.x+P.y,P.x-P.y)*.82;
        float2 ridge=cos(q*6.28318)*(1-smoothstep(.12,.5,fwidth(q)));
        float deck=smoothstep(.73,.96,N.z)*smoothstep(27,45,P.z);
        float grip=deck*(.5+.25*(ridge.x+ridge.y));
        float dry=lerp(.27,.43+.16*grip,deck);
        return float3(lerp(dry,.21+.15*grip,Wet),lerp(.52,.25,deck)*(1-Wet)+.57*Wet,
                      lerp(.156+.16*deck,.119+.075*grip,Wet));
        """, {"P":local,"N":vertex_normal,"Wet":wet},OUTPUT.CMOT_FLOAT3)
    unreal.CoralMaterialAuthoring.set_coat_finish(asset,finish)
    # The single-layer sea is absent from the diffuse GI surface cache. Its
    # upwelling light reaches the shaded hulls and bridge deck from below.
    # Integrate a lower hemisphere, falling off at the waterline and cabin.
    bounce = shader(asset, """
        float z=World.z*.01;
        float waterView=.5*(1.-clamp(N.z,-1.,1.));
        float above=smoothstep(-.16,.23,z)*(1.-smoothstep(.85,3.2,z));
        float3 down=Sun*saturate(SunDir.z);
        float3 returnLight=down*float3(.016,.058,.076);
        return Base*returnLight*(waterView*above/3.14159265);
        """, {"World":world,"Base":base,"N":vertex_normal,
              "Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
              "SunDir":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightDirection)},OUTPUT.CMOT_FLOAT3)
    assign(bounce,PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def painted_masonry(name, tint, textures, height=None):
    asset = material(name)
    tex = texture_nodes(asset, textures)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    if height:
        pom = expression(asset, unreal.MaterialExpressionMaterialFunctionCall)
        function = unreal.load_asset("/Engine/Functions/Engine_MaterialFunctions01/Texturing/ParallaxOcclusionMapping")
        if not pom.set_material_function(function):
            raise RuntimeError("Could not load the engine's parallax occlusion function")
        height_object = expression(asset, unreal.MaterialExpressionTextureObject, texture=height,
                                   sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
        link(height_object, pom, "Heightmap Texture")
        channel = expression(asset, unreal.MaterialExpressionConstant4Vector, constant=unreal.LinearColor(1, 0, 0, 0))
        link(channel, pom, "Heightmap Channel")
        link(number(asset, .024), pom, "Height Ratio")
        link(number(asset, 6), pom, "Min Steps")
        link(number(asset, 18), pom, "Max Steps")
        coordinates = expression(asset, unreal.MaterialExpressionQualitySwitch)
        link(expression(asset, unreal.MaterialExpressionTextureCoordinate), coordinates, "Default")
        link(pom, coordinates, "High", "Parallax UVs")
        for node in tex.values():
            link(coordinates, node, "")
    color = shader(asset, """
        float3 p = Position*.01;
        float flow = sin(p.x*7.7 + p.y*5.4 + sin(p.z*.21)) * cos(p.x*3.0-p.y*6.1);
        float weather = lerp(.76,1.09,smoothstep(-.57,.71,flow));
        float salt = .78 + .22*smoothstep(.4,2.1,p.z);
        float grain = dot(Stone,float3(.26,.52,.22));
        float chips = smoothstep(.31,.56,grain+flow*.066)*.46;
        return lerp(Tint,float3(.43,.38,.31),chips)*(.57+.64*sqrt(saturate(grain)))*weather*salt;
        """, {"Position": world, "Tint": number(asset, tint), "Stone": tex["color"]}, OUTPUT.CMOT_FLOAT3)
    assign(color, PROP.MP_BASE_COLOR)
    assign(tex["normal"], PROP.MP_NORMAL)
    assign(tex["roughness"], PROP.MP_ROUGHNESS, "R")
    return save(asset)


def lantern_glass():
    asset = material("M_LanternGlass", blend=unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True)
    asset.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)
    assign(number(asset, (.37,.52,.52)), PROP.MP_BASE_COLOR)
    assign(number(asset, .15), PROP.MP_ROUGHNESS)
    assign(number(asset, .29), PROP.MP_OPACITY)
    return save(asset)


def station_finish(source, part):
    asset = material(f"M_Station{part.title()}", two_sided=True)
    prefix = f"station_{part}"
    folder = source / "model_maps"
    layers = {"color": import_texture(folder, f"{prefix}_color", "color"),
              "normal": import_texture(folder, f"{prefix}_normal", "normal")}
    if not layers["normal"].get_editor_property("flip_green_channel"):
        layers["normal"].set_editor_property("flip_green_channel", True)
        ASSETS.save_loaded_asset(layers["normal"])
    if part not in ("render", "trim"):
        layers["roughness"] = import_texture(folder, f"{prefix}_orm", "linear")
    nodes = texture_nodes(asset, layers)
    tint = expression(asset, unreal.MaterialExpressionVertexColor)
    assign(shader(asset, "return Albedo*Tint.rgb;", {"Albedo": nodes["color"], "Tint": tint},
                  OUTPUT.CMOT_FLOAT3), PROP.MP_BASE_COLOR)
    assign(nodes["normal"], PROP.MP_NORMAL)
    if "roughness" in nodes:
        for prop, channel in ((PROP.MP_AMBIENT_OCCLUSION, "R"), (PROP.MP_ROUGHNESS, "G"), (PROP.MP_METALLIC, "B")):
            assign(nodes["roughness"], prop, channel)
    else:
        assign(number(asset, .90 if part == "render" else .50), PROP.MP_ROUGHNESS)
    return save(asset)


def fresnel_lens():
    asset = material("M_StationLens", blend=unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True)
    fresnel = expression(asset, unreal.MaterialExpressionFresnel)
    assign(number(asset,(.49,.58,.48)), PROP.MP_BASE_COLOR)
    assign(number(asset,.08), PROP.MP_ROUGHNESS)
    assign(shader(asset, "return .19+.53*Rim;", {"Rim": fresnel}, OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    glow = shader(asset, "return float3(96,62,26)*(.16+.84*Rim);", {"Rim": fresnel}, OUTPUT.CMOT_FLOAT3)
    assign(glow, PROP.MP_EMISSIVE_COLOR)
    return save(asset)


def volcano_surface(textures, height):
    asset = material("M_VolcanicRock")
    tex = texture_nodes(asset, textures)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    time = expression(asset, unreal.MaterialExpressionTime)
    local = shader(asset,"return (P-Origin)*.01;",{"P":world,"Origin":expression(
                   asset,unreal.MaterialExpressionActorPositionWS)},OUTPUT.CMOT_FLOAT3)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    aerial = sample_texture(asset, import_texture(Path(__file__).with_name("data"),"T_StHelens_Ortho","color"), uv)
    # Built-in tiling preserves UV derivatives for texture mip selection on Nanite.
    detail = expression(asset, unreal.MaterialExpressionTextureCoordinate, u_tiling=94., v_tiling=94.)
    for node in tex.values():
        link(detail,node,"")
    near_detail = shader(asset, "return 1.-smoothstep(35.,220.,length(Eye-P)*.01);",
                         {"P":world, "Eye":expression(asset,unreal.MaterialExpressionCameraPositionWS)}, OUTPUT.CMOT_FLOAT1)
    slope_normal = expression(asset, unreal.MaterialExpressionVertexInterpolator)
    link(expression(asset, unreal.MaterialExpressionVertexNormalWS), slope_normal, "")
    displacement = expression(asset, unreal.MaterialExpressionTextureSample, texture=height,
                              sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_GRAYSCALE)
    link(detail, displacement, "")
    asset.set_editor_property("enable_tessellation", True)
    asset.set_editor_property("enable_displacement_fade", True)
    asset.set_editor_property("displacement_scaling", unreal.DisplacementScaling(magnitude=35., center=.5))
    asset.set_editor_property("displacement_fade_range", unreal.DisplacementFadeRange(start_size_pixels=5., end_size_pixels=1.5))
    unreal.CoralMaterialAuthoring.set_displacement_height(asset, displacement)
    masks = shader(asset, """
        struct Terrain {
            float Corner(int2 cell) {
                uint h = ((uint)cell.x*1597334677u) ^ ((uint)cell.y*3812015801u);
                h = (h^(h>>16))*2246822519u;
                return (h^(h>>13))*(1.0/2147483648.0)-1;
            }
            float Noise(float2 p) {
                int2 i = (int2)floor(p);
                float2 f = smoothstep(0,1,frac(p));
                return lerp(lerp(Corner(i),Corner(i+int2(1,0)),f.x),
                            lerp(Corner(i+int2(0,1)),Corner(i+1),f.x),f.y);
            }
            float Channel(float r, float bearing, float direction, float end) {
                float an = bearing-(direction+.14*sin(r*.021+direction)+.03*sin(r*.087));
                float d = abs(atan2(sin(an),cos(an)))*r;
                return saturate(1-d/(1.6+1.24*(1+sin(r*.065))))*saturate((end-r)/45);
            }
        };
        Terrain field;
        float r = length(P.xy), bearing = atan2(P.y,P.x);
        float lava = max(1-smoothstep(12,18,r),field.Channel(r,bearing,2.48,355));
        lava = max(lava,max(field.Channel(r,bearing,3.75,210),field.Channel(r,bearing,1.37,118)));
        float green = saturate((115-P.z+47*field.Noise(P.xy*.013))/45)*saturate((P.z-1.9)/6);
        return float2(green,lava);
        """, {"P":local},OUTPUT.CMOT_FLOAT2)
    green = shader(asset,"return Masks.x;",{"Masks":masks},OUTPUT.CMOT_FLOAT1)
    lava = shader(asset,"return Masks.y;",{"Masks":masks},OUTPUT.CMOT_FLOAT1)
    base = shader(asset, """
        float luma = dot(Ortho,float3(.2126,.7152,.0722));
        float grain = dot(Stone,float3(.38,.41,.21));
        float3 basalt = (.010+min(Ortho,.49)*.28)*float3(.98,.87,.82);
        float3 weathered = lerp(float3(.009,.061,.016),float3(.066,.195,.026),saturate(luma*2.8));
        float ledge = smoothstep(.22,.71,1-saturate(normalize(N).z));
        float3 surface = lerp(basalt,weathered,Green*(1-.87*ledge)*.91);
        return lerp(surface*lerp(1.,.82+.95*grain,Near),float3(.052,.023,.013),saturate(Lava));
        """, {"Ortho": aerial, "Stone": tex["color"], "Green": green, "Lava": lava,
              "N": slope_normal, "Near": near_detail}, OUTPUT.CMOT_FLOAT3)
    emission = shader(asset, """
        float3 p = Position*.01;
        float flow = .58+.24*sin(p.x*.41+p.y*.33+T*2.1)+.18*sin(p.z*1.11 + p.x*.6 + T*3.8);
        float radiance = pow(saturate(Lava),1.65) * flow;
        float skyFill = dot(Light,float3(.21,.72,.07))*.018;
        return lerp(float3(5800,440,17),float3(9900,2500,270),smoothstep(.27,.96,Lava))*radiance
             + Base*skyFill*float3(.78,.90,1.12);
        """, {"Position": world, "Lava": lava, "T": time, "Base":base,
              "Light":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminance)}, OUTPUT.CMOT_FLOAT3)
    assign(base, PROP.MP_BASE_COLOR)
    assign(emission, PROP.MP_EMISSIVE_COLOR)
    normal = shader(asset, "return normalize(lerp(float3(0,0,1),N,.72*Near));",
                    {"N":tex["normal"], "Near":near_detail}, OUTPUT.CMOT_FLOAT3)
    rough = shader(asset, "return lerp(.89,max(.54,R),Near);",
                   {"R":(tex["roughness"],"R"), "Near":near_detail}, OUTPUT.CMOT_FLOAT1)
    assign(normal, PROP.MP_NORMAL)
    assign(rough, PROP.MP_ROUGHNESS)
    assign(number(asset,.24), PROP.MP_SPECULAR)
    return save(asset)


def marine_finish(name, source, key, length):
    asset = material(name, two_sided=True)
    paint = expression(asset, unreal.MaterialExpressionVertexColor)
    finish = expression(asset, unreal.MaterialExpressionTextureCoordinate,coordinate_index=1)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    space = unreal.MaterialPositionTransformSource
    local = expression(asset, unreal.MaterialExpressionTransformPosition,
                       transform_source_type=space.TRANSFORMPOSSOURCE_WORLD, transform_type=space.TRANSFORMPOSSOURCE_LOCAL)
    link(world, local, "")
    hull_uv = shader(asset, """
        float u = clamp(.5+P.x/LengthCm,.001,.999);
        float v = saturate((680-P.z)/1100);
        return P.y>=0 ? float2(u,v*.499) : float2(1-u,.5+v*.499);
        """, {"P":local,"LengthCm":number(asset,length*100)}, OUTPUT.CMOT_FLOAT2)
    paint_map = import_texture(source/"model_maps",f"{key}_hull_paint","color")
    # These narrow atlases occupy about 5.3 MB each in BC1. Keep the full
    # lettering available immediately when coming alongside at either anchorage.
    paint_map.set_editor_property("never_stream", True)
    ASSETS.save_loaded_asset(paint_map)
    livery = sample_texture(asset,paint_map,hull_uv)
    base = shader(asset, """
        float3 p = P*.01;
        float seams = abs(frac(p.x/8.4 + .5*floor(p.z/2.1))-.5)*8.4;
        float weld = (1-smoothstep(.005,.028,seams))*(1-smoothstep(.008,.065,fwidth(p.x)));
        float wash = exp(-abs(p.z-.10)*1.16)*(.44+.23*sin(p.x*.73)+.16*sin(p.x*2.8+p.z));
        float plates = (1-smoothstep(.24,.67,abs(N.z))) * (1-smoothstep(3.7,5.5,p.z));
        float coat = Shell*(1-smoothstep(5.05,6.15,p.z))*(1-smoothstep(.65,.92,abs(N.z)));
        float3 pigment = clamp(Paint,.007,float3(.53,.55,.54));
        // The original ship colours identify the deck coatings. In tropical
        // daylight use the reflectance of painted non-skid steel.
        float greenDeck=smoothstep(.055,.20,Paint.g-max(Paint.r,Paint.b));
        float redDeck=smoothstep(.13,.36,Paint.r-max(Paint.g,Paint.b));
        pigment=lerp(pigment,float3(.027,.122,.085),greenDeck);
        pigment=lerp(pigment,float3(.24,.052,.039),redDeck);
        pigment=lerp(pigment,Markings,coat);
        float curved=Gas*smoothstep(4.5,6.2,p.z)*smoothstep(-56,-49,p.x)*(1-smoothstep(63,69,p.x))
                    *smoothstep(.035,.18,N.z)*(1-smoothstep(.975,1,N.z));
        float angle=atan2(N.y,N.x)*4.4563;
        float lat=asin(clamp(N.z,-.999,.999))*4.0;
        float seam=min(abs(frac(angle+.5)-.5)/max(.009,fwidth(angle)),
                       abs(frac(lat+.5)-.5)/max(.008,fwidth(lat)));
        float joint=(1-smoothstep(.35,1.25,seam))*max(0,1-fwidth(lat)*3);
        float brushed=.5+.5*sin(angle*1.347+lat*3.15);
        pigment=lerp(pigment,float3(.43,.49,.50)*(.94+.06*brushed-.30*joint),curved);
        return lerp(pigment, pigment*(1-.13*weld-.21*wash)+float3(.018,.020,.012)*wash,plates);
        """, {"P":local, "Paint":paint, "Shell":(paint,"A"), "Markings":livery,"Gas":number(asset,float(key=="gas")),
              "N":expression(asset,unreal.MaterialExpressionPixelNormalWS)}, OUTPUT.CMOT_FLOAT3)
    assign(base, PROP.MP_BASE_COLOR)
    assign(shader(asset, "return clamp(UV.x,.28,.83);", {"UV":finish}, OUTPUT.CMOT_FLOAT1), PROP.MP_ROUGHNESS)
    assign(shader(asset, "return .32*saturate(UV.y);", {"UV":finish}, OUTPUT.CMOT_FLOAT1), PROP.MP_METALLIC)
    return save(asset)


def reef_shark_skin(source):
    asset = material("M_ReefShark")
    folder = source / "model_maps"
    color = import_texture(folder, "reefshark_diff", "color")
    normal = import_texture(folder, "reefshark_normal", "normal")
    if not normal.get_editor_property("flip_green_channel"):
        normal.set_editor_property("flip_green_channel", True)
        ASSETS.save_loaded_asset(normal)
    tex = texture_nodes(asset, {"color":color, "normal":normal})
    from_space = unreal.MaterialVectorCoordTransformSource
    to_space = unreal.MaterialVectorCoordTransform
    local_normal = expression(asset, unreal.MaterialExpressionTransform,
                              transform_source_type=from_space.TRANSFORMSOURCE_WORLD,
                              transform_type=to_space.TRANSFORM_LOCAL)
    link(expression(asset, unreal.MaterialExpressionPixelNormalWS), local_normal, "")
    space = unreal.MaterialPositionTransformSource
    relative = expression(asset,unreal.MaterialExpressionTransformPosition,
                          transform_source_type=space.TRANSFORMPOSSOURCE_WORLD,transform_type=space.TRANSFORMPOSSOURCE_LOCAL)
    link(expression(asset,unreal.MaterialExpressionWorldPosition),relative,"")
    shade = shader(asset, """
        float up = normalize(N).z;
        float flank = (1-smoothstep(-94,-49,P.z)) * (1-smoothstep(.04,.62,up));
        float belly = (1-smoothstep(-126,-97,P.z)) * (1-smoothstep(-.64,-.14,up));
        float3 pigment = lerp(float3(.19,.27,.29),float3(.34,.45,.46),flank);
        return Skin*lerp(pigment,float3(.70,.75,.72),belly);
        """, {"Skin":tex["color"], "N":local_normal, "P":relative}, OUTPUT.CMOT_FLOAT3)
    assign(shade, PROP.MP_BASE_COLOR)
    assign(tex["normal"], PROP.MP_NORMAL)
    assign(number(asset,.52), PROP.MP_ROUGHNESS)
    assign(number(asset,.24), PROP.MP_SPECULAR)
    current = expression(asset, unreal.MaterialExpressionVectorParameter, parameter_name="SwimStroke",
                         use_custom_primitive_data=True, primitive_data_index=0)
    previous = expression(asset, unreal.MaterialExpressionVectorParameter, parameter_name="PreviousSwimStroke",
                          use_custom_primitive_data=True, primitive_data_index=4)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    rest = expression(asset, unreal.MaterialExpressionPreSkinnedPosition)
    bend = shader(asset, """
        // Pin the dorsal tip and let the tail curve into the turn below the surface.
        float aft = saturate(-P.x/215.);
        float fore = saturate(P.x/220.);
        float tail = 100*dot(UV*2-1,Swim.xy);
        return float3(0, tail+(aft*aft+.24*fore*fore)*Swim.z, -aft*aft*Swim.w);
        """, {"UV":uv, "Swim":previous_frame(asset, (current,"RGBA"), (previous,"RGBA")),
              "P":rest}, OUTPUT.CMOT_FLOAT3)
    world_bend = expression(asset, unreal.MaterialExpressionTransform,
                            transform_source_type=from_space.TRANSFORMSOURCE_LOCAL,
                            transform_type=to_space.TRANSFORM_WORLD)
    link(bend, world_bend, "")
    assign(world_bend, PROP.MP_WORLD_POSITION_OFFSET)
    asset.set_editor_property("max_world_position_offset_displacement", 115)
    return save(asset)


def entry_bubble(name):
    asset = material(name, MAT.MSM_UNLIT, unreal.BlendMode.BLEND_TRANSLUCENT)
    uv = expression(asset,unreal.MaterialExpressionTextureCoordinate)
    offset = shader(asset, """
        float2 p=UV*2-1;
        float r2=saturate(dot(p,p));
        // A water-to-air interface bends rays away from the normal. Scale the
        // displacement by the bubble's actual on-screen diameter.
        float2 diameter=1/max(fwidth(UV),.0001)/Viewport;
        return p*min(diameter,.10)*(.07+.17*r2)*sqrt(1-r2);
        """, {"UV":uv,"Viewport":expression(asset,unreal.MaterialExpressionViewSize)}, OUTPUT.CMOT_FLOAT2)
    background = expression(asset,unreal.MaterialExpressionSceneColor,
                            input_mode=unreal.MaterialSceneAttributeInputMode.OFFSET_FRACTION)
    link(offset,background,"")
    optics = shader(asset, """
        float2 p=UV*2-1;
        float r=length(p), aa=clamp(fwidth(r),.017,.30);
        float mask=1-smoothstep(.98-aa,.98+aa,r);
        float3 n=float3(p,sqrt(saturate(1-r*r)));
        float fresnel=.022+.978*pow(1-n.z,3);
        float lower=smoothstep(-.7,.72,p.y);
        float outer=exp(-pow((r-.88)/max(.080,aa),2));
        float inner=exp(-pow((r-.73)/max(.070,aa),2));
        float upperArc=.5+.5*dot(normalize(p+float2(.0001,0)),normalize(float2(-.54,-.84)));
        float glint=exp(-dot((p-float2(-.33,-.52))*float2(6,10),(p-float2(-.33,-.52))*float2(6,10)));
        float second=exp(-dot((p-float2(.41,.51))*float2(10,15),(p-float2(.41,.51))*float2(10,15)));
        float day=max(1-smoothstep(.008,.12,Eye),smoothstep(5,1100,dot(Sun,float3(.21,.72,.07))));
        day=lerp(.16,1,day);
        float3 reflection=(float3(.025,.085,.11)+float3(.90,1.10,1.16)*upperArc)*day/max(Eye,.00001);
        float3 rgb=lerp(Behind,reflection,saturate(.035+fresnel+.78*outer));
        rgb*=1-.51*inner*(.34+.66*lower);
        rgb+=float3(.89,.98,1)*(2.25*glint+.74*second+.60*inner*upperArc)*day/max(Eye,.00001);
        return float4(rgb,mask*smoothstep(8,20,DepthCm));
        """, {"UV":uv,"Behind":background,"Eye":expression(asset,unreal.MaterialExpressionEyeAdaptation),
              "Sun":expression(asset,unreal.MaterialExpressionSkyAtmosphereLightIlluminance),
              "DepthCm":expression(asset,unreal.MaterialExpressionPixelDepth)}, OUTPUT.CMOT_FLOAT4)
    assign(optics, PROP.MP_EMISSIVE_COLOR)
    assign(shader(asset,"return Optical.a;",{"Optical":optics},OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    EDIT.set_material_usage(asset,unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    return save(asset)


def blue_whale_skin(source):
    asset = material("M_BlueWhale")
    nodes = texture_nodes(asset, baked_maps(source, "bluewhale"))
    assign(nodes["color"], PROP.MP_BASE_COLOR)
    assign(nodes["normal"], PROP.MP_NORMAL)
    assign(nodes["roughness"], PROP.MP_ROUGHNESS, "G")
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    time = expression(asset, unreal.MaterialExpressionTime)
    assign(shader(asset, "return float3(0,0,95*pow(saturate(UV.x),3)*sin(T*1.75-UV.x*3));",
                  {"UV": uv, "T": time}, OUTPUT.CMOT_FLOAT3), PROP.MP_WORLD_POSITION_OFFSET)
    asset.set_editor_property("max_world_position_offset_displacement", 100)
    return save(asset)


def dolphin_skin(name, source):
    asset = material(name)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate, coordinate_index=1)
    time = expression(asset, unreal.MaterialExpressionTime)
    phase = expression(asset, unreal.MaterialExpressionScalarParameter, parameter_name="SwimPhase",
                       use_custom_primitive_data=True, primitive_data_index=0)
    skin = texture_nodes(asset, baked_maps(source, "BottlenoseDolphin"))
    assign(skin["normal"], PROP.MP_NORMAL)
    roughness = shader(asset, "return lerp(.44,.72,Map);", {"Map": (skin["roughness"], "G")}, OUTPUT.CMOT_FLOAT1)
    assign(roughness, PROP.MP_ROUGHNESS)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    normal = expression(asset, unreal.MaterialExpressionPixelNormalWS)
    space = unreal.MaterialPositionTransformSource
    local = expression(asset, unreal.MaterialExpressionTransformPosition,
                       transform_source_type=space.TRANSFORMPOSSOURCE_WORLD,
                       transform_type=space.TRANSFORMPOSSOURCE_LOCAL)
    link(world, local, "")
    pigment = shader(asset, """
        float cape = smoothstep(-16.,31.,P.z);
        return Albedo * lerp(float3(.84,.85,.86),float3(.40,.47,.55),cape);
        """, {"Albedo": skin["color"], "P": local}, OUTPUT.CMOT_FLOAT3)
    assign(pigment, PROP.MP_BASE_COLOR)
    specular = shader(asset, "return lerp(.19,.035,smoothstep(0.,60.,max(0.,-P.z)));",
                      {"P": world}, OUTPUT.CMOT_FLOAT1)
    assign(specular, PROP.MP_SPECULAR)
    # Restore diffuse light lost to the water surface using the same skin albedo.
    fill = shader(asset, """
        float depth = max(0., -P.z);
        float hemi = .40 + .60*saturate(.5+.5*N.z);
        return Albedo * Sun * exp(-Extinction*depth) * hemi * (.10+.065*Focus)
               * (1.-smoothstep(-18.,24.,P.z));
        """, {"Albedo": pigment, "Sun": expression(asset, unreal.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround),
              "P": world, "Focus": caustics(asset, world), "Extinction": number(asset, WATER_EXTINCTION_CM),
              "N": normal}, OUTPUT.CMOT_FLOAT3)
    assign(fill, PROP.MP_EMISSIVE_COLOR)
    bend = shader(asset, """
        float stroke = sin(T*7.65 + Phase - UV.x*4.0);
        return float3(0,0,stroke * 36 * pow(saturate(UV.x),2.6));
        """, {"UV": uv, "T": time, "Phase": phase}, OUTPUT.CMOT_FLOAT3)
    asset.set_editor_property("max_world_position_offset_displacement", 39)
    assign(bend, PROP.MP_WORLD_POSITION_OFFSET)
    return save(asset)


def wake_foam():
    asset = material("M_CoralWakeFoam", MAT.MSM_UNLIT, unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True)
    uv = expression(asset, unreal.MaterialExpressionTextureCoordinate)
    color = expression(asset, unreal.MaterialExpressionVertexColor)
    eye = expression(asset, unreal.MaterialExpressionEyeAdaptation)
    sun = expression(asset, unreal.MaterialExpressionSkyAtmosphereLightIlluminance)
    world = expression(asset, unreal.MaterialExpressionWorldPosition)
    time = expression(asset, unreal.MaterialExpressionTime)
    uv_world = shader(asset, """
        float2 p = P.xy*.01;
        return (p + float2(sin(p.y*.72-T*.4),cos(p.x*.86-T*.35))*.32 - T*float2(.12,.08))*.16;
        """, {"P": world, "T": time}, OUTPUT.CMOT_FLOAT2)
    uv_trail = shader(asset, "return float2(UV.x*.65 + .04*sin(UV.y*.36),UV.y*.066);",
                      {"UV": uv}, OUTPUT.CMOT_FLOAT2)
    turbulent = sample_texture(asset, unreal.load_asset(FOAM_TEXTURE), uv_world)
    streaks = sample_texture(asset, unreal.load_asset(FOAM_TEXTURE), uv_trail)
    foam = shader(asset, """
        float edge = abs(UV.x*2-1);
        float agitation = .64*Swirl+.36*Streak;
        float fringe = 1-smoothstep(.36+.35*Swirl,.73+.27*Streak,edge);
        float bubbles = smoothstep(.21+.22*Age,.76,agitation);
        float white = smoothstep(.28+.24*Age,.72,agitation + .13*(1-Age));
        float fade = saturate(Strength*fringe);
        float3 tint = lerp(float3(.055,.48,.45),float3(.98,1,.96),white);
        return float4(tint,fade*saturate(.18+.90*bubbles+.13*Prop));
        """, {"UV": uv, "Age": (color, "R"), "Prop": (color, "G"), "Strength": (color, "A"),
              "Swirl": (turbulent,"R"), "Streak": (streaks,"R")}, OUTPUT.CMOT_FLOAT4)
    emission = shader(asset, """
        float sunlight = smoothstep(0,22000,max(Light.r,max(Light.g,Light.b)));
        return Surface.rgb * lerp(.10,1.18,sunlight) / max(Eye,.00001);
        """, {"Surface": foam, "Light": sun, "Eye": eye}, OUTPUT.CMOT_FLOAT3)
    assign(emission, PROP.MP_EMISSIVE_COLOR)
    assign(shader(asset, "return Surface.a;", {"Surface": foam}, OUTPUT.CMOT_FLOAT1), PROP.MP_OPACITY)
    return save(asset)


def create_materials(source):
    pbr_maps = None
    rock_height = None

    def maps():
        nonlocal pbr_maps
        if pbr_maps is None:
            pbr_maps = import_textures(source)
        return pbr_maps

    def heightmap():
        nonlocal rock_height
        if rock_height is None:
            rock_height = import_texture(source / "rock_face", "rock_face_disp_2k", "height")
        return rock_height

    builders = {
        "flight_banner": ("M_FlightBanner",lambda name: flight_banner(name,source)),
        "display_smoke": ("M_DisplaySmoke",display_smoke),
        "aircraft_paint": ("M_AircraftPaint", aircraft_paint),
        "climb_hands": ("M_ClimbHands", climbing_hands),
        "tanker": ("M_ProductTanker", lambda name: marine_finish(name,source,"product",176)),
        "lng": ("M_GasCarrier", lambda name: marine_finish(name,source,"gas",184)),
        "blue_whale": ("M_BlueWhale", lambda _: blue_whale_skin(source)),
        "reef_shark": ("M_ReefShark", lambda _: reef_shark_skin(source)),
        "entry_bubble": ("M_EntryBubble", entry_bubble),
        "underwater_optics": ("M_UnderwaterOptics", underwater_optics),
        "scene_denoise": ("M_CoastalDenoise", scene_denoise),
        "dune_grass": ("M_DuneGrass", lambda name: shore_blades(name,False)),
        "sea_grass": ("M_SeaGrass", lambda name: shore_blades(name,True)),
        "reef_coral": ("M_ReefCoral", reef_coral_skin),
        "station_lens": ("M_StationLens", lambda _: fresnel_lens()),
        "ground": ("M_CoastalGround", lambda _: ground(maps(), forest_floor_maps(source))),
        "loose_sand": ("M_LooseSand", loose_sand),
        "water": ("M_CoralWater", lambda _: water(source)),
        "breaker_lip": ("M_BreakerLip", lambda name: breaker_lip(name,source)),
        "spindrift": ("M_StormSpindrift", lambda _: storm_spindrift(source)),
        "airborne": ("M_CoastalAir", lambda _: airborne()),
        "pane": ("M_CoastalPane", lambda _: coastal_pane()),
        "leaves": ("M_PalmFronds", lambda _: foliage()),
        "canopy": ("M_CoastalCanopy", lambda _: coastal_canopy()),
        "cloud": ("M_CoralCloudVolume", lambda _: tropical_clouds()),
        "ash": ("M_EruptionColumn", lambda _: eruption_column()),
        "distant_sky": ("M_TradeWindSky", lambda _: distant_sky(source)),
        "bark": ("M_PalmBark", lambda name: pbr(name, maps()["palm_tree_bark"])),
        "rock": ("M_TidalRock", lambda name: pbr(name, maps()["coast_rocks_03"], arm=True, wet=True)),
        "boulder": ("M_Boulder", lambda name: pbr(name, maps()["boulder_01"], arm=True, wet=True)),
        "volcano": ("M_VolcanicRock", lambda _: volcano_surface(maps()["rock_face"], heightmap())),
        "plaster": ("M_LighthouseStone", lambda name: painted_masonry(name, (.81,.78,.70), maps()["rock_face"], heightmap())),
        "paint": ("M_LighthouseRed", lambda name: painted_masonry(name, (.62,.087,.047), maps()["rock_face"])),
        "concrete": ("M_QuayConcrete", lambda name: painted_masonry(name, (.32,.31,.25), maps()["rock_face"], heightmap())),
        "lantern": ("M_LanternGlass", lambda _: lantern_glass()),
        "beacon": ("M_LighthouseBeacon", lambda name: simple(name, (.61,.33,.10), .29, emissive=(7700, 3450, 690))),
        "wood": ("M_CoastalTimber", lambda name: pbr(name, maps()["wooden_planks"], rain_on_timber=True)),
        "gelcoat": ("M_SaltwaterGelcoat", lambda _: gelcoat()),
        "glass": ("M_SmokedGlazing", lambda name: simple(name, (.013,.035,.043), .084, specular=.82)),
        "steel": ("M_MarineSteel", lambda name: simple(name, (.49,.53,.55), .33, metal=.98, anisotropy=.38)),
        "rubber": ("M_MarineRubber", lambda name: simple(name, (.015,.022,.023), .74)),
        "sail": ("M_CoralSailcloth", lambda _: canvas()),
        "shirt": ("M_DeckShirt", lambda name: simple(name,(.56,.63,.62),.85,two_sided=True)),
        "red": ("M_MarkerRed", lambda name: simple(name, (.44,.018,.008), .47, metal=.12)),
        "green": ("M_MarkerGreen", lambda name: simple(name, (.006,.19,.095), .47, metal=.12)),
        "warm": ("M_PierLamp", lambda name: simple(name, (.76,.38,.16), .24, emissive=(7,2.8,.54))),
        "foam": ("M_CoralWakeFoam", lambda _: wake_foam()),
        "dolphin_body": ("M_DolphinSkin", lambda name: dolphin_skin(name, source)),
        "rain": ("M_SquallRain", lambda name: transparent_effect(name, """
            float x=2*UV.x-1;
            // Integrate the streak over a pixel as it recedes into the rain bank.
            float footprint=min(fwidth(x),3.);
            float variance=.14+footprint*footprint/12.;
            float profile=sqrt(.14/variance)*exp(-.5*x*x/variance);
            return Contact*Strength*profile*sin(UV.y*3.14159)*lerp(.40,.67,1-UV.y);
            """, """
            float forwardScatter=pow(saturate(dot(-ToCamera,SunDir)),4);
            return Sun*(.014+.028*forwardScatter)+.035*Moon+float3(.058,.065,.073)/max(Eye,.00001);
            """)),
        "lightning": ("M_Lightning", lambda name: transparent_effect(name, """
            float x = abs(UV.x*2-1); return Strength*Flash*(exp(-x*x*25)*.24 + exp(-x*x*136)*.76);
            """, "return float3(12000,31000,75000);", unreal.BlendMode.BLEND_ADDITIVE)),
    }
    for kind in ("Red","Blue"):
        builders["crab_"+kind.lower()] = (f"M_Crab{kind}",lambda _,kind=kind: crab_material(kind,source))
    builders["skipper"] = ("M_Skipper", lambda name: pbr(name,baked_maps(source,"skipper"),arm=True,skin=True))
    for atlas in ATLASES:
        builders["pirate" + atlas.lower()] = (f"M_Sirens{atlas}", lambda _, atlas=atlas: pirate_finish(source, atlas))
    for part in ("granite", "iron", "render", "rock", "slate", "trim", "wood", "brass"):
        builders[f"station_{part}"] = (f"M_Station{part.title()}", lambda _, part=part: station_finish(source, part))
    refresh = set(os.environ.get("SAILING_REBUILD_MATERIALS", "").split(","))
    result = {}
    for role, (name, build) in builders.items():
        path = f"{ROOT}/Materials/{name}"
        result[role] = build(name) if role in refresh or not ASSETS.does_asset_exist(path) else ASSETS.load_asset(path)
    nanite = unreal.MaterialUsage.MATUSAGE_NANITE
    instances = unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES
    for role in ("ground", "leaves", "bark", "canopy", "rock", "boulder", "volcano", "dune_grass", "sea_grass", "reef_coral"):
        asset = result[role]
        required = (nanite, instances) if role in ("ground", "boulder", "leaves", "bark", "canopy", "dune_grass", "sea_grass", "reef_coral") else (nanite,)
        missing = [usage for usage in required if not EDIT.has_material_usage(asset, usage)]
        if missing:
            for usage in missing:
                EDIT.set_material_usage(asset, usage)
            save(asset)
    return result
