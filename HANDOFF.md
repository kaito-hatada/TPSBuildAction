# HANDOFF

更新日: 2026-09-24（scene フォルダ整理と StageEditor 分割まで）

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- 参考: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md)（§13 調整箇所、§16 実装で決まったこと）/ [docs/チュートリアルステージ_配置図.html](docs/チュートリアルステージ_配置図.html) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレント（Bash の初期位置）は依頼者のフォルダ。**コマンドは必ず絶対パス（`git -C <TPSBuildAction_claude>` 等）で Claude のフォルダを指す**。
- 作業の始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` を写す（テストは依頼者の今の設定が前提。コミットしない）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work` → push も確認してから。
- **現在: `claude-work` = 遠隔検証サーバまで。`hatada` は `16ebe1a`（仕様書まで）。** `origin/hatada` は `d1ebf26` まで。**未 push が13件以上**。
- 依頼者のフォルダの未コミットの変更（触らない・コミットしない）: 設定ファイル4つ、`imgui.ini`、調整中の `TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`、`assets/texture/Title_BG.png.png`（タイトル画像の元。もう不要なので依頼者が消してよい）。

## 0. 遠隔検証サーバ（9/21。`claude-work` の `b39e146`。スケジュール①）

ゲームを起動したまま TCP で1行送って1行返す経路。**Claude の検証が「起動し直して30〜60秒」から「1〜2秒」になる。**
仕様と実装結果・使い方は [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md)（§13 に確認済みの応答一覧）。

- 新規: `system/RemoteControlServer.{h,cpp}`（受信スレッド1本＋キュー。ゲームのデータはゲームスレッドからのみ触る）、`scene/GameSceneRemoteControl.cpp`（コマンドの橋渡し）、`tools/tps.ps1`（送信用）、`tools/EmptyScript.txt`。
- コマンド: `PING` / `GET POS|GRID|FPS|STATE|CAM|ANIM|CLIPS` / `EXEC <台本の1行>` / `KEY` `KEYDOWN` `KEYUP` `MOUSE` `CLICK` / `SHOT` `SHOT SEQ` / `ANIM <状態>` / `LOG ANIM on|off` / `QUIT`。
- `EXEC` は既存の `ExecuteDebugScriptLine` をそのまま呼ぶので、**台本の40種以上のコマンドが無改造で使える**。ASSERT 失敗は `NG <理由>` で返る。
- 入力注入は `CDirectInput::GetKeyBuffer()` / `GetMouseState()` の**自走起動時の分岐に足しただけ**。OS のキー入力は出さない＝依頼者の他のアプリは操作しない。
- 安全ゲート4重（`#if GAME_ENABLE_DEBUG_TOOLS` / `TPS_ENABLE_REMOTE=1` / `127.0.0.1` 限定 / 同時1接続）。**Release の exe に `RemoteControlServer` 等の文字列が無いことを確認済み**。環境変数なしでは窓口が開かないことも確認済み。
- アニメーション: `LOG ANIM` の記録で `Idle → WalkStart → Walk → WalkStop → Jump → Climb` を取得（遷移の飛びを目視なしで判定できる）。`SHOT SEQ 0.05 6` のコマ送り画像も確認済み。
- **`SET`（デバッグ設定のその場変更）は今回の範囲外**（依頼者確定）。必要になったら仕様書 §5-4 の通りに足す。


## 0.1 GameScene のファイル分け（9/23。`claude-work` の `e418d74`。スケジュール②）

`scene/GameScene.cpp` 8621行 → **役割ごとに8ファイル**へ分けた。**純粋な移動**で、処理の中身・関数の順番・`GameScene.h` は変えていない。
分け方・各ファイルの中身・依存関係は [docs/GameScene_ファイル分け.md](docs/GameScene_ファイル分け.md)。

- `GameScene.cpp` 1075行（生成と毎フレームの入口）/ `GameSceneBuild.cpp` 1393（建築）/ `GameScenePlay.cpp` 989（進行・死亡復活・ポーズ操作）/ `GameSceneEdit.cpp` 498（3x3編集）/ `GameSceneStageLayout.cpp` 202（保存読込）/ `GameSceneDebugScript.cpp` 1940（台本。全体が `#if GAME_ENABLE_DEBUG_UI`）/ `GameSceneDraw.cpp` 1390（描画とゲームUI）/ `GameSceneDebugUI.cpp` 840（ImGui）。既存の `GameSceneStageObjects.cpp` `GameSceneRemoteControl.cpp` はそのまま。
- **`scene/GameSceneInternal.h`（新規）**: 無名 namespace にあった共通の定数・補助関数を `namespace GameSceneInternal` へ集約。各ファイルは `#include "scene/GameSceneInternal.h"` と `using namespace GameSceneInternal;` を書く。**このヘッダは `scene/GameScene*.cpp` からだけ読む。**
- 切る位置は **`#if GAME_ENABLE_*` の範囲をまたがない**ようにしてある。
- 確認: Debug/Develop/Release ビルド成功、回帰テスト6本全件通過（分割前と同じ結果）、**分割前後の非空行を突き合わせて中身が落ちていないことを確認**（差分は構造の行と `inline` を付けた11行だけ）。


## 0.2 ステージ進捗バー（9/23。`claude-work` の `7e898ab`。スケジュール③）

画面上中央に「スタート→中継地点→ゴールの道のりの、どこまで来たか」を出す。仕様は [docs/ステージ進捗バー_仕様.md](docs/ステージ進捗バー_仕様.md)。

- 道のりは**行動誘導の中継地点（`GUIDE`）をそのまま使う**（専用ルートを持たない）。距離は水平（XZ）だけ。今いる区間は `m_guideWaypointIndex` で決める。
- **ルートから外れても進捗は進まない**（ゴール近くへ瞬間移動しても最初の区間の終わり=27%で頭打ち）。意図した挙動。
- ゴールのあるステージだけ表示（FreeBuild は非表示）。Debug の「ゲームシーン」窓の `Stage Progress Bar` で一時的に消せる（保存はしない）。
- 検証用: 台本の **`ASSERT_PROGRESS min max`**、遠隔サーバの **`GET PROGRESS`**。`TutorialPlaythroughScript.txt` に開始直後・クリア後の assert と `EXPECT_FAIL` を追加済み。
- 実機確認: 遠隔サーバで `KEY W 2.0` を2回して進捗が 0.00→0.04→0.07 と増えることと、スクリーンショットで見た目を確認。
- 未確定（依頼者の判断待ち）: バーの位置・大きさ・色、目盛りを出すか、頭打ちの挙動。


## 0.3 ゲームモード（難易度）（9/23。`claude-work` の `81960e2`。スケジュール④）

初心者／中級者／上級者の3段階。**ヒントの量だけが変わる**（ステージ・敵・ライフ・制限時間は変えない）。仕様は [docs/ゲームモード_仕様.md](docs/ゲームモード_仕様.md)。

| ヒント | 初心者 | 中級者 | 上級者 |
|---|:--:|:--:|:--:|
| 行動誘導の矢印 | ○ | × | × |
| 操作の札（Space/Shift・F で編集） | ○ | × | × |
| ステージのテキスト（TEXTUI） | ○ | ○ | × |
| カメラ演出（CAMCUE） | ○ | ○ | × |

- **出し分けを変えるのは `GameScene::IsHintEnabled`（`scene/GameScenePlay.cpp`）の表1か所だけ**。
- 変える場所は2つ: **ステージセレクト**（A/D または ←/→ で切り替え・左下に表示・即保存）と **ポーズ→SETTINGS→GAME タブ**（3ボタン＋説明。APPLY で反映・保存）。
- 保存は `GameSettings.txt` の `Difficulty Beginner|Intermediate|Expert` の1行。**行が無い古いファイルは初心者扱い**なので既存の設定はそのまま使える。
- 進捗バー・ライフ・制限時間・建築バーは**ヒントに含めない**（常に出る）。
- 検証用: 台本の `SET_DIFFICULTY <名前>` / `ASSERT_HINT arrow|guide|text|camera on|off`、遠隔の `GET DIFFICULTY`。`DebugScript.txt` に3モード分＋`EXPECT_FAIL` を追加済み。
- **未確認**: ステージセレクト画面の表示（日本語が焼けているか）は Claude 側で撮影できないため依頼者の確認待ち。


## 0.4 設計勉強資料（pptx）と DEBUG_UI コマンド（9/23。`claude-work` の `0162f25`）

「ゲーム画面1枚 → それを出しているコード」を対応させた**勉強用の pptx 23枚**。構成・撮影リスト・作り直す手順は [docs/設計勉強資料_構成.md](docs/設計勉強資料_構成.md)。

- **資料本体はリポジトリ外**: `...\就職関連フォルダ\就職作品資料\就職作品資料説明_ver2.0関連\TPSBuildAction_設計勉強資料.pptx`（15.6MB。紹介動画と同じ扱い）。
- 中身は `tools/study_deck.json`、生成は `tools/build_study_deck.ps1`（PowerPoint の COM 自動操作。**日本語を含むので UTF-8 BOM 付き**）。スライドを直す時は JSON を直して作り直す。
- 章立て: 第1章 全体像 / 第2章 就職作品資料 ver2.4 の4つのピラー × コード（**6枚目に対応表**）/ 第3章 建築の配置判定・当たり判定・カメラ / 第4章 想定質問。
- **`DEBUG_UI on|off`**（台本コマンド。Debug/Develop 限定）を追加。`DebugUI::SetAllVisible` で登録済みウィンドウと Debug Information をまとめて消す。資料用の画面はこれで撮った（`debug_output/doc_*.png`）。
- 積み残し: 壁の編集（3x3）のオーバーレイの実機画面は未取得（位置合わせが手間。図で代用）。Title/StageSelect などは GameScene 以外のため遠隔で撮れない。


## 0.5 scene フォルダの整理と StageEditor の分割（9/24）

依頼: ①`scenemanager`→`SceneManager` ②`StageClearScene`→`GameClearScene` ③`StageEditerScene`→`StageEditorScene` ④`StageEditorController` の分割 ⑤`scene/` のフォルダ分け。
詳細は [docs/StageEditor_ファイル分け.md](docs/StageEditor_ファイル分け.md)。

- **`scene/` の構成**: 遷移する Scene（Title / Loading / StageSelect / GameClear / GameOver）は**直下**、分割したものは `scene/GameScene/` `scene/StageEditor/`、本編に出ない実験用は `scene/Sandbox/`。**VS のフィルタもフォルダと同じ形**にした。
- **`StageEditorController.cpp` 6898行 → 7ファイル**（Controller 703 / Placement 1270 / Gizmo 851 / Apply 1004 / Panels 1645 / Script 1304 / 既存 Objects 1713）。共通の定数・補助関数は **`scene/StageEditor/StageEditorInternal.h`** へ集約し、各ファイルは `using namespace StageEditorInternal;` で読む。
  - 承認は「6ファイル案」だったが、配置系が 2100行になるため**ギズモ操作・ピックを別ファイル**にした（最大 1713行に収まる）。
- **Scene 名の文字列＝クラス名**（`REGISTER_CLASS`）なので、改名で `RequestSceneChange("StageClearScene")` も `"GameClearScene"` へ変わっている。
- `scene/Sandbox/` は元が `#include "../system/..."` だったため、**`#include "system/..."` に統一**した（タブ区切りの `#include	"../..."` も含めて修正）。
- 確認: Debug / Develop / Release ビルド成功、回帰テスト6本、**分割前後の非空行を突き合わせて中身が落ちていないことを確認**（差分は `namespace` の行と `inline` を付けた8行だけ）。
- **依頼者側の作業**: Visual Studio でソリューションを開き直すこと（フォルダとフィルタが変わっているため）。

## 1. 今回実装した内容（9/20夜〜9/21。すべて `hatada` に取り込み済み・未 push）

すべて**提出用の動画・資料づくり**のための作業。ゲームのロジックには触っていない。

- **タイトル / ロード画面の背景テクスチャ**（`7e3c258` → `332e352`）
  - `system/SceneBackground.{h,cpp}` を追加。画像を縦横比を保ったまま画面全体へ描き（cover）、文字用の暗幕（上下でグラデーション）を重ねる。**読み込みに失敗したら `false` を返すので、画像が無くても従来の単色背景で動く。**
  - `assets/texture/Title_BG.png` = 依頼者が用意した画像そのまま。`Loading_BG.png` = それを寄せてぼかし暗くしたもの（同じ部屋でピントが合っていない見え方）。
  - 差し替え候補として `assets/texture/Loading_BG_hall.png`（描き起こした左右対称の広間）を残してある。使う時は `Loading_BG.png` に上書きするだけ。
- **Title / Loading / StageSelect / StageClear の文字のにじみを解消**（`173012e`）
  - 原因は「18px で焼いた既定フォントを `AddText(font, 56.0f, ...)` で**拡大**していた」こと。
  - `SceneText`（`system/SceneBackground.cpp` 内）が、要求サイズ**以上で一番小さい**焼き込み済み HUD フォントを選んで**縮小**描画する（拡大しない）。日本語を含む文字列は日本語を焼いてあるフォント（Small/Body/Large）から選ぶ。
  - メニューの漢字（択開始終了建築使最初作！）を `kHudKanjiUtf8` に追加。さらに `RequestHudGlyphs` で頼まれた字も Small/Body/Large へ焼くようにした（ステージ名・説明文のように後から増える字に対応）。各 Scene は OnInit で表示する日本語を `RequestHudGlyphs` に渡す。
- **StageSelect / StageClear にも背景を追加**（`173012e`）: `Loading_BG.png` を使い回す。暗幕はパネルを載せる分だけ濃い（110/165。Title は 55/120、Loading は 75/135）。
- **StageClear の Clear Time 表示をやめる**（`e69b92a`）: 見出し `StageClear！！` だけにした。`SetClearTimeSeconds` で値を受け取る経路は残してある。
- **提出用の紹介動画（1分30秒）を作成**（リポジトリ外。§1.1 参照）
- **資料 `就職作品資料説明_ver2.4.pptx` の日本語添削**（リポジトリ外。§1.1 参照）

## 1.1 リポジトリ外の成果物（動画・資料）

**動画の出力先: `C:\Users\kaito\Videos\Captures\編集済み\`**

| ファイル | 内容 |
|---|---|
| `TPSBuildAction_紹介動画.mp4` | A案。字幕・3秒停止・速度調整すべて入り。1920x1080 / 60fps / **1分30.0秒** |
| `TPSBuildAction_紹介動画_字幕なし.mp4` | B案。カット・停止・速度・レイアウトは A と同じで字幕だけ無し |
| `字幕タイムコード.txt` / `字幕.srt` / `字幕.ass` | 字幕データ。Clipchamp で自分で置く用 |
| `README.txt` | 仕様と、元動画のどこをどう使ったかの対応表 |

- 元動画: `C:\Users\kaito\Videos\Captures\TPSBuildAction 2026-09-20 21-25-02.mp4`（1920x992 / 60fps / 1分54.9秒）。構成の指示は `C:\Users\kaito\Downloads\動画構成.pdf`。
- 編集は **ffmpeg**（Clipchamp は GUI なので Claude からは操作できない）。ffmpeg のパスは `CLAUDE.md` §4.1 と同じ。
- **レイアウト**: ゲーム画面を 1616x834 に縮小して上寄せ（上端から16px）、下に 230px の黒帯。**字幕はこの黒帯に載るのでゲーム画面を隠さない**。字幕はメイリオ Bold 54px（白・黒縁取り）、ピラー名は金色。
- **編集の要点**: タイトルを 0.82倍速で17秒に伸ばす／ゴールフォーカス最大時（0:19.4〜0:22.4）で3秒停止／**押しつぶされて死亡→復活をカット（唯一のカット）**／0:39〜0:59 は元動画が途切れずつながっている／StageClear で終わる（タイトルへ戻る部分はカット）。
- **③視線誘導の字幕はギミックフォーカスカメラ中（0:44.9〜0:49.0）**に出す。0:34.7〜0:44.0 は `移動→ジャンプ→ダッシュ` を出し、**今の段階だけ不透明・他は半透明**（移動 0:34.7〜、ジャンプ 0:36.0〜、ダッシュ **0:39.5〜**＝着地 0:38.50 の1秒後）。
- 再現用スクリプトはスクラッチに `build3.ps1`（映像）/ `subs5.ps1`（字幕）。**PowerShell 5.1 は BOM 無しの .ps1 を CP932 として読むので、日本語を含む .ps1 は必ず UTF-8 BOM 付きで保存する。**

**資料: `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx`**

- 日本語の添削を実施。**A（意味が通らない・文がねじれている7箇所）と B（表記の不統一4種類）は依頼者がすべて反映済み・確認済み**。
- 残っているのは C（好みの範囲）のみ: 「〜させる」の言い換え（7P・9P）、「奥行」→「奥行き」・「注目先を作る」（11P）、「次のギミック**への**フォーカスカメラ」（12P）、「なら、」→「そこで、」・「〜ような」（2P）。あと 4P の「ステージ 構成」の半角スペース（強調の区切りなら問題なし）。
- pptx の本文を取り出すには、スクラッチの `dumppptx.ps1`（zip + XML。`//p:txBody | //a:txBody` を拾う）を使う。**Python / poppler は無い。PDF は `C:\Program Files\Git\mingw64\bin\pdftotext.exe` で読める。**

## 2. 現在正常に動作している内容

- Title / Loading / StageSelect / StageClear の4画面に背景画像が出て、**すべての文字がくっきり表示される**（文字化け・「?」なし）。画像が無い場合は従来の単色背景に戻る。
- ゲーム本体（新チュートリアルの通しクリア、建築・編集、エディタ）は 9/20 までの状態のまま。プレイヤーが置いたピースはやり直しで消える／Apply に入らない／Undo で復活しない。
- 紹介動画（A案・B案）は 1分30.0秒で完成。全13箇所の字幕が意図した場面に出ることを確認済み。
- Claude のテスト起動中も、依頼者は自分のフォルダでビルド・プレイ・ステージ調整ができる。

## 3. 主な変更ファイル（今回分）

- `system/SceneBackground.{h,cpp}`（**新規**。背景の cover 描画・暗幕・`SceneText` の文字描画）
- `system/ImGuiSystem.cpp`（`kHudKanjiUtf8` にメニューの漢字を追加、`RequestHudGlyphs` の字を Small/Body/Large にも焼く）
- `scene/TitleScene.{h,cpp}` / `scene/LoadingScene.{h,cpp}` / `scene/StageSelectScene.{h,cpp}` / `scene/StageClearScene.{h,cpp}`（背景・`SceneText`・`RequestHudGlyphs`）
- `assets/texture/Title_BG.png` / `Loading_BG.png` / `Loading_BG_hall.png`（**新規**）
- `TPSBuildAction.vcxproj` / `.vcxproj.filters`（`SceneBackground` の登録）

## 4. 実施済みのビルド・テスト・検証（最終: 9/20 夜、Claude のフォルダ）

- **Debug / Develop / Release x64 ビルド成功**（警告は既存の directxtk の LNK4075 のみ）。
- 実機確認: Debug と Release を起動し、Loading → Title → StageSelect → StageClear の4画面をキャプチャして表示を確認。StageSelect / StageClear は `DebugBootScene.txt` にシーン名を書いて起動した（`TPS_ENABLE_DEBUG_SCRIPT=1`）。
- 自走テスト（Develop）:

| スクリプト | 結果（9/21 Develop・VS を閉じた状態） |
|---|---|
| `DebugScript.txt` | 562/562 |
| `TutorialScript.txt` | 392/392（FPS も通過） |
| `TutorialPlaythroughScript.txt` | 233/233 |
| `PrototypeScript.txt` | 30/30 |
| `TutorialEditorScript.txt` | 318/318（14 PASS / 0 FAIL） |
| `EditorScript.txt` | 2580/2580（82 PASS / 0 FAIL） |

- 9/20 の `TutorialScript.txt` の FPS 失敗は環境要因だった（VS を閉じた 9/21 の実行で 392/392 通過）。
- 依頼者の実機確認は4画面とも OK（StageClear の Clear Time 非表示まで確認済み）。

## 5. 未解決の問題

1. ~~`TutorialScript.txt` の FPS 失敗~~ → **9/21 に解消**。VS を閉じた状態で Develop の6本を流し、392/392 で通った（環境要因だったことを確認）。
2. ~~未実施のテスト3本~~ → **9/21 に6本すべて実行し全件通過**（§4 の表を参照）。
3. **未 push が11件**（`d1ebf26` より後）。push するか依頼者に確認する。
4. 死亡カットの影響で、動画 0:38 付近でハートが 5→4 に減って見える（依頼者判断で**そのまま**）。
5. 新チュートリアルの遊び心地は依頼者が調整中（仕様書 §13）。調整で設計の前提が変わったら `tests/` の写しとテストを更新する。
6. 迫る壁の板にカメラが入り込み、画面が赤一色になることがある（カメラのアームが板を避けない）。依頼者の指示があれば対応。
7. Debug のエディタは約 10〜47 FPS（Develop は 60）。
8. 足場判定の余裕（既定 18、依頼者は B案 9 を検討中）。
9. 当たり判定の可視化を SceneView だけに絞る件は依頼者の指示待ち。
10. 以前からの課題: ポーズ/設定画面の文字がにじむ／Play→Stop ログ（`[一時診断]`）が Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／旧 `StageEditerScene` が残っている。

> 9/20 までの「資料 ver1.2 の文言修正」は ver2.4 で対応済みのため削除した。

## 6. 次に行う作業

### 9/21〜10/10（第1回審査会）のスケジュール ← 今ここ

依頼者提供の `C:\Users\kaito\Downloads\スケジュールメモ.pdf` の「9/20〜10/10 の第1回審査会に向けてやりたいこと」。9/13 分・9/20 分は実装済みと確認済み。
**実装順は依頼者確定で ①→②→③→④。**

| # | 項目 | 状態 |
|---|---|---|
| ① | TCP サーバで入力処理を取る（Claude の自走範囲を広げる） | **完了(9/21)**。必須＋入力注入＋アニメーション。仕様と実装結果は [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md)（§13 が使い方と確認済みの応答）。使い方: `powershell -File tools/tps.ps1 -Start -Config Develop -Stage Tutorial -UseStageLayout -LayoutFile tests/TutorialStageLayout.txt` の後に `powershell -File tools/tps.ps1 "GET POS" "KEY W 0.6"` |
| ② | ファイル分け（`scene/GameScene.cpp` が 8621 行） | **完了(9/23)**。8ファイルへ分割。[docs/GameScene_ファイル分け.md](docs/GameScene_ファイル分け.md) |
| ③ | ステージ進捗バー | **完了(9/23)**。[docs/ステージ進捗バー_仕様.md](docs/ステージ進捗バー_仕様.md)。見た目は依頼者の確認待ち |
| ④ | ゲームモード追加（初心者=ヒント全/中級者=一部/上級者=なし。ポーズとステージセレクトから変更） | **完了(9/23)**。[docs/ゲームモード_仕様.md](docs/ゲームモード_仕様.md)。ステージセレクトの見た目は依頼者の確認待ち |

- ① は「必須(土台) / 推奨A(入力注入) / 推奨B(アニメーション) / 任意(SET)」の4段階。削るなら 任意→推奨B の順（仕様書 §10）。
- 依頼者はアニメーションの検証に関心あり。できること・できないことは仕様書 §5-3 と §12 に集約してある。

1. **提出（動画＋資料 ver2.4）は完了できる状態**。提出後の追加依頼を待つ。
2. ~~FPS の再確認と未実施3本~~ → 完了。
3. 未 push の11件を push するか依頼者に確認する。
4. ポーズ/設定画面の文字も `SceneText` と同じ考え方（拡大しない）で直せる。依頼があれば対応する。
5. タイトル画面の「Please Enter Key...」アニメーション（`動画構成.pdf` の1行目）は**時間の都合で見送った**。やるならゲーム側の改修＋タイトル部分の撮り直しが必要。

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- 6本のテストが Debug と Develop で全件通過。新しいテストには逆の期待値の確認（`EXPECT_FAIL` か修正前の FAIL）を入れる。移動が絡む修正は `WALK` で歩かせる。
- **テストが落ちた時は、まず「今回の変更が原因か」を切り分ける**（変更を stash して同じテストを流す）。環境要因なら報告に根拠を添える。
- 2D の Scene（Title/Loading/StageSelect/StageClear/GameOver）で文字を描く時は、既定フォントを拡大せず `SceneText` を使う。日本語を出すなら OnInit で `ImGuiSystem::RequestHudGlyphs` に渡す。
- 3D の補助表示は通常プレイと StageEditer の両方の描画経路で確認する。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。
- 依頼者の症状は、まず再現してから直す（再現しなければ配置・視点を変える、Play→Stop のログ `debug_output/camera_probe_log.txt` や動画を見る）。
- 依頼者のステージのファイル（`TutorialStageLayout*.txt` 等）を直す時は、先にゲームを閉じてもらい、写しを取ってから該当の行だけ消す。`.hierarchy.txt` のグループが指すピース番号がずれないかも確かめる。
