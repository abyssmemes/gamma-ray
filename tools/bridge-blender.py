"""Create an inspectable .blend from the generated, game-independent bridge."""
import sys
from pathlib import Path

import bpy
from mathutils import Vector

source, target = map(Path, sys.argv[sys.argv.index("--") + 1:])
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.wm.obj_import(filepath=str(source), forward_axis='NEGATIVE_Z', up_axis='Y',
                      use_split_objects=True, use_split_groups=False)
parts = sorted(bpy.context.scene.objects, key=lambda obj: obj.name)
if [obj.name for obj in parts] != ["span_0", "span_1", "span_2"]:
    raise ValueError("Expected three separate spans")
if any(obj.data.validate() for obj in parts):
    raise ValueError("Invalid bridge mesh")
palette = ["545653", "847c6d", "763f2c", "d59943", "394340", "a4a28a"]
names = ["Weathered asphalt", "Concrete", "Oxidized rail", "Reflector", "Painted steel", "Marking"]
for mat in bpy.data.materials:
    if not mat.name.startswith("surface"):
        continue
    index = int(mat.name[7:])
    mat.name = names[index]
    rgb = [int(palette[index][j:j+2], 16) / 255 for j in (0, 2, 4)]
    mat.diffuse_color = (*rgb, 1)
    tree = mat.node_tree
    shader = next(node for node in tree.nodes if node.type == 'BSDF_PRINCIPLED')
    shader.inputs["Roughness"].default_value = 0.84 if index < 2 else 0.52
    shader.inputs["Metallic"].default_value = 0.0 if index < 2 else 0.45
    coord = tree.nodes.new("ShaderNodeTexCoord")
    noise = tree.nodes.new("ShaderNodeTexNoise")
    ramp = tree.nodes.new("ShaderNodeValToRGB")
    coord.location, noise.location, ramp.location = (-980, 220), (-760, 220), (-500, 220)
    noise.inputs["Scale"].default_value = 6.0
    noise.inputs["Detail"].default_value = 6.0
    for stop, scale in zip(ramp.color_ramp.elements, (0.42, 1.28)):
        stop.color = (*[min(1, n * scale) for n in rgb], 1)
    tree.links.new(coord.outputs["Object"], noise.inputs["Vector"])
    tree.links.new(noise.outputs["Fac"], ramp.inputs["Fac"])
    tree.links.new(ramp.outputs["Color"], shader.inputs["Base Color"])
center = Vector((254.023, 543.24, 22.375))
for obj in parts:
    obj["gamma_span"] = int(obj.name[-1])
    obj["source"] = "tools/seam.mjs"
    obj.select_set(True)
bpy.context.view_layer.objects.active = parts[1]
bpy.ops.object.origin_set(type='ORIGIN_GEOMETRY', center='BOUNDS')
for area in bpy.context.screen.areas:
    if area.type == "VIEW_3D":
        view = area.spaces.active
        view.shading.color_type = 'MATERIAL'
        view.shading.show_cavity = True
        view.overlay.show_overlays = False
        view.region_3d.view_location = center
        view.region_3d.view_distance = 21
        view.region_3d.view_rotation = Vector((-1, 1.2, -.75)).to_track_quat('-Z', 'Y')
target.parent.mkdir(parents=True, exist_ok=True)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(target))
bpy.ops.wm.open_mainfile(filepath=str(target))
print("Gamma-Ray bridge", [(obj.name, len(obj.data.polygons)) for obj in bpy.context.scene.objects])
