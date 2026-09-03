# HANDOFF

更新日: 2026-09-04

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。
- 修正速度より品質優先。未確認の操作感・入力挙動を「正常」と断定しない。
- 参考: [docs/Unity_WER_gizmo分析.md](docs/Unity_WER_gizmo分析.md)（ギズモ強化の設計元）、
  [docs/手動確認チェックリスト.md](docs/手動確認チェックリスト.md)、
  承認済みプラン `C:\Users\kaito\.claude\plans\idempotent-jingling-gosling.md`

## 現在地（概要）

StageEditer = `GameScene` のサブモード。実行中 Scene は常に本物の `GameScene`。
`StageEditorController`（[scene/StageEditorController.cpp](scene/StageEditorController.cpp)）が
SceneView（編集用オービットカメラ）/ GameView（実ゲームカメラ・実プレイ）を別 RenderTarget へ描き、
ImGui パネルで同時表示。両ビューは同一 `BuildingManager` を共有し、ピース編集が即両方へ反映される。
起動時に `game.cpp` が `StageSelection::EnterStageEditorEditor(Tutorial)` を立て `GameScene` へ遷移
（`TPS_ENABLE_DEBUG_SCRIPT=1` の時だけエディタを挟まず素の GameScene 起動 = DebugScript 回帰用）。
対象ピースは StageLayout ピース（Plain Wall/Floor/Stairs、`isEditable=false`）のみ。

SceneEditer の骨格（v1: ギズモ / スナップ / 追加削除 / Object 単位 Apply / Dirty 管理）は
既にコードへ入っており正常動作中。

**2026-09-04 追記: `STAGE_EDITER_SPEC.md` の残要件を [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md)
に沿って一括実装済み（F13 ハーネス / F4 Undo-Redo / F3 Pause-Step-F11 / F8 床吸着修正 / F9 Edge Snap /
F10 カメラ可視化 / F11 ステージチェック）。回転15度・汎用Object・Hierarchy検索・Inspector拡張・
レイアウト永続化は意図的にスコープ外（仕様書 §2 / §3-C）。詳細は下記 §1.5。**

---

## 1.5 StageEditer 完成実装（2026-09-04）

**自動検証**: `EditorScript.txt`（ルート）+ 環境変数 `TPS_ENABLE_EDITOR_SCRIPT=1` で起動すると
エディタを 1 行ずつ自動操作し、`debug_output/stage_editor_selftest.txt` に `F13..F11 PASS/FAIL` を出力する。
`TPS_ENABLE_DEBUG_SCRIPT` と同じ安全設計（環境変数が無ければ中身が何でも通常起動に影響なし）。
DebugScript とは別ゲート・別実行結果ファイル（`debug_output/editor_script_status.txt`）。
現状 `TOTAL: 7 PASS / 0 FAIL` / DebugScript 回帰 `214/214` / Debug・Develop・Release 3 ビルド成功。

- **F13 ハーネス**: `GameScene::LoadEditorScriptIfPresent` / `WriteEditorSelfTest`。
  `ExecuteDebugScriptLine` に `EDITOR_*`（操作）と各種 `ASSERT_*`（検証）を追加し、
  `StageEditorController::ExecuteScriptCommand`（単一ディスパッチ）へ委譲。`SELFTEST_BEGIN/END` で区間管理。
  デバッグ補助 `EDITOR_DUMP <name>` でピース一覧を `debug_output/<name>.txt` へ書き出す。
- **F4 Undo/Redo**: `EditorSnapshot` + `m_undoStack/m_redoStack`（上限 64）。`PushUndo()` を
  `ApplyPlacement`（ドラッグ中は開始時のみ）/`RotateSelected`/`PaletteAdd`/`DeleteSelected`/`Duplicate`/`Paste`/
  Inspector（`IsItemActivated`）に配置。`RestoreSnapshot()` は `ResetToBaseline` と同系の差分適用。
  ツールバー Undo/Redo ボタン + `Ctrl+Z` / `Ctrl+Y`。
- **F3 Pause/Step/F11/Revert**: `GameScene::OnUpdate` のエディタ分岐で
  `m_editor->IsEditorFrozenByPause()` ならゲーム更新を止め SceneView 編集だけ継続。
  `m_maxPanel`（`ComputeLayout` 冒頭で 1 パネル全域・スプリッター計算スキップ）。`F11` キー。
  `RequestPlay` で `m_playStartSnapshot` を取り、`Revert` で復元。
- **F8 床吸着修正**: `BuildingManager::TryGetFloorTopBelow(pos, radius, maxTopY, ignore, out)` 追加
  （底面より上の面は候補にしない・自己ピース除外・最も高い＝一番近い下の面を返す）。
  `TrySnapToFloor` は戻り値 1/0/-1、-1（床なし）は Console に Warning。
- **F9 Edge Snap**: `TryEdgeSnap`（`ApplyPlacement` の moveSnap 経路、Line/Grid の後・Floor の前）。
  Wall/Floor のみ対象、X/Z 各軸で最近傍面へ寄せる。ツールバー `Edge Snap` チェック + 距離。
- **F10 カメラ可視化**: `DrawCameraGizmo`（`RenderWorldInto` の SceneView 分岐）。TPSCamera の
  eye/lookat から錐台ワイヤー + 位置箱 + 向き線。ツールバー `Cam Gizmo` チェック（既定 ON）。
- **F11 ステージチェック**: `RunStageCheck()`（code: `FLOATING_PIECE` `WALL_OVERLAP` `PIECE_BURIED`
  `OUT_OF_STAGE` `NO_PLAYER_SPAWN` `NO_GOAL`。ASSERT は英数字 code で判定、message は表示専用の英語）。
  Console 刷新（Level 色分け・`Run Stage Check` ボタン・issue 行クリックで選択+Focus・`Fix` ボタン）。
  `AddLog` に Level 版オーバーロード追加。marker は `m_pieceMarkers`（id→種別）で管理、Palette に
  PlayerSpawn/Goal ボタン + Inspector に Marker Combo。マーカー実体は小さい Floor ピース。

主な変更ファイル: `scene/StageEditorController.{h,cpp}`（大半）、`scene/GameScene.{h,cpp}`、
`GameObject/Building/BuildingManager.{h,cpp}`（`TryGetFloorTopBelow`）、新規 `EditorScript.txt`。

**未確認（実機での操作感・見た目）**: F3 の Pause 中の見え方 / F10 錐台の見やすさ / F9 端吸着の感度 /
F11 チェックのしきい値（2階建てステージでの誤検出有無）。自動検証は数値・存在ベースのみ。

---

## 1. 今回実装した内容（2026-09-03〜09-04）

### カメラ・入力
- **カーソル制御**: エディタ Edit 中にカーソルが消えるバグ修正。`GameScene::UpdateCursorCaptureState()` に
  エディタ分岐。隠す/固定は「Play 中 かつ GameView フォーカス中 かつ Alt 非押下」の時だけ。
- **GameView カメラ**: Edit 中に SceneView 右ドラッグで GameView カメラも回る問題を修正
  （非 Play 分岐で `m_tpsCamera->SetMouseLookEnabled(false)`）。SceneView カメラ（`m_camera` +
  `BuildSceneViewMatrix`）は純粋な数式でコリジョン無し・ゲームの TPSCamera とは完全に別物。
- **SceneView カメラ操作を再定義**（`DrawSceneViewPanel` カメラブロック / `HandleShortcuts`）:
  - ホイール = 指数ズーム `distance *= pow(0.85, wheel)`。距離クランプ `10 / 30000`、`kFarPlane 60000`。
  - 下限 distance に達してさらにホイールインすると注視点を前方へ押し込み、ステージ内部へ walk-through。
  - **Alt + LMB ドラッグ = オービット**、**Alt + WASD = 注視点移動**（A/D 反転済み）。
  - **RMB ドラッグ上下 = ズーム微調整**、**MMB ドラッグ = パン**（左右反転済み）。
  - MMB / Alt+WASD の速度に下限（寄っていても動ける）。ホイール判定は 3D 画像矩形へのマウス内包を直接計算。
  - SceneView ウィンドウに `NoScrollbar|NoScrollWithMouse`。下部に `cam dist / target / [hover]` デバッグ表示。

### レイアウト（案B: 非ドッキング ImGui のまま自作）
- `ComputeLayout / DrawBackdrop / DrawSplitters`。全パネルを毎フレーム画面比率で `ImGuiCond_Always` 配置
  （`kPanelFlags` = NoMove/NoResize/NoCollapse/NoSavedSettings）。初期サイズと最大化で比率一致。
- 列0=SceneView/GameView, 列1=Palette, 列2=Hierarchy/Console, 列3=DebugInfo/Inspector。
  縦3+横2スプリッターで分割比変更可（`m_colFrac0/1/2` `m_splitSceneGame` `m_splitHierConsole`、永続化は未実装）。
- `GetBackgroundDrawList` に暗色バックドロップ。
- Debug Information: `DebugUI::SetInfoWindowVisible(false)` で浮遊版抑止 → 右列上部の自前パネルへ FPS
  （Release は `#if GAME_ENABLE_DEBUG_UI` ガード）。

### ギズモ（Unity 相当へ）
- **スクリーン一定サイズ**（`handleLen = worldPerPixel × 90`）、**ホバーハイライト**（`m_gizmoHoverHandle`）、
  **ESC でドラッグ中断**（startPlacement へ revert）、ドラッグ中の数値表示。
- **W(Move)**: 3 軸を矢印（三角ヘッド）+ プレーンハンドル（XY/XZ/YZ、`RayToPlane` 絶対値ドラッグ）+
  スクリーン中心ハンドル。
- **E(Rotate)**: 3 軸リング（画面投影の楕円）+ 外側スクリーンリング。**Y リング（緑）のみ操作可**
  （90°単位・仕様）、X/Z は見た目のみ。**角度式ドラッグ**（リング上のマウス角を累積、90°ごとに1クォーターターン。
  `GizmoDrag` に startYaw/prevAngle/accumAngle）。
- **R(Scale)**: 軸先端キューブ + 中心キューブ（均一スケール, ハンドル 7）。
- **Q = Hand ツール**（`m_handToolActive`）: ギズモ非表示・選択/本体ドラッグ無効、LMB ドラッグでパン、
  カーソル `ImGuiMouseCursor_Hand`。ツールバー "Hand(Q)" ボタン + Q キー。W/E/R で解除。

### 回転（重要な修正）
- **回転は yaw のみ変更・position は動かさない**（その場で回る・ドリフト無し）。
  以前「壁を回すたびグリッド線へ再スナップ」していたが、yaw 偶奇の round/floor 非対称性で
  回転を繰り返すと壁が盤面を歩いて移動する事故があったため撤回。
- グリッド整合は「移動時のグリッド線吸着」で行う。

### スナップ / グリッド配置
- **Line Snap**（`m_softGridSnap`, ツールバー "Line Snap", 既定 ON）: `ApplyPlacement` の moveSnap 経路で
  正しいグリッド位置の ±16% 以内なら吸着、超えれば通過。
- **壁のグリッド配置を正しく**: Grid Snap / Line Snap とも、壁は
  `WorldPositionToGridCoord` + `GridCoordToWallWorldPosition` で「線に乗る軸 + セルをまたぐ軸」の
  正しいスロットへスナップ（以前は X/Z 両方 round でスロットにならなかった）。床/階段は round。

### ステージ配置リセット
- ツールバー **"Reset"**（確認ダイアログ付き・Play 中無効）。`ResetToBaseline()` が現存ピースを
  `m_baseline` へ戻し、追加ピース削除・削除ピース復元、`m_changeMeta`/`m_deletedPieces` クリア。
  未 Apply の編集を破棄（`StageLayout.txt` は不変）。→ Ctrl+Z 版は未実装。

### SceneView グリッド（`DrawSceneGrid` → 2 経路）
- **既定 `DrawRelevantSceneGrid`**: **選択ピース中心の 3x3x3 立方体ブロック** ＋
  **6 方向（±X/±Y/±Z）へ ±10 マスの立方体の腕**。1 辺 = グリッド 1 マス（g）のワイヤーフレーム立方体。
  選択マスは黄、他は水色。段 cy = `[y0 + cy*g, y0 + (cy+1)*g]`（y0 = ピースの底）。
  辺は 64bit キーで `unordered_set` 重複除去。原点の世界軸（+X 赤 / +Y 緑・縦 / +Z 青）常時表示。
  選択が無ければ軸のみ。`kArmHalf`（±10）で腕の長さ調整可。
- **`DrawFullSceneGrid`**（ツールバー "Full" チェック）: 従来の全域 3D グリッド（水色 + 青紫の鉛直線 + 世界軸）。

### 検証フック（通常起動では無効。環境変数 `=1` / 値指定で有効）
`TPS_EDITOR_AUTO_MOVE/_ROTATE/_SCALE/_ADD/_DELETE/_FLOORSNAP/_PLAY/_STOP/_APPLY_*`、
`TPS_EDITOR_GIZMO_MODE`（0/1/2 でモード固定 + 先頭ピース選択, frame 20）、
`TPS_EDITOR_SHOT`（名前）/ `TPS_EDITOR_SHOT_DELAY`（フレーム）。

---

## 2. 現在正常に動作している内容

- 通常起動で 6 パネル同時表示。GameView に実ゲーム描画。Edit 中はカーソル常時表示。
- SceneView カメラ: 指数ズーム（端まで滑らか・walk-through）、Alt+LMB オービット、Alt+WASD 移動、
  RMB ドラッグズーム、MMB パン。
- パネルレイアウト: 比率固定・スプリッターで幅/高さ調整・隙間なし。初期/最大化で比率一致。
- ギズモ: W/E/R/Q 切替（ツールバー + キー）。スクリーン一定サイズ、ホバーハイライト、ESC 中断、数値表示。
  - W: 軸移動 / プレーン移動 / スクリーン移動。E: Y リングで 90°ごと回転（**その場で回る・位置不変**）。
  - R: 軸スケール / 中心キューブで均一スケール。
- Line Snap: 移動中にグリッド線へ弱く吸着。壁は正しいスロットへ。Grid Snap（ハード）も壁対応。
- Reset ボタン: シーン開始時点の配置へ全復元（未 Apply の編集破棄）。
- SceneView グリッド: 選択ピース中心の 3x3x3 + 6 方向 ±10 の立方体グリッド。"Full" で全域グリッド。
- Play/Stop、Apply To Stage（Object 単位差分・チェックした変更だけ `StageLayout.txt` へ・Cancel で不変）は v1 のまま正常。
- Debug/Develop/Release で FPS 60 維持。

---

## 3. 主な変更ファイル（今回セッション）

- `scene/StageEditorController.h` / `.cpp` — 大半の変更。カメラ操作 / レイアウト / ギズモ強化 /
  Q ツール / 回転修正 / Line Snap / Reset / グリッド（Relevant / Full）。
- `scene/GameScene.cpp` / `.h` — `UpdateCursorCaptureState` エディタ分岐、非 Play 分岐でマウスルック OFF、
  `altCursorReleaseHeld` から `m_isStageEditorEditor` 除去。
- `system/DebugUI.h` / `.cpp` — `SetInfoWindowVisible(bool)`（"Debug Information" 浮遊窓の抑止）。
- `GameObject/Building/BuildingManager.h` / `.cpp` — （v1 で追加済みの `FindPieceAlongRay` / `RemovePiece`）。
- `.gitignore` — `enc_temp_folder/`（VS が非 ASCII パスで作る一時フォルダ）を追加。
- `docs/Unity_WER_gizmo分析.md`（新規）、`docs/手動確認チェックリスト.md`（新規）。
- `imgui.ini` — レイアウト差分（`NoSavedSettings` 化により今後は保存されない）。

補足: 旧 `scene/StageEditerScene.{h,cpp}`（プレビュー版）は起動経路から外れているがファイル残置。
`GameScene::StopStageEditerRuntime()` はまだ `"StageEditerScene"` を指す（整理は次段階）。

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（既知 `directxtk.lib(SimpleMath.obj) : warning LNK4075` のみ）。
- **DebugScript 回帰**: `Line 214 / 214` / `Status Finished` 完走（各変更後に毎回実施）。
- 自走スクリーンショット（`TPS_EDITOR_GIZMO_MODE` / `TPS_EDITOR_SHOT`）で
  W/E/R の見た目・Hand ツール・グリッド（Relevant / Full）・カメラ挙動・FPS を確認。
- 回転ドリフト無しはロジック上保証（yaw のみ変更＝位置不変。壁を 4 回転で同一 placement）。
- 一時ファイル削除済み。`StageLayout.txt` git clean。`enc_temp_folder/` 削除 + gitignore 済み。

---

## 5. 未解決の問題（＝実機で触っての確認が必要／未着手）

- **ギズモ / カメラの操作感は実機未確認**: ホバーの掴みやすさ、プレーン移動、リング回転の感度、
  Alt+WASD / RMB ズームの方向と速度、スプリッターのドラッグ感、最大化時の見た目。
- **床吸着（Floor Snap）の吸着先**が意図より上の面を拾うケースあり（`TryGetFloorSupportTopY` の
  自己ピース除外・探索範囲に調整余地）。
- **未チェックのまま Apply**（Modified / Deleted）: シーン=編集後 / ファイル=元 → 再ロードで戻る（v1 仕様）。
- GameView パネル内の照準カーソルが実スクリーン中央基準（パネル中央とズレる）。
- ImGui 日本語表示がユーザー環境で文字化けしていないかは最終確認が必要。
- スプリッター比率の launch 間永続化は未実装（毎回デフォルト配置で起動）。
- SceneView 下部の `cam dist` デバッグ表示は仮。不要になったら削除。
- Ctrl+Z / Ctrl+Y（Undo/Redo）未実装。

---

## 6. 次に行う作業

推奨順:

1. **今回分の実機確認**（[docs/手動確認チェックリスト.md](docs/手動確認チェックリスト.md) を提示）:
   カメラ操作の方向/感度、ギズモの掴みやすさ、回転が「その場で回る」か、Line Snap の効き、
   グリッド立方体の見え方、Reset の復元漏れ、日本語表示。→ 出た指摘を調整。
2. **床吸着の吸着先修正**（自己ピース除外・探索範囲見直し、`TryGetFloorSupportTopY`）。
3. **Undo / Redo**（Ctrl+Z / Ctrl+Y。対象: 移動/回転/拡縮/追加/削除/複製/Inspector/スナップ補正）。
   Reset の一括復元が下地。スタック式へ拡張。
4. ギズモ残り（B 系）: Ctrl 押下中の増分スナップ / 均一スケール中心キューブの調整 /
   Move の Local/Global トグル。
5. Edge Snap（端吸着）、15°回転スナップ（データモデルに自由 yaw を足す設計判断が必要）。
6. レイアウト仕上げ: スプリッター比率の永続化 / GameView 照準カーソルのパネル中央合わせ /
   `cam dist` デバッグ表示の整理 / 日本語表示の最終確認。
7. カメラ位置・向き・視錐台の SceneView 可視化、ステージチェック（仕様書 §18-19）。
8. Scene JSON 保存（Enemy/Item/Camera/SpawnPoint 等の汎用 Object 段階で必須）。
9. 旧 `StageEditerScene` / `m_isStageEditerRuntime` 経路の撤去判断。

各段階でビルド（Debug/Develop/Release）→ DebugScript 回帰（214/214）→ スクリーンショット確認 → 関連機能回帰。

---

## 7. Definition of Done（現時点）

- Debug / Develop / Release の x64 ビルドが成功する。
- `DebugScript.txt` が最後まで完走する（`Line 214 / 214` / `Status Finished`）。
- 検証用一時ファイルが残っていない。`StageLayout.txt` が git clean。
- 通常起動で StageEditer（SceneView + GameView + Hierarchy + Inspector + Palette + Console）が表示され、
  Edit 中はマウスカーソルが表示される。
- SceneView と GameView が同一シーンを共有し、ピース編集が両方へ即反映される。
- ピースを選択・移動（軸/プレーン/スクリーン）・回転（Y リングで 90°・その場で回る）・
  拡縮（軸/均一）・追加・削除・複製できる。ギズモはズームで画面上サイズ一定、ホバーで光り、ESC で中断できる。
- Q（Hand）ツールで LMB ドラッグ パン、W で編集へ戻れる。
- Move Snap / Line Snap / Grid Snap / Floor Snap が利用でき、補正理由が Apply の Reason に出る。
  壁は正しいグリッドスロットへ乗る。
- Reset ボタンでシーン開始時点の配置へ全復元でき、`StageLayout.txt` は不変。
- `Play` で実プレイ開始、`Stop` で復帰。Play 中の物理結果や一時 Object が Edit Scene へ勝手に残らない。
- Apply To Stage で Object 単位の Modified / Added / Deleted、項目別 Before/After/Delta/Source/Reason を確認でき、
  チェックした変更だけ `StageLayout.txt` へ反映（無関係な行は順序保持）、Cancel / 未確定でファイル不変。
- 未確認項目（操作感・床吸着精度・日本語表示）は未確認として明記され、正常と断定されていない。
