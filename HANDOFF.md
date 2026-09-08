# HANDOFF

更新日: 2026-09-08

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。修正速度より品質優先。
- 参考: [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) /
  [docs/建築_根元判定_仕様分析.md](docs/建築_根元判定_仕様分析.md)（Fortnite structural rooting の仕様と設計）
- **カメラ調整中**。`88af5a7` = 遮蔽は壁のみ / カメラ床Y=「足元+6」/ 最小距離42 / 補間。依頼者 実機確認待ち。
  `606a60f`〜`f18a836` = 実機OK。`2266aee`(階段OBB遮蔽) / `09de7e3`(最小距離のみ) は NG だった。

## 現在地

StageEditer = `GameScene` のサブモード。`StageEditorController`（`scene/StageEditorController.{h,cpp}`）が
SceneView（編集オービットカメラ）と GameView（実ゲームカメラ・実プレイ）を別 RenderTarget へ描き、
ImGui パネルで同時表示。両ビュー同一 `BuildingManager`。起動時に `game.cpp` が
`StageSelection::EnterStageEditorEditor(Tutorial)` を立てて `GameScene` へ遷移。
`StageLayout.txt` = 足場だけの新ステージ（Plain Floor 117 枚、`position.y=0`、9×13、X45–765 / Z45–1125）。

- ピース種別: Wall/Floor/Stairs。`isEditable`=Play 中に F で 3x3 編集する建築、`!isEditable`=ステージ形状（足場・Plain）。
- グリッド: `m_buildGridSpacing`（現在 **90**、`GameSceneDebugSettings.txt` 由来）。`WallThickness 1` / `Floor/StairsThickness 2`。

---

## 1. 今セッションで実装した内容（コミット順）

| commit | 内容 |
|---|---|
| `6112d87` | **PlayerSpawn/Goal をエディタ Play へ反映**（`GameScene::SetEditorPlayOverrides` / `PushMarkerOverridesToGame`）。**Play 中 playerObject を選択→Inspector**（`DrawPlayerParametersEditor` をガード外へ切り出し、`PickPieceAt` に Ray-AABB）。**Palette に Editable Wall/Floor**（`CreateStagePiece(placement, editable)`）。 |
| `926193b` | **Hierarchy に Player/PlayerSpawn/Goal 行**＋行/ビュー選択の同期。**Palette 配置 Y 修正**（足場の上に置く）。**足場（グリッド Y=0）より下へ配置不可**（`ClampPlacementToPlatform`）。 |
| `131b438` | **床/足場の Z-fighting 対策**（`ResolveFloorStack`：同セル同高さの床を 1 段上へ）。エディタ near plane 1→5。 |
| `7dc200a` | 建築 根元判定の仕様分析 + 詳細設計ドキュメント。 |
| `c254484` | **建築 根元判定（Fortnite structural rooting）**。`BuildingManager` に `RootMode`（StageEditer=`StageGeometryOnly` / 通常プレイ=`GroundPlaneAndFixed`）/ `IsRootAnchor` / `PieceSupports`（有向支持）/ `ComputeRootedFlags`（フラッドフィル）。`IsGroundOrSupportReachable` と `CollapseUnsupportedPieces` を全面差し替え。**未接地の編集ピースは PaletteAdd/Duplicate/Paste で配置拒否、移動・削除後に `MaybeRunRootCollapse()` で崩壊**（編集モード Undo/Redo は `includeEditablePieces=!m_playing` で復元可）。F11 Stage Check に `UNROOTED_PIECE`。 |
| `99fb776` | **1 グリッド辺 / 1 セルに 1 ピース**（`SlotAlreadyOccupied` を PaletteAdd/Duplicate/Paste へ）。**`ComputeRootedFlags` をキャッシュ化**（`m_rootCacheValid` / `m_rootedCache` / `m_rectsCache`、ピース変更で無効化）→ 毎フレーム呼ばれても O(N)。 |
| `1f88fd1` | **Palette 配置の aim-level を `round`→`floor(camY/g)`**。mid-story（y=45 等）を見ると 1 階上へ跳ね、壁/床が足場から浮いて未接地→撤去される事故を解消。床 pos.y は `level*g` に統一。 |
| `7cb7084` | **Palette 連打で周囲へ敷き詰め**。狙ったセルが埋まっている/未接地なら注視点から渦巻き状に空きスロットを探してずらす（FPS 検証等の大量配置が楽に）。`EDITOR_PALETTE_SPAM` スクリプト。 |
| `3a998aa` | **① 階段の継ぎ目スナップ**（`PaletteAdd(Stairs)`：既存階段の高い端へ繋がる位置なら延長へ正確スナップ→段差なし）。**② Edge Snap を Stairs 対応**（`TryEdgeSnap` の対象/元に Stairs 追加、壁/床が階段側面へ密着）。**③ Apply Window を開いている間、保存対象の全ピースを SceneView 赤枠表示**（`DrawPlacementOutline` 切り出し）＋「全体を Focus」ボタン。`GetWallForward/GetWallRight` を public 化。 |
| `606a60f` | **① 壁の継ぎ目ズレ修正**。原因: 壁を 90 度回転すると「線に乗る軸/セルをまたぐ軸」が入れ替わるのに position を動かさず、隣の壁と半セルずれていた（保存済み `StageLayout.txt` の壁が x≈404/501・z=線 で散らばっていたのがこれ）。`RotateSelected`: 今いるセルを回転前の向きから一意に求め、その南西角を軸に新しい向きの正しいスロットへ置き直す（繰り返してもドリフト無し）。`ApplyPlacement`: **Line/Grid スナップ中は壁を必ず正しいスロット（線+セル中心+階の中央）へハード吸着**。`Snap To Grid` ボタンも壁を正しいスロットへ。 **② 階段が 1 グリッドに収まらない件**。`PieceHalfExtent`(Stairs): 平たいスラブ→ **1 セル立方(高さ=gridSize)**。選択枠・端吸着・隙間判定・浮きチェックが 45 度ランプと一致。`ApplyPlacement`/`Snap To Grid`: **階段はセル中心 + 階の中央(y=level*g+g/2)へ吸着**。`EDITOR_CAM_TARGET` 第4引数=オービット距離。 |
| `c0eaa4b` | **① 回転ギズモの暴れ修正**。中心 30px 以内はデッドゾーン（`m_gizmoDrag.rotateEngaged`）、抜けた瞬間に基準角を取り直す + 1 更新の角変化を制限。 **② `Hierarchy` に `StageManager` 行**（`EDITOR_SELECT stagemanager`）。 **③ 登坂カメラ**: `FindNearestPieceHitDistance(wallsOnly)` でカメラ衝突は Wall のみ / `TPSCamera::UpdateDistanceLerp` を両側補間。 |
| `d051c3c` | **① StageManager から Grid/Pieces・Layout セクション削除**（Timer と Markers のみ）。**② 回転ステップを 90°→40° 相当**（最初の 1 回転は約 20° 掃引）。 **③ カメラのカクつき対策(縦追従)**: `TPSCamera` に**注視点の縦方向だけ指数減衰追従**（`m_pivotFollowY` / 時定数 0.085s / 最大遅れ 150）。横は Player 密着のまま。`SnapToTarget()` を `ResetPlayerPosition` で呼ぶ。 |
| `f18a836` | **Play 中の編集ワークフロー**。`CanEditNow() = !m_playing \|\| m_editorPaused`。Play 中(未 Pause)の編集操作は `GuardEditDuringPlay()` → 案内モーダル or 自動 Pause + トースト。Palette / ギズモ掴み / 本体ドラッグ / Delete・Ctrl+D・Ctrl+V / Inspector が対象。設定 `m_editorAutoPauseOnEdit`（`EditorAutoPauseOnEdit` キーで永続化）。検証用: `EDITOR_SET_AUTO_PAUSE` / `EDITOR_TRY_EDIT` / `ASSERT_CAN_EDIT` / `ASSERT_GUARD_EDIT` / `ASSERT_PAUSE_MODAL`。 |
| `2266aee` `09de7e3` | (カメラ試行錯誤。階段OBB遮蔽 / 最小距離のみ。どちらも実機 NG。`88af5a7` で確定。) |
| `88af5a7` | **カメラ当たり判定を Fortnite/SpringArm の一般解へ**。① **遮蔽対象は「壁」だけ**（`FindNearestPieceHitDistance` forCamera: `type != Wall` は skip）。床・階段は歩く面なので遮らない。旧 `wallsOnly`/`RayHitsStairsBox` 撤去。 ② **カメラ床Y = 足元(歩行面) + 6**（`kCameraFloorAboveFeet`）。カメラは常に歩行面以上 → 奥へ下がる斜面は必ず視線より下で、裏面を映さない。下る階段の上・ピッチアップ地面裏も同時解決。位置Yでなく**距離**で適用（`(pivot.y-cameraFloorY)/-pivotToCamera.y`。位置クランプは `CalculateCursorAimDirection` を変え建築プレビューの狙い層をずらすため不可、で確定）。 ③ **最小カメラ距離 42**（`kMinCameraDistance`）。 ④ 衝突距離補間: 寄る 520 / 離れる 300 u/s。 ⑤ `m_pivotFollowY`: 上り 0.12s / 下り 0.14s、maxLag 60。 検証: `EDITOR_PLAYER_TELEPORT` / `EDITOR_CAMERA_YAW/PITCH` / `ASSERT_CAMERA_ABOVE_FEET` / `ASSERT_CAMERA_DIST_MIN`、`CAMERA_STAIRS_NO_CLIP`。 |

---

## 2. 現在正常に動作している内容

- エディタ 6 パネル（F11 最大化で SceneView + Palette/Hierarchy/Inspector、Restore で戻る）。日本語表示 文字化けなし。
- ギズモ W/E/R/Q、スナップ Move/Line/Grid/Edge(壁/床/**階段**)/Floor、Undo/Redo、Duplicate/Copy/Paste/Delete。選択ピース赤枠。
- Palette: Plain Wall/Floor/Stairs / Editable Wall/Floor / PlayerSpawn/Goal マーカー。**連打で既存を避けて敷き詰め**。
- **1 辺 1 壁 / 1 セル 1 床（同スロット重複不可）**。**足場と同高さの床は 1 段上へ**。**足場より下へは置けない**。
- **壁は 90 度回転しても正しいグリッドスロットへ置き直され、継ぎ目がズレない**。**Line/Grid スナップ中は壁/階段が必ずスロット（線+セル中心+階の中央）へ吸着**。
- **階段は 1 グリッドセル立方（選択枠・端吸着・隙間・浮き判定がランプの見た目と一致）。壁と階段を隣接させても隙間 0。連続配置で段差 0。**
- **回転ギズモ**: リング中心付近のデッドゾーンで暴れない。 **Hierarchy `StageManager` 行** → Inspector に制限時間 / Spawn・Goal / グリッド / 厚み / ステージ保存。
- **登坂カメラ**: カメラ衝突は Wall のみ。衝突距離を両側補間 → 階段を登ってもカメラが揺れない（当方コード確認・実機は依頼者確認待ち）。
- **根元判定**: 編集ピースは足場 or 既存 rooted 建築に接続していないと置けない/崩壊する。Ctrl+Z で復元。
- **階段の連続配置で継ぎ目の段差なし**。壁/床を階段の側面へ Edge スナップで密着。
- Hierarchy に Player / PlayerSpawn / Goal 行。行クリック / SceneView クリックで選択同期。
- Play: WASD/Jump、HUD 表示、壁編集モードでカーソル表示、マウスで編集セル選択・適用。
- **Play 開始でプレイヤーが PlayerSpawn 位置に出る。Goal に乗るとクリア**（マーカー無ければ従来値）。
- **Play 中に playerObject を選択→Inspector にプレイヤーパラメータ**（PRS/Movement/Camera/Jump/Collision/Debug）。
- Stop / Clear / GameOver 後にプレイヤー・カメラが初期位置/初期視点へ戻る。Reset で Play 中の壁編集も戻る。
- F11 Stage Check（浮き/重なり/場外/Spawn・Goal 欠落 + `UNROOTED_PIECE`）→ Console から選択+Focus+Fix。
- Apply To Stage の差分ダイアログ（チェック反映・Cancel 不変）。**開いている間 保存対象を全て赤枠表示**。
- **建築 30〜80 枚配置しても Play で FPS 40+**（当方環境）。Debug/Develop/Release で通常時 FPS 60。

---

## 3. 主な変更ファイル（今セッション）

- `GameObject/Building/BuildingManager.{h,cpp}` — `RootMode` / `IsRootAnchor` / `PieceSupports` / `SupportsWithRects` /
  `ComputeRootedFlags` + キャッシュ / `IsGroundOrSupportReachable` / `CollapseUnsupportedPieces` 全面差し替え /
  `GetWallForward/Right` public 化。
- `scene/GameScene.{h,cpp}` — `m_buildingManager.SetRootMode(...)`（OnInit）/ `SetEditorPlayOverrides` /
  `m_hasEditorSpawnOverride` / `ResetPlayerPosition` のスポーン上書き / `CreateStagePiece(placement, editable)` /
  `DrawPlayerParametersEditor` 切り出し / `RefreshPlacedWallsForGridSettings` に `InvalidateRootCache`。
- `scene/StageEditorController.{h,cpp}` — `PushMarkerOverridesToGame` / `ClampPlacementToPlatform` /
  `ResolveFloorStack` / `SlotAlreadyOccupied` / `PaletteAdd`（aim-level floor / 渦巻き敷き詰め / 階段継ぎ目スナップ）/
  `MaybeRunRootCollapse` + `PruneDeadPieceTracking` / `m_playerSelected` + `PickPieceAt` Ray-AABB /
  Hierarchy の Player・マーカー行 + 選択同期 / `TryEdgeSnap` に Stairs / `DrawPlacementOutline` +
  Apply modal 全赤枠 + `FocusCameraOnApplyRows` / スクリプトコマンド多数。
- `EditorScript.txt` — 回帰ブロック 22 個（下記）。
- `docs/建築_根元判定_仕様分析.md` — 新規。

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（既知 `LNK4075` warning のみ）。
- **`EditorScript.txt` 自走: `TOTAL 29 PASS / 0 FAIL`**（2026-09-08）。実行は `TPS_ENABLE_EDITOR_SCRIPT=1` かつ **cwd = プロジェクトルート**、
  結果は `debug_output/stage_editor_selftest.txt`。新規: WALL_ROTATE_SEAM / WALL_LINE_SNAP_SEAM /
  STAIRS_ONE_GRID / STAIRS_CONNECT_GAP / STAGE_MANAGER_PANEL。
  スクショ: `stairs_one_grid.png`（選択枠=セル1立方）/ `wall_rotate_seam.png`（壁2枚 継ぎ目ズレ無し）/
  `stage_manager_panel.png`（Hierarchy StageManager → Inspector ステージ設定）。
  ※ EDITOR_SCREENSHOT はごく稀にクリア直後(青一色 4386B)を掴むことがある。中身が空なら再実行で撮り直せる。
- **`DebugScript.txt` 回帰**: `Line 214/214 Status Finished`（`TPS_ENABLE_DEBUG_SCRIPT=1`）。
- スクショ目視確認: `debug_output/` の `player_inspector.png` / `floor_stacked.png` / `root_no_floating.png` /
  `wall_floor_align.png` / `perf_spam_80.png` / `apply_outline_all.png`。

---

## 5. 未解決の問題 / 既知の制限

1. **StageLayout への marker 種別 / 編集可能フラグの永続化が未実装**（最優先の次作業）。
   `StageLayout.txt` は 8 フィールド固定行で、`m_pieceMarkers`（PlayerSpawn/Goal）も `isEditable` も保存されない。
   PlayerSpawn/Goal/Editable ピースは「エディタセッション内で置いて Play」する分は動くが、再起動 /
   Apply→リロードで消える。→ 行フォーマット拡張（markerKind / isEditable 列）+ `GameScene::LoadStageLayout` /
   `WriteStageLayoutPlacements` + controller 側で load 後に `m_pieceMarkers` 復元。
2. **通常プレイ側でスポーン/ゴールをマーカーから読む経路が無い**（`SetEditorPlayOverrides` はエディタ Play 専用）。
   Title→StageSelect→GameScene の実プレイでマーカー反映するには別途対応。
3. **動画3「2 ピース Play で FPS 8」が当方環境で再現できず**（30〜80 枚でも 40+ 維持）。
   キャッシュ化と 1辺1壁で対策済みだが、依頼者環境で再検証が必要（Hierarchy の実ピース数 / T 押下有無 / GPU を確認）。
4. **動画1「床と壁のサイズ差」= 位置ズレとして対応済み**（aim-level floor 化）。厚み（壁 1 / 床 2）の差自体は未変更
   （tuned 値なので依頼が無い限り触らない — memory `feedback_grid_size_values`）。
   **2026-09-08 の壁継ぎ目ズレ / 階段 1 グリッド超過も対応済み**（§1 の未コミット行）。
   `StageLayout.txt` に既に保存されてしまっている散らばり壁（id118〜129, x≈404/501）は、選択して回転 or `Snap To Grid` で
   スロットへ戻せる。依頼者が新ビルドで組み直し → Apply して保存し直すのが確実。
5. 通常プレイの根元判定は当面 `GroundPlaneAndFixed` 据え置き（DebugScript 資産が無限地面前提）。有限足場化は別途。
6. 編集可能ピースは Hierarchy 一覧・通常 Undo スナップショット（`s.pieces`）非対象（`s.editablePieces` 経由でのみ扱う）。
7. スプリッター比率の起動間保存 / Hierarchy 検索 / Inspector の Name/Collision/Layer は未実装（仕様書スコープ外）。
8. 旧 `scene/StageEditerScene.{h,cpp}` 残置（`GameScene::StopStageEditerRuntime()` が参照）。

---

## 6. 次に行う作業

1. **StageLayout への marker / editable ピース永続化**（§5-1）。これが入って初めて「エディタで組む→保存→実プレイ」が成立。
2. 実プレイ（Title 経由）でのマーカー反映（§5-2）。
3. 依頼者が新ビルドで実機確認 → 動画3 FPS の再現有無・動画1/2 の残り課題を確認 → フィードバック反映。
4. 各実装後に `EditorScript.txt` へ回帰ブロックを追記し `TPS_ENABLE_EDITOR_SCRIPT=1` で自走 → **22+ PASS 維持**。
5. 実装ごとにコミット（コミット文は依頼者へ提示してから）。実装報告には毎回「実機確認」欄（最小手順）を付ける。

---

## 7. Definition of Done（現時点）

- Debug / Develop / Release の x64 ビルド成功。
- `EditorScript.txt` 自走 `TOTAL: 29 PASS / 0 FAIL`、`DebugScript.txt` `Line 214/214 Finished`。
- 検証用一時ファイルが残っていない。`imgui.ini` が git clean。作業ツリー clean。
- 通常起動でエディタ 6 パネル表示、F11 最大化で SceneView + Palette/Hierarchy/Inspector 表示。
- Play 中: WASD/Jump 移動、HUD 表示、壁編集モードでカーソル表示、マウスで編集セル選択・適用。
- Stop / Clear / GameOver 後にプレイヤー・カメラが初期位置/初期視点へ戻る。Reset で Play 中の壁編集も戻る。
- ピースの選択・移動・回転・拡縮・追加・削除・複製・Undo/Redo・各種スナップ（Edge は壁/床/階段）が動く。
- 1 辺 1 壁 / 1 セル 1 床。足場と同高さの床は 1 段上。足場より下へ置けない。Palette 連打で敷き詰め。
- 未接地の編集ピースは配置拒否 / 支え喪失で崩壊（Ctrl+Z 復元）。F11 で `UNROOTED_PIECE` 検出。
- 階段の連続配置で継ぎ目に段差が出ない。
- Play 開始でプレイヤーが PlayerSpawn 位置に出る。Goal に乗るとクリア。Play 中 playerObject 選択で Inspector にパラメータ。
- Hierarchy に Player/PlayerSpawn/Goal 行、選択同期。
- Apply To Stage の差分ダイアログが動き、開いている間 保存対象を全て赤枠表示。
- 建築 30〜80 枚配置しても Play で FPS が大きく落ちない（当方環境 40+）。
- 未確認項目（§5）は未確認として明記されている。
