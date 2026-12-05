"""Restore the missing Character Creator head tile in the retained jacket atlas."""

from pathlib import Path
import sys

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from meridian_skin_atlas import finish, fit_pixels, write_image


def repair(source, directory):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(source))
    color, normal, *_ = finish(bpy.data.materials['Std_Skin_Head'])
    if not color or not normal:
        raise RuntimeError('The supplied compatible head needs color and normal textures')
    tile, margin = 768, 12
    for suffix, texture, srgb in (('BaseColor', color, True), ('Normal', normal, False)):
        name = 'Jacket_' + suffix
        path = directory/(name + '.png')
        atlas = bpy.data.images.load(str(path))
        width, height = atlas.size
        if (width, height) != (4096, 4096):
            raise RuntimeError('The jacket UV atlas layout changed')
        atlas.colorspace_settings.name = 'sRGB' if srgb else 'Non-Color'
        pixels = np.empty((height, width, 4), dtype=np.float32)
        atlas.pixels.foreach_get(pixels.ravel())
        patch = fit_pixels(texture, tile-2*margin, tile-2*margin)
        # The face samples the first column of the second UV row.
        pixels[tile:tile*2, :tile] = np.pad(patch, ((margin, margin), (margin, margin), (0, 0)), mode='edge')
        write_image(name+'_repaired', path, pixels, srgb)


if __name__ == '__main__':
    repair(*map(Path, sys.argv[sys.argv.index('--')+1:]))
