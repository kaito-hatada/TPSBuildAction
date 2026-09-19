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
- 現在: `hatada` = `claude-work`（この HANDOFF 更新のコミットまで）。`origin/hatada` は `8aec03c` まで push 済み（以降の HANDOFF 更新2件は未 push）。
- 依頼者のフォルダの未コミットの変更（触らない・コミットしない）: 設定ファイル4つ、`imgui.ini`、`Component/Renderer/GroundRenderComponent.cpp`、調整中の `TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`。

## 1. 今回実装した内容（すべて push 済み・依頼者の実機確認 OK）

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
- 上記すべての機能と、以前の機能（床+階段の当たり判定・Inspector の可視化・シャドウマップ等）は依頼者の実機確認 OK。
- Claude のテスト起動中も、依頼者は自分のフォルダでビルド・プレイ・ステージ調整ができる。

## 3. 主な変更ファイル

- `scene/GameSceneStageObjects.cpp`（ギミックの動き・迫る壁が止まる判定・スクリプトコマンド）
- `scene/StageEditorObjects.cpp` / `scene/StageEditorController.{h,cpp}`（エディタのギミック操作・F フォーカス・面ハンドル）
- `scene/GameScene.{h,cpp}`（ステージの種類・目の前の階段の赤表示・`TPS_SCRIPT_LAYOUT_FILE`・`BEGIN_EDIT_AT` の向き指定）
- `GameObject/Stage/StageObjects.{h,cpp}`（ギミックのデータと objects ファイル）
- `system/CDirectInput.h` / `Application.cpp`（自走検証でマウスを奪わない）
- テスト: `DebugScript.txt` / `EditorScript.txt` / `TutorialScript.txt` / `TutorialPlaythroughScript.txt` / `TutorialEditorScript.txt` / `PrototypeScript.txt`、`tests/TutorialStageLayout*.txt`、`tools/run_test.ps1` / `tools/run_all_tests.ps1`

## 4. 実施済みのビルド・テスト・検証（最終: 9/20、Claude のフォルダ）

- Debug / Develop / Release x64 ビルド成功。Release は起動して落ちない。
- `powershell -NoProfile -ExecutionPolicy Bypass -File <TPSBuildAction_claude>\tools\run_all_tests.ps1 -Config Develop` で6本（約15分）:

| スクリプト | 結果（Develop） |
|---|---|
| `DebugScript.txt` | 562/562 |
| `TutorialScript.txt` | 392/392（Debug も通過） |
| `TutorialPlaythroughScript.txt` | 233/233 |
| `PrototypeScript.txt` | 30/30 |
| `TutorialEditorScript.txt` | 9/9 |
| `EditorScript.txt` | 81/81 |

- 9/19 時点では Debug でも6本すべて通過。新しいテストは修正を外すと FAIL すること、または `EXPECT_FAIL` で逆の期待値を確認済み。
- テストの注意: 通しのテストは時間ではなく条件待ち（`WAIT_POS` / `WAIT_CRUSHER` / `WAIT_GAME_STATE`）を使う。同じマスに向きの違う壁があるので `BEGIN_EDIT_AT Wall x y z yaw`。途中は関係するテストだけ Develop で流し、6本すべて（Debug・Develop）と Release のビルドは最後に1回。

## 5. 未解決の問題

1. 新チュートリアルの遊び心地は依頼者が調整中（仕様書 §13）。調整で設計の前提が変わったら `tests/` の写しとテストを更新する。
2. 迫る壁の板にカメラが入り込み、画面が赤一色になることがある（カメラのアームが板を避けない）。依頼者の指示があれば対応。
3. Debug のエディタは約 10〜47 FPS（Develop は 60）。
4. 足場判定の余裕（既定 18、依頼者は B案 9 を検討中）。
5. 当たり判定の可視化を SceneView だけに絞る件は依頼者の指示待ち。
6. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正とスクショ差し替え（8・10・12・14枚目は新チュートリアルで撮り直し）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
7. 以前からの課題: ポーズ/設定画面の文字がにじむ／Play→Stop ログ（`[一時診断]`）が Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／旧 `StageEditerScene` が残っている。

## 6. 次に行う作業

1. 未 push の HANDOFF 更新2件を push するか依頼者に確認する。
2. 依頼者の次の依頼（ステージ調整のフィードバック、資料の差し替え、録画など）に対応する。

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- 6本のテストが Debug と Develop で全件通過。新しいテストには逆の期待値の確認（`EXPECT_FAIL` か修正前の FAIL）を入れる。移動が絡む修正は `WALK` で歩かせる。
- 3D の補助表示は通常プレイと StageEditer の両方の描画経路で確認する。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。
- 依頼者の症状は、まず再現してから直す（再現しなければ配置・視点を変える、Play→Stop のログ `debug_output/camera_probe_log.txt` や動画を見る）。
