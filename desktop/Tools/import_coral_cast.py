"""Import the fitted harbour animal and the authored recovery and idle clips."""

from pathlib import Path
import sys

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
from import_meridian_people import ROOT, LIB, TOOLS, asset_task, finish, import_human_mesh, import_texture, save


def import_clip(file, folder, name, skeleton):
    task = asset_task(file, folder, name)
    task.set_editor_property('factory', u.FbxFactory())
    ui = u.FbxImportUI()
    for key, value in dict(import_as_skeletal=True, import_mesh=False, import_animations=True,
                           import_materials=False, import_textures=False, skeleton=skeleton,
                           automated_import_should_detect_type=False,
                           mesh_type_to_import=u.FBXImportType.FBXIT_ANIMATION).items():
        ui.set_editor_property(key, value)
    ui.anim_sequence_import_data.set_editor_property('convert_scene', True)
    task.set_editor_property('options', ui)
    TOOLS.import_asset_tasks([task])
    sequence = next((obj for obj in task.get_objects() if isinstance(obj, u.AnimSequence)), None)
    if not sequence or sequence.get_editor_property('skeleton') != skeleton:
        raise RuntimeError(f'No compatible animation imported from {file}')
    if sequence.get_name() != name and not LIB.rename_loaded_asset(sequence, f'{folder}/{name}'):
        raise RuntimeError(f'Could not assign animation package name {name}')
    save(sequence)
    return sequence


def main():
    u.SystemLibrary.execute_console_command(None, 'Interchange.FeatureFlags.Import.FBX 0')
    work = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_dir())).resolve()/'Saved/MegaIsland'
    folder = '/Game/MegaIsland/People/Fauna'
    dog = import_human_mesh(work/'Beagle.fbx', folder, 'SK_Beagle', physics_body=False)
    colors = import_texture('Beagle', 'BaseColor', work)
    normals = import_texture('Beagle', 'Normal', work)
    surface = finish('Beagle', colors, normals, False)
    slots = dog.get_editor_property('materials')
    for index,slot in enumerate(slots):
        slot.set_editor_property('material_interface', surface)
        slots[index]=slot
    dog.set_editor_property('materials', slots)
    skeleton = dog.get_editor_property('skeleton')
    dog.set_editor_property('physics_asset',None)
    save(skeleton)
    save(dog)
    for animation in ('Walk', 'Idle', 'Run'):
        import_clip(work/f'Beagle_{animation}.fbx', folder, f'A_Beagle_{animation}', skeleton)
    base = LIB.load_asset(ROOT+'/SK_StreetBase_Skeleton')
    for action in ('Collapse', 'Stand'):
        import_clip(work/f'Skipper_{action}.fbx', '/Game/MegaIsland/People/Skipper', f'A_{action}', base)
    rocketbox = LIB.load_asset(ROOT+'/SK_StreetRocketbox_Skeleton')
    import_clip(work/'Rocketbox_Idle.fbx', '/Game/MegaIsland/People/Motion/StreetRocketbox/Wait', 'A_Wait_01', rocketbox)
    u.log('CORAL CAST ANIMATIONS READY')


if __name__ == '__main__':
    main()
