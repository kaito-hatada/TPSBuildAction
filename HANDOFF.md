# HANDOFF.md

現在の開発状況の記録。恒久ルールは [CLAUDE.md](CLAUDE.md) を参照。
このファイルは現在地のスナップショットであり、記録集ではない。機能完成・チャット切替時に更新し、不要になった古い情報は削除・要約する。

## 現在の目的

就職作品として「最後まで遊べる」TPS建築アクションゲームに仕上げる。提出期限: 2026-08-24。
「Claude向け ステージ設計・実装仕様書【完成版】.pdf」に基づき、Grid単位でのステージ(スタート部屋→
直線通路(編集壁1・2)→曲がり角(編集壁3・4)→ゴール)を実装済み。

## 現在の状態(未コミット)

- **GridSize=90が正式値**(`GameSceneDebugSettings.txt`はコミット済みの90基準値: GridSize 90 /
  WallThickness 1 / PlainThickness 2 / PlayerCollisionHeight 40 / BuildDistance 160 /
  BuildMaxDistance 240 / EditDistance 150 / TPSCameraDistance 128.671 / TPSCameraTargetHeight
  36.879)。`StageLayout.txt`(114行 = 床36+壁42+天井36)・Player初期位置(225,225)・
  Goal位置(585,1035)・ReachRadius(42)・MarkerSize(48)は全てこの基準で作成済み。
  パスセル36マス・壁境界42か所とも、仕様書から機械的に導出した期待値と完全一致(過不足0)を
  確認済み(壁は全て1層=90ユニット、通路と部屋で高さ統一)。
- **ステージ全面に天井を追加済み**(パス36マス全てにY=91の天井ピース)。Start/部屋出口/通路/
  曲がり角/Goalの5地点全てで見上げても背景の青が見えないことを確認済み。
- **地面のZファイティングを解消済み**。装飾用`Ground`(`kGroundInitialPosition`)をY=-2→-5へ
  下げ、Plain Floor(Y=-2〜0)と上面が重ならないようにした。
- **StageClearScene(新規)を追加し、Goal到達時に自動遷移するようにした**。「StageClear！！」
  見出し(画面中央よりやや上)+クリアタイム(`m_stageTimeLimitSeconds - m_stageTimeRemaining`、
  WASD入力開始からの経過秒数)を表示し、その下に「ステージセレクトへ」「タイトルへ」の
  カーソル選択メニュー(W/S移動・Enter/Space決定、TitleScene/StageSelectSceneと同じ操作性)を
  表示する。`GameScene::EnterGameState`でGameOverSceneと同じパターン(1回だけ遷移する印+
  `LoadingScene::RequestSceneChangeWithLoading`)で実装。外部Win32スクリーンショット
  (`System.Drawing.Graphics.CopyFromScreen`、DebugScriptはGameScene専用のためStageClearScene
  自体は検証できないためこの方法を使用)で見た目を確認済み。
- **タイマー**: WASD入力があるまで15.0で停止、入力後はDeltaTimeで減少、Goal到達で停止して
  StageClearSceneへ、0秒でGameOverSceneへ。CreateStageウィンドウの`-`/`+`/`ReStart`/`Save`で
  秒数調整・`GameSceneDebugSettings.txt`の`TimeLimit`キーへの保存・再起動が可能。
- PlainWall/PlainFloorは実テクスチャ描画(`CTexturedBoxMesh`/`TexturedBoxDrawer`)。
- Title→StageSelect→Loading→GameScene→(Clear:StageClearScene / 0秒 or 落下:GameOverScene)
  という一連のScene構成が完成。

## 主な変更ファイル

```text
scene/GameScene.h/.cpp          ステージ構築・タイマー・CreateStageウィンドウのTime Limit UI、
                                 Clear到達時にStageClearSceneへ遷移(m_gameClearSceneRequested)。
                                 Player初期位置/Goal位置/ReachRadius/MarkerSize/kGroundInitial
                                 PositionはGridSize=90+Zファイティング対策済みの値
scene/StageClearScene.h/.cpp    新規: Goal到達時のクリア画面(見出し+クリアタイム+選択メニュー)
scene/GameOverScene.h/.cpp      0秒/落下によるGame Over画面
scene/TitleScene.h/.cpp         タイトル画面
scene/StageSelectScene.h/.cpp   ステージ選択画面
scene/LoadingScene.h/.cpp       Scene間共通のロード画面
game.cpp                        DebugBootScene.txt読み込みをTPS_ENABLE_DEBUG_SCRIPT=1でガード
Component/Building/BuildingPieceComponent.cpp  Plain Wall/FloorをTexturedBoxDrawerで描画
system/CTexturedBoxMesh.h / system/TexturedBoxDrawer.h/.cpp  新規: テクスチャ付きBox描画
assets/texture/Stage_PlainWall.png / Stage_PlainFloor.png    新規: 壁/床テクスチャ
StageLayout.txt                 ステージ形状(GridSize=90基準、床36+壁42+天井36=114行)
GameSceneDebugSettings.txt      コミット済みの90基準値(未変更差分)
DebugScript.txt                 現在の回帰確認スクリプト(scale90_*、TPS_ENABLE_DEBUG_SCRIPT=1が必要。
                                 Goal到達直後にStageClearSceneへ遷移するため、Goal後のSCREENSHOTは
                                 GameScene側では撮れない点に注意)
```

## 実施済みのビルド・テスト・検証

- Debug/Develop/Release全構成でフルビルド成功(エラー0、警告はdirectxtk.lib関連の既存無関係警告のみ)。
- `TPS_ENABLE_DEBUG_SCRIPT=1` + 一時的な`DebugBootScene.txt`(GameScene直行、検証後は毎回削除)で
  `DebugScript.txt`(`scale90_*`)を実行し、Player Information(Position数値)とスクリーンショットの
  両方で以下を確認:
  - Start位置(225,0,225)、GridSize=90等の設定値がImGuiに正しく反映。
  - WASD入力なしでは3秒待ってもTIME=15.0のまま変化しない。
  - 編集壁1〜4(グリッド座標(2,7)(2,9)(2,10)(4,11))を`BEGIN_EDIT`→`SELECT_PATTERN
    right_lower`→`APPLY_EDIT`で開通させ、直後にテレポート先へ位置ズレなく到達(通過可能)。
  - Start/部屋出口/通路/曲がり角/Goalの5地点で見上げても青が見えない(天井の完全カバー確認)。
  - 同一地点でCamera Yawを0/15/30/45度と振っても緑(Ground)の混入が無い(Zファイティング解消)。
- StageClearSceneへの遷移は、外部Win32スクリーンショット(PowerShellの
  `System.Drawing.Graphics.CopyFromScreen`)で「StageClear！！」+クリアタイム+選択メニューが
  正しく表示されることを確認済み(**注意**: このテストで一度`DebugBootScene.txt`をPowerShellの
  `Out-File -Encoding utf8`で作成した際にBOM付きになり、Scene名の文字列比較が一致せず
  `assert(false)`→`abort()`でクラッシュしたことがあった。原因はテスト手順のミスであり
  ゲーム本体のバグではない。`DebugBootScene.txt`は必ずWriteツール(BOM無し)で作成すること)。

## 未解決の問題

1. 実際のプレイ感覚・クリアタイムの見え方・StageClearSceneのメニュー操作感(W/S/Enter)は
   依頼者の実機確認が必要(DirectInput依存のためAI側からキー入力操作を再現できない)。
2. +α(編集壁④の指定編集+○ガイドUI)は未実装(基本ステージ優先のため後回し)。
3. 魔王魂の実音源が未導入(継続課題)。

## 次に行う作業

1. 依頼者に実機で今回の変更(天井・地面Zファイティング・StageClearScene)を確認してもらう。
   特にStageClearSceneのW/S選択とEnter/Space決定でStageSelect/Titleへ正しく飛べるかは
   AI側で検証できていないため優先的に見てもらう。
2. 依頼者に実機で一連の流れ(Title→StageSelect→Loading→GameScene→Goal→StageClearScene)を
   再確認してもらう。
3. 依頼者確認でOKが出たら、変更をコミットする(現状すべて未コミット)。

## Definition of Done

1. ビルドが通る(Debug/Develop/Release全て確認済み)
2. プレイできる(スタートからゴールまで到達可能、DebugScript経由で確認済み)
3. GridSize=90を前提とした、依頼者の意図通りのスケールでステージが組まれている(達成)
4. 壁建築・編集・キャラコンが遊びとして見える(4枚の編集壁機能を90基準で確認済み)
5. シーン遷移と簡易UIがある(Title/StageSelect/Loading/GameScene/StageClearScene/GameOverScene
   実装済み)
6. タイマーがPlayer操作開始まで待機し、CreateStageウィンドウで秒数調整・保存・ReStartできる(達成)
7. BGMが鳴る(プレースホルダーのみ、実音源への差し替えは継続課題)
