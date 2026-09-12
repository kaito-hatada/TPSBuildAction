# HANDOFF

更新日: 2026-09-12

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md)（カメラの仕様と決定の経緯） / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md)
- ブランチ `hatada`、直近コミット `0f97a0b`（`origin/hatada` へは未 push）。**§0 の本番ステージ・矢印UI・GameView 最大化は未コミット**。
  `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` は方針通り未コミットのまま（依頼者ローカル値）。
- 提出期限は **2026-09-13**。資料（`就職作品資料\就職作品資料説明.pptx`）の4ピラー（視線誘導 / 行動誘導 / 即時フィードバック / 段階的理解）をステージで見せるのが目的。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。起動時にエディタ（Tutorial）が開く。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`。
- **Player の見た目の身長は約 55**（PlayerPRS Scale 30 で実測。頭頂 = 足元 +55）。**当たり判定の高さ 40 とは別物**。
  カメラの比率（距離 = 身長×2.3、注視点 = 頭頂付近）や「頭が映るか」の判定には見た目の 55 を使う。
- 建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`、肩越しの横ずれを除いた位置）から撃つ。カメラの距離や高さを変えると照準の当たる位置も変わる。

### 依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）
- `GameSceneDebugSettings.txt`: `TPSCameraDistance 126` / `TPSCameraTargetHeight 52`（承認済み）、`TimeLimit 300`（依頼者の値）
- `GameSettings.txt`（Sprint = Left Shift）、`PlayerPRSSettings.txt`（Scale 30 等）
- `StageLayout.txt` / `StageLayout.hierarchy.txt` / `imgui.ini`: 依頼者がエディタで編集中。コミットに含めるかはコミット時に依頼者に確認する。
- **自走テストはこれらを書き換える** → テスト前にスクラッチへバックアップし、テスト後にバックアップから戻す（`git checkout` は使わない）。

---

## 0. 本番チュートリアルステージ（2026-09-12、未コミット）

依頼者と合意した構成（S字ルート・通路幅3マス・各課題の前後に2マスの余白・角3つ）を実装した。1マス=90。座標は `GameScene.cpp` 冒頭の `kTutorial*` 定数と対応。

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。突き当たりの塔（x=270、高さ7）が遠景に見える。z=270 に低い柵（高さ30）→ジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝（4マス）に床を架ける。溝に落ちたら (945,180,900) へ戻す |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚（コードで配置）を開けた先にゴール (405,180,1665) |

- `StageLayout.txt`（239ピース）はスクリプトで生成した（生成スクリプトはリポジトリ外）。以後はエディタで手直ししてよい。旧レイアウト用の `StageLayout.hierarchy.txt` は削除（旧版は git の HEAD にある）。
- 編集可能ピースは `StageLayout.txt` に保存されない（エディタの Apply 対象外）ため、Dの編集壁は `CreateTutorialEditableWalls()` でコード配置。
- 行動誘導の矢印は「次の中継地点（角1→角2→角3）→ゴール」を順に指す（`UpdateTutorialGuide` / `GetGuideTargetPosition`）。目的地が画面内に見えている間は出さない。
- ゴール判定に高さ条件（1マス以内）を追加し、ゴール/スタート目印を置き場所の高さに合わせた。地面（接地判定の範囲も兼ねる）をステージ全体に広げた。
- `PlayerGroundCollisionComponent::SetLastGroundedY` を追加。スポーン/テレポート/溝の戻しで使う（高台へ移した直後に段差制限で床を無視して落ちるのを防ぐ）。
- エディタ: **Shift+F11 /「Game Max」ボタンで GameView を全幅表示**（録画・スクショ用。右のパネルも隠す）。

### ゾーンCの溝の底を「とげのトラップ」にした（2026-09-12、未検証）

溝の底が周りの地面と同じ見た目のため「降りて進む道」に見える、という指摘への対応。底だけ素材を変えて「落ちてはいけない」と伝える。**見た目だけで、当たり判定・建築判定・落下時の戻し処理（`UpdateTutorialGuide` の y<180-90 で `kTutorialTrenchRetryPosition` へ戻す）は一切変えていない。**

- 新規 `Component/Renderer/SpikeFieldRenderComponent.{h,cpp}`: 指定XZ範囲へ円錐（既存 `Cone` / `ConeDrawer`）を等間隔に敷き詰めて描画するだけのComponent。円錐は1つを使い回し、`Matrix4x4::CreateTranslation` で位置を変えて描く。高さは添字から決まる擬似乱数で ±25% ばらつかせる（実行ごとに変わらない）。GameObjectのTransform位置＝とげの**根元（底面）**。
- `GameScene::CreateTutorialTrenchSpikes()`（`CreateStageObjects` から `CreateTutorialEdgeStripes` の直後に呼ぶ）: 溝のXZ範囲（810..1080 / 990..1350）に暗い土台（`GroundRenderComponent`、厚み6、上面 y=3）＋とげ35本（半径18・高さ70・間隔50）を置く。
- 検算済み: とげは溝の footprint に完全に収まる（X半幅126≦135 / Z半幅172.3≦180）。とげ先端は y=55.9〜73.0 で、落下リトライの判定 y<90 より 17 下 → **プレイヤーがとげに触る・めり込むことはない**（警告表示としてのみ機能する）。
- 既存のオレンジの縁の線（`CreateTutorialEdgeStripes`）はそのまま残している（縁＝上から、とげ＝覗き込んだ時、の二段構え）。

### 実機フィードバック1回目（依頼者の動画 `2026-09-12 02-16-08.mp4`）への対応
- **建築プレビューが消せない** → 建築キー（T 壁 / V 床 / R 階段）は、同じ種類を建築中にもう一度押すと建築モードを抜ける。別のキーなら種類を切り替える。HUD にも表示。
- **床がカーソルの先ではなく左右の端に置かれる** → 原因は2つ。(1) 高台の床が拡大した1枚ピースで、グリッド座標がずれて「隣のマス」候補が作られていなかった → 床を 90x90 のタイルで敷き直した（326ピース）。(2) `BuildingPlacementResolver` の床の「接している数」の加点が数に比例しており、側壁が何枚も接する端のマスが照準の正面に勝っていた（診断: 中央 matches 2 / 端 matches 4）→ 加点を1回分までにした。
- **床を置いても見えない段差がありジャンプが必要** → 壁セルの当たり判定は上下に余白（grid/12）があり、床と壁の上面がそろった溝の縁が段差になっていた。`ResolvePlayerCollision` で、床の上に立っている間はその高さ以下で終わる壁セルを押し返さないようにした（空中では従来通り）。
- **壁編集で右4セルを選ぶと左4セルが選択表示になる（逆も）** → 狙ったセルの計算だけが「プレイヤーから見た右」を使い、表示・当たり判定・パターン適用は「壁の右」だった。壁の裏側から編集すると左右が逆になる。セルの計算を壁ローカルに統一し、`CalculateViewRightForWall` を削除。
- **Play→Stop でスタート地点に戻る** → 以前から同じ仕様（Stop は Play 前の状態へ戻す。`ExitEditorPlay`→`RestartStage` はコミット `3967683` 以前から変わっていない）。コードは変更していない。Play 中の状態を残して見たい時は Pause を使う。
- `BuildingPlacementResolver.cpp` は BOM なしだったため、日本語コメント追加に合わせて UTF-8 BOM を付けた（他に非ASCII文字は無いことを確認済み）。

## 1. カメラ②の作り直しなど（2026-09-10〜11、コミット済み `4e5058d`）

### カメラ②の作り直し（Fortnite の参照動画3本を分析 → 仕様書 → 実装 → 実機フィードバックで7回修正）
- **ピッチ ±80° 対称**（`kPitchLimit 1.40`。旧: 見下ろしは -8.6° まで → 下り坂で背後の斜面から逃げられなかった）。
- **スプリングアーム1本**: 掃査は「注視点 → 最大距離の位置」の1本だけ。`m_armFraction` は縮む側を即時、伸びる側だけ T=0.35s で追従する。**アーム長の下限なし**（下限を 0.55 にすると、階段の裏まで押し出していた）。
- **1人称システムを撤去**、肩越しの横オフセット（`L = 最大距離 × 0.157`、今は約 20）。
- **最大距離 126 / 注視点の高さ 52**（見た目の身長 55 が基準。当初の 92 / 36.9 は身長 40 を前提にした誤り）。
- **注視点の縦方向の追従**: 下側への遅れは最大 4、上側は最大 20、足元から +24 の下限（`UpdatePivotFollow`）。
- 垂直 FOV を 45° → **50°** に変更（`system/camera.cpp`、エディタ GameView、カメラの視錐台表示）。
- 階段の扱いを直した: 遮蔽では 45° の薄い板（`TryGetStairsSlabHitDistance`）として判定、マーカーは除外。天井判定（`TryGetNearestCeilingBottomY`）では**真上の踏み面の裏側**だけを天井とみなす。足場の判定範囲（`TryGetStairsTopY`）の拡張は**斜面の上端側だけ**（下端側まで広げると、継ぎ目に高さ 15 の棚ができていた）。
- 建築・編集・破壊の照準の起点を `GetAimOrigin()` にした。

### エディタ UI
- SceneView / GameView の下にあった表示（136px / 44px）を撤去し、その分 3D 表示を広げた。選択状態と GameView のフォーカス案内（橙色 `PLAYING - click GameView`）は上部ツールバーへ、操作早見表は「?」ボタンで SceneView に重ねて表示。

### 自走テストの基盤
- **アサート 14 個が `GameScene::ExecuteDebugScriptLine` の allowlist から漏れていて、一度も実行されていなかった**。有効化して修正済み。
- 新しいアサート: `ASSERT_CAMERA_ARM_FRACTION` / `_SHOULDER_RIGHT` / `_NOT_UNDER_STAIRS` / `_HEAD_ON_SCREEN <余裕> [頭頂の高さ]`。
- 新しいコマンド: `EDITOR_SHOW_VIEW_HELP`、DebugScript 用の `CAMERA_DISTANCE` / `CAMERA_TARGET_HEIGHT`。DebugScript は冒頭でカメラを 92 / 36.879 に固定している（建築の期待値をカメラの調整から切り離すため）。
- 回帰テスト: `CAMERA_TENT_NOT_UNDER_STAIRS` / `CAMERA_VALLEY_HEAD_VISIBLE` / `CAMERA_BACKPEDAL_UP_HEAD_VISIBLE` / `VIEW_HELP_OVERLAY`、`CAMERA_STAIRS_NO_JITTER`（判定を「静止中の往復 0 回」に変更）。
- **Play→Stop のカメラ掃査ログ**（§8 の方法で使う）: Play 中は毎フレーム記録し、Stop で `debug_output/camera_probe_log.txt` に書き出す。

## 2. 現在正常に動作している内容

- エディタ 6 パネル、ギズモ、スナップ、Undo、Hierarchy（命名・グループ・サイドカー保存）、F フォーカス、Apply の差分ダイアログ（ここまでコミット済み）。
- 依頼者の実機確認で OK: 第4版までのカメラ（「すごくいい感じ」）、下の表示の撤去（「完璧」）。
- 自走では: 階段の登り・下り・テント・谷・後ろ向きの登りで、カメラが埋まらない・裏に回らない・往復しない・頭が映る。連続した階段の継ぎ目の段差は最大 0.591。

## 3. 主な変更ファイル（未コミット）

- `system/Camera/TPSCamera.{h,cpp}`（全面書き直し）、`system/camera.cpp`（FOV 50°。**CP932 系なので ASCII 部分だけを編集**）
- `scene/GameScene.{h,cpp}`（掃査1本化、照準の起点、既定値 126 / 52、allowlist、`CAMERA_DISTANCE` / `CAMERA_TARGET_HEIGHT`）
- `scene/StageEditorController.{h,cpp}`（アサート、ツールバーと「?」、下の表示の撤去、Play→Stop ログ）
- `GameObject/Building/BuildingManager.{h,cpp}`（階段の遮蔽・天井・足場、`CameraProbeDebugInfo`）
- `EditorScript.txt` / `DebugScript.txt`、`docs/カメラ_仕様書.md`（新規・未追跡）
- 前のセッションから残しているもの: `Component/Player/PlayerGroundCollisionComponent.cpp`（階段での段差吸着）、`GameObject/Building/BuildingTypes.h`（`isMarker`）

## 4. 実施済みのビルド・テスト・検証

- 2026-09-12（DPI 対応後）: Debug / Develop / Release x64 ビルド成功。`EditorScript.txt` **40/40 PASS**、`DebugScript.txt` **218/218 Finished**（Develop、ウィンドウは 1600x900 起動）。最大化時の描画解像度 1920x991 をスクショの画像サイズで確認。
- 2026-09-12（残り3点の修正後）: Debug / Develop / Release x64 ビルド成功。`EditorScript.txt` **40/40 PASS**、`DebugScript.txt` **218/218 Finished**（Develop）。本番ステージの確認 3/3 PASS（階段の真下から壁で押し戻される／階段の上からは高台へ上がれる／FPS≥40）、角2とゴール直前はスクショで目視確認。
- 2026-09-12（フィードバック対応後）: Debug / Develop / Release x64 ビルド成功。`EditorScript.txt` **40/40 PASS**、`DebugScript.txt` **218/218 Finished**（どちらも Develop）。
- 修正確認（本番ステージ、エディタ Play）: 床のプレビューが照準の正面（中央/左の列）に出る、溝の縁で押し戻されない、床より高い壁は今まで通り押し戻す、FPS≥40（約60）→ 5/5 PASS。床プレビューは修正前に左端の列を選ぶことを診断ダンプで確認済み。壁編集の左右は、マウスの照準を自動操作できないため未検証（実機確認待ち）。
- 本番ステージの自走確認: 各ゾーンのスクショ、建築の可否（Bの2段目・Cの1枚目は置ける、離れた床は置けない）、高台の足場、溝の戻し、Dの編集で扉が開く、ゴール到達でクリアへ遷移、エディタ Play のスポーン/ゴール位置と FPS≥40（実測 約58）。
- **自動テストは旧レイアウト `TestStageLayout.txt` を読む**（`TPS_ENABLE_DEBUG_SCRIPT` / `TPS_ENABLE_EDITOR_SCRIPT` が立っていると `debug_output/TestStageLayout.runtime.txt` へ複製して使う）。本番の `StageLayout.txt` はテストで書き換わらない。本番ステージをスクリプトで確認する時は `TPS_SCRIPT_USE_STAGE_LAYOUT=1` を立て、`TPS_DEBUG_SCRIPT_FILE` / `TPS_EDITOR_SCRIPT_FILE` で別のスクリプトファイルを指定する。
- 今回追加した回帰テストは、すべて「修正前で FAIL → 修正後で PASS」を確認済み。スクショでも見た目を確認した。
- 実行方法: EditorScript は `TPS_ENABLE_EDITOR_SCRIPT=1` **だけ**を立てる（両方立てると EditorScript は読み飛ばされる）。結果は `debug_output/stage_editor_selftest.txt`。DebugScript は `DebugBootScene.txt=GameScene` と `TPS_ENABLE_DEBUG_SCRIPT=1` で実行し、終わったら `DebugBootScene.txt` を削除する。**スクショはウィンドウを表示した状態で起動する**（最小化すると真っ青になる）。
- 注意:
  - 性能アサート `ASSERT_MIN_FPS` はたまに一時的に FAIL する → まず再実行して確かめる。
  - PowerShell で MSBuild のパスと `Remove-Item` / `del` を1つのコマンドに書くと、保護判定で弾かれる → 処理は .ps1 に書き、UTF-8 で読み込んで実行する。
  - 日本語の `AddLog` は `U8(u8"...")` で囲む（囲まないと文字化けする）。

## 5. 未解決の問題

-1. **溝のとげ（§0）はビルド・実機ともに未検証**。作業環境が Linux で MSVC / DirectX が無く、ビルドも実行もできなかったため、構文チェック（スタブヘッダで `g++ -fsyntax-only -Wall -Wextra` 通過）と配置の数値検算までしか行えていない。依頼者の環境で以下を確認してほしい:
   - Debug / Develop / Release x64 ビルドが通るか（新規2ファイルは `.vcxproj` / `.filters` に登録済み）。
   - ゾーンCの溝を覗き込んだ時に、とげが**外向きに正しく描画される**か。`Cone` / `ConeDrawer` はこのプロジェクトで今まで一度も使われていないため、背面カリング（`D3D11_CULL_BACK`）で裏返って見える可能性がゼロではない（メッシュの巻き順と法線は外向きで一致していることをコード上は確認済み）。裏返っていたら `system/CConeMesh.cpp` の側面のインデックス順を入れ替える。
   - 高台の縁に立って見下ろした時に、とげが「落ちてはいけない」と分かる大きさに見えるか。小さすぎる場合は `GameScene.cpp` の `kTutorialSpikeHeight` / `kTutorialSpikeRadius` / `kTutorialSpikeSpacing` を調整する（土台の高さ y=3 は変えない）。
0. 本番ステージ（§0）: **フィードバック1回目の6点は依頼者の実機で修正を確認済み**（動画 `2026-09-12 02-56-40.mp4`、「すべて修正されてました」）。コミット `482785f`。
   その後に直した以下の4点も、依頼者の実機で確認済み（動画 `2026-09-12 03-47-22.mp4`: 録画が全画面で映りカーソル位置が一致、溝の縁の線が見える、溝に落ちると手前へ戻る、ゴール付近で矢印が出ない）:
   - 角2から溝が見えにくい → 溝の手前と奥の縁に注意色（オレンジ）の線を引いた（`CreateTutorialEdgeStripes`、見た目だけの板）。
   - ゴール目印が画面下端ぎりぎりの時に矢印も出る → 目的地が画面に少しでも映っている時と、目的地まで1.5マス以内の時は矢印を出さない。
   - 階段の真下から隣の壁をすり抜けられる（修正前に再現を確認: 壁の中 x=625 に留まった）→ `ResolvePlayerCollision` の「階段に埋もれた壁セル」の除外を、踏み面から30以内（階段に乗っている時）だけにした。
   - **録画するとカーソル位置がずれる**（動画 `02-56-40.mp4` の 1:15〜）→ 原因は Windows の表示スケール 125%。アプリが DPI 非対応だったため、最大化しても描画は論理解像度（1536x794）で行われ、Windows が引き伸ばして表示していた。録画には引き伸ばし前の画像と実座標のカーソルが記録されるのでずれて見えた（ゲーム内の判定自体はずれていない）。`Application::InitWnd` でモニターごとの DPI 対応（PER_MONITOR_AWARE_V2）を宣言し、起動時のウィンドウを基準サイズ×表示スケールに拡大、`WM_DPICHANGED` でモニター間移動に追従。最大化時の描画解像度が 1920x991 になることを確認。ImGui の文字サイズは据え置き（固定ピクセルのボタン類と比率を崩さないため、見た目は以前の 80%）。
   - 残り: 建築・編集はゾーンごとにロックしていない（段階的理解は「必要になる順番」で表現）。
1. **第6・7版は実機確認待ち**: S キーで後ろ向きに戻る時に頭が映るか、カメラ 126 / 52 の画の好み、**新しいカメラでも建築の照準が狙いやすいか**。
2. 当たり判定（40）と見た目（55）の差: 低い天井で頭がめり込んで見える可能性がある（未対応）。
3. ツールバーの右端: ウィンドウ幅 1280px では `PLAYING - clic…` で切れる（依頼者の約 1915px では収まる）。
4. 階段の継ぎ目の前後 ±26 に、4.7 程度の緩いうねりが残っている（体感で気になるなら `kStairsFootSinkMargin` 4.0 を下げる）。
5. Play→Stop ログは今 Release でも動く（**Debug/Develop 限定にする**必要がある）。`[一時診断]` のコメントも残ったまま。
6. 以前からの課題: Hierarchy の「Apply → 再起動 → グループ復元」が実機で未確認／StageLayout に marker と `isEditable` を保存していない／通常プレイでマーカーからスポーン・ゴールを読む経路がない／旧 `StageEditerScene` が残っている。

## 6. 次に行う作業

1. 依頼者に本番ステージ（§0）を実機で遊んでもらい、ゾーンごとの見え方・難しさの感想をもらって調整する。カメラ（§5-1）もあわせて確認。NG ならログ（§8）で原因を特定してから直す。
2. OK なら Play→Stop ログを常設ツールとして整える（`GAME_ENABLE_DEBUG_UI` で囲む、`[一時診断]` 表記を外す。`EDITOR_WALK_SURFACE_DUMP` などの診断コマンドも Debug 限定で残してよい）。
3. ~~コミット~~ → 完了（`4e5058d`、2026-09-11）。ローカル設定3ファイルは方針通り除外、StageLayout 系は依頼者確認の上で含めた。origin への push は未実施。
4. その後: §5-6 の Hierarchy・マーカーの課題。報告には毎回「実機確認」欄を付ける。
5. 本番ステージの調整が済んだらコミット（`TestStageLayout.txt` を含める。ローカル設定3ファイルは除外）。資料用のスクショ・動画は GameView 全幅（Shift+F11）で撮る。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する。
- `EditorScript.txt` が Debug と Develop の両方で全件 PASS（今は 40/40）。`DebugScript.txt` が最後まで Finished（今は 218/218）。
- 新しい回帰テストやアサートは「修正前に FAIL することを確認済み」かつ allowlist に登録済み。PASS してもスクショで見た目を確認する。
- 依頼者のローカルファイル（§前提）が変わっていない。一時ファイル（`DebugBootScene.txt`、`*.bak`）が残っていない。
- カメラ: 階段の登り・下り・谷・後ろ向き・囲まれた地形で「埋まる・真っ黒・往復・頭が切れる」がない。**依頼者の実機で OK**。
- 未確認の項目は、未確認と明記する。

---

## 8. 【今後の標準】Play→Stop ログから原因を探る方法

見た目の不具合（カメラ、足場、当たり判定など）は、**推測で直さず、依頼者の実プレイのログから数値で原因を確定してから直す**。今回の階段のカメラの問題はすべて、この方法で原因を特定した（注視点が沈んでいた／下限クランプが押し出していた／天井の誤判定／前提の身長の誤り）。

1. **依頼者に症状を再現してもらう**: エディタで Play → 症状を出す → Stop →「Stopしました」と伝えてもらう。`debug_output/camera_probe_log.txt` に1フレーム1行で出力される（player 座標、pivotY と lag、cam 座標、yaw・pitch、arm と target、hit、階段の考慮・当たり・内側の数、rectHit）。**自走テストで上書きされるので、受け取ったらすぐスクラッチに控える**。ファイルの時刻が症状の再現の直後かどうかも確かめる。
2. **症状が出ているフレームを幾何計算で特定する**（awk で1パス）。例: 頭が画面外かどうかは、カメラの forward = (sinY·cosP, sinP, cosY·cosP)、up = (−sinP·sinY, cosP, −sinP·cosY) を使い、頭 = 足元 +55 の点について `atan2(v·up, v·fwd)` が 25°（垂直 FOV 50° の半分）を超えるかで判定する。ほかにも「カメラが階段の踏み面より下にいる」などの判定を同じ要領で作れる。
3. **該当フレームを集計して規則性を探す**: 場所、移動の向き（カメラ側への後退か）、上昇中か下降中か、注視点の足元からの高さ、target と arm、hit の内訳。**値がある定数にぴったり張り付いていたら、クランプや判定が効いている証拠**（例: `lag=-12.88` = 24 − 36.88 から、天井の誤判定を突き止めた）。
4. **動画で裏付ける**: ffmpeg で GameView と SceneView を切り出し、症状が出ている時刻とログの内容が一致するか確かめる（手順は CLAUDE.md §4.1）。
5. **ログと同じ位置・姿勢を再現する回帰テストを先に書き、修正前に FAIL することを確認する**。FAIL がきわどい場合は、依頼者のログの数値（速度や遅れの量）に合わせて再現を強くする。そのうえで修正 → PASS → 全回帰 → スクショで目視確認。
6. ログに必要な値が無いときは、推測で補わず、ログの項目を足して取り直す（`StageEditorController::Update` の記録部分、`EDITOR_CAM_PROBE_LOG_BEGIN/END`）。
