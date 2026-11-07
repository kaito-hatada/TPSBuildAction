# HANDOFF

更新日: 2026-11-07

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。報告には「実機確認」の手順を付ける。
- **今の状況**: 作業リスト 11/6〜11/8 の 1〜6 は `hatada` に取り込み済み（`205326c`）。依頼者が 11/09（月）に実機確認する。やられた時の ② の形は「跳ねて落ちる」（style 0）のままで決定。**次の実装の順**: ① 名前の変更（迫る壁→動く壁）と上がるとげ（11/07 `hatada` に取り込み済み）→ ② 砲台（11/07 `hatada` に取り込み済み）→ ③ 動く壁に乗る＋壊せるステージの壁（11/07 `hatada` に取り込み済み）→ ④ コントローラー（11/08 `claude-work` で実装。取り込みは依頼者の OK 待ち）。
- **名前の変更の残り**: `Tutorial2Layout.objects.txt` の文2か所は、依頼者がそのファイルをコミットしてから直す（G1）。

## 作業フォルダ（詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは絶対パスで Claude のフォルダを指す**。
- 始め: Claude のフォルダで `git merge hatada` → 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 終わり: `claude-work` にコミット → **依頼者の OK** → 依頼者のフォルダで `git merge --ff-only claude-work` → push も OK を待つ。取り込む前に `cl.exe` / `link.exe` が動いていないこと、未コミットのファイルと重ならないことを確かめる（`MSBuild` は VS の待機プロセスのことがある）。
- **現在**: `hatada` = `57be2ae`（動く壁に乗るまで）。`origin/hatada` = `13a29e1`（その先は全部未 push。push の前に全テスト）。`claude-work` はその先にコントローラー対応がある。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、`Tutorial2Layout*.txt`（調整中）、`TutorialStageLayout*.txt` / `.hierarchy.txt`、`assets/animation/custom/BuildSwing.clip.txt`、`assets/texture/Title_BG.png.png`、`Stage1Layout_old*.txt`、`DebugBootScene.txt` / `DebugStage.txt` / `PlayerProgress.txt`。

---

## 1. 今回実装した内容

- **コントローラー対応**（11/08。`claude-work`・本物のコントローラーでは未確認）: Xbox 型（XInput）。歩く・押し込みダッシュ・カメラ・A ジャンプ・RT/RB/LT で押した瞬間に置く・Y 編集（右スティックで仮のカーソル・RT でなぞる・LT でリセット）・X 壊す・View 戻す・B やめる・メニューでポーズ。タイトル・ステージセレクト・ポーズ・確認・クリア画面・設定の CONTROLLER タブ（感度・反転・デッドゾーン・割り当て）。外れたらポーズ。札は最後に触った方。テスト `Pad`（台本で値を差し替え）。速さ・感度の初めの値は Claude が決めた。残り: 遠隔検証の `GET PAD`、ドリフトの測定（つないでもらってから）、タイトル・ステージセレクトの自動テスト。詳細は `docs/コントローラー対応_仕様書.md` §7。
- **動く壁に乗る・壊せるステージの壁**（11/07。`claude-work`・実機未確認）: 板の上面が足場（伸びると橋）。板の上では押されない・やられない、引っ込むと落ちる、板の上には置けない（「動く壁の上には置けない」）。`BREAKABLE` のステージの壁・床は X で壊せる（茶色がかった仮の色）。壊すと閉じて待つ間でも板がまた進む（**プレイヤーの壁の受けも同じに変わった**。今までは次の回まで止まったまま）。やり直し・Stop で戻る。まだステージに乗る場面は無い。ジャンプの高さの調整は依頼者。詳細は `docs/動く壁に乗る_仕様書.md` §7。テスト `CrusherRide`。
- **砲台**（11/07。`claude-work`・実機未確認）: objects の `TURRET`。決まった向きへ一定の間隔で撃つ（撃つ前に口が光る）。当たるとやられる（死因「撃たれて」）。建てた壁・床・階段と `BREAKABLE` の付いたステージのピースは3発で壊れる（当たるたびに赤く光り、2発目から暗い赤が混ざる）。床の編集で開けたマスだけ弾が抜ける。弾で壊れたステージのピースはやり直し・エディタの Stop で戻る。エディタのパレット「Turret (砲台)」・Inspector・ピースの「弾で壊れる (Breakable)」。見た目（箱と筒・橙の弾）、音（`se_turret_fire.wav` / `se_turret_hit.wav`）、ひびの色の濃さは Claude が決めた仮の物。まだどのステージにも置いていない。詳細は `docs/砲台_仕様書.md`。テスト `Turret`（分類 `turret`）。
- **上がるとげ**（11/07。`claude-work`・実機未確認）: `SPIKES … rise=1` で、床の下から周期で上がるとげ（下がって待つ → 予告 → 上がる → 上がって待つ → 下がる）。床・階段を置いたマスはその下で止まる。エディタのパレット「Rising Spikes」と Inspector。予告の音 `se_spike_warn.wav` は合成した仮の音。秒数の初めの値・予告の出る量（15%）・揺れ・音の聞こえる距離（6マス）は Claude が決めた値。まだどのステージにも置いていない。詳細は `docs/動く壁と上がるとげ_仕様書.md` §2。テスト `RisingSpikes`（分類 `spike`）。
- **名前の変更: 迫る壁 → 動く壁**（11/07。`claude-work`）: 画面の文字（警告文・エディタ）と `Stage1Layout.objects.txt`（＋ `tests/` の写し）の文。

### 以前の内容（10/31〜11/06）

- **長押しの連続建築**（`e5c431d`）: 建築中に左クリックを押し続けると、プレビューが緑になるたびに置く。2個目まで 0.18 秒、以降 0.10 秒（`GameSceneBuild.cpp` の `kBuildHoldFirstDelaySeconds` / `kBuildHoldRepeatSeconds`。Claude が決めた値）。建築中に押し始めた時だけ続ける（編集・ポーズ・やられた後は解除）。長押し中は置けなくても音と警告を出さない。Enter は1回で1個のまま、ステージ作成モードでは続けない。
- **俯瞰カメラ中は操作の UI を消す**（`51529fa`）: 演出カメラ（flyover / overhead）の間は照準・編集/こわすの札・操作ガイド・建築バーを描かない。11/02 の実機確認の指摘で**ハートと進行バーも消した**（`claude-work` のみ。`hatada` への取り込みは依頼者の OK 待ち）。ステージの文は残す。`CAMCUE style=turn` はそのまま。
- **ダッシュで1マスの隙間を渡れないようにした**（11/02。`claude-work` のみ。取り込みは依頼者の OK 待ち・実機未確認）: 足場から歩いて外れて落ちている間は、足元より上の床へ引き上げない。全30本通過。階段が向こう岸の隙間は対象外なので今も渡れる可能性がある。編集で開けた床の穴をダッシュで越えられないことは未テスト。
- **床の端に立てる広さを足元の円に**（11/02。`claude-work` のみ・実機未確認）: 四角の余裕18 → 円の半径8（Claude が決めた値。足の大きさは体の比率からの見積もり）。依頼者の `GameSceneDebugSettings.txt` は 18 のままなので、8 へ変えないと効かない。壁は上に床がある時だけ、着地の直前に押し戻さない。
- **地面のちらつき**（11/05。`claude-work` のみ・実機未確認）: テクスチャに縮小版（ミップマップ）を作った。撮影で比べると遠くの床のちらつきが 5.64 → 1.47、右の壁が 3.93 → 2.17（細かい模様のフレーム間の変化）。
- **テスト**: ウィンドウは透明で開く。一覧と選び方は `docs/テスト一覧.md`（全36本。全部流すのは push の前だけ）。
- **作業リスト 11/6〜11/8 の 1〜6**（11/06。`claude-work`。実機未確認）: 結果画面・やられた演出の間はカメラを回さない／やられた時は演出カメラで上へ引いて見下ろす＋やった動く壁を止める／② の3つの形を切り替えられる（依頼者が選ぶ）／照準を線と図形で描く／資料 ver2.6.pptx（14ページの4枚と10ページの1枚を撮り直し。他のページのスクショにも小さく古い照準が写っている）。台本の命令 `MOUSE_MOVE`・`CAMERA_YAW_MARK`・`ASSERT_CAMERA_YAW_CHANGED`・`DEATH_HOP_STYLE`・`ASSERT_CURSOR_PLACEABLE`・`CURSOR_SCALE` を足した。
- **チラつきの調査と直し**（11/06。`hatada` に取り込み済み）: `ZFIGHT_CHECK` で全ステージを調べ、迫る壁の板・帯の端と、チュートリアル3 の西の床のずれを直した。床の端が壁の上に乗る所（幅0.5）はそのまま。
- **ロードの短縮・ゲームオーバー画面・やられた時の演出**（11/06。`claude-work` のみ・実機未確認）: キャラのモデルを使い回す（2回目から約1.9秒短い）・ロード画面は最低1秒で読み込みと重ねる／ゲームオーバーはクリア画面と同じ作りの赤い帯／やられた時は 止まる → 跳ねて落ちる → 黒い丸 → 復活して丸く開く。秒数・跳ねる高さ・音（`se_player_down.wav` / `se_game_over.wav`。合成した仮の音）は Claude が決めた値。最初の1回のロード（約3.2秒。シェーダーの準備が約1秒）は短くしていない（タイトル画面で先に読む案は未実装）。`GameOverScene` は使わなくなったが、ファイルは残してある。
- **エディタの未保存の警告と保存の一本化**（11/04。`claude-work` のみ・実機未確認）: 上のバーに未保存の表示、離れる時の確認、設定値も Apply To Stage で保存。ウィンドウの × の確認は台本で確かめられないので実機で見る。Reset はステージの配置だけを戻し、設定値は戻さない。
- **階段へのジャンプ**（11/02。`claude-work` のみ・実機未確認）: 足元が踏み面より上なら進めて着地できる（9/17 の決まりを依頼者の OK で変更）。ジャンプで踏み面の少し下（12）まで来たら着地する。止められても上昇は止めない。
- **移動の調整**（11/02。`claude-work` のみ・実機未確認）: 迫る壁のレーンの中ではチェックポイントを更新しない／横 0.7・後ろ 0.6 の速さの倍率／離した時の減速 歩き 0.06 秒・ダッシュ 0.08 秒（値は Claude が決めた。Inspector の Movement）。ダッシュの加速は実機を見てから決める。`Tutorial2Layout.txt` のチェックポイント（x 1170〜1440）は迫る壁に重なったままなので、依頼者が縮めるかを決める（コードの修正で抜け道はふさいだ）。
- **テスト用の命令**: `HOLD_PLACE on|off` / `ASSERT_PLAYER_PLACED_MIN` / `ASSERT_CUE_CAMERA_PLAYING`。テスト `BuildHold` / `CueHud` を `run_all_tests.ps1` に追加（全29本）。

---

## 2. 現在正常に動作している内容

- チュートリアル1〜3 とステージ1 の通しプレイ、1 → 2 → 3 → ステージ1 と続けて進む流れ（ゲーム・エディタ）。
- 建築（長押しの連続建築を含む）・編集・迫る壁・とげ・落下・復活・ステージ外の制御・ゴール・クリア画面・フェード・やることリスト・ゴールのアピール。
- ステージエディタ、Animation Editor、遠隔検証サーバ、DebugScript の自走検証。

---

## 3. 主な変更ファイル

| ファイル | 内容 |
|---|---|
| `scene/GameScene/GameSceneBuild.cpp` | 長押しの処理・`TryPlacePreviewWall(silentIfDenied)` |
| `scene/GameScene/GameScene.h` / `GameScene.cpp` | 長押しの状態・`IsStageCueCameraPlaying`・ポーズ中の解除 |
| `scene/GameScene/GameSceneDraw.cpp` | 俯瞰中は操作の UI を描かない（`DrawGameUI`） |
| `scene/GameScene/GameSceneDebugScript.cpp` / `GameSceneStageObjects.cpp` | テスト用の命令 |
| `BuildHoldScript.txt` / `CueHudScript.txt` / `tools/run_all_tests.ps1` | テスト |
| `CLAUDE.md` | 俯瞰中の UI の仕様を追記（長押しの仕様は依頼者の手触り OK の後に追記） |

---

## 4. 実施済みのビルド・テスト・検証

- `51529fa` で Debug / Develop / Release x64 ビルド成功。
- 通過したテスト: `DebugScript` / `TutorialScript` / `Stage1Answers` / `BuildWheel` / `BuildHold` / `DenyReason`（`e5c431d`）、`CueHud` / `GuideArrow` / `Tutorial1Playthrough` / `CrusherHint` / `TutorialChain`（`51529fa`）。撮影用に `DEBUG_UI off` を足した写しで通し3本・`Stage1Playthrough`・`EditPattern`・`EditReEdit`・`ClearScreen` も最後まで進んだ。
- **全29本は未実行**（全部を通した最後は `13a29e1` の27本）。
- 俯瞰中の UI は修正前後の撮影で確認。**どちらの修正も実機（本物のマウス）は未確認**。

---

## 5. 未解決の問題

1. **撮影で HUD が映らないことがある**: 10/31 に `DEBUG_UI off` を足して撮った時、前半（チュートリアル1〜3・`EditPattern`・`EditReEdit`・`CrusherHint`）はハートも含めて HUD が無く、ステージ1 以降の台本では出ていた。原因は未調査（俯瞰の修正はハートを消さないので別の原因と見ている）。実プレイで起きるかも未確認。
2. **`se_stage_clear.wav` と やることリストの音は合成した仮の音**。
3. `CrusherHint` の最後の確認（時間で測る）が全テストの中で1回だけ落ちたことがある（単独の流し直しでは通る）。`TutorialScript` の `ASSERT_GAME_FPS 45` も PC の負荷で落ちることがある。
4. 依頼者の `TutorialStageLayout*.txt` は通しのチュートリアル用。実際の調整は `Tutorial1〜3Layout*.txt` で行う。`tests/TutorialStageLayout*` の古い写しは CR_B・CR_EX の後ろが開いている（ステージセレクトに出ないので未修正）。
5. ポーズの「やり直し」は依頼なしで「もう一度」と同じにした（自分で建てた物も消える）。実機で未確認。
6. 動画 ver2.4 の音のつなぎ目（77秒あたりと最後の約3.5秒）は Claude には聞けない。
7. 以前からの課題: 階段の継ぎ目のうねり／ツールバーが幅1280pxで切れる／体の半径より狭い隙間をすり抜けることがある／`BuildSwing.clip.txt` を残すか未定。

---

## 6. 次に行う作業

**11/6 夜〜11/8 は [docs/作業リスト_1106-1108.md](docs/作業リスト_1106-1108.md) の順に作業する**（やられた時のカメラ・迫る壁・跳ねる演出・結果画面のカメラ・カーソル・資料の差し替え。依頼者の決定 D1〜D4 待ちの項目あり）。

1. **実機確認**: 長押しの連続建築（床を伸ばす・壁を L 字・階段・短いクリックで1個だけ・編集の決定を押したままで置かれない）と、俯瞰中の UI。手触りの OK が出たら `CLAUDE.md` §3 に長押しの仕様を足す。
2. **push**: 全29本を流してから、依頼者の OK をもらって `hatada` を push する。
3. **世界観と素材の方針を決める**（地面・壁・UI・音。依頼者が希望。`skyPS.hlsl` の定数で雰囲気を変えられる）。12月の最終審査に向けて、仮の音も差し替える。
4. **実機確認チェックリストを読む**: https://claude.ai/artifact/DBvfRf8BcD22QQcmBTJmN5（`ArtifactData` で `checks` / `groupNotes`。依頼者が書いたと言ったら読んで直す）。
5. お手本プレイは入れるか未定。

### 検証のコツ
- テストはふだん関係する分だけ（`-Tags` / `-Only`）。全部流すのは push の前と大きな変更の後だけ。
- 台本の `WALK` はカメラの向き基準で、`WALK x z 秒` の後は `WAIT` で待つ。`ASSERT_PLAYER_Y` はエディタ専用（ゲームは `ASSERT_POS_RANGE y …`）。ゴールは `WAIT_GAME_STATE clear` で待つ。
- 台本の既定（旧レイアウト）は地面が無いので、足場は `PLACE_GRID Floor` で作る。
- 資料用の撮影は台本の先頭に `DEBUG_UI off`（デバッグ窓が消える。§5 の 1 に注意）。
- 依頼者のゲームを閉じない（`tools/tps.ps1 -StopGame` は使わない）。PowerShell の補助関数に `R` と `Rp` は使わない（別名とぶつかる）。
- 動画は ffmpeg（`CLAUDE.md` §4.1）。ウィンドウの録画は `gdigrab`（`title=TPSBuildAction`）。このマシンに Python・Node・pdftoppm は無い（PDF は Edge の `--headless --print-to-pdf`、PowerPoint は COM で使える）。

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
| `就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.5.pptx` / `.pdf` | 提出用の資料（18ページ） |
| `就職作品動画\作品紹介動画_ver2.4.mp4` | 提出用の動画（80.9秒。ver2.3 からステージ1 を切った。条件は90秒以内。ver2.3 は120秒） |
| `第2回審査会\10月10日以降の改造点_畑田櫂杜.pdf` | 提出物③（7ページ。元の HTML はセッションの一時フォルダにあり残らない） |
| `ショートカット\AT13A_26_畑田櫂杜.url` | 相互評価のフォルダへ上げる URL のショートカット |
