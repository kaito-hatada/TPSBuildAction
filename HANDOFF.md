# HANDOFF

更新日: 2026-09-13（夜）

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `f3de962`（`origin/hatada` と同期済み）。
  **§1 の変更はすべて未コミット**（依頼者の実機確認 OK 後にコミットする）。依頼者のローカルファイル（下記）はコミットしない。
- リモートの `claude/bold-ride-p7c5ld` ブランチは未使用（消すかは依頼者に確認）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt`（カメラ 126/52、TimeLimit 300 など）/ `GameSettings.txt`（キー: 壁 T / 床 V / 階段 R）/
  `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。**自走テストの前にスクラッチへ控え、後で控えから戻してハッシュで一致を確かめる**。
- 遊ぶ・FPS確認は Develop。**録画は Release**（Develop の通常プレイはデバッグ窓が出る。Release は Visual Studio から起動＝作業ディレクトリがプロジェクト直下）。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp`）は ASCII 行だけ変え、`git diff --stat` で行数を確かめる。
- ソースは `/utf-8` 無し。ImGui に渡す日本語の文字列は UTF-8 の `\x` エスケープか `U8(u8"…")` で書く。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目（grid 6,1,7）を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ。床（grid 10,2,11〜）を架けて渡る。手前でカメラ演出 |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚（`CreateTutorialEditableWalls()`）を開けた先にゴール (405,180,1665) |

## 1. 今回実装した内容（2026-09-13、未コミット）

1. **操作UI（案C）**（`GameScene::DrawGameUI` ほか）: 左上の英語の常時テキストを廃止。
   下中央 `DrawControlGuide`（通常＝ジャンプ/ダッシュ、建築中＝置く/やめる/ひとつ戻す、編集中＝なぞって選ぶ/元に戻す/やめる）、
   右下 `DrawBuildBar`（壁/床/階段。建築中を青、未使用は暗く＝`m_hasPlacedBuildPiece`）、照準の上下に「F 編集」「X こわす」の札。
   キー名は `GameSettings` の現在の割り当てから作る（`GetHudKeyLabel`）。左上はライフ表示用に空けてある。
2. **HUD 文字のにじみ対策**: `ImGuiSystem` に HUD 専用フォント（`HudFont::Small/Body/Large/Title` = 15/20/34/48px × DPI倍率、メイリオ UI Bold、オーバーサンプルなし・字送り整数）。
   **HUD に漢字を足す時は `ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**（無い字は「?」）。Large/Title は英数字のみ。タイマー・Clear/GameOver 見出しも切り替え済み。
3. **「ひとつ戻す」(UndoBuild) がステージのピース（ゾーンDの編集壁など）まで消す不具合を修正**:
   `GameScene::m_playerPlacedHistory`（`TryPlacePreviewWall` で積む）から新しい順に消す（`DeleteLastWall`）。回帰テスト `UNDO_KEEPS_STAGE_PIECES` 追加。
   `BuildingManager::DestroyLastPlacedPiece` は呼び出し元が無くなったが残してある。
4. **資料用スクショの撮影経路**（Debug/Develop 限定）: スクリプトコマンド `GUIDE_ARROW 0|1` / `CAMERA_CUE 0|1`、ゲームシーン窓に「Hide Guide Arrow (Screenshot)」チェック（保存しない）。
   資料のスライド 8/10/12/14 用スクショ 11枚を `就職作品資料\スクショ素材\` に保存済み（12 の「置けない」は建築数の上限 64 を埋めて撮影）。
5. **タイトルからの本編の流れ**: Release はタイトルから起動（`game.cpp`）。エディタのツールバーに「Title」ボタン（確認あり・Play 中不可、戻るには再起動）。
   エディタのフラグ（`StageSelection::IsStageEditorEditor`）が一度も下ろされていなかったため、ステージ選択の決定時と「Title」ボタンで下ろす。
   **ロード画面は GameScene を開く時だけ**。タイトル⇔ステージ選択、ゴール→クリア、→ゲームオーバー、クリア/ゲームオーバー→ステージ選択・タイトル、ポーズ→タイトルは `SceneManager::RequestSceneChange` で直接。
6. **ウィンドウタイトル**を「TPSBuildAction」に変更（`Application.cpp` のクラス名・ウィンドウ名）。

## 2. 現在正常に動作している内容

- 本番チュートリアル（A〜D）を通しでクリアできる。カメラ②（ピッチ±80°・肩越し・126/52）は依頼者の実機で OK。
- エディタ 6 パネル、ギズモ、スナップ、Undo、Hierarchy、Apply、Shift+F11 の GameView 全幅表示。
- §1 の 1〜6 はローカルのビルド・回帰テスト・スクショ／画面キャプチャで確認済み（**依頼者の実機確認はまだ** → §5-1）。
- 前回コミット分（矢印の中継地点・3回点滅、建築プレビュー高速化、高台の床すり抜け修正、とげゾーンのカメラ演出、ゴールの旗）も回帰テストで PASS。

## 3. 主な変更ファイル（未コミット分）

- `scene/GameScene.{h,cpp}`: HUD（ガイド・建築バー・札・タイマー）、UNDO の履歴、`GUIDE_ARROW`/`CAMERA_CUE`、クリア/ゲームオーバー/ポーズ→タイトルの直接遷移
- `system/ImGuiSystem.{h,cpp}`: HUD 専用フォント
- `scene/StageEditorController.cpp`: ツールバーの「Title」ボタン
- `scene/TitleScene.cpp` / `StageSelectScene.cpp` / `StageClearScene.cpp` / `GameOverScene.cpp`: 直接遷移、ステージ決定時にエディタのフラグを下ろす
- `game.cpp`（Release はタイトル起動）、`Application.cpp`（ウィンドウタイトル）、`EditorScript.txt`（`UNDO_KEEPS_STAGE_PIECES`）

## 4. 実施済みのビルド・テスト・検証（最終: 2026-09-13 23:28）

- Debug / Develop / Release x64 ビルド成功（警告は既存の LNK4075＝DirectXTK lib 由来のみ）。exe は通常の出力先で 23:28 版。
- `EditorScript.txt` **42/42 PASS**（Debug・Develop）、`DebugScript.txt` **218/218 Finished**（Develop）。
- UNDO: 修正前に FAIL（本番ステージで3回戻すと D の壁 3→0 枚）→ 修正後 PASS。自分で置いた壁は戻せる。
- HUD の文字: 4倍拡大で輪郭を確認（タイマーの白ピクセル率 9%→70%）。F/X 札・建築中・編集中・小さい GameView をスクショで確認。
- Release 起動でタイトルが出る、ウィンドウタイトル「TPSBuildAction」、Develop でゴール→クリアが LOADING を挟まないことを画面キャプチャで確認。
- **未確認**: タイトル→ステージ選択→ゲームのキー操作（DirectInput のため自動化していない）。

### 自走テストの実行方法（要点）

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1` **だけ**立てる。結果は `debug_output/stage_editor_selftest.txt`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`、`TPS_ENABLE_DEBUG_SCRIPT=1`。終わったら `DebugBootScene.txt` を削除。`DebugScript.txt` を差し替えたら必ず戻す。
- 本番ステージで確認する時は `TPS_SCRIPT_USE_STAGE_LAYOUT=1`（既定は旧レイアウト `TestStageLayout.txt`）。高台へは `TELEPORT` を使う。
- 状態は `debug_output/*_status.txt`。`Finished` でプロセスを終了（自動では閉じない）。`WAIT` はミリ秒。`CAMERA_PITCH` は正の値で上を向く。
- **ゲーム窓が他の窓に隠れると Present(vsync) がほぼ進まずスクリプトが止まる** → 起動直後に `SetWindowPos(HWND_TOPMOST, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)`（フォーカスは奪わない）。
- スクショ（`SCREENSHOT` / `EDITOR_SCREENSHOT`）は時間に依存するものは1回の起動で1枚。エディタの GameView 最大化時は (8,128)-(1592,892) を切り抜くと GameView だけになる。
- PowerShell 5.1 は BOM 無しの .ps1 を ANSI で読む → **.ps1 は ASCII で書く**。MSBuild と `Remove-Item` を1コマンドに書くと保護判定で弾かれる。
- **ゲームが起動中（LNK1168）でも `/p:OutDir=` で別フォルダへビルドしない**。依頼者に閉じてもらい、通常の出力先でビルドして exe の時刻を確かめる。
- `ASSERT_MIN_FPS 40` は PC の状態で約 30 FPS に落ちて FAIL することがある（変更前のコードでも同じ）。落ちたら再実行して確かめる。
- Python は無い。pptx は PowerPoint の COM（読み取り専用で開く）でテキストとスライド画像を書き出せる。

## 5. 未解決の問題

1. **依頼者の実機確認が未実施**: 操作UI（見やすさ・文言・位置）、UNDO 修正、Release でのタイトル→ステージ選択→ゲーム→クリアの流れ（ロード画面が出ない所）。前回コミット分（矢印・カメラ演出・旗・FPS）も最終確認はまだ。
2. **資料 `就職作品資料\就職作品資料説明_ver1.0.pptx` の文言修正が保留**（依頼者の返事待ち。pptx はまだ変更していない）。提案した主な修正:
   - 9枚目「行動を**ステージ形状を**促す」→「ステージの形で促す」（明らかな誤り）
   - 2枚目の口語（「だが」「…すればいいじゃない」「というきっかけです」）、4枚目「長ったらしい」、5枚目「見て欲しい/見て頂きたい」→「見ていただきたい/ご覧いただきたい」
   - 8枚目の吹き出し「プレイヤーに危ないと伝えづらい...」→「先にある危険（とげ）に気づきにくい…」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」
   - 表紙に作品名、6枚目「4つのピラー」→「4つの柱（ピラー）」、7枚目「奥行」→「奥行き」、文末の「。」・見出しの番号と空白の統一、3枚目タイトル末尾のタブ
   - **ジャンル**: 推奨「三人称視点の3D建築アクション」（「TPS」はシューティングと誤解されるので避ける）。別案「3D建築アクションパズル」
   - 任意: 操作方法のページ、まとめ・今後の課題のページ
3. ポーズ/設定画面の文字は拡大描画のままでにじむ（HUD フォントへ切り替えれば直る）。
4. キャラクターの影が無い（方針未決定: 丸影を推奨 / シャドウマップ）。
5. ライティング（`66aeb98`）の見た目の好みが未確認。調整は `shader/vertexLightingPS.hlsl` 冒頭の定数。
6. Play→Stop ログ（`[一時診断]`）が Release でも動く → Debug/Develop 限定にする。
7. 以前からの課題: 当たり判定（40）と見た目（55）の差／ツールバーが幅1280pxで切れる（「Title」ボタンでさらに少し長くなった）／階段の継ぎ目のうねり／
   StageLayout に marker と `isEditable` を保存していない／旧 `StageEditerScene` が残っている／建築・編集をゾーンごとにロックしていない／Debug の建築プレビュー中は約33 FPS。

## 6. 次に行う作業

1. 依頼者に §5-1 の実機確認をしてもらう（exe の更新時刻が 23:28 以降か確かめる）。NG は §8 の方法で原因を数値で確定してから直す。
2. OK なら §1 をコミット（依頼者のローカルファイルは含めない）。push は依頼者に確認。
3. 資料の修正（§5-2）: 依頼者が採用する案とジャンルを決めたら、pptx に反映する（元ファイルを控えてから編集）。
4. **依頼者メモの 9/14 以降の内容**（`ゲームシステム追加メモ.pdf`、Downloads）に着手。着手前に仕様の細部を依頼者と詰める:
   ステージクリア型／ライフ制（既定3、ゲームシーン窓の Time Limit と同じ階層で変更可）／リスポーン範囲の空オブジェクト＋リスポーン場所（`kTutorialTrenchRetryPosition` を置き換え）／
   「○○にやられた」の即時フィードバック／リスポーン時のカメラフォーカス・2秒無敵・点滅。HUD の左上（ライフ）と中央上寄り（やられた表示）は場所を空けてある。
5. キャラの影（§5-4）、ポーズ画面の文字（§5-3）。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認する）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は 42/42）、`DebugScript.txt` が最後まで Finished（今は 218/218）。
- 新しい回帰テストは「修正前に FAIL することを確認済み」。PASS してもスクショで見た目を確認する。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

---

## 8. 【標準】Play→Stop ログから原因を探る方法

見た目・挙動の不具合は、推測で直さず、依頼者の実プレイのログから数値で原因を確定してから直す。

1. 依頼者にエディタで Play → 症状を出す → Stop →「Stopしました」と伝えてもらう。`debug_output/camera_probe_log.txt` に1フレーム1行で出る
   （player 座標、pivotY/lag、cam 座標、yaw・pitch、arm/target、hit、階段、rectHit、dt、build/mode/edit、pieces/playerPieces、preview）。**受け取ったらすぐスクラッチに控える**。
2. 動画があれば ffmpeg でコンタクトシートを作り、時刻とログを突き合わせる（CLAUDE.md §4.1）。
3. 症状のフレームを幾何計算・集計で特定する（カメラの forward = (sinY·cosP, sinP, cosY·cosP)）。
4. ログと同じ状況を再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショで確認。
5. ログに必要な値が無いときは推測で補わず、項目を足して取り直す（`StageEditorController::Update` の記録部分）。
