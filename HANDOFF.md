# HANDOFF

更新日: 2026-09-15（夕方）

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `cb8e185`（`origin/hatada` へ push 済み）。**シャドウマップは未コミット**（依頼者の実機確認待ち）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt`（`LifeStock 5` など依頼者の値）/ `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。
  **自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**（`imgui.ini` と `camera_probe_log.txt` はテストで必ず書き換わる）。依頼者がゲームを使った後は控えを取り直す。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変え、`git diff --stat` で行数を確かめる。
  **Edit ツールで開くと全体が UTF-8 に書き換わって壊れる**。PowerShell で `[Text.Encoding]::GetEncoding(28591)` のバイト往復置換を使う。
- 新規 `.cpp/.h` に日本語コメントを入れる時は **UTF-8 BOM 付き**（BOM 無しだと C4819 から構文エラーになる）。
- ソースは `/utf-8` 無し。ImGui の日本語は `\x` エスケープか `U8(u8"…")`。**HUD に漢字を足す時は `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**（HUD フォントは Small/Body/Large が日本語あり、Title は英数字のみ）。
- 死ぬ条件を増やす時は `GameScene::DeathCause` と `GameScene.cpp` の `kDeathCauseInfos` に1行ずつ足し、`KillPlayer(死因, 復活地点)` を呼ぶ。
- **スクリプトの未知のコマンドはエラーにならず素通りする**（`ExecuteDebugScriptLine` の最後の else は状態文字列を入れるだけ）。新しいコマンドを使う回帰テストは「期待値を逆にすると FAIL する」ことを必ず確かめる。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ（落ちると「串刺しになって死んだ」、溝の手前 (945,180,900) から復活）。床を架けて渡る。手前でカメラ演出 |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚を開けた先にゴール (405,180,1665) |

地面（装飾用の板）の上面は y=-3。通路の床の上面は y=0。

## 1. 今回実装した内容（9/15 午後、未コミット）

**シャドウマップ**（[docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md) §9 の 1〜5 まで。設計は仕様書どおり）
- `system/ShadowMap.{h,cpp}` 新規（BOM 付き・vcxproj/filters 登録済み）。平行光源1枚、2048²、範囲 ±1100、テクセル単位スナップ、t1/s1/b7。`game.cpp` で Init/Dispose。
- `Component::CastsShadow()`（既定 false）→ `GameObject/SceneBase::DrawShadowCasters`。true: 建築ピース（プレビュー以外）/キャラ/とげ/旗/StaticMesh。編集中の枠・色の箱は影パスでは描かない。
- `CShader::SetGPU` は影パス中だけ PS を外す（CP932、2行だけ変更）。
- `vertexLightingPS.hlsl`: 3×3 PCF、直接光だけ弱める（アンビエントは残す）、範囲の外周はフェード。
- `GameScene::RenderShadowPass()` を `OnDraw` の先頭で1回（エディタの SceneView/GameView も共用）。`OnDispose` で `DisableSampling`。
- DebugUI: ゲームシーン窓の `Shadow`（Enabled / Map Size / Half Extent / Depth Bias / Slope Bias / Normal Offset / Strength / Edge Fade / 縮小表示 / Save）。保存キー `Shadow*`（`GameSceneDebugSettings.txt`）。
- スクリプト: `SHADOW 0|1`（Before/After 用）、`ASSERT_SHADOWED x y z 0|1`。回帰テスト `SHADOW_BASIC`（EditorScript 末尾）。

## 2. 現在正常に動作している内容

- 9/13〜9/15 午前分すべて（リスポーンゾーン・リスポーン演出・タイマー切替・床/階段建築など）: 依頼者の実機確認 OK、コミット・push 済み。
- シャドウマップ: 自動テスト・スクショに加え、**依頼者の実機確認 OK**（2026-09-15 23時、録画 `TPSBuildAction 2026-09-15 23-23-50.mp4`。既定値のまま: 濃さ 0.75 / 範囲 ±1100 / 2048²）。録画でもアクネ・壁の根元の漏れは見当たらない。コミットは依頼者の指示待ち。
- 録画で見つけた別件: 置けない所（既存の床と同じ位置）に出る**赤い床プレビューが既存の床とちらつく（z-fighting）**。影とは無関係（0.4 秒ごとに縞の形が変わる）。

## 3. 主な変更ファイル（未コミット分）

`system/ShadowMap.{h,cpp}`（新規）、`shader/vertexLightingPS.hlsl`、`system/CShader.cpp`、`game.cpp`、`Component/Core/Component.h`、`GameObject/Core/GameObject.{h,cpp}`、`system/Scene/SceneBase.{h,cpp}`、`BuildingPieceComponent.{h,cpp}`・`PlayerAnimationComponent.h`・`SpikeFieldRenderComponent.h`・`GoalFlagRenderComponent.h`・`StaticMeshRenderComponent.h`、`scene/GameScene.{h,cpp}`、`EditorScript.txt`、`TPSBuildAction.vcxproj(.filters)`。

## 4. 実施済みのビルド・テスト・検証（最終: 9/15 16:00 頃）

- Debug / Develop / Release x64 ビルド成功（通常の出力先）。
- `EditorScript.txt` **52/52 PASS**（Debug・Develop。PERF 3本＝Develop で 40 FPS 以上も PASS）。
- `SHADOW_BASIC` は期待値を逆にした版で FAIL することを確認（コマンドが素通りしていない）。
- スクショ: 本番ステージで坂・壁・キャラの影が地面に落ちる。`SHADOW 0/1` で消える／出る。平らな地面に縞（アクネ）は見えない。
- ローカルファイルのハッシュ一致・`DebugBootScene.txt` なし・`DebugScript.txt` は HEAD と同じ。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1` だけ立てる。結果 `debug_output/stage_editor_selftest.txt`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`。**ASSERT が1つ失敗するとその場でスクリプト全体が止まる**。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`、`TPS_ENABLE_DEBUG_SCRIPT=1`。終わったら `DebugBootScene.txt` を削除、差し替えた `DebugScript.txt` は戻す。状態 `debug_output/debug_script_status.txt`。
- 既定は旧レイアウト `TestStageLayout.txt`（本番は `TPS_SCRIPT_USE_STAGE_LAYOUT=1`）。`WAIT` はミリ秒。
- 起動直後にゲーム窓を `SetWindowPos(HWND_TOPMOST, …, SWP_NOACTIVATE)`（隠れると FPS が落ちる）。exe はテスト後も開いたままなので、次のビルド前に閉じる（LNK1168）。
- **LNK1168/LNK1104（exe 使用中）でも別 OutDir へビルドしない**。依頼者のゲームなら閉じてもらう。
- `ASSERT_MIN_FPS 40`（`PERF_*`）は PC の状態で落ちることがある。テスト中に並行ビルドしない。
- Python は無い。画像の切り抜きは ffmpeg（PATH に入っている）。PDF は WinRT で PNG 化。動画は CLAUDE.md §4.1。

## 5. 未解決の問題

1. **DebugScript が 106/224 行目 `ASSERT_PIECE_EXISTS Floor 30 0 31` で止まる**。コミット済み HEAD（シャドウマップ無し）を別 worktree でビルドして同条件で走らせても同じ所で止まるので、**今回の変更とは無関係の既存の失敗**。`SHADOW 0` でも同じ。97〜106 行目は `TELEPORT` 直後に `WAIT`/`CAMERA_SNAP` 無しで `PLACE` しており、カメラ位置のずれ（タイミング）に依存している疑い。スクショでは PLACE 後に床プレビューは出ている（配置可能 OK）が、置かれていない（プレイヤー建築 0）。9/15 14:40 には 224/224 だった。
2. **`.gitignore` がプロジェクトに必要なファイルを除外している**: `[Dd]ebug/` が `Component/Debug/TransformDebugControlComponent.{h,cpp}` を、`*.obj` 系の規則が `assets/model/arrow.obj` ほか3件を除外。また `x64/Develop/assimp-vc143-mtd.dll` も未管理。**クリーンな clone ではビルドも起動もできない**（別タスクとして提案済み）。
3. シャドウマップの残り（仕様書 §9 の 6）: ゾーン D の「編集で開けた穴から光が差す」スクショ、ジャンプ中の影の見え方、エディタ SceneView/GameView 両方の確認、アクネ・壁の根元の漏れの調整。§8 の「濃さ・柔らかさ・太陽の向き・範囲」は依頼者に決めてもらう。
4. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正案（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
5. 空の案は依頼者の返事待ち（①明るい昼のグラデーション推奨 ②夕方 ③訓練施設風）。今は `system/renderer.cpp:334` の単色 (0.10,0.18,0.55) で、シェーダーの `kSkyColor` と合っていない。夕方にするなら太陽を低くして影を長くする（`renderer.cpp:214`）。
6. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
7. 以前からの課題: 当たり判定（40）と見た目（55）の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／StageLayout に PlayerSpawn/Goal の種別を保存していない／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。
8. 小: 階段の上に「真下の床に下ろす」をした時は外接箱の上端で近似している。チェックポイント通過後は、溝のとげでもチェックポイントへ戻る（仕様として伝え済み）。

## 6. 次に行う作業

1. シャドウマップをコミット（依頼者 OK 済み。コミットの指示をもらってから）。
2. 空（§5-5 の ①②③ を依頼者に選んでもらう。夕方なら太陽を低くして影を長くする）。
3. 赤い床プレビューのちらつき（§2 の別件）を直す。録画に映るため。
4. DebugScript 106 行目の既存失敗の原因調査（上の §5-1）。
4. 9/17 シャドウマップ仕上げ → 9/18 ゾーンをつなぐ（依頼者のゾーン案を 9/17 までにもらう）・空・通しテスト → 9/19 依頼者の実機確認・Release で録画・資料差し替え → 9/20 予備。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **52/52**）、`DebugScript.txt` が最後まで Finished（**今は 106 行目で止まる既存の失敗あり**。§5-1）。
- 新しい回帰テストは「修正前、または期待値を逆にした時に FAIL することを確認済み」。PASS してもスクショで見た目を確認する。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

---

## 8. 【標準】Play→Stop ログから原因を探る方法

1. 依頼者にエディタで Play → 症状 → Stop してもらう。`debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/edit・pieces など）を**すぐスクラッチに控える**。
2. 動画があれば ffmpeg でコンタクトシート・個別フレームを作り、時刻とログを突き合わせる（Inspector の数値も読める）。
3. 症状のフレームを数値で特定（例: 位置が1フレームで大きく跳ぶ所＝復活）。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
4. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
5. ログに必要な値が無ければ推測で補わず、`StageEditorController::Update` の記録に項目を足して取り直す。
