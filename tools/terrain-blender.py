"""Editable GRT1 elevations in Blender. The connector belongs to the compiler."""
import json
import struct
import sys
from pathlib import Path

import bpy
from mathutils import Vector

mode, filename = sys.argv[sys.argv.index("--") + 1:]
work = Path(".build/terrain")
names = ("Pine Ridge", "Saddle (generated)", "Reed Basin")


def source(index):
    data = (work / f"gamma-land-{index}.grt").read_bytes()
    magic, number, nv, nt = struct.unpack_from("<4sIII", data)
    if magic != b"GRT1" or number != index:
        raise ValueError("Unexpected terrain package")
    vertices = [(x, z, y) for x, y, z in struct.iter_unpack("<fff", data[16:16 + nv*12])]
    faces = [(a, c, b) for a, b, c, _ in struct.iter_unpack("<IIII", data[16+nv*12:16+nv*12+nt*16])]
    return vertices, faces


def create(target):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    colors = ((.36, .25, .12, 1), (.6, .49, .23, 1), (.17, .31, .12, 1))
    for i, name in enumerate(names):
        vertices, faces = source(i)
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(vertices, [], faces)
        mesh.update()
        for polygon in mesh.polygons:
            polygon.use_smooth = True
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        obj.hide_select = i == 1
        obj.lock_location = (True, True, True)
        obj.lock_rotation = (True, True, True)
        obj.lock_scale = (True, True, True)
        material = bpy.data.materials.new(name)
        material.diffuse_color = colors[i]
        mesh.materials.append(material)
    bpy.context.view_layer.objects.active = bpy.data.objects[names[0]]
    for area in bpy.context.screen.areas:
        if area.type != "VIEW_3D":
            continue
        view = area.spaces.active
        view.shading.color_type = 'MATERIAL'
        view.shading.show_cavity = True
        view.overlay.show_floor = False
        view.overlay.show_cursor = False
        view.region_3d.view_location = Vector((248, 472, 15))
        view.region_3d.view_distance = 114
        view.region_3d.view_rotation = Vector((.6, .48, -.9)).to_track_quat('-Z', 'Y')
    target.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(target.resolve()))


def export(target):
    scene = json.loads(Path("worlds/terrain.json").read_text(encoding="utf8"))
    for i, key in ((0, "north"), (2, "south")):
        obj = bpy.data.objects[names[i]]
        source_vertices, faces = source(i)
        mesh = obj.data
        if obj.modifiers or len(mesh.vertices) != len(source_vertices) or len(mesh.polygons) != len(faces):
            raise ValueError(f"{obj.name}: retain the 129 x 129 mesh without modifiers")
        if any(tuple(p.vertices) != f for p, f in zip(mesh.polygons, faces)):
            raise ValueError(f"{obj.name}: topology changed")
        offsets = []
        for vertex, (x, y, z) in zip(mesh.vertices, source_vertices):
            p = obj.matrix_world @ vertex.co
            if abs(p.x-x) > .0001 or abs(p.y-y) > .0001:
                raise ValueError(f"{obj.name}: move points vertically only (Blender Z)")
            offsets.append(round(p.z-z, 5))
        scene[key]["offsets"] = [offsets[j:j+129] for j in range(0, len(offsets), 129)]
        print(obj.name, "edited vertices", sum(d != 0 for d in offsets))
    target.write_text(json.dumps(scene, allow_nan=False), encoding="utf8")


if mode == "create":
    create(Path(filename))
elif mode == "export":
    export(Path(filename))
else:
    raise ValueError(mode)
