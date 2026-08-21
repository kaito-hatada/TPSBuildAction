# Player Animation 仕様書

作成日: 2026-08-20  
対象プロジェクト: `TPSBuildAction`  
対象Playerモデル: `assets/model/testModel/Player_FootOrigin.fbx`  
目的: TPS建築アクションゲーム用のPlayerアニメーションを用意し、現在のC++/DirectX11プロジェクトへ実装する。

## 1. この仕様書の目的

この仕様書は、Playerに以下のアニメーションを追加するための作業内容をまとめたものです。

必須アニメーション:

1. 待機
2. 通常移動
3. ダッシュ
4. ジャンプ
5. よじ登り

ユーザーから指定動画が送付されています。

動画:

1. 動画1: `C:\Users\kaito\Downloads\歩くアニメーション.mp4`
2. 動画2: `C:\Users\kaito\Downloads\0秒から10秒までジャンプ、10秒以降がダッシュ.mp4`
3. 動画3: `C:\Users\kaito\Downloads\10秒目からよじ登り.mp4`

アニメーション素材を探す時は、上記の動画に似ているものを優先して探します。  
完全一致ではなく、無料で使用できる範囲の中から、動きの印象、速度感、姿勢、ループの自然さが近いものを採用候補にします。

注意:

- 動画ファイル名と動画番号の対応は、実際の比較作業に入る前に確認する。
- 動画1は歩くアニメーションとして確認する。
- 動画2は1本の中にジャンプとダッシュが入っているため、0秒から10秒までをジャンプ、10秒以降をダッシュとして分けて確認する。
- 動画3は10秒目からよじ登りアニメーションとして確認する。

## 2. 最終目標

Playerが操作状態に応じて、自然にアニメーションを切り替えられる状態を完成とします。

完成時にできていること:

- Playerが待機状態でIdleを再生する。
- WASD通常移動中に通常移動アニメーションを再生する。
- ダッシュ入力中に通常移動より速い印象のダッシュアニメーションを再生する。
- ジャンプ入力で1回だけジャンプできる。
- ジャンプ中はジャンプアニメーションを再生する。
- 空中では再ジャンプできない。
- よじ登り用アニメーションを素材として用意する。
- 建築システム実装後によじ登りへ接続しやすい状態にする。
- アニメーション切り替え時に大きな途切れがない。
- 足元が地面へ沈まない。
- 移動方向と見た目の向きが大きくずれない。
- Debug|x64でビルドが成功する。
- 実行確認で破綻がない。

## 3. 重要な前提

現在のPlayer移動は `PlayerControllerComponent` がTransformを直接動かしています。  
そのため、アニメーション側で移動量まで動かすRoot Motionは、最初は使いません。

基本方針:

- 移動量はC++側で制御する。
- アニメーションは見た目だけを担当する。
- Root MotionはOFFを基本にする。
- Walk / Dash はIn Placeを優先する。
- Jump / Climb は1回再生系として扱う。
- Climbの実際の移動補正は、建築システム実装時に行う。

## 4. 使用できる素材条件

使用するアニメーションは無料で取得できるものだけにします。

優先する取得元:

1. Mixamo
2. Blenderで調整した自作または加工アニメーション
3. Unreal Engine / Fabの無料アニメーション

### Mixamo

MixamoはAdobe IDがあれば無料で使用できます。  
キャラクターとアニメーションは、個人、商用、非営利のゲーム用途に使用できます。

注意:

- Mixamoへのログインは手動操作が必要です。
- Codex側でAdobe IDやパスワードを扱わないでください。
- ダウンロード操作が必要な場合は、ユーザーが手動で行う前提にします。
- Mixamo素材そのものを素材集として再配布しないでください。

### Blender

Blenderは、既存Playerモデルの確認、原点確認、スケール確認、アニメーション適用確認、FBX再書き出しに使用します。

使用予定ファイル:

```text
C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction\assets\model\testModel\blender\無題.blend
```

### Unreal Engine / Fab

FabやUnreal Engineの無料素材も候補にします。  
ただし、無料素材でもライセンス条件や出力形式が異なる可能性があります。

確認必須:

- 価格が無料か。
- Standard Licenseまたは利用可能な無料ライセンスか。
- FBXとして取得または変換できるか。
- Unreal専用形式でC++プロジェクトへ持ち込めない素材ではないか。
- Playerモデルへリターゲットできるか。

## 5. 手動操作が必要な箇所

以下はCodexだけでは完結しない可能性が高いため、手動操作が必要です。

### Mixamoログイン

ここは手動操作が必要です。

手順:

1. ブラウザでMixamoを開く。
2. Adobe IDでログインする。
3. Playerモデルをアップロードする場合は、`Player_FootOrigin.fbx` を選択する。
4. 自動リギング画面が出た場合は、指示に従って関節位置を指定する。
5. リギングが成功したら、各アニメーションを検索する。

### Mixamoダウンロード

ここは手動操作が必要です。

手順:

1. 採用候補のアニメーションを選ぶ。
2. 必要に応じて `In Place` をONにする。
3. ダウンロード設定を確認する。
4. FBXをダウンロードする。
5. 指定フォルダへ保存する。

### UnityでのImport確認

UnityのImport設定、Animator Controller作成、確認用Scene作成は、基本的にCodex側でUnity Editor Scriptを作成して自動化します。  
Unity Editor上での細かいGUI手作業は最小限にし、最後の見た目確認だけ画面、動画、スクリーンショットで確認します。

Codex側で用意する予定のEditor Script:

```text
Assets/Editor/PlayerAnimationImportSetup.cs
Assets/Editor/PlayerAnimatorControllerBuilder.cs
Assets/Editor/PlayerAnimationPreviewSceneBuilder.cs
```

自動化する内容:

1. Unityプロジェクトを作成または指定プロジェクトを開く。
2. FBXを `Assets/Player` 配下へ配置する。
3. `Character_Player.fbx` をHumanoid Avatar作成用に設定する。
4. `Anim_*.fbx` を `Character_Player.fbx` のAvatar参照に設定する。
5. Idle / Walk / Dash のLoop設定を行う。
6. Jump / Climb のLoop OFF設定を行う。
7. `PlayerAnimator.controller` を作成する。
8. Locomotion Blend Treeを作成する。
9. Jump / Climb Stateと遷移を作成する。
10. 確認用Sceneを作成する。
11. 確認用PlayerをSceneに配置する。
12. 必要ならAnimation確認用のスクリーンショットまたは動画を書き出す。

手動確認として残る可能性がある内容:

- Unity Editor上での最終的な見た目確認。
- Humanoid AvatarのBone割り当てが赤くなっていないかの確認。
- Preview再生時の足滑り、腕のねじれ、地面沈みの確認。
- CodexがUnity画面を操作できない環境だった場合のスクリーンショット共有。

### Blenderでの確認・調整

BlenderのImport、アニメーション適用、Exportは、基本的にCodex側でBlender Pythonスクリプトを作成して自動化します。  
GUIで1つずつ手作業するのではなく、スクリプトで処理してから、レンダリング画像またはスクリーンショットで見た目を確認します。

Codex側で用意する予定のBlender Python:

```text
tools/blender/player_animation_import_check.py
tools/blender/player_animation_apply_export.py
tools/blender/player_animation_render_preview.py
```

自動化する内容:

1. 指定の `.blend` を開く。
2. Playerモデル、Armature、Bone、Meshを検出する。
3. Playerモデルの原点と足元位置を確認する。
4. Animation FBXを読み込む。
5. Action名を整理する。
6. Idle / Walk / Dash / Jump / Climbを個別に適用確認する。
7. スケール、向き、足元位置の差分を記録する。
8. 必要なら確認用フレームをレンダリングする。
9. 問題がなければFBXとして別名Exportする。

手動確認として残る可能性がある内容:

- Blenderレンダリング画像を見て、動きが動画に近いか判断する。
- ArmatureやWeightの破綻を目視で確認する。
- 自動判定しにくい「自然さ」「Fortniteっぽさ」の最終判断。
- CodexがBlender GUIを操作できない環境だった場合のスクリーンショット共有。

## 6. 必要アニメーション詳細

### 6.1 待機

用途:

- Playerが何も入力していない時に再生する。
- Locomotionの基準状態にする。

検索候補:

- Idle
- Standing Idle
- Combat Idle
- Rifle Idle
- Breathing Idle
- Neutral Idle

優先したい見た目:

- FortniteのようなTPSキャラクターに近い自然な待機。
- 極端にふらつかない。
- 上半身が落ち着いている。
- ループのつなぎ目が目立たない。
- 武器や建築操作を後から追加しても違和感が少ない。

避けたいもの:

- ダンスのような待機。
- 腰や腕が大きく動きすぎるもの。
- ファンタジー魔法詠唱のような特殊ポーズ。
- 体が大きく上下して足元が浮いて見えるもの。

設定:

- Loop: ON
- In Place: ON
- Root Motion: OFF

### 6.2 通常移動

用途:

- WASDで通常移動している時に再生する。
- ダッシュより遅い移動として見えるようにする。

検索候補:

- Walk
- Walking
- Walking Forward
- Jog
- Jog Forward
- Rifle Walk
- Tactical Walk
- Standard Walk

優先したい見た目:

- TPS視点で自然に見える。
- ループ再生しても足運びが途切れにくい。
- 移動速度が速すぎない。
- 腕が大きく振られすぎない。
- Playerの前方向が分かりやすい。

避けたいもの:

- 忍び歩きのように遅すぎるもの。
- 走りに近すぎてDashとの差が分かりにくいもの。
- 横揺れが大きくカメラ越しに見づらいもの。
- Root Motion前提で大きく前進するもの。

設定:

- Loop: ON
- In Place: ON
- Root Motion: OFF

動画確認:

- 動画1を基準に、足の運び、上半身の揺れ、速度感を比較する。

### 6.3 ダッシュ

用途:

- 通常移動より速い移動をしている時に再生する。
- プレイヤーが「走っている」と分かる見た目にする。

検索候補:

- Run
- Running
- Sprint
- Fast Run
- Rifle Run
- Tactical Sprint
- Running Forward

優先したい見た目:

- 通常移動より明確に速そうに見える。
- 前傾姿勢があり、加速感が出る。
- ループ再生時に足が大きく滑らない。
- TPSカメラで後ろから見ても自然に見える。
- Fortniteの走りに近い、ゲーム向けの軽快さがある。

避けたいもの:

- 全力疾走すぎて操作レスポンスと合わないもの。
- 腕の振りが大きすぎて武器や建築操作に邪魔になりそうなもの。
- 体が左右に大きく振れるもの。
- 足の接地が不自然なもの。

設定:

- Loop: ON
- In Place: ON
- Root Motion: OFF

動画確認:

- 動画2の10秒以降を基準に、速度感、前傾姿勢、ループの滑らかさを比較する。

### 6.4 ジャンプ

用途:

- Playerがジャンプ入力をした時に再生する。
- 1回だけジャンプできるようにする。

ジャンプ仕様:

- 接地中のみジャンプ可能。
- 空中では再ジャンプ不可。
- まずは1段ジャンプのみ。
- `PlayerGroundCollisionComponent::IsGrounded()` を使って接地状態を確認する。

理想構成:

1. JumpStart
2. JumpLoop または FallLoop
3. JumpLand

最小構成:

1. Jump

最初はJump単体で実装し、必要になったらStart/Loop/Landへ分ける。

検索候補:

- Jump
- Jumping
- Jump Up
- Running Jump
- Jump Start
- Falling
- Landing

優先したい見た目:

- 地面から飛び上がる動きが分かりやすい。
- 空中姿勢が不自然ではない。
- 着地時に足が地面へ沈まない。
- 1回再生で使いやすい。
- 走りや待機からつなげても違和感が少ない。

避けたいもの:

- 宙返りやアクロバットなど、通常ジャンプに見えないもの。
- 前方へ大きくRoot Motion移動するもの。
- 着地姿勢が長すぎて操作レスポンスが悪くなるもの。
- 空中で体が大きく回転するもの。

設定:

- Loop: OFF
- In Place: 基本ON
- Root Motion: OFF

動画確認:

- 動画2の0秒から10秒までを基準に、ジャンプの高さ、滞空姿勢、着地の自然さを比較する。

### 6.5 よじ登り

用途:

- 建築した壁や段差をPlayerが上る時に再生する。
- Fortniteで壁建築を上る時のような動きに近づける。

現時点の扱い:

- 建築システムがまだ未実装のため、まずは素材と状態名を用意する。
- 実際の壁判定、移動補正、上り終わり位置の調整は建築システム実装時に行う。

検索候補:

- Climb
- Climb Up
- Climbing
- Mantle
- Mantling
- Ledge Climb
- Wall Climb
- Vault
- Climb Over

優先したい見た目:

- 手を使って壁や段差の上へ体を引き上げる。
- 1回再生で完結する。
- 開始姿勢と終了姿勢が分かりやすい。
- 上り終わりで立ち姿勢へ戻りやすい。
- FortniteのMantleに近い印象がある。

避けたいもの:

- ロッククライミングのように長すぎるもの。
- 壁をずっと登り続けるループ系。
- 体が横を向きすぎるもの。
- 手足が大きくねじれるもの。
- Root Motionが強すぎてC++側で位置合わせしづらいもの。

設定:

- Loop: OFF
- In Place: 候補によってON/OFF両方確認
- Root Motion: 基本OFF

補足:

- よじ登りはRoot Motionがあった方が自然な場合があります。
- その場合は以下の2種類を用意して比較します。

```text
Anim_Climb_InPlace.fbx
Anim_Climb_RootMotion.fbx
```

動画確認:

- 動画3の10秒目以降を基準に、手の使い方、上り終わり姿勢、動作時間を比較する。

## 7. Mixamo検索結果の記録形式

Mixamoで候補を探したら、必ず以下の形式で記録します。  
推測だけで採用しません。

### 記録テンプレート

```text
アニメーション種別:

使用:

検索:

取得元:

In Place:

Loop:

Root Motion:

再生時間:

採用理由:

気になった点:

不採用候補:
```

### 通常移動の記録例

```text
アニメーション種別:
通常移動

使用:
未定

検索:
Walk / Walking / Jog / Rifle Walk

取得元:
Mixamo

In Place:
ON予定

Loop:
ON予定

Root Motion:
OFF予定

再生時間:
未確認

採用理由:
動画1に近い足運びで、TPSの通常移動として見やすいものを採用する。

気になった点:
指定動画との比較前のため未確認。

不採用候補:
未確認
```

### ダッシュの記録例

```text
アニメーション種別:
ダッシュ

使用:
未定

検索:
Run / Running / Sprint / Tactical Sprint

取得元:
Mixamo

In Place:
ON予定

Loop:
ON予定

Root Motion:
OFF予定

再生時間:
未確認

採用理由:
通常移動より速く見え、動画2の10秒以降に近い前傾姿勢のものを採用する。

気になった点:
指定動画との比較前のため未確認。

不採用候補:
未確認
```

## 8. Mixamoダウンロード設定

### Playerモデル付き確認用

最初にUnityで動作確認するため、モデル付きFBXを1つ用意します。

設定:

```text
Format: FBX for Unity
Skin: With Skin
Frames per Second: 30
Keyframe Reduction: None
```

用途:

- UnityでAvatarを作る。
- Animation TypeをHumanoidにできるか確認する。
- PlayerモデルとAnimationの相性を見る。

### アニメーション単体

2つ目以降のアニメーションは、基本的にSkinなしで取得します。

設定:

```text
Format: FBX for Unity
Skin: Without Skin
Frames per Second: 30
Keyframe Reduction: None
```

Walk / Dash:

```text
In Place: ON
Loop: ON
```

Jump:

```text
In Place: ON優先
Loop: OFF
```

Climb:

```text
In Place: ON/OFF両方検討
Loop: OFF
```

注意:

- MixamoでIn Placeが選べないアニメーションもあります。
- 選べない場合は、そのことを記録します。
- Root Motionが含まれる素材は、Unity確認時にC++実装へ向くか判断します。

## 9. ファイル名ルール

Unity確認用とC++実装用で、分かりやすい名前にします。

### 最小ファイル名

```text
Character_Player.fbx
Anim_Idle.fbx
Anim_Walk.fbx
Anim_Dash.fbx
Anim_Jump.fbx
Anim_Climb.fbx
```

### ジャンプを分割する場合

```text
Anim_JumpStart.fbx
Anim_JumpLoop.fbx
Anim_JumpLand.fbx
```

### よじ登りを比較する場合

```text
Anim_Climb_InPlace.fbx
Anim_Climb_RootMotion.fbx
```

### 元素材名を残す場合

元のMixamo名やFab名は、ファイル名ではなくメモに残します。

例:

```text
Anim_Dash.fbx
元素材名: Sprinting
検索ワード: Sprint
取得元: Mixamo
```

## 10. プロジェクト内保存場所

現在の仮モデル周辺を壊さないよう、アニメーション素材は新しい場所に分けます。

推奨配置:

```text
assets/model/player/
├─ model/
│  └─ Character_Player.fbx
│
├─ animation/
│  ├─ mixamo/
│  │  ├─ Anim_Idle.fbx
│  │  ├─ Anim_Walk.fbx
│  │  ├─ Anim_Dash.fbx
│  │  ├─ Anim_Jump.fbx
│  │  └─ Anim_Climb.fbx
│  │
│  ├─ blender/
│  │  └─ PlayerAnimationWork.blend
│  │
│  └─ export/
│     ├─ Player_WithAnimations.fbx
│     └─ PlayerAnimationReadme.md
```

注意:

- `assets/model/testModel/Player_FootOrigin.fbx` は現在のPlayer表示に使っているため、勝手に置き換えない。
- Blender元ファイルも勝手に削除しない。
- Mixamoから落とした元ファイルと、Blenderで加工したファイルは分ける。

## 11. Unity確認用フォルダ構成

Unityで確認する場合は、以下の構成にします。

```text
Assets/
└─ Player/
   ├─ Model/
   │  └─ Character_Player.fbx
   │
   ├─ Animations/
   │  ├─ Anim_Idle.fbx
   │  ├─ Anim_Walk.fbx
   │  ├─ Anim_Dash.fbx
   │  ├─ Anim_Jump.fbx
   │  └─ Anim_Climb.fbx
   │
   └─ Animator/
      └─ PlayerAnimator.controller

Assets/
└─ Editor/
   ├─ PlayerAnimationImportSetup.cs
   ├─ PlayerAnimatorControllerBuilder.cs
   └─ PlayerAnimationPreviewSceneBuilder.cs
```

## 12. Unity Import設定

UnityのImport設定は、基本的にEditor Scriptで自動設定します。  
手動でInspectorを触るのではなく、ScriptedImporter設定、ModelImporter設定、Animator Controller生成をスクリプト化します。

実行イメージ:

```text
Unity Editorを起動
↓
Assets/Editor/PlayerAnimationImportSetup.cs を実行
↓
FBXのRig / Animation Clip設定を自動反映
↓
Assets/Editor/PlayerAnimatorControllerBuilder.cs を実行
↓
Animator ControllerとBlend Treeを自動作成
↓
Assets/Editor/PlayerAnimationPreviewSceneBuilder.cs を実行
↓
確認用Sceneを自動作成
```

注意:

- Unity Editor Scriptで設定した後も、Humanoid AvatarがValidかは必ず確認する。
- 自動化後の確認結果はスクリーンショットまたは動画として保存する。
- もしEditor Scriptで設定できない項目があれば、その項目だけ手動確認として明記する。

### Character_Player.fbx

Rig設定:

```text
Animation Type: Humanoid
Avatar Definition: Create From This Model
```

確認:

- ConfigureでBoneが正しく割り当たっているか。
- Head、Body、Arm、Legが赤くなっていないか。
- AvatarがValidになっているか。
- T-PoseまたはA-Poseに大きな破綻がないか。

### Anim_*.fbx

Rig設定:

```text
Animation Type: Humanoid
Avatar Definition: Copy From Other Avatar
Source: Character_Player.fbx のAvatar
```

確認:

- Animation Clipが認識されているか。
- Previewで再生できるか。
- Character_Playerに適用しても腕や足がねじれないか。
- スケールが変わらないか。

### Animation Clip設定

Idle:

```text
Loop Time: ON
Loop Pose: ONにできる場合はON
Foot IK: ONにできる場合はON
```

Walk:

```text
Loop Time: ON
Loop Pose: ONにできる場合はON
Foot IK: ONにできる場合はON
```

Dash:

```text
Loop Time: ON
Loop Pose: ONにできる場合はON
Foot IK: ONにできる場合はON
```

Jump:

```text
Loop Time: OFF
Foot IK: ONにできる場合はON
```

Climb:

```text
Loop Time: OFF
Foot IK: ONにできる場合はON
```

## 13. Unity Animator Controller仕様

Animator Controller名:

```text
PlayerAnimator.controller
```

### State

最低限作成するState:

```text
Locomotion
Jump
Climb
```

LocomotionはBlend Treeにします。

Blend Tree:

```text
Name: Locomotion
Parameter: MoveSpeed
Threshold:
  Idle = 0.0
  Walk = 0.5
  Dash = 1.0
```

### Parameters

```text
float MoveSpeed
bool IsGrounded
bool IsDashing
Trigger Jump
Trigger Climb
```

### MoveSpeedの目安

```text
Idle: MoveSpeed < 0.1
Walk: 0.1 <= MoveSpeed < 0.75
Dash: MoveSpeed >= 0.75
```

### 遷移

基本:

```text
Locomotion -> Jump
条件: Jump Trigger
```

```text
Jump -> Locomotion
条件: IsGrounded == true
```

```text
Locomotion -> Climb
条件: Climb Trigger
```

```text
Climb -> Locomotion
条件: Has Exit Time
```

### 注意

- JumpとClimbは1回再生。
- Idle / Walk / Dashはループ。
- Jump中にJump Triggerを再度受け付けない。
- Climb中は通常移動アニメーションへ即戻らないようにする。

## 14. Blender確認仕様

Blenderでは、現在のPlayerモデルとアニメーションの相性を確認します。  
Import、Animation適用、ExportはBlender Pythonで自動化し、目視確認はレンダリング画像またはスクリーンショットで行います。

確認対象:

```text
C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction\assets\model\testModel\blender\無題.blend
```

確認項目:

- Playerモデルの原点が足元にあるか。
- Armatureが存在するか。
- Bone名がMixamoやUnityで扱いやすい形か。
- MeshにWeightが入っているか。
- Animationを読み込んだ時にスケールが変わらないか。
- Animationを読み込んだ時に向きが反転しないか。
- 足元が床から大きく浮かないか。
- 歩き・走りのループ先頭と末尾がつながるか。
- ジャンプが1回再生で自然に終わるか。
- よじ登りの開始・終了姿勢が使いやすいか。

FBX書き出し時の確認:

```text
Include Mesh: 必要に応じてON
Include Armature: ON
Bake Animation: ON
NLA Strips: 必要に応じてON
All Actions: 必要に応じてON
Apply Transform: 慎重に確認
Scale: 1.0基準
```

Blender Pythonで自動化する処理:

```text
1. 指定blendを開く
2. PlayerモデルとArmatureを検出する
3. Animation FBXを読み込む
4. ActionをPlayer Armatureへ割り当てる
5. 指定フレームをレンダリングする
6. 足元位置、スケール、向きの情報をログに出す
7. 問題がなければExport用FBXを書き出す
```

想定スクリプト:

```text
tools/blender/player_animation_import_check.py
tools/blender/player_animation_apply_export.py
tools/blender/player_animation_render_preview.py
```

確認用出力:

```text
docs/animation_check/blender_preview_idle.png
docs/animation_check/blender_preview_walk.png
docs/animation_check/blender_preview_dash.png
docs/animation_check/blender_preview_jump.png
docs/animation_check/blender_preview_climb.png
docs/animation_check/blender_animation_check_log.md
```

注意:

- 既存の `Player_FootOrigin.fbx` は勝手に上書きしない。
- 書き出しテストは別名で保存する。
- 成功確認後に、採用ファイルだけ実装用フォルダへ移す。

## 15. C++実装方針

現在のコード方針に合わせ、Player専用Componentとして追加します。

追加予定:

```text
Component/Player/PlayerAnimationComponent.h
Component/Player/PlayerAnimationComponent.cpp
```

Playerへの追加:

```text
GameObject/Player/PlayerFactory.cpp
```

Scene側の役割:

- `GameScene` は配置情報を書く。
- Playerを構成するComponentの組み合わせは `PlayerFactory` に寄せる。
- SceneにAnimationの細かい切り替え処理を書かない。

## 16. PlayerAnimationComponent仕様

### 役割

- Playerの状態に合わせてAnimationを切り替える。
- Idle、Walk、Dash、Jump、Climbを管理する。
- ループ再生と1回再生を分ける。
- 同じAnimationへ毎フレーム切り替え直さない。
- 切り替え時の途切れをできるだけ抑える。

### 状態

```cpp
enum class PlayerAnimationState
{
    Idle,
    Walk,
    Dash,
    Jump,
    Climb,
};
```

### 最初に持たせたい関数

```cpp
void SetController(PlayerControllerComponent* controllerComponent);
void SetGroundCollision(PlayerGroundCollisionComponent* groundCollisionComponent);
void ChangeState(PlayerAnimationState nextState);
PlayerAnimationState GetCurrentState() const;
```

### Updateで見る情報

- Playerが移動中か。
- Playerがダッシュ中か。
- Playerが接地しているか。
- Jump中か。
- Climb中か。

## 17. PlayerControllerComponentへ追加する候補

アニメーション判定のため、PlayerControllerComponentから現在の操作状態を取得できるようにします。

追加候補:

```cpp
bool IsMoving() const;
bool IsDashing() const;
bool IsJumpRequested() const;
```

最初の実装:

- `IsMoving()` を追加する。
- Walk / Idle 切り替えだけ確認する。

次の実装:

- ダッシュ入力を追加する。
- `IsDashing()` を追加する。
- Dashアニメーションへ切り替える。

ジャンプ実装:

- ジャンプ入力を追加する。
- 接地中のみジャンプできるようにする。
- `PlayerGroundCollisionComponent::IsGrounded()` と連携する。

## 18. PlayerGroundCollisionComponentとの連携

ジャンプは接地状態が必要です。

使用する関数:

```cpp
bool IsGrounded() const;
```

ジャンプ可能条件:

```text
IsGrounded == true
Jump中ではない
Climb中ではない
```

着地時:

```text
Jump -> Idle
Jump -> Walk
Jump -> Dash
```

どれに戻るかは、着地時の入力状態で決めます。

## 19. Animation状態遷移

### 基本遷移

```text
Idle -> Walk
条件: IsMoving == true && IsDashing == false
```

```text
Walk -> Idle
条件: IsMoving == false
```

```text
Walk -> Dash
条件: IsMoving == true && IsDashing == true
```

```text
Dash -> Walk
条件: IsMoving == true && IsDashing == false
```

```text
Dash -> Idle
条件: IsMoving == false
```

### Jump

```text
Idle / Walk / Dash -> Jump
条件: Jump入力 && IsGrounded == true
```

```text
Jump -> Idle / Walk / Dash
条件: IsGrounded == true && Jump再生終了
```

### Climb

```text
Idle / Walk / Dash / Jump -> Climb
条件: よじ登り可能判定 && Climb入力
```

```text
Climb -> Idle / Walk / Dash
条件: Climb再生終了
```

補足:

- Climbの発動条件は建築システム実装後に確定する。
- 仕様上は先に状態だけ用意しておく。

## 20. 既存Animationクラス調査

実装前に、既存のAnimation関連クラスを必ず確認します。

確認対象:

```text
system/CAnimationData.h/.cpp
system/CAnimationMesh.h/.cpp
system/CAnimationMeshBlender.h/.cpp
system/CAnimationObject.h/.cpp
```

確認内容:

- FBXのAnimationを読み込めるか。
- 複数Animation Clipを扱えるか。
- Animationを切り替えられるか。
- ループ再生できるか。
- 再生速度を変えられるか。
- Bone行列を描画へ渡せるか。
- 現在の `StaticMeshRenderComponent` と連携できるか。
- `CStaticMesh` / `CStaticMeshRenderer` がAnimation付きMeshに対応しているか。

判断:

- 既存クラスで実現できるなら、それを優先する。
- 既存クラスで難しい場合は、最小限のPlayerAnimationComponentから始める。

## 21. C++側の実装順

### Step 1: 調査

1. `Player_FootOrigin.fbx` がBoneを持っているか確認する。
2. `CAnimation*` 系の使い方を確認する。
3. `CStaticMeshRenderer` がBone行列を受け取れるか確認する。
4. `PlayerFactory` が現在エラーなくビルドできるか確認する。
5. 既存の移動、地面判定、TPSCameraを壊さない実装位置を決める。

### Step 2: 素材確認

1. MixamoでIdle / Walk / Dash / Jump / Climb候補を探す。
2. Blenderで既存Playerモデルに適用できるか確認する。
3. UnityでImportできるか確認する。
4. 候補ごとに採用理由と不採用理由を記録する。

### Step 3: 最小実装

1. `PlayerAnimationComponent` を作成する。
2. `PlayerControllerComponent` に `IsMoving()` を追加する。
3. `PlayerFactory` で `PlayerAnimationComponent` を追加する。
4. Idle / Walkだけ切り替える。
5. Debug|x64でビルドする。
6. 実行して再生確認する。

### Step 4: ダッシュ実装

1. ダッシュ入力を決める。
2. `PlayerControllerComponent` に `IsDashing()` を追加する。
3. MoveSpeedとDash状態を分ける。
4. Walk / Dash切り替えを確認する。
5. 通常移動より速く見えるか確認する。

### Step 5: ジャンプ実装

1. ジャンプ入力を決める。
2. 接地中のみジャンプできるようにする。
3. Jumpアニメーションを1回再生する。
4. 着地後にIdle / Walk / Dashへ戻す。
5. 空中で再ジャンプできないことを確認する。

### Step 6: よじ登り準備

1. Climb用アニメーション素材を用意する。
2. `PlayerAnimationState::Climb` を用意する。
3. Climb再生テストだけできるようにする。
4. 建築システム実装後に壁判定と移動補正を接続する。

## 22. ビルド確認

最低限:

```text
Debug|x64
```

可能なら追加:

```text
Develop|x64
Release|x64
```

確認内容:

- コンパイルエラーがない。
- リンクエラーがない。
- 新規警告が増えていない。
- `PlayerFactory` でComponent追加時の型エラーが出ていない。
- Visual Studioプロジェクトへ新規ファイルが登録されている。

## 23. 実行確認

実行時に見る内容:

- 起動Sceneが `GameScene` になっているか。
- Playerが表示されるか。
- Idleが再生されるか。
- WASDでWalkへ切り替わるか。
- ダッシュ入力でDashへ切り替わるか。
- ジャンプ入力でJumpへ切り替わるか。
- 着地後にLocomotionへ戻るか。
- 足元が地面へ沈まないか。
- TPSCameraで見た時に向きが自然か。
- DebugFreeCamera使用中にPlayerが勝手に動かないか。

## 24. 不具合時の戻り先

### アニメーションが再生されない

確認:

- FBXにAnimation Clipが入っているか。
- Animation名が登録名と一致しているか。
- MeshとSkeletonが一致しているか。
- Animation更新処理が呼ばれているか。
- RendererへBone行列が渡っているか。

### モデルが崩れる

確認:

- UnityでHumanoid AvatarがValidか。
- Bone名や階層が変わっていないか。
- Blender書き出し時にArmatureが壊れていないか。
- スケールが二重にかかっていないか。

### 足が滑る

確認:

- In PlaceがONか。
- C++側のMoveSpeedとアニメーション速度が合っているか。
- WalkとDashの速度差が見た目と一致しているか。

### ループが途切れる

確認:

- Loop TimeがONか。
- 先頭フレームと末尾フレームの姿勢が近いか。
- UnityのLoop Poseで改善するか。
- 別候補のアニメーションに変更するか。

### ジャンプが2回できる

確認:

- `IsGrounded()` が正しくfalseになっているか。
- Jump中フラグを見ているか。
- 着地前にJump Triggerを処理していないか。

### よじ登り位置が合わない

確認:

- Root Motionを使うべき素材か。
- C++側で開始位置と終了位置を補正できるか。
- 壁判定の高さとアニメーションの高さが合っているか。

## 25. 完成条件

以下をすべて満たしたら完成です。

1. 無料素材のみを使用している。
2. 使用素材の取得元と採用理由が記録されている。
3. Unityで全FBXのImport確認が完了している。
4. UnityでIdle / Walk / Dash / Jump / ClimbをPreview確認できる。
5. C++プロジェクトでDebug|x64ビルドが成功する。
6. PlayerがIdle / Walk / Dash / Jumpを状態に応じて切り替えられる。
7. Climbは建築システムへ接続できる形で準備されている。
8. アニメーション切り替え時に大きな途切れがない。
9. 足元が地面へ沈まない。
10. Player移動、地面判定、TPSCameraが壊れていない。

## 26. 作業完了後READMEにまとめる内容

作業完了後、以下をREADME形式でまとめます。

1. 使用したモデル名
2. 使用したアニメーション一覧
3. 取得元
4. 検索ワード
5. In Place設定
6. Loop設定
7. Root Motion設定
8. Unity側Rig設定
9. Unity側Animator構成
10. C++側に追加したファイル
11. `PlayerFactory` への追加内容
12. 問題があったモーション
13. 採用しなかったモーション
14. 後から自作モデルへ差し替える方法
15. 手動操作が必要だった箇所

## 27. Codex作業時の注意

- ユーザーの手作業変更を勝手に戻さない。
- モデルファイル、Blenderファイルは内容確認なしに上書きしない。
- 新規C++ファイルはUTF-8 BOM付きにする。
- コメントは日本語にする。
- `Component` と `GameObject` 周りには処理意図が分かるコメントを入れる。
- `#pragma region` の書き方は既存方針に合わせる。
- `GameScene` には配置情報を書く。
- Playerを構成するComponentの組み合わせは `PlayerFactory` に寄せる。
- まず小さくIdle / Walk切り替えから始める。
- 1つ成功してからDash、Jump、Climbへ広げる。
- ビルドが通っても、実行確認が終わるまで完成扱いにしない。

## 28. 参考URL

- Mixamo: https://www.mixamo.com/#/
- Mixamo FAQ: https://helpx.adobe.com/creative-cloud/faq/mixamo-faq.html
- Unity Humanoid Import: https://docs.unity3d.com/ja/current/Manual/ConfiguringtheAvatar.html
- Unity Rig Tab: https://docs.unity3d.com/ja/current/Manual/FBXImporter-Rig.html
- Blender Animation & Rigging: https://www.blender.org/features/animation/
- Fab Documentation: https://dev.epicgames.com/documentation/en-us/fab/fab-documentation
- Fab Licenses and Pricing: https://dev.epicgames.com/documentation/fab/licenses-and-pricing-in-fab

## 29. 次チャットのCodex向け補足

この仕様書は、次チャットでCodexにそのまま渡して作業を開始するための指示書です。  
次のCodexは、まずこの補足を読んでから作業に入ってください。

### 最初にやること

1. この仕様書を最後まで読む。
2. プロジェクトの現在状態を確認する。
3. `system/CAnimation*` 系、`CStaticMesh*` 系、`PlayerFactory`、`PlayerControllerComponent`、`PlayerGroundCollisionComponent` を調査する。
4. 現在のPlayerモデルがAnimation実装に使えるか確認する。
5. いきなり実装せず、まず「既存Animation機能で実装できるか」を判断する。

### 作業の担当範囲

Codexに担当してほしいこと:

- Mixamo上で候補アニメーションを探す。
- 指定動画に似ている無料アニメーションを比較する。
- 採用候補と不採用候補を記録する。
- Unity Editor Scriptを作成し、Import設定、Animator作成、確認Scene作成を自動化する。
- Blender Pythonを作成し、Import、Animation適用、Export、確認レンダリングを自動化する。
- C++側へ `PlayerAnimationComponent` を実装する。
- `PlayerFactory` へ組み込む。
- ビルド確認とエラー修正を行う。
- 実行確認でアニメーションの再生状態を確認する。
- 完了後にREADME形式で結果をまとめる。

ユーザーの手動協力が必要になりやすいこと:

- Mixamo / Adobeへのログイン。
- CAPTCHAや2段階認証。
- Mixamoからの最終ダウンロード。
- UnityやBlenderの画面をユーザー側で最終確認する場合のスクリーンショット共有。

### 指定動画

動画はDownloadsにあります。

```text
C:\Users\kaito\Downloads\歩くアニメーション.mp4
C:\Users\kaito\Downloads\0秒から10秒までジャンプ、10秒以降がダッシュ.mp4
C:\Users\kaito\Downloads\10秒目からよじ登り.mp4
```

対応:

- `歩くアニメーション.mp4`: 通常移動の参考。
- `0秒から10秒までジャンプ、10秒以降がダッシュ.mp4`: 0秒から10秒までがジャンプ、10秒以降がダッシュの参考。
- `10秒目からよじ登り.mp4`: 10秒目以降がよじ登りの参考。

### 重要な方針

- Fortniteと完全に同じものは使わない。
- 無料で利用できる素材から、見た目が近いものを探す。
- Root Motionは最初はOFF。
- 移動量はC++側の `PlayerControllerComponent` が制御する。
- アニメーションは見た目だけを担当する。
- 最初はIdle / Walkだけの最小実装から始める。
- 成功したらDash、Jump、Climbへ広げる。
- ビルドが通っても、実行確認が終わるまでは完成扱いにしない。

### 絶対に注意すること

- ユーザーの手作業変更を勝手に戻さない。
- 既存モデル、Blenderファイル、FBXを勝手に上書きしない。
- `Player_FootOrigin.fbx` は現在のPlayer表示に使っているため、置き換える場合は必ず別名で確認してからにする。
- `system/AssimpPerse.cpp`、`system/CStaticMesh.cpp`、`system/CStaticMeshRenderer.cpp` はユーザー側または別作業の変更が含まれている可能性があるため、内容確認なしに戻さない。
- 新規C++ファイルはUTF-8 BOM付きにする。
- コメントは日本語にする。
- `Component` / `GameObject` 周りの書き方は、既存の `#pragma region` ルールに合わせる。
