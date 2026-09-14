# HANDOFF

更新日: 2026-09-14

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `0f2c3c8`（9/13 分：操作UI・HUDフォント・UNDO修正・タイトルからの流れ。依頼者の実機確認 OK 済み。**未 push**）。
  **§1 の変更は未コミット**（依頼者の実機確認 OK 後にコミットする）。依頼者のローカルファイル（下記）はコミットしない。
- リモートの `claude/bold-ride-p7c5ld` ブランチは未使用（消すかは依頼者に確認）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt`（カメラ 126/52、TimeLimit 300 など）/ `GameSettings.txt`（キー: 壁 T / 床 V / 階段 R）/
  `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。**自走テストの前にスクラッチへ控え、後で控えから戻してハッシュで一致を確かめる**（`imgui.ini` と `camera_probe_log.txt` はテストで必ず書き換わる）。
- 遊ぶ・FPS確認は Develop。**録画は Release**（Develop の通常プレイはデバッグ窓が出る。Release は Visual Studio から起動＝作業ディレクトリがプロジェクト直下）。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp`）は ASCII 行だけ変え、`git diff --stat` で行数を確かめる。
- ソースは `/utf-8` 無し。ImGui に渡す日本語の文字列は UTF-8 の `\x` エスケープか `U8(u8"…")` で書く。
- **HUD に漢字を足す時は `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**（無い字は「?」）。HUD フォントは Small/Body/Large が日本語あり、Title は英数字のみ。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目（grid 6,1,7）を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ（落ちると「串刺しになって死んだ」、溝の手前 (945,180,900) から復活）。床（grid 10,2,11〜）を架けて渡る。手前でカメラ演出 |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚（`CreateTutorialEditableWalls()`）を開けた先にゴール (405,180,1665) |

## 1. 今回実装した内容（2026-09-14、未コミット）

依頼者メモ `ゲームシステム追加メモ.pdf`（Downloads）の 9/20 分のうち、ライフ制・死亡処理・死因表示と、Before/After 撮影の切り替え（B3）。

1. **死亡処理を1本化**（`GameScene::KillPlayer(DeathCause, 復活地点)` / `UpdateDeathSequence` / `RespawnPlayer`）。
   - 死ぬ条件を増やす時は `GameScene::DeathCause` と `GameScene.cpp` の `kDeathCauseInfos`（文言・スクリプト名）に1行ずつ足し、呼ぶ所で `KillPlayer` を呼ぶ。
   - とげ: 溝の底へ落ちたら（`UpdateTutorialGuide`）とげ扱い → 溝の手前から復活。落下（y ≤ -400）: 以前は即ゲームオーバー → ライフを1つ失ってスタートから。
   - やられると 1.2 秒動けず（建築・編集・タイマーも止まる）、その後に復活。ライフ 0 なら待ち時間の後にゲームオーバー（通常は GameOverScene、エディタは重ね表示）。時間切れは従来どおり即ゲームオーバー。
2. **ライフ制**: 既定 3。**StageEditer の Inspector 窓（Hierarchy で StageManager 選択）の Timer の下に「Lives」欄**（Life Stock / Now: n / ReStart Stage / Save Settings）と「死因表示 / 待ち時間 (Before-After 撮影用)」チェックを追加（`StageEditorController::DrawStageManagerInspector`）。
   Save で `GameSceneDebugSettings.txt` の `LifeStock`。フリービルドは使わない（`UsesLives`）。
   旧来の `GameScene::DrawCreateStageDebugWindow`（CreateStage 窓）にも同じ項目を残してある（`m_isStageEditorEditor=false` の通常 Debug/Develop プレイ時にしか出ないため。**Debug/Develop の既定起動はエディタ＝Inspector 側が正**）。
2-1. **Shift+F11 で GameView 最大化を元に戻せない不具合を修正**（2026-09-14 依頼者報告）:
   `HandleShortcuts` の F11 判定が `DrawSceneViewPanel` 内から呼ばれており、GameView 最大化中は SceneView が描画されず(`rect.w<1`)呼ばれない → 戻すキーが効かなかった。
   `StageEditorController::Draw` 冒頭(パネル描画より前)で毎フレーム独立に判定するよう移動。ボタン(Restore Shift+F11)は元から機能していた。
3. **HUD**: 左上にハート（失った分は暗く、やられた直後は失ったハートが点滅）。中央上寄り（高さ 30%）に赤い帯で死因を Large フォントで 2.4 秒表示。
4. **B3 Before/After**: ゲームシーン窓のチェック「Death Feedback (Before/After)」とスクリプト `DEATH_FEEDBACK 0|1`（OFF = 従来どおり表示も待ち時間も無くその場で戻る。保存しない）。
5. **スクリプト追加**: `LIFE_STOCK n` / `KILL_PLAYER spike|fall` / `ASSERT_LIVES n` / `ASSERT_GAME_STATE playing|clear|gameover`。回帰テスト `LIVES_AND_DEATH`（EditorScript）。

主な変更ファイル: `scene/GameScene.{h,cpp}`、`scene/StageEditorController.cpp`（Inspector の Lives 欄、F11 最大化トグルの移動）、`system/ImGuiSystem.cpp`（漢字 串刺死落下、Large に日本語）、`EditorScript.txt`。

## 2. 検証（最終: 2026-09-14 深夜）

- Debug / Develop / Release x64 ビルド成功（通常の出力先）。
- `EditorScript.txt` **43/43 PASS**（Debug・Develop、`LIVES_AND_DEATH` を含む）、`DebugScript.txt` **218/218 Finished**（Develop）。
- 本番ステージで溝へ落とすスクショ（`debug_output/death_spike.png`）: 死因の文字が化けずに出る・ハート 2+点滅1 を確認。
- Inspector(StageManager) の Lives 欄・死因表示チェックのスクショ確認済み（`debug_output/inspector_lives.png`、gitignore 対象で未コミット）。
- `EDITOR_MAXIMIZE GameView` → `ASSERT_PANEL_MAXIMIZED GameView` PASS（レイアウトは正しく切り替わる）。
  **ただし Shift+F11 の実際のキー入力そのものは自動化できていない**（DebugScript/EditorScript は C++ 関数を直接呼ぶ方式で、ImGui へのキー入力イベント注入は無い）。修正はコード読解で原因確定済み（`HandleShortcuts` が `DrawSceneViewPanel` 内呼び出しのため GameView 最大化中は実行されなかった → `Draw()` 冒頭の毎フレーム独立判定へ移動）。**依頼者に実機で GameView 最大化 → Shift+F11 で戻るかの一度だけの確認をお願いする**。
- ローカルファイルのハッシュ一致を確認済み。`DebugBootScene.txt` なし、`DebugScript.txt` は元のまま。`imgui.ini` は前回セッションのテストで動いた窓位置のまま(ローカルファイルにつき無視して良い)。
- **未確認**: 依頼者の実機での見え方（文言・位置・待ち時間 1.2 秒の長さ）、落下の文言のスクショ、Shift+F11 の実キー確認（上記）。

### 自走テストの実行方法（要点）

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1` **だけ**立てる。結果は `debug_output/stage_editor_selftest.txt`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`、`TPS_ENABLE_DEBUG_SCRIPT=1`。終わったら `DebugBootScene.txt` を削除。`DebugScript.txt` を差し替えたら必ず戻す。状態は `debug_output/debug_script_status.txt`。
- 本番ステージで確認する時は `TPS_SCRIPT_USE_STAGE_LAYOUT=1`（既定は旧レイアウト `TestStageLayout.txt`）。高台へは `TELEPORT` を使う。
- `Finished` でプロセスを終了（自動では閉じない）。`WAIT` はミリ秒。`CAMERA_PITCH` は正の値で上を向く。
- **ゲーム窓が他の窓に隠れると Present(vsync) がほぼ進まずスクリプトが止まる** → 起動直後に `SetWindowPos(HWND_TOPMOST, SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE)`（フォーカスは奪わない）。
- スクショ（`SCREENSHOT` / `EDITOR_SCREENSHOT`）は時間に依存するものは1回の起動で1枚。エディタの GameView 最大化時は (8,128)-(1592,892) を切り抜くと GameView だけになる。
- PowerShell 5.1 は BOM 無しの .ps1 を ANSI で読む → **.ps1 は ASCII で書く**（日本語パスは `[char]0x5C31` などで組み立てる）。MSBuild と `Remove-Item` を1コマンドに書くと保護判定で弾かれる。
- **ゲームが起動中（LNK1168）でも `/p:OutDir=` で別フォルダへビルドしない**。依頼者に閉じてもらい、通常の出力先でビルドして exe の時刻を確かめる。
- `ASSERT_MIN_FPS 40` は PC の状態で約 30 FPS に落ちて FAIL することがある。テスト中に並行してビルドしない。落ちたら再実行して確かめる。
- Python は無い。PDF は WinRT（`Windows.Data.Pdf`）で PNG にできる。pptx は PowerPoint の COM（読み取り専用で開く）でテキストとスライド画像を書き出せる。

## 3. 9/20 までの計画（依頼者と合意済み、2026-09-14）

目的: 動画（`Downloads\作品紹介動画.mp4`、46秒）と資料（`就職作品資料説明_ver1.2`）を 9/20 までに更新する。今の動画は「1区画 = 1ピラー」になっておらず、3と4のテロップが同時に出る・置けない（赤）の瞬間が無い・応用の場面が無い、が問題。

依頼者の決定:
- ステージは**チュートリアル1本**で基礎を伝える構成にする（応用ステージは時間が足りないので今回はしない）。
- ライフ 0 → ゲームオーバー画面。死ぬ条件は今はとげ・落下だが、**後日増える前提**で作る（§1-1 の形）。
- **各ゾーンの中身は依頼者が考え、それらをつなぐのを Claude が担当**する。
- 影は**キャラそのものの影（丸影ではない）と建築の影**＝シャドウマップ。
- B3（新機能の Before/After 切り替え）は必須。

| 日 | 内容 |
|---|---|
| 9/14 | ライフ・死亡処理・死因表示・B3（済み、実機確認待ち） |
| 9/15 | リスポーン範囲（Pos/Scale を変えられる空オブジェクト）とリスポーン場所。エディタのマーカー種別追加と保存（StageLayout はマーカーを保存していない点も対応）。`kTutorialTrenchRetryPosition` を置き換える |
| 9/16 | リスポーン演出（キャラ中心にカメラフォーカス・2秒無敵・点滅。無敵はとげのみ、落下は対象外）。シャドウマップ着手（**設計は [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md) に完成済み**。§9 の順に段階ごとに確認） |
| 9/17 | シャドウマップ仕上げ（キャラ・建築）。ライティング仕様書 §8 の禁止事項を守る |
| 9/18 | ゾーンをつなぐ（依頼者のゾーン案を 9/17 までにもらう）、空、通しテスト |
| 9/19 | 依頼者の実機確認 → 録画（Release）・資料スクショ差し替え・資料の文言修正 |
| 9/20 | 予備 |

空の案（依頼者の返事待ち）: ①明るい昼のグラデーション（推奨）②夕方 ③訓練施設（ホログラム）風。今は `system/renderer.cpp:334` の単色クリア (0.10,0.18,0.55) で、シェーダーの `kSkyColor`（0.45,0.54,0.66）と合っていない。どの案でも両方を揃える。

## 4. 未解決の問題

1. **§1 の依頼者の実機確認が未実施**。
2. 資料の文言修正の案（`就職作品資料説明_ver1.2.pptx` に対して）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目の吹き出し「カメラが向かないないと」（「ない」が重複）、5枚目「見て頂きたい/ご覧頂きたい」→「見ていただきたい/ご覧いただきたい」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。9/19 にスクショ差し替えと一緒に行う。
3. ポーズ/設定画面の文字は拡大描画のままでにじむ（HUD フォントへ切り替えれば直る）。
4. Play→Stop ログ（`[一時診断]`）が Release でも動く → Debug/Develop 限定にする。
5. 以前からの課題: 当たり判定（40）と見た目（55）の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／
   StageLayout に marker と `isEditable` を保存していない（9/15 で marker は対応）／旧 `StageEditerScene` が残っている／建築・編集をゾーンごとにロックしていない／Debug の建築プレビュー中は約33 FPS。
6. `BuildingManager::DestroyLastPlacedPiece` は呼び出し元が無い（残してある）。

## 5. 次に行う作業

1. 依頼者に §1 の実機確認をしてもらう（exe の更新時刻が 9/14 1:56 以降か確かめる）。OK ならコミット（ローカルファイルは含めない）。push は依頼者に確認。
2. 9/15 分（リスポーン範囲・場所）に着手。着手前に確認: 範囲に入った時点で「最後に入ったリスポーン範囲の場所」から復活でよいか。
3. 空の案の返事を受けて 9/18 に反映。

## 6. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認する）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は 43/43）、`DebugScript.txt` が最後まで Finished（今は 218/218）。
- 新しい回帰テストは「修正前に FAIL することを確認済み」。PASS してもスクショで見た目を確認する。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

---

## 7. 【標準】Play→Stop ログから原因を探る方法

見た目・挙動の不具合は、推測で直さず、依頼者の実プレイのログから数値で原因を確定してから直す。

1. 依頼者にエディタで Play → 症状を出す → Stop →「Stopしました」と伝えてもらう。`debug_output/camera_probe_log.txt` に1フレーム1行で出る
   （player 座標、pivotY/lag、cam 座標、yaw・pitch、arm/target、hit、階段、rectHit、dt、build/mode/edit、pieces/playerPieces、preview）。**受け取ったらすぐスクラッチに控える**。
2. 動画があれば ffmpeg でコンタクトシートを作り、時刻とログを突き合わせる（CLAUDE.md §4.1）。
3. 症状のフレームを幾何計算・集計で特定する（カメラの forward = (sinY·cosP, sinP, cosY·cosP)）。
4. ログと同じ状況を再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショで確認。
5. ログに必要な値が無いときは推測で補わず、項目を足して取り直す（`StageEditorController::Update` の記録部分）。
