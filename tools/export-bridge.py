"""Bake evaluated Blender meshes to the three resident Gamma-Ray packages."""
import struct
import sys
from pathlib import Path

import bpy
from mathutils import Vector

target = Path(sys.argv[sys.argv.index("--") + 1])
graph = bpy.context.evaluated_depsgraph_get()
names = ["Weathered asphalt", "Concrete", "Oxidized rail", "Reflector", "Painted steel", "Marking"]


def bake(index):
    source = bpy.data.objects.get(f"span_{index}")
    if source is None or source.type != 'MESH':
        raise ValueError(f"Missing mesh span_{index}")
    obj = source.evaluated_get(graph)
    mesh = obj.to_mesh()
    try:
        mesh.calc_loop_triangles()
        # Snap after applying the per-object transform. Shared edges otherwise
        # drift a few micrometres when the OBJ basis is rotated in Blender.
        coords = [Vector(tuple(round(n, 3) for n in obj.matrix_world @ v.co)) for v in mesh.vertices]
        faces = mesh.loop_triangles
        if not (4 <= len(coords) <= 32768 and 2 <= len(faces) <= 65536):
            raise ValueError(f"{source.name} exceeds the GRP2 limits")
        result = bytearray(struct.pack("<4sIII", b"GRP2", index, len(coords), len(faces)))
        for x, z, y in coords:
            if not (235 < x < 275 and 15 < y < 30 and 520 < z < 565):
                raise ValueError(f"{source.name} outside the Zaton test area at {(x, y, z)}")
            result.extend(struct.pack("<fff", x, y, z))
        mirrored = obj.matrix_world.to_3x3().determinant() < 0
        for tri in faces:
            a, b, c = tri.vertices
            if (coords[b]-coords[a]).cross(coords[c]-coords[a]).length_squared < 1e-10:
                raise ValueError(f"{source.name} contains a degenerate triangle")
            material = names.index(mesh.materials[tri.material_index].name)
            if not mirrored:
                b, c = c, b
            result.extend(struct.pack("<IIII", a, b, c, material))
        return result
    finally:
        obj.to_mesh_clear()


packages = [bake(i) for i in range(3)]
target.mkdir(parents=True, exist_ok=True)
for index, data in enumerate(packages):
    filename = target / f"gamma-custom-{index}.grp"
    temp = filename.with_suffix(".tmp")
    temp.write_bytes(data)
    temp.replace(filename)
    print(filename.name, len(data))
