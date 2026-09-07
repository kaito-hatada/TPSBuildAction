# HANDOFF

更新日: 2026-09-07

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。修正速度より品質優先。
- 参考: [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md)、[docs/手動確認チェックリスト.md](docs/手動確認チェックリスト.md)
- 直近コミット `6112d87` が前セッション分。**未コミットの追加変更あり（§1「今セッション追補」）。**

## 現在地

StageEditer = `GameScene` のサブモード。`StageEditorController` が SceneView（編集オービットカメラ）と
GameView（実ゲームカメラ・実プレイ）を別 RenderTarget へ描き、ImGui パネルで同時表示。両ビュー同一 `BuildingManager`。
起動時に `game.cpp` が `StageSelection::EnterStageEditorEditor(Tutorial)` を立てて `GameScene` へ遷移。
`StageLayout.txt` = 足場だけの新ステージ制作用（Plain Floor 117 枚、`position.y=0`）に差し替え済み。

---

## 1. 今回実装した内容

### 今セッション追補6（未コミット）: 階段の継ぎ目 / Edge Snap / Apply 赤枠

- **① 階段の段差**: `PaletteAdd(Stairs)` に「既存階段の高い端(進行方向1セル手前・1段下・同yaw)へ
  繋がる位置なら、その延長へ正確スナップ」を追加。→ 階段を連続で置くと継ぎ目に段差が出ない。
  （PERF 用に `EDITOR_ADD Stairs` を継ぎ位置で置くと `1段目 + fwd*g + up*g` へ来る）
- **② 階段と壁の隙間**: `TryEdgeSnap` の対象・スナップ元に `Stairs` を追加（従来 Wall/Floor のみ）。
  → 壁/床を階段の側面へドラッグすると密着する。
- **③ Apply Window の赤枠**: 「ステージ本体へ反映」Window を開いている間、`m_applyRows`（保存対象）
  全ピースを SceneView で赤枠表示（`DrawPlacementOutline` を切り出し、チェック済み=太線/未チェック=細線）。
  「全体を Focus」ボタンで保存対象全体にカメラを合わせる（`FocusCameraOnApplyRows`）。
- `BuildingManager::GetWallForward` / `GetWallRight` を public 化。
- スクリプト: `STAIRS_CONTINUE` / `EDGE_SNAP_TO_STAIRS` / `APPLY_OUTLINE_ALL`。**EditorScript 22 PASS**。
  スクショ `debug_output/apply_outline_all.png`。

### 今セッション追補5（コミット `7cb7084`）: Palette 連打で周囲へ敷き詰め

- `PaletteAdd`: 狙ったセルが「埋まっている」or「編集可能で未接地」なら、注視点から
  外側へ渦巻き状(最大 12 リング)に探し、空いていて(編集可能なら)接地できる最初の
  スロットへずらして配置。→ **Palette ボタン連打で既存ピースを避けて敷き詰められる**
  （FPS 検証用の大量配置が楽に）。Console に「近くのセルへ配置しました」。
- スクリプト: `EDITOR_PALETTE_SPAM <type> <n>` / `ASSERT_NO_SLOT_OVERLAP` /
  `SPREAD_PLACE` / `PERF_SPAM_80_PIECES`（Plain壁 80 枚連打→敷き詰め→Play FPS40+）。
- スクショ `debug_output/perf_spam_80.png`: 80 枚配置後もエディタ 59 FPS。**EditorScript 19 PASS**。

### 今セッション追補4（コミット `99fb776`）: 1辺1壁・根本判定のキャッシュ（性能）

- **1 グリッド辺 / 1 セルに 1 ピース**。`PaletteAdd` / `Duplicate` / `Paste` に位置ベースの
  `SlotAlreadyOccupied()` チェックを追加（Palette 連打で同じ場所に積み重ならない）。
- **`ComputeRootedFlags` をキャッシュ化**（`m_rootCacheValid` / `m_rootedCache` / `m_rectsCache`）。
  ピース追加/削除/移動(`RegisterPlacedPiece` / `RemovePiece` / `UpdatePiecePlacement` / `Collapse` /
  `SetRootMode` / `RefreshPlacedWallsForGridSettings`)で無効化。`IsGroundOrSupportReachable` が
  毎フレーム呼ばれても O(N)(フラッドフィルは変更時のみ O(N²))。→ 建築 100 枚超でも FPS 維持狙い。
- スクリプト: `ASSERT_MIN_FPS` / `EDITOR_STACK_EDITABLE_WALLS` / `ONE_WALL_PER_EDGE` /
  `PERF_PLAY_2_PIECES` / `PERF_PLAY_30_PIECES` ブロック。**EditorScript 17 PASS**。
- **未解決**: 依頼者環境で「2 ピース Play で FPS 8」を当方環境で再現できず（30 ピースでも 40+ 維持）。
  video2 のスロット重複バグ(壁 10〜20 枚同一スロット → 半透明 box の猛烈なオーバードロー)が
  主因の可能性。要 再検証。
- **video1「床と壁のサイズが違う/位置ズレ」= aim-level バグを修正**。`PaletteAdd` が注視点の
  階を `round(camY/g)` で求めていたため mid-story(y=45 等)で 1 つ上の階へ跳ね、壁/床が
  足場から浮いて未接地→撤去されていた。`floor(camY/g)`（＝注視点が入っている階)に変更。
  床の pos.y も `level*g`(既存タイル基準)へ統一。→ 足場上に壁を置くと必ず接地、壁と床の X が揃う。
  スクリプト `WALL_FLOOR_ALIGN`。

### 今セッション追補3（コミット `c254484`）: 建築の根元判定（structural rooting）

依頼: 編集可能ビルドピースが宙に浮くのを恒久禁止（Fortnite の rooted 不変条件）。設計 = [docs/建築_根元判定_仕様分析.md](docs/建築_根元判定_仕様分析.md)。

- `BuildingManager` に `RootMode` / `IsRootAnchor` / `PieceSupports`（有向支持判定）/ `ComputeRootedFlags`
  （ルートからのフラッドフィル）を追加。`IsGroundOrSupportReachable` / `CollapseUnsupportedPieces` を
  これに載せ替え、`isFixedGeometry` 依存を撤去。
- `GameScene::OnInit`: StageEditer は `StageGeometryOnly`（編集不可ピースだけが地面）、
  通常プレイは `GroundPlaneAndFixed`（従来どおり `gridCoord.y<=0` / `isFixedGeometry`）。
- StageEditer: 未接地の編集可能ピースは `PaletteAdd` / `Duplicate` / `Paste` で**配置拒否**、
  移動・削除後に `MaybeRunRootCollapse()`（ドラッグ確定後に一度だけ崩壊）。Undo/Redo は編集モード中
  `includeEditablePieces=true` にして崩壊を Ctrl+Z で復元可能に。
- F11 Stage Check に `UNROOTED_PIECE`。
- 検証: **EditorScript 14 PASS**（`ROOT_NO_FLOATING` / `ROOT_COLLAPSE_ON_DELETE` 追加）、
  **DebugScript 214/214**、Debug/Develop/Release ビルド成功。

### 今セッション追補2（コミット `131b438`）: 床/足場の Z-fighting 対策

依頼者の実機確認フィードバック。「床建築と足場が同じ高さに重なると地面がチカチカする」＝ Z-fighting。

- **床/階段を、同じグリッドセルの別の床/階段と「同じ高さ」に置かせない**（`ResolveFloorStack()` 新設）。
  高さ差が半セル（`g*0.5`）未満なら衝突とみなし、`ブロッカーの上端 + g` へ 1 段持ち上げる（多段対応）。
  マーカー（小床パッド）は床扱いしない。`PaletteAdd` / `DuplicateSelected` / `PasteClipboard` /
  `ApplyPlacement`（ドラッグ・ギズモ・nudge・スナップ・スクリプト）/ Inspector Position・Snap To Grid で適用。
- **エディタカメラの near plane を 1.0 → 5.0**（`kNearPlane`。SceneView / GameView パネル両方）。
  深度精度を稼いで遠方の面同士の Z-fight を低減。SceneView 最短距離 10 / TPS カメラのコリジョンマージンより
  手前なので実害なし。**本編カメラ（`system/camera.cpp`）は変更していない。**
- 既存の重なりピースは Stage Check が `overlap` として検出済み（自動修正はしない）。
- スクリプト: `EditorScript.txt` に `FLOOR_NO_COPLANAR` ブロック追加（**12 PASS**）。

### 今セッション追補（コミット `926193b`）: Hierarchy 表示・編集可能ピースの配置修正

依頼者の動画フィードバックへの対応。

- **Hierarchy に Player / PlayerSpawn / Goal を表示**（[StageEditorController.cpp](scene/StageEditorController.cpp)
  `DrawHierarchyPanel`）。先頭に「Player」行 + マーカーを種別名（`MarkerName`）で表示 → 区切り線 → 通常ピース。
  マーカーは従来「Floor_N」表記だった。Inspector の Object ID 表記もマーカー名へ。
- **Hierarchy とビュー選択の同期**。Hierarchy 行クリックで `m_selected` / `m_playerSelected` を設定、
  SceneView クリック（`PickPieceAt`）で選ばれたものが Hierarchy でハイライトされる（`selectPiece` ラムダで統一）。
- **編集可能 Wall / 床 / Plain 壁・床・階段の配置 Y を修正**（`PaletteAdd`）。オービットカメラの
  `m_camera.target.y` が床中心（≒ y-1）を指していても床の「上」のセルへ置くよう
  `gy = max(0, round(pos.y/g))` に変更（従来は `round(pos.y/g - 0.5)` で足場の下 y=-45 に生成されていた）。
- **足場（グリッド Y=0）より下へは配置不可**。`ClampPlacementToPlatform()` を新設し、`ApplyPlacement`
  （ドラッグ / ギズモ移動 / nudge / スナップ / スクリプト）と Inspector の Position 入力の両方で適用。
  壁は `position.y >= g*0.5` かつ `gridCoord.y >= 0`、床/階段/マーカーは `position.y >= 0`。
- スクリプト: `EditorScript.txt` の `EDITABLE_PALETTE` / `PLAYER_INSPECT` を拡張
  （`ASSERT_PIECE_TRANSFORM selected pos_y>` で配置 Y と足場下クランプを検証）。**11 PASS 維持**。

### 今セッション（コミット `6112d87`）: PlayerSpawn/Goal 反映・playerObject 選択・編集可能 Palette

**① PlayerSpawn / Goal をゲームへ反映**
- `GameScene::SetEditorPlayOverrides(hasSpawn, spawnPos, hasGoal, goalPos)` を新設
  （[GameScene.cpp](scene/GameScene.cpp) `EnterEditorPlay` 直後）。`m_hasEditorSpawnOverride` /
  `m_editorSpawnOverride` を持ち、`ResetPlayerPosition` がスポーンに反映。Goal 有りなら
  `m_goalPosition` をマーカー位置へ上書き＋到達半径を `GridSpacing*0.25` へ拡張、Start/Goal 目印
  GameObject も追従。マーカー無しの項目は従来のハードコード値へフォールバック。
- `StageEditorController::PushMarkerOverridesToGame()` を `RequestPlay()` 冒頭で呼ぶ。
  `m_pieceMarkers` を走査し PlayerSpawn/Goal の world XZ（+ 床上面 Y = pos.y + size.y*0.5）を渡す。
- マーカー種別は StageLayout に永続化しない（セッション内のみ有効）。永続化は §5 のとおり未実装。

**③ 編集可能 Wall / Floor を Palette に追加**
- `CreateStagePiece(placement, bool editable=false)` に editable 引数を追加。true で
  `isEditable=true`（セルは全 solid 初期化・色は建築色）。
- `PaletteAdd(BuildingType, bool editable=false)` に伝播。Palette に「Editable Wall / Editable Floor」
  ボタンを追加（Marker セクションの上、[StageEditorController.cpp](scene/StageEditorController.cpp)
  `DrawPalettePanel`）。グリッド整合は既存 PaletteAdd と共通。
- 注意: 編集可能ピースは Hierarchy 一覧 / Undo スナップショット（`s.pieces`）には載らない
  （既存の editablePieces 経路。debug-cut 壁と同じ扱い）。追加直後の Undo では消えない。

**② Play 中に playerObject を選択 → Inspector にプレイヤーパラメータ**
- `GameScene::DrawPlayerInformationWindow` の本体を `DrawPlayerParametersEditor()`（Begin/End なし・
  **ガード外**にコンパイル）へ切り出し。Player Information ウィンドウと Inspector で共用。
- `StageEditorController::m_playerSelected` を新設。`PickPieceAt` に Ray-AABB
  （`RayIntersectsAabb`）でプレイヤー本体判定を追加。ピースと両方ヒット時は原点に近い方を選択。
- `DrawInspectorPanel` 冒頭でプレイヤー選択時に `m_owner.DrawPlayerParametersEditor()` を描く。
  Stop / 別ピース選択 / 空クリックで解除。
- スクリプト: `EDITOR_SELECT player` / `ASSERT_EDITOR_SELECTED player` /
  `ASSERT_PLAYER_NEAR` / `ASSERT_GOAL_NEAR` / `ASSERT_EDITABLE_COUNT` /
  `EDITOR_PALETTE_ADD EditableWall|EditableFloor` を追加。

### コミット `7d8365b`（Play テスト周りの不具合修正・日本語化）
- F11 最大化で zero-size `InvisibleButton` の assert → abort する不具合を修正。
- ツールバーを 2 段化（グループ見出し / 色分け / 全項目に日本語ツールチップ）。日本語は `U8(u8"...")`
  ヘルパ（[StageEditorController.cpp](scene/StageEditorController.cpp) 先頭）経由。**以後 ImGui へ日本語を渡す時は必ず `U8()` を使う。**
- Play 中に WASD/Jump が効かない → `m_suppressGameInput` の判定を `io.WantCaptureKeyboard` →
  `io.WantTextInput` に変更（[StageEditorController.cpp:183 付近](scene/StageEditorController.cpp)）。
- Play 中の本編 HUD（タイマー/照準/操作案内/Clear・GameOver）を GameView パネルへ重ねて描画。
  描画基準を `GetGameUiViewport()` に集約、`DrawGameViewPanel` が `SetGameUiViewport` を毎フレーム設定。
- Play 中 15 秒でエディタごと GameOverScene へ抜ける → `EnterGameState` でエディタ中は Scene 遷移せず
  その場にオーバーレイ表示。Enter/Space でリトライ。
- 壁編集モード中にマウスカーソルを表示（`UpdateCursorCaptureState` に `!m_isWallEditMode`）。
- 編集セルのマウス投影を GameView パネル矩形/射影基準に修正（`GetPickViewport()` /
  `SetGameViewPickCamera()`。通常プレイは従来どおり実画面フォールバック）。
- Reset / Apply の確認ダイアログを日本語化（操作名 `move/rotate/scale` とボタンは英語のまま）。
- Reset ボタン / Clear・GameOver リトライで Play 中の壁編集（穴）も元に戻す
  （`EditorSnapshot` に `isEditable=true` ピースのセル状態を含める / `CaptureEditablePieces` /
  `RestoreEditablePiecesTo` / `RestartEditableToPlayStart`）。**Stop は編集を保持**（依頼どおり）。
- Stop / Clear / GameOver 後にプレイヤー回転と TPS カメラ yaw/pitch を初期視点へ戻す
  （`ResetPlayerPosition` に追記、`m_initialTpsCameraYaw/Pitch`）。

### コミット `7cbd6c4`（新ステージ制作・編集壁撤去・F11 最大化の改善）
- `StageLayout.txt` を足場（Plain Floor）だけの新ステージへ差し替え。9×13＝117 枚、全て
  `position.y = 0`（グリッド下面 = `kBuildingGroundY`）。範囲 X45–765 / Z45–1125。旧 73 ピースはスクラッチ退避。
- 仕様確認用の編集壁4枚を撤去。`GameScene.cpp` 先頭 `constexpr bool kSpawnDesignedEditableWalls = false;`
  で `CreateDesignedEditableWalls()` を `if constexpr` 無効化（戻す時は `true`、関数本体は残置）。
- F11 最大化中に **Object/Asset Palette・Hierarchy・Inspector を残す**レイアウトへ変更
  （`ComputeLayout` 最大化分岐）。GameView / Console / Debug Info は非表示。
  各 `DrawXxxPanel` 冒頭に `w<1||h<1` で描画スキップのガード。
  右3パネルの幅は最大化中もスプリッターでドラッグ変更可（`m_maxFracScene/Palette/Hierarchy/Inspector`、
  `DrawSplitters` 最大化分岐）。
- 検証補助を編集壁ゼロ前提へ更新（`EDITOR_DEBUG_CUT_WALL` は壁が無ければ 1 枚 spawn /
  `ASSERT_EDITABLE_WALLS_SOLID` は 0 枚でも PASS / `EDIT_WALL_RESET` テストを再構成）。

---

## 2. 現在正常に動作している内容

- 通常起動でエディタ 6 パネル表示（F11 最大化で SceneView + 右3パネル、Restore で戻る）。
- SceneView カメラ（指数ズーム / Alt+LMB オービット / Alt+WASD / MMB パン）。
- ギズモ W/E/R/Q、スナップ Move/Line/Grid/Edge/Floor、Palette 追加（Plain Wall/Floor/Stairs + Marker）、
  Undo/Redo、Reset、Duplicate/Copy/Paste/Delete。
- 選択ピースの赤いワイヤーフレーム。
- Play 中: WASD/Jump 移動、HUD が GameView に表示、壁編集モードでカーソル表示、
  編集セルのマウス選択・パターン適用（`EDIT_WALL_RESET` 自走 PASS で確認）。
- Stop / Clear / GameOver 後にプレイヤー・カメラが初期位置・初期視点へ戻る。
- Reset ボタンで Play 中の壁編集も元に戻る（確認ダイアログ日本語）。
- **Play 開始でプレイヤーが PlayerSpawn マーカー位置に出る。Goal マーカーに乗るとクリア**（無ければ従来値）。
- **Palette の Editable Wall / Editable Floor で Play 中に F 編集できるピースを置ける**。
- **Play 中に SceneView でプレイヤーをクリック → Inspector にプレイヤーパラメータ**（PRS / Movement /
  Camera / Jump / Collision / Debug）。
- **Hierarchy に Player / PlayerSpawn / Goal 行が出る**。行クリック / SceneView クリックで選択が同期する。
- **Palette 追加ピースは足場の上に出る。足場（グリッド Y=0）より下へはドラッグ / Inspector でも配置できない。**
- **床/階段を足場や別の床と同じ高さに重ねると自動で 1 段上へ逃げる（地面のチカチカ = Z-fight 防止）。**
- Apply To Stage（Object 単位差分・チェック反映・Cancel 不変）。
- 日本語ツールチップ・ダイアログが文字化けせず表示。
- Debug/Develop/Release で FPS 60。

---

## 3. 主な変更ファイル（今セッション）

- `GameObject/Building/BuildingManager.{h,cpp}` — `RootMode` / `IsRootAnchor` / `PieceSupports` /
  `ComputeRootedFlags` 追加、`IsGroundOrSupportReachable` / `CollapseUnsupportedPieces` 全面差し替え
- `scene/GameScene.{h,cpp}` — `m_buildingManager.SetRootMode(...)` / `SetEditorPlayOverrides` / `m_hasEditorSpawnOverride` /
  `ResetPlayerPosition` のスポーン上書き / `CreateStagePiece` に editable 引数 /
  `DrawPlayerParametersEditor` 切り出し（ガード外）
- `scene/StageEditorController.{h,cpp}` — `PushMarkerOverridesToGame` / `PaletteAdd` editable +
  配置 Y 修正 / `ClampPlacementToPlatform` / `ResolveFloorStack`（床の同一平面回避）/ `kNearPlane` 1→5 /
  Palette ボタン追加 / `m_playerSelected` + `PickPieceAt` の Ray-AABB / `RayIntersectsAabb` /
  Hierarchy に Player・マーカー行 + 選択同期 / Inspector・SceneView 表示 / スクリプトコマンド追加
- `EditorScript.txt` — `MARKER_SPAWN_GOAL` / `EDITABLE_PALETTE` / `PLAYER_INSPECT` / `FLOOR_NO_COPLANAR`

### 主な変更ファイル（`54e5d9e` 以降）

- `scene/GameScene.{h,cpp}` — HUD viewport / GameOver ガード / カーソル / 編集セル投影 /
  編集壁スナップ復元 / カメラ・プレイヤー向きリセット / `kSpawnDesignedEditableWalls` /
  `ASSERT_PIECE_GRID_ALIGNED` ディスパッチ
- `scene/StageEditorController.{h,cpp}` — F11 splitter ガード / ツールバー 2 段化 + `U8()` /
  `WantTextInput` / 赤い選択枠 / `SetGameUiViewport` / `SetGameViewPickCamera` / ダイアログ日本語化 /
  `EditorSnapshot.editablePieces` + baseline / `RestartEditableToPlayStart` / F11 最大化レイアウト +
  `m_maxFrac*` スプリッター / Palette グリッド整合 / 検証コマンド追加
- `StageLayout.txt` — 足場だけの新レイアウト（117 枚）
- `EditorScript.txt` — `EDIT_WALL_RESET` ブロック、グリッド整合ブロック

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（既知 `LNK4075` warning のみ）。
- **`EditorScript.txt` 自走検証**: `TOTAL 14 PASS / 0 FAIL`（F13/F4/F8/F9/F3/F10/F11 + `EDIT_WALL_RESET`
  + `MARKER_SPAWN_GOAL` / `EDITABLE_PALETTE` / `ROOT_NO_FLOATING` / `ROOT_COLLAPSE_ON_DELETE` /
  `PLAYER_INSPECT` / `FLOOR_NO_COPLANAR`）。
  → `debug_output/stage_editor_selftest.txt`。実行は `TPS_ENABLE_EDITOR_SCRIPT=1` かつ **cwd = プロジェクトルート**。
- **`DebugScript.txt` 回帰**: `Line 214/214 Status Finished`（`TPS_ENABLE_DEBUG_SCRIPT=1`）。
- スクショ確認: `debug_output/player_inspector.png`（Hierarchy 先頭に Player/PlayerSpawn/Goal 行・Player
  ハイライト、Position が PlayerSpawn 位置と一致、編集可能 Wall が足場の上に 3x3）。
  `debug_output/floor_stacked.png`（足場セルへ動かした床が Y=90 へ持ち上がり、Z-fight なし）。
- スクショ確認: 2 段ツールバー / 日本語表示（豆腐なし）/ 赤い選択枠 / Play 中 HUD /
  Stop でカメラ初期視点復帰 / Reset で穴が塞がる / F11 最大化で 3 パネル表示。
- 動画で依頼者が実機確認済み: Play 中の建築編集操作、日本語ツールチップ、カメラ復帰。

---

## 5. 未解決の問題

### 前セッションの新規要望 → 今セッションで実装済み（§1「今セッション」参照）
1. PlayerSpawn / Goal をゲームへ反映 … **完了**（セッション内のみ有効。永続化は下記）。
2. Play 中に playerObject を選択 → Inspector … **完了**。
3. 編集可能 Wall / Floor を Palette へ … **完了**。

### 建築の根元判定（structural rooting）… F1〜F4 実装済み（追補3）
- 依頼者の §7 4点 OK 済み（自動崩壊+Undo / isFixedGeometry は触らず isEditable で判別 /
  床の水平片持ち許可 / 通常プレイも対応可）。設計 = [docs/建築_根元判定_仕様分析.md](docs/建築_根元判定_仕様分析.md)。
- 残: F5 追加テスト拡充は最小限で実施済み。通常プレイの「有限足場」化は当面 `GroundPlaneAndFixed`
  据え置き（DebugScript 資産が無限地面前提のため）。将来ステージ毎フラグにするなら別途。

### 残タスク・既知の制限
- **マーカー種別 / 編集可能ピースの StageLayout 永続化が未実装**。`StageLayout.txt` は
  8 フィールド固定行で、marker 種別（`m_pieceMarkers`）も `isEditable` フラグも保存されない。
  現状 PlayerSpawn/Goal/Editable ピースは「エディタセッション内で置いて Play」する分には動くが、
  再起動 / Apply→リロードすると消える（marker は Plain Floor として復元、Editable は保存対象外）。
  → 対応するなら: 行フォーマットを拡張（9 列目 markerKind / isEditable）し、`GameScene::LoadStageLayout` /
  `WriteStageLayoutPlacements` と、controller 側で load 後に `m_pieceMarkers` を復元する経路が要る。
- 編集可能ピースは Hierarchy 一覧・Undo スナップショット（`s.pieces`）非対象（§1 注記）。
- スプリッター比率の起動間保存は未実装。
- Hierarchy 検索、Inspector の Name/Collision/Layer は未実装（仕様書スコープ外）。
- 旧 `scene/StageEditerScene.{h,cpp}` 残置（`GameScene::StopStageEditerRuntime()` が参照）。
- `DebugScript.txt` 後半 scale90 セクションは編集壁撤去でスクショが空通路になる（テスト失敗ではない、`214/214` 維持）。

---

## 6. 次に行う作業

1. 今セッション分の未コミット変更をコミット（コミット文は依頼者へ提示してから）。
2. **marker 種別 / 編集可能ピースの StageLayout 永続化**（§5 残タスク）。これが入ると
   「エディタで組んだステージを保存 → 実プレイ」が成立する。実プレイ側（Title→StageSelect→GameScene）で
   スポーン/ゴールをマーカーから読む経路も要検討（現状 override はエディタ Play 専用）。
3. 依頼者が動画で実機確認 → フィードバック反映。
4. 各実装後に `EditorScript.txt` へ回帰ブロックを追記し `TPS_ENABLE_EDITOR_SCRIPT=1` で自走 → 11+ PASS 維持。

---

## 7. Definition of Done（現時点）

- Debug / Develop / Release の x64 ビルド成功。
- `EditorScript.txt` 自走が `TOTAL: 11 PASS / 0 FAIL`、`DebugScript.txt` が `Line 214/214 Finished`。
- 検証用一時ファイルが残っていない。`imgui.ini` が git clean。
- 通常起動でエディタ 6 パネル表示、F11 最大化で SceneView + Palette/Hierarchy/Inspector 表示。
- Play 中: WASD/Jump 移動、HUD 表示、壁編集モードでカーソル表示、マウスで編集セル選択・適用。
- Stop / Clear / GameOver 後にプレイヤー・カメラが初期位置/初期視点へ戻る。
- Reset ボタンで Play 中の壁編集も戻る。ツールチップ・ダイアログが日本語で文字化けなし。
- ピースの選択・移動・回転・拡縮・追加・削除・複製・Undo/Redo・各種スナップが動く。
- Stage Check で浮き/重なり/場外/Spawn・Goal 欠落を検出し Console から選択+Focus+Fix。
- Apply To Stage の差分ダイアログ（チェック反映・Cancel 不変）が動く。
- 未確認項目（§5）は未確認として明記されている。

### 新規要望の完了条件（今セッション） — すべて達成
- ① Play 開始でプレイヤーが PlayerSpawn マーカー位置に出る。Goal マーカーに乗るとクリアになる。
  → 自走 `MARKER_SPAWN_GOAL` PASS（`ASSERT_PLAYER_NEAR` / `ASSERT_GOAL_NEAR`）、スクショで Position 一致確認。
- ② Play 中に SceneView で playerObject をクリック → Inspector にプレイヤーパラメータが出て編集できる。
  → 自走 `PLAYER_INSPECT` PASS、`debug_output/player_inspector.png` で目視確認。
- ③ Palette の新ボタンで編集可能な Wall / Floor を置ける。置いたピースは Play 中に F で編集できる。
  → 自走 `EDITABLE_PALETTE` PASS（`ASSERT_EDITABLE_COUNT` / `ASSERT_EDITABLE_WALLS_SOLID` /
  `ASSERT_EDITABLE_WALL_HOLE`）。

### 残（次チャット）: StageLayout への marker / editable 永続化（§5・§6）。
