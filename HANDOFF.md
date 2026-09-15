# HANDOFF

更新日: 2026-09-16（深夜）

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `e1d990a`（空・階段の上に床・階段の上る側の先の床。依頼者の実機確認 OK）、その前が `8d9bdf2`（clone できない問題・DebugScript の修正）、`204736f`（シャドウマップ）。**すべて `origin/hatada` へ push 済み**（2026-09-16）。このファイル内の「未コミット」「ステージ済み」「実機確認待ち」の記述はすべて解消済み。
- **赤い床プレビューのちらつき（z-fighting）を修正・未コミット**（2026-09-16）: 置けない所（既存のピースと同じ位置）に出る赤いプレビューが、既存のピースと面がぴったり重なって奥行きを取り合い、フレームごとに縞・消える、を繰り返していた。`BuildingPieceComponent::OnDraw` で、プレビューの時だけ厚み方向を 2 膨らませて描く（ステージ用ピースは縦横奥行きすべて、編集可能な床は厚み、編集可能な壁は奥行きだけ。マスの隙間の見た目は変えない）。当たり判定・配置判定には影響しない。検証: 足場の上に赤いプレビューを出して 0.17 秒間隔でスクショ2枚（修正前は1枚目が縞・2枚目は床に隠れて見えない → 修正後は2枚とも均一な赤）。画素を自動比較する仕組みは無いので回帰テストは追加していない。Debug/Develop/Release ビルド成功（01:02）、EditorScript **54/54 PASS**（Debug・Develop、PERF 含む）、DebugScript **227/227 Finished**（Develop）。ローカルファイルのハッシュ一致・`DebugBootScene.txt` なし。見た目は依頼者の実機確認待ち。
- **空（案①明るい昼のグラデーション）を実装済み・未コミット**（依頼者の実機確認待ち）: `system/SkyRenderer.{h,cpp}`（新規・BOM 付き）と `shader/skyVS.hlsl`/`skyPS.hlsl`（新規・ASCII）。画面全体の三角形1枚に、視線の向きから「地平線の白っぽい水色→真上の青、地平線より下は薄い霞」と太陽（ライトの逆向き、柔らかい光＋小さな円）を描く。深度は書かない。呼び出しは通常プレイ = `GameScene::OnDraw` の `CameraManager::Draw` 直後、エディタ = `StageEditorController::RenderWorldInto` の塗りつぶし直後（SceneView/GameView 両方）。`game.cpp` で Init/Dispose。**色は `skyPS.hlsl` 先頭の定数**（実行時コンパイルなのでビルド不要で調整できる）。`renderer.cpp` の塗りつぶし色（CP932）は触っていない。検証: Debug/Develop/Release ビルド成功、EditorScript 52/52（Debug・Develop）、DebugScript 227/227（Develop）、スクショで GameView・SceneView・通常プレイに空が出ることを確認。§5-2 と §6-2 はこれで対応済み。
- **階段の上に床を置けるように修正・未コミット**（2026-09-16 依頼者指定、実機確認待ち）: ① 床のプレビューは足元の段で高さを決めるため、階段の途中では常に階段の下（地面の段）に出ていた → `GameScene::TryCreateCursorFloorPlacement` の最後で、照準のマスに階段があれば1段上（階段の上面）にする。② 階段の当たり矩形はマス中ほどの薄い板（厚さ=階段の厚さ）なので、上面の床と「接している」とみなされず根元判定で置けなかった → `BuildingManager::SupportsWithRects` の中だけ、階段をマスの高さいっぱいの箱として扱う（プレイヤーの当たり判定・カメラ判定の矩形は変えていない。これで階段の上端に接する床・壁も支えられる）。回帰テスト `STAIRS_FLOOR_ON_TOP`（EditorScript 末尾。修正前は `ASSERT_PLACEMENT_ALLOWED Floor 30 1 30` が NG・プレビューは (30,0,30) だったことを確認済み）。検証: Debug ビルド成功、EditorScript 52件 PASS（新テストはテスト行を直した後に単独で PASS）、DebugScript 227/227（Debug）。
- **階段の上る側の先のマスも上面の高さで続くように（案②、2026-09-16 依頼者選択）・未コミット**: `TryCreateCursorFloorPlacement` で、キャラが階段の途中に立っていて（キャラのマス・足元の段に階段がある）、照準がその階段の上る側（`BuildingManager::GetWallForward(yaw)`、階段は前方向へ低→高）のすぐ先のマスで、そのマスの段が階段の段と同じ時だけ、1段上（階段の上面）にする。横・下る側のマスは従来どおり足元の段。照準が地面の段の面に当たる位置で判定するので、上る側の先に届くのはおおむね -40°〜-60° の見下ろし（浅い角度では自分の階段のマス＝上面、に出る）。回帰テスト `STAIRS_FLOOR_AHEAD`（修正前の exe で `(30,0,31)` に出て FAIL することを確認済み）。
- 検証（上の2つまとめて）: Debug / Develop / Release ビルド成功（00:41）、EditorScript **54/54 PASS**（Debug・Develop。Develop の PERF 3本＝40 FPS 以上も PASS）、DebugScript **227/227 Finished**（Debug・Develop）。ローカルファイルのハッシュ一致・`DebugBootScene.txt` なし。見た目・操作感は依頼者の実機確認待ち。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。**照準はカメラのアーム長（壁に当たると縮む `m_armFraction`）を使う**ので、スクリプトで `TELEPORT` した同じフレームに建築を判定する時は `CAMERA_SNAP` を入れる。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt`（`LifeStock 5` など依頼者の値）/ `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。
  **自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**（`imgui.ini` と `camera_probe_log.txt` はテストで必ず書き換わる）。依頼者がゲームを使った後は控えを取り直す。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変え、`git diff --stat` で行数を確かめる。
  **Edit ツールで開くと全体が UTF-8 に書き換わって壊れる**。PowerShell で `[Text.Encoding]::GetEncoding(28591)` のバイト往復置換を使う。
- 新規 `.cpp/.h` に日本語コメントを入れる時は **UTF-8 BOM 付き**（BOM 無しだと C4819 から構文エラーになる）。
- ソースは `/utf-8` 無し。ImGui の日本語は `\x` エスケープか `U8(u8"…")`。**HUD に漢字を足す時は `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**（HUD フォントは Small/Body/Large が日本語あり、Title は英数字のみ）。
- 死ぬ条件を増やす時は `GameScene::DeathCause` と `GameScene.cpp` の `kDeathCauseInfos` に1行ずつ足し、`KillPlayer(死因, 復活地点)` を呼ぶ。
- **スクリプトの未知のコマンドはエラーにならず素通りする**（`ExecuteDebugScriptLine` の最後の else は状態文字列を入れるだけ）。新しいコマンドを使う回帰テストは「期待値を逆にすると FAIL する」ことを必ず確かめる。
- 外部ライブラリはリポジトリ外の `C:\directxtk` と `C:\assimp\5.2.5`（vcxproj に絶対パス）。`assimp-vc143-mtd.dll` はビルド後処理で `C:\assimp\5.2.5\bin` から exe の隣へコピーされる。
- `.gitignore` は VS テンプレートのため、`Debug`・`obj` という名前のフォルダや `*.obj` の素材が除外されやすい。末尾に例外（`!Component/Debug/` など）を足してある。新しいフォルダ・素材を足したら `git status` に出るか確かめる。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ（落ちると「串刺しになって死んだ」、溝の手前 (945,180,900) から復活）。床を架けて渡る。手前でカメラ演出 |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚を開けた先にゴール (405,180,1665) |

地面（装飾用の板）の上面は y=-3。通路の床の上面は y=0。

## 1. 今回実装した内容

**シャドウマップ**（コミット `204736f`。仕様書 §9 の 1〜5。依頼者の実機確認 OK）
- `system/ShadowMap.{h,cpp}`: 平行光源1枚、2048²、範囲 ±1100、テクセル単位スナップ、t1/s1/b7。`game.cpp` で Init/Dispose。
- `Component::CastsShadow()` → `GameObject/SceneBase::DrawShadowCasters`。true: 建築ピース（プレビュー以外）/キャラ/とげ/旗/StaticMesh。
- `vertexLightingPS.hlsl`: 3×3 PCF、直接光だけ弱める。`CShader::SetGPU` は影パス中だけ PS を外す。
- `GameScene::RenderShadowPass()` を `OnDraw` の先頭で1回（エディタの SceneView/GameView も共用）。
- DebugUI（ゲームシーン窓の `Shadow`）、保存キー `Shadow*`、スクリプト `SHADOW 0|1` / `ASSERT_SHADOWED x y z 0|1`、回帰テスト `SHADOW_BASIC`。

**clone できない問題の修正**（ステージ済み・未コミット）
- `.gitignore` 末尾に例外を追加: `!Component/Debug/`、`!assets/**/[Oo]bj/`、`!assets/**/*.obj`。
- これまで除外されていた `Component/Debug/TransformDebugControlComponent.{h,cpp}` と、モデル `assets/model/arrow.obj`・`fairytower/FairyTower.obj`・`tower/Only Tower.obj`・`assets/model/obj/`（obj/mtl/画像 19 件、合計約 6.4MB）を追加。
- vcxproj の x64 3構成にビルド後処理を追加: `xcopy /Y /D /Q "C:\assimp\5.2.5\bin\assimp-vc143-mtd.dll" "$(OutDir)."`。

**DebugScript 106 行目で止まる問題の修正**（ステージ済み・未コミット）
- 原因: 97〜106 行目は `TELEPORT` と同じフレームで `PLACE` していた。照準の起点はカメラのアーム長を使うため、前の場所で縮んだ値のまま照準がずれ、床が置かれなかった（ゲーム本体の不具合ではなくテストの書き方の問題。`b032f3b` で `CAMERA_PITCH 0 → -20` にした時から）。
- 修正: `CAMERA_SNAP` を入れ、`PLACE` の前に `ASSERT_PREVIEW Floor 30 0 31 0 1` を追加（ずれた時に原因が分かる）。

## 2. 現在正常に動作している内容

- 9/13〜9/15 の機能すべて: 依頼者の実機確認 OK。
- シャドウマップ: 依頼者の実機確認 OK（2026-09-15 23時、録画 `TPSBuildAction 2026-09-15 23-23-50.mp4`。既定値のまま: 濃さ 0.75 / 範囲 ±1100 / 2048²）。録画でもアクネ・壁の根元の漏れは見当たらない。

## 3. 主な変更ファイル（未コミット分）

`.gitignore`、`TPSBuildAction.vcxproj`、`DebugScript.txt`、`Component/Debug/TransformDebugControlComponent.{h,cpp}`（新規に管理）、`assets/model/` の obj 素材（新規に管理）、`HANDOFF.md`。

## 4. 実施済みのビルド・テスト・検証（最終: 9/16 0時頃）

- Debug / Develop / Release x64 ビルド成功（通常の出力先）。ビルド後処理で DLL がコピーされることを確認（Develop の DLL を消してからビルド → 復活）。
- `EditorScript.txt` **52/52 PASS**（Debug・Develop、シャドウマップのコミット時点）。
- `DebugScript.txt` **227/227 Finished**（Develop）。修正前はコミット済み HEAD でも 106 行目で止まることを別 worktree で確認済み。
- **ステージ内容から作ったクリーンな worktree（手でファイルを一切足さない）で Develop ビルド成功・起動・DebugScript 227/227 Finished**。
- ローカルファイルのハッシュ一致・`DebugBootScene.txt` なし。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1` だけ立てる。結果 `debug_output/stage_editor_selftest.txt`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`。**ASSERT が1つ失敗するとその場でスクリプト全体が止まる**。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`、`TPS_ENABLE_DEBUG_SCRIPT=1`。終わったら `DebugBootScene.txt` を削除、差し替えた `DebugScript.txt` は戻す。状態 `debug_output/debug_script_status.txt`（`Active 0` で終了）。
- 既定は旧レイアウト `TestStageLayout.txt`（本番は `TPS_SCRIPT_USE_STAGE_LAYOUT=1`）。`WAIT` はミリ秒。
- 起動直後にゲーム窓を `SetWindowPos(HWND_TOPMOST, …, SWP_NOACTIVATE)`（隠れると FPS が落ちる）。exe はテスト後も開いたままなので、次のビルド前に閉じる（LNK1168）。
- **LNK1168/LNK1104（exe 使用中）でも別 OutDir へビルドしない**。依頼者のゲームなら閉じてもらう。
- 変更前のコードと比べたい時は `git worktree add --detach <スクラッチ> <コミット>` で別フォルダに作ってビルドする（別プロジェクトフォルダなので tlog は壊れない）。
- `ASSERT_MIN_FPS 40`（`PERF_*`）は PC の状態で落ちることがある。テスト中に並行ビルドしない。
- Python は無い。画像の切り抜きは ffmpeg（PATH に入っている）。PDF は WinRT で PNG 化。動画は CLAUDE.md §4.1。

## 5. 未解決の問題

1. 置けない所（既存の床と同じ位置）に出る**赤い床プレビューが既存の床とちらつく（z-fighting）**。影とは無関係。録画に映るので直したい。
2. 空の案は依頼者の返事待ち（①明るい昼のグラデーション推奨 ②夕方 ③訓練施設風）。今は `system/renderer.cpp:334` の単色 (0.10,0.18,0.55) で、シェーダーの `kSkyColor` と合っていない。夕方にするなら太陽を低くして影を長くする（`renderer.cpp:214`）。
3. シャドウマップ仕様書 §9-6 の細部（ゾーン D の「穴から光」のスクショなど）は依頼者の録画で問題なしとした。数値調整が必要になったら DebugUI の `Shadow` で。
4. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正案（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
5. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
6. 以前からの課題: 当たり判定（40）と見た目（55）の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／StageLayout に PlayerSpawn/Goal の種別を保存していない／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。
7. 小: 階段の上に「真下の床に下ろす」をした時は外接箱の上端で近似している。チェックポイント通過後は、溝のとげでもチェックポイントへ戻る（仕様として伝え済み）。

## 6. 次に行う作業

1. ステージ済みの修正をコミット（依頼者の指示をもらってから）。push するかも確認（`204736f` 以降が未 push）。
2. 空（§5-2 の ①②③ を依頼者に選んでもらう）。
3. 赤い床プレビューのちらつき（§5-1）を直す。
4. 9/18 ゾーンをつなぐ（依頼者のゾーン案を 9/17 までにもらう）・通しテスト → 9/19 依頼者の実機確認・Release で録画・資料差し替え → 9/20 予備。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **52/52**）、`DebugScript.txt` が最後まで Finished（今は **227/227**）。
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
