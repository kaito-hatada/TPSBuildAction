# HANDOFF

更新日: 2026-09-24

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- 参考資料: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md)（§13 調整箇所）/ [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）/ [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md)

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは必ず絶対パスで Claude のフォルダを指す**。
- 作業の始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` を写す（コミットしない）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work`。
- **現在: `hatada` = `claude-work` = `61a787e`**。`origin/hatada` は `d1ebf26` のまま＝**未 push 23件**。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、調整中の `TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`、`assets/texture/Title_BG.png.png`。

---

## 1. 今回実装した内容（9/21〜9/24）

スケジュールメモ（`C:\Users\kaito\Downloads\スケジュールメモ.pdf`）の「9/20〜10/10 第1回審査会に向けてやりたいこと」**4項目すべて完了**＋追加2件。

### ① 遠隔検証サーバ（TCP） — [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md)

ゲームを起動したまま1行送って1行返す経路。**検証が「起動し直して30〜60秒」から「1〜2秒」になった。**

- コマンド: `PING` / `GET POS|GRID|FPS|STATE|CAM|ANIM|CLIPS|PROGRESS|DIFFICULTY` / `EXEC <台本の1行>` / `KEY` `KEYDOWN` `KEYUP` `MOUSE` `CLICK` / `SHOT` `SHOT SEQ` / `ANIM <状態>` / `LOG ANIM on|off` / `QUIT`
- `EXEC` は既存の `ExecuteDebugScriptLine` を呼ぶので**台本の全コマンドが無改造で使える**。ASSERT 失敗は `NG <理由>` で返る。
- 入力注入は `CDirectInput::GetKeyBuffer()` / `GetMouseState()` の自走起動時の分岐に足しただけ。OS のキー入力は出さない。
- 安全ゲート4重: `#if GAME_ENABLE_DEBUG_TOOLS` / 環境変数 `TPS_ENABLE_REMOTE=1` / `127.0.0.1` 限定 / 同時1接続。**Release の exe に文字列が入らないことを確認済み。**
- 使い方: `powershell -File tools/tps.ps1 -Start -Config Develop -Stage Tutorial -UseStageLayout -LayoutFile tests/TutorialStageLayout.txt` の後に `powershell -File tools/tps.ps1 "GET POS" "KEY W 0.6"`

### ② GameScene のファイル分け — [docs/GameScene_ファイル分け.md](docs/GameScene_ファイル分け.md)

`GameScene.cpp` 8621行 → **役割ごとに8ファイル**（純粋な移動。処理・関数の順番・`GameScene.h` は変更なし）。

### ③ ステージ進捗バー — [docs/ステージ進捗バー_仕様.md](docs/ステージ進捗バー_仕様.md)

画面上中央に「スタート→中継地点→ゴールの道のりの、どこまで来たか」を金色のバーで表示。

- 道のりは**行動誘導の中継地点（`GUIDE`）をそのまま使う**。距離は水平（XZ）のみ。区間は `m_guideWaypointIndex` で決める。
- **ルートから外れても進まない**（ゴール近くへ瞬間移動しても最初の区間の終わりで頭打ち）。意図した挙動。
- ゴールのあるステージのみ表示。Debug の「ゲームシーン」窓の `Stage Progress Bar` で一時的に消せる。
- 検証: 台本 `ASSERT_PROGRESS min max` / 遠隔 `GET PROGRESS`。

### ④ ゲームモード（難易度） — [docs/ゲームモード_仕様.md](docs/ゲームモード_仕様.md)

初心者／中級者／上級者。**ヒントの量だけが変わる**（ステージ・敵・ライフ・制限時間は変えない）。

| ヒント | 初心者 | 中級者 | 上級者 |
|---|:--:|:--:|:--:|
| 行動誘導の矢印 | ○ | × | × |
| 操作の札（Space/Shift・F で編集） | ○ | × | × |
| ステージのテキスト（TEXTUI） | ○ | ○ | × |
| カメラ演出（CAMCUE） | ○ | ○ | × |

- **出し分けを変えるのは `GameScene::IsHintEnabled`（`scene/GameScene/GameScenePlay.cpp`）の表1か所だけ。**
- 変える場所は2つ: ステージセレクト（A/D または ←/→、左下に表示、即保存）と ポーズ→SETTINGS→GAME タブ（APPLY で反映）。
- 保存は `GameSettings.txt` の `Difficulty` 1行。**行が無い古いファイルは初心者扱い**。
- 検証: 台本 `SET_DIFFICULTY` / `ASSERT_HINT arrow|guide|text|camera on|off`、遠隔 `GET DIFFICULTY`。

### ⑤ 設計勉強資料（pptx 23枚）と `DEBUG_UI` コマンド — [docs/設計勉強資料_構成.md](docs/設計勉強資料_構成.md)

- 「**ゲーム画面1枚 → それを出しているコード**」を対応させた勉強用資料。**リポジトリ外**: `...\就職関連フォルダ\就職作品資料\就職作品資料説明_ver2.0関連\TPSBuildAction_設計勉強資料.pptx`（15.6MB）。
- 中身は `tools/study_deck.json`、生成は `tools/build_study_deck.ps1`（PowerPoint の COM 自動操作。**日本語を含むので UTF-8 BOM 付き**）。JSON を直して作り直す。
- **`DEBUG_UI on|off`**（台本コマンド。Debug/Develop 限定）を追加。`DebugUI::SetAllVisible` で登録済みウィンドウと Debug Information をまとめて消す。資料用の画面はこれで撮った（`debug_output/doc_*.png`）。

### ⑥ scene フォルダの整理と StageEditor の分割 — [docs/StageEditor_ファイル分け.md](docs/StageEditor_ファイル分け.md)

- 改名3件: `scenemanager` → **`SceneManager`** / `StageClearScene` → **`GameClearScene`** / `StageEditerScene` → **`StageEditorScene`**。
  **Scene 名の文字列＝クラス名**（`REGISTER_CLASS`）なので、遷移先の文字列も一緒に変わっている。
- `StageEditorController.cpp` 6898行 → **7ファイル**（Controller 703 / Placement 1270 / Gizmo 851 / Apply 1004 / Panels 1645 / Script 1304 ＋ 既存 Objects 1713）。共通の定数・補助関数は `scene/StageEditor/StageEditorInternal.h` へ。
- フォルダ構成（**VS のフィルタも同じ形**）:

```
scene/  TitleScene / LoadingScene / StageSelectScene / GameClearScene / GameOverScene / StageSelection.h
  GameScene/    GameScene.{h,cpp} + GameSceneInternal.h + 分割9ファイル
  StageEditor/  StageEditorScene / Controller / Internal.h + 分割6ファイル
  Sandbox/      CarScene / DevelopmentScene（本編に出てこない実験用）
```

### ⑦ アニメーション編（9/24）— Y Bot ＋ Mixamo ＋ 自作キーフレームのハイブリッド

- **モデル**: Mixamo の **Y Bot**（`assets/model/player/ybot/YBot.fbx`、27,850頂点）。色は `bodyColor` / `jointColor` で銀灰色に上書き（`ApplyModelColorOverride`）。Meshy はダウンロードが有料だったため不採用。
- **関節の隙間の修正**: Mixamo のアニメ9本は前のキャラの骨の長さを位置キーに持っていたので、読み込み時に**回転だけ使い、位置はモデル自身の初期位置へ置き換え**（腰だけ比率で縮める）。`RetargetAnimationToModel`。FBX の `$AssimpFbx$` 補助ノードの変換は本物のノードへまとめてから取り出す。
- **自作キーフレーム**（授業のキーフレームアニメーションを移植）:
  - `system/CAnimationCurve`（授業のまま）/ `CAnimationClip`（16関節固定 → **ボーン名で持つ**形に作り直し）/ `CAnimationClipIO`（1行1キーのテキスト）/ `CCurveEditor`（授業のまま、関節数のチェックだけ変更）。
  - クリップは `assets/animation/custom/*.clip.txt`。起動時に全部読む。値は「ずらし量」（回転=度・位置=cm・拡大率）。**Additive**＝今の Mixamo の姿勢に足す／**Override**＝Tポーズ＋ずらし量で置き換え。フェードイン・アウト付き。
  - 差し込み口: `CAnimationMesh::SetLocalPoseModifier`（ボーンのローカル姿勢ができた直後・行列を作る前に呼ばれる）。`CAnimationMesh::Update` と `CAnimationMeshBlender::UpdateBlended` の両方から呼ぶ。
  - **建築できた時に `BuildSwing`（右腕を前へ振る 0.45 秒）を重ねる**（`GameSceneBuild.cpp` の `TryPlacePreviewWall` 成功時）。**今の中身は Claude が作った叩き台**。
  - 編集ウィンドウ「Animation Editor」（Debug/Develop 限定。初回は畳んである）: クリップの作成・保存・読み直し／骨の選択／角度スライダーで自動キー／プレビュー（再生ヘッド）／Play In Game／授業のカーブエディタ（別窓）。
  - **ステージエディタでも出る**（`GameSceneDraw.cpp` のエディタ描画の最後。画面いっぱいのパネルに隠れないよう `BringWindowToDisplayFront` で最前面）。停止中は Mixamo のアニメがまだ読まれていないのでプレビューが効かない（Play か Pause 中に使う）。
  - 右腕（RightArm）の軸: **X+=前へ振り上げ / Z+=横へ上げ / Y=ひねり**（他の骨は動かして確かめる）。
- **ジャンプ（9/24、参考は Fortnite の動画 15.6〜16.7秒）**:
  - 物理: 最高点 90（1マス）のまま滞空を約1.1秒に。**踏み切り 327・重力 595**（コードの既定値。依頼者の `GameSceneDebugSettings.txt` の `PlayerJumpPower` / `PlayerGravity` も同じ値にする必要がある）。
  - 見た目（`keyframeJump`）: 空中は Mixamo のジャンプを使わず、**待機の上半身＋`JumpAir.clip.txt`（足の曲げ伸ばし）**。`JumpAir` の時刻は秒ではなく**空中の進み具合**（0=踏み切り / 0.5=頂点 / 1=着地の直前）で、上昇中は上向きの速さ、下降中は踏み切った高さへの着地までの残り時間から決める（`UpdateAirLayer`）。着地の瞬間に `JumpLand.clip.txt`（軽い沈み）を1回重ねる。
  - 足の軸: 足の付け根（UpLeg）**X- = 太ももを前へ** / 膝（Leg）**X+ = 曲げる**（9/25 訂正。最初は逆に作って膝が逆に曲がった）。膝を曲げると脚が内側へ寄って交差するので、UpLeg の Z で外へ開く（右 -・左 +）。**向きの判断は、横からではなく後ろ・前から（お尻や膝の関節パーツの位置で）確かめる**。
  - 遠隔の `GET ANIM` に `air=`（進み具合）`aw=`（効き具合）。
- 台本コマンド: `OVERLAY_PLAY <名前>` / `ASSERT_OVERLAY <名前|none>` / `SELFTEST_ANIMCURVE`（授業資料の数値例 0.156・2.5・1.070・1.000 と保存の往復）/ `ANIM_EDITOR_OPEN <名前> <秒>`。遠隔の `GET ANIM` に `overlay= ow= ot= custom=` を追加。
- **注意: 台本の `WAIT` の単位はミリ秒**（`WAIT 1500` = 1.5秒）。

---

## 2. 現在正常に動作している内容

- 本編の通しプレイ（新チュートリアル）: 移動・ジャンプ・ダッシュ・建築・編集・ギミック・ゴール・死亡と復活。
- 4画面（Title / Loading / StageSelect / GameClear）の背景と文字。にじみ・文字化けなし。
- **ステージ進捗バー**と**ゲームモード（難易度）**が本編で動く。難易度は再起動しても残る。
- **遠隔検証サーバ**でゲームを起動したまま操作・状態取得・撮影ができる（Claude の主力の検証手段）。
- ステージエディタ（StageEditor）は分割後も従来どおり動作（自動検証 82 PASS / 0 FAIL）。
- Claude のテスト起動中も、依頼者は自分のフォルダでビルド・プレイ・ステージ調整ができる。

---

## 3. 主な変更ファイル

| 追加・変更 | 内容 |
|---|---|
| `system/RemoteControlServer.{h,cpp}` | **新規**。遠隔検証サーバ（Winsock・受信スレッド・キュー） |
| `system/CDirectInput.h` | 遠隔からの入力注入、`IsAutomationLaunch` に `TPS_ENABLE_REMOTE` 追加 |
| `system/DebugUI.{h,cpp}` | `SetAllVisible`（`DEBUG_UI` コマンド用） |
| `system/GameSettings.{h,cpp}` | `GameDifficulty` と保存・読み込み（`Difficulty` 行） |
| `system/Scene/SceneManager.{h,cpp}` | `scenemanager` から改名 |
| `scene/GameScene/*`（12ファイル） | 8分割 ＋ 進捗バー ＋ ヒント出し分け ＋ 遠隔コマンド |
| `scene/StageEditor/*`（11ファイル） | 7分割 ＋ 改名 |
| `scene/Sandbox/*` | `CarScene` / `DevelopmentScene` を移動、include を `system/...` に統一 |
| `scene/GameClearScene.{h,cpp}` | `StageClearScene` から改名 |
| `tools/tps.ps1` / `tools/EmptyScript.txt` | **新規**。遠隔サーバのクライアント |
| `tools/build_study_deck.ps1` / `tools/study_deck.json` | **新規**。設計勉強資料の生成 |
| `DebugScript.txt` / `TutorialPlaythroughScript.txt` | 難易度・進捗バーの ASSERT と `EXPECT_FAIL` を追加 |
| `TPSBuildAction.vcxproj` / `.filters` | 追加ファイルの登録とフォルダ構成の反映 |

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（警告は既存の directxtk の LNK4075 のみ）。
- **回帰テスト6本（Develop）全件通過**（最終実行 9/24、フォルダ整理の後）:

| スクリプト | 結果 |
|---|---|
| `DebugScript.txt` | 619/619（9/24 アニメーション編の後） |
| `TutorialScript.txt` | 392/392 |
| `TutorialPlaythroughScript.txt` | 239/239 |
| `PrototypeScript.txt` | 30/30 |
| `TutorialEditorScript.txt` | 318/318（14 PASS / 0 FAIL） |
| `EditorScript.txt` | 2580/2580（82 PASS / 0 FAIL） |

- **分割の中身の照合**: GameScene・StageEditor とも、分割前後の**非空行を突き合わせ**て中身が落ちていないことを確認（差分は `namespace` / `#pragma region` の行と `inline` を付けた行だけ）。
- **遠隔サーバの実機確認**: `KEY W 0.6` で座標が進む／`MOUSE` でカメラが回る／`EXEC` の ASSERT 失敗が `NG` で返る／2本目の接続が `NG busy`／環境変数なしでは窓口が開かない／Release の exe に文字列が無い。
- **進捗バー**: 歩くと 0.00→0.04→0.07 と増えることと、スクリーンショットで見た目を確認。
- **難易度**: 3モードで `arrow/guide/text/camera` の出し分けが切り替わることと、中級者で札と矢印が消えることをスクリーンショットで確認。

---

## 5. 未解決の問題

1. **未 push が23件**（`d1ebf26` より後）。push するか依頼者に確認する。
2. **設計勉強資料のパス表記が古い**（スライド内が `scene/GameSceneBuild.cpp` などフォルダ整理前のまま）。`tools/study_deck.json` を直して作り直す必要がある。
3. 壁の編集（3x3）の**編集オーバーレイの実機スクリーンショット**が未取得（狙った壁にカーソルを合わせる位置決めが手間）。撮るなら `TutorialScript.txt` の T-7 の手順を台本にして `SCREENSHOT` を挟むのが確実。
4. 迫る壁の板にカメラが入り込み、画面が赤一色になることがある（カメラのアームが板を避けない）。
5. ポーズ／設定画面の文字がにじむ（`SceneText` と同じ「拡大しない」考え方で直せる）。
6. 新チュートリアルの遊び心地は依頼者が調整中。調整で前提が変わったら `tests/` の写しとテストを更新する。
7. 足場判定の余裕（既定 18、依頼者は B案 9 を検討中）／当たり判定の可視化を SceneView だけに絞る件は依頼者の指示待ち。
8. Debug のエディタは約 10〜47 FPS（Develop は 60）。
9. 以前からの小さな課題: Play→Stop ログ（`[一時診断]`）が Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。

> 9/24 の取り込み分（遠隔検証サーバ・ファイル分け・進捗バー・ゲームモード・scene の整理）は、**依頼者の実機確認 OK**（VS を開き直してのビルド、GameClear への遷移、エディタの動作）。

---

## 6. 次に行う作業

0. **アニメーション**: 依頼者が Animation Editor で `BuildSwing` を調整（叩き台）。次の自作クリップ（編集中の手の動き、つなぎ目など）を決める。依頼者の環境で FPS が 55 前後のままなら、Y Bot の関節パーツ（10,514頂点）を Blender で減らして比べる（Claude の環境では Chrome を閉じると 60 FPS を保つ）。
1. **設計勉強資料のパス更新**（§5-2）。`tools/study_deck.json` のファイル名を `scene/GameScene/...` `scene/StageEditor/...` に直して作り直す。
2. **`docs/ソースファイル早見表.md` の作成**（未着手）。9/24 のチャットで出した「ファイルごとの役割と注目関数」を、新しいフォルダ構成に合わせて文書化する。
3. 残っている課題から選んで対応（§5 の 3〜9）。特にポーズ画面の文字のにじみは直し方が分かっている。
4. 未 push の扱いを決める（§5-1）。
5. 第1回審査会（10/10）に向けた資料・動画の仕上げ。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- **回帰テスト6本が全件通過**。新しい検証には逆の期待値の確認（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` か `KEY` で実際に歩かせて確かめる。
- テストが落ちた時は、まず「今回の変更が原因か」を切り分ける（変更を stash して同じテストを流す）。環境要因なら報告に根拠を添える。
- **ファイルを分ける時は純粋な移動**にし、分割前後の**非空行を突き合わせて**中身が落ちていないことを確認する。`#if GAME_ENABLE_*` の範囲をまたいで切らない。
- 新規 C++ ファイル・日本語を含む `.ps1` は **UTF-8 BOM 付き**。`.vcxproj` と `.vcxproj.filters` の**両方**に登録し、フィルタ名はフォルダと同じにする。
- 2D の Scene で文字を描く時は `SceneText` を使う（既定フォントを拡大しない）。日本語は `OnInit` で `ImGuiSystem::RequestHudGlyphs` に渡す。
- 検証は**遠隔サーバを第一手段**にする（起動し直さずに再現・状態取得・撮影ができる）。資料用の画面は `DEBUG_UI off` で撮る。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。**取り込み後は VS を開き直してもらう。**
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。
- 依頼者の症状は、まず再現してから直す。
- 依頼者のステージのファイル（`TutorialStageLayout*.txt` 等）を直す時は、先にゲームを閉じてもらい、写しを取ってから該当の行だけ消す。

---

## 8. リポジトリ外の成果物（審査会で使う）

| 場所 | 内容 |
|---|---|
| `C:\Users\kaito\Videos\Captures\編集済み\TPSBuildAction_紹介動画.mp4` | 紹介動画 A案（字幕あり）1920x1080 / 60fps / 1分30秒 |
| 同フォルダ `_字幕なし.mp4` | B案（字幕なし）。`字幕.srt` / `字幕.ass` / `README.txt` も同じ場所 |
| `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx` | 就職作品の説明資料（16枚。4つのピラー） |
| 同フォルダ `TPSBuildAction_設計勉強資料.pptx` | 今回作った設計勉強資料（23枚） |

- 動画の編集は **ffmpeg**（パスは `CLAUDE.md` §4.1）。pptx の生成・読み取りは **PowerPoint / Word の COM 自動操作**。**Python と poppler は無い**。PDF は `C:\Program Files\Git\mingw64\bin\pdftotext.exe`、日本語が化ける PDF は Windows の PDF API で PNG 化して読む。
