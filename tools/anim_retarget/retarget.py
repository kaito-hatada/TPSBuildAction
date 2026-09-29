# UE(Quinn) のアニメを Y Bot(Mixamo) に写し、ゲームの自作クリップ用の「待機からのずらし量」を CSV に出す（9/29）。
# 使い方: blender -b --python tools/anim_retarget/retarget.py -- <UE.fbx> <出力フォルダ> <タグ> <コマ 例 1-28:1> [render]
# 出力 offsets_<タグ>.csv を csv2clip.sh でクリップにする。手順と注意は HANDOFF.md「UE から写す手順」。
import bpy, sys, math, os, csv
from mathutils import Vector, Matrix, Quaternion, Euler

argv = sys.argv[sys.argv.index("--") + 1:]
UE_FBX, OUT, TAG, FRAMES = argv[0], argv[1], argv[2], argv[3]
RENDER = len(argv) > 4 and argv[4] == "render"
PROJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
IDLE_FBX = PROJ + r"\assets\model\player\animation\mixamo\Anim_Idle.fbx"

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=UE_FBX)
ue = [o for o in bpy.data.objects if o.type == 'ARMATURE'][0]
for o in list(bpy.data.objects):
    if o.type in ('MESH', 'EMPTY'):
        bpy.data.objects.remove(o)
bpy.ops.import_scene.fbx(filepath=IDLE_FBX)
yb = [o for o in bpy.data.objects if o.type == 'ARMATURE' and o != ue][0]
scn = bpy.context.scene

# Y Bot: 待機の1コマ目を固定の姿勢にする（ゲームの空中の土台＝待機）
scn.frame_set(1)
idle_basis = {pb.name: pb.matrix_basis.copy() for pb in yb.pose.bones}
yb.animation_data.action = None
for pb in yb.pose.bones:
    pb.rotation_mode = 'QUATERNION'
    pb.matrix_basis = idle_basis[pb.name]
bpy.context.view_layer.update()

def rest_frame(arm, lname, rname):
    mw = arm.matrix_world
    r = (mw @ arm.data.bones[rname].head_local) - (mw @ arm.data.bones[lname].head_local)
    r.z = 0.0; r.normalize()
    up = Vector((0, 0, 1)); f = up.cross(r).normalized()
    return Matrix((r, f, up)).transposed()  # 列 = 右, 前, 上

F_ue = rest_frame(ue, 'thigh_l', 'thigh_r')
F_yb = rest_frame(yb, 'mixamorig:LeftUpLeg', 'mixamorig:RightUpLeg')
T = F_yb @ F_ue.transposed()  # UE のワールド向き → Y Bot のワールド向き

def uepos(n): return ue.matrix_world @ ue.pose.bones[n].head
def ybpos(n): return yb.matrix_world @ yb.pose.bones['mixamorig:' + n].head
def ue_world_rot(n): return (ue.matrix_world @ ue.pose.bones[n].matrix).to_3x3().normalized()
def ue_rest_rot(n): return (ue.matrix_world @ ue.data.bones[n].matrix_local).to_3x3().normalized()
def yb_world_rot(n): return (yb.matrix_world @ yb.pose.bones['mixamorig:' + n].matrix).to_3x3().normalized()
def yb_rest_rot(n): return (yb.matrix_world @ yb.data.bones['mixamorig:' + n].matrix_local).to_3x3().normalized()

def set_world_rot(yname, R):
    pb = yb.pose.bones['mixamorig:' + yname]
    cur = yb.matrix_world @ pb.matrix
    Mw = Matrix.LocRotScale(cur.translation, R.to_quaternion(), cur.to_scale())
    pb.matrix = yb.matrix_world.inverted() @ Mw
    bpy.context.view_layer.update()

def frame_from(prim, hint):
    x = prim.normalized()
    z = hint - x * hint.dot(x)
    if z.length < 1e-6:
        z = Vector((0, 0, 1)) - x * x.z
    z.normalize()
    y = z.cross(x)
    return Matrix((x, y, z)).transposed()

# 胴体: UE の骨が「休みの姿勢からワールドでどれだけ回ったか」を Y Bot の休みの姿勢に掛ける
TORSO = [('pelvis', 'Hips'), ('spine_02', 'Spine'), ('spine_03', 'Spine1'), ('spine_05', 'Spine2'),
         ('neck_01', 'Neck'), ('head', 'Head')]

def nz(v):
    return v.normalized() if v.length > 1e-9 else v

# 膝の蝶番の軸（どちらの体でも「骨そのものの軸」を使う。足先の向きは体によって外向きの角度が違うので使わない）
#  UE: いちばん膝を曲げたコマで「太もも×すね」を calf の骨のローカルに固定 → 毎コマ calf の向きで回す
#  Y Bot: 膝(Leg)は X まわりに曲がる（X- で すねが後ろへ）ので、軸は -X
UE_KNEE_LOCAL = {}
def _find_ue_knee_axes():
    act = ue.animation_data.action
    for s in ('l', 'r'):
        best = None
        for f in range(int(act.frame_range[0]), int(act.frame_range[1]) + 1):
            scn.frame_set(f)
            th = nz(uepos('calf_' + s) - uepos('thigh_' + s)); sh = nz(uepos('foot_' + s) - uepos('calf_' + s))
            n = th.cross(sh)
            if best is None or n.length > best[0]:
                best = (n.length, ue_world_rot('calf_' + s).transposed() @ n.normalized())
        UE_KNEE_LOCAL[s] = best[1]
        print("UE knee local axis", s, tuple(round(v, 2) for v in best[1]), "bend sin", round(best[0], 2))
_find_ue_knee_axes()

def knee_axis(g):
    return g('KNEE_AXIS')

def elbow_axis(g):
    up = nz(g('larm') - g('uarm')); fo = nz(g('hand') - g('larm')); pa = nz(g('idx') - g('pnk'))
    return up.cross(fo) + 0.3 * fo.cross(pa)

def limb_specs(s):
    S = 'Left' if s == 'l' else 'Right'
    # (Y の骨, 主軸の (始点, 終点), 補助軸)  補助軸はどちらの体でも同じ意味になるもの
    return [
        (S + 'Shoulder', ('clav', 'uarm'), lambda g: g('neck') - g('chest')),
        (S + 'Arm', ('uarm', 'larm'), elbow_axis),
        (S + 'ForeArm', ('larm', 'hand'), lambda g: g('idx') - g('pnk')),
        (S + 'Hand', ('hand', 'mid'), lambda g: g('idx') - g('pnk')),
        (S + 'UpLeg', ('thigh', 'calf'), knee_axis),
        (S + 'Leg', ('calf', 'foot'), knee_axis),
        (S + 'Foot', ('foot', 'ball'), knee_axis),
    ]

def getters(s):
    S = 'Left' if s == 'l' else 'Right'
    ue_map = {'clav': 'clavicle_' + s, 'uarm': 'upperarm_' + s, 'larm': 'lowerarm_' + s, 'hand': 'hand_' + s,
              'idx': 'index_01_' + s, 'pnk': 'pinky_01_' + s, 'mid': 'middle_01_' + s,
              'thigh': 'thigh_' + s, 'calf': 'calf_' + s, 'foot': 'foot_' + s, 'ball': 'ball_' + s,
              'neck': 'neck_01', 'chest': 'spine_05'}
    yb_map = {'clav': S + 'Shoulder', 'uarm': S + 'Arm', 'larm': S + 'ForeArm', 'hand': S + 'Hand',
              'idx': S + 'HandIndex1', 'pnk': S + 'HandPinky1', 'mid': S + 'HandMiddle1',
              'thigh': S + 'UpLeg', 'calf': S + 'Leg', 'foot': S + 'Foot', 'ball': S + 'ToeBase',
              'neck': 'Neck', 'chest': 'Spine2'}
    def gu(k):
        if k == 'KNEE_AXIS':
            return T @ (ue_world_rot('calf_' + s) @ UE_KNEE_LOCAL[s])
        return T @ uepos(ue_map[k])
    def gy(k):
        if k == 'KNEE_AXIS':
            return -yb_world_rot(S + 'Leg').col[0]
        return ybpos(yb_map[k])
    return gu, gy

# Y Bot の休みの姿勢(Tポーズ)で、各骨に「主軸・補助軸の枠」を骨のローカルで固定して持たせる
for pb in yb.pose.bones:
    pb.matrix_basis = Matrix.Identity(4)
bpy.context.view_layer.update()
LOCAL_FRAME = {}
for s in ('l', 'r'):
    gu, gy = getters(s)
    for yname, (a, b), hintf in limb_specs(s):
        Fr = frame_from(gy(b) - gy(a), hintf(gy))
        LOCAL_FRAME[yname] = yb_world_rot(yname).transposed() @ Fr
for pb in yb.pose.bones:
    pb.matrix_basis = idle_basis[pb.name]
bpy.context.view_layer.update()

IDLE_LOWEST = min((yb.matrix_world @ yb.pose.bones['mixamorig:' + n].head).z
                  for n in ('LeftFoot', 'LeftToeBase', 'RightFoot', 'RightToeBase'))

def solve_frame():
    # 毎コマ、待機の姿勢から始める
    for pb in yb.pose.bones:
        pb.matrix_basis = idle_basis[pb.name]
    bpy.context.view_layer.update()
    for un, yn in TORSO:
        R = T @ (ue_world_rot(un) @ ue_rest_rot(un).inverted()) @ T.inverted()
        set_world_rot(yn, R @ yb_rest_rot(yn))
    for s in ('l', 'r'):
        gu, gy = getters(s)
        for yname, (a, b), hintf in limb_specs(s):
            Fd = frame_from(gu(b) - gu(a), hintf(gu))
            set_world_rot(yname, Fd @ LOCAL_FRAME[yname].transposed())

BONES = ['Hips', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head'] + \
        [S + n for S in ('Left', 'Right') for n in ('Shoulder', 'Arm', 'ForeArm', 'Hand', 'UpLeg', 'Leg', 'Foot')]

def wrap180(a):
    return (a + 180.0) % 360.0 - 180.0

def to_engine_euler(D, prev_deg):
    # ZXY は X(真ん中)が ±90° を越えると同じ回転に2通りの分け方がある。
    # Y・Z が小さい方を選び、前のコマと 360° 単位で続くようにする（キーの間でねじれないように）。
    e = D.to_euler('ZXY')
    x, y, z = math.degrees(e.x), math.degrees(e.y), math.degrees(e.z)
    cands = [(x, y, z), (180.0 - x, y + 180.0, z + 180.0)]
    cands = [(wrap180(a), wrap180(b), wrap180(c)) for a, b, c in cands]
    if prev_deg is None:
        best = min(cands, key=lambda c: abs(c[1]) + abs(c[2]))
        eng = (-best[0], -best[1], best[2])
    else:
        def unwrap(c):
            eng = [-c[0], -c[1], c[2]]
            return tuple(p + wrap180(v - p) for v, p in zip(eng, prev_deg))
        opts = [unwrap(c) for c in cands]
        eng = min(opts, key=lambda o: sum(abs(a - b) for a, b in zip(o, prev_deg)))
    return eng

rng, step = FRAMES.split(':')
f0, f1 = map(int, rng.split('-'))
frames = list(range(f0, f1 + 1, int(step)))
prev = {}
rows = []
if RENDER:
    scn.render.engine = 'BLENDER_WORKBENCH'
    scn.render.resolution_x = 360; scn.render.resolution_y = 480
    scn.world = bpy.data.worlds.new("w"); scn.world.color = (0.55, 0.65, 0.8)
    scn.display.shading.light = 'STUDIO'
    camd = bpy.data.cameras.new("c"); camd.type = 'ORTHO'; camd.ortho_scale = 2.6
    cam = bpy.data.objects.new("c", camd); scn.collection.objects.link(cam); scn.camera = cam
for f in frames:
    scn.frame_set(f)
    solve_frame()
    row = {'frame': f}
    for bn in BONES:
        pb = yb.pose.bones['mixamorig:' + bn]
        D = idle_basis[pb.name].to_quaternion().inverted() @ pb.matrix_basis.to_quaternion()
        if bn.endswith('Leg') and not bn.endswith('UpLeg'):
            # 膝は蝶番: X まわりの曲げだけ取り出す（ZXY は X≒90° で Y・Z が暴れるため）
            ang = 2.0 * math.atan2(D.x, D.w)
            xdeg = -math.degrees(ang)
            if bn in prev:
                xdeg = prev[bn][0] + wrap180(xdeg - prev[bn][0])
            row[bn] = (xdeg, 0.0, 0.0)
        else:
            row[bn] = to_engine_euler(D, prev.get(bn))
        prev[bn] = row[bn]
    # 足がいちばん低い所の高さが待機と同じになるだけ腰を下げる量（Hips のローカル位置の単位＝アーマチュアの単位）
    def lowest():
        return min(ybpos(n).z for n in ('LeftFoot', 'LeftToeBase', 'RightFoot', 'RightToeBase'))
    row['HipsPosY'] = -(lowest() - IDLE_LOWEST) / yb.matrix_world.to_scale().x
    rows.append(row)
    if RENDER:
        right = F_yb.col[0]; fwd = F_yb.col[1]
        hip = ybpos('Hips')
        for vname, d in (('back', -fwd), ('side', right)):
            cam.location = Vector((hip.x, hip.y, hip.z)) + d * 6.0
            cam.rotation_euler = (-d).to_track_quat('-Z', 'Y').to_euler()
            scn.render.filepath = os.path.join(OUT, f"yb_{TAG}_{vname}_{f:03d}.png")
            bpy.ops.render.render(write_still=True)

with open(os.path.join(OUT, f"offsets_{TAG}.csv"), 'w', newline='') as fp:
    w = csv.writer(fp)
    w.writerow(['frame'] + [f"{bn}.{c}" for bn in BONES for c in ('RotX', 'RotY', 'RotZ')] + ['Hips.PosY'])
    for r in rows:
        w.writerow([r['frame']] + [f"{v:.1f}" for bn in BONES for v in r[bn]] + [f"{r['HipsPosY']:.1f}"])
print("DONE", len(rows))
