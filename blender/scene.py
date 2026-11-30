# RK-717 — 3D scena za pozadinu (zid od cigli, hrđavi ormarić, kućišta samplera i televizora).
# Pokretanje:  blender -b -P blender/scene.py -- <mapa_tekstura> <izlaz.png> <širina> <visina> <uzorci> [bg|overlay]
#   bg      = pozadina (zid, ormarić, cijevi, kablovi i sve sjene)
#   cables  = prozirni sloj: samo kablovi (program ih crta IZNAD samplera i ekrana)
#   shadows = prozirni sloj: samo sjene kablova na prednjim stranama samplera i ekrana
# Mjere: 1 jedinica = 1 mm = 1 jedinica ploče samplera (480 × 680), isto kao u programu.
import bpy, sys, math, mathutils

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
TEX = argv[0] if len(argv) > 0 else "."
OUT = argv[1] if len(argv) > 1 else "/tmp/rk717_scene.png"
RW = int(argv[2]) if len(argv) > 2 else 1920
RH = int(argv[3]) if len(argv) > 3 else 1080
SAMPLES = int(argv[4]) if len(argv) > 4 else 64
MODE = argv[5] if len(argv) > 5 else "bg"

# ---- raspored (isti kao u MainComponent.cpp) ----
FW, FH = 480.0, 680.0
cabMargin, cabGap, cabLip, pipeH = 34.0, 30.0, 18.0, 34.0
tvH = FH - 40.0
tvW = tvH / 0.66
cabW = cabMargin + FW + cabGap + tvW + cabMargin
doorH = cabMargin + FH + cabMargin
CAB_D = 160.0          # dubina ormarića
SAMP_D = 22.0          # koliko sampler izlazi iz panela
TV_D = 34.0            # koliko televizor izlazi iz panela

bpy.ops.wm.read_factory_settings (use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'NONE'

def mat_image (name, diff, nor, ao=None, scale=1.0, metallic=0.0, rough=0.6, nstrength=1.0):
    m = bpy.data.materials.new (name)
    m.use_nodes = True
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = rough
    tc = nt.nodes.new ("ShaderNodeTexCoord")
    mp = nt.nodes.new ("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (scale, scale, scale)
    nt.links.new (tc.outputs["UV"], mp.inputs["Vector"])
    img = nt.nodes.new ("ShaderNodeTexImage"); img.image = bpy.data.images.load (diff)
    nt.links.new (mp.outputs["Vector"], img.inputs["Vector"])
    col = img.outputs["Color"]
    if ao:
        aoi = nt.nodes.new ("ShaderNodeTexImage"); aoi.image = bpy.data.images.load (ao); aoi.image.colorspace_settings.name = 'Non-Color'
        nt.links.new (mp.outputs["Vector"], aoi.inputs["Vector"])
        mix = nt.nodes.new ("ShaderNodeMixRGB"); mix.blend_type = 'MULTIPLY'; mix.inputs["Fac"].default_value = 0.8
        nt.links.new (col, mix.inputs[1]); nt.links.new (aoi.outputs["Color"], mix.inputs[2])
        col = mix.outputs["Color"]
    nt.links.new (col, bsdf.inputs["Base Color"])
    ni = nt.nodes.new ("ShaderNodeTexImage"); ni.image = bpy.data.images.load (nor); ni.image.colorspace_settings.name = 'Non-Color'
    nt.links.new (mp.outputs["Vector"], ni.inputs["Vector"])
    nm = nt.nodes.new ("ShaderNodeNormalMap"); nm.inputs["Strength"].default_value = nstrength
    nt.links.new (ni.outputs["Color"], nm.inputs["Color"]); nt.links.new (nm.outputs["Normal"], bsdf.inputs["Normal"])
    return m

def mat_plain (name, rgb, rough=0.5, metallic=0.0):
    m = bpy.data.materials.new (name); m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*rgb, 1.0)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metallic
    return m

brick = mat_image ("brick", f"{TEX}/large_red_bricks_diff_2k.jpg", f"{TEX}/large_red_bricks_nor_gl_2k.jpg", f"{TEX}/large_red_bricks_ao_2k.jpg", 1.0, 0.0, 0.85, 1.6)
metal = mat_image ("metal", f"{TEX}/rms_diff.jpg", f"{TEX}/rms_nor_gl.jpg", f"{TEX}/rms_ao.jpg", 1.0, 0.7, 0.36, 1.0)
plastic = mat_plain ("plastic", (0.02, 0.02, 0.019), 0.7)
steel = mat_plain ("steel", (0.6, 0.6, 0.59), 0.22, 1.0)
cable_mat = mat_plain ("cable", (0.012, 0.011, 0.010), 0.32)

def box (name, x0, x1, z0, z1, y0, y1, mat, bevel=0.0, uv_scale=None):
    bpy.ops.mesh.primitive_cube_add (size=1, location=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))
    o = bpy.context.active_object; o.name = name
    o.scale = (x1 - x0, y1 - y0, z1 - z0)
    bpy.ops.object.transform_apply (scale=True)
    if bevel > 0:
        md = o.modifiers.new ("bevel", 'BEVEL'); md.width = bevel; md.segments = 4; md.limit_method = 'NONE'
    o.data.materials.append (mat)
    if uv_scale:
        bpy.ops.object.mode_set (mode='EDIT'); bpy.ops.mesh.select_all (action='SELECT')
        bpy.ops.uv.cube_project (cube_size=uv_scale); bpy.ops.object.mode_set (mode='OBJECT')
    return o

# ---- zid (y = 0, prema kameri je -y) ----
bpy.ops.mesh.primitive_plane_add (size=1, location=(0, 0, 0), rotation=(math.pi / 2, 0, 0))
wall = bpy.context.active_object; wall.scale = (6000, 4000, 1); bpy.ops.object.transform_apply (scale=True)
bpy.ops.object.mode_set (mode='EDIT'); bpy.ops.uv.cube_project (cube_size=900); bpy.ops.object.mode_set (mode='OBJECT')
wall.data.materials.append (brick)

# ---- ormarić ----
L, R = -cabW / 2, cabW / 2
B, T = -doorH / 2, doorH / 2
cabinet_objs = []
cabinet_objs.append (box ("cabinet", L, R, B, T, -CAB_D, 0, metal, 7.0, 1000))
cabinet_objs.append (box ("lip", L - 8, R + 8, T, T + cabLip, -CAB_D - 14, 0, metal, 5.0, 1000))
for fz in (0.10, 0.80):
    z = T - doorH * fz
    cabinet_objs.append (box ("hinge", L - 6, L + 24, z - 34, z, -CAB_D - 6, -CAB_D + 4, steel, 2.5))
    cabinet_objs.append (box ("pin", L - 10, L - 3, z - 35, z + 1, -CAB_D - 8, -CAB_D + 2, steel, 3.0))

# ---- kućišta samplera i televizora (program crta njihove prednje ploče točno preko) ----
sx0 = L + cabMargin; sx1 = sx0 + FW
sz1 = T - cabMargin; sz0 = sz1 - FH
sampler_box = box ("sampler", sx0, sx1, sz0, sz1, -CAB_D - SAMP_D, -CAB_D + 2, plastic, 9.0)
tx0 = sx1 + cabGap; tx1 = tx0 + tvW
tz1 = sz1 - 20; tz0 = tz1 - tvH
tv_box = box ("tv", tx0, tx1, tz0, tz1, -CAB_D - TV_D, -CAB_D + 2, plastic, 16.0)
lx = tx1 + (R - tx1) / 2
cabinet_objs.append (box ("latch", lx - 8, lx + 8, -22, 22, -CAB_D - 7, -CAB_D + 2, steel, 3.0))

# ---- cijevi ----
def cyl (name, p0, p1, r, mat):
    p0 = mathutils.Vector (p0); p1 = mathutils.Vector (p1)
    d = p1 - p0
    bpy.ops.mesh.primitive_cylinder_add (radius=r, depth=d.length, location=(p0 + p1) / 2, vertices=32)
    o = bpy.context.active_object; o.name = name
    o.rotation_mode = 'QUATERNION'; o.rotation_quaternion = d.to_track_quat ('Z', 'Y')
    o.data.materials.append (mat)
    return o
gx = L + cabW * 0.08
py = -60
cyl ("pipe1", (gx, py, B), (gx, py, B - 25), 14, steel)
bpy.ops.mesh.primitive_uv_sphere_add (radius=14, location=(gx, py, B - 25)); bpy.context.active_object.data.materials.append (steel)
cyl ("pipe2", (gx, py, B - 25), (L - 1500, py, B - 25), 14, steel)
cyl ("pipe3", (L + cabW * 0.62, py, B), (L + cabW * 0.62, py, B - 2000), 9, steel)

# ---- kablovi: blago provješeni, dijagonalno preko ormarića, samplera i ekrana ----
def cable (name, pts, radius):
    cu = bpy.data.curves.new (name, 'CURVE'); cu.dimensions = '3D'
    sp = cu.splines.new ('BEZIER'); sp.bezier_points.add (len (pts) - 1)
    for bp, p in zip (sp.bezier_points, pts):
        bp.co = p; bp.handle_left_type = bp.handle_right_type = 'AUTO'
    cu.bevel_depth = radius; cu.bevel_resolution = 4
    o = bpy.data.objects.new (name, cu); bpy.context.collection.objects.link (o)
    o.data.materials.append (cable_mat)
    return o
front = -CAB_D - TV_D
cables = [
    # dva kabla lijevo: s vrha preko gornjeg lijevog kuta samplera (VOLUME) koso dolje lijevo, preko ruba ormarića
    cable ("cableL1", [(sx0 + 22, front - 50, T + 700), (sx0 + 12, front - 34, sz1 - 120), (sx0 - 70, front - 40, sz1 - 400), (sx0 - 300, front - 60, B - 500)], 3.2),
    cable ("cableL2", [(sx0 + 140, front - 60, T + 600), (sx0 + 128, front - 30, sz1 - 25), (sx0 + 30, front - 26, sz1 - 165), (sx0 - 70, front - 36, sz1 - 235), (sx0 - 420, front - 60, sz1 - 390)], 2.4),
    cable ("cable3", [(tx1 - 260, front - 50, T + 700), (tx1 - 80, front - 22, 60), (tx1 + 190, front - 40, B - 600)], 3.4),
    cable ("cable4", [(tx1 - 90, front - 70, T + 700), (tx1 + 60, front - 36, 200), (tx1 + 330, front - 60, B - 500)], 2.4),
]

# ---- svjetlo: sunce gore lijevo (oštre sjene udesno i dolje) + nebo ----
bpy.ops.object.light_add (type='SUN')
sun = bpy.context.active_object
sun.data.energy = 7.5
sun.data.angle = math.radians (0.6)
sun.data.color = (1.0, 0.93, 0.82)
direction = mathutils.Vector ((0.78, 0.38, -0.50)).normalized()   # svjetlo putuje desno, prema zidu i dolje
sun.rotation_mode = 'QUATERNION'; sun.rotation_quaternion = direction.to_track_quat ('-Z', 'Y')
world = bpy.data.worlds.new ("sky"); scene.world = world; world.use_nodes = True
world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.42, 0.55, 0.75, 1)
world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.28

# ---- kamera: ravno na zid (ortografska) ----
bpy.ops.object.camera_add (location=(0, -5000, 0), rotation=(math.pi / 2, 0, 0))
cam = bpy.context.active_object; scene.camera = cam
cam.data.type = 'ORTHO'
# kadar 1.6 × širina ormarića: zid ispuni i veliki prozor (program izreže koliko treba)
cam.data.ortho_scale = cabW * 1.6
cam.data.clip_end = 20000

scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = SAMPLES
scene.cycles.use_denoising = False   # Blender iz Ubuntu paketa nema OpenImageDenoise
scene.cycles.max_bounces = 4
scene.render.resolution_x = RW; scene.render.resolution_y = RH; scene.render.resolution_percentage = 100
scene.view_settings.view_transform = 'Filmic'
scene.view_settings.look = 'High Contrast'
scene.view_settings.exposure = 0.30

if MODE in ("cables", "shadows"):
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = 'RGBA'
    for o in bpy.data.objects:
        if o.type == 'MESH' and (MODE == "cables" or o not in (sampler_box, tv_box)):
            o.visible_camera = False
    if MODE == "shadows":
        for o in cables: o.visible_camera = False      # kablovi bacaju sjenu, ali se ne vide
        for o in (sampler_box, tv_box): o.is_shadow_catcher = True
scene.render.filepath = OUT
bpy.ops.render.render (write_still=True)
print ("RENDER OK", OUT, "ortho_scale", cam.data.ortho_scale, "px_per_mm", RW / cam.data.ortho_scale)
