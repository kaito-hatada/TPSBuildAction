# HANDOFF

更新日: 2026-10-20

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- **今の作業: 審査会（10月）の企業様フィードバックの改善**。1つ目の「チュートリアルを移動・建築・編集の3ステージに分ける」を実装した（[docs/チュートリアル3分割_仕様書.md](docs/チュートリアル3分割_仕様書.md)）。ほかの指摘（編集の仕組み・できない理由のフィードバック・カメラの誘導・迫る壁の見直し・マウスホイール・CR_EX の意図の伝え方）は仕様書 §10 にまとめてあり、これから1つずつ仕様にする。
- 参考資料: `docs/` のチュートリアル実装仕様書 / シャドウマップ仕様書（シェーダーを触る前に必ず読む）/ カメラ仕様書 / TCP検証サーバ仕様書 / Fortnite_プレイヤー視点分析書（§12.4 の訂正を優先）。

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは絶対パスで Claude のフォルダを指す**。
- 始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 終わり: `claude-work` にコミット → **依頼者の OK** → 依頼者のフォルダで `git merge --ff-only claude-work` → push も OK を待つ。
- **現在: `hatada` = `a730c81`。`claude-work` はその先に3分割の仕様書・実装のコミットがある（依頼者のフォルダへの取り込みは OK 待ち）。push もまだ（依頼者の OK 待ち）**。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、`TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`（調整中）、`assets/animation/custom/BuildSwing.clip.txt`（調整中）、`assets/texture/Title_BG.png.png`、`DebugBootScene.txt` / `DebugStage.txt`（無害）。
  - **例外**: 10/4 に依頼者の許可を得て、`TutorialStageLayout.objects.txt` の **CR_B の1行だけ** Claude が書き換えた（`mode=Cycle`・`openHold=4`。未コミットのまま。ほかの行は依頼者の調整のまま）。
- 依頼者はクリップ（`*.clip.txt`）を Animation Editor で自分で調整する。書き換える時は先に依頼者の版を読む。

---

## 1. 今回実装した内容

### チュートリアルを移動・建築・編集の3ステージに分けた（10/20。取り込み前）
- 仕様: [docs/チュートリアル3分割_仕様書.md](docs/チュートリアル3分割_仕様書.md)（依頼者確定）。配置図 `docs/images/チュートリアル3分割_配置案.png`。
- `StageId::Tutorial1/2/3`、レイアウト `Tutorial1Layout.txt` / `.objects.txt` など。依頼者の 10/20 時点の `TutorialStageLayout.txt` を `tools/split_tutorial_layout.ps1` で座標そのまま切り出した（切り口に灰色の壁、チュートリアル2 の着地点の西の端の編集壁は普通の壁に）。**作った後は依頼者が調整するファイル**。
- クリア画面に「次のステージへ（次のステージ名）」（1 → 2 → 3 → ステージ1。`TryGetNextStageId()`）。最初から選んだ状態で Enter 1回。
- ステージセレクト: チュートリアル1〜3・ステージ1・プロトタイプ・フリービルドの6つ（通しの `Tutorial` は外した）。**チュートリアル2・3 は鍵**（3 をクリアすると `PlayerProgress.txt` に `TutorialCompleted 1` を保存して開く）。記録はゲームシーン窓の「チュートリアルの記録を消す」で消せる（審査会で次の人に遊んでもらう時）。
- 各チュートリアルの最初に「チュートリアルN　〇〇」＋覚えることの文（`TX_TITLE` / `TX_DESC`。文は仮で、実機確認で依頼者が見る）。開始のカメラ演出は 1 がゴール、2 が迫る壁B の方向、3 が最初の編集壁（2・3 はゴールが壁の陰で見えないため）。
- 台本: `ASSERT_STAGE_UNLOCKED` / `ASSERT_NEXT_STAGE` / `PROGRESS_RESET` / `PROGRESS_RELOAD` / `ASSERT_LIVES_FULL`。台本・レイアウトの環境変数の `%STAGE%` は今のステージ名に置き換わる。`run_test.ps1 -AutoNextStage`（`TPS_AUTO_NEXT_STAGE=1`）でクリア画面の「次のステージへ」を自動で決定。自走検証の記録は `debug_output/PlayerProgress.txt`。

### それ以前（10/3〜10/4。取り込み済み）
- ステージ1 の仕上げ（迫る壁を Cycle・外周の壁とガラス）、当たり判定の高さ3段。詳細は `CLAUDE.md` §3・§3.1。

### 検証用の道具（Debug/Develop のみ）
- 台本: `BODY_SHAPE …` / `BODY_SHAPE restore` / `ASSERT_WALL_PUSH` / `GLASS_ALPHA` / `ASSERT_GLASS_PIECES` / `SELECT_PATTERN floor_keep_N`。`TRACK_ASSERT` 失敗時は `debug_output/track_last_fail.txt` に全フレームの位置。
- 遠隔: `GET INBOUNDS`（今の位置が見えない壁の内側か）。

---

## 2. 現在正常に動作している内容

- チュートリアル1〜3 の通しプレイと、1 → 2 → 3 → ステージ1 と続けて進む流れ・2・3 の鍵（自動テストで確認。見た目と操作感は依頼者の実機確認待ち）。
- 通しのチュートリアル（一覧からは外した）・ステージ1・プロトタイプの通しプレイ（移動・ジャンプ・建築・編集・迫る壁・とげ・落下・復活・ステージ外の制御・ゴール）。
- ステージ1: ステージセレクト → クリア。迫る壁は来る前から動く。外へ出られない（外周の壁＋見えない壁）。スタートからゴールがガラス越しに見える。
- ステージエディタ（開く・編集・ガラスの切り替え・Apply・Play）、Animation Editor、遠隔検証サーバ、Y Bot のアニメ一式（建築・編集の構え含む）。

---

## 3. 主な変更ファイル（10/20 チュートリアル3分割）

| ファイル | 内容 |
|---|---|
| `scene/StageSelection.h` | `StageId::Tutorial1/2/3`・`GetStageDebugName` / `TryParseStageDebugName` / `GetStageDisplayName`・`TryGetNextStageId`・`IsStageUnlocked`・クリア画面から続けて始めた印 |
| `system/PlayerProgress.*`（新規） | チュートリアルの記録（`PlayerProgress.txt`。自走検証は `debug_output/`） |
| `scene/GameClearScene.*` | 「次のステージへ」・自走検証の自動決定（`TPS_AUTO_NEXT_STAGE`） |
| `scene/StageSelectScene.*` | 6つの並び・2・3 の鍵（図形の鍵の印・説明の下の文・決定で BuildDenied の音） |
| `scene/GameScene/GameScene*.cpp/h` | ステージの設定3つ・3 のクリアで記録・クリアしたステージをクリア画面へ渡す・`%STAGE%`・台本コマンド・記録を消すボタン |
| `scene/StageEditor/StageEditorInternal.h` / `StageEditorPanels.cpp` | エディタのステージ選びに3つ |
| `Tutorial{1,2,3}Layout*.txt` / `tests/Tutorial{1,2,3}Layout*.txt` | 切り出したステージ（ルート＝依頼者が調整する版、`tests/`＝固定した写し） |
| `Tutorial{1,2,3}PlaythroughScript.txt` / `TutorialChain_*.txt` | 新しいテスト4本 |
| `tools/split_tutorial_layout.ps1`（新規）/ `run_test.ps1`（`-AutoNextStage`）/ `run_all_tests.ps1`（13本） | |
| `docs/チュートリアル3分割_仕様書.md` / `docs/images/チュートリアル3分割_配置案.png` / `CLAUDE.md` §3.1・§4 | |

---
## 4. 実施済みのビルド・テスト・検証

- ビルド: Debug / Develop / Release x64 成功（10/20、チュートリアル3分割の後）。
- **回帰テスト13本すべて通過**（Develop・10/20）: DebugScript 715・TutorialScript 441・TutorialPlaythrough 245・Prototype 30・TutorialEditor 318（14 PASS）・EditorScript 2615（83 PASS）・Stage1Playthrough 188・Stage1Editor 135（5 PASS）・Stage1SavedReload 37・**Tutorial1Playthrough 48・Tutorial2Playthrough 156・Tutorial3Playthrough 133・TutorialChain（最後のステージ1 の台本 13 行まで）**。
- 見た目: 3つのチュートリアルの開始時（文とカメラ演出）を撮影して確認（`debug_output/tut1_intro.png` など）。チュートリアル2・3 はゴールが見えなかったので、カメラの見る先を変えた（仕様書 §2.2）。
- ステージセレクトの鍵の印・クリア画面の「次のステージへ」は撮影できていない（台本は GameScene の中だけで動くため）。依頼者の実機確認で見てもらう。

---

## 5. 未解決の問題

1. **依頼者の実機確認待ち（チュートリアル3分割）**: 表示する文の言い回し／ステージセレクトの鍵の見た目／クリア画面の「次のステージへ」／チュートリアル2・3 の開始のカメラの見る先／切り口の壁の見え方。
2. 依頼者の実機確認待ち（10/4 から）: 当たり判定の3段（`Fit To Model` を使うか）／ガラスの濃さ／迫る壁の開いて待つ時間／外周の壁の見え方。
3. **TutorialScript の `ASSERT_GAME_FPS 45` はこの PC の負荷で落ちることがある**（流し直すと通る。10/20 は通過）。
4. `BuildSwing.clip.txt`（依頼者が調整中・未コミット）は今は使っていない。残すか消すか依頼者に確認。
5. 依頼者の `TutorialStageLayout*.txt`（未コミット）は通しのチュートリアル用に残る。**これからの調整は `Tutorial1〜3Layout*.txt` の方**で行う（通しの方を直しても3つには反映されない）。
6. 以前からの課題: 設計勉強資料のパス表記が古い／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。分析書 §8 の未実装の演出。

---

## 6. 次に行う作業

1. 依頼者の実機確認の結果を反映する（§5-1）。OK なら依頼者のフォルダで `git merge --ff-only claude-work`（依頼者のビルド中は行わない）、push も OK を待つ。
2. 審査会フィードバックの残り（仕様書 §10）を1つずつ仕様にして実装: 編集の仕組みの見直し・できない理由のフィードバック・カメラの俯瞰とゴール/ルートへの誘導・迫る壁の見直し（1枚 → 2枚、挟み方）・建築の切り替えをマウスホイール・`CR_EX`（迫る壁B のヒント）の意図の伝え方。
3. ステージの配置を変えたら `tests/` の写し・通しの台本・行数（`ASSERT_LAYOUT_LINES`）も一緒に直す。3分割のステージは `tests/Tutorial*Layout*.txt` と `Tutorial*PlaythroughScript.txt`。
4. ステージ設計の決まり: **初見殺しにしない**（危険は来る前から動かす・外で見てから入れる）／区間ごとに2〜3マスの余裕・曲がり角で次を見せる。

### 検証のコツ
- 遠隔: `tools/tps.ps1 -Start -Config Develop -Stage Stage1 -UseStageLayout -LayoutFile tests/Stage1Layout.txt`。`-StopGame` は依頼者のゲームも閉じるので使わない（`TPSBuildAction_claude` の exe だけ止める）。遠隔の `WAIT_CRUSHER` / `WAIT_POS` は満たされないと返らないので、確かめ事は台本ファイル＋`run_test.ps1` の方が確実。
- 台本の `WALK` はカメラの向き基準。待った後に歩く時は `CAMERA_YAW` → `CAMERA_SNAP` で合わせ直す。
- 迫る壁: 閉じている最中に `CRUSHER_FORCE_PHASE … OpenHold` にすると板が閉じた位置のまま止まる。開かせたい時は `OBJ_SET <名前> openHold 100` → `WAIT_CRUSHER <名前> OpenHold`。
- `ASSERT_PLAYER_Y` はエディタ専用。ゲーム側は `ASSERT_POS_RANGE y …`。
- ゴールに着くと操作が止まるので、ゴールまで歩く台本は `WAIT_POS` ではなく `WAIT_GAME_STATE clear` で待つ。
- 動画は ffmpeg（`CLAUDE.md` §4.1）。Blender 5.2（`C:\Program Files\Blender Foundation\Blender 5.2\blender.exe -b --python`）。Python は Blender の中のものだけ。
- クリップの骨の軸: 背骨 X- = 前へ倒す / 腕 X+ = 横へ開く・右腕 Z+ = 後ろへ / 太もも X- = 前へ / 膝 X+ = 曲げる。FBX の ZXY オイラー (x,y,z) → ゲーム (-x,-y,+z)。

---
## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（C++ を変えた時）。
- **回帰テスト13本が全件通過**（`tools/run_all_tests.ps1 -Config Develop`。依頼者のゲームを閉じた状態で）。新しい確認には逆の期待値（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` で実際に動かす。
- テストが落ちた時は「今回の変更が原因か」を切り分ける（流し直す・変更を戻して流す）。環境要因なら根拠を添えて報告する。
- 不具合は**先に再現**してから直す。見た目の修正は撮影で前後を確かめる。
- 新規 C++ ファイルは UTF-8 BOM 付き・CRLF。CP932 のファイル（`renderer.*` など）はバイト単位で編集。新規ファイルは `.vcxproj` と `.vcxproj.filters` の両方に登録。
- 依頼者のフォルダは変えない（取り込み・push・依頼者のファイルの書き換えは OK をもらってから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。

---

## 8. リポジトリ外の成果物・素材

| 場所 | 内容 |
|---|---|
| `C:\Users\kaito\Downloads\Fortnite   2026-09-29 23-30-36.mp4` / `23-45-54.mp4` | Fortnite 動画1（プレイヤー視点）・動画2（ドローン 0.5倍速） |
| `C:\Users\kaito\Videos\Captures\編集済み\TPSBuildAction_紹介動画.mp4` | 紹介動画 A案（同フォルダに B案・字幕） |
| `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx` | 説明資料（4つのピラー） |
| `C:\Users\kaito\Videos\Captures\TPSBuildAction 2026-10-04 11-21-27.mp4` | 依頼者の報告動画（ステージ1 の橋の下へ入れた件。解決済み） |
| `debug_output/`（Claude のフォルダ） | 送付した写真（`glass_alpha_compare.png`・`glass6_views.png`・`stage1_map_*.png`・`bands_compare.png` 等）、外周の壁を求めた作業用 `perimeter_walls.ps1` |
