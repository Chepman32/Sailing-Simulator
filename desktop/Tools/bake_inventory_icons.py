"""Render the equipment and cargo sheets from textured meshes under one light rig."""

from pathlib import Path
import math
import sys
import tempfile

import bpy
from mathutils import Matrix, Vector
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from coastal_geometry import OUT, clear_scene


DESKTOP = Path(__file__).resolve().parents[1]
SOURCES = DESKTOP.parent / "assets" / "coastal-finds"
MAPS = OUT / "model_maps"
TINTS = {
    "FindSailcloth": (.67,.59,.45), "FindKelp": (.23,.30,.085), "FindResin": (.57,.153,.018),
    "FindWire": (.42,.17,.057), "FindSeaGlass": (.045,.34,.25), "FindNacre": (.72,.68,.65),
    "FindToken": (.48,.48,.45),
}
COLOURS = {
    "FindCoirStrands": (.21,.092,.029), "FindSalt": (.73,.76,.74), "FindCylinder": (.085,.25,.29),
    "FindCylinderRubber": (.022,.034,.036), "FindCylinderValve": (.41,.35,.21), "FindPearl": (.041,.061,.076),
}


def material(name, colour=None, roughness=.48, metal=0., albedo=None, normal=None):
    value = bpy.data.materials.new(name)
    value.use_nodes = True
    nodes, links = value.node_tree.nodes, value.node_tree.links
    surface = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
    surface.inputs["Roughness"].default_value = roughness
    surface.inputs["Metallic"].default_value = metal
    if colour:
        surface.inputs["Base Color"].default_value = (*colour,1.)
    if albedo:
        sample = nodes.new("ShaderNodeTexImage")
        sample.image = bpy.data.images.load(str(albedo), check_existing=True)
        pigment = sample.outputs["Color"]
        if colour:
            shade = nodes.new("ShaderNodeRGBToBW")
            links.new(pigment, shade.inputs["Color"])
            mix = nodes.new("ShaderNodeMapRange")
            links.new(shade.outputs[0], mix.inputs["Value"])
            mix.inputs["To Min"].default_value = .46
            mix.inputs["To Max"].default_value = 1.35
            tint = nodes.new("ShaderNodeVectorMath")
            tint.operation = "SCALE"
            tint.inputs[0].default_value = colour
            links.new(mix.outputs[0], tint.inputs["Scale"])
            pigment = tint.outputs[0]
        links.new(pigment, surface.inputs["Base Color"])
    if normal:
        relief = nodes.new("ShaderNodeTexImage")
        relief.image = bpy.data.images.load(str(normal), check_existing=True)
        relief.image.colorspace_settings.name = "Non-Color"
        tangent = nodes.new("ShaderNodeNormalMap")
        links.new(relief.outputs["Color"], tangent.inputs["Color"])
        links.new(tangent.outputs[0], surface.inputs["Normal"])
    return value


def imported(path):
    before = set(bpy.context.scene.objects)
    if path.suffix == ".fbx":
        bpy.ops.import_scene.fbx(filepath=str(path))
    else:
        bpy.ops.import_scene.gltf(filepath=str(path))
    return list(set(bpy.context.scene.objects) - before)


def find(name, cylinder_colour=None):
    objects = imported(OUT / f"Find{name}.fbx")
    for obj in objects:
        if obj.type != "MESH":
            continue
        for slot in obj.material_slots:
            name = slot.material.name.split(".")[0]
            color_map = MAPS / f"{name}_diff.png"
            normal_map = MAPS / f"{name}_normal.png"
            tint = cylinder_colour if name == "FindCylinder" and cylinder_colour else COLOURS.get(name) or TINTS.get(name)
            metal = .65 if name in ("FindWire","FindToken","FindCylinderValve","FindPendant") else .06
            smooth = .29 if name in ("FindResin","FindSeaGlass","FindPearl") else .55
            slot.material = material(name, tint, smooth, metal,
                                     color_map if color_map.exists() else None, normal_map if normal_map.exists() else None)
    return objects


def coated(path, colour_map, normal_map=None, tint=None):
    objects = imported(path)
    finish = material(path.stem, tint, albedo=colour_map, normal=normal_map)
    for obj in objects:
        if obj.type == "MESH":
            for slot in obj.material_slots:
                slot.material = finish
    return objects


def tone(obj, surface):
    obj.data.materials.append(surface)
    for face in obj.data.polygons:
        face.use_smooth = len(face.vertices) < 8
    return obj


def round_part(radius, height, point, surface, taper=None):
    if taper is None:
        bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=radius, depth=height, location=point)
    else:
        bpy.ops.mesh.primitive_cone_add(vertices=48, radius1=radius, radius2=taper, depth=height, location=point)
    obj = tone(bpy.context.object, surface)
    rim = obj.modifiers.new("Rolled edge", "BEVEL")
    rim.width = min(.035, height * .10)
    rim.segments = 3
    return obj


def flare(colour):
    shell = material("Signal sleeve", colour,.45)
    rubber = material("Cap", (.022,.028,.035),.67)
    metal = material("Collar", (.26,.31,.32),.37,.68)
    label = material("Waterproof label", (.75,.70,.56),.68)
    parts = [round_part(.207, 1.82,(0,0,0),shell), round_part(.214,.28,(0,0,-.97),rubber),
             round_part(.195,.24,(0,0,1.),rubber), round_part(.208,.075,(0,0,.83),metal),
             round_part(.210,.30,(0,0,-.39),label), round_part(.212,.062,(0,0,-.53),metal)]
    tilt = Matrix.Rotation(.76,4,"Y")
    for part in parts:
        part.matrix_world = tilt @ part.matrix_world
    return parts


def cork_float():
    cork = material("Floater cork", (.34,.19,.08),.87)
    paint = material("Float safety band", (.59,.27,.062),.52)
    wood = material("Weathered dowel", (.20,.12,.060),.82)
    return [round_part(.30, .31,(0,0,.37),cork,.24), round_part(.31,.19,(0,0,.13),paint),
            round_part(.225,.32,(0,0,-.13),cork,.31), round_part(.050,1.19,(0,0,.12),wood)]


def ticket():
    paper = material("Pale fibre paper", (.65,.63,.49),.91)
    ink = material("Pass ink", (.053,.21,.22),.86)
    metal = material("Stamped ochre", (.53,.27,.07),.71)
    bpy.ops.mesh.primitive_cube_add(size=1)
    card = tone(bpy.context.object, paper)
    card.scale = (2.10,1.11,.035)
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    bevel = card.modifiers.new("Corners", "BEVEL")
    bevel.width=.03; bevel.segments=4
    objects = [card]
    for index in range(7):
        bpy.ops.mesh.primitive_cube_add(size=1,location=(.63,.092*(index-3),.019))
        rule = tone(bpy.context.object,ink)
        rule.scale = (.023,.046,.003)
        objects.append(rule)
    for label, size, x, y, surface in (("CORAL PASS",.18,-.92,.19,ink),("PASSAGE",.22,-.92,-.10,ink),
                                        ("01",.20,.71,-.11,metal)):
        bpy.ops.object.text_add(location=(x,y,.020))
        part = bpy.context.object
        part.data.body = label; part.data.size = size
        part.data.materials.append(surface); objects.append(part)
    return objects


def point_at(obj, target=Vector((0,0,0))):
    obj.rotation_euler = (target - obj.location).to_track_quat("-Z","Y").to_euler()


def studio():
    clear_scene()
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.resolution_percentage = 100
    scene.world.color = (.26,.26,.26)
    scene.view_settings.view_transform = "AgX"
    for co, power, size in (((0,-4.5,5),510,4.5),((-4,1.8,3.4),440,4),((3,4.5,3.4),520,3)):
        bpy.ops.object.light_add(type="AREA",location=co)
        light = bpy.context.object
        light.data.energy, light.data.size = power, size
        point_at(light)
    bpy.ops.object.camera_add(location=(2.5,-4,5.2))
    camera = bpy.context.object
    camera.data.type, camera.data.ortho_scale = "ORTHO", 3.36
    point_at(camera)
    scene.camera = camera
    return scene


def compose(name, entries, columns, rows, px, scene):
    atlas = np.zeros((px*rows,px*columns,4),dtype=np.float32)
    studio_objects = set(scene.objects)
    scene.render.resolution_x = scene.render.resolution_y = px
    with tempfile.TemporaryDirectory() as temp:
        for index, (build, turn) in enumerate(entries):
            if build is None:
                continue
            objects = build()
            bpy.context.view_layer.update()
            points = [obj.matrix_world @ Vector(point) for obj in objects if obj.type in {"MESH", "FONT"}
                      for point in obj.bound_box]
            model_turn = Matrix.Rotation(turn,4,"Z")
            right = scene.camera.matrix_world.to_quaternion() @ Vector((1,0,0))
            up = scene.camera.matrix_world.to_quaternion() @ Vector((0,1,0))
            u = [(model_turn @ point).dot(right) for point in points]
            v = [(model_turn @ point).dot(up) for point in points]
            centre = right*((max(u)+min(u))*.5)+up*((max(v)+min(v))*.5)
            scale = 2.69/max(max(u)-min(u),max(v)-min(v))
            frame = Matrix.Scale(scale,4) @ Matrix.Translation(-centre) @ model_turn
            for obj in objects:
                if not obj.parent:
                    obj.matrix_world = frame @ obj.matrix_world
            output = Path(temp) / f"{index}.png"
            scene.render.filepath = str(output)
            bpy.ops.render.render(write_still=True)
            image = bpy.data.images.load(str(output))
            pixels = np.zeros(px*px*4,dtype=np.float32)
            image.pixels.foreach_get(pixels)
            x = (index%columns)*px
            y = (rows-1-index//columns)*px
            atlas[y:y+px,x:x+px,:] = pixels.reshape((px,px,4))
            bpy.data.images.remove(image)
            for obj in list(set(scene.objects)-studio_objects):
                bpy.data.objects.remove(obj,do_unlink=True)
    image = bpy.data.images.new(name,px*columns,px*rows,alpha=True)
    image.pixels.foreach_set(atlas.ravel())
    image.file_format = "PNG"
    image.save(filepath=str(DESKTOP/"Art"/f"{name}.png"))


def main():
    scene = studio()
    gear = [
        (lambda: imported(SOURCES/"scuba-rig.glb"), 2.03),
        (lambda: imported(SOURCES/"underwater-torch.glb"), -.50),
        (lambda: flare((.46,.035,.027)), .22),
        (lambda: flare((.046,.35,.17)), .22),
    ]
    compose("InventoryGear", gear,3,2,512,scene)
    cargo = [
        (lambda: coated(OUT/"CrabRed.fbx",OUT/"T_CrabRedColor.png"), .02),
        (lambda: coated(OUT/"CrabBlue.fbx",OUT/"T_CrabBlueColor.png",OUT/"T_CrabBlueNormal.png"), -.26),
    ]
    cargo += [(lambda name=name: find(name), turn) for name,turn in (
        ("Driftwood",.32),("Fibre",-.38),("Sailcloth",.71),("Salt",-.16),("Kelp",.34),("Resin",-.25),
        ("Cork",.57),("Wire",-.15),("Cylinder",.51),("SeaGlass",.83),("Nacre",-.82),("Token",.16),("Pearl",.21))]
    cargo += [
        (lambda: imported(SOURCES/"rope-coil.glb"), -.53),
        (cork_float, .46),
        (lambda: imported(SOURCES/"sushi-set.glb"), .25),
        (lambda: find("Cylinder",(.052,.49,.27)),.51),
        (lambda: find("Pendant"), -.40),
        (lambda: coated(OUT/"OceanBuoy.fbx",OUT/"CoastalModels/Textures/T_OceanBuoy_0_color.png"), .42),
        (ticket, .31),
    ]
    compose("InventoryCargo", cargo,6,4,256,scene)


if __name__ == "__main__":
    main()
