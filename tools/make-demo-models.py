"""Builds the demo's FBX models with their albedo textures.

Run with Blender (4.2 or newer):

    blender -b --factory-startup -P tools/make-demo-models.py

Writes editor/assets/models/crystal.fbx and rock.fbx. Each model is low-poly with flat
colours: every face gets its own cell of the texture, filled with the face's colour, which
grows lighter with height. The texture is embedded in the FBX file, so the file is all the
editor needs. Everything is seeded, so every run builds the same models (the files differ
only in the creation time FBX records).
"""

import math
import os
import random
import tempfile

import bmesh
import bpy
from mathutils import Vector

OUTPUT_DIR = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "editor", "assets", "models"))
TEXTURE_SIZE = 256


def build_crystal(rng):
    """A six-sided crystal pointed at both ends, about 0.9 units tall, centred on the origin."""
    bm = bmesh.new()
    sides = 6
    radius = 0.16
    lower, upper = [], []
    for i in range(sides):
        angle = 2.0 * math.pi * i / sides
        scale = 1.0 + rng.uniform(-0.12, 0.12)
        x, y = math.cos(angle) * radius * scale, math.sin(angle) * radius * scale
        lower.append(bm.verts.new((x, y, -0.22)))
        upper.append(bm.verts.new((x * 0.92, y * 0.92, 0.22)))
    tip = bm.verts.new((rng.uniform(-0.03, 0.03), rng.uniform(-0.03, 0.03), 0.5))
    base = bm.verts.new((0.0, 0.0, -0.42))
    for i in range(sides):
        j = (i + 1) % sides
        bm.faces.new((lower[i], lower[j], upper[j], upper[i]))
        bm.faces.new((upper[i], upper[j], tip))
        bm.faces.new((lower[j], lower[i], base))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return bm


def build_rock(rng):
    """A lumpy, flattened boulder about 1 unit across, centred on the origin."""
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=2, radius=0.5)
    for vertex in bm.verts:
        vertex.co *= 1.0 + rng.uniform(-0.15, 0.15)
        vertex.co.z *= 0.6
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return bm


def face_basis(face):
    """An origin and two axes in the plane of `face`."""
    origin = face.verts[0].co.copy()
    normal = face.normal.normalized()
    axis_u = (face.verts[1].co - origin).normalized()
    axis_v = normal.cross(axis_u).normalized()
    return origin, axis_u, axis_v


def unwrap_and_paint(bm, face_colour, height_range, grain, rng):
    """Gives each face its own texture cell and returns the texture (RGBA floats, bottom row first).

    The face is projected onto its own plane and fitted inside its cell; the whole cell is
    painted, so filtering and mip maps at the face's edges only see its own colour.
    """
    faces = list(bm.faces)
    columns = math.ceil(math.sqrt(len(faces)))
    cell = TEXTURE_SIZE // columns
    margin = max(2, cell // 12)
    uv_layer = bm.loops.layers.uv.new("UVMap")
    pixels = [0.0] * (TEXTURE_SIZE * TEXTURE_SIZE * 4)
    low, high = height_range

    for index, face in enumerate(faces):
        origin, axis_u, axis_v = face_basis(face)
        flat = [((v.co - origin).dot(axis_u), (v.co - origin).dot(axis_v)) for v in face.verts]
        min_u = min(p[0] for p in flat)
        min_v = min(p[1] for p in flat)
        extent = max(max(p[0] for p in flat) - min_u, max(p[1] for p in flat) - min_v, 1e-6)
        scale = (cell - 2 * margin) / extent  # texture pixels per unit

        cell_x = (index % columns) * cell
        cell_y = (index // columns) * cell
        for loop, (u, v) in zip(face.loops, flat):
            px = cell_x + margin + (u - min_u) * scale
            py = cell_y + margin + (v - min_v) * scale
            loop[uv_layer].uv = (px / TEXTURE_SIZE, py / TEXTURE_SIZE)

        colour = face_colour(face, rng)
        for y in range(cell_y, cell_y + cell):
            for x in range(cell_x, cell_x + cell):
                # The point of the face's plane under this pixel, for its height.
                u = min_u + (x + 0.5 - cell_x - margin) / scale
                v = min_v + (y + 0.5 - cell_y - margin) / scale
                height = (origin + axis_u * u + axis_v * v).z
                t = min(max((height - low) / (high - low), 0.0), 1.0)
                shade = (0.7 + 0.45 * t) * (1.0 + rng.uniform(-grain, grain))
                offset = (y * TEXTURE_SIZE + x) * 4
                for channel in range(3):
                    pixels[offset + channel] = min(colour[channel] * shade, 1.0)
                pixels[offset + 3] = 1.0
    return pixels


def crystal_colour(face, rng):
    tip = 1.0 if abs(face.normal.z) > 0.5 else 0.0
    brightness = rng.uniform(0.6, 0.95) + 0.15 * tip
    return (0.35 * brightness, 0.8 * brightness, 1.0 * brightness)


def rock_colour(face, rng):
    brightness = rng.uniform(0.7, 1.0) * (0.85 + 0.2 * face.normal.z)
    return (0.46 * brightness, 0.41 * brightness, 0.36 * brightness)


def export_model(name, bm, pixels, texture_dir):
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)

    image = bpy.data.images.new(name + "Albedo", TEXTURE_SIZE, TEXTURE_SIZE, alpha=False)
    image.pixels = pixels
    image.filepath_raw = os.path.join(texture_dir, name.lower() + "_albedo.png")
    image.file_format = "PNG"
    image.save()

    material = bpy.data.materials.new(name)
    if material.node_tree is None:  # Blender before 5.0 creates materials without nodes
        material.use_nodes = True
    nodes = material.node_tree.nodes
    shader = nodes.get("Principled BSDF")
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = image
    material.node_tree.links.new(texture.outputs["Color"], shader.inputs["Base Color"])
    mesh.materials.append(material)

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(
        filepath=os.path.join(OUTPUT_DIR, name.lower() + ".fbx"),
        use_selection=True,
        object_types={"MESH"},
        mesh_smooth_type="FACE",
        path_mode="COPY",
        embed_textures=True,
        axis_forward="-Z",
        axis_up="Y",
        add_leaf_bones=False,
        bake_anim=False,
    )


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    os.makedirs(OUTPUT_DIR, exist_ok=True)
    with tempfile.TemporaryDirectory() as texture_dir:
        rng = random.Random(7)
        crystal = build_crystal(rng)
        pixels = unwrap_and_paint(crystal, crystal_colour, (-0.42, 0.5), 0.0, rng)
        export_model("Crystal", crystal, pixels, texture_dir)

        rng = random.Random(11)
        rock = build_rock(rng)
        pixels = unwrap_and_paint(rock, rock_colour, (-0.3, 0.3), 0.04, rng)
        export_model("Rock", rock, pixels, texture_dir)
    print("Models written to", OUTPUT_DIR)


main()
