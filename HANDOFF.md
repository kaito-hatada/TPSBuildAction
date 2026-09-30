# HANDOFF

更新日: 2026-09-30

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- 参考資料: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）/ [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md) / **[docs/Fortnite_プレイヤー視点分析書.md](docs/Fortnite_プレイヤー視点分析書.md)（建築・編集のアニメ・演出・カメラを Fortnite に寄せる時に読む。動画1・動画2 の分析。9/30）**

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは必ず絶対パスで Claude のフォルダを指す**。
- 作業の始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work`（ゲーム起動中でも可。ビルドの前にゲームを閉じてもらう）→ push も確認してから。
- **現在: `hatada` = `origin/hatada`（9/30 に push 済み。建築・編集のアニメ `a987114` まで）**。この HANDOFF の更新だけ `claude-work` にある（次の作業のついでに取り込む）。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、調整中の `TutorialStageLayout*.txt`、**`assets/animation/custom/BuildSwing.clip.txt`（依頼者が調整中）**、`assets/texture/Title_BG.png.png`、`DebugBootScene.txt` / `DebugStage.txt`（無害）。
- **依頼者はクリップ（`*.clip.txt`）を Animation Editor で自分で調整する**。Claude がクリップを書き換える時は、先に依頼者のフォルダの版を読み、未コミットの変更があれば扱いを確認し、元の版を scratchpad に控える。

---

## 1. 今回実装した内容（9/30 建築・編集のアニメ）

依頼者の実機確認 OK。push 済み。参考: [docs/Fortnite_プレイヤー視点分析書.md](docs/Fortnite_プレイヤー視点分析書.md) §12.4（動画1＝プレイヤー視点 / 動画2＝ドローン 0.5倍速。動画2 の秒 → 動画1 の秒の対応表あり）。

- **建築モード中は左手に設計図・右手に鉛筆を持って構える**（`BuildStance`）。編集中は設計図を少し下げる（`EditStance`）。
  - 新しい重ね方 **`blend=Hold`**（`CAnimationClip::BlendMode::Hold`）: 腕（肩・腕・手・指）は**待機(Idle)の1コマ目＋ずらし量で置き換え**、胴体などは Additive。歩いても構えが崩れない（Fortnite も走る時は構えたまま）。
  - ダッシュ中・よじ登り中は持ち物を消して素手（Mixamo のまま）。やめると `BuildReturn`（設計図が低い所から戻る）。
  - 状態は GameScene が毎フレーム `PlayerAnimationComponent::SetBuildPose(None/Build/Edit)` で渡す（`GameScene::OnUpdate` の最後）。
- 1回だけ重ねる動き: **`BuildEquip`**（建築モードに入った瞬間。設計図を右の顔の横へ縦に掲げてから構える 0.45秒）/ **`BuildPlace`**（置いた時。鉛筆の右手を前へ 0.4秒）/ **`BuildPlaceUp`**（足元より 0.8マス以上高い所に置いた時。右手を上へ）/ **`EditTap`**（編集で新しいマスを選ぶたび・リセットした時 0.28秒）。以前の `BuildSwing` はクリップとして残しているが、置いた時には使わない。
- **持ち物の見た目**: `PlayerAnimationComponent::DrawBuildProps`（青い設計図の板＋白い線、黄色い鉛筆）。手の骨の位置は `CAnimationMesh::GetBoneModelMatrix`（新規。CP932 のファイルなのでバイト単位で追記）。手首→中指の付け根＝10.16cm を基準に大きさを決める。
  - **設計図は左手のひらの上**（依頼者の指摘で2回直した）: 中心は手の枠で (3, 7, -4.5)cm・30x22cm。**ゲーム（左手系）では palm = finger × knuckle の + 側が手の甲、Blender（右手系）では + 側が手のひら**なので、`build_poses.py` の PROPS は z を逆（+4.5）にしてある。左手の指は -15° でまっすぐ（曲げると指先が板を突き抜ける）。確かめる時は真上から撮って、板が手を覆っているか見る。
- **クリップの作り方（新しい道具）**: `tools/anim_retarget/pose_ybot.py` ＋ 姿勢の定義 `build_poses.py`。上腕・前腕・手の**向き（体から見た方向）**と指の曲げで Y Bot に姿勢を付け、ゲームの値に直してクリップを書く。`render` で前・横・後ろ・ゲームのカメラから描き、参考動画と並べて直す。
  - `blender -b --python tools/anim_retarget/pose_ybot.py -- tools/anim_retarget/build_poses.py assets/animation/custom` でクリップ7本を書き直す（**Animation Editor で手直ししたら上書きされるので注意**）。
  - 姿勢だけ描く: `... -- build_poses.py <出力> render stance,edit_tap`
- 検証用の台本コマンド `YAW_FOLLOW_DEADZONE <度>`（180 でカメラを回してもキャラが向きを変えない＝横・前から撮れる）。

## 1-1. 前回（9/29 ステージ外の制御）

依頼者の実機確認 OK。push 済み。

- **ステージの範囲 = ステージの床・階段のマス + とげ床（SPIKES）の範囲**（`StageBounds`。`GameScene::RebuildStageBoundsIfNeeded` がピースの数・位置が変わった時だけ作り直す。エディタでステージを直しても追従）。壁は外周の線の上に立つので範囲に含めない。高さは見ない。
  - 使うのは **objects を使うステージ（新チュートリアル）のプレイ中だけ**。ステージ作成モード・Prototype・FreeBuild では何もしない。
  - 注意: 台本の `PLACE_GRID` はステージのピース扱いなので、範囲の外に置くと範囲が広がる。
- **キャラは範囲の外へ出られない（見えない壁）**: `PlayerBuildingCollisionComponent` の最後で、範囲の中→外へ出る動きの「外へ向かう成分だけ」打ち消す（押し出さないのでカメラが震えない。斜めは外周に沿って滑る）。外周の手前 半径×0.5 で止める。外周の近くから始まった時は中心だけで判定（閉じ込めない）。1フレームに 150 以上動いた時（復活・TELEPORT）は止めない。
- ぶつかった時: 近くの外周に**赤い格子の板**（`StageBoundaryRenderComponent`。ぶつかった後 1.2 秒で消える・外周から外へ 22 ずらして描く）＋画面上部に**警告文「これより先はステージの外です」**＋ SE `StageBoundary`（押し付けている間は1秒おき）。
- **範囲の外には建築できない**: `GetStagePlacementBlock`（旧 `IsPlacementBlockedByStageObjects` の中身。理由を返す）。床・階段はマスが全部範囲内、壁は線の両側どちらかが範囲内なら可。赤いプレビューの所へ置こうとすると **SE `BuildDenied`（ブブッ）**、理由が範囲外なら「ステージの外には建築できません」、建築禁止エリアなら「ここは建築禁止エリアです」。迫る壁・重なり等の他の理由は SE だけ。
- SE は ffmpeg で作った仮の音（`assets/sound/se/se_build_denied.wav` / `se_stage_boundary.wav`）。
- ついでに直した既存の不具合: HUD フォントの焼き直しで日本語の字の一覧を空にしていなかったため、**後から `RequestHudGlyphs` で頼んだ漢字が Small/Body/Large で「?」になっていた**（`system/ImGuiSystem.cpp`）。
- 検証用の台本コマンド `ASSERT_STAGE_BOUNDS <x> <z> <0|1>`（範囲のマス数・有効かも返す）。

## 1-2. 前回（9/29 ジャンプの作り直し）

依頼者の実機確認 OK（「完璧」）。push 済み。

- **`JumpAir` / `JumpLand` を UE5 テンプレートのアニメから写して作り直した**。動画から角度を目で読む方式は、骨の軸の取り違え（左足が後ろへ曲がる）とプルプルが出たので廃止。
  - `JumpAir` = UE の `MM_Jump`（28コマ）を 3コマおき 10キー。時刻は秒ではなく**空中の進み具合**（0=踏み切り / 0.5=頂点 / 1=着地の直前）。足場から落ちた時は 0.9 で固定。
  - `JumpLand` = `MM_Land` の 1〜19コマ（0.6秒）を 2コマおき。膝を曲げたまま着地 → 沈み込み → 立つ。足が床の高さのままになるよう `Hips PosY`（単位はセンチ相当）で腰を下げる。最後は 0 へ寄せてある。
  - 元の FBX: `C:\Users\kaito\Downloads\UE_Jump.FBX` / `UE_Land.FBX` / `UE_Fall_Loop.FBX`（未使用。長い落下に使える）。Quinn・30fps。
  - Epic のコンテンツは UE 専用の条件のものがあるので、全コマそのまま持ち込まず要所のキーだけにしている。
- **UE（や他の FBX）から写す道具 `tools/anim_retarget/`**（手順は下）。

### 骨の軸とゲームの値（確定。クリップを作る時に使う）
- 背骨 Spine/Spine1/Spine2・腰 Waist: X- = 前へ倒す。roll(Z)+ = 右へ傾く。腰の根元 Hips: Y が縦。
- 腕 Arm（待機の姿勢。9/29 に計測・撮影で確認）: **X+ = 主に横へ開く（少し前）、右腕 Z+ = 後ろへ**。以前の「X+ = 前へ振る」は誤り。
- 太もも UpLeg: X- = 前へ。Y 右+ / 左- で外へねじる。右 Z+ = 内へ寄る・左 Z+ = 外へ。膝 Leg: X+ = 曲げる（すねが後ろへ）。
- 向きは横からではなく後ろ・前から判断する。
- **ゲームの値と回転**: ずらし回転は `CreateFromYawPitchRoll(Y, X, Z)` を骨のローカルで先に掛ける。FBX（右手系）の骨ローカル回転を ZXY のオイラー (x, y, z) に分けると **ゲームの値 = (-x, -y, +z)**（Assimp の ConvertToLeftHanded）。Blender の骨の軸 = FBX の骨の軸。
- **X が ±90° を越えると Y・Z が暴れる**（ZXY の真ん中の軸）。膝・肘のように大きく曲げる骨は、曲げの軸だけに値を入れる。手で打つ時も同じ（補間でねじれてプルプルする）。

### UE（や他の FBX）から写す手順（`tools/anim_retarget/`）
1. 依頼者が UE でアニメーションを右クリック → エクスポート → FBX（Export Preview Mesh オン・FBX 2020）。1本ずつ別ファイル。
2. `blender -b --python tools/anim_retarget/retarget.py -- <FBX> <出力フォルダ> <タグ> 1-<最後のコマ>:1 [render]`（Blender は `C:\Program Files\Blender Foundation\Blender 5.2\blender.exe`）
   → `offsets_<タグ>.csv`（待機 `Anim_Idle` の1コマ目からのずらし量＋足を床に保つ `Hips.PosY`）。`render` で Y Bot の姿勢を後ろ・横から描き、UE と並べて確かめる。
3. `rampcut.sh`（途中で切り、最後を 0 へ寄せる）→ `csv2clip.sh <csv> <clip> <名前> <コマの間隔> <最後のコマ> <秒>`。
4. ゲームを起動し直して（クリップは起動時にだけ読む）`OVERLAY_PLAY` と本物の動きで撮る。

---

## 2. 現在正常に動作している内容

- 本編の通しプレイ（新チュートリアル）: 移動（前後左右・斜め・ダッシュ）・ジャンプ・落下・建築・編集・ギミック・ゴール・死亡と復活。
- Y Bot のアニメ: 待機・歩き・後ろ歩き・横歩き・ダッシュ（始まり/終わり）・ジャンプ（UE 版）・着地（UE 版）・落下・よじ登り・建築の構え/持ち替え/置く・編集の構え/突き（9/30）。
- Animation Editor（通常プレイ・ステージエディタ）: 部位→関節の選択・腰・コマの操作・← / → のコマ送り・Undo/Redo・カーブエディタ・保存。
- ポーズ画面・設定画面、迫る壁の近くのカメラ、遠隔検証サーバ、ステージエディタ。

---

## 3. 主な変更ファイル

**9/30 建築・編集のアニメ**

| ファイル | 内容 |
|---|---|
| `assets/animation/custom/BuildStance` / `EditStance` / `BuildEquip` / `BuildReturn` / `BuildPlace` / `BuildPlaceUp` / `EditTap` `.clip.txt`（新規） | 構え・1回の動き（`build_poses.py` から生成） |
| `tools/anim_retarget/pose_ybot.py` / `build_poses.py`（新規） | 姿勢の向き → Y Bot → クリップ。確認用の描画付き |
| `Component/Player/PlayerAnimationComponent.*` | 構えの層・`Hold` の重ね方・持ち物の描画・`SetBuildPose` |
| `system/CAnimationClip.h` / `CAnimationClipIO.cpp` / `PlayerAnimationEditor.cpp` | `blend=Hold` |
| `system/CAnimationMesh.h`（CP932） | `GetBoneModelMatrix` |
| `scene/GameScene/GameScene.cpp` / `GameSceneBuild.cpp` / `GameSceneEdit.cpp` / `GameSceneInternal.h` / `GameSceneDebugScript.cpp` | 構えの状態・置く/突くの再生・`YAW_FOLLOW_DEADZONE` |
| `DebugScript.txt` | 置いた時は `BuildPlace`・建築モードに入った時は `BuildEquip` の確認 |
| `docs/Fortnite_プレイヤー視点分析書.md` / `docs/images/fortnite/` | 動画1・動画2 の分析 |

**9/29 ステージ外の制御**

| ファイル | 内容 |
|---|---|
| `GameObject/Stage/StageBounds.{h,cpp}`（新規） | 範囲のマスの集まり・点/矩形の判定・近くの外周の辺 |
| `Component/Renderer/StageBoundaryRenderComponent.{h,cpp}`（新規） | ぶつかった時の赤い格子の板 |
| `Component/Player/PlayerBuildingCollisionComponent.*` | 見えない壁（外へ向かう成分を打ち消す） |
| `scene/GameScene/GameSceneStageObjects.cpp` | 範囲の作り直し・`GetStagePlacementBlock`・`ASSERT_STAGE_BOUNDS` |
| `GameScenePlay.cpp` / `GameSceneBuild.cpp` / `GameSceneDraw.cpp` / `GameScene.cpp` / `GameScene.h` / `GameSceneInternal.h` | 警告文・SE・組み込み |
| `system/Sound/SoundTypes.h` / `SoundManager.cpp` / `assets/sound/se/*.wav` | SE 2種 |
| `system/ImGuiSystem.cpp` | 後から頼んだ漢字が出ない不具合 |
| `TutorialScript.txt` | B-1 ステージの範囲のテスト（逆の期待値の確認込み） |

新しいクリップを場面で再生するには `PlayOverlayClip("<名前>")` を1行足す（置いた時は `GameSceneBuild.cpp` の `TryPlacePreviewWall` の最後）。

---

## 4. 実施済みのビルド・テスト・検証

- ビルド: 9/30 Debug / Develop / Release x64 成功（警告なし）。
- 建築・編集のアニメ（9/30）: Blender で Y Bot の姿勢を前・横・後ろ・ゲームのカメラから描き、動画1（t=132.7 後ろ）・動画2（262 正面・309 横）と並べて直した。ゲームで FreeBuild を横・前・後ろから撮影: 構え（止まる・歩く）・持ち替え・置く・頭上に置く・ダッシュ中は素手→戻る・編集の構え・突き。
- **回帰テスト6本（Develop・9/29 ステージ外の制御の後・全件通過）**: DebugScript 684/684・TutorialScript 401/401（B-1 追加後 427/427）・TutorialPlaythrough 239/239・Prototype 30/30・TutorialEditor 318/318（14 PASS）・EditorScript 2581/2581（82 PASS）。
  - **依頼者のゲームが起動中だと FPS の ASSERT が落ちる**（TutorialScript `ASSERT_GAME_FPS 45`・EditorScript `ASSERT_MIN_FPS 40`・DebugScript 344 行の迫る壁の1コマの歩幅）。変更前のクリップでも同じく落ちることを 9/29 に確認済み。閉じていれば全件通る。
- ステージ外の制御（依頼者の今の `TutorialStageLayout` の写しで遠隔確認）: 範囲 430 マス。壁の上に置いた床から外へ歩く → x=9 で止まる・斜めは外周に沿って滑る。赤い格子・警告文（漢字も表示）を撮影。範囲外の床は赤プレビューで置けず警告文が出る。ステージは高い壁で囲まれているので、外へ出られたのは「建築で壁より上に登った時」だけ（通路の中の壁の近くでは境界は出ない）。
- 見た目（ジャンプ）: UE と Y Bot に写した姿勢を Blender で後ろ・横から並べて一致を確認。ゲームで地面の上の再生（`OVERLAY_PLAY`）と本物のジャンプ（その場・歩きながら）を撮影。着地の沈み込みで足が床から浮かないことも撮影で確認。依頼者の実機確認 OK。

### 検証のコツ
- 遠隔: `tools/tps.ps1 -Start` は**パイプ付き・同じ PowerShell の Start-Job だと終わらない**。bash から `(powershell ... -Start > /dev/null 2>&1 &)` で起動し、`PING` が通るまで待つ。`-ExecutionPolicy Bypass` を付ける。
- **`tools/tps.ps1 -StopGame` は依頼者のゲームも閉じる**ので使わない。パスが `TPSBuildAction_claude` の exe だけ止める。
- **本物のジャンプは `KEY SPACE` / `KEYDOWN SPACE`**（台本の `JUMP` は状態が Jump にならず空中の姿勢が出ない）。撮影は `SHOT SEQ <間隔> <枚数>`。
- 止まった状態で `FACE_YAW 1` + `CAMERA_YAW 0` = 横、`FACE_YAW 0` + `CAMERA_YAW 0` = 後ろ。**キャラはカメラの向きへ振り向くので、横・前から撮る時は先に `YAW_FOLLOW_DEADZONE 180`** を送り `FACE_YAW 0` のまま `CAMERA_YAW 270`（右横）/`180`（前）。FreeBuild の地面は中心 1035 付近（2000 だと落ちる）。
- 骨の向きの確認は試験用のクリップ（`Zz*.clip.txt`）を作って `OVERLAY_PLAY` で撮り、終わったら消す（残すとテストに混ざる）。
- 動画は ffmpeg（`CLAUDE.md` §4.1）。`drawtext` は fontconfig が無く使えない。出力は `%02d` の連番名にする。

---

## 5. 未解決の問題

0. ステージ外の制御（実機確認 OK）を後で調整するなら: 警告文の文言・位置（画面の上から 20%）、赤い格子の色・濃さ・出ている時間（`StageBoundaryRenderComponent.cpp` の先頭の定数）、SE の音（仮）、外周の手前で止める距離（半径×0.5）。範囲を手で足したい場所が出たら objects に `PLAYAREA` のような行を足す案がある（未実装）。
1. 依頼者の `GameSceneDebugSettings.txt` は `PlayerJumpPower 420` / `PlayerGravity 980`（滞空約0.86秒）。コードの既定値 327 / 595（約1.1秒）に合わせるかは依頼者の判断（今のジャンプはこの滞空で OK をもらっている）。
2. `JumpAir` は Animation Editor の Play ではゲームと同じ見え方にならない（時刻＝空中の進み具合のため）。確かめるにはゲームでジャンプする。
3. 依頼者の環境で Develop が 55 FPS 前後になることがある。
4. 以前からの課題: 設計勉強資料のパス表記が古い（`tools/study_deck.json`）／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。

---

## 6. 次に行う作業

### 6-1. 建築・編集のアニメ（9/30 実装）の実機確認と調整
- 依頼者の実機確認で直したい所を聞く（構えの高さ・設計図の角度・動きの速さ・持ち物の大きさ）。直す時は `tools/anim_retarget/build_poses.py` の値を変えて `pose_ybot.py` で書き出す（Animation Editor で手直しした時は、その版を正とする）。
- 分析書 §8 の残りの候補: 見上げ・見下ろしで背骨を反らす層（§3.6）、置いた後の組み上がりの演出（§4.2）、編集の確定・リセット後の組み上がり、オレンジの光（§4.3）。
- ツルハシは今のゲームに無い（武器も無い）ので、ツルハシの持ち替え（`BuildEquip` の逆）は作っていない。
- **依頼者は `BuildSwing.clip.txt` を調整中（未コミット）**。今は置いた時に使っていない（`BuildPlace` に変更）。残すか消すかは依頼者に確認。

### 6-2. その他
1. 以前からの課題（§5-4）から選んで対応。
2. 第1回審査会（10/10）に向けた資料・動画の仕上げ（ジャンプが新しくなったので紹介動画を撮り直すか確認）。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（C++ を変えた時。通常の出力先）。
- **回帰テスト6本が全件通過**（依頼者のゲームを閉じた状態で）。新しい検証には逆の期待値の確認（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` か `KEY` で実際に動かして確かめる。
- テストが落ちた時は、まず「今回の変更が原因か」を切り分ける（変更を戻して同じテストを流す）。環境要因なら報告に根拠を添える。
- 見た目の修正は、**直す前の症状を撮影で再現**し、直した後も撮影で確かめる。参考動画・UE と同じ角度で並べる。
- 新規 C++ ファイルは **UTF-8 BOM 付き・CRLF**。`sed -i` は改行を LF にするので C++ には使わない。CP932 のファイルはバイト単位で編集する。`.vcxproj`（BOM なし）と `.vcxproj.filters`（BOM あり）の**両方**に登録する。
- 検証は**遠隔サーバを第一手段**にする。資料用の画面は `DEBUG_UI off` で撮る。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。

---

## 8. リポジトリ外の成果物・素材

| 場所 | 内容 |
|---|---|
| `C:\Users\kaito\Videos\Captures\編集済み\TPSBuildAction_紹介動画.mp4` | 紹介動画 A案（字幕あり）。同フォルダに B案（字幕なし）・字幕ファイル |
| `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx` | 就職作品の説明資料（16枚。4つのピラー） |
| 同フォルダ `TPSBuildAction_設計勉強資料.pptx` | 設計勉強資料（23枚。パス表記が古い） |
| `C:\Users\kaito\Downloads\UE_*.FBX` | UE のジャンプ・落下・着地（§1） |

- 参考動画: `C:\Users\kaito\Downloads\歩くアニメーション.mp4`（歩き・ジャンプ）/ `0秒から10秒までジャンプ、10秒以降がダッシュ.mp4` / `MicrosoftTeams-video.mp4`（横歩き・建築）。
- ツール: ffmpeg（`CLAUDE.md` §4.1）・Blender 5.2（`-b --python`）。**Python と poppler は無い**（Python は Blender の中のものを使う）。
