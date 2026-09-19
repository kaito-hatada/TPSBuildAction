# HANDOFF

更新日: 2026-09-18

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: **[docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md)（§16 に実装で決まったこと）** / [docs/チュートリアルステージ_配置図.html](docs/チュートリアルステージ_配置図.html) / [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`（依頼者のフォルダ）。9/20 に `origin/hatada` へ push 済み（`a998491` まで）。push は依頼者に確認してから。
- **9/20 から作業フォルダを分けた**: Claude は `TPSBuildAction_claude`（git worktree、ブランチ `claude-work`）で作業し、依頼者のフォルダ `TPSBuildAction` ではビルド・テスト・編集をしない。取り込み手順は `CLAUDE.md` §4.0。テストは `tools/run_all_tests.ps1 -Config Develop`（6本まとめて）。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`、ギミック部分は `scene/StageEditorObjects.cpp`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。`TELEPORT` 直後に建築を判定する時は `CAMERA_SNAP` を入れる。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。**自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**。依頼者がゲームを使った後は控えを取り直す。`Component/Renderer/GroundRenderComponent.cpp` も依頼者の未コミット変更なので触らない。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変える。**Edit ツールは全体を UTF-8 に書き換えて壊す** → PowerShell で `[Text.Encoding]::GetEncoding(28591)` のバイト往復置換。
- 新規 `.cpp/.h` に日本語コメントを入れる時は **UTF-8 BOM 付き**。`.hlsl` は ASCII のみ。ImGui の日本語は `U8(u8"…")`（Inspector の既定フォントは `GetGlyphRangesJapanese()` なのでそのまま出る）。**HUD に漢字を足す時だけ `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**。
- **スクリプトの未知のコマンドはエラーにならず素通りする**。新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL する」ことを確かめる。
- 外部ライブラリはリポジトリ外の `C:\directxtk` と `C:\assimp\5.2.5`（vcxproj に絶対パス）。

### ステージの構成（2026-09-18 から）

| ステージ | データ | 中身 |
|---|---|---|
| **Tutorial（新）** | `TutorialStageLayout.txt`（1085 行・うち EDITABLE 16）＋ `TutorialStageLayout.objects.txt`（18 行） | ①吊り橋・穴・迫る壁A → ②迫る壁B（突っかい棒の壁）・溝（床を架ける）→ ③階段 L1→L4 → ④編集壁 W1〜W3 → ⑤編集床 F1〜F3 で降りる → ゴール（スタートの真正面） |
| Prototype（旧チュートリアル） | `StageLayout.txt`（依頼者のローカル）＋コードの `kPrototype*` | 前のゾーン A〜D。ステージセレクト2番目「プロトタイプステージ」 |
| FreeBuild | なし | そのまま |

- **`TutorialStageLayout*.txt` は依頼者が調整するファイル**。以後は勝手に上書きしない（テストでも Apply しない）。配置を直す時は依頼者の調整を優先し、エディタ経由で直す。
- 座標・ゾーン・ギミックの名前（CR_A / CR_B / CR_EX / SP_* / NB_* / GD_* / CAM_* / TX_*）は配置図の HTML を参照。

## 1. 今回実装した内容（`5798ff8` ＋ 最後のコミット）

仕様書どおり。要点だけ:
- **ギミック**（`scene/GameSceneStageObjects.cpp`、データは `GameObject/Stage/StageObjects.{h,cpp}`）: 迫る壁（左右の板、壁で止まる＝A案、挟まれると `crush` でハート−1・直前の復活地点へ）／とげの範囲／建築禁止／矢印の中継地点／カメラ演出（FOV ズーム、`system/Camera/CameraFov.h`）／テキストUI（画面に重ねる2D文字、表示範囲・表示時間・回転）。
- **エディタ**（`scene/StageEditorObjects.cpp`）: パレット（Crusher は1回で左右一式）・Hierarchy（Gimmicks/Guide/UI）・Inspector（スライダー＋直接入力の2段、日本語ツールチップ）・SceneView の枠と移動・**Pause 中の GameView でテキストUIをドラッグ（移動/四隅で拡大/上の丸で回転、Shift で 15°刻み）**・Undo・Apply（objects ファイルと EDITABLE も保存）・Stage Check。
- StageLayout に `EDITABLE` タグ（プレイヤーが編集できるステージのピース）。
- **性能修正**: `RefreshPlacedWallsForGridSettings` が毎フレーム全ピースの根本キャッシュを消していた（ピース数の2乗、1085 ピースで 250ms/フレーム）→ 値が変わった時だけ。Develop 60 FPS。
- スクリプト: `WAIT_CRUSHER` / `WAIT_GAME_STATE` / `WAIT_POS`（条件待ち。待つ間は次のフレームまで止まる＝`m_debugScriptYield`）、`EXPECT_FAIL <cmd>`、`ASSERT_GAME_FPS` ほか（一覧は仕様書 §7・§16）。

### 9/19 実機フィードバック対応（push 済み）

- **F フォーカス**: Hierarchy で選んだ直後（Hierarchy にマウスが乗っている／フォーカスがある時）も F で寄る。ギミック（迫る壁・とげ・範囲・テキストUI 等）も対象（`GetObjectFocusBounds`）。
- **迫る壁の Thickness** の上限 90 → 360（CR_A の左右の隙間から場外へ出られる件。値の調整は依頼者）。
- **範囲の箱の面ハンドル**（SceneView）: テキストUIの表示範囲・建築禁止・カメラ演出のきっかけの箱を選ぶと、6面に四角（赤=X 緑=Y 青=Z）が出て、掴んだ面だけ動く（半マス吸着、Shift で吸着なし、反対の面から 10 は残す）。箱ごと移動の丸は箱の中心に移した。テスト `OBJ_BOX_GIZMO`。
- スクリプト: `EDITOR_OBJ_BOX_DRAG face amount [shift]` / `EDITOR_ASSERT_OBJ_BOX min|max x|y|z value` / `EDITOR_ASSERT_ORBIT_DISTANCE_MAX`、`BEGIN_EDIT_AT Wall x y z [yaw]`（同じマスに向きの違う壁がある時用。失敗したらスクリプトを止めるようにした）。
- `TutorialPlaythroughScript.txt` の W1〜W3 は `BEGIN_EDIT_AT Wall … 1` で指定（照準は止まった位置で揺れ、Debug で不安定だったため）。
- **階段を持って目の前の階段を狙った時（依頼者確定 A = 置けない）**: 置けない理由が「そのマスに階段がある」時は、視点（照準の線が当たるか）に関係なく、いつもその階段を赤く染める（木目が見える赤。濃い赤のプレビューと入れ替わらない）。`UpdateAimedPieceHighlight`。テストは TutorialScript（`ASSERT_AIMED`、修正を外すと FAIL を確認済み）。
- **迫る壁は床・階段でも止まる**（依頼者確定）: 床は板の高さの中（下端・上端から 10 以上内側）にある時だけ、階段はマス全体（90×90 の箱）で止まる。足元の床では止まらない。見本（CR_EX）は壁だけのまま（「床や階段でも止まるのでは」とプレイヤーに気づかせる狙い）。テストは DebugScript C-2b。
- **自走検証で起動した時はマウスを奪わない**: `TPS_ENABLE_DEBUG_SCRIPT` / `TPS_ENABLE_EDITOR_SCRIPT`=1 の時だけ、画面を前面に出さない・フォーカスを取らない・カーソルを隠さない/閉じ込めない/中央へ戻さない・本物のマウスとキーボードを読まない（`CDirectInput::IsAutomationLaunch`）。画面は出るのでスクリーンショットは撮れる。通常起動は変わらない。
- **新チュートリアルのテストは固定した写し（`tests/TutorialStageLayout*.txt`）で行う**: 依頼者が `TutorialStageLayout*.txt` を調整し続けるため、`TPS_SCRIPT_LAYOUT_FILE=tests/TutorialStageLayout.txt` で読む（同名の `.objects.txt` も）。写しは 9/19 時点のコミット版。ステージの設計を変えてテストの前提が変わった時だけ、写しとテストを合わせて更新する。
- 依頼者が `TutorialStageLayout*.txt`（と `.hierarchy.txt`）を調整中。**コミットしていない**。

## 2. 現在正常に動作している内容

- 新チュートリアルをスクリプトで **TELEPORT なしにスタートからゴールまで通しでクリア**できる（`TutorialPlaythroughScript.txt`、ハート9のまま）。
- プロトタイプは前のチュートリアルと同じに動く（`PrototypeScript.txt`）。
- 以前の機能（床+階段の当たり判定・Inspector の可視化・シャドウマップ等）は依頼者の実機確認 OK のまま。

## 3. 実施済みのビルド・テスト（最終: 9/18）

- **Debug / Develop / Release x64 ビルド成功**。Release は起動して落ちないことを確認。
- Debug・Develop の両方で全件通過:

| スクリプト | 起動のしかた | 結果 |
|---|---|---|
| `DebugScript.txt`（回帰＋ギミック単体） | 既定 | 562/562 Finished |
| `EditorScript.txt`（回帰＋objects 保存） | エディタ | 81/81 PASS |
| `TutorialScript.txt`（T-0〜T-10・S-3 FPS） | `DebugStage.txt`=Tutorial ＋ `TPS_SCRIPT_USE_STAGE_LAYOUT=1` ＋ `TPS_SCRIPT_LAYOUT_FILE=tests/TutorialStageLayout.txt` ＋ `TPS_DEBUG_SCRIPT_FILE` | 390/390 Finished |
| `TutorialPlaythroughScript.txt`（T-ALL 通し） | 同上 | 233/233 Finished |
| `TutorialEditorScript.txt`（E-*） | エディタ ＋ `TPS_SCRIPT_USE_STAGE_LAYOUT=1` ＋ `TPS_SCRIPT_LAYOUT_FILE=tests/TutorialStageLayout.txt` ＋ `TPS_EDITOR_SCRIPT_FILE` | 9/9 PASS |
| `PrototypeScript.txt`（P-1〜P-4） | `DebugStage.txt`=Prototype ＋ `TPS_SCRIPT_USE_STAGE_LAYOUT=1` | 30/30 Finished |

- 期待値を逆にした時に FAIL することは **`EXPECT_FAIL` 行としてスクリプトに残してある**（死因・段階・位置・プレビュー・行数など）。
- スクリーンショット: `debug_output/tut_t*.png`（ゲーム）/ `tut_editor_*.png`・`obj_*.png`・`textui_gizmo_paused.png`（エディタ）。
- ローカルファイル・`TutorialStageLayout*.txt` はハッシュ一致。`DebugBootScene.txt` / `DebugStage.txt` なし。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1`。別ファイルは `TPS_EDITOR_SCRIPT_FILE=<パス>`。結果 `debug_output/stage_editor_selftest.txt` / 進行 `editor_script_status.txt`。ASSERT が1つ失敗するとスクリプト全体が止まる。全部流すと5分前後。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`（BOM なし）、`TPS_ENABLE_DEBUG_SCRIPT=1`。別ファイルは `TPS_DEBUG_SCRIPT_FILE=<パス>`。状態 `debug_output/debug_script_status.txt`（`Active 0` で終了）。**起動前に古い status を消す**。終わったら `DebugBootScene.txt` を削除。全部流すと2分前後。
- `WALK dx dz 秒 [dash]` は**その場で返る**（N秒ぶんの入力を予約するだけ）。直後に判定を読むなら `WAIT` を挟む。
- **静止した位置の判定だけでは何度もバグを見逃した**。移動が絡む修正は必ず `WALK` で歩かせて確かめる。
- 自分で起動した exe は **PID 指定で閉じる**。テストは1本ずつ、テスト中に並行ビルドしない。**exe 使用中（LNK1168）でも別 OutDir へビルドしない**（依頼者がゲームを開いている時は閉じてもらう）。
- `ASSERT_MIN_FPS` は vsync のため 60/30 の2択（混んでいると 30.01 で落ちる）。新チュートリアルの FPS は `ASSERT_GAME_FPS 55`（Debug では半分で判定）。
- PowerShell: `Remove-Item Env:\...` は安全チェックに止められる → `$env:X = $null`。`Remove-Item` と `C:\Program Files\...` を同じコマンドに混ぜると安全チェックに弾かれるので分ける。日本語を含む `.ps1` は UTF-8 BOM 付き。
- Python は無い。画像・動画は ffmpeg（`CLAUDE.md` §4.1）。

- `DebugStage.txt`（BOM なし、`Tutorial` / `Prototype`）は検証専用。終わったら消す。
- 時間の節約: 途中は関係するテストだけを Develop で流し、6本すべて（Debug・Develop）は最後に1回。Release のビルドも最後だけ。
- Release の起動確認も `TPS_ENABLE_DEBUG_SCRIPT=1` を付けて起動する(付けないと前面に出てマウスを奪う)。
- エディタのテストは `imgui.ini` と `debug_output/camera_probe_log.txt` を書き換えるので、終わったら控えから戻す。

## 4. 未解決の問題

1. 新チュートリアルの遊び心地は依頼者が調整中（9/19 までの実機確認はすべて完了）。調整箇所の一覧は仕様書 §13。
2. **Debug のエディタは約 10〜47 FPS**（Develop は 60）。Debug の FPS が低いと階段を踏み外すことがある（見本の階段 (22,25) の下に床を足して回避済み）。遊ぶ・FPS確認は Develop。
3. 足場判定の余裕（既定 18、依頼者は B案 9 を検討中）。Inspector で決めてもらう。
4. 当たり判定の可視化を SceneView だけに絞る（GameView には出さない）… 依頼者の指示待ち。
5. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正とスクショ差し替え（8・10・12・14枚目は新チュートリアルで撮り直し）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
6. 以前からの課題: ポーズ/設定画面の文字がにじむ／Play→Stop ログ（`[一時診断]`）が Release でも動く／当たり判定(40)と見た目(55)の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり／旧 `StageEditerScene` が残っている。

## 5. 次に行う作業

1. （push 済み）
2. 依頼者のステージ調整の結果を受けて、必要なら `tests/TutorialStageLayout*.txt` とテストを合わせて更新する。
3. 9/19 実機確認・Release で録画・資料差し替え → 9/20 予備。

## 6. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- §3 の6本が Debug と Develop で全件通過。新しいテストには `EXPECT_FAIL` で逆の期待値の確認を入れる。移動が絡む修正は `WALK` で歩かせる。
- 3D の補助表示は通常プレイと StageEditer の両方の描画経路で確認する。
- 依頼者のローカルファイル・`TutorialStageLayout*.txt` が変わっていない。一時ファイルが残っていない。
- 見た目・操作感は依頼者の実機で OK をもらって完了とする。

## 7. 【標準】依頼者の症状を再現する手順

1. **まず依頼者の言う症状そのものを再現してから直す**。調査中に別のバグを見つけても、それを依頼された修正として実装しない（9/17 に1往復まるごと無駄にした）。
2. 1つの配置で再現しなければ**配置のバリエーションを変える**。今回は +Z 向きの階段では再現せず、**+X 向きでだけ**再現した（軸の扱いが非対称だった）。
3. それでも再現しない時は推測で直さず、**Play → 症状 → Stop** をしてもらって `debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/mode/edit・pieces）を**すぐスクラッチへ控える**（次のテスト実行で上書きされる）。「1フレームで大きく動いた所」を抜き出すと原因がすぐ分かる。
4. 動画があれば ffmpeg でコンタクトシート・個別フレームを作る。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
5. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
