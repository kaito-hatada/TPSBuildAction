# HANDOFF

更新日: 2026-09-09

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎだけを基準に必要範囲を確認する。
- 参考: [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) /
  [docs/建築_根元判定_仕様分析.md](docs/建築_根元判定_仕様分析.md)
- **作業ツリー clean。全てコミット済み。** 現ブランチ `hatada`。直近コミット `e700b20`。

---

## 現在地

StageEditer = `GameScene` のサブモード。`StageEditorController`（`scene/StageEditorController.{h,cpp}`）が
SceneView（編集オービットカメラ）と GameView（実ゲームカメラ・実プレイ）を別 RenderTarget へ描き、ImGui 6 パネルで同時表示。
起動時に `game.cpp` が `StageSelection::EnterStageEditorEditor(Tutorial)` を立てて `GameScene` へ遷移。
`StageLayout.txt` = 足場だけの新ステージ（Plain Floor 117 枚、`position.y=0`、9×13、X45–765 / Z45–1125）。

- ピース種別: Wall/Floor/Stairs。`isEditable`=Play 中に F で 3x3 編集する建築、`!isEditable`=ステージ形状（足場・Plain）。
- グリッド: `m_buildGridSpacing`（現在 **90**、`GameSceneDebugSettings.txt` 由来）。`WallThickness 1` / `Floor/StairsThickness 2`。
- 保存フロー: 上部バー **Apply To Stage**（差分ダイアログ確認 → `StageLayout.txt` へ書き込み）。

---

## 1. 直近セッション（2026-09-08〜09）で実装した内容

依頼者の動画フィードバックに沿った StageEditer / カメラの調整。コミット `606a60f`〜`e700b20`。

### 壁・階段のスナップ
- **壁の 90 度回転**: `RotateSelected` が「回転前の向きから求めたセル」の南西角を軸に、新しい向きの正しいスロット（線+セル中心+階の中央）へ置き直す。繰り返してもドリフトしない。継ぎ目ズレ解消。
- **Line/Grid スナップ中は壁/階段を必ず正しいスロットへハード吸着**（`ApplyPlacement`）。`Snap To Grid` ボタンも同様。
- **階段 = 1 グリッドセル立方扱い**（`PieceHalfExtent` の Stairs: 高さ=gridSize）。選択枠・端吸着・隙間/浮き判定が 45 度ランプの見た目と一致。階段はセル中心 + `y=level*g+g/2` へ吸着。

### 回転ギズモ
- リング中心 30px 以内はデッドゾーン（`m_gizmoDrag.rotateEngaged`）で暴れ防止。抜けた瞬間に基準角を取り直す。
- 回転ステップ角 **40°**（`kRotateStepAngle`。最初の 1 回転は約 20° の掃引で発生）。

### Hierarchy に StageManager 行
- `EDITOR_SELECT stagemanager` でも選択可。Inspector に **Timer（制限時間 + ReStart / Save Settings）** と **Markers（PlayerSpawn/Goal の状態 + Select/Add）** のみ。

### Play 中の編集ワークフロー（Pause 経由に統一）
- `CanEditNow() = !m_playing || m_editorPaused`。Play 中（未 Pause）に編集操作（Palette / ギズモ掴み / 本体ドラッグ / Delete・Ctrl+D・Ctrl+V / Inspector のピース編集）をすると `GuardEditDuringPlay()` を通る:
  - 自動 Pause OFF: 案内モーダル（「Pause して編集する」ボタン + 「今後は自動 Pause」チェック）
  - 自動 Pause ON: その場で Pause + トースト
- Inspector はピース選択中、Play 未 Pause 時は値の閲覧のみ + 「Pause して編集」ボタン。Ctrl+C / Undo/Redo は非破壊なので Play 中でも可。
- 設定 `m_editorAutoPauseOnEdit`（`GameSceneDebugSettings.txt` の `EditorAutoPauseOnEdit` キーで永続化）。
- スクリプト経路（`EDITOR_ADD` 等）はガードを通らない（従来どおり）。

### TPS カメラの当たり判定（`88af5a7` で確定。`2266aee`/`09de7e3` は途中経過で NG だった）
`system/Camera/TPSCamera.{h,cpp}` + `GameScene::UpdateCameraDistanceAndCollision` + `BuildingManager::FindNearestPieceHitDistance(inflate, forCamera)`。
- **カメラ遮蔽は「壁」だけ**。床・階段は歩く面なので遮らない（`forCamera` で `type != Wall` は skip）。旧 `wallsOnly` / `RayHitsStairsBox` は撤去済み。球スイープ近似 inflate=10。
- **カメラ床Y = 足元（歩行面）+ 6**（`kCameraFloorAboveFeet`）。カメラは常に歩行面以上にいる → 奥へ下がる斜面は必ず視線より下で、ランプの裏面を映さない。「下る階段の上で振り返り」「ピッチアップで地面裏に回る」も同じ理屈で解決。
  - **位置 Y を直接クランプしてはいけない**（`CalculateCursorAimDirection` が `lookat - position` 依存で、建築プレビューの狙い層がずれ `DebugScript ASSERT_PREVIEW` が失敗する）。**距離を縮める形**で適用（`(pivot.y - cameraFloorY) / -pivotToCamera.y`。旧 `kGroundClearance` の一般化）。
- **最小カメラ距離 42**（`kMinCameraDistance`）= 衝突が何を返してもキャラにめり込まない。
- 衝突距離の補間: 寄る 520 / 離れる 300 u/s（スナップ廃止）。`m_pivotFollowY`（注視点の縦だけ指数減衰追従）: 上り 0.12s / 下り 0.14s、maxLag 60。横は Player に密着。ワープ時は `SnapToTarget()`。

---

## 2. 現在正常に動作している内容（自動検証 or コード確認済み）

- エディタ 6 パネル。F11 で SceneView 最大化。日本語表示 文字化けなし。
- ギズモ W/E/R/Q、スナップ Move/Line/Grid/Edge(壁/床/階段)/Floor、Undo/Redo、Duplicate/Copy/Paste/Delete。選択ピース赤枠。
- Palette 連打で既存を避けて周囲へ敷き詰め。1 辺 1 壁 / 1 セル 1 床。足場と同高さの床は 1 段上。足場より下へ置けない。
- 壁の 90 度回転で継ぎ目がズレない。Line スナップ中はドラッグでも壁が必ずスロットへ。
- 階段が 1 グリッドセルに収まる。壁と階段の隙間 0。連続配置で段差 0。
- 回転ギズモが中心付近で暴れない。回転ステップ 40°。
- Hierarchy StageManager 行 → Inspector に Timer / Markers。
- Play 中は Pause しないと編集不可（案内モーダル / 自動 Pause）。
- 根元判定: 編集ピースは足場 or rooted 建築に接続していないと置けない / 崩壊。Ctrl+Z 復元。F11 で `UNROOTED_PIECE`。
- Play 開始でプレイヤーが PlayerSpawn 位置に出る。Goal で クリア。Play 中 playerObject 選択で Inspector にパラメータ。Stop / Clear / GameOver で初期位置/初期視点へ戻る。
- Apply To Stage の差分ダイアログ。開いている間 保存対象を全て赤枠表示。
- 建築 30〜80 枚でも Play で FPS 40+（当方環境）。

---

## 3. 主な変更ファイル（直近セッション）

- `system/Camera/TPSCamera.{h,cpp}` — `UpdateDistanceLerp`（両側補間）/ `UpdatePivotFollow` + `m_pivotFollowY` / `SnapToTarget`。
- `scene/GameScene.{h,cpp}` — `UpdateCameraDistanceAndCollision`（壁のみ遮蔽 / カメラ床Y / 最小距離）/ `m_editorAutoPauseOnEdit` + `SaveDebugSettings`/`Load` に `EditorAutoPauseOnEdit`。
- `GameObject/Building/BuildingManager.{h,cpp}` — `FindNearestPieceHitDistance(inflate, forCamera)`（旧 `wallsOnly` 撤去）。
- `scene/StageEditorController.{h,cpp}` — `RotateSelected`（壁スロット置き直し）/ `ApplyPlacement`（壁/階段ハード吸着）/ `PieceHalfExtent`(Stairs) / 回転ギズモ dead-zone + 40° / `DrawStageManagerInspector` + Hierarchy 行 / `GuardEditDuringPlay` + `DrawPauseToEditModal` + トースト / スクリプトコマンド追加。
- `EditorScript.txt` — 回帰ブロック **29 個**（下記新規 6 + 既存）。

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（警告なし。旧 `LNK4075` も現状出ていない）。
- **`EditorScript.txt` 自走: `TOTAL 29 PASS / 0 FAIL`**。実行 = `TPS_ENABLE_EDITOR_SCRIPT=1` かつ **cwd = プロジェクトルート**、結果 `debug_output/stage_editor_selftest.txt`。
  - 直近セッションで追加した回帰ブロック: `WALL_ROTATE_SEAM` / `WALL_LINE_SNAP_SEAM` / `STAIRS_ONE_GRID` / `STAIRS_CONNECT_GAP` / `STAGE_MANAGER_PANEL` / `PAUSE_TO_EDIT_GUARD` / `CAMERA_STAIRS_NO_CLIP`。
  - 追加スクリプトコマンド: `EDITOR_CAM_TARGET`（第4引数=オービット距離）/ `EDITOR_SELECT stagemanager` / `EDITOR_SET_AUTO_PAUSE` / `EDITOR_TRY_EDIT` / `EDITOR_PLAYER_TELEPORT` / `EDITOR_CAMERA_YAW` / `EDITOR_CAMERA_PITCH` / `ASSERT_CAN_EDIT` / `ASSERT_GUARD_EDIT` / `ASSERT_PAUSE_MODAL` / `ASSERT_CAMERA_ABOVE_FEET` / `ASSERT_CAMERA_DIST_MIN`。
- **`DebugScript.txt` 回帰: `Line 214/214 Status Finished`**（`TPS_ENABLE_DEBUG_SCRIPT=1`）。
- スクショ目視: `debug_output/` の `camera_stairs_mid.png` / `camera_stairs_topclimb.png` / `camera_stairs_top.png`（階段の裏を映さずキャラが見える）/ `stairs_one_grid.png` / `wall_rotate_seam.png` / `stage_manager_panel.png` / `pause_to_edit_modal.png`。
- 注意:
  - EDITOR_SCREENSHOT がごく稀にクリア直後（青一色 4386B）を掴む。空なら再実行で撮り直せる。
  - 自走中に `GameSceneDebugSettings.txt` / `imgui.ini` がローカル書き換わることがある。コミット前に `git checkout -- GameSceneDebugSettings.txt imgui.ini` する。

---

## 5. 未解決の問題 / 依頼者確認待ち

1. **カメラ（`88af5a7`）が依頼者環境で「全然変わっていない」との報告**。当方では自走スクショ・数値で改善を確認済み（階段の裏を映さない / 距離≥42 / 足元より下へ行かない）。依頼者が `88af5a7` を含むビルドを動かしているか未確認（`git log --oneline -3` の提示を依頼済み）。次チャットでは**まず「どのコミットのビルドか」を切り分け**、その上で残課題を具体化（どの動作で・どの向きで・何が）。
   - 重点分析対象（依頼者指定）: ①2 段連続階段を登る時のカメラワーク、②登りきって上で振り返った時にカメラが階段の裏へ回り込まないか。
   - Fortnite / Unreal SpringArm の一般解（遮蔽は壁のみ・カメラは歩行面より下へ行かない・アンカーの縦を重め平滑化・衝突距離を補間）に沿った実装済み。まだ不足なら「自前トレース + 位置を VInterpTo で補間」への全面書き換えが次の手。
2. **StageLayout への marker 種別 / 編集可能フラグの永続化が未実装**。`StageLayout.txt` は 8 フィールド固定行で `m_pieceMarkers`（PlayerSpawn/Goal）も `isEditable` も保存されない。エディタセッション内で置いて Play する分は動くが、再起動 / Apply→リロードで消える。→ 行フォーマット拡張（markerKind / isEditable 列）+ `LoadStageLayout` / `WriteStageLayoutPlacements` + controller で load 後に `m_pieceMarkers` 復元。
3. **通常プレイ（Title 経由）でスポーン/ゴールをマーカーから読む経路が無い**（`SetEditorPlayOverrides` はエディタ Play 専用）。
4. `StageLayout.txt` に既に保存されている散らばり壁（id118〜129, x≈404/501）は、選択して回転 or `Snap To Grid` でスロットへ戻る。依頼者が新ビルドで組み直し → Apply が確実。
5. 通常プレイの根元判定は当面 `GroundPlaneAndFixed` 据え置き（DebugScript 資産が無限地面前提）。
6. 編集可能ピースは Hierarchy 一覧・通常 Undo スナップショット（`s.pieces`）非対象（`s.editablePieces` 経由のみ）。
7. スプリッター比率の起動間保存 / Hierarchy 検索 / Inspector の Name/Collision/Layer は未実装（仕様書スコープ外）。
8. 旧 `scene/StageEditerScene.{h,cpp}` 残置（`GameScene::StopStageEditerRuntime()` が参照）。
9. `GameSceneDebugSettings.txt` はコミット上 `TimeLimit 15` / `BuildGridVisible 1`。依頼者ローカルで別値になっていることがある（`git checkout` で戻る）。

---

## 6. 次に行う作業

1. **カメラ（§5-1）の切り分けと再調整**。依頼者から「どのコミットか」＋残課題の具体（動作 / 向き / 症状）を受けて対応。必要なら自前トレース + 補間への書き換え。
2. **StageLayout への marker / editable ピース永続化（§5-2）**。これが入って初めて「エディタで組む→保存→実プレイ」が成立。
3. 実プレイ（Title 経由）でのマーカー反映（§5-3）。
4. 各実装後に `EditorScript.txt` へ回帰ブロックを追記し `TPS_ENABLE_EDITOR_SCRIPT=1` で自走 → **29+ PASS 維持**。`DebugScript.txt` `214/214` 維持。
5. 実装ごとにコミット（コミット文は依頼者へ提示してから）。報告には毎回「実機確認」欄（最小手順・1 回にまとめる）を付ける。

---

## 7. Definition of Done（現時点）

- Debug / Develop / Release の x64 ビルド成功。
- `EditorScript.txt` 自走 `TOTAL: 29 PASS / 0 FAIL`、`DebugScript.txt` `Line 214/214 Finished`。
- 検証用一時ファイルが残っていない。`imgui.ini` / `GameSceneDebugSettings.txt` が git clean。作業ツリー clean。
- 通常起動でエディタ 6 パネル表示、F11 で SceneView 最大化。
- Play: WASD/Jump 移動、HUD、壁編集モードでカーソル、マウスで編集セル選択・適用。Stop / Clear / GameOver で初期位置/初期視点へ戻る。
- ピースの選択・移動・回転・拡縮・追加・削除・複製・Undo/Redo・各種スナップが動く。壁の 90 度回転で継ぎ目がズレない。階段が 1 グリッドに収まり隙間 0・段差 0。
- Play 中は Pause しないと編集不可（案内モーダル / 自動 Pause）。
- 未接地の編集ピースは配置拒否 / 崩壊（Ctrl+Z 復元）。F11 で `UNROOTED_PIECE`。
- Play 開始でプレイヤーが PlayerSpawn へ。Goal でクリア。Play 中 playerObject 選択で Inspector にパラメータ。
- Apply To Stage の差分ダイアログが動き、開いている間 保存対象を全て赤枠表示。
- 建築 30〜80 枚でも Play で FPS が大きく落ちない（当方環境 40+）。
- 未確認項目（§5、特にカメラ）は未確認として明記されている。
