# HANDOFF

更新日: 2026-09-20

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: **[docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md)（§16 に実装で決まったこと）** / [docs/チュートリアルステージ_配置図.html](docs/チュートリアルステージ_配置図.html) / [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- 依頼者への返答・報告はすべて**日本語**。

## 作業フォルダ（2026-09-20 から。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はここでビルド・テスト・編集をしない（読むのは可） |
| `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- **チャットのカレント（Bash の初期位置）は依頼者のフォルダ**。コマンドは必ず絶対パス（`git -C <TPSBuildAction_claude>` 等）で Claude のフォルダを指す。9/20 に一度、カレントのまま依頼者の `CLAUDE.md` を書き換えてしまった（すぐ戻した）。
- 作業の始め: ① Claude のフォルダで `git merge hatada`（依頼者のコミットがあれば）② 依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を写す（テストは依頼者の今の設定が前提。写したファイルはコミットしない）。
- 作業の終わり: `claude-work` にコミット → **依頼者に確認してから**依頼者のフォルダで `git merge --ff-only claude-work` → push も確認してから。
- 9/20 時点: `hatada` = `claude-work` = `origin/hatada` = `8aec03c`（＋この HANDOFF 更新のコミット）。
- 依頼者のフォルダには依頼者の未コミットの変更がある（触らない・コミットしない）: 設定ファイル4つ、`imgui.ini`、`Component/Renderer/GroundRenderComponent.cpp`、調整中の `TutorialStageLayout.txt` / `.objects.txt` / `.hierarchy.txt`。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`、ギミック部分は `scene/StageEditorObjects.cpp`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。`TELEPORT` 直後に建築を判定する時は `CAMERA_SNAP` を入れる。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変える。**Edit ツールは全体を UTF-8 に書き換えて壊す** → PowerShell で `[Text.Encoding]::GetEncoding(28591)` のバイト往復置換。
- 新規 `.cpp/.h` に日本語コメントを入れる時は **UTF-8 BOM 付き**。`.hlsl` は ASCII のみ。ImGui の日本語は `U8(u8"…")`。**HUD に漢字を足す時だけ `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**。エディタのフォントに無い字がある（「罠」「※」は `?` になる）。
- ヘッダー（特に `StageEditorController.h`）に ImGui の型（`ImVec2` 等）をメンバーとして置かない（前方宣言だけなので、含まない .cpp でビルドが通らない）。
- **スクリプトの未知のコマンドはエラーにならず素通りする**。新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL する」ことを確かめる（`EXPECT_FAIL` 行で残す）。
- 外部ライブラリはリポジトリ外の `C:\directxtk` と `C:\assimp\5.2.5`（vcxproj に絶対パス）。

### ステージの構成

| ステージ | データ | 中身 |
|---|---|---|
| **Tutorial（新）** | `TutorialStageLayout.txt` ＋ `.objects.txt`（**依頼者が調整中**） | ①吊り橋・穴・迫る壁A → ②迫る壁B（突っかい棒の壁）・溝（床を架ける）→ ③階段 L1→L4 → ④編集壁 W1〜W3 → ⑤編集床 F1〜F3 で降りる → ゴール（スタートの真正面） |
| Prototype（旧チュートリアル） | `StageLayout.txt`（依頼者のローカル）＋コードの `kPrototype*` | 前のゾーン A〜D。ステージセレクト2番目 |
| FreeBuild | なし | そのまま |

- `TutorialStageLayout*.txt` は依頼者のファイル。勝手に上書きしない（テストでも Apply しない）。
- 新チュートリアルの回帰テストは**固定した写し `tests/TutorialStageLayout*.txt`**（9/19 のコミット版、1085 行）を `TPS_SCRIPT_LAYOUT_FILE` で読む。依頼者の調整で設計の前提が変わった時だけ、写しとテストを合わせて更新する。
- ギミックの名前（CR_A / CR_B / CR_EX / SP_* / NB_* / GD_* / CAM_* / TX_*）と座標は配置図の HTML を参照。

## 1. 直近の実装（すべて依頼者の実機確認 OK・push 済み）

- **新チュートリアル一式**（`5798ff8`）: 迫る壁・とげ・建築禁止・矢印の中継地点・カメラ演出（FOV ズーム）・テキストUI、エディタのパレット／Hierarchy／Inspector（スライダー＋直接入力の2段）／SceneView／Pause 中の GameView でのテキストUIドラッグ／Apply（objects と EDITABLE も保存）／Stage Check。性能修正（`RefreshPlacedWallsForGridSettings` の毎フレームのキャッシュ破棄）。
- **9/19 フィードバック**（`412ba53` / `394f0b3`）:
  - Hierarchy で選んだ直後も F でフォーカス（ギミックも対象）。
  - 迫る壁の Thickness の上限 360。
  - 範囲の箱（テキストUIの表示範囲・建築禁止・カメラ演出のきっかけ）に6面の面ハンドル（赤=X 緑=Y 青=Z、半マス吸着、Shift で吸着なし）。
  - 迫る壁は**床（宙のもの）・階段（マス全体の箱）でも止まる**。足元の床では止まらない。見本 CR_EX は壁だけ（プレイヤーに気づかせる狙い）。
  - 階段を持って目の前の階段を狙った時は、視点に関係なくいつもその階段を赤く染める（依頼者確定 A = 置けない）。
  - 自走検証で起動した時（`TPS_ENABLE_DEBUG_SCRIPT` / `TPS_ENABLE_EDITOR_SCRIPT`=1）は**依頼者のマウス・フォーカスを奪わない**（`CDirectInput::IsAutomationLaunch`。前面に出さない・カーソルを隠さない/閉じ込めない/動かさない・本物の入力を読まない・省電力の対象外）。
- **9/20 作業フォルダの分離**（`8aec03c`）: worktree、`tools/run_test.ps1` / `tools/run_all_tests.ps1`、TutorialScript の FPS 基準 45。

## 2. テスト（最終: 9/20、Claude のフォルダで実施）

`powershell -NoProfile -ExecutionPolicy Bypass -File <TPSBuildAction_claude>\tools\run_all_tests.ps1 -Config Develop` で6本を順に流し、1行ずつ結果を出す（約15分）。1本だけなら `tools\run_test.ps1`。

| スクリプト | 結果（Develop） |
|---|---|
| `DebugScript.txt`（回帰＋ギミック単体） | 562/562 |
| `TutorialScript.txt`（区間ごとの動作・FPS） | 392/392（Debug も通過） |
| `TutorialPlaythroughScript.txt`（TELEPORT なしで通しクリア） | 233/233 |
| `PrototypeScript.txt` | 30/30 |
| `TutorialEditorScript.txt` | 9/9 |
| `EditorScript.txt` | 81/81 |

- 9/19 の時点では Debug でも6本すべて通過。
- テストの要点:
  - `WALK dx dz 秒 [dash]` はその場で返る。時間で歩かせると FPS で距離がぶれるので、通しのテストは `WAIT_POS` / `WAIT_CRUSHER` / `WAIT_GAME_STATE`（条件待ち）を使う。
  - 移動が絡む修正は必ず `WALK` で歩かせて確かめる（静止した判定だけでは何度も見逃した）。
  - 同じマスに向きの違う壁があるので、壁を指定する時は `BEGIN_EDIT_AT Wall x y z yaw`。
  - FPS の確認は、テスト画面が依頼者の作業の後ろに開くため 50 台に落ちることがある（基準 45 はそのため）。
  - 自分で起動した exe は PID で閉じる。テスト中に並行ビルドしない。
- 時間の節約: 途中は関係するテストだけを Develop で流し、6本すべて（Debug・Develop）と Release のビルドは最後に1回。仕様の判断が要る時は、調べ込む前に依頼者に質問する。
- Python は無い。画像・動画は ffmpeg（`CLAUDE.md` §4.1）。

## 3. 未解決の問題

1. 新チュートリアルの遊び心地は依頼者が調整中。調整箇所の一覧は仕様書 §13。調整で設計の前提が変わったら `tests/` の写しとテストを更新する。
2. 迫る壁の板にカメラが入り込み、画面が赤一色になることがある（カメラのアームが板を避けない）。依頼者の指示があれば対応。
3. **Debug のエディタは約 10〜47 FPS**（Develop は 60）。Debug の FPS が低いと階段を踏み外すことがある。
4. 足場判定の余裕（既定 18、依頼者は B案 9 を検討中）。Inspector で決めてもらう。
5. 当たり判定の可視化を SceneView だけに絞る（GameView には出さない）… 依頼者の指示待ち。
6. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正とスクショ差し替え（8・10・12・14枚目は新チュートリアルで撮り直し）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
7. 以前からの課題: ポーズ/設定画面の文字がにじむ／Play→Stop ログ（`[一時診断]`）が Release でも動く／当たり判定(40)と見た目(55)の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／旧 `StageEditerScene` が残っている。

## 4. 次に行う作業

- 依頼者の次の依頼を待つ（ステージ調整のフィードバック、資料の差し替え、録画など）。

## 5. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（Claude のフォルダの通常の出力先）。
- 6本が Debug と Develop で全件通過。新しいテストには `EXPECT_FAIL` で逆の期待値の確認を入れる。
- 3D の補助表示は通常プレイと StageEditer の両方の描画経路で確認する。
- 依頼者のフォルダを変えていない（取り込みは確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了とする。報告には必ず「実機確認」の手順を付ける。

## 6. 【標準】依頼者の症状を再現する手順

1. **まず依頼者の言う症状そのものを再現してから直す**。調査中に別のバグを見つけても、それを依頼された修正として実装しない。
2. 1つの配置で再現しなければ**配置のバリエーションを変える**（向き・高さ・視点）。
3. それでも再現しない時は推測で直さず、**Play → 症状 → Stop** をしてもらい、依頼者のフォルダの `debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/mode/edit・pieces）を**すぐスクラッチへ写す**。
4. 動画は ffmpeg でコンタクトシート・個別フレームを作る（`CLAUDE.md` §4.1）。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
5. 「以前直したのに戻った」と言われたら、前の版を別フォルダでビルドして比べる（9/19: 前の版でも同じ＝回帰ではなく仕様の確認だった）。
6. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
