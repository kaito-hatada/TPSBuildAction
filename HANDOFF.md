# HANDOFF

更新日: 2026-09-14（深夜）

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `0855c35`（9/14 分まで。依頼者の実機確認 OK）。**`0f2c3c8`・`0855c35` は `origin/hatada` へ未 push**（push は依頼者に確認）。
  §1（リスポーンゾーン＝チェックポイント）は 9/15 に依頼者の実機確認 OK → コミット済み（ローカルファイルは含めない）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt`（`LifeStock 5` など依頼者の値）/ `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。
  **自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**（`imgui.ini` と `camera_probe_log.txt` はテストで必ず書き換わる）。依頼者がゲームを使った後は控えを取り直す。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変え、`git diff --stat` で行数を確かめる。
- ソースは `/utf-8` 無し。ImGui の日本語は `\x` エスケープか `U8(u8"…")`。**HUD に漢字を足す時は `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**（HUD フォントは Small/Body/Large が日本語あり、Title は英数字のみ）。
- 死ぬ条件を増やす時は `GameScene::DeathCause` と `GameScene.cpp` の `kDeathCauseInfos` に1行ずつ足し、`KillPlayer(死因, 復活地点)` を呼ぶ。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ（落ちると「串刺しになって死んだ」、溝の手前 (945,180,900) から復活）。床を架けて渡る。手前でカメラ演出 |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚を開けた先にゴール (405,180,1665) |

地面（装飾用の板）の上面は y=-3。通路の床の上面は y=0。

## 1. 今回実装した内容（9/14〜、未コミット）— リスポーンゾーン

依頼者メモ「リスポーン地点を追加できるように」（①範囲=Pos/Scale、②復活地点）。**一体型（1オブジェクト）で、範囲と復活地点は独立して動かせる**（依頼者指定）。

1. **データ**: `BuildingPiecePlacement`（`BuildingTypes.h`）に `isRespawnZone` / `respawnPoint`。範囲=`position`±`size/2`（**Yaw 1/3 は X と Z を入れ替え**、赤い選択枠 `PieceHalfExtent` と一致）。Undo/Redo・複製は既存経路で効く。
2. **ランタイム = チェックポイント**（9/14 夜に依頼者と合意して変更。以前は「範囲に入ると即死」だったが誤解だった）: `GameScene::UpdateRespawnZones()`（Playing 中毎フレーム）。Player が範囲に入ると `m_hasCheckpoint`/`m_checkpointRespawnPosition` に復活地点を登録するだけで、**範囲では死なない**。`KillPlayer` は登録済みなら死因ごとの既定の戻り先（スタート / 溝の手前 `kTutorialTrenchRetryPosition`）より**チェックポイントを優先**。`RestartStage` で消す。溝のとげ判定そのものは今まで通りハードコード。
3. **保存/読込**: StageLayout の行末に任意で `RESPAWNZONE rx ry rz`（旧フォーマットはそのまま読める）。`LoadStageLayout` は `std::getline`＋行ごとの `istringstream`（`tellg/seekg` 方式は `WALL_FLOOR_ALIGN` を壊したので不可）。
4. **エディタ**（`StageEditorController`）:
   - `MarkerKind::RespawnZone`、Palette に「RespawnZone」（既定 3x2x3 マス）。Inspector の Marker コンボで切替可（`isMarker`/`isRespawnZone` も同期）。
   - Inspector: 「Respawn Point」欄、「復活地点へカメラを寄せる」「カメラ注視点に置く」「範囲の底の中央に戻す」「**真下の床に下ろす**」（`GameScene::TryGetFloorTopBelow`）、Y<地面で警告。
   - SceneView 表示（Debug/Develop 限定、Release は描かない。`BuildingPieceComponent::OnDraw`）: **紫の枠=範囲**、**緑の十字・柱・菱形＋中心からの線=復活地点**。**GameView・通常のゲーム画面には描かない**（`StageEditorController::RenderWorldInto` が SceneView を描く間だけ `BuildingPieceComponent::SetRespawnZoneOverlayVisible(true)`）。
   - **復活地点の移動ギズモ**（`DrawAndHandleRespawnPointGizmo`）: 範囲のギズモと**同時表示**（軸3本・XZ平面・中心の緑の輪）。先に処理し、触れている間は範囲のギズモ・選択・本体ドラッグを止める。Move の丸めのみ、自動着地なし（依頼者指定）。
   - **移動時の補正**（依頼者指定）: RespawnZone は **Edge（端吸着）と Move の丸めだけ**。Line 吸着・床との重なり回避（1マス持ち上げ）・地面より下の禁止はかけない（`ApplyPlacement` と Inspector の Position）。Grid/Floor のチェックは明示操作なので従う。他ピースの端吸着の対象から RespawnZone を除外。
5. **スクリプト**: `EDITOR_PALETTE_ADD RespawnZone` / `EDITOR_SET_RESPAWN x y z` / `EDITOR_DROP_RESPAWN` / `PLACE_RESPAWN_ZONE cx cy cz sx sy sz rx ry rz` / `ASSERT_RESPAWN_AT cx cy cz rx ry rz [tol]` / `SAVE_STAGE_LAYOUT` / `RELOAD_STAGE_LAYOUT`（後2つは StageEditer を介さない単独実行専用。エディタ中に使うと `EDITOR_RESET` の baseline が壊れる）。
6. 回帰テスト（EditorScript）: `RESPAWN_ZONE`（追加→独立編集→Play で範囲に入ってもライフが減らない→`KILL_PLAYER` でチェックポイントの復活地点へ）/ `RESPAWN_ZONE_YAW`（範囲外だけならスタートへ・範囲内ならチェックポイントへ）/ `RESPAWN_ZONE_NO_GRID_SNAP`。チェックポイント化した2つは即死版の exe で FAIL を確認済み。

## 2. 現在正常に動作している内容

- 9/13・9/14 分（操作UI・HUDフォント・UNDO・タイトル遷移・ライフ制・死亡処理・死因表示・B3・Inspector の Lives 欄・Shift+F11）: 依頼者の実機確認 OK、コミット済み。
- §1 のリスポーンゾーン: 9/14 夜の依頼者の実機確認で「復活地点に触れるとライフが減る」「GameView に目印が見える」の指摘 → チェックポイント化・GameView 非表示に修正し、自動テストとスクショで確認済み（**修正後の依頼者の実機確認はまだ**）。
- 本番チュートリアル（A〜D）を通しでクリアできる。

## 3. 主な変更ファイル（未コミット）

`GameObject/Building/BuildingTypes.h`、`Component/Building/BuildingPieceComponent.{h,cpp}`（範囲の枠・復活地点の目印、SceneView だけに描くフラグ）、`scene/GameScene.{h,cpp}`（`UpdateRespawnZones`・`TryGetFloorTopBelow`・StageLayout 保存/読込・スクリプト）、
`scene/StageEditorController.{h,cpp}`（Marker/Palette/Inspector/復活地点ギズモ/補正の除外/端吸着の対象除外）、`EditorScript.txt`（上記3テスト）、`HANDOFF.md`。

## 4. 実施済みのビルド・テスト・検証（最終: 9/14 24:00 頃、チェックポイント化後）

- Debug（23:48）/ Develop（23:48）/ Release（23:49）x64 ビルド成功（通常の出力先）。
- `EditorScript.txt` **46/46 PASS**（Debug・Develop）、`DebugScript.txt` **218/218 Finished**（Develop）。
- 依頼者の動画（`C:\Users\kaito\Videos\Captures\TPSBuildAction 2026-09-14 23-22-57.mp4`）の原因: 範囲 (948,207,900) 大きさ (275,78,123) が通路の上面（y=180）を覆い、復活地点 (910,177,840) が範囲の端にあった → 即死版では復活地点へ歩くと死んでいた。
- GameView に目印が出ないことをスクショで確認（`debug_output/respawn_gameview_hidden.png`、復活地点を範囲の中に置いた配置で入ってもライフが減らないことも確認）。
- 復活地点ギズモ・Inspector・色をスクショで確認（`debug_output/respawn_gizmo.png`、gitignore 対象）。ギズモのドラッグ操作自体は自動化できないため未確認。
- StageLayout の保存→再読込の往復は単独の DebugScript で確認（恒久テストには入れていない）。
- ローカルファイルのハッシュ一致・`DebugBootScene.txt` なし・`DebugScript.txt` 元のまま、を確認。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1` だけ立てる。結果 `debug_output/stage_editor_selftest.txt`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`（単独ブロックを切り出して回すのに便利）。**ASSERT が1つ失敗するとその場でスクリプト全体が止まる**。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`、`TPS_ENABLE_DEBUG_SCRIPT=1`。終わったら `DebugBootScene.txt` を削除、差し替えた `DebugScript.txt` は戻す。状態 `debug_output/debug_script_status.txt`。
- 既定は旧レイアウト `TestStageLayout.txt`（本番は `TPS_SCRIPT_USE_STAGE_LAYOUT=1`）。`WAIT` はミリ秒。
- 起動直後にゲーム窓を `SetWindowPos(HWND_TOPMOST, …, SWP_NOACTIVATE)`（隠れると vsync が進まず止まる）。スクショは1起動につき1枚が確実。
- `.ps1` は ASCII で書く（日本語パスは `[char]0x5C31` 等で組み立て）。**LNK1168/LNK1104（exe 使用中）でも別 OutDir へビルドしない**。依頼者に閉じてもらう。
- **`ASSERT_MIN_FPS 40`（`PERF_*`）は PC の状態で 30 FPS 前後に落ちて FAIL することがある**（9/14 夕方に連続して起きたが、同じコードで時間を置くと通った＝コード起因ではない）。テスト中に並行ビルドしない。落ちたら時間を置いて再実行。
- Python は無い。PDF は WinRT（`Windows.Data.Pdf`）で PNG 化。動画は ffmpeg（CLAUDE.md §4.1）。

## 5. 未解決の問題

1. **§1（チェックポイント化後）の依頼者の実機確認が未実施**（範囲に入っても死なない・その後やられるとチェックポイントから再開・GameView に目印が出ない・ギズモの操作感・「真下の床に下ろす」）。
   チェックポイントを通過した後は溝のとげでも溝の手前ではなくチェックポイントへ戻る（仕様として依頼者に伝え済み。変えたい場合は `KillPlayer` の優先順位を見直す）。
2. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正案（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
3. 空の案は依頼者の返事待ち（①明るい昼のグラデーション推奨 ②夕方 ③訓練施設風）。今は `system/renderer.cpp:334` の単色 (0.10,0.18,0.55) で、シェーダーの `kSkyColor` と合っていない。
4. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
5. 以前からの課題: 当たり判定（40）と見た目（55）の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／StageLayout に PlayerSpawn/Goal の種別を保存していない（RespawnZone は対応済み）／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。
6. 小: 階段の上に「真下の床に下ろす」をした時は外接箱の上端で近似している。

## 6. 次に行う作業

1. 依頼者に §1（チェックポイント化後）の実機確認をしてもらう（Develop。exe が 9/14 23:48 以降か確認）。OK なら §1 をコミット。push 可否も確認。
2. **9/16 分**: リスポーン演出（キャラ中心にカメラフォーカス・2秒無敵・点滅。無敵はとげのみ、落下は対象外。B3 の Before/After 切替も付ける）→ シャドウマップ着手（[docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md) §9 の順に段階ごとに確認）。
3. 9/17 シャドウマップ仕上げ → 9/18 ゾーンをつなぐ（依頼者のゾーン案を 9/17 までにもらう）・空・通しテスト → 9/19 依頼者の実機確認・Release で録画・資料差し替え → 9/20 予備。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **46/46**）、`DebugScript.txt` が最後まで Finished（今は **218/218**）。
- 新しい回帰テストは「修正前に FAIL することを確認済み」。PASS してもスクショで見た目を確認する。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

---

## 8. 【標準】Play→Stop ログから原因を探る方法

1. 依頼者にエディタで Play → 症状 → Stop してもらう。`debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/edit・pieces など）を**すぐスクラッチに控える**。
2. 動画があれば ffmpeg でコンタクトシート・個別フレームを作り、時刻とログを突き合わせる（Inspector の数値も読める）。
3. 症状のフレームを数値で特定（例: 位置が1フレームで大きく跳ぶ所＝復活）。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
4. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
5. ログに必要な値が無ければ推測で補わず、`StageEditorController::Update` の記録に項目を足して取り直す。
