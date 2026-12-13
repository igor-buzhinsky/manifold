r"""Renders the sprites of a monster from its Blender model into one sheet, and the JSON file that describes it.

The model stands at the origin of its scene, on the ground at height 0, and its animations are ranges of frames of
the scene, as the recipe of the model says, see RECIPES. Each frame of an animation is rendered from the height of the
model's middle, without perspective, from each of the animation's directions: direction 0 looks at the front of the
model, and each next one is 45 degrees further around it, counterclockwise as seen from above, so direction 2 shows
its left side and direction 4 its back. The model is lit evenly from all sides, and a little more from the camera, since
the game lights the sprites itself.

All sprites of a model have the same size: the smallest that holds every frame, with the model's axis in the middle and
the ground at the bottom edge. A frame in which the model reaches below the ground, as its feet do a little in many
frames of the skeleton, is lifted by that much, in whole pixels, so that its lowest point rests on the bottom edge and
nothing of it is cut off: the game draws the bottom edge on the floor, which would hide what is below it. They have a
transparent background, without smoothing of the edges, so that they are as blocky as the textures of levels: the
standing model is ``--body-height`` pixels high, 102 by default, which are 1.6 m at 64 pixels per metre.
``--stretch`` makes the model taller than its own proportions, but not wider, e.g. ``--body-height 109 --stretch
1.0686`` makes it as wide as with 102 pixels, but 109 pixels high, the 1.7 m of the skeleton.

The sprites are the cells of one PNG file, the sheet ``NAME.png``: each row shows an animation from one direction,
the animations in the order of the recipe, each with its directions from 0, and each column a frame of the scene, the
frames of an animation in the order of their numbers, each once, from the left; cells that no frame uses stay
transparent. The file ``NAME.json`` describes the sheet: ``sheet``, its name, the number of its ``columns`` and
``rows``, ``body_height`` and, under ``animations``, for each animation the ``rows`` of its directions, its
``frames``, each with its ``column`` and ``duration`` in seconds, in the order they are played, and whether it is
played over and over (``loop``). The sheet is written with all its colors; the ``README.md`` beside it tells how it
is then reduced to a palette.

A recipe may remove parts of the model, such as the featureless head of the zombie, once the height of the whole model
has been measured, so that the rest keeps its scale: ``--body-height`` is the height of the whole model, with those
parts, and ``body_height`` that of the rest, rounded to whole pixels, e.g. the zombie's neck.

Runs inside Blender (tried with 5.3), which has the ``bpy`` module, not with ``poetry run``. The model isn't part of
this repository; the ``README.md`` beside the sprites tells where it comes from.

Usage::

    blender -b --disable-autoexec MODEL.blend --python scripts/render_monster_sprites.py -- RECIPE OUTPUT_DIR \
        [--body-height PIXELS] [--stretch FACTOR]

For example::

    blender -b --disable-autoexec ~/Downloads/skeleton.blend --python scripts/render_monster_sprites.py -- \
        flare-skeleton assets/sprites/monsters/github-com-flare-game-art-src-skeleton
"""

import argparse
import json
import math
import struct
import sys
import tempfile
import zlib
from dataclasses import dataclass
from pathlib import Path

import bmesh
import bpy

DIRECTIONS = 8  # Directions that a model is rendered from, evenly around it.
CAMERA_DISTANCE = 20.0  # From the model's axis to the camera, in the model's units: beyond all it holds out.
AMBIENT_LIGHT = 0.35  # Strength of the even light from all sides.
CAMERA_LIGHT = 1.2  # Strength of the light that shines from the camera, a little from above.
CAMERA_LIGHT_PITCH = math.radians(25)  # How steeply the camera's light shines down.
MARGIN = 1  # Transparent pixels left around the frames at the sides and the top.
# Size of the pictures that are rendered to find how much room the frames need, in body heights of the model.
PROBE_WIDTH = 3.0
PROBE_HEIGHT = 2.0
PROBE_BELOW = 0.2  # How far below the ground the pictures that are rendered to find it reach, in body heights.


@dataclass(frozen=True)
class Animation:
    """One animation of a model."""

    name: str  # Name of the animation in the JSON file.
    frames: tuple[int, ...]  # The frames of the scene that it shows, in the order they are played.
    duration: float  # How long each frame is shown, in seconds.
    loop: bool  # Whether the animation is played over and over.
    directions: int  # From how many directions it is rendered: DIRECTIONS or 1, which is the front.


@dataclass(frozen=True)
class Recipe:
    """How the sprites of one model are made."""

    name: str  # Name of the JSON file and of the sheet, without their extensions.
    body: str  # Name of the object whose height at the first frame of the first animation is the body's height.
    hidden: tuple[str, ...]  # Names of the objects that aren't rendered, e.g. the ground that takes the shadow.
    animations: tuple[Animation, ...]
    # Custom properties set on objects before rendering, as (object, property, value), e.g. the variant of colors that
    # the materials of a model choose by a property of their object.
    properties: tuple[tuple[str, str, int], ...] = ()
    # Names of vertex groups of the body whose vertices are removed, with what they hold, once the body's height has
    # been measured, so that the model keeps its scale, e.g. a head. The holes that this opens in the body are closed
    # with the material `cap_material`, which a recipe with `removed` must name.
    removed: tuple[str, ...] = ()
    cap_material: str = ""


RECIPES = {
    # "Skeleton Warrior" by Clint Bellanger, as updated in flareteam/flare-game-art-src: stance in frames 1-4, played
    # back and forth, run in 5-12 and swing in 13-16.
    "flare-skeleton": Recipe(
        name="skeleton",
        body="Skeleton",
        hidden=("ShadowPlane",),
        animations=(
            Animation("stand", (1, 2, 3, 4, 3, 2), duration=0.2, loop=True, directions=DIRECTIONS),
            Animation("walk", (5, 6, 7, 8, 9, 10, 11, 12), duration=0.1, loop=True, directions=DIRECTIONS),
            Animation("attack", (13, 14, 15, 16), duration=0.1, loop=False, directions=1),
        ),
    ),
    # "Zombie" by Clint Bellanger, as updated in flareteam/flare-game-art-src: the same frames as the skeleton. Its
    # materials have two variants of colors, chosen by the property "variant" of the zombie and of its gibs (the pieces
    # of its gory death, which aren't rendered): 0 is the zombie with red blood, which the file doesn't select, and 1 is
    # the dark one with green blood. Its face has no features, so its head is removed, and the neck closed with blood.
    "flare-zombie": Recipe(
        name="zombie",
        body="Zombie",
        hidden=("ShadowPlane", "Gibs"),
        animations=(
            Animation("stand", (1, 2, 3, 4, 3, 2), duration=0.2, loop=True, directions=DIRECTIONS),
            Animation("walk", (5, 6, 7, 8, 9, 10, 11, 12), duration=0.1, loop=True, directions=DIRECTIONS),
            Animation("attack", (13, 14, 15, 16), duration=0.1, loop=False, directions=1),
        ),
        properties=(("Zombie", "variant", 0), ("Gibs", "variant", 0)),
        removed=("Head",),
        cap_material="Bloody",
    ),
}


def parse_arguments() -> argparse.Namespace:
    """Reads the arguments after the ``--`` of Blender's command line.

    :raises SystemExit: if the arguments are wrong.
    """
    parser = argparse.ArgumentParser(
        prog="blender -b MODEL.blend --python render_monster_sprites.py --",
        description=(__doc__ or "").split("\n\n")[0],
    )
    parser.add_argument("recipe", choices=sorted(RECIPES), help="which model the file holds")
    parser.add_argument("output_dir", type=Path, help="where the sheet and the JSON file are written")
    parser.add_argument(
        "--body-height",
        type=int,
        default=102,
        help="height of the standing model in pixels, with the parts that the recipe removes, which sets the scale "
        "(default: %(default)s)",
    )
    parser.add_argument(
        "--stretch",
        type=float,
        default=1.0,
        help="how many times taller the model is made, without making it wider: it is as wide as the model unstretched "
        "and --body-height / STRETCH pixels high (default: %(default)s)",
    )
    arguments = parser.parse_args(sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else [])
    if arguments.body_height < 1:
        parser.error("--body-height must be at least 1")
    if arguments.stretch <= 0.0:
        parser.error("--stretch must be above 0")
    return arguments


def stretch_vertically(scene: bpy.types.Scene, factor: float) -> None:
    """Makes the model ``factor`` times taller, from the ground up, but not wider, with its animations.

    The objects of the scene without a parent get a parent that is stretched along Z, at the origin.
    """
    stretcher = bpy.data.objects.new("SpriteStretch", None)
    scene.collection.objects.link(stretcher)
    for obj in [o for o in scene.objects if o.parent is None and o != stretcher]:
        obj.parent = stretcher
    stretcher.scale = (1.0, 1.0, factor)


def body_top(body: bpy.types.Object) -> float:
    """The height of the highest point of ``body`` above the ground at the current frame, with its animation."""
    evaluated = body.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = evaluated.to_mesh()
    assert mesh is not None, f"{body.name} has no mesh"
    top = max((evaluated.matrix_world @ vertex.co).z for vertex in mesh.vertices)
    evaluated.to_mesh_clear()
    return top


def remove_vertex_groups(body: bpy.types.Object, groups: tuple[str, ...], cap_material: str) -> None:
    """Removes the vertices of ``body`` that belong mostly to one of the vertex ``groups``, and closes the holes.

    The holes that the removal opens are closed with faces of the material ``cap_material``. Holes that the mesh had
    before stay open.

    :raises SystemExit: if no material is given, the body has no such vertex group or material, or a hole that the
        removal opens can't be closed.
    """
    mesh = body.data
    assert isinstance(mesh, bpy.types.Mesh), f"{body.name} has no mesh"
    indices = set()
    for name in groups:
        group = body.vertex_groups.get(name)
        if group is None:
            sys.exit(f"{body.name} has no vertex group {name}")
        indices.add(group.index)
    materials = [slot.material.name if slot.material else "" for slot in body.material_slots]
    if not cap_material or cap_material not in materials:
        sys.exit(f"{body.name} has no material {cap_material}")
    model = bmesh.new()
    model.from_mesh(mesh)
    deform = model.verts.layers.deform.active
    assert deform is not None, f"{body.name} has no weights of vertex groups"
    removed = {vertex for vertex in model.verts if any(vertex[deform].get(index, 0.0) > 0.5 for index in indices)}
    # The edges that the removal opens are the remaining edges of the faces that it removes, which weren't open before.
    old_holes = {edge for edge in model.edges if edge.is_boundary}
    opened = {
        edge
        for vertex in removed
        for face in vertex.link_faces
        for edge in face.edges
        if not set(edge.verts) & removed and edge not in old_holes
    }
    bmesh.ops.delete(model, geom=list(removed), context="VERTS")
    caps = bmesh.ops.holes_fill(model, edges=list(opened), sides=0)
    if any(edge.is_boundary for edge in opened):
        sys.exit(f"A hole that removing {', '.join(groups)} opens in {body.name} can't be closed")
    for face in caps["faces"]:
        face.material_index = materials.index(cap_material)
    model.to_mesh(mesh)
    model.free()
    mesh.update()
    print(
        f"Removed {len(removed)} vertices of {', '.join(groups)}, closing the holes with {len(caps['faces'])} face(s)"
    )


def set_up_lighting(scene: bpy.types.Scene, camera: bpy.types.Object) -> None:
    """Replaces the lights of the scene by an even light from all sides and a light that follows the camera."""
    for light in [o for o in scene.objects if o.type == "LIGHT"]:
        bpy.data.objects.remove(light)
    world = bpy.data.worlds.new("SpriteWorld")
    world.use_nodes = True
    assert world.node_tree is not None
    background = world.node_tree.nodes["Background"]
    color = background.inputs["Color"]
    strength = background.inputs["Strength"]
    assert isinstance(color, bpy.types.NodeSocketColor)
    assert isinstance(strength, bpy.types.NodeSocketFloat)
    color.default_value = (1.0, 1.0, 1.0, 1.0)  # pyrefly: ignore[bad-assignment]
    strength.default_value = AMBIENT_LIGHT
    scene.world = world
    light = bpy.data.lights.new("SpriteSun", "SUN")
    assert isinstance(light, bpy.types.SunLight)
    light.energy = CAMERA_LIGHT
    sun = bpy.data.objects.new("SpriteSun", light)
    scene.collection.objects.link(sun)
    # A sun shines along its -Z, as a camera looks, so it shines as the camera looks, turned down.
    sun.parent = camera
    sun.rotation_euler = (-CAMERA_LIGHT_PITCH, 0.0, 0.0)


def set_up_scene(scene: bpy.types.Scene, recipe: Recipe) -> bpy.types.Object:
    """Prepares the scene for rendering sprites.

    :returns: The camera, which looks without perspective.
    :raises SystemExit: if the scene lacks an object of the recipe.
    """
    for name in (recipe.body, *recipe.hidden, *(name for name, _, _ in recipe.properties)):
        if name not in bpy.data.objects:
            sys.exit(f"The model has no object {name}, which the recipe {recipe.name} needs")
    for name in recipe.hidden:
        bpy.data.objects[name].hide_render = True
    for name, prop, value in recipe.properties:
        bpy.data.objects[name][prop] = value
    lens = bpy.data.cameras.new("SpriteCamera")
    lens.type = "ORTHO"
    lens.clip_end = 2.0 * CAMERA_DISTANCE
    camera = bpy.data.objects.new("SpriteCamera", lens)
    scene.collection.objects.link(camera)
    scene.camera = camera
    set_up_lighting(scene, camera)
    render = scene.render
    render.engine = "BLENDER_EEVEE"
    render.film_transparent = True
    render.filter_size = 0.01  # No smoothing: each pixel shows what is at its middle.
    render.resolution_percentage = 100
    render.image_settings.file_format = "PNG"
    render.image_settings.color_mode = "RGBA"
    render.image_settings.color_depth = "8"
    render.image_settings.compression = 100
    # The types of fake-bpy-module don't know the names of the color management of Blender's own configuration, nor
    # that a color can be set from a tuple, hence the comments for pyrefly here and in set_up_lighting().
    scene.view_settings.view_transform = "Standard"  # pyrefly: ignore[bad-assignment]
    scene.view_settings.look = "None"  # pyrefly: ignore[bad-assignment]
    scene.view_settings.exposure = 0.0
    scene.view_settings.gamma = 1.0
    return camera


def frame_picture(
    scene: bpy.types.Scene, camera: bpy.types.Object, width: int, height: int, bottom: float, scale: float
) -> None:
    """Sets the picture that is rendered: ``width`` x ``height`` pixels, with the model's axis in the middle.

    :param bottom: Height of the bottom edge of the picture above the ground, in the model's units.
    :param scale: Pixels per unit of the model.
    """
    scene.render.resolution_x = width
    scene.render.resolution_y = height
    lens = camera.data
    assert isinstance(lens, bpy.types.Camera)
    lens.ortho_scale = max(width, height) / scale  # The length of the longer side.
    camera["middle"] = bottom + 0.5 * height / scale


def render_frame(scene: bpy.types.Scene, camera: bpy.types.Object, frame: int, direction: int, path: Path) -> None:
    """Renders ``frame`` of the scene from ``direction`` into the PNG file ``path``, see frame_picture()."""
    angle = 2.0 * math.pi * direction / DIRECTIONS
    # The front of the model looks along -Y.
    camera.location = (CAMERA_DISTANCE * math.sin(angle), -CAMERA_DISTANCE * math.cos(angle), camera["middle"])
    camera.rotation_euler = (0.5 * math.pi, 0.0, angle)
    scene.frame_set(frame)
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


def read_pixels(path: Path, width: int, height: int) -> bytes:
    """The pixels of the PNG file ``path``, of ``width`` x ``height`` pixels with 8 bits for each of R, G, B and A.

    :returns: Four bytes (R, G, B, A) for each pixel, row by row from the bottom row.
    """
    image = bpy.data.images.load(str(path))
    pixels = [0.0] * (width * height * 4)
    image.pixels.foreach_get(pixels)
    bpy.data.images.remove(image)
    # Blender gives the bytes of the file divided by 255.
    return bytes(round(value * 255.0) for value in pixels)


def covered_box(path: Path, width: int, height: int) -> tuple[int, int, int, int] | None:
    """The pixels of the picture ``path``, of ``width`` x ``height`` pixels, that aren't fully transparent.

    :returns: Their least and greatest column, from the left, and their least and greatest row, from the bottom, or
        nothing if the picture is empty.
    """
    alpha = read_pixels(path, width, height)[3::4]
    columns = [x for x in range(width) if any(alpha[y * width + x] > 0 for y in range(height))]
    rows = [y for y in range(height) if any(alpha[y * width + x] > 0 for x in range(width))]
    if not columns:
        return None
    return columns[0], columns[-1], rows[0], rows[-1]


@dataclass(frozen=True)
class SpriteLayout:
    """The size of the sprites of a model, and how far each frame is lifted, see the module's description."""

    width: int  # In pixels.
    height: int  # In pixels.
    lifts: dict[int, int]  # For each frame of the scene, how many pixels it is lifted above the ground.


def sprite_layout(
    scene: bpy.types.Scene, camera: bpy.types.Object, recipe: Recipe, body_height: int, scale: float
) -> SpriteLayout:
    """The size of the sprites, the smallest that holds every frame, and how far each frame is lifted.

    Renders every frame into a larger picture, which reaches below the ground, to find out. A frame is lifted by as many
    pixels as it reaches below the ground from any direction, so that it is lifted alike from all.

    :param scale: Pixels per unit of the model.
    :raises SystemExit: if a frame is too large for that picture.
    """
    probe_width = 2 * round(0.5 * PROBE_WIDTH * body_height)
    probe_height = round(PROBE_HEIGHT * body_height)
    below = round(PROBE_BELOW * body_height)  # The rows of the picture below the ground.
    frame_picture(scene, camera, probe_width, probe_height, -below / scale, scale)
    half_width = 0
    lifts: dict[int, int] = {}
    tops: dict[int, int] = {}  # For each frame, its highest row above the ground, from 1 for the lowest.
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "probe.png"
        for animation in recipe.animations:
            for direction in range(animation.directions):
                for frame in sorted(set(animation.frames)):
                    render_frame(scene, camera, frame, direction, path)
                    box = covered_box(path, probe_width, probe_height)
                    if box is None:
                        continue
                    left, right, bottom, top = box
                    if left == 0 or right == probe_width - 1 or bottom == 0 or top == probe_height - 1:
                        sys.exit(f"Frame {frame} of {animation.name} doesn't fit into the probe picture")
                    half_width = max(half_width, probe_width // 2 - left, right + 1 - probe_width // 2)
                    lifts[frame] = max(lifts.get(frame, 0), below - bottom)
                    tops[frame] = max(tops.get(frame, 0), top + 1 - below)
    height = max(top + lifts[frame] for frame, top in tops.items())
    return SpriteLayout(2 * (half_width + MARGIN), height + MARGIN, lifts)


def write_png(path: Path, width: int, height: int, pixels: bytes | bytearray) -> None:
    """Writes an RGBA PNG file of ``width`` x ``height`` pixels with 8 bits per channel, without metadata.

    :param pixels: Four bytes (R, G, B, A) for each pixel, row by row from the top row.
    """

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    stride = 4 * width
    # Each row starts with the byte of its filter, 0 for none.
    rows = b"".join(b"\0" + bytes(pixels[y * stride : (y + 1) * stride]) for y in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)  # 8 bits, RGBA, no interlacing.
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    path.write_bytes(png)


def main() -> None:
    """Renders the sprites and writes the sheet and the JSON file.

    :raises SystemExit: if the arguments are wrong, the file has no scene, the model doesn't fit the recipe, or a frame
        is too large, see sprite_layout().
    """
    arguments = parse_arguments()
    recipe = RECIPES[arguments.recipe]
    scene = bpy.context.scene
    if scene is None:
        sys.exit("The model has no scene")
    if arguments.stretch != 1.0:
        stretch_vertically(scene, arguments.stretch)
    camera = set_up_scene(scene, recipe)
    scene.frame_set(recipe.animations[0].frames[0])
    body = bpy.data.objects[recipe.body]
    scale = arguments.body_height / body_top(body)
    body_height = arguments.body_height
    if recipe.removed:
        remove_vertex_groups(body, recipe.removed, recipe.cap_material)
        body_height = round(body_top(body) * scale)
        print(f"Standing body without {', '.join(recipe.removed)}: {body_height} pixels high")
    layout = sprite_layout(scene, camera, recipe, arguments.body_height, scale)
    output_dir: Path = arguments.output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    rows = sum(animation.directions for animation in recipe.animations)
    columns = max(len(set(animation.frames)) for animation in recipe.animations)
    stride = 4 * columns * layout.width  # Bytes of a row of pixels of the sheet.
    sheet = bytearray(stride * rows * layout.height)
    animations = {}
    row = 0
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "frame.png"
        for animation in recipe.animations:
            frame_columns = {frame: column for column, frame in enumerate(sorted(set(animation.frames)))}
            animation_rows = []
            for direction in range(animation.directions):
                for frame, column in frame_columns.items():
                    frame_picture(
                        scene, camera, layout.width, layout.height, -layout.lifts.get(frame, 0) / scale, scale
                    )
                    render_frame(scene, camera, frame, direction, path)
                    pixels = read_pixels(path, layout.width, layout.height)
                    cell_stride = 4 * layout.width
                    for y in range(layout.height):
                        # Blender's rows go up from the bottom, those of the sheet down from the top.
                        start = (row * layout.height + layout.height - 1 - y) * stride + column * cell_stride
                        sheet[start : start + cell_stride] = pixels[y * cell_stride : (y + 1) * cell_stride]
                animation_rows.append(row)
                row += 1
            frames = [{"column": frame_columns[frame], "duration": animation.duration} for frame in animation.frames]
            animations[animation.name] = {"loop": animation.loop, "rows": animation_rows, "frames": frames}
    write_png(output_dir / f"{recipe.name}.png", columns * layout.width, rows * layout.height, sheet)
    description = {
        "sheet": f"{recipe.name}.png",
        "columns": columns,
        "rows": rows,
        "body_height": body_height,
        "animations": animations,
    }
    (output_dir / f"{recipe.name}.json").write_text(json.dumps(description, indent=2) + "\n", encoding="utf-8")
    lifted = ", ".join(f"{frame}: {lift}" for frame, lift in sorted(layout.lifts.items()) if lift > 0)
    print(
        f"Wrote {recipe.name}.png, {columns} x {rows} sprites of {layout.width} x {layout.height} pixels, and "
        f"{recipe.name}.json to {output_dir}"
    )
    print(f"Frames lifted, in pixels: {lifted or 'none'}")


if __name__ == "__main__":
    main()
