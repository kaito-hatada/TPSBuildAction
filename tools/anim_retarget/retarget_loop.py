# UE(Quinn) の歩き・走りのループを Y Bot(Mixamo) に写し、ゲームがそのまま読める FBX(Anim_*.fbx と同じ形)に書き出す（2026-11-17）。
# 使い方: blender -b --python tools/anim_retarget/retarget_loop.py -- <UE.fbx> <作業フォルダ> <タグ> <ループのコマ 例 1-37> <出力 FBX> [キーの間隔 2]
#  ・写し方(骨の合わせ方)は retarget.py と同じ(そのファイルの関数を読み込んで使う)。
#  ・その場で足踏みする形にする(UE の体ごと進む動きは捨てる)。腰の上下の揺れは UE の pelvis の高さを Y Bot の腰の高さの比で写す。
#  ・ループの最後のコマ = 最初のコマ になる区間を渡す(足の形が同じに戻るコマ)。
#  ・Epic のアニメを全部のコマそのまま持ち込まないよう、写すのは間隔をあけたコマだけ(初め 2 コマおき)。間は Blender で補間して毎コマ書き出す。
#  ・最後に「1秒で進む長さ(UE)」と「Y Bot の腰の高さで割った値」を出す。ゲームの再生の速さを動く速さに合わせる時に使う。
import bpy, sys, os, math
from mathutils import Vector, Matrix

argv = sys.argv[sys.argv.index("--") + 1:]
LOOP = argv[3]
EXPORT = argv[4]
KEY_STEP = int(argv[5]) if len(argv) > 5 else 2

# retarget.py の「骨の合わせ方」までを読み込む(CSV を書く所より前)
_here = os.path.dirname(os.path.abspath(__file__))
_src = open(os.path.join(_here, "retarget.py"), encoding="utf-8").read()
_src = _src[:_src.index("rng, step = FRAMES.split(':')")]
sys.argv = [sys.argv[0], "--", argv[0], argv[1], argv[2], LOOP + ":1"]
exec(compile(_src, "retarget.py", "exec"))

f0, f1 = map(int, LOOP.split('-'))
frames = list(range(f0, f1 + 1, KEY_STEP))
if frames[-1] != f1:
    frames.append(f1)

# UE の pelvis の高さ(ループの平均) → Y Bot の腰の高さ(待機) の比で、上下の揺れを写す
def ue_pelvis():
    return ue.matrix_world @ ue.pose.bones['pelvis'].head
heights = []
for f in range(f0, f1 + 1):
    scn.frame_set(f)
    heights.append(ue_pelvis().z)
ue_mean = sum(heights) / len(heights)
for pb in yb.pose.bones:
    pb.matrix_basis = idle_basis[pb.name]
bpy.context.view_layer.update()
yb_hips_idle = ybpos('Hips').z
ratio = yb_hips_idle / ue_mean

hips = yb.pose.bones['mixamorig:Hips']
inv_world = yb.matrix_world.inverted()
poses = []
lowest_all = 1e9
for f in frames:
    scn.frame_set(f)
    solve_frame()
    target_z = ue_pelvis().z * ratio
    delta_world = Vector((0.0, 0.0, target_z - ybpos('Hips').z))
    delta_arm = inv_world.to_3x3() @ delta_world
    hips.matrix = Matrix.Translation(delta_arm) @ hips.matrix
    bpy.context.view_layer.update()
    lowest = min(ybpos(n).z for n in ('LeftFoot', 'LeftToeBase', 'RightFoot', 'RightToeBase'))
    lowest_all = min(lowest_all, lowest)
    poses.append({pb.name: pb.matrix_basis.copy() for pb in yb.pose.bones})

# 足がいちばん低い時に、待機と同じ高さで床に着くよう、腰を全部のコマで同じだけ上下させる
shift_world = Vector((0.0, 0.0, IDLE_LOWEST - lowest_all))
shift_arm = inv_world.to_3x3() @ shift_world

yb.animation_data_create()
yb.animation_data.action = None
for i, f in enumerate(frames):
    key = f - f0 + 1
    # ループの最後のコマは最初のコマと同じ姿勢にする(ゲームは最初と最後が同じなら1つとして数え、つなぎ目で止まらない)
    pose = poses[0] if i == len(frames) - 1 else poses[i]
    for pb in yb.pose.bones:
        pb.matrix_basis = pose[pb.name]
    bpy.context.view_layer.update()
    hips.matrix = Matrix.Translation(shift_arm) @ hips.matrix
    bpy.context.view_layer.update()
    for pb in yb.pose.bones:
        pb.keyframe_insert("location", frame=key)
        pb.keyframe_insert("rotation_quaternion", frame=key)

# 進む速さ(UE の体ごと進む動き)。ゲームの再生の速さを合わせるのに使う。
scn.frame_set(f0); a = ue.matrix_world @ ue.pose.bones['pelvis'].head
scn.frame_set(f1); b = ue.matrix_world @ ue.pose.bones['pelvis'].head
seconds = (f1 - f0) / 30.0
move = Vector((b.x - a.x, b.y - a.y, 0.0))
speed_ue = move.length / seconds
print("LOOP %s frames %d-%d (%.3f s) keys %d" % (TAG, f0, f1, seconds, len(frames)))
print("SPEED_UE_M_PER_S %.3f  UE_PELVIS_M %.3f  SPEED_PER_PELVIS %.3f  YB_HIPS %.3f" % (speed_ue, ue_mean, speed_ue / ue_mean, yb_hips_idle))

# Y Bot の骨だけを書き出す(UE の骨・メッシュは外す)
scn.frame_start = 1
scn.frame_end = f1 - f0 + 1
scn.render.fps = 30
for o in list(bpy.data.objects):
    o.select_set(o == yb)
bpy.context.view_layer.objects.active = yb
bpy.ops.export_scene.fbx(filepath=EXPORT, use_selection=True, object_types={'ARMATURE'},
                         add_leaf_bones=False, bake_anim=True, bake_anim_use_all_actions=False,
                         bake_anim_use_nla_strips=False, bake_anim_force_startend_keying=True,
                         bake_anim_step=1.0, bake_anim_simplify_factor=0.0)
# ゲーム(CAnimationMesh)はキーの間を補間せず「キー1つ = 1コマ(1/30秒)」で読むので、毎コマにキーを書き出す。
# 毎コマの姿勢は、上で打った間隔をあけたキーを Blender が補間した物(UE の全部のコマをそのまま持ち込まない)。
print("EXPORTED", EXPORT)
