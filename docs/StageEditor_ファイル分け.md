# StageEditor ファイル分け と scene フォルダの整理

作成日: 2026-09-24

`scene/StageEditorController.cpp` が **6898 行**あり、GameScene と同じく役割ごとに分けた。
あわせて、依頼者の相談に沿って **scene フォルダの構成・ファイル名の統一**も行った。

---

## 1. やったこと（5件）

| # | 内容 |
|---|---|
| ① | `system/Scene/scenemanager.{h,cpp}` → **`SceneManager.{h,cpp}`**（`SceneBase.h` / `SceneClassFactory.h` と綴りを揃える） |
| ② | `StageClearScene` → **`GameClearScene`**（`GameOverScene` と対称に） |
| ③ | `StageEditerScene` → **`StageEditorScene`**（`StageEditorController` と綴りを揃える） |
| ④ | `StageEditorController.cpp` 6898行 → **6ファイルへ分割**（純粋な移動） |
| ⑤ | `scene/` を **GameScene / StageEditor / Sandbox** の3フォルダに整理（VS のフィルタも同じ形） |

**Scene 名の文字列＝クラス名**（`REGISTER_CLASS(GameScene)` が `"GameScene"` として登録される）ため、②③では
`SceneManager::RequestSceneChange("StageClearScene")` のような**遷移先の文字列も一緒に変えている**。

---

## 2. scene フォルダの構成

```
scene/
  TitleScene.{h,cpp}          ← 遷移する Scene は直下に並べる
  LoadingScene.{h,cpp}           Title → Loading → StageSelect
  StageSelectScene.{h,cpp}            → GameScene → GameClear / GameOver
  GameClearScene.{h,cpp}
  GameOverScene.{h,cpp}
  StageSelection.h            ← 選んだステージを Scene 間で渡す

  GameScene/                  ← 分割したものは1つ深く
    GameScene.{h,cpp}  GameSceneInternal.h
    GameSceneBuild.cpp  GameScenePlay.cpp  GameSceneEdit.cpp
    GameSceneStageLayout.cpp  GameSceneStageObjects.cpp
    GameSceneDraw.cpp  GameSceneDebugScript.cpp
    GameSceneDebugUI.cpp  GameSceneRemoteControl.cpp

  StageEditor/
    StageEditorScene.{h,cpp}        ← 旧エディタ（ウィンドウ割りだけ）
    StageEditorController.{h,cpp}   ← 現行エディタの入口
    StageEditorInternal.h
    StageEditorPlacement.cpp  StageEditorGizmo.cpp
    StageEditorApply.cpp      StageEditorPanels.cpp
    StageEditorObjects.cpp    StageEditorScript.cpp

  Sandbox/                    ← 本編の流れには出てこない実験用
    CarScene.{h,cpp}  DevelopmentScene.{h,cpp}
```

Visual Studio のフィルタも `ソース ファイル\scene\GameScene` のように**フォルダと同じ形**にした。

---

## 3. StageEditorController の分割

| ファイル | 行数 | 中身 | 注目する関数 |
|---|--:|---|---|
| `StageEditorController.cpp` | 703 | **入口**。毎フレームの更新・描画、世界を独自RTへ描く、カメラ合わせ | `Update()` / `Draw()` / `RenderWorldInto()` / `FrameCameraToStage()` |
| `StageEditorPlacement.cpp` | 1270 | 置く・動かす・回す・消す・複製、スナップ、グループ（まとまり）、マーカー | `ApplyPlacement()` / `ResolveFloorStack()` / `GroupMarkedPieces()` / `PaletteAddMarker()` |
| `StageEditorGizmo.cpp` | 851 | SceneView のギズモ操作と、マウスが指すピースの拾い上げ（レイ判定） | `DrawAndHandleGizmo()` / `PickPieceAlongRay()` / `RayIntersectsAabb()` |
| `StageEditorApply.cpp` | 1004 | 差分検出と Apply、Undo/Redo、Play/Stop、ステージチェック | `BuildApplyRows()` / `ConfirmApply()` / `PushUndo()` / `ExecuteStageCheck()` |
| `StageEditorPanels.cpp` | 1645 | エディタの画面（ツールバー・SceneView・GameView・階層・Inspector・パレット・コンソール） | `ComputeLayout()` / `DrawToolbar()` / `DrawHierarchyPanel()` / `DrawInspectorPanel()` |
| `StageEditorScript.cpp` | 1304 | エディタの自動検証スクリプト（`EditorScript.txt`）の実行 | `ExecuteScriptCommand()` / `ScriptCaptureBaseline()` |
| `StageEditorObjects.cpp` | 1713 | （既存のまま）ギミックの Inspector | 各 `Draw...Inspector()` |

> 承認いただいた「6ファイル案」では配置系を1つにまとめる予定だったが、それだと **2100行**になってしまうため、
> **ギズモ操作・ピック（851行）を `StageEditorGizmo.cpp` として分けた**。結果、最大でも 1713行に収まっている。

### `StageEditorInternal.h`（新規）

分ける前に無名 namespace にあった定数・補助関数（`U8()`・パネルの寸法・`PointInQuad()` など）を
`namespace StageEditorInternal` へ集約した。各ファイルの先頭はこの2行で始まる。

```cpp
#include "scene/StageEditor/StageEditorInternal.h"

using namespace StageEditorInternal;
```

---

## 4. 確認したこと

| 確認 | 結果 |
|---|---|
| Debug / Develop / Release x64 ビルド | 3構成とも成功 |
| 回帰テスト6本（Develop） | 全件通過 |
| **中身が落ちていないか** | 分割前の `StageEditorController.cpp` と分割後の全ファイルの**非空行を突き合わせ**、差分が `namespace` の行と `inline` を付けた8行だけであることを確認 |
| 移動漏れ | `scene/` 直下に残るのは「遷移する Scene」と `StageSelection.h` だけであることを確認 |

---

## 5. 触る時の注意

- `scene/GameScene/*.cpp` から `GameScene.h` を読む時は、**同じフォルダなので `#include "GameScene.h"` のまま**でよい。
  フォルダの外から読む時だけ `#include "scene/GameScene/GameScene.h"` と書く。
- `scene/Sandbox/` のファイルは元々 `#include "../system/..."` という相対指定だったが、
  1つ深くなったため**プロジェクト基準の `#include "system/..."` に統一**した。
- 新しい Scene を足す時は、**遷移する Scene なら `scene/` 直下**、その Scene の分割ファイルなら**専用フォルダ**へ。
  `.vcxproj` と `.vcxproj.filters` の両方に登録し、フィルタ名はフォルダと同じにする。
