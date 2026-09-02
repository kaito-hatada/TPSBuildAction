# HANDOFF

更新日: 2026-09-03

## 最新作業: StageEditer を SceneView / GameView 同時表示 + 実プレイ方式へ刷新

依頼: 「Unity の SceneView / GameView のように、同じ実行中シーンを 2 つの窓で同時に見て、
SceneView でオブジェクトを動かしながら GameView で実際にプレイ確認する」。
資料: `STAGE_EDITER_SPEC.md` / `STAGE_EDITER_IMPLEMENTATION_STATUS.md`、Unity 操作動画。
方針転換: STATUS 資料の「二重起動しないでプレビューに留める」をやめ、実シーンをエディタ内で走らせる。
承認済みプラン: `C:\Users\kaito\.claude\plans\idempotent-jingling-gosling.md`

### 実装した内容(v1)

- **起動フロー**: `game.cpp` は起動時に `StageSelection::EnterStageEditorEditor(Tutorial)` を立て、
  遷移先を `GameScene` にする(旧 `StageEditerScene` は起動経路から外した。ファイルは残置)。
  `TPS_ENABLE_DEBUG_SCRIPT=1` の時だけエディタを挟まず素直に GameScene を起動する
  (DebugScript 回帰をそのまま流すため)。
- **エディタは GameScene のサブモード**: `GameScene` は `m_isStageEditorEditor` を見て
  `StageEditorController`(新規 `scene/StageEditorController.{h,cpp}`)を生成。
  - `SceneBase::SetGameObjectDrawEnabled(false)` を追加し、エディタ時は SceneBase の一括描画を止める。
  - `OnDraw` は `m_editor->Draw()` に委譲。SceneView(編集用オービットカメラ)と
    GameView(実ゲームカメラ)へ world を各 1 回、別 RenderTarget に描いて `ImGui::Image` で表示。
  - `OnUpdate` は Play 中でない間 `SetGameObjectUpdateEnabled(false)` で GameObject を凍結
    (重力・タイマー・AI 停止)。Play 中は通常経路。`m_editor->Update()` は常に回す。
  - 大量の GameScene DebugUI ウィンドウはエディタ時は登録しない。ライブ建築グリッドも隠す。
- **StageEditorController の機能**:
  - Toolbar: Scene コンボ(Tutorial/FreeBuild、切替は GameScene リロード)、Play / Stop、Apply To Stage、Grid Snap。
  - Hierarchy: StageLayout ピース(`!isEditable`)一覧、行クリックで選択。
  - Inspector: 選択ピースの Position 数値編集(DragFloat3)+ Snap To Grid。
  - SceneView: LMB 選択 / LMB ドラッグで地面平面移動(グリッドスナップ)、RMB オービット、MMB パン、ホイールズーム。選択ピースは黄枠。
  - GameView: パネル focus 中のみ TPSCamera マウスルック + プレイヤー入力有効
    (`GameSettings::SetInputSuppressed` を新設、ImGui 入力欄編集中も抑制)。
  - Console: ログ表示。
  - Apply To Stage: 確認モーダル(Moved pieces / Before / After / Delta)。確定時のみ `SaveStageLayout()` で
    本物の `StageLayout.txt` へ書く。Cancel / 未確定はファイル不変(メモリ内保護)。
- **ピース移動反映**: `BuildingManager::FindPieceAlongRay`(新規、isEditable/isFixedGeometry を問わない)で選択、
  `UpdatePiecePlacement` で位置更新 → 同一 BuildingManager を両ビューが描くので即一致。
- **自走検証フック(通常起動では無効)**: `TPS_EDITOR_AUTO_MOVE` / `TPS_EDITOR_AUTO_PLAY` /
  `TPS_EDITOR_AUTO_STOP` / `TPS_EDITOR_AUTO_APPLY_OPEN` / `TPS_EDITOR_AUTO_APPLY_CONFIRM` /
  `TPS_EDITOR_SHOT`(名前)/ `TPS_EDITOR_SHOT_DELAY`(フレーム)。

### 検証済み

- Debug / Develop / Release x64 ビルド成功(既知 `LNK4075` のみ)。
- 通常起動で SceneView + GameView + Hierarchy + Inspector + Console が同時表示。GameView に実ゲーム描画。
- AUTO_MOVE で選択ピースを +300/+300 → Inspector・SceneView・GameView(共有 BuildingManager)へ反映。
- AUTO_PLAY → PLAYING 表示・GameObject 更新再開、AUTO_STOP → EDIT 復帰、ピース編集は保持。
- 移動のみ(未 Apply)では `StageLayout.txt` の SHA256 不変。AUTO_APPLY_CONFIRM で 1 行変化(`45→345`)。
- Apply 確認モーダルに Before/After/Delta 表示。
- 既存 GameScene DebugScript 回帰: `Line 214 / 214` / `Status Finished` 完走。
- 検証用一時ファイル削除済み。`StageLayout.txt` は git clean。

### 既知の制限 / 次段階

- v1 の対象は StageLayout ピース(Plain Wall/Floor/Stairs)の**移動のみ**。回転/拡縮/追加/削除/複製、Undo/Redo は未実装。
- Apply 差分は「Position の Before/After/Delta」まで。Object 単位の Modified/Added/Deleted 分類、
  Source/Reason、Scene JSON 保存は未実装(STATUS 資料の残タスク)。
- GameView パネル内のビルドカーソル(照準)は実スクリーン中央基準のまま(パネル中央とズレる)。
- SceneView に Unity 風の地面グリッド/カメラ視錐台可視化は未実装。
- 旧 `StageEditerScene` と `m_isStageEditerRuntime`(ファイルコピー方式)は残置。起動経路からは外れているが
  `StopStageEditerRuntime()` はまだ `"StageEditerScene"` を指す。整理は次段階。
- ステージチェック機能、ショートカット、レイアウト保存の復元は未着手。

---

## 過去ログ(2026-09-02 時点: 旧 StageEditerScene プレビュー版)

更新日: 2026-09-02 22:10

## プロジェクト

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 次のCodexチャットでは、まず `CLAUDE.md` とこの `HANDOFF.md` を読むこと。
- 修正速度より品質を優先する。未確認の操作感や入力挙動を「正常」と断定しないこと。

## 今回実装・修正した内容

- `StageEditerScene` を新規追加した。
  - ゲーム起動後、`LoadingScene` の次に `TitleScene` ではなく `StageEditerScene` を表示する。
  - ImGuiの `Current Scene` コンボで `Tutorial` / `FreeBuild` を選択できる。
  - `Edit` / `Play` / `Stop` ボタンを持つScene選択ウィンドウを表示する。
  - `SceneView` / `GameScene` / `Hierarchy` / `Inspector` / `Object / Asset Palette` / `Console / Debug` を同時表示する初期レイアウトを作成した。
  - Move Snap 10、Rotate Snap 15、Grid、Grid Size、Floor Snap、Edge Snap のUIを表示した。
- `StageSelection` に StageEditer Runtime 起動状態を追加した。
  - `BeginStageEditerRuntime`
  - `ClearStageEditerRuntime`
  - `IsStageEditerRuntime`
  - `GetRuntimeStageLayoutFileName`
- `Play` 時に `StageLayout.txt` を `debug_output/stage_editer_runtime_<Stage>.txt` へコピーし、Runtime用の一時StageLayoutとして扱うようにした。
- `GameScene` 側で、StageEditer Runtime中は `SaveStageLayout()` / `LoadStageLayout()` の対象をRuntimeコピーへ切り替えるようにした。
  - これにより、Runtime中のステージ保存ボタンで元の `StageLayout.txt` を直接上書きしない。
- `GameScene` に `StageEditer Runtime` ウィンドウを追加した。
  - `Apply To Stage`
  - `Stop`
  - Runtime中はカーソル固定とTPSCameraマウスルックを解除し、ImGui操作を優先する。
- StageEditerの配置を画像1寄りのエディタ型レイアウトへ修正した。
  - 上部にツールバーを配置し、`Edit` / `Play` / `Stop` / `Current Scene` コンボを並べた。
  - 左に `Hierarchy`、中央に `SceneView` / `GameScene`、右に `Inspector`、下に `Object / Asset Palette` / `Console / Debug` を配置した。
  - `SceneView` と `GameScene` のウィンドウ内に、DirectX11のRenderTarget Textureへ描いた3Dプレビューを `ImGui::Image` で表示するようにした。
  - プレビューは `StageLayout.txt` を読み込み、SceneViewは俯瞰寄り、GameSceneはゲームカメラ寄りの別カメラで同じStageLayoutを表示する。
  - 各ビューのRenderTargetサイズはImGuiウィンドウ内の表示領域に追従する。
- `Apply To Stage` 押下時に必ず確認モーダルを開く土台を追加した。
  - 対象Scene
  - Runtime Scene
  - Change Count
  - Apply対象チェック
  - `[Modified] StageLayout.txt`
  - Before / After / Delta / Source / Reason
  - `Apply To Stage` / `Cancel`
- `StopStageEditerRuntime()` を追加し、Stop時にRuntimeコピーを削除して `StageEditerScene` へ戻るようにした。
- 自走検証専用の環境変数フックを追加した。通常起動では無効。
  - `TPS_STAGE_EDITER_AUTO_PLAY=1`: StageEditerからRuntimeへ1回だけ自動遷移する。
  - `TPS_STAGE_EDITER_AUTO_STOP=1`: Runtime遷移後、同じStop処理を自動実行する。
  - `TPS_STAGE_EDITER_AUTO_OPEN_APPLY=1`: Runtime遷移後、Apply確認モーダルを自動で開く。

## 現在確認済みの内容

- x64 Debugビルド成功。
- x64 Developビルド成功。既知の `directxtk.lib(SimpleMath.obj) : warning LNK4075` は残る。
- x64 Releaseビルド成功。既知の `LNK4075` 警告は残る。
- 通常起動スクリーンショットで、最初にStageEditer画面が出ることを確認した。
  - `debug_output/stage_editer_startup_screen_full.png`
- StageEditer画面で以下が同時表示されることをスクリーンショット確認した。
  - Scene Select
  - SceneView
  - GameScene
  - Hierarchy
  - Inspector
  - Object / Asset Palette
  - Console / Debug
- StageEditer新レイアウトで、`SceneView` / `GameScene` 両方のウィンドウ内にStageLayout由来の3Dプレビューが表示されることをスクリーンショット確認した。
  - `debug_output/stage_editer_layout_render_targets_v3.png`
- Runtime自走確認で、StageEditerからGameSceneへ遷移し、Runtimeコピーが生成されることを確認した。
  - `debug_output/stage_editer_runtime_screen.png`
- 今回のレイアウト変更後も、StageEditerからGameScene Runtimeへ遷移し、Runtimeコピーが生成されることを確認した。
  - `debug_output/stage_editer_runtime_after_layout_change_v2.png`
- Runtime画面で `StageEditer Runtime` ウィンドウ、`Apply To Stage`、`Stop` が表示されることをスクリーンショット確認した。
- 自走Stop確認で、`StopStageEditerRuntime()` 後にStageEditerへ戻り、Runtimeコピーが削除されることを確認した。
  - `debug_output/stage_editer_after_stop_screen.png`
- 今回のレイアウト変更後も、Auto StopでStageEditerへ戻り、Runtimeコピーが削除されることを確認した。
  - `debug_output/stage_editer_after_stop_layout_change.png`
- Apply確認モーダルが表示され、Before / After / Delta / Source / Reason / Apply対象チェック / Cancel が見えることをスクリーンショット確認した。
  - `debug_output/stage_editer_apply_confirm_screen.png`
- Apply確認モーダルを開いただけでは `StageLayout.txt` が変更されないことをSHA256で確認した。
  - Before: `245FF1F1592048AA08BE6E51C9691154FCF996ABCC3707871733E927A52FA816`
  - After : `245FF1F1592048AA08BE6E51C9691154FCF996ABCC3707871733E927A52FA816`
- 既存GameScene DebugScript回帰は最終コードで完走した。
  - `Line 214 / 214`
  - `Status Finished`
  - `Active 0`
  - `Command <finished>`
- 今回のレイアウト変更後も、既存GameScene DebugScript回帰は完走した。
  - `debug_output/debug_script_status.txt`
  - `Line 214 / 214`
  - `Status Finished`
  - `Active 0`
  - `Command <finished>`
- 検証用一時ファイルは削除済み。
  - `DebugBootScene.txt`: なし
  - `DebugStage.txt`: なし
  - `DebugScript.codex_tmp_backup.txt`: なし
  - `debug_output/stage_editer_runtime_Tutorial.txt`: なし
  - `debug_output/stage_editer_runtime_FreeBuild.txt`: なし

## 今回の主な変更ファイル

- `game.cpp`
- `scene/StageEditerScene.h`
- `scene/StageEditerScene.cpp`
- `scene/StageSelection.h`
- `scene/GameScene.h`
- `scene/GameScene.cpp`
- `TPSBuildAction.vcxproj`
- `TPSBuildAction.vcxproj.filters`
- `HANDOFF.md`

補足: 上記以外にも、前回までの建築・床編集・DebugScript関連の未コミット変更が多数残っている。今回の作業ではそれらを巻き戻していない。

## 未解決・未実装の問題

- StageEditer本体はまだ土台段階。
- SceneView / GameSceneにはStageLayoutを使った実DirectX RenderTargetプレビューを表示するようになった。
  - ただし、現時点では「本編GameSceneインスタンスをStageEditer内で二重起動している」わけではない。
  - 物理、Player入力、AI、一時Object生成、GameSceneのScene遷移をStageEditer内で同時実行するとEdit Scene保護を壊すリスクが高いため、まずは安全な3Dプレビューとして実装している。
  - Objectクリック選択、Gizmo、Hierarchy/Inspectorとの連動は未接続。
- Hierarchyは固定表示の仮一覧で、実際のScene Object列挙とはまだ接続していない。
- Inspectorは未選択状態の表示のみ。Object選択、Position/Rotation/Scale編集、Dirty記録は未実装。
- Object追加・削除・複製は未実装。
- Move/Rotate SnapのUIはあるが、実際のTransform補正処理には未接続。
- 床吸着・端吸着はUIのみで、実処理は未実装。
- Apply確認は現在 `StageLayout.txt` 単位の土台であり、Objectごとの `Modified` / `Added` / `Deleted`、Before / After / Delta の詳細差分までは未実装。
- Save/Loadは既存 `StageLayout.txt` ベース。仕様書で求めているScene JSON保存は未実装。
- カメラ位置・向き・視野範囲のSceneView可視化は未実装。
- ステージチェック機能は未実装。
- Undo / Redo、コピー/ペースト、ショートカット誤爆防止は未実装。
- OSレベルの自動クリック/Win32メッセージ注入では、ImGuiの `Play` / `Stop` ボタンクリックを安定再現できなかった。
  - そのため、ボタンの実機クリック操作感は未確認。
  - 処理自体は環境変数ゲート付き自走フックで確認済み。

## 前回から残っている確認事項

- Alt長押しカーソル復旧はコード/ビルドでは確認済みだが、実際にゲーム中ImGuiを操作できるかはユーザー実機確認が必要。
- 動画8秒付近の手前壁優先はロジック修正済みだが、ユーザーと同じ視点・同じ入力での最終確認は未実施。
- ImGui日本語表示がユーザー環境で文字化けしていないかは最終確認が必要。

## 次に行う作業

1. StageEditer用のEdit Sceneデータモデルを作る。
   - Object ID
   - Object名
   - Type
   - Transform
   - 表示/当たり判定/レイヤー
   - Dirty状態
2. `StageLayout.txt` 直結ではなく、Edit SceneとRuntime Sceneを明確に分ける保存形式を設計する。
   - 仕様書どおりScene JSONへ進めるか、既存 `StageLayout.txt` との互換レイヤーを先に作るか判断する。
3. Hierarchyを実Object一覧へ接続する。
4. SceneViewでObject選択・アウトライン・中心・XYZ軸を実装する。
5. InspectorからTransform編集し、変更項目だけDirtyにする。
6. Object追加・削除・複製を実装する。
7. Move Snap / Rotate Snap / Floor Snap / Edge Snapを実処理へ接続し、Apply確認のReasonに出す。
8. Apply確認をObject単位の `Modified` / `Added` / `Deleted` 差分表示へ拡張する。
9. Save/Load、Undo/Redo、カメラ可視化、ステージチェック、ショートカットを順に実装する。
10. 各段階でビルド、DebugScript、スクリーンショット確認、関連機能回帰を行う。

## Definition of Done

- Debug/Develop/Releaseのx64ビルドが成功する。
- `DebugScript.txt` が最後まで完走する。
- 検証用一時ファイルが残っていない。
- ゲーム起動後、StageEditer画面が最初に表示される。
- Scene選択コンボから編集対象を選べる。
- `Play` で選択SceneのRuntime版へ遷移できる。
- `Stop` でRuntime Sceneを破棄してStageEditerへ戻れる。
- Runtime中の物理結果や一時ObjectがEdit Sceneへ勝手に残らない。
- SceneViewとGameSceneを同時に見ながら調整できる。
- Objectを選択、移動、回転、拡縮、追加、削除、複製できる。
- スナップ、グリッド、床吸着、端吸着が利用できる。
- StageEditer操作で変更したObjectだけDirtyとして記録される。
- `Apply To Stage` 押下時、変更内容確認ウィンドウが必ず出る。
- 確認ウィンドウでObjectごとのBefore / After / Delta / Reason / Sourceを確認できる。
- Apply対象チェックで選んだ変更だけEdit Sceneへ反映される。
- `Cancel` 時はEdit Sceneへ反映されない。
- Save/Loadで再起動後もApply済み内容だけ復元される。
- カメラ位置、向き、視野範囲をSceneViewで確認できる。
- ステージチェック結果をConsole / Debugで確認できる。
- 未確認項目は未確認として明記され、正常と断定されていない。
