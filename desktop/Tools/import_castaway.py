"""Import the wreck survivor with his original colour, normal and material maps."""
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import coastal_materials as mat
from import_meridian_people import import_human_mesh, save


def main():
    source = Path(__file__).resolve().parents[1] / "Saved/CoastalSources"
    u.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.FBX 0")
    skeleton = u.load_asset("/Game/MegaIsland/People/Street/SK_StreetBase_Skeleton")
    if not skeleton:
        raise RuntimeError("Missing the base human animation skeleton")
    mesh = import_human_mesh(source / "Castaway.fbx", "/Game/Coastal/People", "SK_Castaway", skeleton)
    if mesh.skeleton != skeleton:
        raise RuntimeError("The castaway cannot play the standing performances")
    finish = mat.material("M_Castaway", two_sided=True)
    textures = {key: mat.import_texture(source, f"Castaway_{suffix}", semantic)
                for key, suffix, semantic in (("color","Color","color"), ("normal","Normal","normal"),
                                              ("roughness","Surface","linear"))}
    textures["normal"].set_editor_property("flip_green_channel", True)
    save(textures["normal"])
    nodes = mat.texture_nodes(finish, textures)
    mat.assign(nodes["color"], mat.PROP.MP_BASE_COLOR)
    mat.assign(nodes["normal"], mat.PROP.MP_NORMAL)
    mat.assign(nodes["roughness"], mat.PROP.MP_ROUGHNESS, "G")
    mat.assign(nodes["roughness"], mat.PROP.MP_METALLIC, "B")
    mat.EDIT.set_material_usage(finish, u.MaterialUsage.MATUSAGE_SKELETAL_MESH)
    mat.save(finish)
    slots = mesh.get_editor_property("materials")
    for index, slot in enumerate(slots):
        slot.set_editor_property("material_interface", finish)
        slots[index] = slot
    mesh.set_editor_property("materials", slots)
    if not slots or mesh.get_editor_property("materials")[0].get_editor_property("material_interface") != finish:
        raise RuntimeError("The castaway mesh did not retain its original surface material")
    if not u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem).regenerate_lod(mesh, 4):
        raise RuntimeError("Could not build the castaway's distance levels")
    physics = mesh.get_editor_property("physics_asset")
    mesh.set_editor_property("shadow_physics_asset", physics)
    save(physics)
    save(mesh)


if __name__ == "__main__":
    main()
