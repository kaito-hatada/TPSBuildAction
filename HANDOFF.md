# HANDOFF

更新日: 2026-10-30

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- **今の作業: 審査会（10月）の企業様フィードバックの改善**。実装済み（取り込み前・実機確認待ち）: ① チュートリアルの3分割（[docs/チュートリアル3分割_仕様書.md](docs/チュートリアル3分割_仕様書.md)） ② 迫る壁の止め方（[docs/迫る壁_止め方_仕様書.md](docs/迫る壁_止め方_仕様書.md)） ③ ゴールのアピール演出（[docs/ゴールのアピール演出_仕様書.md](docs/ゴールのアピール演出_仕様書.md)） ④ 編集の見直し（[docs/編集の見直し_仕様書.md](docs/編集の見直し_仕様書.md)）。残りの指摘（できない理由のフィードバック・ゴール方向の誘導・マウスホイールで建築の切り替え・こわすと編集の違い・CR_EX の意図の伝え方）は依頼者が実装するか相談中。
- 参考資料: `docs/` のチュートリアル実装仕様書 / シャドウマップ仕様書（シェーダーを触る前に必ず読む）/ カメラ仕様書 / TCP検証サーバ仕様書 / Fortnite_プレイヤー視点分析書（§12.4 の訂正を優先）。

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは絶対パスで Claude のフォルダを指す**。
- 始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 終わり: `claude-work` にコミット → **依頼者の OK** → 依頼者のフォルダで `git merge --ff-only claude-work` → push も OK を待つ。
- **現在: `hatada` = `a730c81`。`claude-work` はその先に3分割・迫る壁・ゴールの演出・編集の見直しのコミットがある（依頼者のフォルダへの取り込みは OK 待ち）。push もまだ（依頼者の OK 待ち）**。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、`TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`（調整中）、`assets/animation/custom/BuildSwing.clip.txt`（調整中）、`assets/texture/Title_BG.png.png`、`DebugBootScene.txt` / `DebugStage.txt`（無害）。
  - **例外**: 10/4 に依頼者の許可を得て、`TutorialStageLayout.objects.txt` の **CR_B の1行だけ** Claude が書き換えた（`mode=Cycle`・`openHold=4`。未コミットのまま。ほかの行は依頼者の調整のまま）。
- 依頼者はクリップ（`*.clip.txt`）を Animation Editor で自分で調整する。書き換える時は先に依頼者の版を読む。

---

## 1. 今回実装した内容

### 撮影前の4つ（10/30）
- チュートリアル3 のスタートを1マス前へ（カメラが壁に当たらない）／ステージセレクト・タイトルのフェードイン／死因と警告の帯を斜めの帯に（ステージのテキストより手前）／クリアの音（`se_stage_clear.wav`。合成した仮の音）。

### 雲海（10/30。取り込み済み）
- チュートリアルとステージ1 は地面を描かず、空のシェーダーで雲を描く（下の雲海＋空の雲）。雲のノイズは起動時に画像へ焼く。空を描く時間は雲が見える時で約4〜5ms → 約2ms（ステージ1 での計測）。

### 次の作業（10/31 提出）: 資料と動画
- 資料 `就職作品資料説明_ver2.4.pptx`（9/20 作成）を 9/20 以降の内容で `ver2.5` に。第2回審査会と相互評価に提出、形式は pptx のまま。制作期間は「約3か月」。応用ステージの紹介を1枚足す案。
- 直すページ: A = 3・8・10・12・15・16、B = 4・7・9・11・13・14（4・7 の「説明文に頼らず」はやることリストと矛盾しないよう言い直す）。画面はデバッグの窓を消して撮り直す。
- **資料は `就職作品資料説明_ver2.5.pptx` / `.pdf` を作成済み（就職作品資料\就職作品資料説明_ver2.0関連。全18ページ。依頼者の確認待ち）。**
- `作品紹介動画.mp4` も最新にして提出。資料の後で行う。世界観と素材の方針は提出後に決める。

### テストの時間短縮・編集の練習の直し・チュートリアル3 を3マス幅に（10/30。取り込み済み）
- `run_all_tests.ps1` に `-Tags` / `-Only` / `-List` と秒数の記録。全部流すのは節目だけ（`CLAUDE.md` §4.0）。
- 手順3 は `open:GE_DOOR`（通れる穴なら完了）。黄色いマスは編集を始めた時点で出す。テストは LessonEditScript.txt。
- チュートリアル3 を3マス幅に（`tools/build_t3_width3.ps1`）。木目は真ん中の列に1枚ずつ。

### 文字の帯・チュートリアル3 を一直線に（10/30。取り込み済み。一直線はこの後3マス幅に変更）
- 依頼: 画面のマンネリ化を防ぐ第一歩（文字だけを貼らない）。テキスト UI・「あと○マス GOAL」・「OK！」の後ろに帯を敷いた（`DrawHudTextPlate`）。**死因と警告の赤い帯・やることリストなどはまだ前のまま**（続きの候補）。
- チュートリアル3 を1マス幅の一直線に（`tools/build_t3_straight.ps1`。ルートと tests/ の Tutorial3Layout.txt、通しの台本も直した）。通しの `TutorialStageLayout` は変えていない。

### ロードの前後のフェード・Pause 中のテキスト・黄色いマス（10/30。取り込み済み）
- 依頼者の動画: エディタのシーン切り替えではフェードが出ていなかった。ロードの前後とエディタにも入れた（docs/クリア画面とフェード_仕様書.md §2）。
- ロード画面は全部読み込んでから暗くする（`SceneManager::PrepareScene`）。
- エディタの Pause 中はテキストと HUD を隠す。練習の黄色いマスはお手本を選ぶと選択の色で消えていたので、選んでも黄色のまま・日陰でも光る。

### クリア画面とフェード（10/30。取り込み済み）
- 仕様: [docs/クリア画面とフェード_仕様書.md](docs/クリア画面とフェード_仕様書.md)。クリア画面をゲーム画面の上に重ねる形にして `GameClearScene` を消した。ステージに入る時のフェードイン、メニューで決めた後のフェードアウト。テストは ClearScreenScript.txt（回帰テスト26本）。
- 帯が止まった時の音は今 `SeId::LessonStep` の流用（仮）。ステージセレクト・タイトルへ切り替わった先のフェードインは未対応（依頼はロード後のみ）。

### 迫る壁の後ろに入れてしまう（10/26。取り込み済み・依頼者の確認済み）
- 動画（チュートリアル2 の迫る壁B）: 板1枚が最後まで伸びると、板の厚み（135）より進む量（270）が大きいので板の後ろに隙間ができ、入れた。
- 直し方: **板の奥の面は開いた時の位置のまま動かさず、閉じるほど前の面まで伸ばす**（`PlateDepth`。見た目・体の当たり・挟まれ・カメラ・建築できるか・物を壊す範囲のすべて）。ステージのファイルは変えていない。
- 全部のステージ（チュートリアル1〜3・ステージ1・旧チュートリアル、依頼者の今のファイルも）で、開いた時の板の後ろがふさがっているかを `ASSERT_CRUSHER_BACKS_SEALED` で調べた（結果は debug_output/crusher_backs.txt）。今の版はすべてふさがっている（`tests/TutorialStageLayout*` の古い写しだけ CR_B・CR_EX の後ろが開いているが、旧チュートリアルはステージセレクトに出さない固定の写しなので変えていない）。テストは CrusherBacksScript.txt（回帰テスト25本）。

### 練習場・やることリスト・編集の直し（10/25〜。順1 編集の直しまで実装）
- 依頼者の返答（遊んでもらった人の反応）と理解: [docs/建築と編集の伝え方_理解の確認.md](docs/建築と編集の伝え方_理解の確認.md)。仕様: [docs/練習場と編集の直し_仕様書.md](docs/練習場と編集の直し_仕様書.md)（図: docs/images/仕様_*.svg・理解_*.svg）。
- 4つに分けて実装し、それぞれ実機確認: **順1 編集の直し（済）** → **順2 練習の仕組み（LESSON/STEP/GHOST。済）** → **順3 チュートリアル2（済）** → **順4 チュートリアル3（済・実機確認待ち）**。順2〜4 はまとめて実機確認待ち。
- **ステージ1 の作り直し（10/25。実装済み・取り込み前）**: [docs/応用ステージ_仕様書.md](docs/応用ステージ_仕様書.md)（考え方は [docs/応用ステージのギミック_検討.md](docs/応用ステージのギミック_検討.md)）。区間1 2枚の迫る壁／区間2 止めてから渡る／区間3 壊さず開けて降りる／仕上げ 止めるか越えるか。`tools/build_stage1.ps1` で作った。**取り込む前に、依頼者のフォルダの今の `Stage1Layout.txt` / `.objects.txt`（調整中・未コミット）を `Stage1Layout_old.txt` / `Stage1Layout_old.objects.txt` に写して残す**（依頼者の決定）。X で壊して上の物も崩れたら「支えを壊したので、上に載っていた物も崩れた」。迫る壁の板が物を壊す判定を少し直した（止めた壁の隣の床がフレーム次第で壊れていた）。回帰テスト24本。
- 順1: もう一度編集すると前の穴が残る（動画の不具合）／選んであるマスからなぞると外れる／形のお手本を編集中いつも出す（選ぶと形が写る。F・Enter で決定）／全部のマスの文／Tab の切り替えを無くした。テストは EditReEditScript.txt（回帰テスト21本）。
- 順2: objects の LESSON / STEP / GHOST（scene/GameScene/GameSceneLesson.cpp）。左上（ハートの下）のやることリスト・「OK！」＋音（se_lesson_step.wav）・黄色の目印（置く所＝プレビューの Hint の見た目／開けるマス＝SetHintCells）・札の点滅。エディタの Palette / Hierarchy / Inspector / SceneView / ステージチェック。テストは LessonScript.txt・LessonEditorScript.txt（回帰テスト23本）。
- 順3: チュートリアル2 に建築の練習場（x -1260〜0。迫る壁で壁→穴に床→階段で段2、やることリスト6行）。見本（CR_EX）を消し、迫る壁B を 11マス（x 270〜1260）に。**迫る壁B の開く速さ 300・開いて待つ 0.4 秒は仕様書から変えた**（仕様書の値では開き始めにダッシュで抜けられた。仕様書の実装メモ参照）。配置は tools/build_t2_practice.ps1 で作った。
- 順4: チュートリアル3 に編集の練習場（今のスタートの東・段5。木目の壁を F → お手本 → 扉、木目の床の西の半分を開けて今のスタートへ降りる。やることリスト5行）。配置は tools/build_t3_practice.ps1。

### 迫る壁の見本（CR_EX）の伝え方・迫る壁B を1枚に（10/24。取り込み済み）
- 仕様: [docs/迫る壁の見本と1枚化_仕様書.md](docs/迫る壁の見本と1枚化_仕様書.md)。見本の演出（CAM_BRACE crusher=CR_EX hold=2.4）でカメラが着いた瞬間に閉じ始め、「迫る壁は、壁を置くと止まる！」「板1枚に、向かい合う壁1枚」。板が止まると止めた物が黄色く光る（全部の迫る壁）。CR_B は plates=1 side=B、手前で「壁を1枚置いて、迫る壁を止めろ！」。
- Tutorial2Layout.objects.txt（ルートと tests/）を直した。テストは CrusherHintScript.txt（回帰テスト20本）。
- 次の作業（依頼者の希望）: ① 応用ステージのギミックの考え方の練り直し（ギミック×建築・編集で「建築の本当の意味」を出す）② Fortnite を遊んだことがない人に、床建築で渡る意図が伝わるか。

### できない理由を返す・こわすと編集の違い・ゴール方向の矢印の強調（10/22。取り込み済み）
- 仕様: [docs/できない理由とゴール矢印_仕様書.md](docs/できない理由とゴール矢印_仕様書.md)。建築できない理由8つ・F（編集できない）・X（ステージの物はこわせない）を警告文で出す。
- ゴールの方向: 画面の中の目印（ピン＋GOAL/ここへ＋あと○マス。ゴールの目印が出ている時は文字だけ）・足元の「く」の字の矢印（カメラの右へずらす）・端の矢印が出た時のチャイム（5秒あける）。初級だけ。テストは DenyReasonScript.txt・GuideArrowScript.txt（回帰テスト19本）。
- 見つけたこと: プレイヤーの階段は X でこわせない（isFixedGeometry が立つため。前から）。
- 実機確認待ち: 文の言い回し・目印と足元の矢印の大きさ・チャイムの音。

### 宙に浮く編集の禁止・ホイールで建築の切り替え（10/21。取り込み済み・10/22 実機確認 OK）
- 仕様: [docs/宙に浮く編集とホイール切り替え_仕様書.md](docs/宙に浮く編集とホイール切り替え_仕様書.md)。残る塊ごとに、地面・ほかのピースに接しているかを見る（BuildingManager::FindFloatingEditCells）。浮く塊のマスだけ赤く点滅＋「宙に浮く形にはできない」＋音。
- 建築中はホイールで 壁 → 床 → 階段（手前へ回すと次、奥で逆。ループ）。建築バーの上に「ホイール: 切り替え」。テストは EditPatternScript.txt §10・BuildWheelScript.txt（回帰テスト17本）。

### エディタの Play でチュートリアル 1 → 2 → 3 を続けて進む（10/21。取り込み済み・確認済み）
- エディタを開いた時の最初のステージをチュートリアル1 に（game.cpp。エディタの自走検証は今までどおり通しの Tutorial）。
- エディタの Play でチュートリアル1〜3 をクリアすると「ENTER / SPACE: 次のステージへ（…）」「R: もう一度」。次へ進むと次のステージをエディタで開き直してすぐ Play（StageSelection::BeginEditorChainPlay / StageEditorController::RequestPlayNextStage）。Apply していない編集があった時は「次へ進むと消えます」を出す。テストは EditorChain_%STAGE%.txt（回帰テスト16本目）。

### 迫る壁の止め方・ゴールのアピール演出・編集の見直し（10/21。取り込み済み）
- **迫る壁**: 板1枚につき向かい合うプレイヤーの壁1枚でだけ止まる（もう一方の板の受けの壁に当たると壊れる）。沿った壁・プレイヤーの床/階段は壊れる。ステージのピースは壊れない。1枚の迫る壁（`plates=1 side=A|B`、Inspector で切り替え）。`CrusherRuntime` に板ごとの受け（`stopperA/B`）。
- **ゴールのアピール**: 演出カメラ `CueCamera`（`system/Camera/CueCamera.*`。キーの並びを曲線でつなぐ。CameraManager で演出の間だけ切り替え）。`CAMCUE style=flyover|overhead`（height/dist/rise/travel/marker/skip）。目印 `MARKER`（`Component/Renderer/StageMarkerRenderComponent.*`。下向きの矢印・光の柱・弾む/回る・ポンと出る）。`TEXTUI cue=`。チュートリアル1〜3 の開始を flyover に（ステージ1 は未変更。依頼者の objects が調整中のため）。エディタに目印（Palette / Hierarchy / Inspector / SceneView）と新しい設定、Play 中の「この演出を再生する」。
- **編集の見直し**: `GameObject/Building/EditPatterns.*`（全パターン・決まり・リスト・通れるかの計算）と `EditPatterns.txt`。使えない形は赤い点滅＋「この形は使えない」＋音。通れない形は「この形では通れない」。リストから選ぶやり方（ホイール/↑↓/1〜9・左クリックで決定・F でやめる・裏からは左右反転）。設定の GAME タブと Tab（`InputAction::SwitchEditMode`）で切り替え、`GameSettings.txt` の `EditMode`。支えは編集で変わらない（`BuildingManager::MakeSupportRects`）。`CDirectInput::GetMouseWheelDelta()`（バイト単位で追加）。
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

## 3. 主な変更ファイル（10/21 迫る壁・ゴールの演出・編集の見直し）

| ファイル | 内容 |
|---|---|
| `scene/GameScene/GameSceneStageObjects.cpp` | 迫る壁の受けの壁・壊す処理・1枚の迫る壁／演出カメラの組み立て・飛ばす・目印の更新／台本コマンド |
| `GameObject/Stage/StageObjects.*` | `CRUSHER plates/side`・`CAMCUE style/height/dist/rise/travel/marker/skip`・`MARKER`・`TEXTUI cue` |
| `system/Camera/CueCamera.*`（新規）/ `Component/Renderer/StageMarkerRenderComponent.*`（新規） | 演出カメラ／目印（矢印・光の柱） |
| `scene/StageEditor/StageEditorObjects.cpp` ほか | エディタの目印・新しい設定・演出の再生 |
| `GameObject/Building/EditPatterns.*`（新規）/ `EditPatterns.txt`（新規。**依頼者が調整するファイル**） | 編集の形の一覧・決まり・リスト・通れるか |
| `scene/GameScene/GameSceneEdit.cpp` / `GameSceneBuild.cpp` / `GameSceneDraw.cpp` / `GameSceneDebugUI.cpp` | 形の判定・リストから選ぶ・Tab・HUD・設定の GAME タブ |
| `system/GameSettings.*` / `system/CDirectInput.h` | `EditMode`・`SwitchEditMode`(Tab)・ホイールの量 |
| `Component/Building/BuildingPieceComponent.*` / `GameObject/Building/BuildingManager.*` | 使えない形の赤い点滅／支えを形の全体で判定 |
| `CrusherRuleScript.txt` / `EditPatternScript.txt` / `tools/run_all_tests.ps1`（15本） | 新しいテスト2本 |
| `docs/迫る壁_止め方_仕様書.md` / `docs/ゴールのアピール演出_仕様書.md` / `docs/編集の見直し_仕様書.md` / `CLAUDE.md` §3 | |

### 10/20 チュートリアル3分割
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

- ビルド: Debug / Develop / Release x64 成功（10/21、編集の見直しの後）。
- 10/21 の新しいテスト: **CrusherRule**（受けの壁・壊れる壁・1枚の迫る壁・ステージのピースは壊れない）／**EditPattern**（全パターンの判定 511+15・決まり・リスト・反転・通れるか・使えない形の知らせ・支え）。回帰テストは15本。
- 10/21 に変えた古いテストの期待値: `DebugScript.txt` の床の編集（奥の2マスを消しても先の床・壁は残る＝支えは形の全体／斜め2マスは使える形になった）。根本の切れ方は「床をこわす」で確かめるように直した。迫る壁 C-2（1枚の壁の時、板 B は真ん中で止まらず壁まで進む）も新しい決まりに合わせた。
- **回帰テスト15本すべて通過**（Develop・10/21）: DebugScript 732・TutorialScript 441・TutorialPlaythrough 245・Prototype 30・TutorialEditor 318（14 PASS）・EditorScript 2615（83 PASS）・Stage1Playthrough 188・Stage1Editor 135（5 PASS）・Stage1SavedReload 37・Tutorial1Playthrough 64・Tutorial2Playthrough 172・Tutorial3Playthrough 149・TutorialChain 13・**CrusherRule 98・EditPattern 144**。
- 見た目: ゴールのアピール（flyover・目印の矢印と光の柱）／編集リストの欄・使えない形の赤い点滅と文を撮影して確認（`debug_output/tut{1,2,3}_intro_goal.png`・`edit_list_wall.png`・`edit_denied.png`）。
- ビルド（10/20、チュートリアル3分割の後）も Debug / Develop / Release 成功。
- 回帰テスト13本すべて通過（Develop・10/20）: DebugScript 715・TutorialScript 441・TutorialPlaythrough 245・Prototype 30・TutorialEditor 318（14 PASS）・EditorScript 2615（83 PASS）・Stage1Playthrough 188・Stage1Editor 135（5 PASS）・Stage1SavedReload 37・**Tutorial1Playthrough 48・Tutorial2Playthrough 156・Tutorial3Playthrough 133・TutorialChain（最後のステージ1 の台本 13 行まで）**。
- 見た目: 3つのチュートリアルの開始時（文とカメラ演出）を撮影して確認（`debug_output/tut1_intro.png` など）。チュートリアル2・3 はゴールが見えなかったので、カメラの見る先を変えた（仕様書 §2.2）。
- ステージセレクトの鍵の印・クリア画面の「次のステージへ」は撮影できていない（台本は GameScene の中だけで動くため）。依頼者の実機確認で見てもらう。

---

## 5. 未解決の問題

1. **依頼者の実機確認待ち（10/21）**: 迫る壁の止め方（受けの壁1枚で止まる・沿った壁は壊れる）／ゴールのアピール（カメラの飛び方・矢印と光の柱・文の出る時間）／編集（リストの中身・Tab の切り替え・使えない形の知らせ・リストの欄の位置）。**ステージ1 の objects は未変更**（依頼者が調整中のため。flyover と目印の行は `docs/ゴールのアピール演出_仕様書.md` に書いた）。チュートリアル3 のゴールの旗は止めたカメラから一部が壁に隠れる。
2. 10/21 に分かったこと: 体の半径 18 でも 30 の隙間をすり抜けられる（以前からの当たり判定の打ち消し方による）。「この形では通れない」の判定は体の太さで計算しているが、実際の歩きと合わない時がある。リストの選び方は W/S ではなく ↑↓（W/S は歩く操作と重なるため）。Tab の切り替えはキー入力なので自動テストしていない（台本の `EDIT_MODE` で同じ処理を確認）。
3. **依頼者の実機確認待ち（チュートリアル3分割）**: 表示する文の言い回し／ステージセレクトの鍵の見た目／クリア画面の「次のステージへ」／チュートリアル2・3 の開始のカメラの見る先／切り口の壁の見え方。
4. 依頼者の実機確認待ち（10/4 から）: 当たり判定の3段（`Fit To Model` を使うか）／ガラスの濃さ／迫る壁の開いて待つ時間／外周の壁の見え方。
5. **TutorialScript の `ASSERT_GAME_FPS 45` はこの PC の負荷で落ちることがある**（流し直すと通る。10/20 は通過）。
6. `BuildSwing.clip.txt`（依頼者が調整中・未コミット）は今は使っていない。残すか消すか依頼者に確認。
7. 依頼者の `TutorialStageLayout*.txt`（未コミット）は通しのチュートリアル用に残る。**これからの調整は `Tutorial1〜3Layout*.txt` の方**で行う（通しの方を直しても3つには反映されない）。
8. 以前からの課題: 設計勉強資料のパス表記が古い／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。分析書 §8 の未実装の演出。

---

## 6. 次に行う作業

1. 依頼者の実機確認の結果を反映する（§5-1・§5-3）。OK なら依頼者のフォルダで `git merge --ff-only claude-work`（依頼者のビルド中は行わない）、push も OK を待つ。
2. 10/21 の3つ（迫る壁・ゴールの演出・編集）の実機確認で出た修正を入れる（依頼者は「後で修正してもらう」と言っている）。編集の使える/使えないは `EditPatterns.txt` の `ALLOW`/`DENY`、リストは `LIST` で決める。審査会フィードバックの残り（できない理由のフィードバック・ゴール方向の誘導・建築の切り替えをマウスホイール・こわすと編集の違い・`CR_EX` の意図の伝え方）は依頼者と相談。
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
