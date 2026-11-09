# HANDOFF

更新日: 2026-11-09

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。報告には「実機確認」の手順を付ける。
- **今の状況**: 作業リスト 11/6〜11/8 と、そのあとの実装の順（① 名前の変更と上がるとげ → ② 砲台 → ③ 動く壁に乗る＋壊せるステージの壁 → ④ コントローラー）は**全部 `hatada` に取り込み済み**（`13eb532`）。**push はまだ**。依頼者が **11/09（月）に実機確認**する。やられた時の ② の形は「跳ねて落ちる」（style 0）で決定。
- **11/09**: 第2回審査会（11/14 土）に向けて、話の整理（`docs/第2回審査会_話の整理.md`）と**審査会モード**（`docs/審査会モード_仕様書.md`）を作った。審査会モードは `claude-work` のみ（`hatada` への取り込みは依頼者の OK 待ち・実機未確認）。

## 作業フォルダ（詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは絶対パスで Claude のフォルダを指す**。
- 始め: Claude のフォルダで `git merge hatada` → 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。**`Pad` のテストは `GameSettings.txt` を書き換えるので、流した後にもう一度写す**。
- 終わり: `claude-work` にコミット → 依頼者の「取り込んで」 → 依頼者のフォルダで `git merge --ff-only claude-work` → push も OK を待つ。取り込む前に `cl.exe` / `link.exe` が動いていないこと、未コミットのファイルと重ならないことを確かめる。
- **現在**: `hatada` = `claude-work` = `13eb532`（この HANDOFF の更新コミットは `claude-work` だけ）。`origin/hatada` = `13a29e1`（その先は全部未 push）。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Tutorial2Layout*.txt`（調整中）、`TutorialStageLayout*.txt` / `.hierarchy.txt`、`assets/animation/custom/BuildSwing.clip.txt`、`assets/texture/Title_BG.png.png`、`Stage1Layout_old*.txt`、`DebugBootScene.txt` / `DebugStage.txt` / `PlayerProgress.txt`。

---

## 0. 審査会モード（11/09。`claude-work`・実機未確認）

- Develop を `ShinsaMode.bat`（`--shinsa`）で起動 → タイトル → ステージセレクトはチュートリアル1 だけ → 1 → 2 → 3 → ステージ1。デバッグの窓は出さない。F2 で審査会パネル（押す時は Alt）、F3 で一時停止、F4 で観察カメラ（エディタと同じ操作）。11/09 の実機確認で、開始の演出でステージ名の文も出す・ボタン名・パネルを出していてもカメラが動く、を直した。中身は `scene/GameScene/GameScenePresentation.cpp` と `system/PresentationMode.h`。
- 当たり判定の見せ方は案C（依頼者が撮影を見て決定）。`COLLISION_VIEW 0|1` で台本からも出せる。
- テスト `Presentation`（分類 `shinsa`）。関係する11本は通過。タイトル・ステージセレクト・F2/F3・マウスでのパネル操作・ゆっくり再生の見た目・エディタで開いて戻る流れは台本で確かめられないので実機で見る。
- **11/09 動く壁に挟まれたら圧死**: `kill=0` の練習場の動く壁（チュートリアル2 `CR_PRACTICE`）で、押し出されてステージの外へ落ちていた。逃げ場が無くなったら `kill` に関係なく圧死にした（`ResolvePlayerVsCrushers`）。全ステージの動く壁7つを調べ、ほかは問題なし。テスト `CrusherSqueeze`。`TutorialScript` の FPS の確認（45）が 40 前後で落ちる（依頼者のゲームと録画が動いていた時）。push の前にゲームを閉じて流し直す。
- **11/09 実機確認の直し5つ**（`claude-work`・実機未確認）: ① やられた時の ② を「その場で点滅」に（`DeathHopStyle` を Apply To Stage で保存。初めの値 1）／② やられた時の向きのまま（カメラへ振り向かない）／③ やられた所の真上に天井がある時はカメラを上げない（真上の判定は細く。橋の横の溝では今までどおり上がる）／④ 動く壁の圧死は閉じてくる時と閉じて止まっている時だけ（開いていく途中の狭い隙間は押し返す）／⑤ 壁に押し付けて走る間はダッシュの姿勢にしない。テスト `CrusherOpening`・`DashWall`・`DeathSequence`（直した）。
- **11/09 コントローラーの実機確認の直し**（`claude-work`・実機未確認）: ② 階段の中ほどから横の壁をすり抜けた → 階段に埋もれた壁のマスを押し返さない判定を、マスの上端で見る（`ResolvePlayerCollision`）／③ 壁の上に置いた階段へ 30 までの差でも乗れなかった → 進めるかの判定は体の中心の真下が登れる高さなら前の端で見ない・階段の足場は 30 まで持ち上げる（`IsHeadInsideFloorSlab` / `TryGetFloorSupportTopY*`）。テスト `StairsWall`。① 後ろへ下がれず落下の姿勢で止まる は未再現（仕上げの低い動く壁 `CR_FIN` のレーンに置いた階段の上。依頼者に場所を聞いている）。調査用の台本命令 `LOG_STATE`。
- **11/09 当たり判定の見直し（分析）**（`claude-work`・実機未確認）: 依頼者「進む向きでキャラがすり抜けたりすり抜けなかったりする・建築同士の境目の判定が悪い」。建築ごとの当たり判定のワイヤフレーム（DebugUI の Player → Collision → `Building Collision Wire`／台本 `COLLISION_WIRE`）と、FPS を下げる台本の命令 `FRAME_SLEEP` を足した。調査の台本 `CollisionProbeScript.txt`（合否なし。`state_log.txt` に位置を書く）で、**前へダッシュ中に FPS が約 23 を下回ると、どの壁も抜ける**ことを確かめた（横の判定が動いた後の位置だけを見るため）。分析と、おすすめ（今は動きを細かく分けてすり抜けを止め、後で「掃いて当てて滑らせる」作りへ）、決めてほしいこと（進め方・扉の幅 30 と体の太さ 27.4）は `docs/当たり判定の見直し_分析.md`。**段1（すり抜けを止める）は実装済み**: 歩いた動きを体の半径の半分ずつに分けて押し返す（`PlayerBuildingCollisionComponent::ResolveWallsAlongMove`。ワープは分けない）。テスト `CollisionProbe`。扉の幅（30 と体 27.4）の決めと、段2・3（形を1つにまとめる・掃いて滑らせる）は依頼者の返事待ち。
- **11/09 設定画面の作り直し**（`claude-work`・実機未確認。`docs/コントローラー対応_仕様書.md` §8）: 依頼者の実機確認の指摘（保存・キャンセル・戻るが無い／英語／どの項目か分からない／感度を横と縦で分けたい／割り当てがやりにくい）と、依頼者の録画（Fortnite のボタン配置）に合わせた。下に 保存(Y・確認あり)／キャンセル(X)／戻る(B。未保存なら聞く)、タブ・項目・確認の窓を日本語、選んでいる行を黄色い枠、感度は `StickSensitivityX/Y`、割り当ては「行で A →どれかボタンを押してください→押したボタン」（ほかにも使っていれば確かめる・× で外す）。テスト `Pad`（前提の感度を `SET_PAD_SENSITIVITY 100 100` でそろえた）。**ほかの画面の英語（ポーズ・クリア画面の見出し・ロード・ステージセレクトの見出しとフリービルドの説明・進行バーの START/GOAL・TIME）は直すか依頼者に聞いている**。
- 依頼者が別に考えていること: Fortnite の面白さの一言（`docs/第2回審査会_話の整理.md` §5 の質問）。

## 1. 今回実装した内容（11/07〜11/08。すべて `hatada` に取り込み済み・実機未確認）

- **名前の変更: 迫る壁 → 動く壁**（`55d0c4b`）: 画面の文字（警告文・エディタ）と `Stage1Layout.objects.txt`（＋ `tests/` の写し）。ファイルの `CRUSHER`・コードの `Crusher*` はそのまま。
- **上がるとげ**（`55d0c4b`）: `SPIKES … rise=1`。下がって待つ → 予告（少し出て揺れる・音）→ 上がる → 上がって待つ → 下がる。床・階段を置いたマスはその下で止まる。予告の間はやられない。エディタのパレット「Rising Spikes」。仕様は `docs/動く壁と上がるとげ_仕様書.md` §2。
- **砲台**（`f9f9f79`）: objects の `TURRET`。決まった向きへ一定の間隔で撃つ（0.3 秒前に口が光る）。死因「撃たれて」。建てた物と `BREAKABLE` のステージのピースは3発で壊れる。弾で壊れたステージのピースはやり直し・Stop で戻る。エディタのパレット「Turret (砲台)」・ピースの「弾で壊れる (Breakable)」。仕様は `docs/砲台_仕様書.md`。
- **動く壁に乗る・壊せるステージの壁**（`57be2ae`）: 板の上面が足場。板の上では押されない・やられない・建築できない（「動く壁の上には置けない」）。`BREAKABLE` の壁・床は X で壊せる（茶色がかった仮の色）。止めていた物を壊すと閉じて待つ間でも板がまた進む（**プレイヤーの壁の受けも同じに変わった**）。仕様は `docs/動く壁に乗る_仕様書.md` §7。
- **コントローラー（Xbox 型・XInput）**（`13eb532`）: 読み取りは `system/GamepadInput` の1か所。左スティック移動・LS でダッシュ（切り替え）・右スティックでカメラ・A ジャンプ・RT/RB/LT で押した瞬間に置く（押し続けで連続）・Y 編集（右スティックで仮のカーソル・RT でなぞる・LT でリセット・十字でお手本）・X 壊す・View 戻す・B やめる・メニューでポーズ。タイトル・ステージセレクト・ポーズ・確認・クリア画面・設定の CONTROLLER タブ（感度・反転・デッドゾーン・割り当て。LB/RB でタブ、X で APPLY）。外れたらポーズ。札は最後に触った方。ImGui のコントローラー操作は切った（A の二重押しを防ぐ）。仕様は `docs/コントローラー対応_仕様書.md` §7。
- 秒数・感度・カーソルの速さ・音（`se_spike_warn` / `se_turret_fire` / `se_turret_hit`。合成した仮の音）・色の初めの値は Claude が決めた。**上がるとげ・砲台・壊せる壁・動く壁に乗る場面は、まだどのステージにも置いていない**。

---

## 2. 現在正常に動作している内容

- チュートリアル1〜3 とステージ1 の通しプレイ、1 → 2 → 3 → ステージ1 と続けて進む流れ（ゲーム・エディタ）。
- 建築（長押しの連続建築を含む）・編集・動く壁・とげ（上がるとげを含む）・砲台・落下・やられた時の演出・復活・ステージ外の制御・ゴール・クリア画面／ゲームオーバー画面・フェード・やることリスト・ゴールのアピール。
- コントローラー操作（台本の `PAD_*` で差し替えた値で確認。本物のコントローラーは未確認）。
- ステージエディタ、Animation Editor、遠隔検証サーバ、DebugScript の自走検証。

---

## 3. 主な変更ファイル（11/07〜11/08）

| ファイル | 内容 |
|---|---|
| `system/GamepadInput.h/.cpp`（新規） | XInput の読み取り・デッドゾーン・自走検証の差し替え |
| `system/GameSettings.h/.cpp` | `PadBind` / `StickSensitivity` / `StickInvertY` / `PadDeadZone`、`IsPadAction*` |
| `system/ImGuiSystem.cpp` / `game.cpp` / `TitleScene` / `StageSelectScene` | ImGui のコントローラー操作を切る・毎フレーム読む・メニュー操作 |
| `Component/Player/PlayerControllerComponent.*` / `system/TPSCamera.*` | スティックの移動・ダッシュ・カメラ |
| `Component/Player/PlayerGroundCollisionComponent.*` | 動く壁の上面を足場にする（`SetExtraSupport`） |
| `Component/Renderer/TurretRenderComponent.*`（新規）/ `SpikeFieldRenderComponent.*` | 砲台・上がるとげの見た目 |
| `Component/Building/BuildingPieceComponent.*` / `BuildingManager.*` / `BuildingTypes.h` | 弾の当たり・`isBreakable`・`FindBulletHit` |
| `GameObject/Stage/StageObjects.*` | `TURRET` / `SPIKES rise=1` の読み書き |
| `scene/GameScene/GameScene*.cpp/.h` | 上がるとげ・砲台・乗る・壊す・コントローラー（Build/Edit/Draw/Play/StageObjects/DebugScript） |
| `RisingSpikesScript.txt` / `TurretScript.txt` / `CrusherRideScript.txt` / `PadScript.txt` | テスト（分類 `spike` / `turret` / `crusher` / `pad`） |
| `docs/*_仕様書.md` / `docs/テスト一覧.md` / `CLAUDE.md` / `tools/run_all_tests.ps1` | 仕様・テスト一覧（全40本） |

---

## 4. 実施済みのビルド・テスト・検証

- `13eb532` の内容で Debug / Develop / Release x64 ビルド成功。
- **全40本のテストが通過**（`run_all_tests.ps1`、22.3 分。コントローラーのコミット直前）。
- 見た目（とげ・砲台・弾・ひび・壊せる壁の色・コントローラーの札とカーソル）は撮影で確認。**本物のコントローラー・実機の手触りは未確認**。

---

## 5. 未解決の問題

1. **`Tutorial2Layout.objects.txt` の「迫る壁」の文2か所**が残っている。依頼者がそのファイルをコミットしてから Claude が直す。
2. **コントローラーの残り**: 遠隔検証の `GET PAD` が無い／スティックのドリフトの測定（依頼者がつないでから `LOG PAD` 相当で測る）／タイトル・ステージセレクトの自動テストが無い／感度・カーソルの速さ・ダッシュの切り替えの手触り。
3. 仮の音（`se_stage_clear` / やることリスト / とげの予告 / 砲台 / やられた時 / ゲームオーバー）と、壊せる壁・ひびの色は差し替え前提。
4. 時間で測るテスト（`TutorialScript` の `ASSERT_GAME_FPS 45`・`EditorScript`・`DashGap`・`CrusherHint`）は PC の負荷で1回落ちることがある（単独の流し直しでは通る）。
5. 撮影で HUD が映らないことがある（10/31。原因は未調査）。
6. `Tutorial2Layout.txt` のチェックポイント（x 1170〜1440）が動く壁に重なったまま（コードで抜け道はふさいだ。縮めるかは依頼者）。
7. 以前からの課題: 階段の継ぎ目のうねり／ツールバーが幅1280pxで切れる／体の半径より狭い隙間をすり抜けることがある／`BuildSwing.clip.txt` を残すか未定／資料の他のページのスクショに古い照準が小さく写っている（撮り直すか未定）。

---

## 6. 次に行う作業

1. **11/09 の実機確認の結果を聞いて直す**: やられた時の演出・カメラ・照準に加えて、上がるとげ・砲台・動く壁に乗る・壊せる壁・コントローラーの手触り。実機確認チェックリスト https://claude.ai/artifact/DBvfRf8BcD22QQcmBTJmN5（`ArtifactData` で `checks` / `groupNotes`）に書いたと言われたら読む。
2. **push**: 依頼者の OK をもらってから（全40本は `13eb532` で通過済み。間に変更があれば流し直す）。
3. `Tutorial2Layout.objects.txt` の文の直し（§5 の 1）。
4. コントローラーの残り（§5 の 2）。
5. 新しいギミック（上がるとげ・砲台・壊せる壁・乗る動く壁）をステージに置くかは依頼者が決める。
6. 世界観と素材の方針（地面・壁・UI・音）。12月の最終審査に向けて仮の音も差し替える。

### 検証のコツ
- テストはふだん関係する分だけ（`-Tags` / `-Only`、バックグラウンドで）。全部流すのは push の前だけ。
- 台本の `WALK` はカメラの向き基準、`WALK x z 秒` の後は `WAIT`。ゴールは `WAIT_GAME_STATE clear`。台本の既定（旧レイアウト）は地面が無いので足場は `PLACE_GRID Floor`。
- コントローラーは `PAD_CONNECT 1` するまで外れている。ポーズ中も台本は進む。
- 資料用の撮影は台本の先頭に `DEBUG_UI off`。
- 依頼者のゲームを閉じない（`tools/tps.ps1 -StopGame` は使わない）。PowerShell の補助関数に `R` と `Rp` は使わない。
- LF に変わったファイルを `sed` で書き換えない（Edit を使う）。
- 動画は ffmpeg（`CLAUDE.md` §4.1）。このマシンに Python・Node・pdftoppm は無い（PDF は Edge の `--headless --print-to-pdf`、PowerPoint は COM）。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで関係するテストが通る（修正の途中は Develop のみ。取り込みの前に Debug / Release も）。push の前は全テスト。
- 新しい確認には逆の期待値（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` で動かす。不具合は**先に再現**してから直す。見た目の修正は撮影で確かめる。
- テストが落ちたら今回の変更が原因か切り分けて、正直に報告する。
- 新規 C++ は UTF-8 BOM 付き・`.vcxproj` と `.filters` に登録。CP932 / Shift_JIS のファイルはバイト単位で編集。
- 依頼者のフォルダは変えない（取り込み・push・依頼者のファイルの書き換えは OK をもらってから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。

---

## 8. リポジトリ外の成果物（`...\就職関連フォルダ\就職作品資料\`）

| 場所 | 内容 |
|---|---|
| `就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.6.pptx` | 提出用の資料（照準の撮り直しを反映した版。ver2.5 は前の版） |
| `就職作品動画\作品紹介動画_ver2.4.mp4` | 提出用の動画（80.9秒。条件は90秒以内） |
| `第2回審査会\10月10日以降の改造点_畑田櫂杜.pdf` | 提出物③（7ページ） |
| `ショートカット\AT13A_26_畑田櫂杜.url` | 相互評価のフォルダへ上げる URL のショートカット |
