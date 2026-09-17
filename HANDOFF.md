# HANDOFF

更新日: 2026-09-17

- ルート: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。過去をゼロから再調査せず、現在のコードとこの引き継ぎを基準にする。
- 参考: [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/StageEditer_完成仕様書.md](docs/StageEditer_完成仕様書.md) / [docs/ライティング改善_実装仕様書.md](docs/ライティング改善_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）
- ブランチ `hatada`。最新コミット `3002767`（`origin/hatada` へ push 済み）。
- **9/16〜9/17 の建築・当たり判定まわりは全部未コミット**。自動テストは全件 PASS、**依頼者の実機確認が終わり次第コミット・push**。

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

## 1. 今回実装した内容（すべて未コミット）

恒久ルールは `CLAUDE.md` §3 に記載済み。**イメージ図で依頼者と合意した内容なので理由なく変えない**。

### (a) 壁をカーソルの所に置く（9/16）

通常プレイの壁は `GameScene::TryCreateCursorWallPlacement`（CreateStage Mode は従来経路）。

| 内容 | 仕様 |
|---|---|
| 照準の到達距離 | キャラから1マス（90）で打ち切る。1マスより先の壁は掴まない＝遠くに赤プレビューを出さない |
| 置ける線 | 「今いるマスの前の辺」1本だけ。横は左右1マス（L字に置くため） |
| 段 | その辺の面と照準が交わる高さ。**接地中は足元の段まで／1段上に積めるのはジャンプ中だけ**。ジャンプ中はカーソルの左右で積む列を選べる |
| 壁越し | 候補の辺との間に壁があれば、キャラがいるマスの前の辺に戻す（`IsWallBlockedFromPlayer`） |
| 支え | 壁は**真下**の支えが必要。横に並ぶだけ・角だけ接する支えでは置けない（`SupportsWithRects`） |
| 階段 | 壁越しには置けない。壁で遮られたらキャラがいるマスに出す |
| **例外（消さない）** | **階段は壁配置の遮蔽物にしない**。階段のマス越しにも壁を置ける（隣のマスの階段越しも含む）。範囲は上記の1マス以内のまま。テスト `WALL_OVER_STAIRS` が固定 |

### (b) 床の板・階段の当たり判定（9/17）

- **判定は `BuildingManager::IsHeadInsideFloorSlab(position, lastGroundedY)`**（床の板＋階段をまとめた「入ってはいけない位置か」）。止め方は `PlayerBuildingCollisionComponent` で**進もうとした分のうち入る向きの成分だけ打ち消す**（前後・左右を分けて試し、片方が空いていれば縁に沿って滑る。戻り先も入れない時は閉じ込めないよう通す）。
- **押し出しは採用しない**。試して失敗した3案（同じ轍を踏まないこと）:
  1. 支持面を頭打ち → 頭が床にめり込んだまま前進して階段の下へ落ちる
  2. 板から押し出す → 床の板は階段と同じマス全体を覆うので毎フレーム ±36 で飛ばされる
  3. 直前の「安全な位置」へ戻す → 前も後ろも動けず、離れた位置へ引き戻されて落ちる
- **床の板**: 頭は「半径10・足元から55（見た目の身長）」の小さい円で見る。体の半径18で見ると編集で開けた穴の下でも隣の板に反応するため。天井判定（ジャンプ）も同じ頭の円なので、ジャンプで頭が床にめり込まない。体の当たり判定（半径18・高さ40）は変えていない。
- **階段**: 進入不可は「踏み面が **直近で接地していた面 + 30（`kStairsStepUpHeight`）** より高く、かつ **頭（足元+55）** より低い」所だけ。
  - 踏み面が頭より上 → **階段の下に潜り込める**
  - 踏み面が登れる高さ以下 → 今までどおり歩いて乗れる
  - **支持面（`TryGetFloorSupportTopY` / `TryGetFloorSupportTopYAlongMovement`）にも同じ 30 の制限**。横の進入だけ止めても、支持面がジャンプ中の体を持ち上げて階段の上に乗れてしまうため。

### (c) 自走テストの土台（9/17）

- 新コマンド（Debug/Develop 限定）: `WALK dx dz 秒 [dash]`（移動入力の上書き）・`TRACK_BEGIN` / `TRACK_ASSERT maxStep maxFlips minY maxY notInside`（歩いている**全フレーム**を一括検査＝すり抜け・ワープ・押し出し・ガタつき・落下）・`ASSERT_INSIDE_PIECE x y z 0|1`・`ASSERT_BODY_BLOCKED x y z 0|1`。
- **静止した位置の判定だけでは今回のバグを何度も見逃した**。移動が絡む修正は必ず `WALK` で歩かせて確かめる。
- `EDITOR_PLAYER_TELEPORT` は**歩ける面の上（±2）へ飛ばした時だけ**「直近の接地面」を更新する（更新しないと飛ばした先で動けず、常に更新すると「高い床へ下から乗れない」テストの前提が壊れる）。
- エディタでは**編集可能ピースが根元にならない**（`RootMode::StageGeometryOnly`）。編集する床は固定の壁などで支えてから `BEGIN_EDIT_AT` → `SELECT_PATTERN` → `APPLY_EDIT`（支えが無いと崩壊して `floor not found`）。床の編集セル: `floor_one_1`=左手前、`floor_two_left`=左半分（index 0,2）。

### (d) テクスチャを2枚に統一（9/17）

- **素材は2枚だけ**。壁/床/階段のどれも、この2枚のどちらかを貼る。
  - ステージ素材: `assets/texture/Stage_Common.png`（現在の中身はコンクリート板＝旧 `Stage_PlainFloor.png`）
  - 建築素材: `assets/texture/Build_Wood.png`（Fortnite 風の木の板。`docs/tools/make_build_wood_texture.ps1` で生成。差し替え自由）
  - 見た目を変えたい時は**この2ファイルを差し替えるだけ**。旧 `Stage_PlainWall.png` / `Stage_PlainFloor.png` は参照していないが、差し替え候補として残してある。
- どちらを貼るかは `BuildingPieceComponent::SetMaterialKind`（`Auto` / `Stage` / `Build`）。
  `Auto` = `isEditable ? 建築素材 : ステージ素材`。**通常プレイで Player が置いたピースだけ生成時に `Build` を指定**する
  （階段・Plain Floor は `isEditable=false` だが建築素材にしたいため。CreateStage Mode で置く分は `Stage`）。
- 編集できる壁/床は、**1マスも抜いていない間は継ぎ目のない1つの箱**として描く（テクスチャが1枚の板に見える＋描画が9回/4回→1回）。
  1マスでも抜くと従来どおりマスごとの描画に戻り、各マスはテクスチャの対応する部分（3x3 / 2x2 の部分矩形 UV）だけを貼る。
- 部分矩形 UV は `TexturedBoxDrawerDraw(..., uvOffset, uvScale)`（`CTexturedBoxMesh::SetUVRect` + 動的頂点バッファの `Modify`。同じ矩形が続く間は作り直さない）。
- **プレビューはテクスチャを貼らない**（置ける＝緑／置けない＝赤の半透明のまま）。編集オーバーレイ中も従来どおり単色。

### (e) 建築の見た目3点（9/17 夕・依頼者と合意した仕様）

| 内容 | 仕様 |
|---|---|
| 壁の裏側 | 太陽に背を向けた面は**表と同じ色のまま暗くする**（`shader/buildingBoxPS.hlsl`）。以前は空の環境光だけになり青白く＝別の素材に見えていた。**対象は建築（木）のみ**、ステージ（石）は従来どおり |
| プレビュー（置ける） | **置いた時のテクスチャ + 半透明の水色**。壁・床・階段すべて |
| プレビュー（置けない） | カーソルの先に**同じ種類**のピースがある → **プレビューを出さず、そのピースを赤く染める**（テクスチャは残るので何があるか分かる）。それ以外（何も無い／種類が違う） → 従来どおり**赤いプレビュー** |
| 赤くする条件 | **置けない時だけ**／**カーソルが当たっている1つだけ**／壁を持つ→壁、床を持つ→床・地面、階段を持つ→階段（ステージ側も対象）／**編集モード中は対象外**／CreateStage Mode も対象外 |
| 地面 | 地面は1枚の大きな板なので、**狙っているマス1つ分だけ**赤い板を出す（`GroundAimHighlight`） |
| 編集モード | マスの**テクスチャは残したまま**、その上に**マスの約8割**の大きさで半透明の水色（なぞって選んだマスはうすい灰色）を重ねる。白いマスは廃止 |

- 実装: `TexturedBoxDrawParams`（UV部分矩形 / 着色 / 裏面の暗さ）→ `shader/buildingBoxPS.hlsl` へ `Material.Emission`=着色、`Material.Specular.x/y`=裏面の暗さ で渡す。
- `BuildingPieceComponent::SetPreviewStyle` / `SetAimed`、`GameScene::UpdateAimedPieceHighlight` / `ClearAimedPieceHighlight` / `TryShowGroundAimHighlight`。
- 赤くしたピースのポインタは持ち越さず、**毎フレーム全ピースのフラグを落としてから付け直す**（破棄されたピースを触らないため）。

## 2. 現在正常に動作している内容

- コミット済み機能すべて（シャドウマップ・空・階段の上の床・プレビューのちらつき修正 など）: **依頼者の実機確認 OK**。
- 本番チュートリアル（A〜D）を通しでクリアできる。clone したクリーンな状態でビルド・起動できる。
- 上記 (a)(b)(c): **自動テスト全件 PASS**。依頼者の実機確認は「階段の下に潜り込める／ジャンプで階段に乗れない／グワングワンしない」まで確認済みの回答待ち。

## 3. 主な変更ファイル（未コミット分）

- `scene/GameScene.{h,cpp}` … 壁のカーソル配置（`TryCreateCursorWallPlacement` / `IsWallBlockedFromPlayer`）、階段の壁越し判定、デバッグコマンド（`WALK` / `TRACK_*` / `ASSERT_INSIDE_PIECE` / `ASSERT_BODY_BLOCKED`）
- `GameObject/Building/BuildingManager.{h,cpp}` … 壁の支え判定、`IsHeadInsideFloorSlab`（床の板＋階段）、`IsBodyInsidePiece`、階段の支持面の段差制限、天井判定の頭の円
- `Component/Player/PlayerBuildingCollisionComponent.{h,cpp}` … 入る向きの成分だけ打ち消す処理
- `Component/Player/PlayerControllerComponent.{h,cpp}` … `WALK` 用の移動入力の上書き（dash 込み）
- `Component/Player/PlayerGroundCollisionComponent.{h,cpp}` … `GetLastGroundedY()` 追加（失敗した頭打ち案のコメントも残してある）
- `scene/StageEditorController.cpp` … `EDITOR_PLAYER_TELEPORT` の接地面更新
- `EditorScript.txt` … 壁のテスト群 + **A群（階段8本）/ B群（床5本）/ C群（編集した床4本）**
- `DebugScript.txt` … 冒頭の壁テストを新ルールへ書き直し
- `CLAUDE.md` §3 … 恒久ルール追記
- `Component/Building/BuildingPieceComponent.{h,cpp}` … テクスチャ2枚の使い分け（`BuildingMaterialKind` / `SetMaterialKind`）、マスの部分矩形 UV、無傷なピースの1箱描画
- `system/CTexturedBoxMesh.h` / `system/TexturedBoxDrawer.{h,cpp}` … 部分矩形 UV 対応
- `assets/texture/Stage_Common.png` / `assets/texture/Build_Wood.png`（新規）、`docs/tools/make_build_wood_texture.ps1`（新規・木テクスチャ生成）
- `shader/buildingBoxPS.hlsl`（新規・建築/ステージの箱用。着色と裏面の暗さ）、`TPSBuildAction.vcxproj{,.filters}` へ登録

## 4. 実施済みのビルド・テスト・検証（最終: 9/17 14:02）

- Debug / Develop / Release x64 ビルド成功（通常の出力先）。
- `EditorScript.txt` **80/80 PASS**（Debug・Develop）。内訳に A群=階段8本（正面から登る／上から降りる／裏から＝階段の下に潜り込める／横から／ダッシュ／ジャンプしながら／2連の継ぎ目／地面からジャンプしても階段に乗れない）、B群=床5本（上を渡る／縁で落ちる／1段上の床の下をくぐる／端すれすれ／落下して乗る）、C群=編集した床4本（穴の上で落ちる／残ったセルの上は落ちない／穴の下は登れてバックできる／残ったセルの下は手前で止まる）。
- `DebugScript.txt` **235/235 Finished**（Debug・Develop）。
- 修正前に FAIL することを確認済み: 壁の①〜⑤、階段の裏/横からのすり抜け（A3/A4）、床の板の手前で止まる（`ASSERT_BODY_BLOCKED`）。
- ローカルファイル5つはハッシュ一致。`DebugBootScene.txt` なし。

### テクスチャ統一（§1 (d)）の検証（9/17 夕）

- Debug / Develop / Release x64 ビルド成功。`DebugScript.txt` **235/235 Finished**（Debug・Develop）、`EditorScript.txt` **80/80 PASS**（Debug）。
- スクリーンショットで確認（`debug_output/`）: `tex8_wall`（建てた壁＝木の板1枚）/ `tex10_wall_edited`（中央を抜くと真ん中だけ欠ける）/ `tex8_stairs`（Player が置いた階段＝木）/ `tex9_floor`（床＝木）/ `stage_look_concrete` `stage_look_brick`（ステージ素材の候補2種）。
- 一時的に Develop の `ASSERT_MIN_FPS 40` が 30.01 FPS で落ちたが、**マシンが他の処理（ビルド等）で混んでいた時だけ**で、空いている時に再測定したら PASS（vsync なので 60/30 の2択に落ちる）。テクスチャを全部外しても同じ値だったので、この変更が原因ではない。

### 建築の見た目3点（§1 (e)）の検証（9/17 夜）

- Debug / Develop / Release x64 ビルド成功。`DebugScript.txt` **235/235 Finished**（Debug・Develop）、`EditorScript.txt` **80/80 PASS**（Debug・Develop）。
- スクリーンショット（`debug_output/`）: `v_preview_ok`（置ける＝木+水色）/ `v2_aimed_built_wall`（建築の壁が赤・木目が見える）/ `v2_aimed_stage_wall`（ステージの石壁が赤）/ `v_aimed_floor`（床を持って地面 → マス1つだけ赤）/ `v_edit`（編集＝木の上に大きい水色マス）/ `v_back`（壁の裏が青白くならず影のように暗い）。

### 自走テストの要点

- **EditorScript**: `TPS_ENABLE_EDITOR_SCRIPT=1`。結果 `debug_output/stage_editor_selftest.txt`。単独ブロックは `TPS_EDITOR_SCRIPT_FILE=<パス>`。ASSERT が1つ失敗するとスクリプト全体が止まる（落ちるケースを一覧にしたい時は、そのブロックの ASSERT を外した変種ファイルを作って流す）。
- **DebugScript**: `DebugBootScene.txt` に `GameScene`（BOM なし）、`TPS_ENABLE_DEBUG_SCRIPT=1`。状態 `debug_output/debug_script_status.txt`（`Active 0` で終了）。終わったら削除。
- 自分で起動した exe は **PID 指定で閉じる**。テストは1本ずつ、テスト中に並行ビルドしない。**exe 使用中（LNK1168）でも別 OutDir へビルドしない**（依頼者のゲームなら閉じてもらう。依頼者から「ビルド時は強制終了して良い」と許可済み）。
- PowerShell の `Remove-Item Env:\...` は安全チェックに止められる → `$env:X = $null`。`Remove-Item` に MSBuild のパス変数を混ぜない（保護パス扱いで止まる）。
- Python は無い。画像・動画は ffmpeg（`CLAUDE.md` §4.1）。

## 5. 未解決の問題

1. **【次の相談】足場判定の余裕を B案へ**: 床の判定はマスぴったり（編集1セル=45）だが、足場判定が**プレイヤーの半径18ぶん**外まで効くため、床の縁から18はみ出して立てる（実測: 16 外＝立てる / 19 外＝落ちる）。その結果 **1マスの穴で実際に落ちる範囲は 45−18×2＝9 しかない**。依頼者は **B案（余裕を半分の9にする＝穴で落ちる範囲27）** を希望。
   **ただし「値を Inspector（キャラの Debug UI）で調整できるようにしてから決めたい」との要望あり**。→ 次チャットで「キャラの Inspector に足場判定の余裕などの調整項目を増やす」相談から始める。
2. 壁/階段まわり（§1 (a)(b)）は依頼者の実機確認の最終回答待ち。OK が出たらまとめてコミット・push。
3. 色の統一: §1 (d)(e) で完了（建築＝木 / ステージ＝石 / プレビュー＝水色 / 狙っている対象＝赤）。**依頼者の実機確認待ち**。
4. 資料 `就職作品資料説明_ver1.2.pptx` の文言修正（9/19 にスクショ差し替えと一緒に）: 9枚目「ステージ形で促す」→「ステージの形で促す」、8枚目「向かないないと」の重複、5枚目「頂き」→「いただき」、10枚目「ゴール方向」→「次に進む方向」、12枚目「建築を置けない/置ける」→「建築できない/できる」。
5. ポーズ/設定画面の文字がにじむ（HUD フォントへ切替で直る）。Play→Stop ログ（`[一時診断]`）が Release でも動く。
6. 以前からの課題: 当たり判定(40)と見た目(55)の差／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり（床→階段の継ぎ目で数フレーム −10 程度沈む）／StageLayout に PlayerSpawn/Goal の種別を保存していない／旧 `StageEditerScene` が残っている／Debug の建築プレビュー中は約33 FPS。

## 6. 次に行う作業

1. **キャラの Inspector（Debug UI）に当たり判定まわりの調整項目を足す相談 → 実装**（足場判定の余裕＝現在は半径18 固定、など）。そのうえで B案（余裕9）を依頼者が実機で詰める。
2. §1 (a)(b)(d) の実機確認の残りを回収 → OK ならまとめてコミット・push。
   (d) はステージ素材をコンクリート板（既定）／レンガのどちらにするかの返事待ち。差し替えは `Stage_Common.png` を上書きするだけ。木の見た目を変える時は `Build_Wood.png` を差し替える（`docs/tools/make_build_wood_texture.ps1` で調整して再生成も可）。
3. 9/18 ゾーンをつなぐ・通しテスト（**依頼者のゾーン案が必要**）。
4. 9/19 実機確認・Release で録画・資料差し替え（§5-4 の文言修正も）→ 9/20 予備。

## 7. Definition of Done（現時点）

- Debug / Develop / Release x64 ビルドが成功する（通常の出力先。exe の更新時刻を確認）。
- `EditorScript.txt` が Debug と Develop で全件 PASS（今は **80/80**）、`DebugScript.txt` が最後まで Finished（今は **235/235**）。
- 新しい回帰テストは「修正前の exe、または期待値を逆にした時に FAIL することを確認済み」。移動が絡む修正は `WALK` で歩かせたテストにする。
- 依頼者のローカルファイルと Play→Stop ログが変わっていない。一時ファイル（`DebugBootScene.txt`、差し替えた `DebugScript.txt`）が残っていない。
- 見た目・操作感は**依頼者の実機で OK** をもらって完了とする。未確認の項目は未確認と明記する。

## 8. 【標準】Play→Stop ログから原因を探る方法

1. 依頼者にエディタで Play → 症状 → Stop してもらい、`debug_output/camera_probe_log.txt`（1フレーム1行: player 座標・cam・yaw/pitch・build/mode/edit・pieces）を**すぐスクラッチに控える**（次のテスト実行で上書きされる）。
2. 動画があれば ffmpeg でコンタクトシート・個別フレームを作り、症状のフレームを数値で特定する。カメラ forward = (sinY·cosP, sinP, cosY·cosP)。
3. 「1フレームで大きく動いた所」を抜き出すと、押し出し・ワープ・ガタつきの原因がすぐ分かる。
4. 再現する回帰テストを先に書き、修正前に FAIL → 修正 → PASS → 全回帰 → スクショ確認。
