# 腕の向き（体から見た方向）で Y Bot に姿勢を付け、ゲームの自作クリップ(*.clip.txt)を書き出す（9/30）。
# 使い方: blender -b --python tools/anim_retarget/pose_ybot.py -- <姿勢の定義.py> <出力フォルダ> [render]
#   姿勢の定義.py は POSES（名前 → 姿勢）と CLIPS（クリップ名 → キー）を持つ。例: tools/anim_retarget/build_poses.py
#   値は retarget.py と同じ「待機(Anim_Idle)の1コマ目からのずらし量」＝ゲームの値 (-x, -y, +z)。
#   render を付けると、姿勢ごとに前・右横・後ろ・斜め後ろ(ゲームのカメラ)から描く（設計図と鉛筆の仮の板付き）。
import bpy, sys, math, os, runpy
from mathutils import Vector, Matrix, Euler

argv = sys.argv[sys.argv.index("--") + 1:]
SPEC, OUT = argv[0], argv[1]
RENDER = len(argv) > 2 and argv[2] == "render"
ONLY = argv[3].split(',') if len(argv) > 3 else None
PROJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
IDLE_FBX = PROJ + r"\assets\model\player\animation\mixamo\Anim_Idle.fbx"
spec = runpy.run_path(SPEC)
POSES, CLIPS = spec['POSES'], spec['CLIPS']
os.makedirs(OUT, exist_ok=True)

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=IDLE_FBX)
yb = [o for o in bpy.data.objects if o.type == 'ARMATURE'][0]
scn = bpy.context.scene
scn.frame_set(1)
idle_basis = {pb.name: pb.matrix_basis.copy() for pb in yb.pose.bones}
yb.animation_data.action = None
for pb in yb.pose.bones:
    pb.rotation_mode = 'QUATERNION'
    pb.matrix_basis = idle_basis[pb.name]
bpy.context.view_layer.update()

def bone(n): return yb.pose.bones['mixamorig:' + n]
def ybpos(n): return yb.matrix_world @ bone(n).head
def yb_world_rot(n): return (yb.matrix_world @ bone(n).matrix).to_3x3().normalized()

# 体の向き（列 = 右, 前, 上）。太ももの付け根から求める（retarget.py と同じ）
mw = yb.matrix_world
r = (mw @ yb.data.bones['mixamorig:RightUpLeg'].head_local) - (mw @ yb.data.bones['mixamorig:LeftUpLeg'].head_local)
r.z = 0.0; r.normalize()
UP = Vector((0, 0, 1)); FWD = UP.cross(r).normalized(); RIGHT = r
def body(v):
    x, y, z = v
    return (RIGHT * x + FWD * y + UP * z)

def nz(v): return v.normalized() if v.length > 1e-9 else v

def frame_from(prim, hint):
    x = prim.normalized()
    z = hint - x * hint.dot(x)
    if z.length < 1e-6:
        z = Vector((0, 0, 1)) - x * x.z
    z.normalize()
    y = z.cross(x)
    return Matrix((x, y, z)).transposed()

def set_world_rot(n, R):
    pb = bone(n)
    cur = yb.matrix_world @ pb.matrix
    Mw = Matrix.LocRotScale(cur.translation, R.to_quaternion(), cur.to_scale())
    pb.matrix = yb.matrix_world.inverted() @ Mw
    bpy.context.view_layer.update()

# T ポーズで、腕の骨ごとに「主軸（骨の向き）・補助軸（肘の軸 / 指の付け根の並び）」の枠を骨のローカルで持つ
def arm_geo(S):
    g = {k: ybpos(S + v) for k, v in (('uarm', 'Arm'), ('larm', 'ForeArm'), ('hand', 'Hand'),
                                       ('idx', 'HandIndex1'), ('pnk', 'HandPinky1'), ('mid', 'HandMiddle1'))}
    return g
for pb in yb.pose.bones:
    pb.matrix_basis = Matrix.Identity(4)
bpy.context.view_layer.update()
LOCAL = {}
for S in ('Left', 'Right'):
    g = arm_geo(S)
    up = nz(g['larm'] - g['uarm']); fo = nz(g['hand'] - g['larm']); pa = nz(g['idx'] - g['pnk'])
    LOCAL[S + 'Arm'] = yb_world_rot(S + 'Arm').transposed() @ frame_from(up, up.cross(fo) + 0.3 * fo.cross(pa))
    LOCAL[S + 'ForeArm'] = yb_world_rot(S + 'ForeArm').transposed() @ frame_from(fo, pa)
    LOCAL[S + 'Hand'] = yb_world_rot(S + 'Hand').transposed() @ frame_from(nz(g['mid'] - g['hand']), pa)
for pb in yb.pose.bones:
    pb.matrix_basis = idle_basis[pb.name]
bpy.context.view_layer.update()

def engine_to_basis(n, e):
    # ゲームの値 (x, y, z) → Blender の骨のずらし回転（ゲーム = ZXY オイラーの (-x, -y, +z)）
    D = Euler((math.radians(-e[0]), math.radians(-e[1]), math.radians(e[2])), 'ZXY').to_quaternion()
    return idle_basis['mixamorig:' + n] @ D.to_matrix().to_4x4()

def wrap180(a): return (a + 180.0) % 360.0 - 180.0

def to_engine(D, prev):
    e = D.to_euler('ZXY')
    x, y, z = math.degrees(e.x), math.degrees(e.y), math.degrees(e.z)
    cands = [(wrap180(a), wrap180(b), wrap180(c)) for a, b, c in [(x, y, z), (180.0 - x, y + 180.0, z + 180.0)]]
    if prev is None:
        best = min(cands, key=lambda c: abs(c[1]) + abs(c[2]))
        return (-best[0], -best[1], best[2])
    opts = []
    for c in cands:
        eng = [-c[0], -c[1], c[2]]
        opts.append(tuple(p + wrap180(v - p) for v, p in zip(eng, prev)))
    return min(opts, key=lambda o: sum(abs(a - b) for a, b in zip(o, prev)))

TORSO = ['Hips', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head']
FINGERS = [S + 'Hand' + f + str(i) for S in ('Left', 'Right')
           for f in ('Thumb', 'Index', 'Middle', 'Ring', 'Pinky') for i in (1, 2, 3)]
ARMS = [S + n for S in ('Left', 'Right') for n in ('Shoulder', 'Arm', 'ForeArm', 'Hand')] + FINGERS

def curl_fingers(S, deg, thumb_deg):
    # 指を曲げる（骨のローカル X まわり。待機の姿勢から足す）。deg は付け根〜先の3つの関節それぞれの角度
    for f in ('Index', 'Middle', 'Ring', 'Pinky', 'Thumb'):
        a = thumb_deg if f == 'Thumb' else deg
        for i in (1, 2, 3):
            n = S + 'Hand' + f + str(i)
            if 'mixamorig:' + n not in yb.pose.bones:
                continue
            ax = CURL_AXIS_THUMB if f == 'Thumb' else CURL_AXIS
            R = Matrix.Rotation(math.radians(a), 4, ax)
            bone(n).matrix_basis = idle_basis['mixamorig:' + n] @ R
    bpy.context.view_layer.update()
CURL_AXIS = spec.get('CURL_AXIS', 'X')
CURL_AXIS_THUMB = spec.get('CURL_AXIS_THUMB', 'Z')

def apply_pose(p):
    for pb in yb.pose.bones:
        pb.matrix_basis = idle_basis[pb.name]
    bpy.context.view_layer.update()
    # 胴体・肩はゲームの値で直接
    for n, e in p.get('direct', {}).items():
        bone(n).matrix_basis = engine_to_basis(n, e)
    bpy.context.view_layer.update()
    # 腕: 上腕・前腕・手の向き（体から見た方向）と、指の付け根の並び（人差し指 → 小指）
    for S in ('Left', 'Right'):
        a = p.get(S)
        if not a:
            continue
        up = nz(body(a['uarm'])); fo = nz(body(a['farm'])); pa = nz(body(a['knuckle']))
        hd = nz(body(a.get('hand', a['farm'])))
        set_world_rot(S + 'Arm', frame_from(up, up.cross(fo) + 0.3 * fo.cross(pa)) @ LOCAL[S + 'Arm'].transposed())
        set_world_rot(S + 'ForeArm', frame_from(fo, pa) @ LOCAL[S + 'ForeArm'].transposed())
        set_world_rot(S + 'Hand', frame_from(hd, pa) @ LOCAL[S + 'Hand'].transposed())
        if 'curl' in a:
            curl_fingers(S, a['curl'][0], a['curl'][1])

def offsets(prev):
    out = {}
    for n in TORSO + ARMS:
        pb = bone(n)
        D = idle_basis[pb.name].to_quaternion().inverted() @ pb.matrix_basis.to_quaternion()
        out[n] = to_engine(D, prev.get(n) if prev else None)
    return out

# ---- 仮の持ち物（見た目の確認用。ゲームの PlayerPropsComponent と同じ寸法・置き方）----
def make_props():
    mat_b = bpy.data.materials.new("bp"); mat_b.diffuse_color = (0.15, 0.45, 0.95, 1)
    mat_p = bpy.data.materials.new("pc"); mat_p.diffuse_color = (1.0, 0.85, 0.1, 1)
    bpy.ops.mesh.primitive_cube_add(size=1)
    bp = bpy.context.object; bp.name = "Blueprint"; bp.data.materials.append(mat_b)
    bpy.ops.mesh.primitive_cylinder_add(radius=0.5, depth=1)
    pc = bpy.context.object; pc.name = "Pencil"; pc.data.materials.append(mat_p)
    return bp, pc
PROPS = spec.get('PROPS', {})
def place_props(bp, pc, show_bp, show_pc):
    s = 0.01   # 1cm（読み込んだ Y Bot のワールドはメートル）
    for obj, S, key, show in ((bp, 'Left', 'blueprint', show_bp), (pc, 'Right', 'pencil', show_pc)):
        d = PROPS[key]
        obj.hide_render = not show
        H = yb.matrix_world @ bone(S + 'Hand').matrix
        g = arm_geo(S)
        fing = nz(g['mid'] - g['hand']); kn = nz(g['idx'] - g['pnk']); pn = nz(fing.cross(kn))
        # 手の枠: x = 指の付け根の並び(人差し指→小指), y = 指の向き, z = 手のひらの法線
        Hf = Matrix((kn, fing, pn)).transposed()
        loc = g['hand'] + Hf @ (Vector(d['offset']) * s)
        rot = Hf @ Euler([math.radians(v) for v in d['rot']], 'XYZ').to_matrix()
        obj.matrix_world = Matrix.LocRotScale(loc, rot.to_quaternion(), Vector(d['size']) * s)

cam = None
if RENDER:
    scn.render.engine = 'BLENDER_WORKBENCH'
    scn.render.resolution_x = 360; scn.render.resolution_y = 480
    scn.world = bpy.data.worlds.new("w"); scn.world.color = (0.55, 0.65, 0.8)
    scn.display.shading.light = 'STUDIO'
    scn.display.shading.color_type = 'MATERIAL'
    camd = bpy.data.cameras.new("c"); camd.type = 'ORTHO'; camd.ortho_scale = 2.2
    cam = bpy.data.objects.new("c", camd); scn.collection.objects.link(cam); scn.camera = cam
    bp, pc = make_props()

def render_pose(name, props):
    hip = ybpos('Hips')
    center = Vector((hip.x, hip.y, hip.z + 0.25))
    views = (('front', FWD), ('side', RIGHT), ('back', -FWD), ('game', nz(-FWD * 1.0 + RIGHT * 0.35 + UP * 0.3)))
    if props:
        place_props(bp, pc, props[0], props[1])
    for vname, d in views:
        cam.location = center + d * 6.0
        cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
        scn.render.filepath = os.path.join(OUT, f"pose_{name}_{vname}.png")
        bpy.ops.render.render(write_still=True)

pose_off = {}
for name, p in POSES.items():
    if ONLY and name not in ONLY:
        continue
    apply_pose(p)
    pose_off[name] = offsets(None)
    if RENDER:
        render_pose(name, p.get('props', (True, True)))
    print("POSE", name, {k: tuple(round(v, 1) for v in val) for k, val in pose_off[name].items()
                         if any(abs(v) > 0.5 for v in val)})

# ---- クリップを書く ----
for cname, c in CLIPS.items():
    if ONLY:
        break
    keys = c['keys']   # [(時刻, 姿勢の名前 or None=待機のまま)]
    rows = []
    prev = None
    for t, pn in keys:
        if pn is None:
            off = {n: (0.0, 0.0, 0.0) for n in TORSO + ARMS}
        else:
            apply_pose(POSES[pn])
            off = offsets(prev)
        rows.append((t, off)); prev = off
    lines = ["# TPSBuildAction custom animation clip v1"]
    if c.get('note'):
        lines.append("# " + c['note'])
    lines.append(f"CLIP name={cname} fps=30 duration={c['duration']} loop={1 if c.get('loop') else 0} "
                 f"blend={c.get('blend', 'Hold')} fadeIn={c.get('fadeIn', 0.05)} fadeOut={c.get('fadeOut', 0.1)}")
    bones = c.get('bones', TORSO + ARMS)
    for n in bones:
        for ci, ch in enumerate(('RotX', 'RotY', 'RotZ')):
            vals = [off[n][ci] for _, off in rows]
            if max(abs(v) for v in vals) < 0.5:
                continue
            for k, (t, off) in enumerate(rows):
                tg = 'Flat' if (k == 0 or k == len(rows) - 1 or c.get('flat')) else 'Auto'
                lines.append(f"KEY bone=mixamorig:{n} ch={ch} t={t:g} v={off[n][ci]:.1f} in=0 out=0 interp=Hermite tangent={tg}")
    path = os.path.join(OUT, cname + ".clip.txt")
    with open(path, 'w', newline='\r\n') as fp:
        fp.write("\n".join(lines) + "\n")
    print("CLIP", cname, len(lines) - 2, "keys ->", path)
print("DONE")
