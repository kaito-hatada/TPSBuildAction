# HANDOFF

更新日: 2026-10-04

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- **10/10 の第1回審査会までは [docs/第1回審査会_計画.md](docs/第1回審査会_計画.md) が最優先**（応用ステージを1つ作る・依頼者が作品を説明できるようにする・機能は 10/4 の夜で凍結）。会話は「ステージ用・勉強用・質問用」の3つに分け、**ビルド・テスト・コミットをするのはステージ用だけ**。最初の指示文は [docs/第1回審査会_会話の指示文.md](docs/第1回審査会_会話の指示文.md)。
- 参考資料: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）/ [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md) / **[docs/Fortnite_プレイヤー視点分析書.md](docs/Fortnite_プレイヤー視点分析書.md)**（建築・編集のアニメ・演出・カメラを Fortnite に寄せる時に読む。動画1＝プレイヤー視点・動画2＝ドローン0.5倍速。**§12.4 の訂正を優先**）

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは必ず絶対パスで Claude のフォルダを指す**。
- 作業の始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work`（ゲーム起動中でも可）→ push も確認してから。
- **現在: `hatada` は `504e07c`（当たり判定の3段）まで取り込み済み・push はまだ（`origin/hatada` より6コミット先）。`claude-work` はその先に「ステージ1 の橋の下をふさぐ壁（10/4）」が先行。取り込み・push は毎回 OK を待つ**。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、調整中の `TutorialStageLayout*.txt`（`.hierarchy.txt` も）、**`assets/animation/custom/BuildSwing.clip.txt`（依頼者が調整中）**、`assets/texture/Title_BG.png.png`、`DebugBootScene.txt` / `DebugStage.txt`（無害）。
- **依頼者はクリップ（`*.clip.txt`）を Animation Editor で自分で調整する**。Claude がクリップを書き換える時は、先に依頼者のフォルダの版を読み、未コミットの変更があれば扱いを確認する。

---

## 1. 今回実装した内容

### 10/4 迫る壁を「キャラが来る前から動く」ように（初見殺しをなくす）— 取り込み待ち

- 依頼者の指摘: キャラが来てから動くわな（Trap）は、初見の人がほぼ反応できない＝初見殺し。
- ステージ1 の CR_S1（区間1）・CR_S3（区間3）を `mode=Cycle` に。閉じる速さは今のまま、開いて待つ時間は CR_S1 = 4秒、CR_S3 = 3秒（閉じて待つ 1.5秒）。CR_FIN はもとから Cycle。
- 通しの台本は「迫る壁の外で止まって動きを見る → 開き切ったら（`WAIT_CRUSHER … OpenHold`）入る」に。`EXPECT_FAIL ASSERT_CRUSHER_PHASE … Armed` でわなでないことを確認。`Stage1EditorScript` の S1_BRIDGE_HOLE_FALL は `OBJ_SET CR_S3 openHold 100` + `CRUSHER_FORCE_PHASE OpenHold` で止める形に。
- **チュートリアルの CR_B も Cycle に（依頼者の許可を得て）**: 依頼者のフォルダの `TutorialStageLayout.objects.txt` の CR_B の1行だけ（`mode=Cycle`・`openHold=4`）を書き換えた（依頼者の未コミットのまま。ほかの行は触っていない）。`tests/TutorialStageLayout.objects.txt` も同じに。`TutorialScript` の「突っかい棒なしでやられる」は `openHold 100` で開き切らせ → 中へ TELEPORT → `CRUSHER_FORCE_PHASE Closing` に、T-4d は突っかい棒の後に `openHold 4` へ戻す形に。`TutorialPlaythrough` は迫る壁の外（x=560）で開き切るのを待ってから入る。
- 注意: 閉じている最中に `CRUSHER_FORCE_PHASE … OpenHold` にすると、板が閉じた位置のまま止まる（開かない）。開かせたい時は自然に開き切るのを `WAIT_CRUSHER … OpenHold` で待つ。

### 10/4 ステージ1 の橋の下へ入ってステージの下を歩けた（依頼者の動画）— 取り込み済み

- 症状: 区間3 で段1 の O11〜Q11 から奥へ歩くと、段2 の橋（O〜Q 12〜17）の下へ入り、緑の地面（高さ −3）へ落ちる。ステージ1 は `FALL_DEATH_Y` が無い（既定 −400）ので生きたまま、ステージの床（薄い板）の下を歩き回れた。見えない壁は XZ のマス（床・階段・とげ）で決まるので、橋のマスは「範囲の中」。
- 直し方: その線（z=990、x 1260〜1530）に**ステージの壁（灰色・編集不可）を3枚**（`0 1305/1395/1485 135 990 90 90 1 0`）。迫る壁 CR_S3 は高さ 181〜361 なので、この壁（90〜180）では止まらない。
- レイアウトから「段1 の床の隣が、床の無い範囲内のマス（とげ以外）」の辺を全部数えた → この3か所と、もとから壁がある区間2 の I→J の3か所だけ。
- `Stage1Layout.txt` と `tests/` の写しは 181行。台本の行数（`ASSERT_LAYOUT_LINES`）も合わせ、`Stage1ReloadScript.txt` に「奥へ走っても段1 の上で止まる」確認を追加。
- **外周の壁（10/4 依頼者指定「これ以外もステージ外に壁を」）**: 床がステージの外に面している辺の全部に灰色の壁（段1 の縁 70枚 = 高さ 90〜180、段2 の橋の縁 16枚 = 180〜270）。**迫る壁の板が待っている線（26か所）は除いた**（板は壁で止まる仕様なので、そこに壁があると板が動けない。板そのものが壁の代わり）。作り方は `debug_output/perimeter_walls.ps1`（作業用）。灰色だとスタートからゴールが見えなくなったので、**依頼者と決めて、スタートとゴールの間（D・E 列の1〜3行目）に面した6枚だけ半透明（ガラス、行末 `GLASS`）、ほかの外周80枚と橋の下の3枚は灰色のステージの壁**。ガラスの濃さは `g_glassAlpha`（既定 0.22。台本 `GLASS_ALPHA` で比べられる）→ 濃さは依頼者が写真で選ぶ。台本 `ASSERT_GLASS_PIECES n`。描画の部品に「奥行きを比べるが書かない」状態（`Renderer::SetDepthReadOnly`、`renderer.cpp` は CP932 なのでバイト単位で編集）と、`SceneBase::OnDrawAfterGameObjects` を追加。
- 調べる道具: 遠隔検証サーバに `GET INBOUNDS`（今の位置が見えない壁の内側か）。外周の全部の辺で外へ走らせて調べた（114か所、範囲の外へ出たまま歩ける所は無し。迫る壁に挟まれてやられた直後は一瞬外の位置になるが、すぐ復活地点へ戻る）。

### 10/3 当たり判定を高さ3段（脚・胴・頭）に（案B）— 取り込み待ち

- 依頼者の狙い: 審査会で当たり判定が大ざっぱに見えないように。4案（今 / 楕円柱 / 3段 / 骨に沿う / メッシュ）を Y Bot に重ねた図で比べ、依頼者が **案B** を選んだ。
- `PlayerBodyShape`（`BuildingManager.h`）: 脚（足元〜Leg Top）・胴（〜Torso Top）・頭（〜Head Top）の半径と高さ。壁のセルごとに、そのセルの高さ（上下の余白込み）に掛かる段の半径で押し返す（`RadiusForSpan`）。頭は床の板・天井・階段の裏だけ（壁には使わない）。
- **既定値では今までと同じ動き**（脚の半径が設定ファイルに無ければ胴と同じ）。Inspector の Collision に脚・胴・頭を スライダー＋直接入力 で並べ、`Fit To Model`（モデルから測った値: 脚 10/30・胴 9/46・頭 5/55）と `Reset To Default` のボタン。表示は 脚 = 黄緑・胴 = 黄色の円柱、頭 = 水色の球。
- テスト: 台本に `BODY_SHAPE`（実行中だけ上書き。`BODY_SHAPE restore` で戻す）と `ASSERT_WALL_PUSH`（壁の前に体を置いて押し戻されるか）。`DebugScript.txt` の最後に段ごとの確認（`EXPECT_FAIL` 付き）。既定値で9本、`Fit To Model` の値でも9本を流した。`TRACK_ASSERT` が失敗した時は全フレームの位置を `debug_output/track_last_fail.txt` へ書き出す。
- **細い値で見つかった不具合（直した）**: 頭の半径を 5 にすると、階段の手前の地面からジャンプして階段に乗った時に、その場で止まったあと階段を下へすり抜けた（EditorScript A7）。`IsHeadInsideFloorSlab` の階段の部分（踏み面が体に掛かる所へ進めない）が前への届きに頭の半径を使っていて、足場の判定と食い違ったため。**階段の部分は今までの値 10 に固定**（頭の半径の調整から切り離した）。回帰テスト `A7B_STAIRS_JUMP_THIN_HEAD`。
- 体の太さに依存していた期待値を2つ広げた（DebugScript C-6 止まった板の前で止まる位置 / EditorScript 階段の頂上の先の長さ）。どちらもすり抜けの検出の意味は同じ。
- 測り方: Blender で Y Bot の待機の姿勢の頂点を高さの段ごとに集め、腰の真下からの距離を測った（脚は つま先まで max 13・p95 8 / 胴は腕込み max 9 / 頭 max 5）。

### 10/3 編集で抜いた床へ落ちられない（依頼者の実機の報告）— 修正済み・取り込み待ち

- 症状: ステージ1 の区間3 で橋の端の床を編集で抜いても、キャラを動かしても下へ落ちない（Collision の値を変えても直らない）。
- 原因: 床に立てるかの判定（`BuildingManager::TryGetFloorSupportTopY` / `...AlongMovement`）が、**残っている床の各マス（1辺45）を足元の余裕（Foot Support Margin 18）だけ四角く広げて**いた。抜いたマスの両側の残りのマスから18ずつ広がるので、落ちられる場所が幅10前後しか残らなかった。**Collision Radius は床に立てるかの判定に使われていない**ので、変えても効かない。
- 直し方: 新しい `BuildingManager::TryGetFloorPieceSupportTopY`。**足元が床ピースの外周の内側なら余裕なし（真下のマスが残っているかだけ）、外周の外側だけ余裕18**。床の端に立てる今までの感触は同じ。隣の別の床ピースからの余裕は今までどおり。
- 確認: 抜いたマスの上の30か所へ瞬間移動して落ちるかを、残すマス4通りで調べた（直す前は落ちる所が細い帯だけ → 直した後は抜いた所のほぼ全部、隣の床から18以内だけ立ったまま）。`Stage1EditorScript.txt` に `S1_BRIDGE_HOLE_FALL` を追加。`EditorScript.txt` の C4（穴へ落ちる）は前より早く落ちるので、深さの期待値を広げた。

### 10/2 ステージ1 の構成（A案の改訂）— 依頼者の確認待ち

依頼者と決めた考え方: **1つの区間で、チュートリアルの操作を2つ「噛み合わせる」（片方がもう片方の条件を作る）**。
4案（A〜D）→ 絵コンテ（実際のゲーム画面）→ 依頼者が A を選び、区間2・3 を部品 2-A・3-A に差し替え。

| 区間 | 組み合わせ | 中身 |
|---|---|---|
| 1 止めて渡る | 壁建築 × 床建築 | わなの迫る壁の中にとげの穴(3マス)。手前で左右に突っかい棒 → 止まった隙間に床を3枚 |
| 2 登って開ける（高い扉） | 階段 × 壁編集 | 行き止まりの壁。下は灰色（編集不可）、上の段だけ木。階段で高さを作って木の壁を編集 → 段2 |
| 3 抜いて逃げる | 迫る壁 × 床編集 | 段2の橋でわなの迫る壁がゆっくり閉じる（closeSpeed 32 ≒ 3.7秒）。奥は壁。端の木目の床を抜いて段1へ |
| 仕上げ | ダッシュ | 周期の迫る壁を抜けてゴール（スタートのすぐ右に見えている） |

- データ: `Stage1Layout.txt`（267行・EDITABLE 6。10/4 に橋の下をふさぐ壁3枚＋外周の壁86枚）／`.objects.txt`（迫る壁3・とげ1・矢印4・リスポーンゾーン4）。作り方は Claude の作業用スクリプト（スクラッチ）で書き出した。**今後は依頼者がエディタで直すのが正**。
- 配置図の書き込み `tests/Stage1Layout.notes.txt`（`tools/stage_map.ps1 -Layout tests/Stage1Layout.txt` で自動で読む）。
- **矢印の中継地点の判定を直した**（`GameScene::UpdateStageGuide`）: 「手前の縁を越えた」判定が半平面だったので、ルートがスタートの近くへ戻る形だと開始直後に全部通過扱い（進捗バー 100%・矢印がゴールを指す）になっていた。来る道の近く（横に半径の2倍以内）だけに限定。
- 台本コマンド `SELECT_PATTERN floor_keep_N`（床の4マスのうち N 番目だけ残す。Debug/Develop のみ）。
- 分かったこと（ルール）: **床の編集は4マス全部は抜けない**（1/4 残る）→「天井を抜いて階段で登る」は成立しない（D案）。**とげの上に直接階段を置ける**。**プレイヤーが建てた壁も編集できる**。**床の真ん中の1マスを 3/4 抜いても、周りの床の足場の余裕で落ちにくい** → 区間3 は橋の端（奥が壁）の床を抜く形にした。
- 想定の解き方で通す時間（テストの最短）は約45秒。人が初見で遊ぶと 2〜3 分の見込み。長さ・難しさは 10/3〜10/4 に依頼者が実機で決める。
- 送った確認の材料: `debug_output/stage1_send/`（配置図・絵コンテ・上空を一周する動画・要所の写真をつないだ動画）。**連番撮影（SHOT SEQ）を回しながら通すと、撮影の引っかかりで区間2の階段の位置がずれて失敗した**ので、通しの動画は要所の写真をつないだ形にした。

### 9/30 夜 ステージ1 の組み込み — 取り込み済み（`87b8462`）

審査会に向けた応用ステージの「入れ物」。

- `StageId::Stage1`（列挙の末尾に追加）。`GetStageProfile()` に `Stage1Layout.txt`・objects を使う・EDITABLE を保存する、の1行。**新チュートリアルと同じ道を通るので、ゲームのロジックは増やしていない**（地面の大きさも新チュートリアルと同じ値を使う。ステージが x −565〜2635 / z −325〜3475 からはみ出す時だけ見直す）。
- 名前が要る所: ステージセレクト（2番目に「ステージ1」。プロトタイプ・フリービルドは1段下へ）／エディタの scene 切り替え／`GetCurrentStageDebugName`・`StageDisplayName`（`Stage1`）／`DebugStage.txt` の `Stage1`。
- `DebugStage.txt` を**エディタの自走検証（`TPS_ENABLE_EDITOR_SCRIPT=1`）でも読む**ようにした（エディタで Stage1 を開いてテストするため。環境変数のゲートは今までどおり）。
- データ: `Stage1Layout.txt`（幅3マス x 10行の床。高さ1段）＋ `Stage1Layout.objects.txt`（SPAWN 135,90,135 / GOAL 135,90,765 だけ）。固定した写し `tests/Stage1Layout*.txt`。
- テスト3本を追加（`run_all_tests.ps1` は9本）: `Stage1PlaythroughScript.txt`（歩いてゴール→クリア）／`Stage1EditorScript.txt`（エディタで開く→床・編集できる壁・とげ床・建築禁止を足す→Apply→Play でゴール）／`Stage1ReloadScript.txt`（保存したファイルをゲームとして読み直す）。
- `tools/run_test.ps1`: `-WorkOnCopy`（レイアウトを `debug_output/<名前>.work.txt` へ写してから開く。Apply しても元のファイルは変わらない）。`-Stage` を付けない時は残っている `DebugStage.txt` を消す。
- **`tools/stage_map.ps1`（新規）**: レイアウトのファイルから、真上から見た配置図（PNG）を描く（ゲームは起動しない）。列＝英字・行＝数字。計画 §8 の「確認の材料①」に使う。

### 9/30 建築・編集のアニメ — 実機確認 OK・push 済み

- **Fortnite の動画2本を分析**して分析書にまとめた（構成・秒の対応表・持ち替え/置く/編集の時間・カメラの画面内の位置・組み上がりの演出・今のゲームとの差）。
- **建築モード中は左手に設計図・右手に鉛筆を持って構える**（`BuildStance`）。編集中は設計図を少し下げる（`EditStance`）。
  - 新しい重ね方 **`blend=Hold`**: 腕（肩・腕・手・指）は**待機(Idle)の1コマ目＋ずらし量で置き換え**、胴体は Additive → 歩いても構えが崩れない。
  - ダッシュ中・よじ登り中は持ち物を消して素手。やめると `BuildReturn`（設計図が低い所から戻る）。
  - 状態は `GameScene::OnUpdate` の最後で `PlayerAnimationComponent::SetBuildPose(None/Build/Edit)` を毎フレーム渡す。
- 1回だけ重ねる動き: `BuildEquip`（建築モードに入った瞬間。設計図を右の顔の横へ縦に掲げて構える 0.45秒）/ `BuildPlace`（置いた時。鉛筆の右手を前へ）/ `BuildPlaceUp`（足元より 0.8マス以上高い所に置いた時。右手を上へ）/ `EditTap`（編集で新しいマスを選ぶたび・リセットした時）。**`BuildSwing` は置いた時に使わなくなった**（クリップは残っている）。
- **持ち物の描画** `PlayerAnimationComponent::DrawBuildProps`（青い設計図＋白い線・黄色い鉛筆）。手の骨の位置は新規 `CAnimationMesh::GetBoneModelMatrix`（CP932 のファイルなのでバイト単位で追記）。手首→中指の付け根＝10.16cm を基準に大きさを決める。
  - **設計図は左手のひらの上**（依頼者の指摘で2回修正）: 手の枠で中心 (3, 7, -4.5)cm・30x22cm。**ゲーム（左手系）では palm = finger × knuckle の + 側が手の甲、Blender（右手系）では + 側が手のひら** → `build_poses.py` の PROPS は z が逆（+4.5）。左手の指は -15°（曲げると指先が板を突き抜ける）。確かめる時は**真上から撮って板が手を覆っているか**見る。
- **クリップを作る新しい道具** `tools/anim_retarget/pose_ybot.py` ＋ 姿勢の定義 `build_poses.py`: 上腕・前腕・手の向き（体から見た方向）と指の曲げで Y Bot に姿勢を付け、ゲームの値に直してクリップを書く。
  - クリップ7本を書き直す: `blender -b --python tools/anim_retarget/pose_ybot.py -- tools/anim_retarget/build_poses.py assets/animation/custom`（**Animation Editor で手直しした版は上書きされるので注意**）。
  - 姿勢だけ描く（前・横・後ろ・ゲームのカメラ）: `... -- build_poses.py <出力> render stance,edit_tap`
- 検証用の台本コマンド `YAW_FOLLOW_DEADZONE <度>`（180 でカメラを回してもキャラが振り向かない＝横・前から撮れる）。DebugScript に `BuildPlace` / `BuildEquip` の確認（逆の期待値込み）を追加。

### それ以前（実機確認 OK・push 済み。要点のみ）
- **9/29 ステージ外の制御**: 範囲＝ステージの床・階段のマス＋とげ床（`StageBounds`、自動）。外へ出る動きの外向き成分だけ打ち消す見えない壁、ぶつかると赤い格子の板・警告文・SE。範囲外・建築禁止エリアは置けず「ブブッ」＋警告文。調整値は `StageBoundaryRenderComponent.cpp` 先頭の定数。検証 `ASSERT_STAGE_BOUNDS`。
- **9/29 ジャンプ**: `JumpAir` / `JumpLand` を UE5 の `MM_Jump` / `MM_Land` から `tools/anim_retarget/retarget.py` で写した（手順は `retarget.py` 冒頭と `csv2clip.sh`）。

### 骨の軸とゲームの値（確定。クリップを作る時に使う）
- 背骨 Spine/Spine1/Spine2・腰 Waist: X- = 前へ倒す。roll(Z)+ = 右へ傾く。Hips: Y が縦。
- 腕 Arm: **X+ = 主に横へ開く（少し前）、右腕 Z+ = 後ろへ**。太もも UpLeg: X- = 前へ。膝 Leg: X+ = 曲げる。指: 骨のローカル X で曲げる（親指は Z）。
- FBX（右手系）の骨ローカル回転を ZXY のオイラー (x, y, z) に分けると **ゲームの値 = (-x, -y, +z)**。X が ±90° を越えると Y・Z が暴れるので、大きく曲げる骨は曲げの軸だけに値を入れる。

---

## 2. 現在正常に動作している内容

- 本編の通しプレイ（新チュートリアル）: 移動・ジャンプ・落下・建築・編集・ギミック・ゴール・死亡と復活・ステージ外の制御。
- ステージ1（仮の直線通路）: ステージセレクトから選ぶ → スタート → ゴール → クリア。ステージエディタで開く・編集・Apply・Play。
- Y Bot のアニメ: 待機・歩き・後ろ歩き・横歩き・ダッシュ（始まり/終わり）・ジャンプ・着地・落下・よじ登り・**建築の構え/持ち替え/置く/頭上に置く・編集の構え/突き・ダッシュ中は素手→戻る**。
- Animation Editor（通常プレイ・ステージエディタ。`Hold` の切り替えも追加）、ポーズ画面・設定画面、遠隔検証サーバ、ステージエディタ。

---

## 3. 主な変更ファイル（9/30）

ステージ1 の組み込み:

| ファイル | 内容 |
|---|---|
| `scene/StageSelection.h` / `scene/GameScene/GameSceneInternal.h` | `StageId::Stage1`・`GetStageProfile()` の1行 |
| `scene/StageSelectScene.*` | 一覧の2番目に「ステージ1」 |
| `scene/GameScene/GameScenePlay.cpp` / `GameSceneDebugScript.cpp` | デバッグ名 `Stage1`・`DebugStage.txt`（エディタの自走検証でも読む） |
| `scene/StageEditor/StageEditorInternal.h` / `StageEditorPanels.cpp` | 表示名と scene 切り替え |
| `Stage1Layout.txt` / `Stage1Layout.objects.txt` / `tests/Stage1Layout*.txt`（新規） | 仮の配置と、テスト用に固定した写し |
| `Stage1PlaythroughScript.txt` / `Stage1EditorScript.txt` / `Stage1ReloadScript.txt`（新規） | 通し・エディタ・保存の読み直し |
| `tools/run_test.ps1` / `run_all_tests.ps1` / `stage_map.ps1`（新規） | `-WorkOnCopy`・9本・配置図 |

建築・編集のアニメ:

| ファイル | 内容 |
|---|---|
| `assets/animation/custom/BuildStance` / `EditStance` / `BuildEquip` / `BuildReturn` / `BuildPlace` / `BuildPlaceUp` / `EditTap` `.clip.txt`（新規） | 構え・1回の動き（`build_poses.py` から生成） |
| `tools/anim_retarget/pose_ybot.py` / `build_poses.py`（新規） | 姿勢の向き → Y Bot → クリップ。確認用の描画 |
| `Component/Player/PlayerAnimationComponent.*` | 構えの層・`Hold`・持ち物の描画・`SetBuildPose` |
| `system/CAnimationClip.h` / `CAnimationClipIO.cpp` / `Component/Player/PlayerAnimationEditor.cpp` | `blend=Hold` |
| `system/CAnimationMesh.h`（CP932） | `GetBoneModelMatrix` |
| `scene/GameScene/GameScene.cpp` / `GameSceneBuild.cpp` / `GameSceneEdit.cpp` / `GameSceneInternal.h` / `GameSceneDebugScript.cpp` | 構えの状態・置く/突くの再生・`YAW_FOLLOW_DEADZONE` |
| `DebugScript.txt` | `BuildPlace` / `BuildEquip` の確認 |
| `docs/Fortnite_プレイヤー視点分析書.md` / `docs/images/fortnite/` | 動画1・動画2 の分析と参考画像 |

新しいクリップを場面で再生するには `PlayOverlayClip("<名前>")` を1行足す（置いた時は `GameSceneBuild.cpp` の `TryPlacePreviewWall` の最後）。

---

## 4. 実施済みのビルド・テスト・検証

- ビルド: 9/30 夜 Debug / Develop / Release x64 成功（Develop / Release のリンクで `LNK4075`（directxtk.lib 由来。今回の変更とは無関係）が1件出る）。
- 10/2（ステージ1 の構成・矢印の判定の修正後）: Debug / Develop / Release ビルド成功。回帰テスト9本すべて通過（DebugScript 695・TutorialScript 427・TutorialPlaythrough 239・Prototype 30・TutorialEditor 318・EditorScript 2581・**Stage1Playthrough 177**・Stage1Editor 104・Stage1SavedReload 23）。
- 回帰テスト9本（Develop・9/30 夜 ステージ1 の組み込み後）: DebugScript 695/695・TutorialScript 427/427・TutorialPlaythrough 239/239・Prototype 30/30・TutorialEditor 318/318（14 PASS）・EditorScript 2581/2581（82 PASS）・**Stage1Playthrough 35/35・Stage1Editor 105/105（4 PASS）・Stage1SavedReload 23/23**。
  - **TutorialScript の `ASSERT_GAME_FPS 45`（36 行・139 行）は、この PC の調子で落ちることがある**。9/30 夜は 30〜40 FPS で2回落ち、3回目に通った。**ステージ1 の変更を外したビルドでも同じ行で落ちた（39.6 FPS）ので、変更とは無関係**。依頼者のゲームは起動していなかった。
  - **DebugScript 320 行（迫る壁の `ASSERT_LIVES 8`）は時間で進むのでたまに落ちる**（依頼者のゲームが起動中だと落ちやすい）。流し直すと通る。EditorScript `ASSERT_MIN_FPS 40` も依頼者のゲーム起動中は落ちる。
- ステージセレクトの画面（一覧の「ステージ1」と説明文）は自動では撮れない（GameScene の外には撮影の経路が無い・自動起動中は本物の入力を読まない）。**依頼者の実機確認が必要**。
- 見た目: Blender で姿勢を前・横・後ろ・ゲームのカメラから描き、動画1（t=132.7 後ろ）・動画2（262 正面・309 横）と並べて調整。ゲームで FreeBuild を横・前・後ろ・真上から撮影（構え・歩き・持ち替え・置く・頭上・ダッシュ・編集の構えと突き・設計図が手のひらに載ること）。依頼者の実機確認 OK。

### 検証のコツ
- 遠隔: bash から `(powershell -ExecutionPolicy Bypass -File tools/tps.ps1 -Start -Config Develop -Stage FreeBuild > /dev/null 2>&1 &)` で起動し `PING` が通るまで待つ。**`-StopGame` は依頼者のゲームも閉じるので使わない**（パスが `TPSBuildAction_claude` の exe だけ止める）。
- 建築アニメの撮影: FreeBuild の中心 `TELEPORT 1035 0 1035`（2000 だと地面の外で落ちる）→ `YAW_FOLLOW_DEADZONE 180` → `FACE_YAW 0` のまま `CAMERA_YAW 0/270/180`（後ろ/右横/前）。1回の動きは `OVERLAY_PLAY <名前>` → `SHOT SEQ 0.05 10 <名前>`。クリップは起動時にだけ読むので、書き直したらゲームを起動し直す。
- 本物のジャンプは `KEY SPACE`。動画は ffmpeg（`CLAUDE.md` §4.1。`drawtext` は使えない）。

---

## 5. 未解決の問題

1. **`BuildSwing.clip.txt`（依頼者が調整中・未コミット）は今は使っていない**。残すか消すか依頼者に確認。
2. ツルハシ・武器が無いので、ツルハシへの持ち替え（`BuildEquip` の逆）は無い。
3. 分析書 §8 の未実装の候補: 見上げ・見下ろしで背骨を反らす層（§3.6）、置いた後の組み上がりの演出（§4.2。約2秒で丸太が足される）、編集の確定・リセット後の組み上がり、オレンジの光（§4.3）、カメラの画面内の位置（Fortnite は頭の上が縦42%・今は50%）。
4. リプレイでは確認できなかった物（編集の格子・HUD・SE・置けない時のプレビュー）は、依頼者が普通のプレイを音ありで録れば分析できる（分析書 §10）。
5. 依頼者の `GameSceneDebugSettings.txt` は `PlayerJumpPower 420` / `PlayerGravity 980`（コードの既定値は 327 / 595）。合わせるかは依頼者の判断。
6. 依頼者の環境で Develop が 55 FPS 前後になることがある。
7. 以前からの課題: 設計勉強資料のパス表記が古い（`tools/study_deck.json`）／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。

---

## 6. 次に行う作業

0. **審査会（10/10）まで**: [docs/第1回審査会_計画.md](docs/第1回審査会_計画.md) のとおり進める。§5-3 の演出などは凍結。下の 1〜4 は審査会の後。
   1. ~~応用ステージ（`Stage1`）の組み込み~~ → 済み・取り込み済み。
   2. ~~構成~~ → 10/2 決定・配置済み（§1）。**依頼者の直しを待つ**（直す所はマス名「区間2の I16」等で来る）。新しいギミックは作らない。
   3. 配置したら `Stage1Layout*.txt` → `tests/` の写し → `Stage1PlaythroughScript.txt`（想定の解き方で通す）→ `Stage1EditorScript.txt` / `Stage1ReloadScript.txt` の行数を合わせる。
   4. 計画 §8 の確認の材料を `SendUserFile` で送る: ①配置図（`tools/stage_map.ps1`）②上空からの動画・クリアまで通す動画（`SHOT SEQ` → ffmpeg）③区間ごとのチェックリスト。送ったら `PushNotification` でスマホへ知らせる。
   5. 依頼者の直しを反映して送り直す。操作感・難しさの最終判断は 10/3〜10/4 に依頼者が実機で行う。
1. 依頼者の次の指示を確認する（候補: §5-3 の演出・背骨の層・カメラ位置、§5-1 の `BuildSwing` の扱い）。
2. 建築・編集のアニメを直す時は `build_poses.py` の値を変えて `pose_ybot.py` で書き出し、参考動画と同じ角度で並べる（Animation Editor で依頼者が手直しした版がある時は、その版を正とする）。
3. 第1回審査会（10/10）に向けた資料・紹介動画の仕上げ（ジャンプ・建築アニメが新しくなったので撮り直すか確認）。
4. 以前からの課題（§5-7）から選んで対応。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（C++ を変えた時。通常の出力先）。
- **回帰テスト9本（既存6本＋ステージ1の3本）が全件通過**（依頼者のゲームを閉じた状態で）。新しい検証には逆の期待値の確認（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` か `KEY` で実際に動かして確かめる。
- テストが落ちた時は、まず「今回の変更が原因か」を切り分ける（流し直す・変更を戻して流す）。環境要因なら報告に根拠を添える。
- 見た目の修正は、**直す前の症状を撮影で再現**し、直した後も撮影で確かめる。参考動画と同じ角度で並べる。持ち物の位置は真上からも撮る。
- 新規 C++ ファイルは **UTF-8 BOM 付き・CRLF**。CP932 のファイルはバイト単位で編集する。`.vcxproj`（BOM なし）と `.vcxproj.filters`（BOM あり）の**両方**に登録する。
- 検証は**遠隔サーバを第一手段**にする。資料用の画面は `DEBUG_UI off` で撮る。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。

---

## 8. リポジトリ外の成果物・素材

| 場所 | 内容 |
|---|---|
| `C:\Users\kaito\Downloads\Fortnite   2026-09-29 23-30-36.mp4` | Fortnite 動画1（リプレイ・プレイヤー視点 237秒） |
| `C:\Users\kaito\Downloads\Fortnite   2026-09-29 23-45-54.mp4` | Fortnite 動画2（リプレイ・ドローン 0.5倍速 481秒） |
| `C:\Users\kaito\Videos\Captures\編集済み\TPSBuildAction_紹介動画.mp4` | 紹介動画 A案（字幕あり）。同フォルダに B案・字幕ファイル |
| `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx` | 就職作品の説明資料（16枚。4つのピラー）。同フォルダに設計勉強資料（パス表記が古い） |
| `C:\Users\kaito\Downloads\UE_*.FBX` | UE のジャンプ・落下・着地 |

- ツール: ffmpeg（`CLAUDE.md` §4.1）・Blender 5.2（`C:\Program Files\Blender Foundation\Blender 5.2\blender.exe`、`-b --python`）。**Python と poppler は無い**（Python は Blender の中のものを使う）。
