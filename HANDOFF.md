# HANDOFF

更新日: 2026-09-20

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- 参考: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md)（§13 調整箇所、§16 実装で決まったこと）/ [docs/チュートリアルステージ_配置図.html](docs/チュートリアルステージ_配置図.html) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレント（Bash の初期位置）は依頼者のフォルダ。**コマンドは必ず絶対パス（`git -C <TPSBuildAction_claude>` 等）で Claude のフォルダを指す**。
- 作業の始め: ① Claude のフォルダで `git merge hatada`（依頼者のコミットがあれば）② 依頼者のフォルダから `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` を写す（テストは依頼者の今の設定が前提。コミットしない）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work` → push も確認してから。
- 現在: `hatada` = `claude-work` = `0e99a32`（この HANDOFF 更新のコミットを除く）。`origin/hatada` は `d1ebf26` まで push 済み（以降のコミットは未 push）。
- 依頼者のフォルダの未コミットの変更（触らない・コミットしない）: 設定ファイル4つ、`imgui.ini`、`Component/Renderer/GroundRenderComponent.cpp`、調整中の `TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`。

## 1. 今回実装した内容（9/20 分。すべて `hatada` に取り込み済み・未 push）

- **タイトル/ロード画面の背景テクスチャ**（`7e3c258`。まだ `hatada` に取り込んでいない）: `system/SceneBackground.{h,cpp}` を追加し、`assets/texture/Title_BG.png` / `Loading_BG.png` を縦横比を保ったまま画面全体に描く。画像が無い時は従来の単色背景に戻る。タイトル画像を差し替えたい時は同じファイル名で上書きするだけでよい。
- **わなの表示を「迫る壁(わな)」に揃える**（`d1ebf26`）: Hierarchy・パレット・Inspector の「種類」。`mode=Trap` を「わな」とだけ呼んでいたのをやめた。
- **やり直しでプレイヤーが建てたピースを消す**（`6ba00f2`）: GameOver / Clear 画面から Enter/Space でやり直す時、プレイヤーが置いたピースを種類に関係なく消す（階段・床など編集できない種類も）。処理は `GameScene::RestartFromResultScreen` / `RemovePlayerPlacedPieces`。
- **プレイヤーが置いたピースを Apply To Stage で保存しない**（`4046e08` / `7c2ae91`）: `BuildingPieceComponent::IsPlayerPlaced()` の印で判定。Undo の控え（`CaptureSnapshot` / `RestoreSnapshot`）にも入れない（Undo でステージのピースとして復活し、Apply に入る不具合があった）。CreateStage Mode で置いた分はこれまでどおりステージ扱い。
- **クリックで選べない問題**（`4046e08` / `7c2ae91`）: ① RespawnZone 等の見えない箱の中にあるピースを、箱より優先して選ぶ。② 階段は当たり判定が高さの真ん中の薄い板だけだったので、選択時は1段分の箱で当てる。
- **Hierarchy の Goal を「足場 + ゴールポール(旗)」の1組に**（`498ee0f`）: ツリーのどの行を選んでも Goal（足場）を選ぶ。足場を動かすと旗と到達判定も毎フレーム付いて来る（`GameScene::MoveGoalFlagTo` / `StageEditorController::SyncGoalFlagToMarker`）。あわせて、エディタが作る PlayerSpawn / Goal の足場を baseline に入れた（Reset で消えていた）。
- **ギミックフォーカスカメラの ON/OFF**（`0e99a32`）: StageManager の Inspector に「カメラ演出 → ギミックフォーカスカメラを使う」。OFF で `CAM_INTRO` / `CAM_BRACE` が再生されない（資料 8P の Before 撮影用）。`GameSceneDebugSettings.txt` に保存されるので撮影後は ON に戻す。デバッグ窓の `Camera Cue (Spike Zone)` の `Enabled` と同じ値。
- **依頼者のステージのファイルを直接修正**（コミットではなくファイル編集）: `TutorialStageLayout.txt` から、プレイヤーの建築が Apply で混入した階段4行を削除（`2 765 135 1935` / `2 1215 135 1935` / `2 2025 225 2385` / `2 2025 315 2655`）。消す前の写しはスクラッチに保管。

## 1.1 前回までの実装

- **新チュートリアル**（`5798ff8`）: 迫る壁（左右の板、挟まれると `crush` でハート−1）・とげ・建築禁止・矢印の中継地点・カメラ演出（FOV ズーム）・テキストUI。エディタのパレット／Hierarchy／Inspector（スライダー＋直接入力の2段）／SceneView／Pause 中の GameView でのテキストUIドラッグ／Apply（objects と EDITABLE も保存）。旧チュートリアルは Prototype へ。
- **9/19 フィードバック**（`412ba53` / `394f0b3`）:
  - Hierarchy で選んだ直後も F でフォーカス（ギミックも対象）。
  - 迫る壁の Thickness の上限 360。
  - 範囲の箱（テキストUIの表示範囲・建築禁止・カメラ演出のきっかけ）に6面の面ハンドル（赤=X 緑=Y 青=Z）。
  - 迫る壁は壁に加えて**宙の床・階段（マス全体の箱）でも止まる**。足元の床では止まらない。見本 CR_EX は壁だけ（プレイヤーに気づかせる狙い）。
  - 階段を持って目の前の階段を狙った時は、視点に関係なくいつもその階段を赤く染める（依頼者確定 A = 置けない）。
  - 自走検証で起動した時（`TPS_ENABLE_DEBUG_SCRIPT` / `TPS_ENABLE_EDITOR_SCRIPT`=1）は**依頼者のマウス・フォーカスを奪わない**（画面は後ろに出るのでスクリーンショットは撮れる）。
  - 新チュートリアルのテストは固定した写し `tests/TutorialStageLayout*.txt` を `TPS_SCRIPT_LAYOUT_FILE` で読む（依頼者の調整でテストが壊れない）。
- **9/20 作業フォルダの分離**（`8aec03c`）: worktree、テスト実行スクリプト `tools/`、TutorialScript の FPS 基準を 45 に。

## 2. 現在正常に動作している内容

- 新チュートリアルをスクリプトで TELEPORT なしにスタートからゴールまで通しでクリアできる。プロトタイプは前のチュートリアルと同じに動く。
- 上記すべての機能と、以前の機能（床+階段の当たり判定・Inspector の可視化・シャドウマップ等）は依頼者の実機確認 OK。9/20 分は `0e99a32`（カメラ演出の ON/OFF）を除いて実機確認 OK。
- プレイヤーが置いたピースは、やり直しで消える・Apply To Stage に入らない・Undo でも復活しない。
- 階段と、見えない箱（RespawnZone）の中のピースは SceneView のクリックで選べる。
- Hierarchy の Goal は足場と旗が一緒に動く。エディタの Reset で PlayerSpawn / Goal が消えない。
- Claude のテスト起動中も、依頼者は自分のフォルダでビルド・プレイ・ステージ調整ができる。

## 3. 主な変更ファイル

9/20 分:

- `scene/GameScene.{h,cpp}`（`RestartFromResultScreen` / `RemovePlayerPlacedPieces` / `MoveGoalFlagTo`、検証コマンド `RESTART_FROM_RESULT` / `ASSERT_PLAYER_PLACED_COUNT`）
- `scene/StageEditorController.{h,cpp}`（クリック選択 `PickPieceAlongRay`、Undo の控え、Goal のツリーと `SyncGoalFlagToMarker`、カメラ演出のチェック、検証コマンド `EDITOR_PICK_RAY` / `EDITOR_ASSERT_SELECTED_TYPE` / `EDITOR_ASSERT_GOAL_FLAG_AT` / `EDITOR_SELECT goal`）
- `scene/StageEditorObjects.cpp`（わなの表示名、Apply の除外、目印を baseline に入れる）
- `scene/GameSceneStageObjects.cpp`（カメラ演出 OFF の時は始めない）
- `Component/Building/BuildingPieceComponent.h`（`IsPlayerPlaced`）/ `GameObject/Building/BuildingManager.{h,cpp}`（`FindPieceAlongRay` に `skipMarkers` と距離）
- テスト: `TutorialEditorScript.txt`（14本）/ `EditorScript.txt`（82本）

前回までの主な変更ファイル:

- `scene/GameSceneStageObjects.cpp`（ギミックの動き・迫る壁が止まる判定・スクリプトコマンド）
- `scene/StageEditorObjects.cpp` / `scene/StageEditorController.{h,cpp}`（エディタのギミック操作・F フォーカス・面ハンドル）
- `scene/GameScene.{h,cpp}`（ステージの種類・目の前の階段の赤表示・`TPS_SCRIPT_LAYOUT_FILE`・`BEGIN_EDIT_AT` の向き指定）
- `GameObject/Stage/StageObjects.{h,cpp}`（ギミックのデータと objects ファイル）
- `system/CDirectInput.h` / `Application.cpp`（自走検証でマウスを奪わない）
- テスト: `DebugScript.txt` / `EditorScript.txt` / `TutorialScript.txt` / `TutorialPlaythroughScript.txt` / `TutorialEditorScript.txt` / `PrototypeScript.txt`、`tests/TutorialStageLayout*.txt`、`tools/run_test.ps1` / `tools/run_all_tests.ps1`

## 4. 実施済みのビルド・テスト・検証（最終: 9/20 夕方、Claude のフォルダ）

- Debug / Develop x64 ビルド成功（エラー・警告なし）。**Release はこの 9/20 分では未ビルド**（次の作業で1回通すこと）。
- 6本すべて通過（Develop）:

| スクリプト | 結果（Develop） |
|---|---|
| `DebugScript.txt` | 562/562 |
| `TutorialScript.txt` | 392/392 |
| `TutorialPlaythroughScript.txt` | 233/233 |
| `PrototypeScript.txt` | 30/30 |
| `TutorialEditorScript.txt` | 14/14 |
| `EditorScript.txt` | 82/82 |

- 9/20 に足したテスト: やり直しで建築が消える／Apply に入らない／Undo で復活しない／階段の斜面をクリックで選べる／箱の中のピースを選べる／Goal の足場を動かすと旗が付いて来る／カメラ演出 OFF で再生されない。いずれも `EXPECT_FAIL` か、修正前に FAIL することを確認済み。
- `run_all_tests.ps1` は Debug 系4本の結果行に PASS/FAIL を出さない（`Status Finished` で判断する）。
- 9/19 時点では Debug でも6本すべて通過。
- テストの注意: 通しのテストは時間ではなく条件待ち（`WAIT_POS` / `WAIT_CRUSHER` / `WAIT_GAME_STATE`）を使う。同じマスに向きの違う壁があるので `BEGIN_EDIT_AT Wall x y z yaw`。途中は関係するテストだけ Develop で流し、6本すべて（Debug・Develop）と Release のビルドは最後に1回。

## 5. 未解決の問題

0. `0e99a32`（ギミックフォーカスカメラの ON/OFF）は依頼者の実機確認がまだ。Release ビルドも 9/20 分は未実施。
0b. 依頼者が Play 中に置いたピースが、以前の Apply で `TutorialStageLayout.txt` に混入していた分は手で消した。ほかの場所にも残っていないかは未確認（怪しい時は `^2 ` の行と依頼者の意図を突き合わせる）。
1. 新チュートリアルの遊び心地は依頼者が調整中（仕様書 §13）。調整で設計の前提が変わったら `tests/` の写しとテストを更新する。
2. 迫る壁の板にカメラが入り込み、画面が赤一色になることがある（カメラのアームが板を避けない）。依頼者の指示があれば対応。
3. Debug のエディタは約 10〜47 FPS（Develop は 60）。
4. 足場判定の余裕（既定 18、依頼者は B案 9 を検討中）。
5. 当たり判定の可視化を SceneView だけに絞る件は依頼者の指示待ち。
6. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正とスクショ差し替え（8・10・12・14枚目は新チュートリアルで撮り直し）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
7. 以前からの課題: ポーズ/設定画面の文字がにじむ／Play→Stop ログ（`[一時診断]`）が Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／旧 `StageEditerScene` が残っている。

## 6. 次に行う作業

1. 依頼者が資料 `就職作品資料説明_ver2.2.pptx`（`就職作品資料\就職作品資料説明_ver2.0関連\`）のスクショを撮り直し中。8P はギミックフォーカスカメラの ON/OFF で Before/After を撮る。撮影の補助（Hide Guide Arrow / Death Feedback のような撮影用スイッチの追加、自走でのスクショ）を頼まれたら対応する。
2. Release x64 のビルドを1回通す（9/20 分は未実施）。
3. 未 push のコミット（`d1ebf26` より後の6件）を push するか依頼者に確認する。
4. 依頼者の実機確認の結果（カメラ演出の ON/OFF など）に対応する。

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- 6本のテストが Debug と Develop で全件通過。新しいテストには逆の期待値の確認（`EXPECT_FAIL` か修正前の FAIL）を入れる。移動が絡む修正は `WALK` で歩かせる。
- 3D の補助表示は通常プレイと StageEditer の両方の描画経路で確認する。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。
- 依頼者の症状は、まず再現してから直す（再現しなければ配置・視点を変える、Play→Stop のログ `debug_output/camera_probe_log.txt` や動画を見る）。
- 依頼者のステージのファイル（`TutorialStageLayout*.txt` 等）を直す時は、先にゲームを閉じてもらい、写しを取ってから該当の行だけ消す。`.hierarchy.txt` のグループが指すピース番号がずれないかも確かめる。
