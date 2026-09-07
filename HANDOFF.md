# HANDOFF

更新日: 2026-09-07

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。
- 修正速度より品質優先。未確認の操作感・入力挙動を「正常」と断定しない。
- 参考: [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md)（今回実装の仕様・自動検証コマンド一覧の原典）、
  [docs/Unity_WER_gizmo分析.md](docs/Unity_WER_gizmo分析.md)、[docs/手動確認チェックリスト.md](docs/手動確認チェックリスト.md)
- **未コミットの変更あり**（下記「主な変更ファイル」参照）。コミットは依頼者の指示があるまで行わない。

## 現在地（概要）

StageEditer = `GameScene` のサブモード。実行中 Scene は常に本物の `GameScene`。
`StageEditorController` が SceneView（編集用オービットカメラ）/ GameView（実ゲームカメラ・実プレイ）を
別 RenderTarget へ描き、ImGui パネルで同時表示。両ビューは同一 `BuildingManager` を共有。
起動時に `game.cpp` が `StageSelection::EnterStageEditorEditor(Tutorial)` を立てて `GameScene` へ遷移。
対象ピースは StageLayout ピース（Plain Wall/Floor/Stairs、`isEditable=false`）のみ。

`STAGE_EDITER_SPEC.md` の要件は `docs/StageEditer_完成仕様書.md` に沿って一括実装済み。
残スコープ外（意図的）: 回転15度スナップ・汎用 Object（Enemy等）の Scene JSON・Hierarchy検索・
Inspector の Name/Collision/Layer・レイアウト永続化（仕様書 §2 / §3-C 参照）。

---

## 0. 2026-09-07 の修正

- **F11 最大化で Debug Error（abort）→ 修正済み**: SceneView を最大化すると `ComputeLayout` が
  Hierarchy/Console/Palette 列を幅 0 に畳むが、`DrawSplitters()` は毎フレーム走り続け、
  `##splitHierConsole` が `ImGui::InvisibleButton(size=(0, t))` を呼んで `IM_ASSERT`（zero-size 禁止、
  `imgui_widgets.cpp:779`）→ `assert()` → `abort()` していた。
  対策: `DrawSplitters()` 冒頭で `m_maxPanel != None` なら早期 return ＋ splitter ラムダに
  `bw<=0 || bh<=0` ガード追加（[StageEditorController.cpp:1639](scene/StageEditorController.cpp:1639)）。
  Debug/Develop/Release ビルド成功、`EditorScript.txt` 自走検証 7 PASS / 0 FAIL（F3 に最大化経路を含む）。
- **ツールバーのボタン表記を改善（実装済み）**: `DrawToolbar()` を 2 段化。
  1 段目＝scene / run(Play緑・Stop赤・Pause・Step・Revert) / edit(Undo・Redo) / view(Maximize) /
  stage(Apply緑・Reset赤)、2 段目＝gizmo / snap / display。グループ見出し（`|` の代わりの
  小ラベル）＋色分け（緑=前進/確定・赤=停止/破棄・青=選択中）＋全項目に `SetItemTooltip` の
  1 行説明＋数値入力に `px` 単位。`kToolbarHeight` 52→84、ツールバー window に
  `HorizontalScrollbar` 追加。記号（▶■等）はフォント未確認のため不使用（安全版）。
  ロジック未変更、3 構成ビルド成功、自走検証 7 PASS。
- **Play 中にプレイヤーが動かない → 修正済み**: GameView にフォーカスすると `NavEnableKeyboard` で
  `io.WantCaptureKeyboard` が常時 true になり `m_suppressGameInput` が立ちっぱなしだった。
  `StageEditorController::Update` の判定を `io.WantCaptureKeyboard` → `io.WantTextInput`
  （スナップ値の直接入力中のみ抑止）に変更（[StageEditorController.cpp:183](scene/StageEditorController.cpp:183)）。
  ※ WASD 実移動はスクリプトで叩けないため依頼者の実機確認待ち。
- **ツールチップの文字化け → 修正済み + 日本語化**: MSVC が narrow リテラルを実行文字セット(CP932)へ
  変換するため ImGui(UTF-8)で化けていた。`U8(u8"...")` ヘルパ（[StageEditorController.cpp:35](scene/StageEditorController.cpp:35)）
  経由で UTF-8 を保証し、全ボタン/チェックボックスのツールチップを日本語化。
  meiryo + `GetGlyphRangesJapanese()` で全字レンダリング確認済み（一時プローブ窓でスクショ検証、検証後削除）。
  日本語を ImGui へ渡す時は必ず `U8(u8"...")` を使うこと（`system/ImGuiSystem.cpp` のフォントは日本語対応済み）。
- **選択オブジェクトの赤いワイヤーフレーム → 実装済み**: 既存 `DrawSelectionOutline`（黄・幅3）を
  赤（0.95,0.15,0.15）・幅4・マージン8 に変更（[StageEditorController.cpp:337](scene/StageEditorController.cpp:337)）。
  `RenderWorldInto` の m_sceneTarget 経路で選択中は常時描画。Play 中も SceneView に出る。
- **Play 中に本編 HUD が出ない → 修正済み**: `GameScene::OnDraw` のエディタ分岐が `DrawGameUI()` を
  呼ばず return していた。エディタ Play 中は `DrawGameUI()` を呼ぶよう変更。HUD の描画基準を
  `GetGameUiViewport()`（新）に集約し、`StageEditorController::DrawGameViewPanel` が毎フレーム
  `SetGameUiViewport(GameView 画像の矩形)` を設定 → タイマー / 照準カーソル / 操作案内 /
  Clear・GameOver 表示が GameView パネル上に重なって出る（フルスクリーン基準のままだと通常プレイ）。
  対象関数: `DrawGameUI` / `DrawTimerUI` / `DrawBuildCursor` / `DrawEditPrompt` / `DrawDestroyPrompt`。
- **Play 中 15 秒でエディタごと GameOverScene へ抜ける → 修正済み**: `EnterGameState` で
  `m_isStageEditorEditor` の間は `RequestSceneChangeWithLoading` を発行せず、その場に
  Clear/GameOver オーバーレイを出すだけにした。Enter/Space で `RestartStage`、Stop で編集へ。
- **Play 中の壁編集モードでマウスカーソルが出ない → 修正済み**: `UpdateCursorCaptureState` の
  エディタ分岐に `&& !m_isWallEditMode` を追加（通常プレイと同じ。編集セル選択にマウスを使うため）。
  confine（ウィンドウ内固定）は維持。
- **Play 中に編集セルが選択できない → 修正済み**: `TryGetEditCellFromAim` / `CenterMouseCursorOnWall`
  が実画面サイズ + `CameraManager` の射影行列でマウスを逆投影していたが、エディタの GameView は
  サブ矩形かつ別アスペクト射影のため当たっていなかった。`GetPickViewport()`（新）で
  「GameView パネルの原点/サイズ + そのパネルの view/projection」を返すようにし、マウス座標から
  パネル原点を引いてから逆投影する。パネルのカメラ行列は `DrawGameViewPanel` が
  `SetGameViewPickCamera(view, projection)` で毎フレーム渡す。通常プレイ時は従来どおり
  実画面 + `CameraManager` 行列にフォールバック（挙動不変、`DebugScript` 214/214 で回帰確認）。
- ~~Play テスト中 15 秒で GameOver になり編集できない → タイマー凍結~~ **依頼により撤回**。
  `UpdateStageTimer` の editor 用凍結ブロックは削除。タイマーは通常どおり減る。切れても
  `EnterGameState` ガードでエディタからは抜けず、GameOver オーバーレイ → Enter でリトライ。
- **確認ダイアログの日本語化 → 実装済み**: `Reset` ダイアログ（`ステージ配置をリセット###ResetStageLayout`）と
  `Apply To Stage` ダイアログ（`ステージ本体へ反映###ApplyToStageConfirm`）の説明文・ラベルを日本語化。
  文中の操作名（`move / rotate / scale / add / delete`）と Before/After/値表示・ボタン（Reset/Cancel/
  Apply To Stage 等）は英語のまま（ツールバー表記と統一）。日本語は `U8(u8"...")` 経由。
  ポップアップ ID は `###` 固定で不変。probe 窓でレンダリング確認済み。
- **Reset ボタンで Play 中の壁編集（穴）が戻らない → 修正済み**（動画1）: `EditorSnapshot`/baseline が
  `isEditable=false` のステージ形状ピースだけを扱い、プレイヤーが F で編集する設計編集壁
  （`CreateDesignedEditableWalls`、`isEditable=true`）の `wallCells`/`floorCells` を無視していた。
  対策: `GameScene::CaptureEditablePieces` / `RestoreEditablePiecesTo`（新）で編集壁のセル状態も
  スナップ・復元。`m_baselineEditablePieces`（突入時の無編集状態）を Reset の復元先に追加。
  Reset は編集壁の穴を塞ぎ、Play 中に建てた壁も消す。
- **Clear/GameOver のリトライで壁編集が戻らない → 修正済み**（動画2）: `UpdateGameStateSystem` の
  Clear/GameOver 確定時に `m_editor->RestartEditableToPlayStart()`（= `RestoreEditablePiecesTo(playStart)`）
  を呼んでから `RestartStage()`。authored 形状ピースには触れない。
- **Stop（編集へ戻る）は壁編集を保持**（依頼どおり）。破棄は Reset ボタン時のみ。
- **Stop / Clear・GameOver リトライ後、カメラがプレイ終了時の向きのまま → 修正済み**（動画）:
  `ResetPlayerPosition` が位置だけ戻して向きを戻していなかった。プレイヤー回転を
  `kPlayerInitialRotationDegrees` へ、`m_tpsCamera` の yaw/pitch を生成直後に控えた
  `m_initialTpsCameraYaw/Pitch` へ戻す処理を追加。`RestartStage`（Play/Stop/リトライ全経路）で効く。
  スクショで Stop 後に初期視点へ戻ることを確認。

## 2026-09-07（続き）

- **`StageLayout.txt` を足場だけの新ステージへ差し替え**（依頼）: Plain Floor 9×13＝117 枚、
  全て `position.y = 0`（グリッド下面 = `kBuildingGroundY` = 0。この方式で確定）。範囲 X45-765 / Z45-1125。
  旧レイアウト（73 ピース）はスクラッチにバックアップ。
- **仕様確認用の編集壁4枚を撤去**（依頼）: `GameScene.cpp` 先頭 `constexpr bool kSpawnDesignedEditableWalls = false;`
  を追加し `CreateDesignedEditableWalls()` の呼び出しを `if constexpr` で無効化。
  Tutorial の編集チュートリアルに戻す時は true にする。関数本体は残置。
  `EDITOR_DEBUG_CUT_WALL` は編集壁が無ければテスト用に 1 枚 spawn するよう変更。
  `ASSERT_EDITABLE_WALLS_SOLID` は編集壁 0 枚でも PASS（vacuously true）に変更。
  `EDIT_WALL_RESET` 自走テストは「Play で建てた編集壁 → Stop で保持 → Reset で消える」を検証する形に。
  `DebugScript.txt` 後半の scale90 セクション（4枚の壁を開通させる導線）は壁が無くなったため
  スクショが空の通路になるだけ（`Line 214/214 Finished` は維持、テスト失敗ではない）。
- **F11 最大化中に Palette / Hierarchy / Inspector を残すよう変更**（依頼）: `ComputeLayout` の
  最大化分岐を「左に大きな SceneView(または GameView)＋右に Palette/Hierarchy/Inspector」に。
  GameView / Console / Debug Info は非表示。各 `DrawXxxPanel` 冒頭に `w<1||h<1` で描画スキップの
  ガードを追加（隠すパネルの auto-fit 誤描画防止）。
  **右3パネルの幅はスプリッターでドラッグ変更可**（`m_maxFracScene/Palette/Hierarchy/Inspector`、
  `DrawSplitters` の最大化分岐）。自走 8 PASS、スクショ確認済み。
- 検証: `EditorScript.txt` に `EDIT_WALL_RESET` ブロック追加（Play→穴→Stop で保持→Reset で解消）、
  補助コマンド `EDITOR_DEBUG_CUT_WALL` と `ASSERT_EDITABLE_WALLS_SOLID` / `ASSERT_EDITABLE_WALL_HOLE`。
  自走 8 PASS / 0 FAIL、`DebugScript` 214/214、3 構成ビルド成功。
- ※ HUD 位置/操作感・実際の建築編集（マウスでセル選択→パターン適用）・Clear/Over リトライ後の
  見た目は依頼者の実機確認待ち（スクリプトで WASD/マウスクリック/F・Goal 到達を再現できないため）。

## 1. 今回実装した内容（2026-09-04）

`docs/StageEditer_完成仕様書.md` の F13/F4/F3/F8/F9/F10/F11 を一括実装 + 実機で見つかった配置バグを修正。

- **F13 自動検証ハーネス**: `EditorScript.txt`（ルート）+ 環境変数 `TPS_ENABLE_EDITOR_SCRIPT=1` で
  起動するとエディタを自動操作し、`debug_output/stage_editor_selftest.txt` に `PASS/FAIL` を出力。
  `TPS_ENABLE_DEBUG_SCRIPT` と同じ安全設計（環境変数が無ければ通常起動に無影響）。
  `GameScene::ExecuteDebugScriptLine` に `EDITOR_*`（操作）/`ASSERT_*`（検証）を追加し
  `StageEditorController::ExecuteScriptCommand` へ委譲。`SELFTEST_BEGIN/END` で区間管理。
  デバッグ補助 `EDITOR_DUMP <name>` あり。
- **F4 Undo/Redo**: `EditorSnapshot` スタック（上限64）。`PushUndo()` を各編集操作（ドラッグは開始時のみ）
  に配置。`Ctrl+Z`/`Ctrl+Y` + ツールバーボタン。
- **F3 Pause/Step/F11最大化/Revert**: Play中に `Pause`（ゲーム更新停止・SceneView編集は継続）、
  `Step`（1フレーム送り）、`F11`（SceneView全画面化）、`Revert`（Play開始時点へ復元）。
- **F8 床吸着修正**: `BuildingManager::TryGetFloorTopBelow` 追加（自己ピース除外・底面より上の面を
  拾わない・一番近い下の面へ吸着）。床が無ければ Console に Warning。
- **F9 Edge Snap**: `TryEdgeSnap`（Wall/Floor 同士、X/Z 軸で近い面へ吸着）。ツールバーにトグル+距離。
- **F10 カメラ可視化**: SceneView に GameView カメラの視錐台ワイヤー + 位置箱 + 向き線を表示。
- **F11 ステージチェック**: `RunStageCheck()`（`FLOATING_PIECE`/`WALL_OVERLAP`/`PIECE_BURIED`/
  `OUT_OF_STAGE`/`NO_PLAYER_SPAWN`/`NO_GOAL`）。Console を Level 色分け + issue クリックで選択+Focus +
  `Fix` ボタン。Palette に PlayerSpawn/Goal マーカー追加（実体は小さい Floor ピース、`m_pieceMarkers` で管理）。
- **Palette 追加ピースのグリッド整合バグ修正**（依頼者が録画で発見）: `PaletteAdd` が壁もセル中心へ
  置いていたため、壁が床の縁と半グリッドずれ、「壁と床のサイズが違う」ように見えていた。
  壁は `WorldPositionToGridCoord`→`GridCoordToWallWorldPosition` でグリッド線上スロットへ、
  床は上面を最寄りグリッドYへ、階段は段中心高さへ（ゲーム本体の計算と同じ）。
  サイズ自体は元から一致（壁 `90×90×1`・床 `90×2×90`、`GameSceneDebugSettings.txt` 準拠）。
  回帰: `ASSERT_PIECE_GRID_ALIGNED`。

---

## 2. 現在正常に動作している内容

v1（ギズモ/スナップ/追加削除/Object単位Apply/Dirty管理）+ 今回実装分がすべて自動検証で PASS。

- 通常起動で 6 パネル（SceneView/GameView/Palette/Hierarchy/Console/Inspector）同時表示。
- SceneView カメラ: 指数ズーム、Alt+LMBオービット、Alt+WASD移動、RMBズーム、MMBパン。
- ギズモ: W(移動:軸/プレーン/スクリーン)/E(回転:Yリング90°・その場で回る)/R(拡縮:軸/均一)/Q(Hand/Pan)。
  スクリーン一定サイズ・ホバーハイライト・ESC中断。
- スナップ: Move Snap / Line Snap / Grid Snap / **Edge Snap（新）** / **Floor Snap（吸着先修正済み）**。
  壁は正しいグリッドスロットへ乗る。Palette追加も壁は線上・床はセル中心で正しく揃う。
- **Undo/Redo（新）**: Ctrl+Z/Y、ツールバーボタン。移動/回転/拡縮/追加/削除/複製/Paste/Inspector編集を捕捉。
- Reset ボタン: シーン開始時点へ全復元（未Apply破棄）。
- **Play中 Pause/Step/F11最大化/Revert（新）**。
- **SceneViewにカメラ視錐台表示（新、`Cam Gizmo` トグル）**。
- **Console: Level色分け + Run Stage Check + issue選択/Focus/Fix（新）**。Palette に PlayerSpawn/Goal。
- Apply To Stage（Object単位差分・Before/After/Delta/Source/Reason・チェック反映・Cancel不変）は正常。
- Debug/Develop/Release で FPS 60 維持。

---

## 3. 主な変更ファイル

**未コミット**（`git status`。§0 の一連の修正＋前セッションからの持ち越し。コミットは依頼者指示待ち）:
- `scene/GameScene.{h,cpp}` — HUD viewport / GameOver ガード / カーソル / 編集セル投影 / 編集壁の
  スナップ復元（`CaptureEditablePieces` / `RestoreEditablePiecesTo` / `SpawnEditablePiece`）/
  カメラ・プレイヤー向きリセット / 前持ち越しの `ASSERT_PIECE_GRID_ALIGNED` ディスパッチ
- `scene/StageEditorController.{h,cpp}` — F11 splitter ガード / ツールバー 2 段化 + `U8()` 日本語ツールチップ /
  入力抑止 `WantTextInput` / 赤い選択枠 / `SetGameUiViewport` / `SetGameViewPickCamera` /
  ダイアログ日本語化 / `EditorSnapshot.editablePieces` + baseline / `RestartEditableToPlayStart` /
  検証コマンド `EDITOR_DEBUG_CUT_WALL` `ASSERT_EDITABLE_WALLS_SOLID` `ASSERT_EDITABLE_WALL_HOLE` /
  前持ち越しの Palette グリッド整合
- `EditorScript.txt` — `EDIT_WALL_RESET` ブロック追加、前持ち越しのグリッド整合ブロック

**コミット済み**（`54e5d9e StageEditerHierarchyの機能を追加`）: StageEditer v1 一式。

---

## 4. 実施済みのビルド・テスト・検証（2026-09-07）

- **Debug / Develop / Release x64 ビルド成功**（既知 `LNK4075` warning のみ）。
- **`EditorScript.txt` 自走検証**: `TOTAL 8 PASS / 0 FAIL`（F13/F4/F8/F9/F3/F10/F11 + `EDIT_WALL_RESET`）。
- **`DebugScript.txt` 回帰**: `Line 214/214 Status Finished`。
- スクショ確認: 2 段ツールバー・日本語ツールチップ（豆腐なし）・確認ダイアログ日本語・
  赤い選択枠・Play 中 HUD が GameView に重なる・Stop でカメラが初期視点へ戻る・
  Reset で編集壁の穴が塞がる。

---

## 5. 未解決の問題（実機で触っての確認 or 未着手）

- **依頼者の実機確認待ち**（スクリプトで再現不可なもの）:
  - Play 中の実際の建築編集（マウスでセル選択 → パターン適用）が意図どおり動くか
  - Clear/GameOver の見た目・リトライ後の状態、HUD の位置と大きさ（GameView が小さい時）
  - 操作感全般（ギズモの掴みやすさ、F9 端吸着の感度、F10 錐台の視認性、F11 しきい値）
- **未チェックのまま Apply**（Modified/Deleted）: シーン=編集後 / ファイル=元 → 再ロードで戻る（v1仕様）。
- スプリッター比率・レイアウトの起動間永続化は未実装（毎回既定配置）。
- Hierarchy 検索・表示トグル、Inspector の Name/Collision/Layer は未実装（意図的スコープ外）。
- 旧 `scene/StageEditerScene.{h,cpp}` はファイル残置（`GameScene::StopStageEditerRuntime()` がまだ参照）。

---

## 6. 次に行う作業

推奨順:

1. **§0 の一連の修正を実機で確認**（§5 の実機確認待ち項目）→ 指摘があれば調整。
2. **未コミットの変更（§3）をコミットするか依頼者に確認**。1 コミットにまとめるか、
   機能ごと（ツールバー / HUD / 編集壁リセット / 日本語化 / …）に分けるか。
3. 後回し（優先度低、ステージ制作の進行を見て判断）:
   - スプリッター/レイアウト永続化、Hierarchy 検索、Inspector 拡張（Name/Collision/Layer）
   - カメラ視錐台の見やすさ改善（F10）、F11 しきい値のチューニング
   - 旧 `StageEditerScene` 経路の撤去判断
4. **ステージ制作フェーズへ移行**（`STAGE_DESIGN_POLICY_SHARED.md` のスケジュール上 09/05〜09/09、
   本日 09/07）。F8/F9/F11 と今回の Play テスト改善がステージ作りに直接役立つ。

---

## 7. Definition of Done（現時点）

- Debug / Develop / Release の x64 ビルドが成功する。
- `DebugScript.txt` が完走する（`Line 214/214` `Status Finished`）。
- `EditorScript.txt` が完走し `stage_editor_selftest.txt` が `TOTAL: 8 PASS / 0 FAIL`。
- 検証用一時ファイルが残っていない。`StageLayout.txt` / `DebugScript.txt` / `imgui.ini` が git clean。
- 通常起動で StageEditer 6 パネルが表示され、Edit 中はマウスカーソルが表示される。
- Play 中: WASD/Jump で動ける・HUD（タイマー/照準/操作案内）が GameView に出る・
  壁編集モードでカーソルが出る。Stop / Clear / GameOver 後はカメラが初期視点へ戻る。
- Reset ボタン: 確認ダイアログが日本語表示・押すと Play 中の壁の穴も塞がる。
- 各種ツールチップが日本語で文字化けせず出る。
- ピースを選択・移動・回転・拡縮・追加・削除・複製・Undo/Redo できる。
- Move/Line/Grid/Edge/Floor Snap が利用でき、壁は正しいグリッドスロット（線上）・
  床/階段はセル中心/段中心へ乗る（Palette追加時点から）。
- Play中に Pause/Step/F11最大化/Revert が使える。SceneView にカメラ視錐台が出る。
- Stage Check で浮き/重なり/場外/Spawn・Goal欠落を検出し、Console から選択+Focus+Fixできる。
- Apply To Stage の確認ダイアログ（Before/After/Delta/Source/Reason・チェック反映・Cancel不変）が動く。
- 未確認項目（§5）は未確認として明記され、正常と断定されていない。
