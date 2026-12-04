"""Pack the supplied resident finishes into one opaque and one masked section per person."""

import math

import bpy
import numpy as np


def image_node(socket):
    for link in socket.links:
        node = link.from_node
        if node.type == 'TEX_IMAGE':
            return node
        if node.type in {'NORMAL_MAP', 'BUMP', 'HUE_SAT', 'BRIGHTCONTRAST'}:
            for pin in node.inputs:
                if texture := image_node(pin):
                    return texture
    return None


def uv_transform(texture):
    if texture:
        for link in texture.inputs['Vector'].links:
            mapping=link.from_node
            if mapping.type=='MAPPING' and mapping.vector_type=='POINT':
                return tuple(mapping.inputs['Location'].default_value[:2])+tuple(mapping.inputs['Scale'].default_value[:2])
    return (0.,0.,1.,1.)


def finish(material):
    nodes = material.node_tree.nodes if material.use_nodes else ()
    shader = next((node for node in nodes if node.type=='BSDF_PRINCIPLED'), None)
    if shader is None:
        # The photogrammetry GLB authors its color as an unlit emission texture.
        color = next((node.image for node in nodes if node.type=='TEX_IMAGE' and node.image), None)
        tint = (1., 1., 1., 1.) if color else tuple(material.diffuse_color)
        return color, None, tint, .66, .0, False, (0.,0.,1.,1.)
    inputs = shader.inputs
    color_node = image_node(inputs['Base Color'])
    normal_node = image_node(inputs['Normal'])
    color = color_node.image if color_node else None
    normal = normal_node.image if normal_node else None
    tint = (1., 1., 1., 1.) if color else tuple(inputs['Base Color'].default_value)
    rough = min(.90, max(.23, inputs['Roughness'].default_value))
    metal = inputs['Metallic'].default_value
    mask = bool(inputs['Alpha'].links) and any(word in material.name.lower() for word in ('hair', 'scalp', 'lash'))
    return color, normal, tint, rough, metal, mask, uv_transform(color_node or normal_node)


def fit_pixels(image, width, height):
    copy = image.copy()
    copy.scale(width, height)
    pixels = np.empty(width*height*4, dtype=np.float32)
    copy.pixels.foreach_get(pixels)
    bpy.data.images.remove(copy)
    return pixels.reshape(height, width, 4)


def write_image(name, path, pixels, srgb):
    height, width = pixels.shape[:2]
    image = bpy.data.images.new(name, width, height, alpha=True)
    image.colorspace_settings.name = 'sRGB' if srgb else 'Non-Color'
    image.pixels.foreach_set(pixels.ravel())
    image.filepath_raw = str(path)
    image.file_format = 'PNG'
    image.save()
    return image


def pack(mesh, name, output):
    materials = list(mesh.materials)
    finishes = [finish(material) for material in materials]
    sources = list(dict.fromkeys(row[:3] for row in finishes))
    tile = 2048 if len(sources)<=4 else 1024 if len(sources)<=16 else 768
    if len(sources)==1 and sources[0][0] and min(sources[0][0].size)>=4096:
        tile = 4096
    columns = math.ceil(math.sqrt(len(sources)))
    side = 2**math.ceil(math.log2(columns*tile))
    margin = 12
    block = tile-2*margin
    albedo = np.ones((side, side, 4), dtype=np.float32)
    normal_map = np.full_like(albedo, (.5, .5, 1., 1.)) if any(row[1] for row in finishes) else None
    slots = {}
    for i, source in enumerate(sources):
        color, normal, tint = source
        x, y = i%columns*tile, i//columns*tile
        slots[source] = (x+margin, y+margin)
        sample = fit_pixels(color, block, block) if color else np.broadcast_to(tint, (block, block, 4))
        albedo[y:y+tile, x:x+tile] = np.pad(sample, ((margin,margin),(margin,margin),(0,0)), mode='edge')
        if normal:
            sample = fit_pixels(normal, block, block)
            normal_map[y:y+tile, x:x+tile] = np.pad(sample, ((margin,margin),(margin,margin),(0,0)), mode='edge')
    flags = [False, True] if any(row[5] for row in finishes) else [False]
    albedo_image = write_image(name+'_BaseColor', output/f'{name}_BaseColor.png', albedo, True)
    normal_image = write_image(name+'_Normal', output/f'{name}_Normal.png', normal_map, False) if normal_map is not None else None
    paint = mesh.color_attributes.new(name='Surface', type='BYTE_COLOR', domain='CORNER')
    for poly in mesh.polygons:
        row = finishes[poly.material_index]
        x, y = slots[row[:3]]
        rough, metal, mask, (offset_u,offset_v,scale_u,scale_v) = row[3:]
        for loop in poly.loop_indices:
            uv = mesh.uv_layers.active.data[loop].uv
            uv.x = (x+block*min(1.,max(0.,uv.x*scale_u+offset_u)))/side
            uv.y = (y+block*min(1.,max(0.,uv.y*scale_v+offset_v)))/side
            paint.data[loop].color = (rough,metal,.5,1.)
        poly.material_index = flags.index(mask)
    # Clearing material slots resets polygon indices in Blender.
    indices = [poly.material_index for poly in mesh.polygons]
    mesh.materials.clear()
    for mask in flags:
        material = bpy.data.materials.new(name+'Hair' if mask else name+'Clothes')
        material.use_nodes = True
        nodes, links = material.node_tree.nodes, material.node_tree.links
        shader = nodes.get('Principled BSDF')
        shader.inputs['Roughness'].default_value = .58
        texture = nodes.new('ShaderNodeTexImage')
        texture.image = albedo_image
        links.new(texture.outputs['Color'], shader.inputs['Base Color'])
        if mask:
            links.new(texture.outputs['Alpha'], shader.inputs['Alpha'])
        if normal_image:
            detail = nodes.new('ShaderNodeTexImage')
            detail.image = normal_image
            normal = nodes.new('ShaderNodeNormalMap')
            links.new(detail.outputs['Color'], normal.inputs['Color'])
            links.new(normal.outputs['Normal'], shader.inputs['Normal'])
        mesh.materials.append(material)
    for poly, index in zip(mesh.polygons, indices):
        poly.material_index=index
    return {'normal':normal_image is not None,'masked':len(flags)==2}
