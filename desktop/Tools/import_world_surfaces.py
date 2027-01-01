"""Import, connect and verify the desktop world's 4K surface library in Unreal Editor."""

import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

import unreal

sys.path.insert(0,str(Path(__file__).resolve().parent))
import coastal_materials as mat
import world_surfaces as surfaces
from world_surface_bindings import GLASS, LEATHER, PAINT, RUBBER, STEEL, STREETS, finish_for

ASSETS = unreal.EditorAssetLibrary
EDIT = unreal.MaterialEditingLibrary
DESKTOP = Path(__file__).resolve().parents[1]
JET_ROOT = "/Game/Coastal/Meshes/JetSkis"
JET_MASTERS = surfaces.ROOT + "/JetSkis"


def save(asset):
    if not ASSETS.save_loaded_asset(asset,only_if_is_dirty=False):
        raise RuntimeError(f"Could not save {asset.get_path_name()}")


def import_maps():
    for source, data in surfaces.catalogue().items():
        for role, channel in data["maps"].items():
            path = surfaces.SOURCE/source/channel["file"]
            if hashlib.sha256(path.read_bytes()).hexdigest() != channel["sha256"]:
                raise RuntimeError(f"Source checksum mismatch for {path}")
            if min(channel["pixels"]) < 4096:
                raise RuntimeError(f"Too few source pixels for {path}")
            folder = f"{surfaces.ROOT}/{source}"
            target = folder + "/" + role
            tex = ASSETS.load_asset(target) if ASSETS.does_asset_exist(target) else None
            if tex and ASSETS.get_metadata_tag(tex,"WorldSurfaceSource") == channel["sha256"]:
                continue
            if channel["pixels"] != [4096,4096]:
                # Several scans have a slightly rectangular native tile. Fit the complete repeat
                # into a power-of-two texture so cooking can build a full streamable mip chain.
                baked = DESKTOP/"Saved/WorldSurfaces"/source/(role+".png")
                baked.parent.mkdir(parents=True,exist_ok=True)
                ffmpeg = shutil.which("ffmpeg") or "/opt/homebrew/bin/ffmpeg"
                subprocess.run([ffmpeg,"-v","error","-y","-i",str(path),"-vf","scale=4096:4096:flags=lanczos",
                                "-frames:v","1","-pix_fmt","rgb24",str(baked)],check=True)
                path = baked
            task = unreal.AssetImportTask()
            for k,v in dict(filename=str(path),destination_path=folder,automated=True,save=False,
                            replace_existing=bool(tex)).items():
                task.set_editor_property(k,v)
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            tex = ASSETS.load_asset(target)
            if not isinstance(tex,unreal.Texture2D):
                raise RuntimeError(f"Import failed for {target}")
            compression = unreal.TextureCompressionSettings
            setting = {"color":compression.TC_DEFAULT,"surface":compression.TC_MASKS,
                       "normal":compression.TC_NORMALMAP,"height":compression.TC_GRAYSCALE}[role]
            for k,v in dict(compression_settings=setting,srgb=role=="color",max_texture_size=4096,
                            never_stream=False,virtual_texture_streaming=False,lod_bias=0,
                            flip_green_channel=channel["channel"] in ("nor_gl","NormalGL"),
                            mip_gen_settings=unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP).items():
                tex.set_editor_property(k,v)
            ASSETS.set_metadata_tag(tex,"WorldSurfaceSource",channel["sha256"])
            save(tex)
            unreal.log("World surface imported "+target)


def jet_finish(name):
    name = name.lower()
    if "seat" in name or "leather" in name:
        return LEATHER
    if "rubber" in name or name in ("black_001","plasticblack_matt"):
        return RUBBER
    if "metal" in name:
        return STEEL
    if name=="reflect":
        return GLASS
    return PAINT


def jet_skis():
    # Keep the glTF material functions, clearcoat, transforms, overrides and static switches.
    # Derive local copies of the shared parent chain by finish; the shipped engine assets are read-only.
    for path in ASSETS.list_assets(JET_ROOT):
        if "/Materials/" not in path:
            continue
        instance = ASSETS.load_asset(path)
        if not isinstance(instance,unreal.MaterialInstanceConstant):
            continue
        if instance.parent.get_path_name().startswith(JET_MASTERS+"/"):
            continue
        colours = EDIT.get_texture_parameter_names(instance)
        if any(isinstance(tex,unreal.Texture2D) and tex.blueprint_get_size_x()>=4096
               for tex in (EDIT.get_material_instance_texture_parameter_value(instance,p) for p in colours)):
            continue
        finish = jet_finish(instance.get_name())
        parent = instance.parent
        if not isinstance(parent,unreal.MaterialInstanceConstant) or not isinstance(parent.parent,unreal.Material):
            raise RuntimeError(f"Unexpected glTF material inheritance in {path}")
        master = parent.parent
        target = f"{JET_MASTERS}/{master.get_name()}_{finish.source}"
        if not ASSETS.does_asset_exist(target):
            derived = ASSETS.duplicate_asset(master.get_path_name(),target)
            surfaces.detail(derived,finish)
            EDIT.recompile_material(derived)
            save(derived)
        mid = f"{JET_MASTERS}/{parent.get_name()}_{finish.source}"
        if not ASSETS.does_asset_exist(mid):
            bridge = ASSETS.duplicate_asset(parent.get_path_name(),mid)
            EDIT.set_material_instance_parent(bridge,ASSETS.load_asset(target))
            EDIT.update_material_instance(bridge)
            save(bridge)
        EDIT.set_material_instance_parent(instance,ASSETS.load_asset(mid))
        EDIT.update_material_instance(instance)
        save(instance)


def city_people():
    # Some legacy FBX skeletal imports retained the slot names but serialized empty interfaces.
    from build_mega_island import bind_people
    for path in ASSETS.list_assets("/Game/MegaIsland/People"):
        data = ASSETS.find_asset_data(path)
        if str(data.asset_class_path.asset_name) == "SkeletalMesh":
            mesh = ASSETS.load_asset(path)
            if bind_people(mesh):
                save(mesh)


def bound_textures(material, *, offshore=False):
    """Walk connected pins, including on commandlets with no GPU shader map."""
    properties = unreal.MaterialProperty
    pending = [EDIT.get_material_property_input_node(material, prop) for prop in
               (properties.MP_BASE_COLOR, properties.MP_NORMAL, properties.MP_ROUGHNESS,
                properties.MP_METALLIC, properties.MP_AMBIENT_OCCLUSION)]
    if offshore:
        pending.extend(EDIT.get_material_property_input_node(material, prop) for prop in
                       (properties.MP_SPECULAR, properties.MP_EMISSIVE_COLOR))
    visited, textures = set(), set()
    while pending:
        node = pending.pop()
        if not node or node.get_path_name() in visited:
            continue
        visited.add(node.get_path_name())
        if isinstance(node, unreal.MaterialExpressionTextureBase):
            texture = node.get_editor_property("texture")
            if texture:
                textures.add(texture.get_path_name())
        inputs = EDIT.get_inputs_for_material_expression(material, node)
        if (offshore and isinstance(node, unreal.MaterialExpressionStaticSwitchParameter) and
                str(node.get_editor_property("parameter_name")) == surfaces.OFFSHORE_SWITCH):
            inputs = inputs[:1]  # The True pin is compiled into the offshore instance.
        pending.extend(inputs)
    return textures


def uses_source(asset, source, inputs=None):
    if inputs is None:
        inputs = bound_textures(asset)
    expected = {surfaces.texture(source, role).get_path_name() for role in surfaces.record(source)["maps"]}
    if source == "blue_whale_skin":
        base = EDIT.get_material_property_input_node(asset,unreal.MaterialProperty.MP_BASE_COLOR)
        pigment = ASSETS.load_asset("/Game/Coastal/Textures/bluewhale_diff")
        return (isinstance(base,unreal.MaterialExpressionTextureSample) and pigment and base.texture == pigment
                and {path for path in inputs if path.startswith(surfaces.ROOT+"/")} == expected)
    return expected.issubset(inputs)


def specimen_materials():
    from import_coastal_finds import finish
    source = DESKTOP / "Saved/CoastalSources"
    folder = "/Game/Coastal/Materials"
    builders = {"DolphinSkin": lambda: mat.dolphin_skin("M_DolphinSkin", source),
                "BlueWhale": lambda: mat.blue_whale_skin(source), "ReefShark": lambda: mat.reef_shark_skin(source)}
    for kind in ("Blue", "Red"):
        builders["Crab"+kind] = lambda kind=kind: mat.crab_material(kind, source)
    for name in ("FindDriftwood", "FindNacre", "FindPearl", "FindPearlShell", "FindPendant", "FindResin", "FindSalt"):
        builders[name] = lambda name=name: finish(source, name)
    for name, build in builders.items():
        path = f"{folder}/M_{name}"
        if ASSETS.does_asset_exist(path):
            expected = "dead_quiver_branch_02" if name=="FindDriftwood" else finish_for(folder,name).source
            if not uses_source(ASSETS.load_asset(path), expected):
                build()


def apply_materials():
    from build_mega_island import finish, island_ground, material, street_surface
    if ASSETS.does_asset_exist("/Game/MegaIsland/Materials/M_Ground"):
        for path in ASSETS.list_assets("/Game/MegaIsland/Textures"):
            tex = ASSETS.load_asset(path)
            if isinstance(tex,unreal.Texture2D) and tex.max_texture_size==1024 and max(tex.blueprint_get_size_x(),tex.blueprint_get_size_y())>1024:
                tex.set_editor_property("max_texture_size",4096)
                save(tex)
        for name, source in STREETS.items():
            existing = ASSETS.load_asset("/Game/MegaIsland/Materials/M_"+name)
            if existing and uses_source(existing,source):
                continue
            asset = material("M_"+name)
            street_surface(asset,name,surfaces.position(asset))
            finish(asset)
        ground = ASSETS.load_asset("/Game/MegaIsland/Materials/M_Ground")
        if not all(uses_source(ground,source) for source in ("grass_ground","rock_face","aerial_beach_01")):
            island_ground()
        city_people()
    specimen_materials()
    for name in ("CoastalGround", "Boulder"):
        asset = ASSETS.load_asset("/Game/Coastal/Materials/M_"+name)
        if not asset.get_editor_property("used_with_instanced_static_meshes"):
            EDIT.set_material_usage(asset, unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
            EDIT.recompile_material(asset)
            save(asset)
    touched = 0
    for folder in ("/Game/Coastal/Materials","/Game/Materials","/Game/MegaIsland/Materials"):
        for path in ASSETS.list_assets(folder):
            name = str(path).rsplit(".",1)[-1].removeprefix("M_")
            if finish_for(folder,name):
                asset = ASSETS.load_asset(path)
                if surfaces.apply(asset):
                    EDIT.recompile_material(asset)
                    save(asset)
                    touched += 1
    jet_skis()
    unreal.log(f"World surface layers applied to {touched} materials")


def verify_coastal_lighting():
    """Check the lighting inputs that are independent of the generic finish table."""
    model = unreal.MaterialShadingModel
    props = unreal.MaterialProperty
    for name, shading in (("CoastalAir", model.MSM_DEFAULT_LIT), ("StormSpindrift", model.MSM_DEFAULT_LIT),
                          ("CoastalPane", model.MSM_THIN_TRANSLUCENT)):
        surface = ASSETS.load_asset("/Game/Coastal/Materials/M_" + name)
        if (not surface or surface.get_editor_property("shading_model") != shading
                or surface.get_editor_property("blend_mode") != unreal.BlendMode.BLEND_TRANSLUCENT
                or surface.get_editor_property("translucency_lighting_mode") !=
                   unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING
                or not EDIT.get_material_property_input_node(surface, props.MP_OPACITY)
                or EDIT.get_material_property_input_node(surface, props.MP_EMISSIVE_COLOR)):
            raise RuntimeError(f"Missing lit transparency or unexpected self-illumination on {name}")
    rock = ASSETS.load_asset("/Game/Coastal/Materials/M_TidalRock")
    if not rock or not rock.get_editor_property("used_with_instanced_static_meshes"):
        raise RuntimeError("Tidal rock must support instanced ground cover")
    for name, source in (("CoconutPalm_0","palm_tree_bark"), ("CoastalPane","SurfaceImperfections003"),
                         ("IslandTree02_0","palm_tree_bark"), ("IslandTree02_2","palm_tree_bark"),
                         ("JacarandaTree_0","palm_tree_bark"), ("JacarandaTree_1","palm_tree_bark"),
                         ("CoastalGround","grass_ground")):
        asset = ASSETS.load_asset("/Game/Coastal/Materials/M_" + name)
        if not asset or not uses_source(asset,source):
            raise RuntimeError(f"Missing {source} maps on {name}")
    grid = ASSETS.load_asset("/Game/Coastal/Textures/T_GroveFloor")
    ground = ASSETS.load_asset("/Game/Coastal/Materials/M_CoastalGround")
    if not grid or grid.get_editor_property("srgb") or grid.get_path_name() not in bound_textures(ground):
        raise RuntimeError("Coastal ground must use the linear tree influence grid")
    bed = ASSETS.load_asset("/Game/Coastal/Materials/MI_OffshoreSediment")
    if (not bed or bed.get_editor_property("parent") != ground or
            EDIT.get_material_default_static_switch_parameter_value(ground, surfaces.OFFSHORE_SWITCH) or
            not EDIT.get_material_instance_static_switch_parameter_value(bed, surfaces.OFFSHORE_SWITCH)):
        raise RuntimeError("The sediment switch must be active only on the offshore instance")
    overrides = bed.get_editor_property("base_property_overrides")
    if (ground.get_editor_property("shading_model") != unreal.MaterialShadingModel.MSM_CLEAR_COAT or
            not overrides.get_editor_property("override_shading_model") or
            overrides.get_editor_property("shading_model") != unreal.MaterialShadingModel.MSM_DEFAULT_LIT):
        raise RuntimeError("Keep clear coat across the whole beach and default lighting on the deep bed")
    expected = {surfaces.texture(name, role).get_path_name()
                for name, roles in (("aerial_beach_01", ("color", "normal")),
                                    ("coral_ground_02", ("color", "normal", "surface")))
                for role in roles}
    if bound_textures(ground, offshore=True) != expected:
        raise RuntimeError("The offshore material must use only the five sediment maps")
    unreal.log("Verified offshore material parent, switch and five sediment maps")
    unreal.log("Verified particle lighting, glass transmission, bark and ground layers")


def verify():
    verify_coastal_lighting()
    compression = unreal.TextureCompressionSettings
    by_role = {"normal":compression.TC_NORMALMAP, "surface":compression.TC_MASKS,
               "color":compression.TC_DEFAULT, "height":compression.TC_GRAYSCALE}
    for source, data in surfaces.catalogue().items():
        for role,channel in data["maps"].items():
            tex = surfaces.texture(source,role)
            if ([tex.blueprint_get_size_x(),tex.blueprint_get_size_y()] != [4096,4096]
                or tex.srgb != (role=="color") or tex.never_stream
                or tex.compression_settings != by_role[role]
                or tex.flip_green_channel != (channel["channel"] in ("nor_gl","NormalGL"))
                or tex.lod_bias != 0 or tex.virtual_texture_streaming
                or tex.get_editor_property("max_texture_size")!=4096
                or ASSETS.get_metadata_tag(tex,"WorldSurfaceSource")!=channel["sha256"]):
                raise RuntimeError(f"Wrong size, import settings or source for {tex.get_path_name()}")
    for name in ("CoastalGround", "Boulder"):
        material = ASSETS.load_asset("/Game/Coastal/Materials/M_"+name)
        if not material.get_editor_property("used_with_instanced_static_meshes"):
            raise RuntimeError(f"No instanced rendering permutation for {material.get_path_name()}")
    # Look up actual texture dependencies from the saved material expression graphs.
    count = 0
    for folder in ("/Game/Coastal/Materials","/Game/Materials","/Game/MegaIsland/Materials",JET_MASTERS):
        for path in ASSETS.list_assets(folder):
            data=ASSETS.find_asset_data(path)
            if str(data.asset_class_path.asset_name)!="Material":
                continue
            name=str(path).rsplit(".",1)[-1].removeprefix("M_")
            finish=finish_for(folder,name)
            if folder=="/Game/Coastal/Materials" and name=="FindDriftwood":
                source="dead_quiver_branch_02"
            elif folder=="/Game/MegaIsland/Materials" and name in STREETS:
                source=STREETS[name]
            elif folder=="/Game/MegaIsland/Materials" and name=="Ground":
                source="grass_ground"
            elif finish:
                source=finish.source
            elif folder==JET_MASTERS:
                source=next(f.source for f in (LEATHER,RUBBER,STEEL,GLASS,PAINT) if name.endswith("_"+f.source))
            else:
                continue
            material=ASSETS.load_asset(path)
            used=bound_textures(material)
            sources = ("grass_ground","rock_face","aerial_beach_01") if name=="Ground" else (source,)
            expected={surfaces.texture(s,k).get_path_name() for s in sources for k in surfaces.record(s)["maps"]}
            if not expected.issubset(used):
                raise RuntimeError(f"Missing bound 4K maps in {path}: {expected-used}")
            if name == "BlueWhale" and not uses_source(material,"blue_whale_skin",used):
                raise RuntimeError(f"Whale skin must use its original colour and only whale detail in {path}")
            count+=1
    vehicles = 0
    for path in ASSETS.list_assets(JET_ROOT):
        if "/Materials/" not in path:
            continue
        instance = ASSETS.load_asset(path)
        if not isinstance(instance,unreal.MaterialInstanceConstant):
            continue
        if instance.parent.get_path_name().startswith(JET_MASTERS+"/"):
            if not uses_source(instance.parent.parent,jet_finish(instance.get_name()).source):
                raise RuntimeError(f"Unbound hull or fitting in {path}")
            vehicles += 1
        elif not any(isinstance(t,unreal.Texture2D) and t.blueprint_get_size_x()>=4096
                     for t in (EDIT.get_material_instance_texture_parameter_value(instance,p)
                               for p in EDIT.get_texture_parameter_names(instance))):
            raise RuntimeError(f"Missing surface on {path}")
    from build_mega_island import people_surface_path
    for path in ASSETS.list_assets("/Game/MegaIsland/People"):
        if str(ASSETS.find_asset_data(path).asset_class_path.asset_name)=="SkeletalMesh":
            mesh=ASSETS.load_asset(path)
            for slot in mesh.get_editor_property("materials"):
                expected=people_surface_path(mesh,slot)
                if not slot.material_interface or slot.material_interface.get_path_name().split(".")[0]!=expected:
                    raise RuntimeError(f"Unbound {slot.material_slot_name} on {path}, expected {expected}")
    for path in ASSETS.list_assets("/Game/MegaIsland/Terrain"):
        mesh = ASSETS.load_asset(path)
        if isinstance(mesh,unreal.StaticMesh) and mesh.get_material(0) != ASSETS.load_asset("/Game/MegaIsland/Materials/M_Ground"):
            raise RuntimeError(f"Unbound terrain at {path}")
    unreal.log(f"World surface verification passed for {count} material graphs and {vehicles} jet-ski instances")


if __name__ == "__main__":
    task=os.environ.get("SAILING_WORLD_SURFACES","all")
    if task in ("all","textures"):
        import_maps()
    if task in ("all","materials"):
        apply_materials()
    if task == "people":
        city_people()
    if task in ("all","materials","people","verify"):
        verify()
    unreal.log("World surface task complete: "+task)
