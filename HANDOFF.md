# HANDOFF

更新日: 2026-09-18

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。**未 push のコミットが5つ**（下記）。**次チャットの最初に push 可否を確認する**。

```
1de5866 StageEditerでも当たり判定の可視化が出るよう修正
265eb1f Player Inspectorの全項目に日本語のツールチップを追加
6836ada Inspectorに見た目の身長の線と、接地面/段差の線の可視化を追加
bf68312 床+階段の当たり判定を修正し、当たり判定の調整項目をInspectorへ追加
612cf31 建築の配置ルール・当たり判定の修正と、素材/見た目の統一
```

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。`TELEPORT` 直後に建築を判定する時は `CAMERA_SNAP` を入れる。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。**自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**。依頼者がゲームを使った後は控えを取り直す。`Component/Renderer/GroundRenderComponent.cpp` も依頼者の未コミット変更なので触らない。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変える。**Edit ツールは全体を UTF-8 に書き換えて壊す** → PowerShell で `[Text.Encoding]::GetEncoding(28591)` のバイト往復置換。
- 新規 `.cpp/.h` に日本語コメントを入れる時は **UTF-8 BOM 付き**。`.hlsl` は ASCII のみ。ImGui の日本語は `U8(u8"…")`（Inspector の既定フォントは `GetGlyphRangesJapanese()` なのでそのまま出る）。**HUD に漢字を足す時だけ `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**。
- **スクリプトの未知のコマンドはエラーにならず素通りする**。新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL する」ことを確かめる。
- 外部ライブラリはリポジトリ外の `C:\directxtk` と `C:\assimp\5.2.5`（vcxproj に絶対パス）。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ。溝の手前 (945,180,900) から復活。床を架けて渡る |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚を開けた先にゴール (405,180,1665) |

## 1. 今回実装した内容

### (a) 階段の上に床があると、床に押し出されて階段の先へ抜けていた（`1de5866` 以前 / `bf68312`）

- 症状: 階段の真上に床（天井）がある状態で登ると、頭が床に当たった所で止まらず、階段に沈んで階段の先の地面へ抜ける。
- 原因: `PlayerBuildingCollisionComponent` の「板に入る向きの成分だけ打ち消す」処理が、残す候補（`keepX` / `keepZ`）を **1フレーム前の低い高さ**で判定していた。登る向きの成分でも「その高さなら頭は当たらない」になる。**X 成分を先に試すため X 方向に登る階段でだけ**発生（Z 方向は偶然 Z 成分が落とされていた）。
- 修正: 候補を**そのXZに立った時の高さ**（`TryGetFloorSupportTopY`）へ持ち上げてから頭の判定をする。横へ滑る成分は高さが変わらないので、**縁に沿って滑る挙動はそのまま**。
- **注意（同じ轍を踏まない）**: `TryGetFloorSupportTopY` は `ignoreUnassistedStepGate=true` だと**階段を丸ごと除外する**（よじ登り対策）。斜面の高さが欲しい時は `false` を渡す。

### (b) 階段/床が「足元の段」ではなく1段上に出ていた（`bf68312`）

- 症状: 地面からジャンプして階段を置くと、着地した時にキャラの頭上（1マス上）に階段ができて階段の下に潜る。
- 原因: `GameScene::CreateFloorOrStairsPlacement` の層計算が `std::round(standingY / gridSize)`。ジャンプの頂点が約 87（1マス=90 の半分を超える）ため、ジャンプ中だけ層が +1 になっていた。
- 修正: 通常プレイは**切り捨て（足元の段）**。CreateStage Mode は従来どおり四捨五入。連続設置のため「階段の上に立っている間は1段上」の判定を明示的に追加（従来は四捨五入が偶然その役をしていた）。

### (c) キャラの Inspector に当たり判定の調整と可視化を追加（`bf68312` / `6836ada` / `1de5866`）

Player Information > Collision（Debug/Develop 限定）。

| 種別 | 内容 |
|---|---|
| 調整（スライダー＋直接入力の2段） | `Foot Support Margin`（足場判定の余裕。既定18）／`Stairs Step Up Height`（階段を歩いて登れる段差。既定30） |
| 可視化 | `Collision Visible`（体＝黄色いカプセル）／`Foot Support Circle Visible`（足元＝緑の円盤・半径＝余裕）／`Head Circle Visible`（頭＝水色の球・半径10・足元から55）／`Visual Height Line Visible`（オレンジ＝見た目の身長55、うすいオレンジ＝当たり判定の上端40）／`Ground / Step Line Visible`（紫＝直近の接地面、ピンク＝歩いて乗れる段差の上限。階段の斜面と交わる所が境目になるよう1マス分の大きさ） |
| 読み取り専用の一覧 | 体 半径×高さ・頭の円・頭の高さ・足場の余裕・階段の段差・グリッド・編集1セル・壁/床/階段の厚み・ジャンプ力/重力・移動/ダッシュ速度・直近の接地面（依頼者指定「調整済みの数値は必ず見えるようにする」） |

- 実装: 足場の余裕は `PlayerGroundCollisionComponent::SetFootSupportMargin`（**足場判定だけ**に使う。天井・体の押し戻しは体の半径のまま）。階段の段差は `BuildingManager::SetStairsStepUpHeight`。
- **可視化は `GameScene::DrawPlayerCollisionGizmos()` にまとめてある**。`GameScene::OnDraw` は **StageEditer モードだと早期 return する**ため、`StageEditorController::RenderWorldInto` からも呼んでいる（呼ばないとエディタでチェックを入れても何も出ない。既存の `Collision Visible` も同じ理由で効いていなかった）。**今後この種の3D可視化を足す時は必ず両方の経路に通すこと**。
- 値の保存は既存の `Save Player Settings`（`GameSceneDebugSettings.txt`）。キー: `PlayerFootSupportMargin` / `PlayerStairsStepUpHeight` / `PlayerSupportCircleVisible` / `PlayerHeadCircleVisible` / `PlayerVisualHeightLineVisible` / `PlayerStepLineVisible`。

### (d) Player Inspector の全項目に日本語ツールチップ（`265eb1f`）

- ラベルは英語のまま（ImGui の ID 兼用）、マウスを載せると日本語の説明が出る。先頭に「? 項目にマウスを載せると日本語の説明が出ます」の一行あり。
- 実装は `GameScene.cpp` の `ItemTooltipJa` / `LabelWithTooltipJa`。PRS / Movement / Camera / Jump / Collision / Debug と保存ボタンまで全項目に付いている。

### (e) 自走検証用コマンドの追加

- `FOOT_SUPPORT_MARGIN value` / `STAIRS_STEP_UP_HEIGHT value` / `COLLISION_VISIBLE body support head [visualHeight stepLine]`（後ろ2つ省略可）。`COLLISION_VISIBLE` は **DebugScript とエディタスクリプトの両方**で使える。
- `ASSERT_FLOOR_SUPPORT` は体の半径ではなく**足場の余裕**を使うようにした。
- `ASSERT_PLAYER_NEAR` / `ASSERT_PLAYER_Y` は **エディタ専用**（DebugScript で使うと `no editor` で止まる）。

### 以前から続く設計（理由なく変えない。詳細は `CLAUDE.md` §3）

- 床の板の頭当たりは「**半径10・足元から55**」の頭の円だけで見る（体は半径18・高さ40のまま）。
- **押し出しは採用しない**。失敗済みの3案: ①支持面を頭打ち→階段の下へ落ちる ②板から押し出す→毎フレーム ±36 で飛ぶ ③安全な位置へ戻す→引き戻されて落ちる。
- 素材は2枚だけ（`Stage_Common.png` / `Build_Wood.png`）。壁・床・階段すべてこのどちらか。
- 階段は壁配置の遮蔽物にしない（テスト `WALL_OVER_STAIRS` が固定）。

## 2. 現在正常に動作している内容

- 本番チュートリアル（A〜D）を通しでクリアできる。clone したクリーンな状態でビルド・起動できる。
- **床+階段の当たり判定修正（(a)(b)）は依頼者の実機確認 OK**（「実機確認完璧です」）。
- Inspector の調整項目・可視化・日本語ツールチップは実装＋自動/スクリーンショット検証済み。**エディタでの表示は 9/18 の修正で出るようになった**。
- コミット済みの以前の機能（シャドウマップ・空・階段の上の床・プレビューのちらつき修正・`612cf31` の配置ルールと見た目）も依頼者の実機確認 OK。
- 自動テストは全件 PASS（次項）。

## 3. 主な変更ファイル（今回の4コミット）

- `scene/GameScene.{h,cpp}` … 階段/床の層計算（切り捨て）、`DrawPlayerCollisionGizmos()`、Inspector の調整項目・可視化・日本語ツールチップ（`ItemTooltipJa` / `LabelWithTooltipJa`）、設定の保存/読込キー、デバッグコマンド（`FOOT_SUPPORT_MARGIN` / `STAIRS_STEP_UP_HEIGHT` / `COLLISION_VISIBLE`）
- `Component/Player/PlayerBuildingCollisionComponent.cpp` … 候補をそのXZの高さへ持ち上げてから頭の判定をする（(a) の修正）
- `Component/Player/PlayerGroundCollisionComponent.{h,cpp}` … `SetFootSupportMargin`（足場判定だけに使う余裕）
- `GameObject/Building/BuildingManager.{h,cpp}` … `SetStairsStepUpHeight` / `GetStairsStepUpHeight`（段差の上限を可変に）
- `scene/StageEditorController.cpp` … `RenderWorldInto` から `DrawPlayerCollisionGizmos()` を呼ぶ、`COLLISION_VISIBLE` コマンド
- `DebugScript.txt` … 階段の層・足場の余裕・階段の上の床の回帰テストを追加（235 → 299 行）

## 4. 実施済みのビルド・テスト・検証（最終: 9/18）

- **Debug / Develop / Release x64 ビルド成功**（通常の出力先）。
- **`DebugScript.txt` 299/299 Finished**（Debug・Develop）。
- **`EditorScript.txt` 80/80 PASS**（Debug・Develop）。
- **修正前の exe で FAIL することを確認済み**:
  - 階段の層: 183 行目で `actual (90,1,89)`
  - 階段の上の床: `TRACK_ASSERT: y=-0.26 out of [20,45]`
  - 足場の余裕: 床の縁から16外の点が、余裕18なら立てる／余裕9なら落ちる／余裕9でも6外なら立てる
- スクリーンショット確認（`debug_output/`）: `fix_stairs_after_jump`（階段が地面に接する）／`viz_margin18`・`viz_margin9`（緑の円が半分に縮む）／`viz_lines`（4本の線）／`insp_ja`（日本語が化けない）／`gizmo_off`・`gizmo_on`（エディタの SceneView・GameView に出る）。
- ローカルファイルはハッシュ一致。`DebugBootScene.txt` なし。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`。結果 `debug_output/stage_editor_selftest.txt` / 進行 `editor_script_status.txt`。ASSERT が1つ失敗するとスクリプト全体が止まる。全部流すと5分前後。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`（BOM なし）、`TPS_ENABLE_DEBUG_SCRIPT=1`。別ファイルは `TPS_DEBUG_SCRIPT_FILE=<パス>`。状態 `debug_output/debug_script_status.txt`（`Active 0` で終了）。**起動前に古い status を消す**。終わったら `DebugBootScene.txt` を削除。全部流すと2分前後。
- `WALK dx dz 秒 [dash]` は**その場で返る**（N秒ぶんの入力を予約するだけ）。直後に判定を読むなら `WAIT` を挟む。
- **静止した位置の判定だけでは何度もバグを見逃した**。移動が絡む修正は必ず `WALK` で歩かせて確かめる。
- 自分で起動した exe は **PID 指定で閉じる**。テストは1本ずつ、テスト中に並行ビルドしない。**exe 使用中（LNK1168）でも別 OutDir へビルドしない**（依頼者がゲームを開いている時は閉じてもらう）。
- `ASSERT_MIN_FPS` は vsync のため 60/30 の2択。マシンが混んでいると 30.01 FPS で落ちるので測り直す。
- PowerShell: `Remove-Item Env:\...` は安全チェックに止められる → `$env:X = $null`。`Remove-Item` と `C:\Program Files\...` を同じコマンドに混ぜると安全チェックに弾かれるので分ける。日本語を含む `.ps1` は UTF-8 BOM 付き。
- Python は無い。画像・動画は ffmpeg（`CLAUDE.md` §4.1）。

## 5. 未解決の問題

1. **【依頼者が実機で詰める】足場判定の余裕**: 床の判定はマスぴったり（編集1セル=45）だが、足場判定が**半径18ぶん**外まで効くため縁から18はみ出して立てる。その結果 **1マスの穴で落ちる範囲は 45−18×2＝9 しかない**。依頼者は **B案（余裕9＝落ちる範囲27）** を希望。Inspector から調整・可視化できるようにしたので、**実機で値を決めてもらう段階**。決まったら既定値（`GameScene.h` の `m_playerFootSupportMargin`）を書き換える。
2. **GameView には当たり判定を描画しなくてよい**（依頼者メモ）。現在は SceneView と GameView の両方に出している。GameView は実際のゲーム画面と同じ見た目にするため、**SceneView だけに出すよう絞ってよい**（`StageEditorController::RenderWorldInto` で `&target == &m_sceneTarget` の時だけ `DrawPlayerCollisionGizmos()` を呼ぶ。RespawnZone の目印と同じ考え方）。
3. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
4. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
5. 以前からの課題: 当たり判定(40)と見た目(55)の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり（床→階段で数フレーム −10 程度沈む）／StageLayout に PlayerSpawn/Goal の種別を保存していない／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。

## 6. 次に行う作業

1. **未 push のコミット5つを `origin/hatada` へ push**（依頼者に確認してから）。
2. **§5-2 の対応**: 当たり判定の可視化を SceneView だけに絞る（依頼者の指示があれば）。
3. **依頼者が Inspector で足場判定の余裕を詰める**（B案＝9 が第一候補）。決まった値を既定値へ反映する。
4. ゾーンをつなぐ・通しテスト（**依頼者のゾーン案が必要**）。
5. 9/19 実機確認・Release で録画・資料差し替え（§5-3 の文言修正も）→ 9/20 予備。
6. 見た目の微調整は数値1つで変えられる: 裏面の暗さ `kBuildBackFaceShade`、プレビューの水色 `kPreviewTintColor` / `kPreviewAlpha`、狙った対象の赤 `kAimedTintColor`、編集マスの大きさ `kEditMarkerScaleWall` / 濃さ `kEditMarkerAlpha`（`BuildingPieceComponent.cpp`）、地面の赤 `kAimedGroundColor`（`GameScene.cpp`）。可視化の色・太さ・大きさは `GameScene::DrawPlayerCollisionGizmos()`。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **80/80**）、`DebugScript.txt` が最後まで Finished（今は **299/299**）。
- 新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL することを確認済み」。移動が絡む修正は `WALK` で歩かせたテストにする。
- 当たり判定・見た目に関わる修正は、**通常プレイの描画と StageEditer の描画の両方**で確認する（片方だけだと今回のように効いていないことに気づけない）。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

## 8. 【標準】依頼者の症状を再現する手順

1. **まず依頼者の言う症状そのものを再現してから直す**。調査中に別のバグを見つけても、それを依頼された修正として実装しない（9/17 に1往復まるごと無駄にした）。
2. 1つの配置で再現しなければ**配置のバリエーションを変える**。今回は +Z 向きの階段では再現せず、**+X 向きでだけ**再現した（軸の扱いが非対称だった）。
3. それでも再現しない時は推測で直さず、**Play → 症状 → Stop** をしてもらって `debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/mode/edit・pieces）を**すぐスクラッチへ控える**（次のテスト実行で上書きされる）。「1フレームで大きく動いた所」を抜き出すと原因がすぐ分かる。
4. 動画があれば ffmpeg でコンタクトシート・個別フレームを作る。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
5. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
