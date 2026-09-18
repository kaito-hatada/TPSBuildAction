# HANDOFF

更新日: 2026-09-18

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット **`bf68312`**（床+階段の当たり判定修正・Inspector 追加。依頼者の実機確認 OK 済み）。**まだ push していない → 次チャットの最初に push 可否を確認する**。

## 前提（重要）

- StageEditer = `GameScene` のサブモード（`scene/StageEditorController.{h,cpp}`）。**Debug/Develop はエディタ（Tutorial）で起動、Release はタイトルで起動**。
- グリッド 90、`PlayerCollisionRadius 18` / `PlayerCollisionHeight 40`（見た目の身長は約 55）。建築の照準はカメラ位置（`TPSCamera::GetAimOrigin()`）から撃つ。`TELEPORT` 直後に建築を判定する時は `CAMERA_SNAP` を入れる。
- **依頼者のローカルファイル（コミットしない・`git checkout` で戻さない）**: `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` / `imgui.ini` / `debug_output/camera_probe_log.txt`。**自走テストの前にスクラッチへ控え、後で控えから戻してハッシュ一致を確かめる**。依頼者がゲームを使った後は控えを取り直す。
- 遊ぶ・FPS確認は Develop。**録画は Release**。
- CP932 系のファイル（`system/renderer.cpp` / `system/camera.cpp` / `shader/common.hlsl` / `system/AssimpPerse.cpp` / `system/CMeshRenderer.h` / `system/LineDrawer.cpp` / `system/CShader.cpp`）は ASCII 行だけ変える。**Edit ツールは全体を UTF-8 に書き換えて壊す** → PowerShell で `[Text.Encoding]::GetEncoding(28591)` のバイト往復置換。
- 新規 `.cpp/.h` に日本語コメントを入れる時は **UTF-8 BOM 付き**。`.hlsl` は ASCII のみ。ImGui の日本語は `\x` エスケープか `U8(u8"…")`。**HUD に漢字を足す時は `system/ImGuiSystem.cpp` の `kHudKanjiUtf8` にも足す**。
- **スクリプトの未知のコマンドはエラーにならず素通りする**。新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL する」ことを確かめる。
- 外部ライブラリはリポジトリ外の `C:\directxtk` と `C:\assimp\5.2.5`（vcxproj に絶対パス）。

### 本番チュートリアルステージ（1マス=90、座標は `GameScene.cpp` 冒頭の `kTutorial*`）

| ゾーン | 範囲 | 仕掛け |
|---|---|---|
| A 視線誘導 | 列0-2 / 行0-8（地面） | スタート (135,0,200)。低い柵（z=270、高さ30）をジャンプ |
| B 行動誘導 | 行6-8 を+X | 見本の階段（列5）。列6に2段目を建てて崖（x=630、高さ180）を登る |
| C 即時FB | 列9-11 を+Z（高台・上面180） | 行11-14 の溝にとげ。溝の手前 (945,180,900) から復活。床を架けて渡る |
| D 段階的理解 | 行17-19 を-X（高台） | x=630 の編集壁3枚を開けた先にゴール (405,180,1665) |

## 1. 今回実装した内容（コミット `612cf31`。依頼者と合意した仕様なので理由なく変えない）

配置ルールの詳細は `CLAUDE.md` §3 に恒久ルールとして記載済み。ここには**コードを触る時に必要な要点だけ**残す。

### (a) 壁はカーソルの所・1マス以内（`GameScene::TryCreateCursorWallPlacement`）

- 照準は1マス（90）で打ち切る。置ける線は「今いるマスの前の辺」＋左右1マス（L字用）。
- 段は辺と照準の交点の高さ。**接地中は足元の段まで／1段上に積めるのはジャンプ中だけ**。
- 壁越し不可（`IsWallBlockedFromPlayer`）。壁は**真下**の支えが必要（`SupportsWithRects`）。
- **例外（消さない）**: 階段は壁配置の遮蔽物にしない。テスト `WALL_OVER_STAIRS` が固定。
- CreateStage Mode は従来経路のまま。

### (b) 床の板・階段の当たり判定

- 判定は `BuildingManager::IsHeadInsideFloorSlab(position, lastGroundedY)`。止め方は `PlayerBuildingCollisionComponent` で**進もうとした分のうち入る向きの成分だけ打ち消す**（前後・左右を分けて試し、片方が空いていれば縁を滑る）。
- **押し出しは採用しない**。失敗済みの3案（同じ轍を踏まない）: ①支持面を頭打ち→階段の下へ落ちる ②板から押し出す→毎フレーム ±36 で飛ぶ ③安全な位置へ戻す→引き戻されて落ちる。
- 床の板の頭当たりは「**半径10・足元から55**」の頭の円だけで見る（体は半径18・高さ40のまま）。
- 階段は「踏み面が **直近の接地面 + 30（`kStairsStepUpHeight`）** より高く、かつ頭（足元+55）より低い」所だけ進入不可＝頭より上なら下に潜り込める。**支持面（`TryGetFloorSupportTopY*`）にも同じ 30 制限**。

### (c) 自走テストの土台

- コマンド（Debug/Develop 限定）: `WALK dx dz 秒 [dash]`・`TRACK_BEGIN` / `TRACK_ASSERT maxStep maxFlips minY maxY notInside`・`ASSERT_INSIDE_PIECE`・`ASSERT_BODY_BLOCKED`。
- **静止した位置の判定だけでは何度もバグを見逃した**。移動が絡む修正は必ず `WALK` で歩かせて確かめる。
- `EDITOR_PLAYER_TELEPORT` は**歩ける面の上（±2）へ飛ばした時だけ**「直近の接地面」を更新する。
- エディタでは編集可能ピースが根元にならない（`RootMode::StageGeometryOnly`）。編集する床は固定の壁などで支えてから `BEGIN_EDIT_AT` → `SELECT_PATTERN` → `APPLY_EDIT`。

### (d) 素材は2枚だけ

- ステージ＝`assets/texture/Stage_Common.png`（コンクリート板）／建築＝`assets/texture/Build_Wood.png`（Fortnite 風の木）。**壁・床・階段すべてこの2枚のどちらか**。差し替えたい時はこの2ファイルを上書きするだけ（木は `docs/tools/make_build_wood_texture.ps1` で再生成も可）。旧 `Stage_PlainWall.png` / `Stage_PlainFloor.png` は未参照だが候補として残置。
- 選択は `BuildingPieceComponent::SetMaterialKind`（`Auto`/`Stage`/`Build`）。`Auto` = `isEditable ? 木 : 石`。**通常プレイで Player が置いたピースだけ生成時に `Build` 指定**（階段・Plain Floor は `isEditable=false` のため）。
- 編集できる壁/床は**1マスも抜いていない間は1つの箱**として描く（描画9回/4回→1回）。1マスでも抜くとマスごと描画に戻り、各マスはテクスチャの対応部分（3x3 / 2x2 の部分矩形 UV）を貼る。

### (e) 見た目（プレビュー・強調・編集）

| 内容 | 仕様 |
|---|---|
| 壁の裏側 | 太陽に背を向けた面は**表と同じ色のまま暗く**（`shader/buildingBoxPS.hlsl`、今は 0.55 倍）。**建築の木のみ**、ステージの石は従来どおり |
| プレビュー（置ける） | 置いた時のテクスチャ + 半透明の水色（壁・床・階段すべて） |
| プレビュー（置けない） | カーソルの先に**同じ種類**がある → プレビューを出さず**その1つを赤く染める**（テクスチャは残る）。無い／種類違い → 従来の赤いプレビュー |
| 赤くする条件 | 置けない時だけ／当たっている1つだけ／壁→壁・床→床と地面・階段→階段（ステージ側も対象）／**編集モードと CreateStage Mode は対象外** |
| 地面 | 大きな板なので**狙っているマス1つ分だけ**赤い板を出す（`GroundAimHighlight`） |
| 編集モード | テクスチャを残したまま、**マスの約8割**の半透明水色（選んだマスはうすい灰色）を重ねる。白いマスは廃止 |

- 実装の要点: `TexturedBoxDrawParams`（UV部分矩形 / 着色 / 裏面の暗さ）→ `buildingBoxPS.hlsl` へ `Material.Emission`=着色、`Material.Specular.x/y`=裏面の暗さ で渡す（`common.hlsl` は触っていない）。
- 赤くしたピースのポインタは持ち越さず、**毎フレーム全ピースのフラグを落としてから付け直す**（破棄されたピースを触らないため）。

## 2. 現在正常に動作している内容

- 本番チュートリアル（A〜D）を通しでクリアできる。clone したクリーンな状態でビルド・起動できる。
- コミット済み機能すべて（シャドウマップ・空・階段の上の床・プレビューのちらつき修正・上記 (a)〜(e)）: **依頼者の実機確認 OK**。
- 自動テストは全件 PASS（次項）。

## 3. 主な変更ファイル（`612cf31` で入ったもの）

- `scene/GameScene.{h,cpp}` … 壁のカーソル配置、階段の壁越し判定、`UpdateAimedPieceHighlight` / `ClearAimedPieceHighlight` / `TryShowGroundAimHighlight`、デバッグコマンド（`WALK` / `TRACK_*` / `ASSERT_*`）
- `GameObject/Building/BuildingManager.{h,cpp}` … 壁の支え判定、`IsHeadInsideFloorSlab`、`IsBodyInsidePiece`、階段の支持面の段差制限、天井判定の頭の円
- `Component/Building/BuildingPieceComponent.{h,cpp}` … 素材2枚の使い分け、マスの部分矩形 UV、無傷なピースの1箱描画、`SetPreviewStyle` / `SetAimed`、編集モードの見た目
- `Component/Player/PlayerBuildingCollisionComponent.{h,cpp}` … 入る向きの成分だけ打ち消す処理
- `Component/Player/PlayerControllerComponent.{h,cpp}` … `WALK` 用の移動入力の上書き
- `Component/Player/PlayerGroundCollisionComponent.{h,cpp}` … `GetLastGroundedY()`
- `system/TexturedBoxDrawer.{h,cpp}` / `system/CTexturedBoxMesh.h` … UV部分矩形・着色・裏面の暗さ
- `shader/buildingBoxPS.hlsl`（新規。`TPSBuildAction.vcxproj{,.filters}` に登録済み）
- `assets/texture/Stage_Common.png` / `assets/texture/Build_Wood.png`（新規）、`docs/tools/make_build_wood_texture.ps1`（新規）
- `EditorScript.txt` / `DebugScript.txt` … 壁・階段・床のテスト群。`CLAUDE.md` §3 … 恒久ルール追記

## 4. 実施済みのビルド・テスト・検証（最終: 9/18）

- **Debug / Develop / Release x64 ビルド成功**（通常の出力先）。
- **`DebugScript.txt` 299/299 Finished**（Debug・Develop。9/17〜18 に階段の層・足場の余裕・階段の上の床のテストを追加）。
- **`EditorScript.txt` 80/80 PASS**（Debug・Develop）。内訳: 階段8本（正面/上から/裏＝下に潜り込める/横/ダッシュ/ジャンプ中/2連の継ぎ目/地面からジャンプしても乗れない）、床5本、編集した床4本、壁・根元・性能ほか。
- 修正前に FAIL することを確認済み: 壁の①〜⑤、階段の裏/横からのすり抜け、床の板の手前で止まる（`ASSERT_BODY_BLOCKED`）。
- 見た目はスクリーンショットで確認（`debug_output/`）: `v_preview_ok` / `v2_aimed_built_wall` / `v2_aimed_stage_wall` / `v_aimed_floor` / `v_edit` / `v_back` / `tex8_wall` / `tex10_wall_edited`。依頼者の実機確認も OK。
- ローカルファイル5つはハッシュ一致。`DebugBootScene.txt` なし。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1`。結果 `debug_output/stage_editor_selftest.txt` / 進行 `editor_script_status.txt`。ASSERT が1つ失敗するとスクリプト全体が止まる。全部流すと3〜5分かかる。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`（BOM なし）、`TPS_ENABLE_DEBUG_SCRIPT=1`。別ファイルを流す時は `TPS_DEBUG_SCRIPT_FILE=<パス>`。状態 `debug_output/debug_script_status.txt`（`Active 0` で終了）。**起動前に古い status を消す**（消さないと前回の `Active 0` を読んで即終了と誤判定する）。終わったら `DebugBootScene.txt` を削除。
- 自分で起動した exe は **PID 指定で閉じる**。テストは1本ずつ、テスト中に並行ビルドしない。**exe 使用中（LNK1168）でも別 OutDir へビルドしない**。
- `ASSERT_MIN_FPS` は vsync（`Present(1,0)`）のため 60/30 の2択。**マシンが混んでいると 30.01 FPS で落ちる**ので、他の処理を止めてから測り直す。
- PowerShell の `Remove-Item Env:\...` は安全チェックに止められる → `$env:X = $null`。日本語を含む `.ps1` は **UTF-8 BOM 付き**で保存しないと文字化けする。
- Python は無い。画像・動画は ffmpeg（`CLAUDE.md` §4.1）。

## 4.5 9/17 追加修正: 階段/床が「足元の段」ではなく1段上に出ていた

- 症状（依頼者の動画 `TPSBuildAction 2026-09-17 22-45-24.mp4`）: 地面からジャンプして階段を置くと、着地した時にキャラの頭上（1マス上）に階段ができて**階段の下に潜る**。
- 原因: `GameScene::CreateFloorOrStairsPlacement` の層計算が `std::round(standingY / gridSize)`。ジャンプの頂点が約87（1マス=90の半分を超える）ため、ジャンプ中だけ層が +1 に切り替わっていた。
- 修正: 通常プレイは**切り捨て（足元の段）**に変更。CreateStage Mode は従来どおり四捨五入。連続設置のため「階段の上に立っている間は1段上」の判定を明示的に追加した（従来は四捨五入が偶然その役をしていた）。
- 回帰テスト: `DebugScript.txt` に追加（孤立した床の上でジャンプ → `ASSERT_PREVIEW Stairs 90 0 89 0 1` ×3 ＋ 階段の上での連続設置 `ASSERT_PREVIEW Stairs 90 1 90 0 1`）。**修正前の exe では 183 行目で `actual (90,1,89)` となり FAIL することを確認済み**。

## 4.55 9/18 修正: 階段の上に床があると、床に押し出されて階段の先へ抜けていた

- 症状（依頼者指摘＋`camera_probe_log.txt`）: 階段の真上に床（天井）がある状態で登ると、頭が床に当たった所で止まらず**そのまま前進して階段に沈み、階段の先の地面へ抜ける**。
- 再現（`X` 方向に登る階段でだけ起きる）: 足元 y が 25.7 → 32.4 → **-4.7** → 0 と落ちて、x は進み続けた。**Z 方向に登る階段では起きない**。
- 原因: `PlayerBuildingCollisionComponent` の「板に入る向きの成分だけ打ち消す」処理が、残す候補（`keepX` / `keepZ`）を**1フレーム前の低い高さ**で判定していた。登る向きの成分でも「その高さなら頭は当たらない」になってしまう。X 成分を先に試すため、X 方向に登る階段でだけ通ってしまっていた（Z 方向は偶然 Z 成分が落とされていた）。
- 修正: 候補を**そのXZに立った時の高さ**（`TryGetFloorSupportTopY`）へ持ち上げてから頭の判定をする。横へ滑る成分は階段の高さが変わらないので、**縁に沿って滑る挙動はそのまま**（`EditorScript` の「斜めに歩くと前は止まり、横へは滑る」テストが通ることで確認）。
- 注意: `TryGetFloorSupportTopY` は `ignoreUnassistedStepGate=true` だと**階段を丸ごと除外する**（よじ登り対策）。斜面の高さが欲しい時は `false` を渡すこと。ここで一度ハマった。
- 回帰テスト: `DebugScript.txt`（X方向に登る階段＋天井の床を2秒歩いて登り、そこから押し続けても足元 y が 20〜45 から動かないこと）。**修正前の exe では `y=-0.26` で FAIL** することを確認済み。

## 4.6 9/17 追加実装: キャラの Inspector に当たり判定の可視化と調整を追加

Player Information > Collision に以下を足した（Debug/Develop 限定。既存の Collision Radius / Height / Collision Visible はそのまま）。

| 種別 | 内容 |
|---|---|
| 調整（スライダー＋直接入力の2段） | `Foot Support Margin`（足場判定の余裕。既定18）／`Stairs Step Up Height`（階段を歩いて登れる段差。既定30） |
| 可視化 | `Foot Support Circle Visible`（足元の緑の円盤・半径＝余裕）／`Head Circle Visible`（頭の水色の球・半径10・足元から55）／`Visual Height Line Visible`（見た目の身長55＝オレンジ と 当たり判定の上端40＝うすいオレンジ の2本）／`Ground / Step Line Visible`（直近の接地面＝紫 と 歩いて乗れる段差の上限＝ピンク の2本。階段の斜面と交わる所が境目になるよう1マス分の大きさで描く） |
| 読み取り専用の一覧 | 体 半径×高さ・頭の円・頭の高さ・足場の余裕・階段の段差・グリッド・編集1セル・壁/床/階段の厚み・ジャンプ力/重力・移動/ダッシュ速度・直近の接地面（依頼者指定「調整済みの数値は必ず見えるようにする」） |

- **可視化は `GameScene::DrawPlayerCollisionGizmos()` にまとめてある**。`GameScene::OnDraw` は **StageEditer モードだと早期 return する**ため、`StageEditorController::RenderWorldInto` からも呼んでいる（呼ばないとエディタでチェックを入れても何も出ない。9/18 依頼者指摘。既存の `Collision Visible` も同じ理由で効いていなかった）。SceneView / GameView の両方に出る。**今後この種の3D可視化を足す時は、必ず両方の経路に通すこと**。
- **Player Information の全項目に日本語のツールチップを付けてある**（9/18 依頼者指定「英語で何が書いてあるか分からない」）。ラベルは英語のまま、マウスを載せると日本語の説明が出る。ウィンドウの先頭に「? 項目にマウスを載せると日本語の説明が出ます」の一行を出して気づけるようにしてある。実装は `GameScene.cpp` の `ItemTooltipJa` / `LabelWithTooltipJa`（`U8(u8"…")` を使う。Inspector の既定フォントは `GetGlyphRangesJapanese()` なので日本語はそのまま出る。`kHudKanjiUtf8` への追加は **HUD だけ** 必要で、ここでは不要）。
- 値の保存は既存の `Save Player Settings`（`GameSceneDebugSettings.txt`）。キーは `PlayerFootSupportMargin` / `PlayerStairsStepUpHeight` / `PlayerSupportCircleVisible` / `PlayerHeadCircleVisible` / `PlayerVisualHeightLineVisible` / `PlayerStepLineVisible`。
- 実装: 足場の余裕は `PlayerGroundCollisionComponent::SetFootSupportMargin`（**足場判定だけ**に使う。天井・体の押し戻しは体の半径のまま）、階段の段差は `BuildingManager::SetStairsStepUpHeight`。
- 自走検証用コマンドを追加: `FOOT_SUPPORT_MARGIN value` / `STAIRS_STEP_UP_HEIGHT value` / `COLLISION_VISIBLE body support head [visualHeight stepLine]`（後ろ2つは省略可）。`ASSERT_FLOOR_SUPPORT` は体の半径ではなく**足場の余裕**を使うようにした。
- 回帰テスト（`DebugScript.txt`）: 床の縁から16外の点が、余裕18なら立てる／余裕9なら落ちる／余裕9でも6外なら立てる、を確認。**余裕が本当に効いている**ことの証明になる。

## 5. 未解決の問題

1. **【依頼者が実機で詰める】足場判定の余裕**: 床の判定はマスぴったり（編集1セル=45）だが、足場判定が**プレイヤーの半径18ぶん**外まで効くため縁から18はみ出して立てる。その結果 **1マスの穴で落ちる範囲は 45−18×2＝9 しかない**。依頼者は **B案（余裕9＝落ちる範囲27）** を希望。**§4.6 で Inspector から調整・可視化できるようにしたので、実機で値を決めてもらう段階**。決まったら既定値（`GameScene.h` の `m_playerFootSupportMargin`）を書き換える。
2. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
3. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
4. 以前からの課題: 当たり判定(40)と見た目(55)の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり（床→階段で数フレーム −10 程度沈む）／StageLayout に PlayerSpawn/Goal の種別を保存していない／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。

## 6. 次に行う作業

1. **未 push のコミットを `origin/hatada` へ push**（依頼者に確認してから）。
2. **依頼者が Inspector で足場判定の余裕を詰める**（§4.6 で実装済み。B案＝9 が第一候補）。決まった値を `GameScene.h` の既定値へ反映する。
3. 9/18 ゾーンをつなぐ・通しテスト（**依頼者のゾーン案が必要**）。
4. 9/19 実機確認・Release で録画・資料差し替え（§5-2 の文言修正も）→ 9/20 予備。
5. 見た目の微調整は数値1つで変えられる: 裏面の暗さ `kBuildBackFaceShade`、プレビューの水色 `kPreviewTintColor` / `kPreviewAlpha`、狙った対象の赤 `kAimedTintColor`、編集マスの大きさ `kEditMarkerScaleWall` / 濃さ `kEditMarkerAlpha`（`BuildingPieceComponent.cpp`）、地面の赤 `kAimedGroundColor`（`GameScene.cpp`）。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **80/80**）、`DebugScript.txt` が最後まで Finished（今は **299/299**）。
- 新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL することを確認済み」。移動が絡む修正は `WALK` で歩かせたテストにする。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

## 8. 【標準】Play→Stop ログから原因を探る方法

1. 依頼者にエディタで Play → 症状 → Stop してもらい、`debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/mode/edit・pieces）を**すぐスクラッチに控える**（次のテスト実行で上書きされる）。
2. 動画があれば ffmpeg でコンタクトシート・個別フレームを作り、症状のフレームを数値で特定する。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
3. 「1フレームで大きく動いた所」を抜き出すと、押し出し・ワープ・ガタつきの原因がすぐ分かる。
4. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
