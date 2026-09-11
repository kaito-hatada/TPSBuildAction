# HANDOFF

更新日: 2026-09-11

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md)（カメラの仕様と決定の経緯） / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md)
- ブランチ `hatada`、直近コミット `4e5058d`。カメラ関連・エディタ UI・StageLayout の変更はコミット済み（`origin/hatada` へは未 push、ローカルで25コミット先行）。
  `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` は方針通り未コミットのまま（依頼者ローカル値）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。起動時にエディタ（Tutorial）が開く。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`。
- **Player の見た目の身長は約 55**（PlayerPRS Scale 30 で実測。頭頂 = 足元 +55）。**当たり判定の高さ 40 とは別物**。
  カメラの比率（距離 = 身長×2.3、注視点 = 頭頂付近）や「頭が映るか」の判定には見た目の 55 を使う。
- 建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`、肩越しの横ずれを除いた位置）から撃つ。カメラの距離や高さを変えると照準の当たる位置も変わる。

### 依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）
- `GameSceneDebugSettings.txt`: `TPSCameraDistance 126` / `TPSCameraTargetHeight 52`（承認済み）、`TimeLimit 300`（依頼者の値）
- `GameSettings.txt`（Sprint = Left Shift）、`PlayerPRSSettings.txt`（Scale 30 等）
- `StageLayout.txt` / `StageLayout.hierarchy.txt` / `imgui.ini`: 依頼者がエディタで編集中。コミットに含めるかはコミット時に依頼者に確認する。
- **自走テストはこれらを書き換える** → テスト前にスクラッチへバックアップし、テスト後にバックアップから戻す（`git checkout` は使わない）。

---

## 1. 今回実装した内容（2026-09-10〜11、未コミット）

### カメラ②の作り直し（Fortnite の参照動画3本を分析 → 仕様書 → 実装 → 実機フィードバックで7回修正）
- **ピッチ ±80° 対称**（`kPitchLimit 1.40`。旧: 見下ろしは -8.6° まで → 下り坂で背後の斜面から逃げられなかった）。
- **スプリングアーム1本**: 掃査は「注視点 → 最大距離の位置」の1本だけ。`m_armFraction` は縮む側を即時、伸びる側だけ T=0.35s で追従する。**アーム長の下限なし**（下限を 0.55 にすると、階段の裏まで押し出していた）。
- **1人称システムを撤去**、肩越しの横オフセット（`L = 最大距離 × 0.157`、今は約 20）。
- **最大距離 126 / 注視点の高さ 52**（見た目の身長 55 が基準。当初の 92 / 36.9 は身長 40 を前提にした誤り）。
- **注視点の縦方向の追従**: 下側への遅れは最大 4、上側は最大 20、足元から +24 の下限（`UpdatePivotFollow`）。
- 垂直 FOV を 45° → **50°** に変更（`system/camera.cpp`、エディタ GameView、カメラの視錐台表示）。
- 階段の扱いを直した: 遮蔽では 45° の薄い板（`TryGetStairsSlabHitDistance`）として判定、マーカーは除外。天井判定（`TryGetNearestCeilingBottomY`）では**真上の踏み面の裏側**だけを天井とみなす。足場の判定範囲（`TryGetStairsTopY`）の拡張は**斜面の上端側だけ**（下端側まで広げると、継ぎ目に高さ 15 の棚ができていた）。
- 建築・編集・破壊の照準の起点を `GetAimOrigin()` にした。

### エディタ UI
- SceneView / GameView の下にあった表示（136px / 44px）を撤去し、その分 3D 表示を広げた。選択状態と GameView のフォーカス案内（橙色 `PLAYING - click GameView`）は上部ツールバーへ、操作早見表は「?」ボタンで SceneView に重ねて表示。

### 自走テストの基盤
- **アサート 14 個が `GameScene::ExecuteDebugScriptLine` の allowlist から漏れていて、一度も実行されていなかった**。有効化して修正済み。
- 新しいアサート: `ASSERT_CAMERA_ARM_FRACTION` / `_SHOULDER_RIGHT` / `_NOT_UNDER_STAIRS` / `_HEAD_ON_SCREEN <余裕> [頭頂の高さ]`。
- 新しいコマンド: `EDITOR_SHOW_VIEW_HELP`、DebugScript 用の `CAMERA_DISTANCE` / `CAMERA_TARGET_HEIGHT`。DebugScript は冒頭でカメラを 92 / 36.879 に固定している（建築の期待値をカメラの調整から切り離すため）。
- 回帰テスト: `CAMERA_TENT_NOT_UNDER_STAIRS` / `CAMERA_VALLEY_HEAD_VISIBLE` / `CAMERA_BACKPEDAL_UP_HEAD_VISIBLE` / `VIEW_HELP_OVERLAY`、`CAMERA_STAIRS_NO_JITTER`（判定を「静止中の往復 0 回」に変更）。
- **Play→Stop のカメラ掃査ログ**（§8 の方法で使う）: Play 中は毎フレーム記録し、Stop で `debug_output/camera_probe_log.txt` に書き出す。

## 2. 現在正常に動作している内容

- エディタ 6 パネル、ギズモ、スナップ、Undo、Hierarchy（命名・グループ・サイドカー保存）、F フォーカス、Apply の差分ダイアログ（ここまでコミット済み）。
- 依頼者の実機確認で OK: 第4版までのカメラ（「すごくいい感じ」）、下の表示の撤去（「完璧」）。
- 自走では: 階段の登り・下り・テント・谷・後ろ向きの登りで、カメラが埋まらない・裏に回らない・往復しない・頭が映る。連続した階段の継ぎ目の段差は最大 0.591。

## 3. 主な変更ファイル（未コミット）

- `system/Camera/TPSCamera.{h,cpp}`（全面書き直し）、`system/camera.cpp`（FOV 50°。**CP932 系なので ASCII 部分だけを編集**）
- `scene/GameScene.{h,cpp}`（掃査1本化、照準の起点、既定値 126 / 52、allowlist、`CAMERA_DISTANCE` / `CAMERA_TARGET_HEIGHT`）
- `scene/StageEditorController.{h,cpp}`（アサート、ツールバーと「?」、下の表示の撤去、Play→Stop ログ）
- `GameObject/Building/BuildingManager.{h,cpp}`（階段の遮蔽・天井・足場、`CameraProbeDebugInfo`）
- `EditorScript.txt` / `DebugScript.txt`、`docs/カメラ_仕様書.md`（新規・未追跡）
- 前のセッションから残しているもの: `Component/Player/PlayerGroundCollisionComponent.cpp`（階段での段差吸着）、`GameObject/Building/BuildingTypes.h`（`isMarker`）

## 4. 実施済みのビルド・テスト・検証

- Debug / Develop / Release x64 ビルド成功（既存の `LNK4075` 警告のみ）。
- `EditorScript.txt` **40/40 PASS**（Debug と Develop）、`DebugScript.txt` **218/218 Finished**。
- 今回追加した回帰テストは、すべて「修正前で FAIL → 修正後で PASS」を確認済み。スクショでも見た目を確認した。
- 実行方法: EditorScript は `TPS_ENABLE_EDITOR_SCRIPT=1` **だけ**を立てる（両方立てると EditorScript は読み飛ばされる）。結果は `debug_output/stage_editor_selftest.txt`。DebugScript は `DebugBootScene.txt=GameScene` と `TPS_ENABLE_DEBUG_SCRIPT=1` で実行し、終わったら `DebugBootScene.txt` を削除する。**スクショはウィンドウを表示した状態で起動する**（最小化すると真っ青になる）。
- 注意:
  - 性能アサート `ASSERT_MIN_FPS` はたまに一時的に FAIL する → まず再実行して確かめる。
  - PowerShell で MSBuild のパスと `Remove-Item` / `del` を1つのコマンドに書くと、保護判定で弾かれる → 処理は .ps1 に書き、UTF-8 で読み込んで実行する。
  - 日本語の `AddLog` は `U8(u8"...")` で囲む（囲まないと文字化けする）。

## 5. 未解決の問題

1. **第6・7版は実機確認待ち**: S キーで後ろ向きに戻る時に頭が映るか、カメラ 126 / 52 の画の好み、**新しいカメラでも建築の照準が狙いやすいか**。
2. 当たり判定（40）と見た目（55）の差: 低い天井で頭がめり込んで見える可能性がある（未対応）。
3. ツールバーの右端: ウィンドウ幅 1280px では `PLAYING - clic…` で切れる（依頼者の約 1915px では収まる）。
4. 階段の継ぎ目の前後 ±26 に、4.7 程度の緩いうねりが残っている（体感で気になるなら `kStairsFootSinkMargin` 4.0 を下げる）。
5. Play→Stop ログは今 Release でも動く（**Debug/Develop 限定にする**必要がある）。`[一時診断]` のコメントも残ったまま。
6. 以前からの課題: Hierarchy の「Apply → 再起動 → グループ復元」が実機で未確認／StageLayout に marker と `isEditable` を保存していない／通常プレイでマーカーからスポーン・ゴールを読む経路がない／旧 `StageEditerScene` が残っている。

## 6. 次に行う作業

1. 依頼者に §5-1 を実機で確認してもらう。NG ならログ（§8）で原因を特定してから直す。
2. OK なら Play→Stop ログを常設ツールとして整える（`GAME_ENABLE_DEBUG_UI` で囲む、`[一時診断]` 表記を外す。`EDITOR_WALK_SURFACE_DUMP` などの診断コマンドも Debug 限定で残してよい）。
3. ~~コミット~~ → 完了（`4e5058d`、2026-09-11）。ローカル設定3ファイルは方針通り除外、StageLayout 系は依頼者確認の上で含めた。origin への push は未実施。
4. その後: §5-6 の Hierarchy・マーカーの課題。報告には毎回「実機確認」欄を付ける。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する。
- `EditorScript.txt` が Debug と Develop の両方で全件 PASS（今は 40/40）。`DebugScript.txt` が最後まで Finished（今は 218/218）。
- 新しい回帰テストやアサートは「修正前に FAIL することを確認済み」かつ allowlist に登録済み。PASS してもスクショで見た目を確認する。
- 依頼者のローカルファイル（§前提）が変わっていない。一時ファイル（`DebugBootScene.txt`、`*.bak`）が残っていない。
- カメラ: 階段の登り・下り・谷・後ろ向き・囲まれた地形で「埋まる・真っ黒・往復・頭が切れる」がない。**依頼者の実機で OK**。
- 未確認の項目は、未確認と明記する。

---

## 8. 【今後の標準】Play→Stop ログから原因を探る方法

見た目の不具合（カメラ、足場、当たり判定など）は、**推測で直さず、依頼者の実プレイのログから数値で原因を確定してから直す**。今回の階段のカメラの問題はすべて、この方法で原因を特定した（注視点が沈んでいた／下限クランプが押し出していた／天井の誤判定／前提の身長の誤り）。

1. **依頼者に症状を再現してもらう**: エディタで Play → 症状を出す → Stop →「Stopしました」と伝えてもらう。`debug_output/camera_probe_log.txt` に1フレーム1行で出力される（player 座標、pivotY と lag、cam 座標、yaw・pitch、arm と target、hit、階段の考慮・当たり・内側の数、rectHit）。**自走テストで上書きされるので、受け取ったらすぐスクラッチに控える**。ファイルの時刻が症状の再現の直後かどうかも確かめる。
2. **症状が出ているフレームを幾何計算で特定する**（awk で1パス）。例: 頭が画面外かどうかは、カメラの forward = (sinY·cosP, sinP, cosY·cosP)、up = (−sinP·sinY, cosP, −sinP·cosY) を使い、頭 = 足元 +55 の点について `atan2(v·up, v·fwd)` が 25°（垂直 FOV 50° の半分）を超えるかで判定する。ほかにも「カメラが階段の踏み面より下にいる」などの判定を同じ要領で作れる。
3. **該当フレームを集計して規則性を探す**: 場所、移動の向き（カメラ側への後退か）、上昇中か下降中か、注視点の足元からの高さ、target と arm、hit の内訳。**値がある定数にぴったり張り付いていたら、クランプや判定が効いている証拠**（例: `lag=-12.88` = 24 − 36.88 から、天井の誤判定を突き止めた）。
4. **動画で裏付ける**: ffmpeg で GameView と SceneView を切り出し、症状が出ている時刻とログの内容が一致するか確かめる（手順は CLAUDE.md §4.1）。
5. **ログと同じ位置・姿勢を再現する回帰テストを先に書き、修正前に FAIL することを確認する**。FAIL がきわどい場合は、依頼者のログの数値（速度や遅れの量）に合わせて再現を強くする。そのうえで修正 → PASS → 全回帰 → スクショで目視確認。
6. ログに必要な値が無いときは、推測で補わず、ログの項目を足して取り直す（`StageEditorController::Update` の記録部分、`EDITOR_CAM_PROBE_LOG_BEGIN/END`）。
