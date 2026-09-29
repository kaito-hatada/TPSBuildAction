# HANDOFF

更新日: 2026-09-28

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- 参考資料: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）/ [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md)

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは必ず絶対パスで Claude のフォルダを指す**。
- 作業の始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work`。取り込みは依頼者のゲームが起動中でも可（ソースだけ。ビルドの前にゲームを閉じてもらう）。
- **現在: `hatada` は JumpAir の左右分け（`75b42f2`）まで取り込み済み。UE から写したジャンプ（9/29）は `claude-work` にある（依頼者の確認後に取り込む。依頼者のフォルダの `JumpAir.clip.txt` は調整中の未コミットの変更があるので、取り込む前にどうするか確認する）**。`origin/hatada` は `d1ebf26` のまま（**未 push が多数**）。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、調整中の `TutorialStageLayout*.txt`、`assets/animation/custom/BuildSwing.clip.txt`、`assets/texture/Title_BG.png.png`、`DebugBootScene.txt` / `DebugStage.txt`（無害）。
- **依頼者はクリップ（`*.clip.txt`）を Animation Editor で自分で調整する**。Claude がクリップを書き換える時は、先に依頼者のフォルダの版を読み、書き換えてよいか確認し、元の版を scratchpad に控える。

---

## 1. 今回実装した内容（9/25〜9/28 アニメーション仕上げ）

すべて依頼者の実機確認 OK。

- **ダッシュの始まり / 終わり**: Mixamo の `Anim_DashStart.fbx`（しゃがむ）をやめ Dash の最初を使う。`DashStart.clip.txt`（一瞬前傾）/ `DashStop.clip.txt`（一瞬起きる）を重ねる。歩き⇔ダッシュ⇔後ろ歩きは**足の運び（位相）を揃えて**切り替える（`CalculatePhaseSyncedStartFrame`）。
- **足場から落ちた時**: ジャンプせずに落ちても 0.1 秒で空中の姿勢へ（`ledgeFallDelaySeconds`）。姿勢は `JumpAir` の 0.9 で固定（`ledgeFallAirPhase`）。
- **横・後ろ**: 後ろは Mixamo の `Anim_WalkBack.fbx`（状態 `WalkBack`）。左右・斜めは腰から下を進む向きへひねり（最大70°）、上半身は6割戻す（胸は真横で約28°回る）。進む向きへ傾く・一歩ごとに肩が揺れる。腕は前後の歩きと同じ（`StrafeUpper.clip.txt` は全部 0 の置き場）。
- **迫る壁の板にカメラが入り込む**: カメラの遮蔽掃査に板を追加（`GameScene::FindNearestCrusherHitDistance`）。
- **ポーズ画面の文字のにじみ**: 見出しを引き伸ばしではなく HUD フォントで描く。遠隔コマンドはポーズ中も進む。
- **ジャンプ（`JumpAir` / `JumpLand`）: 9/29 に UE5 テンプレートのアニメから写して作り直した**（手で角度を読む方式は左足が後ろへ曲がる・プルプルするので廃止）。
  - `JumpAir` = UE の `MM_Jump`（28コマ）を 3コマおき 10キー。`JumpLand` = `MM_Land` の 1〜19コマ（0.6秒）を 2コマおき。着地は膝を曲げたまま → 沈み込み → 立つ、でつながる。腰を下げる `Hips PosY`（足が床の高さのまま）入り。
  - 元の FBX: `C:\Users\kaito\Downloads\UE_Jump.FBX` / `UE_Fall_Loop.FBX`（未使用）/ `UE_Land.FBX`（Quinn・30fps）。
  - `JumpAir` の時刻は秒ではなく**空中の進み具合**（0=踏み切り / 0.5=頂点 / 1=着地の直前）。
  - UE のアニメのデータを全コマそのまま持ち込むのは避ける（Epic のコンテンツは UE 専用の条件のものがある）。要所のキーだけにしている。
  - **キーが1個しかない区間の先は最後の値のまま保たれる**（着地で空中の層が 0.1 秒で消える時に一気に戻る）。
- **Animation Editor（Debug/Develop 限定）**:
  - 「頭・胴 → **腰**」＝ `Waist`（実際の骨ではなく、角度を背骨3本へ等分。X マイナスで前のめり / プラスで反る。脚は動かない）。旧「腰」(Hips) は「腰の根元(全身ごと)」。
  - **コマの操作**: Copy / Cut / Paste（Ctrl+C/X/V）、Delete Frame、チェックしたコマだけ残す一括削除。変更は必ず確認ダイアログ（変更前のコマ -> 変更後のコマ・上書き数・消えるコマ）。Ctrl+Z で戻せる。
  - keys: の列は折り返し・今のコマはオレンジ。**← / → で前 / 次のキーのコマへ**（窓は `NoNavInputs`）。
- **補間の手順（依頼者が「補間して」と頼んだ時）**: 今の自動補間の曲線の値でキーを足す（PowerShell で Hermite を計算。値が変わらないチャンネルや前後にキーが無い時刻には足さない。着地の前の脚だけ 0.80→1.00 の 40% / 25% に置く）。読み込み時に接線は自動で付け直されるので、足すキーは `in=0 out=0 interp=Hermite tangent=Auto` でよい。**PowerShell 5.1 の .ps1 に日本語を書く時は UTF-8 BOM 付き**（無いと行が壊れる）。

### 骨の軸（確定。クリップを作る時に使う）
- 背骨 Spine/Spine1/Spine2・腰 Waist: X- = 前へ倒す。roll(Z)+ = 右へ傾く。
- 腰の根元 Hips: Y が縦。+ で右を向く（Z で回すと体が寝る）。
- 腕 Arm（待機の姿勢で 9/29 に計測・ゲームで撮影して確認）: **X+ = 主に横へ開く**（少し前）、**Z+（右腕）= 後ろへ**。以前の「X+ = 前へ振る / Z = 横へ上げる」は誤り。
- 太もも UpLeg: X- = 前へ。Y を右 + / 左 - で外へねじる。Z+（右）= 内へ寄る・左は Z+ で外へ（がに股）。膝 Leg: X+ = 曲げる（すねが後ろへ）。
- 向きは横からではなく後ろ・前から判断する（取り違えやすい）。
- **ゲームの値と回転の関係**: ずらし回転は `CreateFromYawPitchRoll(Y, X, Z)` を骨のローカルで先に掛ける。FBX（右手系）の骨ローカルの回転を ZXY のオイラーに分けた (x, y, z) に対し、**ゲームの値 = (-x, -y, +z)**（Assimp の ConvertToLeftHanded で Z が反転するため）。Blender の骨の軸は FBX の骨の軸と同じ（読み込みの初期設定）。
- **X が ±90° を越えると Y・Z が暴れる**（ZXY の真ん中の軸）。膝のように大きく曲げる骨は X だけにする。手で打つ時も、膝で Y・Z を大きく入れると補間でねじれる（プルプルの原因）。

### UE（や他の FBX）から写す手順（`tools/anim_retarget/`）
1. 依頼者が UE でアニメーションを右クリック → エクスポート → FBX（Export Preview Mesh オン）。
2. `blender -b --python tools/anim_retarget/retarget.py -- <FBX> <出力フォルダ> <タグ> 1-<最後のコマ>:1 [render]`
   → `offsets_<タグ>.csv`（骨ごとのゲームの値。待機 `Anim_Idle` の1コマ目からのずらし量＋足を床に保つ `Hips.PosY`）。`render` で Y Bot の姿勢を後ろ・横から描く（UE と並べて確かめる）。
   - 骨の対応: 胴体（pelvis/spine_02/03/05/neck_01/head）は「休みの姿勢からワールドで回った量」、手足は「骨の向き＋蝶番の軸」で合わせる。膝の軸は UE は一番曲げたコマの calf のローカル軸、Y Bot は Leg の -X。
3. `tools/anim_retarget/rampcut.sh`（途中までで切り、最後を 0 へ寄せる）→ `csv2clip.sh <csv> <clip> <名前> <コマの間隔> <最後のコマ> <秒>`。
4. ゲームを起動し直して `OVERLAY_PLAY` と本物の動きで撮る。

---

## 2. 現在正常に動作している内容

- 本編の通しプレイ（新チュートリアル）: 移動（前後左右・斜め・ダッシュ）・ジャンプ・落下・建築・編集・ギミック・ゴール・死亡と復活。
- Y Bot のアニメ: 待機・歩き・後ろ歩き・横歩き・ダッシュ（始まり/終わり）・ジャンプ・着地・落下・よじ登り・建築の腕振り。
- Animation Editor（通常プレイ・ステージエディタ）: 部位→関節の選択・腰・コマの操作・← / → のコマ送り・Undo/Redo・カーブエディタ・保存。
- ポーズ画面・設定画面、迫る壁の近くのカメラ、遠隔検証サーバ、ステージエディタ。

---

## 3. 主な変更ファイル（9/25〜9/28）

| ファイル | 内容 |
|---|---|
| `Component/Player/PlayerAnimationComponent.{h,cpp}` | 状態 WalkBack、ダッシュの重ね・位相の同期、落下、横歩きのひねり（`UpdateStrafeTwist` / `ApplyStrafeTwist`）、腰 Waist の等分（`ApplyClipLayer`）、自己テストの橋渡し |
| `Component/Player/PlayerAnimationEditor.{h,cpp}` | 腰・コマの操作（`DrawFrameSection` / `CopyFrame` / `PasteFrame` / `DeleteFrames` / `StepToKeyFrame`）・確認ダイアログ・keys: の折り返し |
| `Component/Player/PlayerControllerComponent.{h,cpp}` | `GetLocalMoveAngle()`（カメラから見た動く向き） |
| `scene/GameScene/GameScenePlay.cpp` / `GameSceneStageObjects.cpp` / `GameScene.h` | 迫る壁のカメラ掃査 |
| `scene/GameScene/GameSceneDraw.cpp` / `GameScene.cpp` | ポーズ画面の HUD フォント・ポーズ中の遠隔コマンド |
| `scene/GameScene/GameSceneDebugScript.cpp` / `GameSceneRemoteControl.cpp` | 台本・遠隔の検証コマンド（下記） |
| `scene/StageEditor/StageEditorApply.cpp` | Animation Editor にフォーカスがある時は Ctrl+Z/Y/C/V を譲る |
| `assets/animation/custom/{DashStart,DashStop,StrafeUpper,JumpAir,JumpLand}.clip.txt` | 自作クリップ |
| `DebugScript.txt` / `TutorialScript.txt` | ダッシュ・落下・横歩き・迫る壁のカメラ・コマの操作の確認 |

台本コマンド（追加分）: `ASSERT_ANIM_STATE` / `ANIM_PHASE_SYNC` / `ASSERT_LEG_MATCH_MIN` / `ASSERT_STRAFE_YAW` / `ANIM_STRAFE_FORCE <度>|off`（止まったまま腰のひねりを確かめる）/ `OPEN_SETTINGS <タブ>` / `SELFTEST_ANIM_FRAMEOPS` / `ANIM_EDITOR_FRAMEOP copy|cut|paste|delete|ok|cancel|undo|bulk|next|prev <秒>` / `ANIM_EDITOR_BONE <骨>`。遠隔 `GET ANIM` に `strafe=`、`LOG ANIM` に `legmatch,overlay,ow`。

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（最終 9/28、← / → のコマ送りの後）。Release の exe にエディタの文字列が入らないことを確認済み。
- **回帰テスト6本（Develop）**（最終 9/28）: DebugScript 684/684・TutorialScript 401/401・TutorialPlaythrough 239/239・Prototype 30/30・TutorialEditor 318/318（14 PASS）・EditorScript 2581/2581。
  - **FPS の ASSERT は環境で落ちる**: 依頼者のフォルダのゲームが起動中だと GPU を分け合って FPS 30〜40 になり、TutorialScript（`ASSERT_GAME_FPS 45`）・EditorScript（`ASSERT_MIN_FPS 40`）が落ちる。9/28 は変更前の exe でも同じく落ちることを確認。DebugScript 620 行の `ASSERT_OVERLAY none`（腕振りが終わるか）も負荷の高い全体実行の時だけ落ちることがあり、単独では通る。
  - `DebugStage.txt` に FreeBuild が残っていると DebugScript が `ASSERT_LIVES` で落ちる（遠隔で `-Stage FreeBuild` 起動した後は消す）。
- 見た目はすべて遠隔サーバの撮影で確認（直す前の再現と直した後）。依頼者の実機確認もすべて OK。
- **ImGui へのキー入力（Ctrl+Z / 矢印など）は自動では送れない**。仕組みは自己テスト（`SELFTEST_ANIM_UNDO` / `SELFTEST_ANIM_FRAMEOPS`）と `ANIM_EDITOR_FRAMEOP` で確認し、キー操作そのものは依頼者の実機で確認。

### 検証のコツ
- 遠隔: `tools/tps.ps1 -Start` を**パイプ付きで呼ぶと終わらない**（ゲームが出力をつかむ）。起動は `Start-Job { ... *> $null }` で別にし、`PING` が通るまで待ってからコマンドを送る。
- **`tools/tps.ps1 -StopGame` は依頼者のゲームも閉じる**ので使わない。パスが `TPSBuildAction_claude` の exe だけ止める。
- 移動中はキャラがカメラの向きを向くので横から撮れない。止まった状態なら `FACE_YAW 1` + `CAMERA_YAW 0` で横、少し `KEY W` で歩かせてから止めると後ろ姿。
- 骨の向きの確認は、試験用のクリップ（`Zz*.clip.txt`。クリップは起動時にだけ読むのでゲームを起動し直す）を作って `OVERLAY_PLAY` で撮り、終わったら消す。
- ファイルを別の場所から書き戻すと更新日時が古く**再コンパイルされない**。書き戻したら日時を更新してからビルドする。

---

## 5. 未解決の問題

1. 依頼者の `GameSceneDebugSettings.txt` はまだ `PlayerJumpPower 420` / `PlayerGravity 980`（滞空約0.86秒）。コードの既定値 327 / 595（約1.1秒・参考動画は約1.05秒）に合わせるかは依頼者の判断。
2. 依頼者はジャンプなどのクリップを Animation Editor で調整中。Claude に補間を頼まれることがある（§1 の手順）。首（`Neck`）は 0.00 だけ 6.5° で空中の間ずっと保たれている（依頼は無し）。
3. `JumpAir` は Animation Editor の Play ではゲームと同じ見え方にならない（時刻＝空中の進み具合のため）。確かめるにはゲームでジャンプする。
4. 依頼者の環境で Develop が 55 FPS 前後になることがある。
5. 未 push が多数（`d1ebf26` より後）。push するか依頼者に確認する。
6. 以前からの課題: 設計勉強資料のパス表記が古い（`tools/study_deck.json`）／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。

---

## 6. 次に行う作業

1. 依頼者の希望を聞く（アニメーションの続き・補間の依頼・審査会の準備など）。
2. アニメーションの続き: 次の自作クリップ（編集中の手の動き・建築モードに入る構えなど）。新しいクリップを場面で再生するには `PlayOverlayClip("<名前>")` を1行足す。参考動画があれば、まず分析してから（ffmpeg。`CLAUDE.md` §4.1）。
3. ジャンプの滞空（§5-1）を決める。変える時はステージ（1マスに乗れる前提）への影響を先に説明する。
4. 以前からの課題（§5-6）から選んで対応。未 push の扱いを決める。
5. 第1回審査会（10/10）に向けた資料・動画の仕上げ。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- **回帰テスト6本が全件通過**。新しい検証には逆の期待値の確認（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` か `KEY` で実際に動かして確かめる。
- テストが落ちた時は、まず「今回の変更が原因か」を切り分ける（変更を stash して同じテストを流す）。環境要因なら報告に根拠を添える。
- 見た目の修正は、**直す前の症状を撮影で再現**し、直した後も撮影で確かめる。
- 新規 C++ ファイルは **UTF-8 BOM 付き・CRLF**。`sed -i` は改行を LF にするので、C++ には使わないか、使ったら CRLF に戻す。CP932 のファイルはバイト単位で編集する。`.vcxproj`（BOM なし）と `.vcxproj.filters`（BOM あり）の**両方**に登録する。
- 検証は**遠隔サーバを第一手段**にする。資料用の画面は `DEBUG_UI off` で撮る。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。

---

## 8. リポジトリ外の成果物（審査会で使う）

| 場所 | 内容 |
|---|---|
| `C:\Users\kaito\Videos\Captures\編集済み\TPSBuildAction_紹介動画.mp4` | 紹介動画 A案（字幕あり）。同フォルダに B案（字幕なし）・字幕ファイル |
| `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx` | 就職作品の説明資料（16枚。4つのピラー） |
| 同フォルダ `TPSBuildAction_設計勉強資料.pptx` | 設計勉強資料（23枚。パス表記が古い） |

- 参考動画: `C:\Users\kaito\Downloads\歩くアニメーション.mp4`（歩き・ジャンプ）/ `0秒から10秒までジャンプ、10秒以降がダッシュ.mp4` / `MicrosoftTeams-video.mp4`（横歩き・建築）。
- 動画は **ffmpeg**（パスは `CLAUDE.md` §4.1）。Blender 5.2 がある（`-b --python` で FBX を調べられる）。**Python と poppler は無い**。
