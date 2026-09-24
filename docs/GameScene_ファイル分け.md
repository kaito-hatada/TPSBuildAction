# GameScene ファイル分け

作成日: 2026-09-23 / スケジュールメモ「9/20〜10/10 第1回審査会」の②

`scene/GameScene.cpp` が **8621 行**あり、どこに何があるか探しづらい・審査会でソースを見せた時に説明しづらい状態だった。
これを**役割ごとに 8 つの .cpp へ分けた**。クラスの構造（`GameScene.h`）と処理の中身は**一切変えていない**（純粋な移動）。

---

## 1. 方針

1. **1ファイル = 1つの役割**。ファイル名を見れば何が入っているか分かるようにする。
2. **純粋な移動にする**。関数の中身・順番・クラス定義を変えない。だから「分けたせいで壊れる」ことが起きない。
3. **共通のものは1か所に集める**。`GameScene.cpp` の無名 namespace にあった定数・補助関数は `scene/GameSceneInternal.h` へ移し、分けた各ファイルがそれを読む。
4. **`#if` の境目で切る**。`#if GAME_ENABLE_DEBUG_UI` などの範囲をまたいで切らない（Release から外れる範囲を壊さないため）。

---

## 2. Before / After

```
【Before】                          【After】
scene/                              scene/
  GameScene.h        1096行           GameScene.h            1096行  ← 変更なし
  GameScene.cpp      8621行           GameSceneInternal.h     361行  ← 共通の定数・補助関数(新規)
  GameSceneStageObjects.cpp 1484行    GameScene.cpp          1075行  ← 生成と毎フレームの入口だけ
  GameSceneRemoteControl.cpp 600行    GameSceneBuild.cpp     1393行  ← 建築
                                      GameScenePlay.cpp       989行  ← プレイヤー・進行
                                      GameSceneEdit.cpp       498行  ← 編集(3x3)
                                      GameSceneStageLayout.cpp 202行 ← ステージの保存/読込
                                      GameSceneDebugScript.cpp 1940行← 台本(Debug/Develop限定)
                                      GameSceneDraw.cpp      1390行  ← 描画・ゲームUI
                                      GameSceneDebugUI.cpp    840行  ← ImGuiのデバッグ窓
                                      GameSceneStageObjects.cpp 1484行 ← 既存のまま
                                      GameSceneRemoteControl.cpp 600行 ← 既存のまま
```

**一番大きいファイルが 8621 行 → 1940 行**になった。

---

## 3. 各ファイルの中身

| ファイル | 行数 | 関数 | 中身 | 代表的な関数 |
|---|---:|---:|---|---|
| `GameScene.cpp` | 1075 | 19 | Scene の入口。初期化・毎フレームの更新・後片付け、デバッグ設定の読み書き、GameObject の生成 | `OnInit` `OnUpdate` `OnDispose` `LoadDebugSettings` `CreatePlayerObject` |
| `GameSceneBuild.cpp` | 1393 | 37 | 建築（壁・床・階段）の入力・プレビュー・**置けるかの判定**、グリッドと座標の変換 | `UpdateBuildingSystem` `TryCreateCursorWallPlacement` `IsWallPlacementAllowed` `WorldPositionToGridCoord` |
| `GameScenePlay.cpp` | 989 | 39 | プレイヤーとカメラ、ゲームの進行（クリア／ゲームオーバー・死亡と復活・ガイド矢印・カメラ演出・ポーズ操作） | `UpdateGameStateSystem` `KillPlayer` `RespawnPlayer` `UpdateTutorialGuide` `UpdatePauseUiInput` |
| `GameSceneEdit.cpp` | 498 | 15 | 壁の編集（3x3 のマス選択・適用・やり直し）と、カーソルが指しているピースの探索 | `TryBeginWallEdit` `TryGetEditCellFromAim` `ApplySelectedEditPattern` |
| `GameSceneStageLayout.cpp` | 202 | 7 | ステージ配置（`StageLayout.txt`）の保存と読み込み、ステージ用ピースの生成 | `SaveStageLayout` `LoadStageLayout` `CreateStagePiece` |
| `GameSceneDebugScript.cpp` | 1940 | 41 | AI 自走検証の台本（`DebugScript.txt`）の読み込み・実行・ASSERT・撮影。**ファイル全体が `#if GAME_ENABLE_DEBUG_UI`** | `ExecuteDebugScriptLine` `ExecuteDebugScriptWalk` `ExecuteDebugScriptAssert*` |
| `GameSceneDraw.cpp` | 1390 | 28 | 描画の入口と、ゲーム内 UI（HUD・ハート・タイマー・ポーズ／設定画面・建築バー・ゴール矢印） | `OnDraw` `RenderShadowPass` `DrawGameUI` `DrawBuildBar` `DrawPauseMenuUI` |
| `GameSceneDebugUI.cpp` | 840 | 7 | ImGui のデバッグウィンドウ。**Debug/Develop 限定** | `DrawDebugWindow` `DrawPlayerParametersEditor` `DrawBuildingDebugWindow` |
| `GameSceneStageObjects.cpp` | 1484 | 23 | （既存）迫る壁・とげ・建築禁止・中継地点・カメラ演出・テキストUI | `UpdateCrushers` `LoadStageObjects` |
| `GameSceneRemoteControl.cpp` | 600 | 9 | （既存）遠隔検証サーバのコマンド | `HandleRemoteCommand` |

---

## 4. `GameSceneInternal.h`（新規）

分ける前は `GameScene.cpp` の**無名 namespace**に、そのファイルからしか見えない定数と補助関数が 280 行ほど入っていた。
分けた各ファイルがそれらを使うので、`namespace GameSceneInternal` として1か所にまとめ、各ファイルの先頭で読むようにした。

```cpp
#include "scene/GameSceneInternal.h"

using namespace GameSceneInternal;
```

入っているもの:

- 共通のインクルード（`GameScene.h` ほか、分けた各ファイルが使うヘッダ一式）
- ステージの定数（`kTutorialSpawnPosition` `kPrototypeGuideWaypoints` など）
- 色・厚み・グリッドの上下限（`kWallPlacedColor` `kMinimumGridSize` など）
- 死因の表示文言（`kDeathCauseInfos`）とステージごとの設定（`GetStageProfile`）
- 小さな補助関数（`DegreesToRadians` `DirectionFromYawQuarterTurns` など。**すべて `inline`**）

**注意**: このヘッダは `scene/GameScene*.cpp` からだけ読む。他の場所からは使わない（`GameScene` の実装の内側という位置づけのため）。

---

## 5. 分けた後の依存関係

```
            GameScene.h  … クラスの定義(変更なし)
                 ↑
        GameSceneInternal.h  … 共通のインクルードと定数・補助関数
                 ↑
   ┌────────┬────────┬──────┬──────┬──────┬──────┬──────┬──────┐
GameScene  Build    Play   Edit  Layout Script  Draw  DebugUI …
 (入口)    (建築)  (進行)  (編集) (保存) (台本)  (描画) (ImGui)
```

- 横同士（Build ↔ Play など）は**直接呼び合わない**。呼ぶときは `GameScene` のメンバ関数として呼ぶ（今まで通り）。
- つまり「どのファイルからでも `GameScene` の private 関数を呼べる」状態は変わっていない。分けたのは**置き場所だけ**。

---

## 6. 確認したこと

| 確認 | 結果 |
|---|---|
| Debug / Develop / Release x64 ビルド | 3構成とも成功 |
| 回帰テスト6本（Develop） | 全件通過（§7 の表） |
| **中身が落ちていないか** | 分ける前の `GameScene.cpp` と、分けた後の全ファイルの**非空行を突き合わせ**、差分が構造の行（`namespace` / `#pragma region` / `#endif`）と `inline` を付けた11行だけであることを確認 |

---

## 7. これからファイルを足す・動かすときのルール

- 新しい処理は**役割が合うファイル**へ足す。合うものが無ければ新しい `GameScene<役割>.cpp` を作り、`.vcxproj` と `.vcxproj.filters` の両方へ登録する（`CLAUDE.md` §1）。
- 新規ファイルは **UTF-8 BOM 付き**で作り、先頭に「何のファイルか」の日本語コメントとこの文書へのリンクを書く。
- ファイルをまたいで関数を動かす時は、**`#if` の範囲をまたがない**こと。またぐ場合は移動先でも同じ `#if` で囲む。
- 分けた後も、定数を足すなら `GameSceneInternal.h`。特定のファイルでしか使わないものは、そのファイルの中の無名 namespace に置いてよい。

---

## 8. 追記（2026-09-24）: フォルダ整理でパスが変わった

`scene/` を整理したため、この文書に出てくるファイルは **`scene/GameScene/` の下**へ移動している。

```
scene/GameScene/GameScene.cpp        （旧 scene/GameScene.cpp）
scene/GameScene/GameSceneInternal.h  （旧 scene/GameSceneInternal.h）
…以下 GameScene*.cpp はすべて同じフォルダ
```

- 同じフォルダの中なので、`GameScene*.cpp` から `GameScene.h` を読むのは **`#include "GameScene.h"` のまま**。
- フォルダの外から読む時だけ `#include "scene/GameScene/GameScene.h"` と書く。
- 詳しい構成は [StageEditor_ファイル分け.md](StageEditor_ファイル分け.md) を参照。
