"""Rebuild glazing only and verify the actual material bindings on every high-rise."""
import json
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0,str(Path(__file__).resolve().parent))
import build_mega_island as city
from meridian_facades import BAYS
from meridian_skyline import towers


def existing_texture(file,kind):
    path=f'{city.ROOT}/Textures/{Path(file).stem}'
    texture=city.ASSETS.load_asset(path)
    if not texture or texture.get_editor_property('srgb')!=(kind=='color'):
        raise RuntimeError(f'Missing or incorrectly encoded {kind} map {path}')
    return texture


def audit():
    layout=json.loads((Path(__file__).parent/'data/MegaIslandLayout.json').read_text())
    models=json.loads((city.WORK/'skyline.json').read_text())
    if set(models)!=set(towers(layout)):
        raise ValueError('The source manifest does not match the high-rise library')
    for name,model in models.items():
        mesh=city.ASSETS.load_asset(f'{city.ROOT}/Meshes/SM_{name}')
        actual={mesh.get_material(i).get_name() for i in range(len(mesh.get_editor_property('static_materials')))}
        glass=set()
        for key,desc in model['materials'].items():
            if name=='Sky_Twisted' and key=='sky_curtain_green':
                key='sky_curtain_aqua'
            if (desc.get('finish') in {'alpha_glass','blue_atlas','roughness_glass','glass'} or
                    key.removeprefix('sky_') in BAYS or key in {'sky_lobby_glass','sky_balustrade'}):
                glass.add('M_'+key)
                surface=city.skyline_material(key,desc,existing_texture)
                for prop in (city.PROP.MP_BASE_COLOR,city.PROP.MP_ROUGHNESS,city.PROP.MP_SPECULAR):
                    if not city.EDIT.get_material_property_input_node(surface,prop):
                        raise RuntimeError(f'{name} {key} missing {prop}')
        if not glass or not glass.issubset(actual):
            raise RuntimeError(f'{name} missing glass {glass-actual}, bound slots {actual}')
        u.log(f'Glazing verified {name} {len(actual)} materials: {sorted(glass)}')


if __name__=='__main__':
    audit()
