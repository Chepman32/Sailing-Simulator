"""Prepare the selected, licensed Meridian Island glTF assets for Unreal FBX import."""

import json
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys

import bpy
from mathutils import Matrix

sys.path.insert(0, str(Path(__file__).resolve().parent))
from meridian_skyline import SUPPLIED_FINISHES, towers

DESKTOP = Path(__file__).resolve().parents[1]
REPO = DESKTOP.parent
OUT = DESKTOP / "Saved/MegaIsland"
LAYOUT = DESKTOP / "Tools/data/MegaIslandLayout.json"
PEOPLE = {"Worker", "Walker", "Resident", "Office"}


def unpack(name, relative):
    target = OUT / f"{name}.glb"
    source = REPO / "assets/mega-island" / relative
    if not source.is_file():
        source = REPO / "assets/mega-island" / {
            "Office":"characters/npc-casual-man.glb", "Car":"vehicles/pickup-truck-lod2.glb"}[name]
    if name.startswith("Marina"):
        return source
    if not target.exists() or target.stat().st_mtime < source.stat().st_mtime:
        # Use the already configured project dependency resolver.
        subprocess.run([shutil.which("yarn") or "yarn", "node", str(DESKTOP/"Tools/unpack_mesh.mjs"),
                        str(source),str(target)], cwd=REPO,check=True)
    return target


def image_connected(input_):
    if input_ is None:
        return None
    for link in input_.links:
        node = link.from_node
        if node.type == "TEX_IMAGE":
            return node.image
        if node.type in {"NORMAL_MAP","SEPARATE_COLOR", "BUMP", "MATH", "MIX_RGB"}:
            for socket in node.inputs:
                if image := image_connected(socket):
                    return image
    return None


def fit_skyline_geometry(mesh, bounds, skyline_size):
    # Bake the lot proportions into the mesh so Lumen distance fields and
    # collision use its final proportions, including the slender upper crown.
    mesh.transform(Matrix.Diagonal([skyline_size[i]/bounds[i] for i in range(3)] + [1.]))
    mesh.update()
    # Several untextured rail, cornice and roof faces ship with collinear
    # UVs. Give just these triangles an orthonormal tangent frame.
    uv = (mesh.uv_layers.active or mesh.uv_layers.new(name="Facade")).data
    for face in mesh.polygons:
        loops = list(face.loop_indices)
        a,b,c = (uv[i].uv.copy() for i in loops[:3])
        if abs((b-a).cross(c-a)) > 1.e-8:
            continue
        points = [mesh.vertices[mesh.loops[i].vertex_index].co.copy() for i in loops]
        # Long, millimetre-wide bevels lose their narrow UV dimension
        # if it is stored on the diagonal of a 40-metre triangle.
        along = max((points[i]-points[i-1] for i in range(len(points))),key=lambda edge:edge.length_squared).normalized()
        axis = max(range(3),key=lambda j:abs(along[j]))
        if along[axis]<0:
            along.negate()
        across = face.normal.cross(along).normalized()
        xy = [(v.dot(along),v.dot(across)) for v in points]
        u0,v0 = map(min,zip(*xy))
        u1,v1 = map(max,zip(*xy))
        for i,(u,v) in zip(loops,xy):
            uv[i].uv = ((u-u0)/max(1.e-8,u1-u0),(v-v0)/max(1.e-8,v1-v0))
    # Stock rail bevels can be 40 m long and only millimetres wide.
    # Isolate each such triangle with the long edge along U; compression
    # and tangent averaging can otherwise cancel opposite bevel normals.
    rail_finishes={"Sky_Steel","Sky_Stone_Plain","Sky_Spire","Sky_Gold_Trim","Sky_Canopy","Sky_Concrete","Sky_Roof"}
    if not any(material.name in rail_finishes for material in mesh.materials):
        return
    normals = [corner.vector.copy() for corner in mesh.corner_normals]
    for face in mesh.polygons:
        if mesh.materials[face.material_index].name not in rail_finishes:
            continue
        loops = list(face.loop_indices)
        points = [mesh.vertices[mesh.loops[i].vertex_index].co for i in loops]
        edges = [(points[(j+1)%3]-points[j]).length_squared for j in range(3)]
        longest = max(range(3), key=lambda j:edges[j])
        if 2.*face.area > .012*edges[longest]:
            continue
        u = 4. + 2.*(face.index%128)
        v = 4. + 2.*(face.index//128)
        for j,st in enumerate([(u,v),(u+1.,v),(u+.5,v+1.)]):
            i=loops[(longest+j)%3]
            normals[i] = face.normal.copy()
            uv[i].uv = st
        face.use_smooth = False
    mesh.normals_split_custom_set(normals)


def convert(name, source, skyline_size=None):
    raw=source.read_bytes()
    size=struct.unpack_from("<I",raw,12)[0]
    gltf=json.loads(raw[20:20+size])
    binary=memoryview(raw)[28+size:]
    materials={m.get("name") or f"Material_{i}":m for i,m in enumerate(gltf.get("materials",[]))}
    finishes = SUPPLIED_FINISHES.get(name)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.ops.import_scene.gltf(filepath=str(source))
    rigs = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
    marina=name.startswith("Marina")
    meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH" and (not marina or obj.data.polygons)]
    if name == "Sky_London":
        meshes = [obj for obj in meshes if all(m and m.name in finishes for m in obj.data.materials)
                  and not obj.name.startswith(("Building_Facade.007", "Building_Facade.008"))]
    if name == "Sky_Singapore":
        # The opaque window material renders the pane backing and room lights.
        # Omit the source's overlapping interior and night-only window shells.
        meshes = [obj for obj in meshes if all(m.name in finishes for m in obj.data.materials)]
    if not meshes or bool(rigs) != (name in PEOPLE):
        raise RuntimeError(f"Unexpected scene for {name}")
    model_data = {}
    images = {}
    appearances = {}
    used = {material for mesh in meshes for material in mesh.data.materials} if finishes else None
    for i, material in enumerate(list(bpy.data.materials)):
        if used is not None and material not in used:
            continue
        original_name=material.name
        original=materials.get(original_name)
        if skyline_size and original is None:
            if finishes:
                raise RuntimeError(f"Missing source material for {name} / {original_name}")
            continue
        key = "Sky_" + material.name if skyline_size else f"{name}_{i}"
        if finishes:
            slot, finish = finishes[original_name]
            key = f"{name}_{slot}"
        material.name = key
        bsdf = next((n for n in material.node_tree.nodes if n.type == "BSDF_PRINCIPLED"),None) if material.use_nodes else None
        if not bsdf:
            continue
        sockets = bsdf.inputs
        data = {"tint": list(sockets["Base Color"].default_value[:3]),
                "roughness": sockets["Roughness"].default_value, "metal": sockets["Metallic"].default_value}
        pbr=original.get("pbrMetallicRoughness",{}) if original else {}
        if original:
            data.update(tint=pbr.get("baseColorFactor",[1.,1.,1.])[:3],
                        roughness=pbr.get("roughnessFactor",1.),metal=pbr.get("metallicFactor",1.))
        if finishes:
            data["finish"] = finish
            if finish == "glass" and not pbr.get("baseColorTexture") and data["tint"] == [1.,1.,1.]:
                data["tint"]=[.074,.126,.149]
            orm = pbr.get("metallicRoughnessTexture", {})
            occ = original.get("occlusionTexture", {})
            data["packed_ao"] = bool(occ) and occ["index"] == orm.get("index")
        if marina and original:
            legacy=original.get("extensions",{}).get("KHR_materials_pbrSpecularGlossiness")
            if legacy:
                data.update(tint=legacy.get("diffuseFactor",[1.,1.,1.])[:3],
                            roughness=max(.14,1.-legacy.get("glossinessFactor",1.)),metal=0.)
                if original_name=="fiancate":
                    data.update(tint=[.79,.82,.83],roughness=.22)
            if "glazing" in original_name or original_name in {"blinn6","blinn7","blinn13"}:
                data.update(tint=[.31,.44,.48],roughness=.09,opacity=.38)
        maps = [("color","Base Color"),("normal","Normal"),("roughness_map","Roughness")]
        if finishes and original.get("emissiveTexture"):
            maps.append(("emission","Emission Color"))
        for role, pin in maps:
            if original:
                ref={"color":pbr.get("baseColorTexture"),"normal":original.get("normalTexture"),
                     "roughness_map":pbr.get("metallicRoughnessTexture"),"emission":original.get("emissiveTexture")}[role]
                if not ref:
                    continue
                image_id=gltf["textures"][ref["index"]]["source"]
                desc=gltf["images"][image_id]
                identity=(image_id,role)
                if identity not in images:
                    suffix={"image/png":".png","image/jpeg":".jpg"}[desc["mimeType"]]
                    view=gltf["bufferViews"][desc["bufferView"]]
                    start=view.get("byteOffset",0)
                    file=f"{key}_{role}{suffix}"
                    (OUT/file).write_bytes(binary[start:start+view["byteLength"]])
                    images[identity]=file
                data[role]=images[identity]
                if finishes:
                    transform=ref.get("extensions",{}).get("KHR_texture_transform",{})
                    uv=int(transform.get("texCoord",ref.get("texCoord",0)))
                    if uv or transform:
                        data.setdefault("mapping",{})[role]=[uv,transform.get("scale",[1.,1.]),transform.get("offset",[0.,0.])]
                if marina and role=="color":
                    transform=ref.get("extensions",{}).get("KHR_texture_transform",{})
                    data["uv_scale"]=transform.get("scale",[1.,1.])
                    data["uv_offset"]=transform.get("offset",[0.,0.])
                continue
            image = image_connected(sockets[pin])
            if not image:
                continue
            identity = (image.name, role)
            if identity not in images:
                file = f"{key}_{role}"
                # glTF normal maps use the opposite green direction to Unreal.
                if image.packed_file and image.file_format in {"PNG","JPEG"}:
                    suffix = ".png" if image.file_format == "PNG" else ".jpg"
                    (OUT/(file+suffix)).write_bytes(image.packed_file.data)
                else:
                    suffix = ".png"
                    image.file_format = "PNG"
                    image.save(filepath=str(OUT/(file+suffix)))
                images[identity] = file + suffix
            data[role] = images[identity]
        signature = json.dumps(data,sort_keys=True)
        # The glazed court repeats the same finish on individually named door,
        # stair and railing parts. Share their draw sections after joining.
        if (not skyline_size or name == "Sky_Glass_Court") and signature in appearances:
            material.user_remap(appearances[signature])
        else:
            appearances[signature] = material
            model_data[key.lower()] = data

    bpy.ops.object.select_all(action="DESELECT")
    if not rigs:
        # Freeze each imported transform before joining. A local origin at
        # zero and one set of material slots keeps collision fitting unambiguous.
        transforms = [obj.matrix_world.copy() for obj in meshes]
        for obj, world in zip(meshes,transforms):
            if obj.data.users > 1:
                obj.data = obj.data.copy()
            obj.parent = None
            obj.matrix_world = world
            obj.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
        bpy.ops.object.join()
        combined = bpy.context.view_layer.objects.active
        mesh = combined.data
        if name == "Sky_Shard":
            # The scan is tiled across six overlapping bounds. Clip in the
            # common survey frame after joining, above the surrounding roofs.
            import bmesh
            shell=bmesh.new()
            shell.from_mesh(mesh)
            for point,normal in [((.34,0,0),(1,0,0)),((2.5,0,0),(-1,0,0)),
                                 ((0,-10.42,0),(0,1,0)),((0,-8.46,0),(0,-1,0)),
                                 ((0,0,1.50),(0,0,1))]:
                bmesh.ops.bisect_plane(shell,geom=[*shell.verts,*shell.edges,*shell.faces],
                                       plane_co=point,plane_no=normal,clear_inner=True,dist=.000001)
            bmesh.ops.triangulate(shell,faces=[f for f in shell.faces if len(f.verts)>3])
            shell.to_mesh(mesh)
            shell.free()
            mesh.update()
            bpy.context.view_layer.update()
        if skyline_size:
            fit_skyline_geometry(mesh, bpy.context.view_layer.objects.active.dimensions, skyline_size)
        unique = list(dict.fromkeys(mesh.materials))
        indices = [unique.index(mesh.materials[poly.material_index]) for poly in mesh.polygons]
        mesh.materials.clear()
        for material in unique:
            mesh.materials.append(material)
        for poly,index in zip(mesh.polygons,indices):
            poly.material_index = index
        if marina:
            if name=="MarinaYacht":
                # Put the bow on +X, the harbour hull frame.
                mesh.transform(Matrix.Rotation(-math.pi/2,4,"Z"))
            mesh.calc_loop_triangles()
            if len(mesh.loop_triangles)>65000:
                lod=combined.modifiers.new("Marina triangle budget","DECIMATE")
                lod.ratio=65000/len(mesh.loop_triangles)
                bpy.ops.object.modifier_apply(modifier=lod.name)
            if name=="MarinaYacht":
                # Its painted parts use solid colours. Give the FBX a valid
                # tangent frame even on the original zero-area UV islands.
                mesh=combined.data
                uv=mesh.uv_layers.active or mesh.uv_layers.new(name="Hull UV")
                for face in mesh.polygons:
                    axis=max(range(3),key=lambda i:abs(face.normal[i]))
                    u,v=[i for i in range(3) if i!=axis]
                    for loop in face.loop_indices:
                        point=mesh.vertices[mesh.loops[loop].vertex_index].co
                        uv.data[loop].uv=(point[u],point[v])
    else:
        for obj in [*rigs,*meshes]:
            obj.select_set(True)
    bpy.ops.export_scene.fbx(filepath=str(OUT/f"{name}.fbx"), use_selection=True,
        object_types={"ARMATURE","MESH"} if rigs else {"MESH"}, axis_forward="-Y", axis_up="Z",
        apply_unit_scale=True, mesh_smooth_type="FACE", use_tspace=bool(skyline_size), add_leaf_bones=False, bake_anim=False)
    if rigs:
        rig, = rigs
        actions = {strip.action:strip.action_slot for track in rig.animation_data.nla_tracks for strip in track.strips}
        rig.animation_data.use_nla = False
        bpy.ops.object.select_all(action="DESELECT")
        rig.select_set(True)
        for clip in ("idle","walk"):
            action = next(a for a in bpy.data.actions if a.name.lower().startswith(clip))
            rig.animation_data.action = action
            if action in actions and actions[action]:
                rig.animation_data.action_slot = actions[action]
            bpy.context.scene.frame_start = int(action.frame_range[0])
            bpy.context.scene.frame_end = int(action.frame_range[1])
            bpy.ops.export_scene.fbx(filepath=str(OUT/f"{name}_{clip}.fbx"),use_selection=True,object_types={"ARMATURE"},
                axis_forward="-Y",axis_up="Z",apply_unit_scale=True,add_leaf_bones=False,bake_anim=True,
                bake_anim_use_all_actions=False,bake_anim_use_nla_strips=False,bake_anim_simplify_factor=.7)
    return {"animated":bool(rigs), "materials":model_data}



def prepare_pilot_house(archive, stage):
    """Stage the supplied Moon Shell house without changing the project."""
    import bmesh
    import hashlib
    import zipfile
    from mathutils import Vector

    stage.mkdir(parents=True, exist_ok=True)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != \
            "2b4c969d83f591a37b03dc10b1e4d0f518ecbbfe9378d1f259fce51a963557fc":
        raise ValueError("Pilot house ZIP differs from the verified source")
    with zipfile.ZipFile(archive) as package:
        data = package.read("source/untitled.glb")
    gltf_size, = struct.unpack_from("<I", data, 12)
    gltf = json.loads(data[20:20+gltf_size])
    binary = memoryview(data)[28+gltf_size:]
    source = stage / "PilotHouseSource.glb"
    source.write_bytes(data)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.ops.import_scene.gltf(filepath=str(source))
    bpy.context.view_layer.update()
    shell = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    interior = [bpy.data.objects[f"VisualSceneNode1.{node:03d}"] for node in (34, 35)]
    for obj in interior:
        shell.remove(obj)
    origin = Vector((3.50102, 2.77623, 0.))

    def split_leaf(frame):
        # The glass above the moving leaf is a fixed transom. The sculpted
        # panels and handles share the moving leaf, even where the frame uses
        # the same material slot.
        coords = [frame.matrix_world @ v.co for v in frame.data.vertices]
        width = max((0, 1), key=lambda i: max(p[i] for p in coords)-min(p[i] for p in coords))
        depth = 1-width
        centre = (min(p[width] for p in coords)+max(p[width] for p in coords))*.5
        faces = frame.data.polygons
        names = [m.name for m in frame.data.materials]
        panels = [coords[i][depth] for f in faces if names[f.material_index]=="Material11" and
                  all(abs(coords[i][width]-centre)<.295 and .35<coords[i].z<2.1 for i in f.vertices)
                  for i in f.vertices]
        limit = min(panels)-.0005, max(panels)+.0005
        move = {f.index for f in faces if names[f.material_index]=="Material15" or
                (names[f.material_index]=="Material11" and all(
                    abs(coords[i][width]-centre)<=.4225 and coords[i].z<=2.2125 and
                    limit[0]<=coords[i][depth]<=limit[1] for i in f.vertices))}
        if len(move)!=1684:
            raise RuntimeError(f"Unexpected leaf geometry for {frame.name}: {len(move)} faces")
        handles = [coords[i][width] for f in faces if names[f.material_index]=="Material15" for i in f.vertices]
        side = 1. if sum(handles)/len(handles)<centre else -1.
        pivot = Vector((0.,0.,0.))
        pivot[width] = centre+side*.421
        pivot[depth] = (limit[0]+limit[1])*.5

        leaf = frame.copy()
        leaf.data = frame.data.copy()
        leaf.name = f"{frame.name}_Leaf"
        bpy.context.scene.collection.objects.link(leaf)
        for obj, keep_leaf in ((leaf, True), (frame, False)):
            mesh = bmesh.new()
            mesh.from_mesh(obj.data)
            mesh.faces.ensure_lookup_table()
            bmesh.ops.delete(mesh, geom=[f for f in mesh.faces if (f.index in move)!=keep_leaf], context="FACES")
            mesh.to_mesh(obj.data)
            mesh.free()
        return leaf, pivot

    # The second outside entrance retains its original closed position.
    # Bake the six inside leaves open so the player's route reaches both bedrooms.
    for node, swing in enumerate((-1.,-1.,-1.,-1.,-1.,1.), start=27):
        leaf, hinge = split_leaf(bpy.data.objects[f"VisualSceneNode1.{node:03d}"])
        leaf.matrix_world = (Matrix.Translation(hinge) @ Matrix.Rotation(swing*math.pi/2, 4, "Z") @
                             Matrix.Translation(-hinge) @ leaf.matrix_world)
        shell.append(leaf)
    door, hinge = split_leaf(bpy.data.objects["VisualSceneNode1.033"])

    materials = {}
    for original in gltf["materials"]:
        name = original["name"]
        pbr = original.get("pbrMetallicRoughness", {})
        factor = pbr.get("baseColorFactor", [1.,1.,1.,1.])
        material = {"tint":factor[:3], "roughness":pbr.get("roughnessFactor",1.),
                    "metal":pbr.get("metallicFactor",1.)}
        if original.get("alphaMode")=="BLEND":
            material["opacity"] = factor[3]
        if ref := pbr.get("baseColorTexture"):
            im = gltf["images"][gltf["textures"][ref["index"]]["source"]]
            view = gltf["bufferViews"][im["bufferView"]]
            start = view.get("byteOffset", 0)
            file = f"T_PilotHouse_{name}.jpeg"
            (stage/file).write_bytes(binary[start:start+view["byteLength"]])
            material["color"] = file
        materials[name.lower()] = material

    def export(name, meshes, pivot):
        bpy.ops.object.select_all(action="DESELECT")
        for obj in meshes:
            mesh = obj.data
            empty_faces = [face.index for face in mesh.polygons if face.area < 1.e-9]
            if empty_faces:
                edit = bmesh.new()
                edit.from_mesh(mesh)
                edit.faces.ensure_lookup_table()
                bmesh.ops.delete(edit,geom=[edit.faces[i] for i in empty_faces],context="FACES")
                edit.to_mesh(mesh)
                edit.free()
                mesh.update()
            uv = mesh.uv_layers.active
            if uv:
                for face in mesh.polygons:
                    if "color" in materials[mesh.materials[face.material_index].name.lower()]:
                        continue
                    a,b,c = (uv.data[i].uv.copy() for i in face.loop_indices)
                    if abs((b-a).cross(c-a)) > 1.e-8:
                        continue
                    # Solid-colour faces have no texture to remap. A planar
                    # projection supplies a tangent frame for these faces.
                    axes = [i for i in range(3) if i != max(range(3),key=lambda k:abs(face.normal[k]))]
                    for loop in face.loop_indices:
                        v = mesh.vertices[mesh.loops[loop].vertex_index].co
                        uv.data[loop].uv = (v[axes[0]],v[axes[1]])
            obj.matrix_world = Matrix.Translation(-pivot) @ obj.matrix_world
            obj.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.transform_apply(location=True,rotation=True,scale=True)
        if len(meshes)>1:
            bpy.ops.object.join()
        combined = bpy.context.view_layer.objects.active
        combined.name = name
        combined.data.name = name
        bpy.ops.export_scene.gltf(filepath=str(stage/f"{name}.glb"),use_selection=True,
            export_format="GLB",export_materials="EXPORT",export_animations=False)

    export("SM_PilotHouseShell", shell, origin)
    export("SM_PilotHouseInterior", interior, origin)
    export("SM_PilotHouseFrontDoor", [door], hinge)
    (stage/"materials.json").write_text(json.dumps(materials, sort_keys=True))
    print(f"Pilot house front hinge in Blender metres: {tuple(hinge-origin)}")


if __name__ == "__main__":
    if "--pilot-house" in sys.argv:
        _, archive, stage = sys.argv[sys.argv.index("--pilot-house"):]
        prepare_pilot_house(Path(archive), Path(stage))
        sys.exit(0)
    OUT.mkdir(parents=True,exist_ok=True)
    layout = json.loads(LAYOUT.read_text())
    if "--models" in sys.argv:
        names = sys.argv[sys.argv.index("--models")+1:]
        record = OUT/"models.json"
        manifest = json.loads(record.read_text()) if record.exists() else {}
        for name in names:
            # The exported GLB keeps the same destination when its source LOD changes.
            (OUT/f"{name}.glb").unlink(missing_ok=True)
            manifest[name] = convert(name,unpack(name,layout["actors"][name]))
        record.write_text(json.dumps(manifest))
        sys.exit(0)
    skyline = {name:convert(name, REPO/"assets/mega-island"/source, size)
               for name, (_, source, size) in towers(layout).items()}
    (OUT/"skyline.json").write_text(json.dumps(skyline))
    from meridian_bay import bake
    bake(layout,OUT)
    if "--skyline-only" in sys.argv:
        sys.exit(0)
    models = layout["actors"]
    manifest = {name:convert(name,unpack(name,relative)) for name, relative in models.items()}
    (OUT/"models.json").write_text(json.dumps(manifest))
    for stem in ("base-color","normal-gl","orm"):
        source=REPO/"assets/mega-island/textures/gravel-shoulder"/f"{stem}.ktx2"
        target=OUT/f"Apron_{stem.replace('-','_')}.png"
        if not target.exists() or target.stat().st_mtime<source.stat().st_mtime:
            subprocess.run(["yarn","node",str(DESKTOP/"Tools/unpack_mesh.mjs"),str(source),str(target)],cwd=REPO,check=True)
