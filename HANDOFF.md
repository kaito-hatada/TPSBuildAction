# HANDOFF.md

現在の開発状況の記録。恒久ルールは [CLAUDE.md](CLAUDE.md) を参照。
このファイルは現在地のスナップショットであり、記録集ではない。機能完成・チャット切替時に更新し、不要になった古い情報は削除・要約する。

## 現在の目的

就職作品として「最後まで遊べる」TPS建築アクションゲームに仕上げる。

最終ゴール像: 1.スタート〜ゴールのステージ 2.壁建築・壁編集を遊びとして使える 3.キャラ操作の質 4.シーン遷移(タイトル/ゲーム/クリア/ゲームオーバー) 5.簡易UI 6.可能ならBGM/SE

## 今回実装した内容（未コミット）

直近2セッション分。依頼者の実機テストで見つかった3件の不具合を修正:

- **Stairs連続設置が見上げで1段飛ばしになるバグを修正**: 「カーソルを見上げると1段上を候補にする」機能(`CalculateCursorVerticalLayerOffset`)がStairsにも効いてしまっていた。`GameScene::CreateFloorOrStairsPlacement`でこのオフセットを`BuildingType::Floor`専用に限定し、Stairsは常にPlayerの現在Y基準に固定(見上げ挙動はFloor/天井専用の機能として残す)。
- **W押しっぱなしでカメラ回転させてもPlayer正面が追従しないバグを修正**: 移動方向はカメラ向きへ毎フレーム瞬時に切り替わるのに、体の向きは"遊び45度+滑らか回転"で遅れていたのが原因。`PlayerControllerComponent::UpdateFacingTowardCamera`に`isMoving`引数を追加し、移動中は遊びなしで即座にカメラ方向へ向くよう変更(静止時は従来通りの遊び+滑らか回転を維持)。
- **編集可能な壁を指すとFキー案内(□にF)を画面中央に表示**: `GameScene::FindEditableWallUnderCursor()`(カメラ向き基準、`TryBeginWallEdit`と共通)で対象を探索し、`DrawEditPrompt()`でImGuiのForeground DrawListに矩形+"F"を直接描画(テクスチャ不要)。デバッグ表示ではなく正式なゲームUIとしてDebug/Release両方に表示。編集モード中は非表示。
- 未使用になった`CalculateBuildForward()`(Player体の向き基準)を削除(全ターゲティングがカメラ基準に統一されたため)。

### 1つ前のセッション: カーソル基準建築 + 根本(Root/Support)

- 建築方向の基準を「Playerの体の向き」→「画面中央カーソル(=カメラの向き)」へ変更(`CalculateCameraForward`/`CalculateCursorAimDirection`/`CalculateCursorVerticalLayerOffset`)。カーソルUI(`assets/texture/cursor_01.png`、白=建築可能/赤=不可能)を`DrawBuildCursor()`でImGui経由で画面中央に固定表示。
- `BuildingManager`に根本(Root/Support)判定を追加(`IsGroundOrSupportReachable`/`CollapseUnsupportedPieces`/`AreBoundsAdjacent`)。空中への単独設置を禁止し、支えを失ったピースは自動崩壊。CreateStage用`isFixedGeometry`ピースは対象外。
- DebugScriptに`CAMERA_PITCH`/`DESTROY_AT`コマンドを追加。

### それ以前(要約)

建築配置のPlayer正面&最近接グリッドスナップ(Fortnite寄せ、依頼者確認済み「完璧」)、CreateStage専用ウィンドウ、Stairsのめり込み補正、ウィンドウ最小化/最大化、プレイ中のマウスカーソル非表示/固定、よじ登り(CLIMB)。いずれも下記「正常に動作している内容」に反映済み。

## 現在正常に動作している内容

- `Debug|x64`ビルド成功、警告0・エラー0
- Stairsの連続設置(見上げてもレイヤーが飛ばない)。Floorは見上げ挙動を維持(1段上の頭上候補)
- 移動中(WASD押しっぱなし)にカメラを振ると、Playerの正面が遅延なくカメラ方向へ追従(静止時は遊び+滑らか回転)
- カーソルが編集可能な壁を指すと「F」案内が表示され、実際にFキーで編集を開始できる(Debug/Release両方)
- 画面中央固定の建築カーソル(白=建築可能/赤=不可能)。ピクセルRGBで色を実測確認済み
- カーソル基準の建築配置候補(壁/床/階段): カメラの水平向き+ピッチから候補グリッドを決定
- 根本(Root/Support): 空中への単独設置を禁止し、地面またはRoot/Support有効な既存ピースへの隣接のみ設置可能。支えを失ったピースは自動崩壊
- 建築(壁/床/階段)は常にPlayerの正面&一番近いグリッド1マスへスナップ(**依頼者確認済み「完璧」**)
- DebugUI/DebugScriptからCamera Yaw/Pitchを直接操作可能(`CAMERA_YAW`/`CAMERA_PITCH`コマンド)
- 建築システム本体(壁配置・グリッド線スナップ・3x3編集・Plain Wall・`StageLayout.txt`保存読込)
- CreateStageウィンドウでのPlain Wall/Floor/Stairs配置・厚み調整・自動保存
- PlayerInformationのSave/Load Player Settingsボタンで明示的に保存/復元(自動保存なし)
- Stairsの当たり判定(踏み面と一致、先端付近まで連続支持)
- ウィンドウの最小化/最大化/閉じるボタン、最大化時も描画が崩れない
- プレイ中のカーソル非表示/固定、Alt押下中の解放、フォーカス喪失時の自動復帰(依頼者確認済み)
- よじ登り: ジャンプ単体ではPlain Floor(壁1マス上)に届かず、CLIMBキーで壁の半分より上からのみ届く

## 主な変更ファイル

```text
scene/GameScene.h/.cpp                                   カーソル基準の建築方向/縦グリッド層計算(Stairs除外)、
                                                           建築カーソルUI・Fキー編集案内UIの描画、
                                                           FindEditableWallUnderCursor()新設、Root/Support判定の
                                                           呼び出し、DebugScriptコマンド(CAMERA_PITCH/DESTROY_AT等)
GameObject/Building/BuildingManager.h/.cpp                根本(Root/Support)判定(IsGroundOrSupportReachable/
                                                           CollapseUnsupportedPieces/AreBoundsAdjacent/
                                                           DestroyPieceAtGrid)
Component/Player/PlayerControllerComponent.h/.cpp         移動中はカメラ方向へ遊びなしで即座に追従、静止時は
                                                           従来の遊び+滑らか回転を維持(isMoving引数を追加)
system/Camera/TPSCamera.h/.cpp                             SetYaw()/SetPitch()(DebugUI/DebugScript用)
system/CTexture.h                                          GetSRV()追加(カーソルUI用)、UTF-8 BOM付与(警告解消)
assets/texture/cursor_01.png                               建築カーソルUI用テクスチャ
DebugScript.txt                                           上記機能の検証用サンプル(Git管理下、要更新の都度上書き)
```

## 実施済みのビルド・テスト・検証

- `Debug|x64`フルリビルド成功(警告0・エラー0)を各修正後に都度確認
- Stairs見上げバグ: 同一standingYのまま`CAMERA_PITCH`を0→45度にしても`Preview Pos`が完全一致することをスクリーンショットで確認。Floorは同条件で正しく+1層されることも回帰確認済み
- カメラ追従: 静止時(30度は維持・90度は追従)の回帰確認はDebugScriptで実施済み。**移動中の追従はDebugScriptがWASD入力を模擬できず自動検証できていない(実機確認待ち)**
- Fキー編集案内: 壁設置直後に「F」案内が表示され、`BEGIN_EDIT`で`Edit Mode: ON`になり案内が消えることを確認済み
- カーソル基準建築+根本(Root/Support): DebugScriptで「浮いた場所は置けない→地上に置く→真上を見ると隣接扱いで置ける→地上ピースを破壊すると上のピースも崩壊」までWall Count 0→1→2→0の推移とカーソルのピクセルRGB(白/赤)を実測確認済み
- (それ以前)建築配置の正面&最近接グリッド化、CreateStage Modeのリセット、Stairsの接地Y、ウィンドウ操作、カーソル非表示/固定など、自動検証または依頼者の実機プレイで確認済み

## 未解決の問題

- **【要依頼者確認】移動中のカメラ追従の"感触"**: 遊びなしで即座に追従する変更が実際に違和感ないか。カクつく/回転しすぎる等あれば、瞬時切り替えではなく高速な滑らか回転(turn speedを数倍等)に調整可能。
- **【要依頼者確認】カーソル基準建築の見た目・操作感**: 見上げしきい値(既定30度)、カーソル/F案内のサイズ・表示位置は暫定値。
- **【要判断】根本(Root/Support)のAABB近接判定の許容量**: `AreBoundsAdjacent`の`kTouchTolerance`(既定8.0)は暫定値。GridSize=90前提で検証済みだが、依頼者が普段使うGridSize(300前後)でも違和感ないか要確認。
- **【設計メモ】唯一の破壊手段(Backspace Undo)はLIFOのため、通常操作では根本を失う崩壊が起きない**: 直前に置いたピースしか消せない。Debug専用`DESTROY_AT`で崩壊ロジック自体は検証済みだが、実プレイで崩壊を見たいなら任意ピースを狙って壊す操作を別途追加する必要あり。要望があれば対応。
- 階段先端のPlain Wallが意図的な配置か依頼者に未確認。
- 歩行時の足のわずかなめり込み(足IKが45度斜面に未対応の可能性、対応要否は依頼者判断待ち)。
- スタート〜ゴールの実ステージ形状(`StageLayout.txt`)が未作成(目印のみ生成、間の地形は未構築)。
- Title/Clear/GameOverは別Sceneクラス化されていない(GameScene内で動作)。

## 次に行う作業

1. 移動中のカメラ追従、見上げしきい値/サイズ、根本判定の隣接許容量を依頼者の実機プレイでのフィードバックを見て調整する。
2. 依頼者が実プレイで根本の崩壊を試したい場合、任意ピースを狙って壊せる操作を追加する。
3. 階段先端のPlain Wallが意図的か依頼者に確認する。
4. 歩行時の足のめり込みを直すか依頼者に確認する。
5. CreateStage Modeでスタート〜ゴールの実ステージ地形を作り`StageLayout.txt`へ保存する。
6. 簡易UI(`DrawGameUI`)のテキスト・演出を詰めるか判断する。
7. BGM/SE: 使える音源なし、未着手(優先度低)。

## Definition of Done

1. ビルドが通る
2. プレイできる
3. スタートからゴールまで行ける(実ステージが必要)
4. 壁建築・編集・キャラコンが遊びとして見える(建築システム本体+カーソル基準配置+根本判定+Fキー案内まで完了、実ステージへの組み込みが残課題)
5. シーン遷移と簡易UIがある(GameScene内の状態管理として実装済み。別Scene化は任意)
6. BGMが鳴る(未着手)
7. 見た目や演出を磨く(時間があれば)
