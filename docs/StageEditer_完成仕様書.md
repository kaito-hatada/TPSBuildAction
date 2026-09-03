# StageEditer 完成仕様書（絞り込み版・一括実装用）

作成日: 2026-09-04
対象: TPSBuildAction / `scene/StageEditorController.*`, `scene/GameScene.*`, `system/*`
元仕様: `STAGE_EDITER_SPEC.md`（要件の原典）/ `STAGE_DESIGN_POLICY_SHARED.md`（コンセプト・4ピラー・提出 2026/09/13）

この文書の目的:
`STAGE_EDITER_SPEC.md` のうち **既存実装で満たせていない項目だけ** を、段階レビューを挟まず **1パスで実装しきる** ための実装仕様。
併せて、ClaudeDesktop（＝GUI を人が触れない環境）でも **実際に完成しているかを自動判定できる** 検証ハーネスを定義する。

> **絞り込みの経緯**: 初版はコード未確認で過大にスコープを取っていた。実コード確認の結果、`STAGE_EDITER_SPEC` の
> 「起動時 Scene 選択」「Edit/Runtime 分離」「Palette / Snap トグル」は既存機能でほぼ満たされていたため、
> それらは §2「現状維持項目」へ落とし、実装対象を **F3・F4・F8・F9・F10・F11・F13** に集中させた。

> **✅ 実装完了（2026-09-04）**: F13 / F4 / F3 / F8 / F9 / F10 / F11 を実装・検証済み。
> `EditorScript.txt` + `TPS_ENABLE_EDITOR_SCRIPT=1` 起動で `debug_output/stage_editor_selftest.txt` に `TOTAL: 7 PASS / 0 FAIL`。
> 既存 DebugScript 回帰 `214 / 214 Finished`。Debug / Develop / Release x64 ビルド成功。
> 実装詳細は `HANDOFF.md` §1.5。残るのは実機での操作感・見た目確認のみ。

---

## 0. 大原則

1. **既存実装を壊さない・作り直さない。** §2 の「現状維持項目」は触らない（軽微な差分メモのみ）。
2. **ピース基盤（`BuildingPieceComponent` / `BuildingManager` / `StageLayout.txt`）を土台にする。** 汎用 Object 用の Scene JSON シリアライズは今回スコープ外。
3. **CLAUDE.md の恒久制約を優先する。** 特に「グリッド=1ピース」「壁は90度単位（quarter turn）」「Grid/Wall サイズの既定値を勝手に変えない」。
   → `STAGE_EDITER_SPEC` の「回転15度スナップ」は **90度スナップで代替**（理由: [[feedback_grid_piece_design]] / [[feedback_grid_size_values]]）。
4. **Debug/Develop 限定。** 追加する検証コード・ImGui・スクリプトは既存 Debug マクロでガードし Release から除外。
5. **1パス実装。** §7 の内部進行順で F13→F4→F3→F8→F9→F10→F11 を連続実装。人間の確認待ちで中断しない。
   各 Feature 完了時に §6 の `EditorScript.txt` へ該当ブロックを追記し、回帰を積み上げる。

---

## 1. 実装対象（このリストが「一括完成」の中身）

| F | 元仕様 章 | 内容 | 種別 |
|---|---|---|---|
| **F13** | §23 手前の土台 | 自動操作・自動検証ハーネス（`TPS_ENABLE_EDITOR_SCRIPT` / `EDITOR_*` / `ASSERT_EDITOR_*` / セルフテストレポート） | 新規・最重要 |
| **F4** | §21・§16 | Undo / Redo（Ctrl+Z / Ctrl+Y） | 新規 |
| **F3** | §22・§10 | Play 操作: Pause / 1 Step / F11 最大化 / Revert Runtime Edit | 新規 |
| **F8** | §17.4 + HANDOFF §5 | 床吸着（Floor Snap）の吸着先バグ修正 | 既存修正 |
| **F9** | §17.5 | 端吸着（Edge Snap） | 新規 |
| **F10** | §18 | カメラ位置・向き・視錐台の SceneView 可視化 | 新規 |
| **F11** | §19・§14 | ステージチェック機能 + Console の Level / クリック Focus 強化 | 新規 |

---

## 2. 現状維持項目（触らない／軽微な差分のみ）

`STAGE_EDITER_SPEC` の該当要件は既存で満たされている。**改修対象にしない。** 気づいた不足だけメモ。

| 元仕様 | 既存実装 | 残差分（やるなら最小・今回は必須でない） |
|---|---|---|
| §4 起動時 Scene 選択 | 起動で本編でなくエディタが開く（[game.cpp:84](../game.cpp)）。ツールバー `Scene` コンボで Tutorial/FreeBuild を切替＝再ロード（[StageEditorController.cpp:1668](../scene/StageEditorController.cpp)） | 「編集前の専用選択画面」「Play を先に選ぶフロー」は無いが、コンボで実用上足りている |
| §5 Edit/Runtime 分離 | `EnterEditorPlay`＝更新凍結解除＋`RestartStage` / `ExitEditorPlay`＝`RestartStage`＋再凍結（[GameScene.cpp:4113](../scene/GameScene.cpp)）。「Play 中の物理・進行結果を Edit に残さない」は動作済み（HANDOFF「v1のまま正常」） | Runtime 別インスタンス複製はしない（凍結方式で保護要件は満たす）。F3 の Revert がこの穴を塞ぐ |
| §20 保存・読み込み | `WriteStageLayoutPlacements` → `StageLayout.txt`（[StageEditorController.cpp:1008](../scene/StageEditorController.cpp)）。Scene 選択でロード | 形式が JSON でない・Save 専用ボタンが無いだけ。機能要件は達成済み。**JSON 化はしない** |
| §13 Palette | Wall/Floor/Stairs 追加＋スナップ適用（`PaletteAdd`） | カテゴリ分け・フィルタは型が 3 種のみで不要。マーカー（PlayerSpawn/Goal）だけ F11 で足す |
| §17.1-3 移動スナップ / グリッド ON/OFF | ツールバーに Move Snap（値可変・既定10）/ Floor / Grid / Line トグル、Grid 表示 ON/OFF・Full 切替 | Grid Size ドロップダウンは無いが `m_buildGridSpacing` は CLAUDE.md 制約で変更不可。表示分割の変更は価値が薄いので今回入れない |
| §6・§7 Dirty / Apply 確認 | `m_baseline`/`m_changeMeta`/`m_deletedPieces` + `DrawApplyModal`（Before/After/Delta/Source/Reason・行チェック・Cancel・Focus） | F4 の Undo/Redo と F8/F9 の新 Reason を差分として流し込むだけ |
| §8 6 パネル + スプリッター | 比率レイアウト + スプリッター + バックドロップ（`ComputeLayout`/`DrawSplitters`） | レイアウト永続化は未（今回スコープ外・提出後）。F3 の最大化分岐だけ `ComputeLayout` に足す |
| §11 Hierarchy / §12 Inspector | 一覧・選択同期・DragFloat3・Yaw スライダ・Delete/Duplicate | 検索・表示トグル・Name/Collision/Layer は提出後。**今回は F11 が要る「marker 種別」表示のみ足す** |

> **後回し（提出後の改善候補、4 ピラーに直結しない）**: Hierarchy 検索・表示トグル、Inspector の Name/Collision/Layer、
> レイアウト ini 永続化、GameView 照準のパネル中央補正、旧 `StageEditerScene` 経路撤去、汎用 Object / Scene JSON。

---

## 3. Feature 別 詳細仕様

各 Feature は「目的 / 変更対象 / 実装 / 完了条件 / 自動検証」。**自動検証は §6 の `EDITOR_*` / `ASSERT_EDITOR_*` で必ず担保する。**

### F13. エディタ自動操作・自動検証ハーネス

- **目的**: ClaudeDesktop で「完成したか」を、起動 → スクリプト実行 → 結果ファイル読み取りだけで判定できるようにする。以降の全 Feature の検証土台。
- **変更対象**: `game.cpp`（ゲート）, `scene/GameScene.{h,cpp}`（スクリプト実行・結果出力）, `scene/StageEditorController.{h,cpp}`（操作フック public 化）。新規 `scene/StageEditorScript.{h,cpp}` 可（`GameScene` 内メソッドで収まるなら作らない）。
- **実装**:
  - **新ゲート `TPS_ENABLE_EDITOR_SCRIPT=1`**（既存 `TPS_ENABLE_DEBUG_SCRIPT` と同じ安全設計）:
    - 立っている時だけ、起動 → StageEditer（Editing フェーズ）→ プロジェクトルートの `EditorScript.txt` を 1 行ずつ実行。
    - `TPS_ENABLE_DEBUG_SCRIPT` と排他（両方立てば DEBUG 優先＋ Console 警告）。
    - **ゲートが無ければ `EditorScript.txt` の中身が何でも通常起動に一切影響しない。**
  - **実行エンジンは既存 `UpdateDebugScript` / `ExecuteDebugScriptLine` を再利用**（別実装を作らない＝ CLAUDE.md §4）。エディタ用コマンドの分岐を足すだけ。
    - フレーム駆動。`WAIT` / `SCREENSHOT` で 1 フレーム譲る挙動は既存のまま。
  - **結果ファイル**: 既存の `Line X / Y` / `Status` 形式で `debug_output/editor_script_result.txt` を出力（DebugScript の出力先と別名）。
  - **`EDITOR_*` コマンド**（操作系）: §6.2 の表。実体は `StageEditorController` の新 public フックを呼ぶだけ。
  - **`ASSERT_EDITOR_*` コマンド**（検証系）: §6.3 の表。失敗時 `m_debugScriptStatus = "<行>: FAILED (<実測>)"` でスクリプト停止（既存 ASSERT と同挙動）。
  - **`SELFTEST_BEGIN <名> / SELFTEST_END`** と `stage_editor_selftest.txt` 出力（§6.4）。
- **完了条件**:
  - `TPS_ENABLE_EDITOR_SCRIPT=1` 起動で `EditorScript.txt` が完走し `editor_script_result.txt` に `Status Finished`。
  - ゲート無し起動では Entry/Editing に一切影響しない。
  - `EDITOR_SELECT` / `EDITOR_MOVE` / `EDITOR_ADD` / `EDITOR_UNDO` / `ASSERT_PIECE_TRANSFORM` / `ASSERT_PIECE_COUNT` が動く。
- **自動検証**: このハーネス自体の smoke ブロックを `EditorScript.txt` 先頭に置く（`EDITOR_ADD Wall` → `ASSERT_PIECE_COUNT +1` → `EDITOR_UNDO` → `ASSERT_PIECE_COUNT 元`）。

### F4. Undo / Redo

- **目的**: `STAGE_EDITER_SPEC` §21・§16。
- **変更対象**: `scene/StageEditorController.{h,cpp}`。
- **実装**:
  - `struct EditorSnapshot { std::vector<std::pair<int,BuildingPiecePlacement>> pieces; std::vector<std::pair<int,BuildingPiecePlacement>> deleted; int selectedId; };`
  - `std::vector<EditorSnapshot> m_undoStack, m_redoStack;`（各上限 64、超過は古い方を捨てる）。
  - **push タイミング（操作直前に現状態を `m_undoStack` へ、`m_redoStack.clear()`）**: 移動 / 回転 / 拡縮 / 追加 / 削除 / 複製 / Paste / Inspector 変更 / `Snap To Grid` / 床吸着 / 端吸着補正。
    - ギズモ 1 ドラッグ = 1 スナップショット（`m_gizmoDrag.active` が false→true になった瞬間に push。ドラッグ中フレーム毎には積まない）。
    - `MarkChanged` を通る操作をまとめて捕捉できる位置に `PushUndo()` を差す（`ApplyPlacement` 冒頭、`RotateSelected`、`PaletteAdd`、`DeleteSelected`、`DuplicateSelected`、`PasteClipboard`、Inspector の各 `if`）。
  - **`Undo()`（Ctrl+Z）**: 現状態を `m_redoStack` へ push → `m_undoStack` から pop したスナップショットを適用。
    適用は `ResetToBaseline()` の「現存を戻す / 余分を消す / 消えたのを復元」ロジックを関数抽出して `RestoreSnapshot(const EditorSnapshot&)` として共用。
  - **`Redo()`（Ctrl+Y）**: 対称。
  - Undo/Redo 後、`m_changeMeta` は保持したまま `m_baseline` 比較で Apply 行を再計算（既存 `BuildApplyRows` がそのまま効く）。選択 ID も復元。
  - Play 中でも可。`io.WantTextInput` 中は無効。ツールバーに `Undo` / `Redo` ボタン + 無効時グレーアウト。
  - `HandleShortcuts` に `ctrl && Z` / `ctrl && Y`（`!io.WantTextInput`）。
- **完了条件**: 移動 → Ctrl+Z で戻る → Ctrl+Y でやり直し / 追加 → Undo で消える / 削除 → Undo で復活 / 連続操作を段階的に巻き戻せる / Apply 確認行が Undo 後の状態と一致 / スタック上限で古い履歴が捨てられクラッシュしない。
- **自動検証**:
  - `EDITOR_SELECT 0` → `EDITOR_MOVE 300 0 0` → `ASSERT_PIECE_TRANSFORM 0 pos <+300> * *` → `ASSERT_UNDO_DEPTH 1`
    → `EDITOR_UNDO` → `ASSERT_PIECE_TRANSFORM 0 pos <元> * *` → `ASSERT_UNDO_DEPTH 0` → `ASSERT_REDO_DEPTH 1`
    → `EDITOR_REDO` → `ASSERT_PIECE_TRANSFORM 0 pos <+300> * *`
  - `EDITOR_ADD Wall` → `ASSERT_PIECE_COUNT n+1` → `EDITOR_UNDO` → `ASSERT_PIECE_COUNT n`
  - `EDITOR_DELETE 0` → `EDITOR_UNDO` → `ASSERT_PIECE_EXISTS Wall <元座標>`
  - 70 回 `EDITOR_MOVE` → `ASSERT_UNDO_DEPTH 64`（上限クランプ）

### F3. Play 操作: Pause / 1 Step / F11 / Revert Runtime Edit

- **目的**: `STAGE_EDITER_SPEC` §22・§10。
- **変更対象**: `scene/GameScene.{h,cpp}`（更新ループに Pause/Step ゲート）, `scene/StageEditorController.{h,cpp}`（ツールバー・ショートカット・最大化レイアウト）。
- **実装**:
  - **Pause**（Play 中のみ有効）: `m_editorPaused`。true の間、`GameScene` の GameObject 更新（`DrawGameObjects` / 物理 / AI / タイマー）へ `deltatime = 0` を渡す、または更新をスキップ。
    - SceneView 描画・エディタ操作・ギズモは生かす。カーソル制御は既存の分岐を維持。
    - ゲーム本編の `PauseUiState`（ポーズメニュー）とは別物。混同しない。
  - **1 Step**: `m_editorStepFrames`（既定 0）。`> 0` の間は 1 フレームだけ通常 `deltatime` で更新し、毎フレーム 1 減算。Pause 中のみ押せる。
  - **F11 最大化**: `enum class MaxPanel { None, SceneView, GameView }` `m_maxPanel`。
    - `ComputeLayout` の冒頭で `m_maxPanel != None` なら、対象パネルをツールバー下の全域に、他パネルは 0 サイズ（`ImGui::Begin` はするが `hidden` 相当）にする分岐を入れ、スプリッター計算はスキップ（比率破壊防止）。
    - F11 キーで `SceneView ⇄ None`（Shift+F11 で GameView、でなくてもよい）。ツールバーに `⛶ Max` ボタン（対象は現在ホバー中パネル or SceneView 既定）。
  - **Revert Runtime Edit**（§5 の穴埋め）: Play 中に押すと、Play 開始時点のピース配置スナップショット（`m_playStartSnapshot`、`EnterEditorPlay` 時に取得）へ全ピースを戻し、その間の `m_changeMeta` から Play 開始後の変更分を除去。
    - `RequestPlay()` で `m_playStartSnapshot = CaptureSnapshot()` を追加。Stop 時は破棄。
  - ツールバー（Play 群の隣）: `Pause` トグル / `Step` ボタン（Pause 中のみ活性）/ `Revert` ボタン（Play 中のみ）。
- **完了条件**: Play 中 Pause で敵・物理が停止し SceneView 編集は可能 / Step で 1 フレームだけ進む / F11 で SceneView 全画面 ⇄ 6 パネル復帰（比率保持）/ Revert で Play 中の触った分が開始時へ戻る / Stop で Pause/Step/Max 状態がリセット。
- **自動検証**:
  - `EDITOR_PLAY` → `WAIT 0.3` → `EDITOR_PAUSE on` → `ASSERT_EDITOR_PAUSED 1`
    → 可動体（敵 or Player）の座標を `ASSERT_*` 相当で 2 回（間に `WAIT 0.5`）取り不変を確認（`ASSERT_OBJECT_STILL <name> 0.5`）
  - `EDITOR_STEP 1` → `WAIT 0.1` → `ASSERT_OBJECT_MOVED <name>`（1 フレーム分だけ変化）
  - `EDITOR_MAXIMIZE SceneView` → `ASSERT_PANEL_MAXIMIZED SceneView` → `EDITOR_SCREENSHOT f03_max` → `EDITOR_MAXIMIZE none` → `ASSERT_PANEL_MAXIMIZED none`
  - `EDITOR_SELECT 0` → `EDITOR_MOVE 300 0 0` → `EDITOR_PLAY` → `EDITOR_MOVE 300 0 0` → `EDITOR_REVERT_RUNTIME`
    → `ASSERT_PIECE_TRANSFORM 0 pos <Play開始時=+300> * *`（Play 中の +300 だけ消える）

### F8. 床吸着（Floor Snap）の吸着先修正

- **目的**: `STAGE_EDITER_SPEC` §17.4 + HANDOFF §5「意図より上の面を拾うケースがある」。
- **変更対象**: `StageEditorController::TrySnapToFloor`, `BuildingManager::TryGetFloorSupportTopY`（[GameObject/Building/BuildingManager.*](../GameObject/Building/BuildingManager.h)）。
- **実装**:
  - `TryGetFloorSupportTopY` に **除外コンポーネント引数**（`const BuildingPieceComponent* ignore = nullptr`）を追加。または結果から `m_selected` の record を除外。自分自身の上面・側面を支持面に採らない。
  - **採用条件を「底面より下」に限定**: 候補 `topY` は `topY <= bottom + kFloorSnapEps`（`kFloorSnapEps` ≈ 2.0）のみ。底面より上にある面は無視（上階を拾わない）。
  - 探索範囲を `bottom` から下方 `N * grid`（`N` = 8 程度）に限定。それより下も無ければ「床なし」。
  - 複数候補があれば **`bottom` に最も近い（＝一番高い）もの** を選ぶ。
  - 床が見つからないときは補正せず `AddLog(Warning, "Floor Snap: no floor under <name>")`（F11 の Warning 種別を使う。F11 未実装段階では Info でも可、後で Level 付与）。
  - 補正時 Reason: `"Snap To Floor: Y -> <topY> (nearest below)"`。
- **完了条件**: 空中ピースを Floor Snap → 直下の一番近い床上面に底面が接する / 自分の上面・無関係な上階を拾わない / 階段の上に床を吸着しても踏み面の高さへ乗る / 床なしで警告、座標は変えない。
- **自動検証**:
  - `EDITOR_ADD Floor` → `EDITOR_MOVE_TO 0 0 0` → `EDITOR_ADD Floor` → `EDITOR_MOVE_TO 0 600 0`（上階）
    → `EDITOR_ADD Wall` → `EDITOR_MOVE_TO 0 250 0`（下階と上階の間、下階寄り）
    → `EDITOR_SNAP_SET floor on` → `EDITOR_FLOOR_SNAP`
    → `ASSERT_PIECE_TRANSFORM 2 pos_y <下階上面 + 壁半高>`（上階 600 を拾わない）
  - `EDITOR_ADD Wall` → `EDITOR_MOVE_TO 5000 300 5000`（床なし）→ `EDITOR_FLOOR_SNAP`
    → `ASSERT_PIECE_TRANSFORM 3 pos_y 300`（不変）→ `ASSERT_CONSOLE_CONTAINS "no floor"`

### F9. 端吸着（Edge Snap）

- **目的**: `STAGE_EDITER_SPEC` §17.5。Wall / Floor 同士の隙間・微ズレを消す。
- **変更対象**: `StageEditorController::ApplyPlacement`（moveSnap 経路の後段）, ツールバーに `Edge Snap` トグル + 距離。
- **実装**:
  - `bool m_edgeSnapEnabled = true; float m_edgeSnapDist = 24.0f;`（ツールバー: `Edge Snap` チェック + `DragFloat` 距離）。
  - `ApplyPlacement` 内、Line Snap / Grid Snap の後、Floor Snap の前で **Edge Snap** を実行:
    - 選択ピースの軸平行 AABB を `PieceHalfExtent` で算出。
    - 他の Stage ピース（`isEditable == false` かつ `type == Wall || Floor`、自分以外）の AABB を走査。
    - X 軸: 選択の `+X 面` と相手の `-X 面`（およびその逆、`同じ面同士`）の距離が `< m_edgeSnapDist` なら、その軸だけ `position.x` を寄せて面を一致させる。Z 軸も同様。
    - 1 回の move で寄せる軸は X / Z 各 1 回まで（最近傍の相手を採用）。Y は F8 に任せる。
    - Stairs / Marker は対象外（選択側・相手側とも）。
  - 補正時 Reason: `"Edge Snap: aligned to <name> on X"` 等。Undo は move 操作の 1 スナップショットに含まれる（F4 の push は `ApplyPlacement` 冒頭なので自動的に入る）。
- **完了条件**: 壁を隣の壁の面から `m_edgeSnapDist` 以内へ動かすと隙間 0 でピタッと揃う / 距離を超えると素通り / OFF で無効 / 斜め（X と Z 両方近い）でも両面が揃う / 階段・マーカーには効かない。
- **自動検証**:
  - `EDITOR_ADD Wall` → `EDITOR_MOVE_TO 0 150 0`（基準, grid=300 想定で面は ±150 付近）
  - `EDITOR_ADD Wall` → `EDITOR_MOVE_TO 315 150 0`（隙間 15 相当）→ `EDITOR_SNAP_SET edge on`
  - `EDITOR_SELECT 1` → `EDITOR_MOVE 0 0 0`（再適用トリガ）→ `ASSERT_PIECE_EDGE_GAP 0 1 0`（面間距離 0、±1 許容）
  - `EDITOR_SNAP_SET edge off` → `EDITOR_MOVE_TO 1 315 150`→ `ASSERT_PIECE_EDGE_GAP 0 1 15`

### F10. カメラ位置・向きの SceneView 可視化

- **目的**: `STAGE_EDITER_SPEC` §18。ピラー「視線誘導」の設計・資料に直結。
- **変更対象**: `StageEditorController::RenderWorldInto`（`&target == &m_sceneTarget` 分岐で 3D 線描画）または `DrawSceneViewPanel` のオーバーレイ（`WorldToPanel` で 2D 投影）。3D 線（`Segment` / `C3DShape`）推奨。
- **実装**:
  - GameView 用カメラから eye / target / fov / aspect / near / far を取得（`m_owner` 経由。既存の `CameraManager` / `TPSCamera` から。Play 中は実カメラ、非 Play 中は最後の値 or spawn 基準）。
  - SceneView（`m_sceneTarget`）へ描画:
    - **カメラ位置マーカー**: 小さな箱 or 二重四角（`C3DShape`、スクリーン一定サイズ不要・小さめ固定）。
    - **向きベクトル**: eye → `eye + forward * L`（`L` = distance の 0.5 か固定 400）。黄色い線。
    - **視錐台ワイヤー**: near 面 4 隅と far 面（or `min(far, 3000)`）4 隅を計算し、8 本 + 4 本の稜線を `Segment` で。半透明シアン。
    - **可視範囲**: far 面矩形を地面（`m_gridPlaneY`）へ投影した四角形を薄い線で（任意・重ければ省略可）。
  - ツールバーに `Cam Gizmo` チェック（既定 ON）。Play 中はフレーム毎に追従。
- **完了条件**: SceneView にカメラ錐台とマーカーが出る / Play でプレイヤーが動くと錐台も動く / トグルで消える / 60FPS 維持。
- **自動検証**:
  - `ASSERT_CAMERA_GIZMO_VISIBLE 1` → `EDITOR_SCREENSHOT f10_camgizmo`（存在は ASSERT、見た目は人の最終目視のみ）
  - `EDITOR_PLAY` → カメラ eye を記録 → プレイヤー移動 → `ASSERT_CAMERA_GIZMO_MOVED`（eye が前回と変化）
  - `EDITOR_TOGGLE Cam Gizmo off` → `ASSERT_CAMERA_GIZMO_VISIBLE 0`

### F11. ステージチェック機能 + Console 強化

- **目的**: `STAGE_EDITER_SPEC` §19・§14。**完全自動検証可能・資料映え・即時フィードバック / 行動誘導の裏付けになるため重点。**
- **変更対象**: 新規 `scene/StageCheck.{h,cpp}` 推奨, `StageEditorController::DrawConsolePanel` / `AddLog`。
- **実装**:
  - `struct StageIssue { enum class Level { Info, Warning, Error }; Level level; std::string code; std::string message; int pieceId = 0; Vector3 focus; std::string suggestedFix; };`
    - `code` は英数字固定（`FLOATING_PIECE` `WALL_OVERLAP` `OUT_OF_STAGE` `NO_PLAYER_SPAWN` `NO_GOAL` `PIECE_BURIED` `NAME_DUP`）。**ASSERT は `code` で行う**（日本語一致の文字コード問題回避）。`message` は日本語表示用。
  - **マーカー種別を先に足す**: `BuildingPiecePlacement` に `enum class MarkerKind { None, PlayerSpawn, Goal } marker = None;`（または既存フィールドで表現）。
    Palette に `PlayerSpawn` / `Goal` ボタン（`PaletteAdd` を marker 対応に。見た目は小さい色付き箱で可）。Hierarchy / Inspector にラベル表示。
  - `std::vector<StageIssue> RunStageCheck() const;` 検出:
    | code | 判定ロジック |
    |---|---|
    | `FLOATING_PIECE` | ピース底面直下（radius 内・下方 grid×4）に支持面が無く、底面 > `m_gridPlaneY + eps` |
    | `WALL_OVERLAP` | Wall×Wall の AABB 交差体積 > eps（回転 footprint 考慮、`PieceHalfExtent`） |
    | `OUT_OF_STAGE` | 全ピース外接 AABB + マージン（grid×2）の外にピース中心がある |
    | `NO_PLAYER_SPAWN` | `marker == PlayerSpawn` が 0 個 |
    | `NO_GOAL` | `marker == Goal` が 0 個 |
    | `PIECE_BURIED` | 任意 2 ピースの AABB 交差深さ > min(半径) × 0.5 |
    | `NAME_DUP` | 同名ピースが 2 件以上（名前未実装なら `Type_id` が衝突しない＝当面 Info スキップ可） |
    - 「Stage 外へ出られる空間」は初版ヒューリスティックが重く誤検出しやすいので **今回は入れない**（後回し）。
  - **Console パネル刷新**:
    - `AddLog` を `AddLog(StageIssue::Level, const std::string&)` へ拡張。旧 1 引数版は `Info` 委譲（既存呼び出しは変更不要）。
    - 行を Level 色分け（Info=灰 / Warning=黄 / Error=赤）。
    - `[Run Stage Check]` ボタン → `m_lastIssues` に結果保持、各 issue を 1 行として表示。
    - **issue 行クリック → `m_selected = <pieceId のコンポーネント>` + `FocusCameraOn(issue.focus)`**（§14 必須要件）。
    - `suggestedFix` があれば `-> Fix: Snap To Floor` を併記 + `[Fix]` ボタン（`FLOATING_PIECE` は Floor Snap 実行、Undo push 付き）。
  - Apply 結果・Play/Stop・F8 の床なし警告も同じ Console へ Level 付きで流す。
- **完了条件**: 浮きピース / 重なり壁 / Spawn 欠落 / Goal 欠落 / 埋没を含むステージで対応 issue が出る / 行クリックで選択 + カメラ移動 / Fix ボタンで「浮き」が消える / 再チェックで解消が反映。
- **自動検証**（全自動）:
  - `EDITOR_ADD Wall` → `EDITOR_MOVE_TO 0 900 0` → `EDITOR_STAGE_CHECK` → `ASSERT_STAGE_CHECK has FLOATING_PIECE`
  - `EDITOR_ADD Wall` → `EDITOR_ADD Wall`（同座標）→ `EDITOR_STAGE_CHECK` → `ASSERT_STAGE_CHECK has WALL_OVERLAP`
  - `EDITOR_STAGE_CHECK` → `ASSERT_STAGE_CHECK has NO_PLAYER_SPAWN` & `has NO_GOAL`
  - `EDITOR_PALETTE_ADD PlayerSpawn` → `EDITOR_PALETTE_ADD Goal` → `EDITOR_STAGE_CHECK`
    → `ASSERT_STAGE_CHECK not NO_PLAYER_SPAWN` & `not NO_GOAL`
  - `EDITOR_STAGE_CHECK_FIX FLOATING_PIECE` → `EDITOR_STAGE_CHECK` → `ASSERT_STAGE_CHECK not FLOATING_PIECE`
  - `EDITOR_STAGE_CHECK_CLICK 0` → `ASSERT_EDITOR_SELECTED <該当>` → `EDITOR_SCREENSHOT f11_check`

---

## 4. Definition of Done（一括完成の判定）

**下記は全て §6 の自動ハーネスで判定できること。人間の目視は「見た目の良し悪し」だけに限定。**

1. Debug / Develop / Release x64 ビルド成功（既知 `LNK4075` のみ許容）。
2. 既存 `DebugScript.txt` 回帰が完走（`Line 214 / 214` / `Status Finished`）。← エディタ変更で既存を壊していない証明。
3. **`EditorScript.txt` 回帰が完走**（`Line M / M` / `Status Finished`、`editor_script_result.txt`）。F13/F4/F3/F8/F9/F10/F11 の全 `EDITOR_*` + `ASSERT_EDITOR_*` を通す。
4. `stage_editor_selftest.txt` に `F13 F4 F3 F8 F9 F10 F11` が全て `PASS`、`TOTAL: 7 PASS / 0 FAIL`。
5. スクショ（`f03_max` `f10_camgizmo` `f11_check` ほか）が `debug_output/` に出力され破綻表示なし。
6. 通常起動（環境変数なし）で: エディタ 6 パネル → 各操作 → Undo/Redo → Play → Pause/Step → Stop → Apply 確認 → Cancel で `StageLayout.txt` 不変。
7. `EditorScript.txt` の中身は回帰用に残してよい（ゲート無しでは無害）。`DebugBootScene.txt` は削除。`StageLayout.txt` git clean。

---

## 5. `STAGE_EDITER_SPEC` 完了条件（§25）との対応

| §25 の条件 | 達成手段 |
|---|---|
| 起動後 StageEditer 画面 / Scene 選択 / Play / Stop / Runtime 物理が残らない | 既存（§2）+ F3 Revert |
| SceneView と GameScene 同時・即反映 | 既存 |
| 選択・移動・回転・拡縮・追加・削除・複製 | 既存 |
| スナップ・グリッド・床吸着・端吸着 | 既存 + **F8**（床吸着修正）+ **F9**（端吸着） |
| Play 中 StageEditer 操作分だけ Dirty | 既存 + F4 で Undo 連動 |
| Apply 確認ウィンドウ必須・Before/After/Delta/Reason・行選択・Cancel 不変 | 既存 |
| **カメラ位置・向き・視野範囲を SceneView で確認** | **F10** |
| **ステージチェック結果を Console で確認** | **F11** |
| （§21）Undo / Redo | **F4** |
| （§22）Pause / 1 Step / F11 | **F3** |

---

## 6. 自動検証ハーネス仕様（詳細）

### 6.1 方針

- ClaudeDesktop は GUI 操作・目視ができない。よって **「起動 → スクリプト実行 → 結果ファイル読み取り」** で合否を出す。
- 既存 `DebugScript.txt` + `ExecuteDebugScriptLine` + 結果ファイル + `ASSERT_*` を **エディタ操作へ拡張**（作り直さない）。
- エディタは通常 `TPS_ENABLE_DEBUG_SCRIPT=1` で挟まれない。よって **別ゲート `TPS_ENABLE_EDITOR_SCRIPT=1`** で「起動 → エディタ → `EditorScript.txt` 実行 → 結果出力」。ゲート無しなら中身が何でも無害。

### 6.2 `EDITOR_*` コマンド（操作系）

| コマンド | 引数 | 動作 |
|---|---|---|
| `EDITOR_EDIT` | [name] | 指定 Scene（省略時 現在）を Edit ロード |
| `EDITOR_PLAY` / `EDITOR_STOP` | — | Play / Stop |
| `EDITOR_PAUSE` | on\|off\|toggle | エディタ Pause |
| `EDITOR_STEP` | [n=1] | 1 Step |
| `EDITOR_MAXIMIZE` | SceneView\|GameView\|none | F11 相当 |
| `EDITOR_REVERT_RUNTIME` | — | Revert Runtime Edit |
| `EDITOR_SELECT` | index \| id:N \| name:S \| none | ピース選択 |
| `EDITOR_MOVE` | dx dy dz | 選択を相対移動（スナップ適用・Undo push） |
| `EDITOR_MOVE_TO` | x y z | 絶対移動 |
| `EDITOR_ROTATE` | quarterTurns | 90 度単位回転 |
| `EDITOR_SCALE` | sx sy sz | Size 設定 |
| `EDITOR_ADD` | Wall\|Floor\|Stairs | Palette 追加 |
| `EDITOR_PALETTE_ADD` | PlayerSpawn\|Goal | マーカー追加 |
| `EDITOR_DELETE` | [index] | 削除 |
| `EDITOR_DUPLICATE` | — | 複製 |
| `EDITOR_UNDO` / `EDITOR_REDO` | — | Undo / Redo |
| `EDITOR_SNAP_SET` | move N \| floor on\|off \| edge on\|off \| edge N \| grid on\|off \| line on\|off | スナップ設定 |
| `EDITOR_FLOOR_SNAP` | — | 選択に床吸着実行 |
| `EDITOR_TOGGLE` | "Cam Gizmo"\|"Grid"\|"Full" on\|off | ツールバーのトグル |
| `EDITOR_APPLY_OPEN` | — | Apply 確認モーダルを開く（行構築） |
| `EDITOR_APPLY_CHECK` | index true\|false \| all \| none | 行チェック |
| `EDITOR_APPLY_CONFIRM` / `EDITOR_APPLY_CANCEL` | — | 確定 / キャンセル |
| `EDITOR_RESET` | — | ResetToBaseline |
| `EDITOR_STAGE_CHECK` | — | チェック実行、結果を `m_lastIssues` へ |
| `EDITOR_STAGE_CHECK_FIX` | code \| index | suggestedFix 実行 |
| `EDITOR_STAGE_CHECK_CLICK` | index | issue 行クリック相当（選択 + Focus） |
| `EDITOR_SCREENSHOT` | name | `debug_output/name.png`（既存 `RequestEditorScreenshot` 再利用） |

### 6.3 `ASSERT_EDITOR_*` コマンド（検証系。失敗で停止）

| コマンド | 引数 | 合格条件 |
|---|---|---|
| `ASSERT_EDITOR_PHASE` | Entry\|Editing | 一致 |
| `ASSERT_EDITOR_SELECTED` | index\|id:N\|name:S\|none | 選択一致 |
| `ASSERT_PIECE_COUNT` | n \| +n \| -n（既存 `ASSERT_PIECE_COUNT` 拡張） | 一致 |
| `ASSERT_PIECE_TRANSFORM` | index (pos X Y Z \| pos_x V \| pos_y V \| pos_z V \| yaw N \| size X Y Z)、`*` ワイルドカード、許容 ±1.0 | 一致 |
| `ASSERT_PIECE_EXISTS` / `ASSERT_NO_PIECE` | type x y z（既存） | — |
| `ASSERT_PIECE_EDGE_GAP` | idxA idxB expectedGap（±1.0） | 2 ピース最近面間距離一致 |
| `ASSERT_MARKER_EXISTS` | PlayerSpawn\|Goal | 1 個以上 |
| `ASSERT_UNDO_DEPTH` / `ASSERT_REDO_DEPTH` | n | スタックサイズ一致 |
| `ASSERT_DIRTY_COUNT` | n \| `*`（>0） | Apply 行数一致 |
| `ASSERT_APPLY_ROW` | index type Modified\|Added\|Deleted | 行種別一致 |
| `ASSERT_LAYOUT_UNCHANGED` / `ASSERT_LAYOUT_CHANGED` | — | `StageLayout.txt` 内容ハッシュがスクリプト開始時と一致 / 不一致 |
| `ASSERT_EDITOR_PAUSED` | 0\|1 | 一致 |
| `ASSERT_PANEL_MAXIMIZED` | SceneView\|GameView\|none | 一致 |
| `ASSERT_OBJECT_STILL` | name seconds | 指定秒後も座標が ±1.0 内 |
| `ASSERT_OBJECT_MOVED` | name | 前回サンプルから座標変化 |
| `ASSERT_CAMERA_GIZMO_VISIBLE` | 0\|1 | トグル状態一致 |
| `ASSERT_CAMERA_GIZMO_MOVED` | — | 前回サンプルからカメラ eye 変化 |
| `ASSERT_STAGE_CHECK` | `has CODE` \| `not CODE` \| `count N` | 直近チェック結果に対して成立 |
| `ASSERT_CONSOLE_CONTAINS` | "text" | Console 行に含む |
| `ASSERT_FPS_AT_LEAST` | n | 直近平均 FPS >= n |

### 6.4 セルフテストレポート `stage_editor_selftest.txt`

- `EditorScript.txt` 内に `SELFTEST_BEGIN <名>` / `SELFTEST_END`。区間内 ASSERT 全通過で `PASS`、途中失敗で `FAIL (<最初の失敗行>)`。
- スクリプト完了 or 失敗停止時に書き出し:
  ```
  StageEditer SelfTest  2026-09-xx hh:mm   Build: Develop x64
  ------------------------------------
  F13 Harness smoke        PASS
  F4  Undo/Redo            PASS
  F3  Pause/Step/F11       PASS
  F8  FloorSnap fix        PASS
  F9  EdgeSnap             PASS
  F10 CameraGizmo          PASS
  F11 StageCheck/Console   PASS
  ------------------------------------
  TOTAL: 7 PASS / 0 FAIL
  Script: Line M / M  Status Finished
  ```
- **Claude はこのファイルを読むだけで完成度を判定できる。**

### 6.5 実行手順（Claude が回す）

```powershell
$MSBUILD = 'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\MSBuild.exe'
$PROJ    = 'C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction\TPSBuildAction.vcxproj'

& $MSBUILD $PROJ /p:Configuration=Develop /p:Platform=x64 /t:Build /m

# 既存回帰（エディタを壊していない証明）
$env:TPS_ENABLE_DEBUG_SCRIPT=1 ; ./x64/Develop/TPSBuildAction.exe ; Remove-Item Env:\TPS_ENABLE_DEBUG_SCRIPT
Get-Content debug_output/debug_script_result.txt      # Line 214 / 214  Status Finished

# エディタ回帰 + セルフテスト
$env:TPS_ENABLE_EDITOR_SCRIPT=1 ; ./x64/Develop/TPSBuildAction.exe ; Remove-Item Env:\TPS_ENABLE_EDITOR_SCRIPT
Get-Content debug_output/editor_script_result.txt     # Line M / M  Status Finished
Get-Content stage_editor_selftest.txt                 # TOTAL: 7 PASS / 0 FAIL
```

- 各操作コマンドの後に `WAIT 0.1`〜`0.3` を挟み、描画反映後に ASSERT。
- 失敗時はレポートに失敗 Feature と実測値が残る → そこだけ調査 → 修正 → 同じスクリプトで再実行。

---

## 7. 一括実装の内部進行順（レビュー無しで連続実行）

1. **F13 ハーネス土台** — `TPS_ENABLE_EDITOR_SCRIPT` ゲート（`game.cpp` / `GameScene`）、`EditorScript.txt` ローダ（既存 `LoadDebugScriptIfPresent` を汎用化 or 併設）、`editor_script_result.txt` 出力、`SELFTEST_*`、最小コマンド（`EDITOR_EDIT/SELECT/MOVE/MOVE_TO/ADD/DELETE/UNDO` と `ASSERT_PIECE_COUNT/TRANSFORM/EDITOR_SELECTED`）。`StageEditorController` に public フック薄く追加。
2. **F4 Undo/Redo** — `EditorSnapshot` / スタック / `RestoreSnapshot`（`ResetToBaseline` から関数抽出）/ `PushUndo` を各操作へ / Ctrl+Z・Y / ツールバーボタン。`EDITOR_UNDO/REDO` `ASSERT_UNDO_DEPTH/REDO_DEPTH`。
3. **F3 Pause/Step/F11/Revert** — `GameScene` 更新ゲート / `m_maxPanel` を `ComputeLayout` へ / `m_playStartSnapshot` / ツールバー。`EDITOR_PAUSE/STEP/MAXIMIZE/REVERT_RUNTIME` `ASSERT_EDITOR_PAUSED/PANEL_MAXIMIZED/OBJECT_STILL/OBJECT_MOVED`。
4. **F8 床吸着修正** — `TryGetFloorSupportTopY` 除外引数 + 「底面より下」条件 + 最近傍採用 + 床なし警告。`EDITOR_FLOOR_SNAP` `EDITOR_SNAP_SET floor`。
5. **F9 Edge Snap** — `ApplyPlacement` に軸別面寄せ / トグル + 距離。`ASSERT_PIECE_EDGE_GAP`。
6. **F10 カメラ可視化** — `RenderWorldInto` の SceneView 分岐に錐台描画 / `Cam Gizmo` トグル。`ASSERT_CAMERA_GIZMO_VISIBLE/MOVED`。
7. **F11 ステージチェック + Console** — marker 種別追加 → `StageCheck` → Console 刷新（Level・クリック Focus・Fix）。`EDITOR_STAGE_CHECK*` `ASSERT_STAGE_CHECK`。
8. 各ステップ直後に `EditorScript.txt` へ該当 `SELFTEST` ブロックを追記 → Develop ビルド → `TPS_ENABLE_EDITOR_SCRIPT=1` で回帰 → 通過を確認してから次へ。
9. 全 Feature 後: Debug/Develop/Release 3 ビルド → 既存 `DebugScript` 214/214 → `EditorScript` 完走 → セルフテスト 7/7 → スクショ確認 → `HANDOFF.md` 更新。

---

## 8. リスク / 注意

- **CP932 系ファイル**（`system/AssimpPerse.cpp` 等）は触らない見込み。触るなら現エンコーディング確認。
- **日本語一致の ASSERT を避ける**: `ASSERT_STAGE_CHECK` は `code`（`FLOATING_PIECE` 等の英数字）で判定。`message`（日本語）は表示専用。
- **回転15度は実装しない**（[[feedback_grid_piece_design]]）。90 度単位。仕様書との差分として資料にも明記。
- **Grid Size 本体（`m_buildGridSpacing`）を書き換えない**（[[feedback_grid_size_values]]）。
- **F3 最大化中の `ComputeLayout`** はスプリッター計算を丸ごとスキップする分岐にする（比率破壊を防ぐ）。
- **F4 の PushUndo 位置** — `ApplyPlacement` 冒頭に置けば move/ドラッグ/nudge/Edge/Floor 補正が 1 か所で捕捉できる。回転・追加・削除・複製・Paste・Inspector は個別に。ドラッグ中に毎フレーム積まないこと（`m_gizmoDrag.active` 立ち上がりのみ）。
- **性能**: F10（錐台）・F11（チェック走査）で 60FPS を割らない。`ASSERT_FPS_AT_LEAST 60` を Release スクリプトへ。
- **新規 `.cpp/.h`**（`StageCheck.*` 等）は `TPSBuildAction.vcxproj` / `.filters` へ登録。日本語コメントを入れるなら UTF-8 BOM。

---

## 9. 完成後に更新するもの

- `HANDOFF.md`: 「現在地」を「StageEditer 完成（`STAGE_EDITER_SPEC` §25 達成。回転15度 / 汎用 Object / レイアウト永続化 / Hierarchy 検索 / Inspector 拡張は意図的除外）」へ。未確認は「見た目・操作感」のみ。
- 作品資料: §6.4 セルフテストレポートと `f*_` スクショが「ツールが動く証拠」として使える。
- `STAGE_DESIGN_POLICY_SHARED.md` のスケジュール上、09/05 からのステージ制作に F8/F9/F11 が効く。
