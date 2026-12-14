"""Rasterise tree influence on leaf litter from the planted Coral Pass level."""

import math
import os
from pathlib import Path
import struct
import sys
import zlib

import unreal

sys.path.insert(0, str(Path(__file__).resolve().parent))
import coastal_materials as coast


def rasterize():
    width, height = coast.GROVE_GRID
    left, bottom, spacing = coast.GROVE_METRES
    field = bytearray(width * height)
    count = 0
    # A broad footprint for organic matter, with a higher value around
    # the stem. This field contains no light direction or baked shadows.
    for actor in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if not isinstance(actor, unreal.SailingGrove):
            continue
        trees = actor.get_component_by_class(unreal.InstancedStaticMeshComponent)
        mesh = trees.static_mesh.get_name() if trees and trees.static_mesh else ""
        if mesh not in ("SM_CoconutPalm", "SM_IslandTree02", "SM_JacarandaTree"):
            continue
        palm = mesh == "SM_CoconutPalm"
        for i in range(trees.get_instance_count()):
            pose = trees.get_instance_transform(i, True)
            p = pose.translation
            x = (.01 * p.x - left) / spacing - .5
            y = (.01 * p.y - bottom) / spacing - .5
            if not (0 <= x < width and 0 <= y < height):
                continue  # The volcano uses a separate ground material.
            count += 1
            radius = (2.35 if palm else 5.4) * pose.scale3d.x / spacing
            for row in range(max(0, math.floor(y-radius)), min(height, math.ceil(y+radius)+1)):
                for column in range(max(0, math.floor(x-radius)), min(width, math.ceil(x+radius)+1)):
                    d2 = (column-x)**2 + (row-y)**2
                    falloff = max(0., 1. - d2 / (radius * radius))
                    litter = (.51 if palm else .84) * falloff**2
                    stem = math.exp(-d2 * spacing**2 / .48)
                    index = row * width + column
                    field[index] = max(field[index], round(255 * (litter + (1.-litter)*stem)))
    if not count:
        raise RuntimeError("No planted trees in the active Coral Pass level")
    unreal.log(f"Surveyed {count} trees for the forest floor")
    return field


def write_grid(path, field):
    # Linear single-channel data. An unfiltered scanline keeps the exact R8 values.
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    width, height = coast.GROVE_GRID
    header = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    rows = b"".join(b"\x00" + field[i:i+width] for i in range(0, len(field), width))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                     chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    if not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level("/Game/Maps/CoralPass"):
        raise RuntimeError("Cannot read the Coral Pass tree locations")
    source = Path(__file__).resolve().parents[1] / "Saved/CoastalSources"
    source.mkdir(exist_ok=True, parents=True)
    write_grid(source / f"{coast.GROVE_TEXTURE}.png", rasterize())
    os.environ["SAILING_REIMPORT_TEXTURES"] = coast.GROVE_TEXTURE
    coast.import_texture(source, coast.GROVE_TEXTURE, "height")
    coast.ground(coast.import_textures(source), coast.forest_floor_maps(source))
