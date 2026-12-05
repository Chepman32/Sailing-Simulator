"""Import the trimmed Bruce sequence and bind its authored surface maps."""

import json
import os
from pathlib import Path
import sys

import unreal as u

sys.path.insert(0,str(Path(__file__).resolve().parent))
import coastal_materials as m
from import_meridian_people import LIB, TOOLS, asset_task, save


def install(folder):
    target='/Game/MegaIsland/People/Performers'
    for name, sources in json.loads((folder/'materials.json').read_text()).items():
        path=f'{target}/{name}'
        surface=LIB.load_asset(path) if LIB.does_asset_exist(path) else TOOLS.create_asset(name,target,u.Material,u.MaterialFactoryNew())
        edit=u.MaterialEditingLibrary
        edit.delete_all_material_expressions(surface)
        maps={}
        for kind, file in sources.items():
            task=asset_task(folder/file,target,Path(file).stem)
            TOOLS.import_asset_tasks([task])
            texture=next((a for a in task.get_objects() if isinstance(a,u.Texture2D)),None)
            if not texture:
                raise ValueError(file)
            if kind=='Normal':
                texture.set_editor_property('srgb',False)
                texture.set_editor_property('compression_settings',u.TextureCompressionSettings.TC_NORMALMAP)
                texture.set_editor_property('flip_green_channel',True)
            save(texture)
            maps[kind.lower()]=texture
        nodes=m.texture_nodes(surface,maps)
        color=nodes.get('color') or m.expression(surface,u.MaterialExpressionConstant3Vector,
                                                constant=u.LinearColor(.011,.021,.027,1.))
        m.assign(color,m.PROP.MP_BASE_COLOR)
        if 'normal' in nodes:
            m.assign(nodes['normal'],m.PROP.MP_NORMAL)
        m.assign(m.number(surface,.34 if name=='BruceGlasses' else .67),m.PROP.MP_ROUGHNESS)
        edit.set_material_usage(surface,u.MaterialUsage.MATUSAGE_GEOMETRY_CACHE)
        edit.recompile_material(surface)
        save(surface)

    options=u.AbcImportSettings()
    options.set_editor_property('import_type',u.AlembicImportType.GEOMETRY_CACHE)
    options.set_editor_property('sampling_settings',u.AbcSamplingSettings(skip_empty=True))
    options.set_editor_property('material_settings',u.AbcMaterialSettings(find_materials=True,create_materials=False))
    settings=options.get_editor_property('geometry_cache_settings')
    settings.set_editor_property('apply_constant_topology_optimizations',True)
    options.set_editor_property('geometry_cache_settings',settings)
    task=asset_task(folder/'Bruce.abc',target,'Bruce')
    task.set_editor_property('options',options)
    TOOLS.import_asset_tasks([task])
    cache=next((a for a in task.get_objects() if isinstance(a,u.GeometryCache)),None)
    if not cache or cache.get_name()!='Bruce':
        raise ValueError('Missing Bruce geometry sequence')
    materials=cache.get_editor_property('materials')
    if not materials or any(not material or not material.get_name().startswith('Bruce') for material in materials):
        raise ValueError(f'Missing Bruce surfaces: {materials}')
    save(cache)
    u.log('BRUCE PERFORMANCE READY '+str([material.get_name() for material in materials]))


if __name__=='__main__':
    install(Path(os.environ['SAILING_BRUCE_BAKE']))
