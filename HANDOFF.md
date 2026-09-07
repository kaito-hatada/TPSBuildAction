# HANDOFF

更新日: 2026-09-07

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。修正速度より品質優先。
- 参考: [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md)、[docs/手動確認チェックリスト.md](docs/手動確認チェックリスト.md)
- **作業ツリーは clean（未コミットなし）。** 直近2コミットが今セッション分。

## 現在地

StageEditer = `GameScene` のサブモード。`StageEditorController` が SceneView（編集オービットカメラ）と
GameView（実ゲームカメラ・実プレイ）を別 RenderTarget へ描き、ImGui パネルで同時表示。両ビュー同一 `BuildingManager`。
起動時に `game.cpp` が `StageSelection::EnterStageEditorEditor(Tutorial)` を立てて `GameScene` へ遷移。
`StageLayout.txt` = 足場だけの新ステージ制作用（Plain Floor 117 枚、`position.y=0`）に差し替え済み。

---

## 1. 今回実装した内容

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
- Apply To Stage（Object 単位差分・チェック反映・Cancel 不変）。
- 日本語ツールチップ・ダイアログが文字化けせず表示。
- Debug/Develop/Release で FPS 60。

---

## 3. 主な変更ファイル（`54e5d9e` 以降）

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
- **`EditorScript.txt` 自走検証**: `TOTAL 8 PASS / 0 FAIL`（F13/F4/F8/F9/F3/F10/F11 + `EDIT_WALL_RESET`）。
  → `debug_output/stage_editor_selftest.txt`。実行は `TPS_ENABLE_EDITOR_SCRIPT=1` かつ **cwd = プロジェクトルート**。
- **`DebugScript.txt` 回帰**: `Line 214/214 Status Finished`（`TPS_ENABLE_DEBUG_SCRIPT=1`）。
- スクショ確認: 2 段ツールバー / 日本語表示（豆腐なし）/ 赤い選択枠 / Play 中 HUD /
  Stop でカメラ初期視点復帰 / Reset で穴が塞がる / F11 最大化で 3 パネル表示。
- 動画で依頼者が実機確認済み: Play 中の建築編集操作、日本語ツールチップ、カメラ復帰。

---

## 5. 未解決の問題

### 依頼者からの新規要望（次チャットで着手）
1. **PlayerSpawn / Goal マーカーがゲームに反映されない**（動画で確認）。
   マーカーは `StageEditorController::m_pieceMarkers`（pieceId → `MarkerKind`）で管理する小さな床ピース
   （45×12×45、`PaletteAddMarker`）。**現状は F11 ステージチェックの有無判定にしか使われていない。**
   `GameScene` はスポーンを `kPlayerInitialPosition (225,0,225)`、ゴールを `m_goalPosition (585,0,1035)` で
   ハードコード。→ エディタ Play 開始時にマーカーの world XZ（+ 床上面 Y）を GameScene へ渡し、
   スポーン位置とゴール位置を上書きする経路が必要。マーカー種別は現在 StageLayout に永続化されない点も要検討。
2. **Play 中に playerObject を選択可能にする**。現状 `PickPieceAt` は `BuildingPieceComponent` しか拾わない。
   → SceneView クリックでプレイヤー AABB を判定 → `m_playerSelected` 状態 → `DrawInspectorPanel` に
   プレイヤーパラメータを表示。移植元は `GameScene::DrawPlayerInformationWindow`
   （Movement: Move/Sprint Speed・Yaw Follow / Camera: Distance/Height/Yaw / Jump/Gravity /
   Collision Radius/Height / PRS + Save/Load/Reset PRS）。※ この window はエディタモードでは未登録
   （[GameScene.cpp:264](scene/GameScene.cpp) `if (!m_isStageEditorEditor)`）。GameScene に setter/accessor が要る
   （`ApplyPlayerDebugParameters` は既存）。
3. **Palette に「建築・編集できる壁と床」を追加**。現状 `PaletteAdd` は `isEditable=false` 固定
   （[StageEditorController.cpp:801 付近](scene/StageEditorController.cpp)）。
   → `isEditable=true` の Wall / Floor を置くボタンを Palette に追加（3×3 分割で描画され、Play 中に F 編集できる）。
   グリッド整合は既存 `PaletteAdd` と同じ処理を流用。

### その他（優先度低・意図的スコープ外）
- マーカー種別・レイアウト永続化・スプリッター比率の起動間保存は未実装。
- Hierarchy 検索、Inspector の Name/Collision/Layer は未実装（仕様書スコープ外）。
- 旧 `scene/StageEditerScene.{h,cpp}` 残置（`GameScene::StopStageEditerRuntime()` が参照）。
- `DebugScript.txt` 後半 scale90 セクションは編集壁撤去でスクショが空通路になる（テスト失敗ではない、`214/214` 維持）。

---

## 6. 次に行う作業

次チャットで上記 §5 の新規要望を実装する。推奨順:

1. **① PlayerSpawn / Goal をゲームに反映**（一番効くバグ。これが無いと新ステージのテストが成立しない）。
   - `StageEditorController` にマーカー world 座標を返す accessor を追加。
   - `RequestPlay` / `EnterEditorPlay` でスポーン・ゴールを上書き（GameScene に setter）。
   - PlayerSpawn が無ければ従来の `kPlayerInitialPosition`、Goal が無ければ従来の `m_goalPosition` にフォールバック。
2. **③ 編集可能な Wall / Floor を Palette に追加**（②より小さい。ステージ制作に必要）。
3. **② playerObject を選択 → Inspector にプレイヤーパラメータ**（一番大きい。UI 移植量が多い）。
4. 各実装後に `EditorScript.txt` へ回帰ブロックを追記し `TPS_ENABLE_EDITOR_SCRIPT=1` で自走 → 8+ PASS 維持。
5. 実装ごとにコミット（コミット文は依頼者へ提示してから）。

---

## 7. Definition of Done（現時点）

- Debug / Develop / Release の x64 ビルド成功。
- `EditorScript.txt` 自走が `TOTAL: 8 PASS / 0 FAIL`、`DebugScript.txt` が `Line 214/214 Finished`。
- 検証用一時ファイルが残っていない。`imgui.ini` が git clean。
- 通常起動でエディタ 6 パネル表示、F11 最大化で SceneView + Palette/Hierarchy/Inspector 表示。
- Play 中: WASD/Jump 移動、HUD 表示、壁編集モードでカーソル表示、マウスで編集セル選択・適用。
- Stop / Clear / GameOver 後にプレイヤー・カメラが初期位置/初期視点へ戻る。
- Reset ボタンで Play 中の壁編集も戻る。ツールチップ・ダイアログが日本語で文字化けなし。
- ピースの選択・移動・回転・拡縮・追加・削除・複製・Undo/Redo・各種スナップが動く。
- Stage Check で浮き/重なり/場外/Spawn・Goal 欠落を検出し Console から選択+Focus+Fix。
- Apply To Stage の差分ダイアログ（チェック反映・Cancel 不変）が動く。
- 未確認項目（§5）は未確認として明記されている。

### 新規要望の完了条件（次チャット）
- ① Play 開始でプレイヤーが PlayerSpawn マーカー位置に出る。Goal マーカーに乗るとクリアになる。
- ② Play 中に SceneView で playerObject をクリック → Inspector にプレイヤーパラメータが出て編集できる。
- ③ Palette の新ボタンで編集可能な Wall / Floor を置ける。置いたピースは Play 中に F で編集できる。
