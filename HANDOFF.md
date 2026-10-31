# HANDOFF

更新日: 2026-10-31

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。報告には「実機確認」の手順を付ける。
- **今の状況**: 第2回審査会と相互評価（10/31 提出）向けに、ゲームの修正・資料 `ver2.5`・動画 `ver2.3` まで作り終えた。提出物の最後の確認は依頼者が行っている。次は提出後の作業。

## 作業フォルダ（詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは絶対パスで Claude のフォルダを指す**。
- 始め: Claude のフォルダで `git merge hatada` → 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 終わり: `claude-work` にコミット → **依頼者の OK** → 依頼者のフォルダで `git merge --ff-only claude-work` → push も OK を待つ。取り込む前に `cl.exe` / `link.exe` が動いていないこと、未コミットのファイルと重ならないことを確かめる（`MSBuild` は VS の待機プロセスのことがある）。
- **現在**: `origin/hatada` = `13a29e1`（全テスト通過後に push 済み）。`claude-work` はその先にこの HANDOFF の更新だけがある。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、`Tutorial2Layout*.txt`（調整中）、`TutorialStageLayout*.txt` / `.hierarchy.txt`、`assets/animation/custom/BuildSwing.clip.txt`、`assets/texture/Title_BG.png.png`、`Stage1Layout_old*.txt`、`DebugBootScene.txt` / `DebugStage.txt`。

---

## 1. 今回実装した内容（10/25〜10/31。すべて `hatada` に取り込み・push 済み）

- **クリア画面**: 画面を切り替えず重ねる（帯・ステージ名・残りハート・メニュー）。`GameClearScene` は削除。合成した仮の音 `se_stage_clear.wav`。
- **フェード**: ロードの前後（全部読み込んでから暗くする。`SceneManager::PrepareScene`）、ステージセレクト・タイトルのフェードイン、エディタでも。
- **雲の上のステージ**: チュートリアルとステージ1 は地面を描かず、下の雲海と空の雲（`shader/skyPS.hlsl`。ノイズは起動時に画像へ焼く）。
- **文字の帯**: 斜めの紺色の帯（`DrawHudTextPlate`）。テキスト UI・GOAL・OK！・死因と警告。
- **迫る壁**: 板の奥の面は動かず前の面だけ伸びる（`PlateDepth`）。後ろの隙間に入れない。
- **編集の練習**: 黄色いマスは F で編集を始めた時点で出す。扉の行は通れる穴なら形を問わず完了（`done=open:<目印>`）。選んでも黄色のまま・日陰でも光る。
- **チュートリアル3**: 3マス幅のまっすぐな通路（木目は真ん中の列に1枚ずつ）。スタートを1マス前へ。
- **ステージ1**: 作り直し（4区間）。区間2 の最初の列の壁の禁止をやめた（`NB_S2` 削除。高い所の禁止は穴全体）。区間1 の文は「左右の迫る壁を、壁1枚ずつで止めよう」。
- **もう一度遊ぶ時**: 編集した壁・床を最初の形へ戻す（クリア画面の「もう一度」とポーズのやり直し）。
- **エディタの Pause 中**: HUD とテキストを隠す（選んで調整中のテキストだけ出す）。
- **テスト**: `run_all_tests.ps1` に `-Tags` / `-Only` / `-List` と秒数の記録。

---

## 2. 現在正常に動作している内容

- チュートリアル1〜3 とステージ1 の通しプレイ、1 → 2 → 3 → ステージ1 と続けて進む流れ（ゲーム・エディタ）。
- 建築・編集・迫る壁・とげ・落下・復活・ステージ外の制御・ゴール・クリア画面・フェード・やることリスト。
- ステージエディタ、Animation Editor、遠隔検証サーバ、DebugScript の自走検証。

---

## 3. 主な変更ファイル

| ファイル | 内容 |
|---|---|
| `scene/GameScene/GameScenePlay.cpp` / `GameSceneDraw.cpp` | クリア画面・フェード・もう一度・Pause 中の HUD |
| `scene/GameScene/GameSceneLesson.cpp` / `GameSceneStageObjects.cpp` / `GameSceneStageLayout.cpp` | `open:` の条件・黄色いマス・`PlateDepth`・帯・読み込み時の形の控え |
| `system/Scene/SceneManager.*` / `scene/LoadingScene.*` | フェード・先に読み込む |
| `system/SkyRenderer.*` / `shader/skyPS.hlsl` / `Component/Renderer/GroundRenderComponent.*` | 雲・地面を描かない |
| `system/SceneBackground.h` / `Component/Building/BuildingPieceComponent.cpp` / `system/BoxDrawer.*` | 帯・黄色いマス |
| `Tutorial3Layout*` / `Stage1Layout*`（ルートと `tests/`）/ `tools/build_stage1.ps1` / `build_t3_width3.ps1` | ステージ |
| `ClearScreenScript.txt` / `CrusherBacksScript.txt` / `LessonEditScript.txt` / `Stage1AnswersScript.txt` / `tools/run_all_tests.ps1` | テスト |
| `docs/クリア画面とフェード_仕様書.md` / `docs/応用ステージ_仕様書.md` / `docs/練習場と編集の直し_仕様書.md` | 仕様 |

---

## 4. 実施済みのビルド・テスト・検証

- `13a29e1` で Debug / Develop / Release x64 ビルド成功、**全テスト27本通過**（18.6 分。10/31）。
- 画面は撮影で確認。音（`se_stage_clear.wav`・動画の早送り部分）は Claude には聞けないので依頼者の確認頼み。

---

## 5. 未解決の問題

1. **`se_stage_clear.wav` と やることリストの音は合成した仮の音**。
2. `CrusherHint` の最後の確認（時間で測る）が全テストの中で1回だけ落ちたことがある（単独の流し直しでは通る）。`TutorialScript` の `ASSERT_GAME_FPS 45` も PC の負荷で落ちることがある。
3. 依頼者の `TutorialStageLayout*.txt` は通しのチュートリアル用。実際の調整は `Tutorial1〜3Layout*.txt` で行う。`tests/TutorialStageLayout*` の古い写しは CR_B・CR_EX の後ろが開いている（ステージセレクトに出ないので未修正）。
4. ポーズの「やり直し」は依頼なしで「もう一度」と同じにした（自分で建てた物も消える）。実機で未確認。
5. 以前からの課題: 階段の継ぎ目のうねり／ツールバーが幅1280pxで切れる／体の半径より狭い隙間をすり抜けることがある／`BuildSwing.clip.txt` を残すか未定。

---

## 6. 次に行う作業

1. **提出後: 世界観と素材の方針を決める**（地面・壁・UI・音。依頼者が希望。`skyPS.hlsl` の定数で雰囲気を変えられる）。
2. **実機確認チェックリストを読む**: https://claude.ai/artifact/DBvfRf8BcD22QQcmBTJmN5（`ArtifactData` で `checks` / `groupNotes`。依頼者が書いたと言ったら読んで直す）。
3. **長押しの連続建築の手触りを依頼者に確かめてもらう**（`claude-work` に実装済み。緑のプレビューが出るたびに続けて置く。`GameSceneBuild.cpp` の `kBuildHoldFirstDelaySeconds` 0.18秒 / `kBuildHoldRepeatSeconds` 0.10秒。テスト `BuildHold`）。OK が出たら `CLAUDE.md` §3 に仕様を足す。お手本プレイは入れるか未定。

### 検証のコツ
- テストはふだん関係する分だけ（`-Tags` / `-Only`）。全部流すのは push の前と大きな変更の後だけ。
- 台本の `WALK` はカメラの向き基準。`ASSERT_PLAYER_Y` はエディタ専用（ゲームは `ASSERT_POS_RANGE y …`）。ゴールは `WAIT_GAME_STATE clear` で待つ。
- 依頼者のゲームを閉じない（`tools/tps.ps1 -StopGame` は使わない）。PowerShell の補助関数に `R` と `Rp` は使わない（別名とぶつかる）。
- 動画は ffmpeg（`CLAUDE.md` §4.1）。ウィンドウの録画は `gdigrab`（`title=TPSBuildAction`）。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで関係するテストが通る（修正の途中は Develop のみ。取り込みの前に Debug / Release も）。push の前は全テスト。
- 新しい確認には逆の期待値（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` で動かす。不具合は**先に再現**してから直す。見た目の修正は撮影で確かめる。
- テストが落ちたら今回の変更が原因か切り分けて、正直に報告する。
- 新規 C++ は UTF-8 BOM 付き・`.vcxproj` と `.filters` に登録。CP932 のファイルはバイト単位で編集。
- 依頼者のフォルダは変えない（取り込み・push・依頼者のファイルの書き換えは OK をもらってから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。

---

## 8. リポジトリ外の成果物（`...\就職関連フォルダ\就職作品資料\`）

| 場所 | 内容 |
|---|---|
| `就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.5.pptx` / `.pdf` | 提出用の資料（18ページ。10/31 に依頼者も編集） |
| `就職作品動画\作品紹介動画_ver2.3.mp4` | 提出用の動画（2分。ver2.0〜2.2 は前の版） |
| `ショートカット\AT13A_26_畑田櫂杜.url` | 相互評価のフォルダへ上げる URL のショートカット |