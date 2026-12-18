"""Optional art bake: blender -b -P tools/render_deck.py [-- --draft] (Blender 5.x).

The control deck's parts, seen from above (orthographic, tilted 12 degrees, the Bugz deck camera): the pedal's knob
(black skirt, white domed cap) once (it is round: make_skin.py turns its pointer in 2D), the satin footswitch and the
black TRIGGER footswitch, each up and pressed. Written to tools/chassis/deck_*.png (RGBA, 300 x 300, the part centred,
its soft shadow included). The build never calls Blender. Same materials as render_pedal.py; all original.
"""
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import face_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
OUT = TOOLS / "chassis"
RES = 300

# reuse render_pedal's helpers without building its scene: exec only the definitions we need
src = (TOOLS / "render_pedal.py").read_text(encoding="utf-8")
defs = src[src.index("def material("):src.index("NAVY = srgb")]
defs2 = src[src.index("def finish("):src.index("H = G.PED_H")]
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
exec(defs)          # material, srgb
exec(defs2)         # finish, box, cyl, lathe, dome

scene.render.engine = "CYCLES"
scene.cycles.samples = 24 if DRAFT else 160
scene.cycles.use_denoising = True
prefs = bpy.context.preferences.addons["cycles"].preferences
for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
    try:
        prefs.compute_device_type = backend
        prefs.refresh_devices()
        if any(dev.type == backend for dev in prefs.devices):
            for dev in prefs.devices:
                dev.use = dev.type == backend
            scene.cycles.device = "GPU"
            break
    except (TypeError, RuntimeError):
        continue
scene.render.resolution_x = scene.render.resolution_y = RES
scene.render.film_transparent = True
scene.render.image_settings.color_mode = "RGBA"
scene.world = bpy.data.worlds.new("Dim studio")
scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.17, 0.18, 0.20, 1)
scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.30
scene.view_settings.view_transform = "Standard"

chrome = material("Chrome", (0.86, 0.85, 0.82), 1.0, 0.09)
nickel = material("Satin nickel", (0.62, 0.61, 0.58), 1.0, 0.30)
satin = material("Satin cap", (0.80, 0.79, 0.76), 1.0, 0.24)
black = material("Black skirt", (0.012, 0.012, 0.013), 0.0, 0.30, 0.3)
cap_white = material("White cap", srgb((222, 226, 226)), 0.0, 0.32, 0.25, 0.05)
trig_cap = material("Trigger cap", (0.015, 0.015, 0.016), 0.0, 0.25, 0.5)

bpy.ops.mesh.primitive_plane_add(size=40, location=(0, 0, 0))
catcher = bpy.context.object
catcher.is_shadow_catcher = True


def area(name, loc, power, color, size, height, aim=(0, 0, 0)):
    bpy.ops.object.light_add(type="AREA", location=loc)
    ob = bpy.context.object
    ob.name = name
    ob.rotation_euler = (Vector(aim) - ob.location).to_track_quat("-Z", "Y").to_euler()
    ob.data.energy = power
    ob.data.color = color
    ob.data.size = 4


area("Key", (-4.0, 3.0, 6), 420, (1.0, 0.95, 0.88), 4, 4)
area("Fill", (1.5, -5, 4), 110, (1.0, 0.96, 0.92), 4, 2)
area("Rim", (4, 2, 3), 90, (0.80, 0.88, 1.0), 3, 3)

TILT = math.radians(12)
bpy.ops.object.camera_add(location=(0, -math.sin(TILT) * 20, math.cos(TILT) * 20))
cam = bpy.context.object
cam.rotation_euler = (Vector((0, 0, 0)) - cam.location).to_track_quat("-Z", "Y").to_euler()
cam.data.type = "ORTHO"
scene.camera = cam


def shot(name, objs, scale):
    cam.data.ortho_scale = scale
    scene.render.filepath = str(OUT / name)
    bpy.ops.render.render(write_still=True)
    for o in objs:
        bpy.data.objects.remove(o, do_unlink=True)


def knob():
    KR = G.KNOB_R * G.UNIT
    CR = KR * 0.80
    SK_H, CAP_H, DOME = 0.15, 0.33, 0.075
    prof = [(0.0, KR * 0.97, 0), (0.012, KR, 0), (SK_H - 0.02, KR, 0), (SK_H - 0.004, KR * 0.975, 0), (SK_H, KR * 0.94, 0),
            (SK_H, CR * 1.02, 0), (SK_H + 0.006, CR, 1), (SK_H + CAP_H - 0.03, CR * 0.995, 1), (SK_H + CAP_H - 0.008, CR * 0.965, 1)]
    prof += dome(CR * 0.94, DOME, SK_H + CAP_H - 0.008, 1, 10)
    o = lathe("Knob", 0, 0, 0.0, prof, [black, cap_white])
    return [o], KR * 2 * 1.42


def stomp(cap, pressed):
    dz = -0.035 if pressed else 0.0
    objs = [cyl("Switch washer", (0, 0, 0.010), 0.34, 0.020, nickel, bevel=0.004)]
    o = cyl("Switch nut", (0, 0, 0.058), 0.315, 0.076, chrome, bevel=0.013, n=6)
    o.rotation_euler = (0, 0, math.radians(21))
    objs += [o, cyl("Switch bushing", (0, 0, 0.14), 0.235, 0.11, chrome, bevel=0.012),
             cyl("Switch plunger", (0, 0, 0.27 + dz), 0.190, 0.20, cap, bevel=0.040)]
    return objs, 0.34 * 2 * 1.30


objs, sc = knob()
shot("deck_knob.png", objs, sc)
for nm, cap in (("satin", satin), ("black", trig_cap)):
    for st in (0, 1):
        objs, sc = stomp(cap, st == 1)
        shot("deck_stomp_%s_%d.png" % (nm, st), objs, sc)
print("deck parts rendered")
