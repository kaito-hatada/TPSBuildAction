# HANDOFF

更新日: 2026-09-15

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `b032f3b`（9/15 分。依頼者の実機確認 OK）。**`b032f3b` は `origin/hatada` へ未 push**（`60421ae` までは push 済み。push は依頼者に確認）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt`（`LifeStock 5` など依頼者の値）/ `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。
  **自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**（`imgui.ini` と `camera_probe_log.txt` はテストで必ず書き換わる）。依頼者がゲームを使った後は控えを取り直す。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変え、`git diff --stat` で行数を確かめる。
- ソースは `/utf-8` 無し。ImGui の日本語は `\x` エスケープか `U8(u8"…")`。**HUD に漢字を足す時は `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**（HUD フォントは Small/Body/Large が日本語あり、Title は英数字のみ）。
- 死ぬ条件を増やす時は `GameScene::DeathCause` と `GameScene.cpp` の `kDeathCauseInfos` に1行ずつ足し、`KillPlayer(死因, 復活地点)` を呼ぶ。
- **EditorScript のコマンドパーサーは未知のコマンドをエラーにせず黙って素通りする**。新しいコマンドをスクリプトへ足す回帰テストは、必ず「実装前の exe で FAIL する」ことを確認してから完了とする（PASS してしまったら見落としを疑う）。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ（落ちると「串刺しになって死んだ」、溝の手前 (945,180,900) から復活）。床を架けて渡る。手前でカメラ演出 |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚を開けた先にゴール (405,180,1665) |

地面（装飾用の板）の上面は y=-3。通路の床の上面は y=0。

## 1. 今回実装した内容（9/14〜9/15、コミット済み `60421ae` / `b032f3b`）

1. **リスポーンゾーン＝チェックポイント**: `BuildingPiecePlacement` に `isRespawnZone`/`respawnPoint`（範囲=`position`±`size/2`、Yaw 1/3 は X/Z 入替）。範囲に入ると `GameScene::UpdateRespawnZones()` が `m_hasCheckpoint`/`m_checkpointRespawnPosition` を登録するだけで**範囲自体では死なない**。`KillPlayer` は登録済みなら死因ごとの既定の戻り先よりチェックポイントを優先。`RestartStage` で解除。StageEditer に Palette/Inspector（範囲・復活地点を独立編集、ギズモ、「真下の床に下ろす」）、StageLayout 保存/読込（`RESPAWNZONE rx ry rz`）、SceneView だけに紫枠/緑十字を表示（GameView・本番画面には出さない。`BuildingPieceComponent::SetRespawnZoneOverlayVisible`）。
2. **リスポーン演出**（B3 の After = Death Feedback ON の時だけ）: 復活時にカメラが一瞬寄って（アーム 20%）約1秒で元へ戻る（`TPSCamera::StartArmFocus`）、2秒間無敵（とげのみ、落下は対象外）、無敵中は点滅（`PlayerAnimationComponent::SetModelHidden`）。
3. **タイマー使用可/不可**: `m_stageTimerEnabled`（既定 **OFF**）。ゲームシーン窓「Use Timer」/ StageManager Inspector「タイマーを使う」で切替（`GameSceneDebugSettings.txt` の `TimerEnabled`）。OFF でもクリアタイム（`m_stageElapsedSeconds`）は計測を続ける。
4. **建築仕様変更**（通常プレイのみ、CreateStage Mode は従来どおり）:
   - 床: 照準の線が「床の高さの面」に当たるマスへプレビュー。キャラの周り1マス・上下1段より遠い／面に当たらない時はプレビューを出さない（置けない）。
   - 床は壁越しに置けない。例外: ジャンプで肩〜頭（足元+45）が壁の上端より上に出ている時だけ、壁の奥・上端の高さに置ける。
   - 壁を狙った時はキャラ側（手前）に出す。壁の中央より下なら下側、上（または見上げ）なら上側。
   - 階段: 空中で照準が −60°（0°=水平）より下の時だけ、キャラの真下のマスに足元の段で出す（地面に立っている時は従来どおり1マス先）。
   - 実装: `GameScene::TryCreateCursorFloorPlacement`/`TryCreatePreviewPlacement`、`CreateFloorOrStairsPlacement`、`BuildingManager::FindWallAlongRay`。

## 2. 現在正常に動作している内容

- 9/13〜9/15 分すべて（操作UI・HUDフォント・UNDO・タイトル遷移・ライフ制・死亡処理・死因表示・B3・§1〜§1d 上記4項目）: **依頼者の実機確認 OK**、コミット済み。
- 本番チュートリアル（A〜D）を通しでクリアできる。

## 3. 主な変更ファイル（直近コミット2件）

`GameObject/Building/BuildingTypes.h`・`BuildingManager.{h,cpp}`（`FindWallAlongRay` 追加）、`Component/Building/BuildingPieceComponent.{h,cpp}`（リスポーンゾーン表示）、`Component/Player/PlayerAnimationComponent.{h,cpp}`（`SetModelHidden`）、`system/Camera/TPSCamera.{h,cpp}`（`StartArmFocus`）、`scene/GameScene.{h,cpp}`（リスポーンゾーン・リスポーン演出・タイマー・床/階段建築の中心）、`scene/StageEditorController.{h,cpp}`（Palette/Inspector/ギズモ、タイマー切替UI）、`EditorScript.txt`・`DebugScript.txt`（回帰テスト）。

## 4. 実施済みのビルド・テスト・検証（最終: 9/15 14:40 頃）

- Debug / Develop / Release x64 ビルド成功（通常の出力先）。
- `EditorScript.txt` **51/51 PASS**（Debug・Develop）、`DebugScript.txt` **224/224 Finished**（Develop）。
- 新規回帰テスト（`RESPAWN_ZONE`系3本・`RESPAWN_EFFECT`・`TIMER_TOGGLE`・`BUILD_FLOOR_CURSOR`・`BUILD_FLOOR_WALL`・`BUILD_STAIRS_BELOW`）は全て「実装前の exe で FAIL」を確認済み。
- スクショで見た目を確認（復活時のカメラ寄り・点滅・GameView に目印が出ないこと・床プレビューの位置）。
- ローカルファイルのハッシュ一致・`DebugBootScene.txt` なしを確認。
- **依頼者の実機確認 OK**（2026-09-15、Develop）。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1` だけ立てる。結果 `debug_output/stage_editor_selftest.txt`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`（単独ブロックを切り出して回すのに便利）。**ASSERT が1つ失敗するとその場でスクリプト全体が止まる**。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`、`TPS_ENABLE_DEBUG_SCRIPT=1`。終わったら `DebugBootScene.txt` を削除、差し替えた `DebugScript.txt` は戻す。状態 `debug_output/debug_script_status.txt`。
- 既定は旧レイアウト `TestStageLayout.txt`（本番は `TPS_SCRIPT_USE_STAGE_LAYOUT=1`）。`WAIT` はミリ秒。
- 起動直後にゲーム窓を `SetWindowPos(HWND_TOPMOST, …, SWP_NOACTIVATE)`（隠れると vsync が進まず止まる）。スクショは1起動につき1枚が確実。
- `.ps1` は ASCII で書く（日本語パスは `[char]0x5C31` 等で組み立て）。**LNK1168/LNK1104（exe 使用中）でも別 OutDir へビルドしない**。依頼者に閉じてもらう。
- **`ASSERT_MIN_FPS 40`（`PERF_*`）は PC の状態で 30 FPS 前後に落ちて FAIL することがある**（コード起因ではないので、落ちたら時間を置いて再実行。テスト中に並行ビルドしない）。
- Python は無い。PDF は WinRT（`Windows.Data.Pdf`）で PNG 化。動画は ffmpeg（CLAUDE.md §4.1）。

## 5. 未解決の問題

1. push 未実施（`b032f3b`。依頼者に確認）。
2. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正案（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
3. 空の案は依頼者の返事待ち（①明るい昼のグラデーション推奨 ②夕方 ③訓練施設風）。今は `system/renderer.cpp:334` の単色 (0.10,0.18,0.55) で、シェーダーの `kSkyColor` と合っていない。
4. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
5. 以前からの課題: 当たり判定（40）と見た目（55）の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／StageLayout に PlayerSpawn/Goal の種別を保存していない（RespawnZone は対応済み）／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。
6. 小: 階段の上に「真下の床に下ろす」をした時は外接箱の上端で近似している。
7. チェックポイント通過後は、溝のとげでも溝の手前ではなくチェックポイントへ戻る（仕様として依頼者に伝え済み。変えたい場合は `KillPlayer` の優先順位を見直す）。

## 6. 次に行う作業

1. push 可否を依頼者に確認。
2. シャドウマップ着手（[docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md) §9 の順に段階ごとに確認）。
3. 9/17 シャドウマップ仕上げ → 9/18 ゾーンをつなぐ（依頼者のゾーン案を 9/17 までにもらう）・空・通しテスト → 9/19 依頼者の実機確認・Release で録画・資料差し替え → 9/20 予備。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **51/51**）、`DebugScript.txt` が最後まで Finished（今は **224/224**）。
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
