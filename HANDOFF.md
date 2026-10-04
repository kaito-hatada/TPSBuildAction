# HANDOFF

更新日: 2026-10-04

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- **10/10 の第1回審査会までは [docs/第1回審査会_計画.md](docs/第1回審査会_計画.md) が最優先**（応用ステージ・依頼者が作品を説明できるようにする・**機能は 10/4 の夜で凍結**）。会話は「ステージ用・勉強用・質問用」の3つ。**ビルド・テスト・コミットはステージ用だけ**（指示文は [docs/第1回審査会_会話の指示文.md](docs/第1回審査会_会話の指示文.md)）。
- 参考資料: `docs/` のチュートリアル実装仕様書 / シャドウマップ仕様書（シェーダーを触る前に必ず読む）/ カメラ仕様書 / TCP検証サーバ仕様書 / Fortnite_プレイヤー視点分析書（§12.4 の訂正を優先）。

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは絶対パスで Claude のフォルダを指す**。
- 始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（コミットしない）。
- 終わり: `claude-work` にコミット → **依頼者の OK** → 依頼者のフォルダで `git merge --ff-only claude-work` → push も OK を待つ。
- **現在: `hatada` = `claude-work` = `c2ed744`（取り込み済み）。push はまだ（`origin/hatada` より12コミット先）→ 依頼者の OK 待ち**。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、`TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`（調整中）、`assets/animation/custom/BuildSwing.clip.txt`（調整中）、`assets/texture/Title_BG.png.png`、`DebugBootScene.txt` / `DebugStage.txt`（無害）。
  - **例外**: 10/4 に依頼者の許可を得て、`TutorialStageLayout.objects.txt` の **CR_B の1行だけ** Claude が書き換えた（`mode=Cycle`・`openHold=4`。未コミットのまま。ほかの行は依頼者の調整のまま）。
- 依頼者はクリップ（`*.clip.txt`）を Animation Editor で自分で調整する。書き換える時は先に依頼者の版を読む。

---

## 1. 今回実装した内容（10/3〜10/4。すべて取り込み済み）

### ステージ1（応用ステージ）の仕上げ
- 構成（10/2 確定）: 区間1 止めて渡る（壁建築×床建築）/ 区間2 高い扉（階段×壁編集）/ 区間3 抜いて逃げる（迫る壁×床編集）/ 仕上げ ダッシュ。配置図の書き込み `tests/Stage1Layout.notes.txt`、配置図 `tools/stage_map.ps1 -Layout tests/Stage1Layout.txt`。
- **迫る壁は全部 `mode=Cycle`（初見殺しにしない。`CLAUDE.md` §3.1 に決まりとして記載）**: CR_S1 開いて待つ4秒 / CR_S3 3秒 / CR_FIN 2秒。チュートリアルの CR_B も Cycle（開いて待つ4秒）。
- **ステージの外へ出られないように壁**: 区間3 の橋の下（z=990 の3枚・灰色）＋外周の全辺（86枚）。外周のうち**スタートとゴールの間（D・E 列の1〜3行目）に面した6枚だけ半透明（ガラス）**、残りは灰色。迫る壁の板が待つ線（26か所）は壁を置かない（板が動けなくなるため。板が壁の代わり）。`Stage1Layout.txt` は 267行。
- **半透明（ガラス）の壁**: レイアウト行末 `GLASS`（`BuildingPiecePlacement::isGlass`）。見た目だけ（当たり判定・迫る壁が止まる・建築判定は普通の壁と同じ）。影なし・カメラは通り抜ける。最後にまとめて奥行きを書かずに描く（`BuildingPieceComponent::DrawDeferredGlass`、`Renderer::SetDepthReadOnly`、`SceneBase::OnDrawAfterGameObjects`）。エディタ Inspector の「半透明（ガラス）」で切り替え。濃さ `g_glassAlpha` 既定 0.22。
- 編集で抜いた床のマスへ落ちられない不具合: 足元の余裕（18）は床ピースの外周の外側だけ（`TryGetFloorPieceSupportTopY`）。

### 当たり判定を高さ3段（脚・胴・頭。案B）
- `PlayerBodyShape`（`BuildingManager.h`）。壁はセルの高さに掛かる段の半径で押し返す。頭は床の板・天井・階段の裏だけ。**既定値では今までと同じ動き**。
- Inspector の Collision に脚・胴・頭（スライダー＋直接入力）、`Fit To Model`（脚 10/30・胴 9/46・頭 5/55）、`Reset To Default`。表示は3色。
- 細い値で見つかった不具合を直した: 階段の「体に掛かる所へ進めない」判定の届きは頭の半径から切り離し 10 に固定。

### 検証用の道具（Debug/Develop のみ）
- 台本: `BODY_SHAPE …` / `BODY_SHAPE restore` / `ASSERT_WALL_PUSH` / `GLASS_ALPHA` / `ASSERT_GLASS_PIECES` / `SELECT_PATTERN floor_keep_N`。`TRACK_ASSERT` 失敗時は `debug_output/track_last_fail.txt` に全フレームの位置。
- 遠隔: `GET INBOUNDS`（今の位置が見えない壁の内側か）。

---

## 2. 現在正常に動作している内容

- 新チュートリアル・ステージ1・プロトタイプの通しプレイ（移動・ジャンプ・建築・編集・迫る壁・とげ・落下・復活・ステージ外の制御・ゴール）。
- ステージ1: ステージセレクト → クリア。迫る壁は来る前から動く。外へ出られない（外周の壁＋見えない壁）。スタートからゴールがガラス越しに見える。
- ステージエディタ（開く・編集・ガラスの切り替え・Apply・Play）、Animation Editor、遠隔検証サーバ、Y Bot のアニメ一式（建築・編集の構え含む）。

---

## 3. 主な変更ファイル（10/3〜10/4）

| ファイル | 内容 |
|---|---|
| `GameObject/Building/BuildingManager.*` / `BuildingTypes.h` | `PlayerBodyShape`・3段の押し返し・床の足場の余裕・`isGlass`・カメラはガラスを通す |
| `Component/Player/PlayerBuildingCollisionComponent.*` | `SetBodyShape` |
| `Component/Building/BuildingPieceComponent.*` | ガラスの予約と最後の描画・影なし |
| `system/renderer.*`（CP932・バイト単位で編集）/ `system/Scene/SceneBase.*` | 奥行きを書かない状態・描画後の呼び出し口 |
| `scene/GameScene/GameScene*.cpp/h` | 3段の設定の読み書き・Inspector・描画・台本コマンド・`GET INBOUNDS`・`GLASS` の読み書き |
| `scene/StageEditor/StageEditorPanels.cpp` / `StageEditorController.cpp` | 「半透明（ガラス）」のチェック・エディタでのガラス描画 |
| `Stage1Layout.txt` / `.objects.txt` / `tests/Stage1Layout*.txt` | 壁（灰色・ガラス）・迫る壁を Cycle |
| `tests/TutorialStageLayout.objects.txt` | CR_B を Cycle |
| `Stage1*Script.txt` / `TutorialScript.txt` / `TutorialPlaythroughScript.txt` / `DebugScript.txt` / `EditorScript.txt` | 行数・ガラス数・「迫る壁の外で見てから入る」流れ・3段の確認 |
| `tools/stage_map.ps1` | ガラスの壁を水色で描く |

---

## 4. 実施済みのビルド・テスト・検証

- ビルド: Debug / Develop / Release x64 成功（10/4、ガラスの壁の後）。
- 回帰テスト9本（Develop・最後は 10/4 迫る壁B を Cycle にした後）: DebugScript 715・TutorialPlaythrough 245・Prototype 30・TutorialEditor 318（14 PASS）・EditorScript 2615（83 PASS）・Stage1Playthrough 188・Stage1Editor 135（5 PASS）・Stage1SavedReload 37 すべて通過。TutorialScript 441 は単独で最後まで通過（9本まとめた時は FPS の確認で止まった。下記）。
- 当たり判定の3段は、既定値と `Fit To Model` の値の両方で9本を通した。
- ステージ外: 外周114辺で外へ走らせる調査（範囲外に出たまま歩ける所なし）、レイアウトから「段1 の床の隣が床の無いマス」の辺を数えた（橋の下の3か所だけ → 壁でふさいだ）。
- 見た目: ガラスの濃さ3段階・外周の壁・スタート→ゴールの見え方を撮影して依頼者へ送付。

---

## 5. 未解決の問題

1. **TutorialScript の `ASSERT_GAME_FPS 45`（36/139/291/427 行）はこの PC の負荷で落ちることがある**（変更前のビルドでも 44 FPS 等で落ちることを 10/3 に確認済み。同じ場所で測ると変更前 44〜60・変更後 41〜59）。流し直すと通る。
2. 依頼者の実機確認待ち: 当たり判定の3段（`Fit To Model` を使うか・好みの値）／ガラスの濃さ（0.15・0.22・0.35 の写真を送付済み）／迫る壁の開いて待つ時間（Stage1 4秒・3秒、チュートリアル CR_B 4秒）／外周の壁の見え方。
3. **push 未実施**（12コミット）。依頼者の OK 待ち。
4. `BuildSwing.clip.txt`（依頼者が調整中・未コミット）は今は使っていない。残すか消すか依頼者に確認。
5. 依頼者の `TutorialStageLayout.objects.txt`（CR_B の1行を Claude が直した）は依頼者の未コミット。エディタで古い内容のまま Apply すると戻るので注意（依頼者には伝えた）。
6. 以前からの課題: 設計勉強資料のパス表記が古い／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。審査会の後: 分析書 §8 の未実装の演出（背骨の層・組み上がり・カメラの画面内の位置）。

---

## 6. 次に行う作業

1. 依頼者の実機確認の結果を反映する（§5-2。値の変更は `Stage1Layout.objects.txt` / `g_glassAlpha` / 設定ファイルの `PlayerLegRadius` 等）。
2. push の OK をもらったら依頼者のフォルダで push。
3. **10/4 夜で機能凍結**。以後は不具合修正とステージの数値調整だけ。ステージの配置を変えたら `tests/` の写し・通しの台本・行数（`ASSERT_LAYOUT_LINES`）・ガラス数（`ASSERT_GLASS_PIECES`）も一緒に直す。
4. 審査会（10/10）の資料・紹介動画の仕上げ（計画 §8。撮り直しが要るか依頼者に確認）。
5. ステージ設計の決まり: **初見殺しにしない**（危険は来る前から動かす・外で見てから入れる）／区間ごとに2〜3マスの余裕・曲がり角で次を見せる。

### 検証のコツ
- 遠隔: `tools/tps.ps1 -Start -Config Develop -Stage Stage1 -UseStageLayout -LayoutFile tests/Stage1Layout.txt`。`-StopGame` は依頼者のゲームも閉じるので使わない（`TPSBuildAction_claude` の exe だけ止める）。遠隔の `WAIT_CRUSHER` / `WAIT_POS` は満たされないと返らないので、確かめ事は台本ファイル＋`run_test.ps1` の方が確実。
- 台本の `WALK` はカメラの向き基準。待った後に歩く時は `CAMERA_YAW` → `CAMERA_SNAP` で合わせ直す。
- 迫る壁: 閉じている最中に `CRUSHER_FORCE_PHASE … OpenHold` にすると板が閉じた位置のまま止まる。開かせたい時は `OBJ_SET <名前> openHold 100` → `WAIT_CRUSHER <名前> OpenHold`。
- `ASSERT_PLAYER_Y` はエディタ専用。ゲーム側は `ASSERT_POS_RANGE y …`。
- 動画は ffmpeg（`CLAUDE.md` §4.1）。Blender 5.2（`C:\Program Files\Blender Foundation\Blender 5.2\blender.exe -b --python`）。Python は Blender の中のものだけ。
- クリップの骨の軸: 背骨 X- = 前へ倒す / 腕 X+ = 横へ開く・右腕 Z+ = 後ろへ / 太もも X- = 前へ / 膝 X+ = 曲げる。FBX の ZXY オイラー (x,y,z) → ゲーム (-x,-y,+z)。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（C++ を変えた時）。
- **回帰テスト9本が全件通過**（`tools/run_all_tests.ps1 -Config Develop`。依頼者のゲームを閉じた状態で）。新しい確認には逆の期待値（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` で実際に動かす。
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
