# CLAUDE.md

このファイルは、TPSBuildAction プロジェクトにおける**長期間変わらない恒久ルール**を記載する。
現在進行中のバグや一時的な作業状況は記載しない → [HANDOFF.md](HANDOFF.md) を参照。

新しいチャットを開始する場合は、まずこの `CLAUDE.md` と `HANDOFF.md` を確認し、その内容を前提として依頼を進めること。

## 1. プロジェクト基本情報

- プロジェクト名: `TPSBuildAction`
- 目的: 就職作品用の TPS 建築アクションゲーム（Fortnite の建築・編集操作感を参考）
- 実プロジェクトパス: `C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction`
- 開発言語 / API: C++ / DirectX11
- IDE / ビルド: Visual Studio 2022 / MSBuild

### ビルド方法

```powershell
& 'C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\MSBuild.exe' `
  'C:\Users\kaito\Desktop\work\HAL\就職関連フォルダ\就職作品\TPSBuildAction\TPSBuildAction.vcxproj' `
  /p:Configuration=Debug /p:Platform=x64 /t:Build /m
```

構成は `Debug` / `Develop` / `Release` の3種類。新規 `.cpp`/`.h` を追加した場合は `TPSBuildAction.vcxproj` と `TPSBuildAction.vcxproj.filters` への登録を必ず確認する。

## 2. コード構成・書き方

`Scene / GameObject / Component` 構成。既存構成に合わせること。

- `Scene` が `GameObject` を作成する。`GameObject` は必ず `TransformComponent` を持つ。
- `GameObject` が `Component` を所有する。処理単位ごとに Component を分ける。
- Player 系: `Component/Player` / `GameObject/Player`（`PlayerFactory` がComponent構成をまとめる）
- 建築系: `Component/Building` / `GameObject/Building`
- Scene 固有ロジック: `scene/GameScene.*`
- 汎用描画・カメラ・入力: `system`
- DebugUI は `#if GAME_ENABLE_DEBUG_UI` 等、既存の Debug マクロで囲う
- 値は `std::clamp` / `std::max` 等で不正値にならないよう丸める
- 処理意図が分かる短い日本語コメントを必要な箇所に置く。過剰には増やさない
- 新規 C++ ファイルに日本語コメントを入れる場合は UTF-8 BOM 付きにする（MSVC 警告回避）

### 文字コード注意（CP932系ファイル）

以下は CP932 寄りの文字コードのため、雑に UTF-8 前提で編集すると文字化け・差分崩れが起きる可能性がある。触る場合は現在のエンコーディングを確認してから編集する。

- `system/AssimpPerse.cpp`
- `system/CMeshRenderer.h`
- `system/LineDrawer.cpp`

## 3. 建築システムの恒久的な設計制約

過去の指示・調整で確定した仕様。理由なく変更しない。

- **グリッド=1ピース**: 1グリッドセル = 1壁ピース = 3x3編集セル。このマッピングを変えない。
- **Grid Size / Wall Size の値**: `BuildGridSpacing` / `WallSize` 等のチューニング済み数値は、明示的な依頼なしに上書きしない。
- **壁はグリッド線上に配置**（セル中心ではない）。yaw 0/2 は壁面のZがグリッド線上、yaw 1/3 は壁面のXがグリッド線上。`GameScene::WorldPositionToGridCoord` / `GridCoordToWallWorldPosition` を参照。
- **Fixed Geometry パターン**: ステージ固有の壁は `isFixedGeometry` フラグでライブ建築グリッド設定から独立させる。
- **Grid Size と Player Collision Height の比率**: 編集で開けた通路を通過可能にするには Grid Size ≒ 2.5 × Player Collision Height（例: 300:120）を維持する。
- **Plain Wall**: 編集不可のグレーなステージ壁は `isEditable` フラグで判定。「建築」window の `Plain Wall Mode` で切り替え。
- **Floor / Stairs + ステージ保存**: Plain Floor/Stairs ピースは上に乗れる。`StageLayout.txt` で手動配置ステージ形状を保存/読込する。旧来の自動バリア生成は撤去済み。
- 編集後の当たり判定ルール: 編集で穴にしたマスは OFF、選択していないマスは ON。1マスでも違えば原因調査して修正する。
- **編集の形は全パターン（壁 511・床 15）を扱い、使える/使えないは `EditPatterns.txt` の決まりで決める**（2026-10-21 依頼者確定。docs/編集の見直し_仕様書.md）。決まりは `DEFAULT` / `ALLOW` / `DENY`（`shape=` か `rule=`）、編集リストは `LIST`。**依頼者が調整するファイル**。初期値は「全部開ける形だけ使えない」。編集のやり方は「マスを選ぶ / リストから選ぶ」（設定の GAME タブと Tab で切り替え、`GameSettings.txt` の `EditMode`）。リストの形はプレイヤーから見た形（裏から編集する時は左右反転）。**支え（根本判定）は編集で変わらない**（壁・床は形の全体で支える）。**残る塊のどれかが何にも接していない（宙に浮く）編集はできない**（浮く塊のマスを赤く点滅・「宙に浮く形にはできない」・音。2026-10-21 依頼者確定。docs/宙に浮く編集とホイール切り替え_仕様書.md）。**建築中はマウスホイールでも 壁 → 床 → 階段 を切り替える**（手前へ回すと次。素手・編集中は何もしない）。
- **通常プレイの建築は「カーソルの所・1マス以内」**（2026-09-16 依頼者確定）:
  - 壁の照準（Ray）はキャラから1マス（= Grid Size）で打ち切る。1マスより先の壁は掴まない＝遠くに赤プレビューを出さない。
  - 壁を置ける線は「今いるマスの前の辺」1本だけ。横は左右1マスまで（L字に置けるようにするため残す）。
  - 壁の段は「その辺の面と照準が交わる高さ」で決める。**接地中は足元の段まで。1段上（壁の上に積む）はジャンプ中だけ**。ジャンプ中はカーソルの左右で積む列を選べる。
  - **壁越しに壁は置けない**。候補の辺との間に壁があれば、キャラがいるマスの前の辺に戻す。
  - **壁は真下の支えが必要**。横に並んでいるだけ・角だけ接している支えでは置けない（宙に浮いた壁を防ぐ）。
  - 階段は壁越しに置けない。壁で遮られた時はキャラが立っているマスに出す。
  - 階段の上に床がある時は、階段で登っても床の下で止まる（床をすり抜けない・床の下をくぐって階段の下へ抜けない）。
  - **階段は「踏み面が体に掛かる所」へ進めない**（2026-09-17 依頼者確定）。踏み面が頭より上なら**階段の下に潜り込める**。踏み面が「直近で接地していた面 + 30」以下なら今までどおり歩いて乗れる。その間（体に掛かる高さ）は進入できない。**支持面にも同じ基準**を掛けるので、地面からジャンプしただけでは階段の上に乗れない。
  - **床の板に頭を当てる判定だけ「頭の円（半径10・足元から55＝見た目の身長）」を使う**（2026-09-17 依頼者確定）。体の当たり判定（半径18・高さ40）は変えない。止め方は「進もうとした分のうち板に入る向きの成分だけ打ち消す」（押し出すとキャラとカメラが震えるので押し出さない）。
  - **体の当たり判定は高さ3段（脚・胴・頭）**（2026-10-03 依頼者確定・案B）。`PlayerBodyShape`（`BuildingManager.h`）。壁はそのセルの高さに掛かる段（脚・胴）の半径で押し返す。**頭の段は床の板・天井・階段の裏だけ**に使い、壁には使わない（編集で開けた扉の上の枠に頭が引っかからないように）。設定キーは `PlayerLegRadius` / `PlayerLegHeight` / `PlayerCollisionRadius`(胴) / `PlayerCollisionHeight`(胴の上端) / `PlayerHeadRadius` / `PlayerHeadTopHeight`。脚の半径が無い設定ファイルは胴と同じ太さ（今までと同じ動き）。高さを分けない判定（迫る壁・床や階段を探す範囲）は太い方の段の半径（`GetPlayerBodyRadius()`）。
  - **例外（ややこしいので消さない）: 階段は壁配置の遮蔽物にしない。** 階段のマス越しにも壁を置ける（隣のマスの階段越しも含む）。ただし置けるのは上記の1マス以内の辺だけで、範囲は広げない。


### 3.1 ステージの種類とデータ（2026-09-18 依頼者確定）

- `StageId` は **Tutorial（新チュートリアル）/ Prototype（最初に作ったチュートリアル）/ FreeBuild / Stage1（応用ステージ。表示名「ステージ1」。2026-09-30 追加）**。ステージごとの差は `GameScene::GetStageProfile()`（レイアウトのファイル名・objects を使うか・EDITABLE を保存するか）にまとめる。Prototype 専用の処理（`kPrototype*`・`CreatePrototype*`）は Prototype の時だけ動かす。
- **チュートリアルは移動・建築・編集の3ステージ（`Tutorial1` / `Tutorial2` / `Tutorial3`。2026-10-20 依頼者確定）**。データは `Tutorial1Layout.txt` / `.objects.txt` など（依頼者が調整するファイル。勝手に上書きしない）。**クリアしたら 1 → 2 → 3 → ステージ1 と続けて進む**（クリア画面の「次のステージへ」。行き先は `TryGetNextStageId()`）。**初めて遊ぶ時は 1 からだけ選べ、3 をクリアしたら `PlayerProgress.txt` に記録して 2・3 も選べる**（記録を消すのは DebugUI のボタン）。通しの `Tutorial` はステージセレクトに出さず、自動テストとエディタ用に残す。**エディタの Play でも 1 → 2 → 3 → ステージ1 と続けて進める**（2026-10-21 依頼者指定。クリアした時 Enter/Space で次のステージをエディタで開き直してすぐ Play、R でやり直し。エディタを開いた時の最初のステージはチュートリアル1）。仕様は `docs/チュートリアル3分割_仕様書.md`。
- Tutorial のデータは `TutorialStageLayout.txt` と **`TutorialStageLayout.objects.txt`**（`<レイアウト名>.objects.txt`。SPAWN / GOAL / FALL_DEATH_Y / CRUSHER / SPIKES / NOBUILD / GUIDE / CAMCUE / TEXTUI を key=value で1行ずつ）。どちらも**依頼者が調整するファイル**なので、テストで Apply しない・勝手に上書きしない。
- Stage1 のデータは `Stage1Layout.txt` と `Stage1Layout.objects.txt`（新チュートリアルと同じ形式・同じ仕組み。コードの違いは `GetStageProfile()` の1行だけ）。**新しいギミックは足さない**（迫る壁・とげ床・建築禁止エリア・落下だけ）。依頼者がエディタで調整し始めたら、Tutorial と同じく勝手に上書きしない。
- **Stage1 の構成（2026-10-02 依頼者確定）**: 1つの区間でチュートリアルの操作を2つ「噛み合わせる」（片方がもう片方の条件を作る）。区間1 止めて渡る（壁建築×床建築）／区間2 高い扉（階段×壁編集。上の段だけ木の壁）／区間3 抜いて逃げる（迫る壁×床編集。橋の端の床を抜いて下の段へ）／仕上げ ダッシュで迫る壁を抜けてゴール。
- StageLayout の行末の **`EDITABLE`** は「プレイヤーが編集できるステージのピース」（木目）。`RESPAWNZONE` と順不同。
- 行末の **`GLASS`** は「半透明（ガラス）の見た目のステージの壁」（2026-10-04 依頼者確定。ステージ1 ではスタートからゴールが見える所の6枚だけ。ほかの外周は灰色の壁）。**変わるのは見た目だけ**（当たり判定・迫る壁が止まる・建築の判定は普通の壁と同じ）。影を落とさず、カメラは通り抜ける。ほかの物を全部描いた後に、奥行きを書かずにまとめて描く（`BuildingPieceComponent::DrawDeferredGlass`）。エディタの Inspector の「半透明（ガラス）」で切り替え。
- **初見殺しにしない（2026-10-04 依頼者確定）**: 迫る壁は**キャラが来る前から動かす**（`mode=Cycle`）。キャラが近づいた瞬間に動き出す `mode=Trap` は初見の人がほぼ反応できないので、ステージ1 では使わない。プレイヤーが**危険の外で動きを見てから**入れる配置・時間にする。ステージ設計全般でも、見えない所から急に来る危険は避ける。
- 迫る壁は**板1枚につき、向かい合う（板と平行な）プレイヤーの壁1枚でだけ止まる**（2026-10-21 依頼者確定。docs/迫る壁_止め方_仕様書.md）。もう一方の板の受けになっている壁に当たると壊れる（2枚の迫る壁は別々の所に2枚要る）。沿った（板と垂直な）壁・プレイヤーの床/階段は当たると壊れる。**ステージのピースは壊れず、向きに関係なく止める**。何も無ければ、2枚はもう一方の板まで、1枚（`plates=1 side=A|B`）はレーンの反対の端まで進む。挟まれたら `DeathCause::Crush`（ハート−1・直前の復活地点へ）。建築禁止は「置けるか」の判定に条件を足すだけで、既存の建築ルールは変えない。
- **ステージ開始のゴールのアピール**は演出カメラ（`CAMCUE style=flyover`。TPSカメラとは別の `CueCamera` に切り替える）と目印（`MARKER`。矢印・光の柱）で行う（2026-10-21 依頼者確定。docs/ゴールのアピール演出_仕様書.md）。Space / 左クリックで飛ばせる。`TEXTUI cue=<演出名>` で演出の③の間だけ文を出せる。
- エディタの Inspector の数値は**スライダー＋直接入力の2段**、日本語ツールチップ付き。
- **ステージの範囲（2026-09-29 依頼者確定）**: objects を使うステージのプレイ中は、範囲＝ステージの床・階段のマス＋とげ床（`StageBounds`、自動）。**キャラは範囲の外へ出られない**（外へ向かう成分だけ打ち消す見えない壁。押し出さない）、**範囲の外には建築できない**。ぶつかった時・置けない時は赤い格子の板／警告文／SE で知らせる。ステージ作成モードでは使わない。

## 4.0 作業フォルダの分け方（2026-09-20 依頼者確定）

依頼者と Claude が同時に作業できるよう、フォルダを分けている。

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**（VS でビルド・プレイ・ステージ調整）。Claude は**ここでビルド・テスト・ファイル編集をしない**（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- 作業の始めに、`TPSBuildAction_claude` で `git merge hatada` をして依頼者側の最新コミットを取り込む（依頼者がコミットした変更がある時）。依頼者が調整中の未コミットのファイル（`TutorialStageLayout*.txt` 等）は、必要なら依頼者のフォルダから**読むだけ**。
- **作業の始めに、依頼者のフォルダから設定ファイル4つ（`GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt`）を `TPSBuildAction_claude` へ写す**。テストは依頼者の今の設定（歩く速さ・カメラ等）を前提にしているため、コミット版の設定だとテストが落ちる。写したファイルは `claude-work` にもコミットしない。
- 作業が終わったら `claude-work` にコミットし、**依頼者に確認してから**依頼者のフォルダで `git merge --ff-only claude-work` を行う（依頼者のビルド中は行わない）。push も依頼者に確認してから。
- 取り込みで依頼者の未コミットのファイルとぶつかる時は止めて依頼者に相談する（上書きしない）。
- テストは `tools/run_test.ps1`（1本）/ `tools/run_all_tests.ps1`（既存6本＋ステージ1の3本＋3つに分けたチュートリアルの4本＋迫る壁の止め方・編集の見直し・エディタで続けて進む流れ・ホイールの切り替えの4本をまとめて）。`TPSBuildAction_claude` のフォルダで動くので、依頼者の exe・`imgui.ini`・ステージのファイルには触れない。テストで書き換わった `imgui.ini` / `debug_output/camera_probe_log.txt` などは、`TPSBuildAction_claude` の中で `git checkout --` で戻してよい（依頼者のフォルダでは禁止のまま）。
- 「exe が使用中でも別の OutDir にビルドしない」ルールは同じフォルダの中の話。フォルダ自体が別なので、`TPSBuildAction_claude` の通常の出力先（`x64\<構成>`）へビルドしてよい。

## 4. AI自走操作環境（DebugScript）

`DirectInput` を使用しているため、AI による OS レベルのキー入力再現には依存しない。代わりに `DebugScript.txt`（プロジェクトルート）による Debug/Develop 限定の自動操作経路を使う。

- 起動時に `DebugScript.txt` が存在し、かつ環境変数 `TPS_ENABLE_DEBUG_SCRIPT=1` が設定されている場合のみ読み込み、キー/マウス入力なしでコマンドを実行する（詳細は次項）。
- 実装: `scene/GameScene.h` / `scene/GameScene.cpp` の `LoadDebugScriptIfPresent` / `UpdateDebugScript` / `ExecuteDebugScriptLine` 系関数。
- 対応コマンド例: `TELEPORT` `FACE_YAW` `WAIT` `SET_BUILD_MODE` `PLACE` `BEGIN_EDIT` `SELECT_PATTERN` `APPLY_EDIT` `SCREENSHOT` `WALK`（指定の向きへ指定秒数だけ歩く。移動が絡む当たり判定は静止した位置の判定だけでなく、これで実際に歩かせて確かめる）
- 見た目確認が必要な場合は、このスクリプト経由で自動操作しスクリーンショットを取得するフローを優先する（依頼者の手動操作を減らす）。
- 既存のゲームロジック（Player操作・建築配置・座標変換・当たり判定等）を、AI検証用に別実装しない。既存 private 関数等を安全に呼び出す薄い経路を追加する形で実現する。
- DebugScript / AI検証機能・ImGui・Screenshot検証等は、原則 Debug/Develop ビルド限定とし、Release バイナリから除外される構成を維持する。
- 条件を待つコマンド（`WAIT_CRUSHER` / `WAIT_GAME_STATE` / `WAIT_POS`）は、満たすまで**その行で止まり次のフレームでもう一度確かめる**（`m_debugScriptYield`）。時間で進める `WAIT`/`WALK 秒` より FPS に左右されないので、通しのテストはこちらを使う。
- 「期待値を逆にすると FAIL する」確認は **`EXPECT_FAIL <コマンド>`** の行としてスクリプトに残す。
- 新チュートリアル／プロトタイプを実レイアウトでテストする時は `DebugStage.txt`（`Tutorial` / `Prototype`）＋ `TPS_SCRIPT_USE_STAGE_LAYOUT=1`。スクリプトは `TutorialScript.txt` / `TutorialPlaythroughScript.txt` / `TutorialEditorScript.txt` / `PrototypeScript.txt`。
- 新チュートリアルの回帰テストは、依頼者が調整中の `TutorialStageLayout*.txt` ではなく **固定した写し `tests/TutorialStageLayout*.txt`** を `TPS_SCRIPT_LAYOUT_FILE=tests/TutorialStageLayout.txt` で読んで行う（依頼者の調整でテストが壊れないように）。
- 3つに分けたチュートリアルも同じ（`DebugStage.txt` に `Tutorial1` など、固定した写しは `tests/Tutorial1Layout*.txt` など。台本は `Tutorial1PlaythroughScript.txt` など）。続けて進む流れは `TutorialChain_%STAGE%.txt` を `run_test.ps1 -AutoNextStage` で流す（クリア画面で「次のステージへ」を自動で決定し、`%STAGE%` を次のステージ名に置き換えて台本・レイアウトの写しを読む）。エディタで続けて進む流れは `EditorChain_%STAGE%.txt`（`-Mode editor`。台本の `RESULT_CONFIRM` がクリア後の Enter/Space と同じ）。
- ステージ1 も同じ（`DebugStage.txt` に `Stage1`、固定した写しは `tests/Stage1Layout*.txt`）。スクリプトは `Stage1PlaythroughScript.txt`（通し）/ `Stage1EditorScript.txt`（エディタで開く・編集・保存・Play）/ `Stage1ReloadScript.txt`（保存したファイルをゲームとして読み直す）。**ステージの配置を変えたら、`tests/` の写しと通しのスクリプトも一緒に直す**。
- `DebugStage.txt` はエディタの自走検証（`TPS_ENABLE_EDITOR_SCRIPT=1`）でも効く。エディタで保存まで試す時は `run_test.ps1 -WorkOnCopy`（レイアウトを `debug_output/<名前>.work.txt` へ写してから開くので、元のファイルは書き換わらない）。
- `TPS_ENABLE_DEBUG_SCRIPT` / `TPS_ENABLE_EDITOR_SCRIPT`=1 で起動した時は **依頼者のマウス・フォーカスを奪わない**（`CDirectInput::IsAutomationLaunch`。前面に出さない・カーソルを隠さない/閉じ込めない/動かさない・本物の入力を読まない）。新しくカーソルやウィンドウを操作する処理を足す時もこの判定を通す。

### 4.0.1 環境変数ゲート（依頼者の手動プレイに自動操作を混入させないための必須ルール）

**背景**: `DebugScript.txt` はファイルが存在するだけで `GameScene` 起動時に無条件で自動実行される設計だったため、Claude が検証後にスクリプト内容を消し忘れると、依頼者が Title からステージセレクトを経て手動で GameScene に到達しても、その瞬間にスクリプトが自動実行されクリアまで進んでしまう事故が起きた（2026-08-24）。同様に `DebugBootScene.txt`（存在する場合、起動 Scene を上書きする AI 検証専用フック）にも同じリスクがある。

これを防ぐため、両方の読み込み処理を環境変数 `TPS_ENABLE_DEBUG_SCRIPT=1` が設定されている時だけ有効になるようゲートしてある（`game.cpp` / `scene/GameScene.cpp` の `LoadDebugScriptIfPresent` 冒頭）。**この環境変数を明示的に立てない限り、`DebugScript.txt` や `DebugBootScene.txt` の中身が何であっても、通常のダブルクリック起動や Visual Studio の F5 起動には一切影響しない。**

- **AI が自走検証のために起動する時**は、必ずこの環境変数を立てて起動すること（例: `TPS_ENABLE_DEBUG_SCRIPT=1 ./x64/Debug/TPSBuildAction.exe`）。立てずに起動すると `DebugScript.txt`/`DebugBootScene.txt` は無視され、Titleで止まる。
- 依頼者が手動でビルド・実行する場合は、この環境変数を設定しない限り常に安全（無効）である。
- `DebugBootScene.txt` は一時的な検証専用ファイルのため、検証が終わったら削除しておく（環境変数ゲートがあるため消し忘れても実害はないが、リポジトリを綺麗に保つため）。
- `DebugScript.txt` の中身は「現時点の回帰確認スクリプト」として残してよい（環境変数を立てない限り実行されないため）。

## 4.1 依頼者提供の動画の確認手段

依頼者からゲーム画面の録画(mp4)が渡されることがある。Claude Code環境では動画を直接再生できないため、以下の手順を標準手段として使う(2026-08-24 に動作確認済み)。

1. まず動画ファイルをそのまま画像読み込みツールで開こうとしない(バイナリのため失敗する)。
2. ffmpeg を使う。このマシンには winget で `Gyan.FFmpeg` が導入済みで、実体は以下のパスにある(PATHには通っていないためフルパス指定が必要):
   `C:\Users\kaito\AppData\Local\Microsoft\WinGet\Packages\Gyan.FFmpeg_Microsoft.Winget.Source_8wekyb3d8bbwe\ffmpeg-9.0-full_build\bin\ffmpeg.exe`
   (バージョン等が変わっている場合は `Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Recurse -Filter ffmpeg.exe` で再探索する。)
3. 動画全体を俯瞰するには、コンタクトシート(タイル画像)を作るのが最も効率的:
   `ffmpeg -i "<動画パス>" -vf "fps=1,scale=384:-1,tile=6x4" -qscale:v 3 "<出力先>\contact_sheet.jpg" -y`
   (動画が長い場合は `-ss <秒数>` で開始位置をずらし、tile枚数に合わせて分割する。)
4. 気になる区間は個別フレームを高解像度で書き出して詳細確認する:
   `ffmpeg -ss <秒> -i "<動画パス>" -frames:v 1 -qscale:v 2 "<出力先>\t<秒>.jpg" -y`
5. 抽出した画像はスクラッチディレクトリに保存し、通常の画像読み込みツールで時系列に確認する。

ffmpeg が使えない状況を除き、この手順で動画確認を諦めない。

TPSBuildAction 開発・自走デバッグ共通ルール.pdf（依頼者提供）に基づく運用方針。

### 基本方針

- 依頼内容は可能な限り Claude 側で調査・実装・ビルド・検証・修正まで完結させる。コードを書いた時点、コンパイルが通っただけでは完了としない。明示された完了条件を満たして初めて完了とする。
- 既存の正常な機能を維持し、依頼と無関係なコードは変更しない。必要以上に大規模な変更を行わない。
- 基本フロー: 依頼内容確認 → 必要範囲の調査 → 実装 → ビルド → テスト → 実行確認 → 問題があれば修正 → 再検証 → 完了条件確認 → 最終報告。

### 使用量・コンテキスト効率化

- プロジェクト全体を無差別に読み込まず、まず検索して対象ファイルを絞り込んでから読む。
- 一度確認済みで変更されていない大規模ファイルを理由なく読み直さない。同じ検索・同じコマンドを理由なく繰り返さない。
- Web検索・MCP等の外部ツールは今回の作業に必要な場合のみ使用する。
- 作業途中の細かい実況報告（「これから確認します」等）は行わず、問題なく自走できる場合は調査→実装→ビルド→検証→修正まで連続して進める。
- 依頼者への質問は、仕様が複数解釈できる／既存コードから判断できない／依頼者しか決定できない／人間の主観が必要、な場合に限定する。

### 既存実装の再利用

新しい仕組みを追加する前に、同等の機能や関数が既に存在しないか確認し、安全に流用できる場合は再利用を優先する（Player操作・建築配置/編集・座標変換・グリッド計算・Debug UI・Teleport・Screenshot・DebugScript・当たり判定・Build Mode切り替え等）。ただし無理な流用で既存設計を複雑化させない。

### 自走デバッグ

- コンパイルエラー・実行時問題は、依頼者にすぐ確認を求めず、エラー確認→原因特定→修正→再ビルド→再検証まで自力で行う。
- 推測だけで修正を繰り返さない。同じ変更→同じビルド→同じエラー、という無意味なループを繰り返さない。同じ問題が複数回続いたら原因分析に戻る。
- 検証は局所テスト→関連機能テスト→Debugビルド→実行確認の順で段階化する。
- 座標変換・GridCoord変換・yaw/pitch・スナップ位置・建築配置可能判定・Collision等、ゲーム本体を操作せず確認できる処理は可能な限り自動検証する。

### ユーザー確認を要求する条件

依頼者へ動作確認を求めるのは、Claude側で確認する手段が存在しない場合（人間の操作感、主観的な見た目、入力デバイス固有の挙動、依頼者本人の好み等）に限定する。確認を依頼する際は「どの操作をするか／どこを見るか／正常ならどうなるか／異常ならどうなるか／異常時に何を教えてほしいか」を明確にし、確認回数は可能な限り1回にまとめる。

### 作業範囲

依頼と無関係な大規模リファクタリング・ファイル移動・大量の命名変更・全体フォーマット変更・不要な設計変更・関係のない最適化を勝手に行わない。追加変更が必要な場合は最小限の範囲を選ぶ。

### 完了判定 (Definition of Done)

以下を満たしてから完了とする: 依頼された機能が正しく実装されている／ビルドが成功している／自動確認可能な項目は検証済み／実行確認可能な機能は可能な範囲で確認済み／既存機能に明らかな破壊がない／依頼時に指定された完了条件を満たしている。検証方法が存在するのに未検証のまま「実装完了」としない。

### 解決できない場合

無限に同じ方法を試し続けない。Claude側だけで解決できない明確なブロッカーが発生した場合は作業を停止してよい。その場合、確認済み事項・成功/失敗内容・実際のエラー/症状・原因候補・試した対策・これ以上確認できない理由・依頼者に必要な最小限の操作、を整理して伝える。大量の調査作業を丸投げしない。

### 最終報告

簡潔にする: 実装内容／主な変更ファイル／検証内容／ビルド結果／残っている問題（存在する場合のみ）。調査過程・長いログ・試行錯誤の履歴を全て再掲する必要はない。

## 6. 情報の信頼順位

過去の文章と現在のコードが異なる場合、以下の優先順位で判断する。

1. 現在の実際のソースコード
2. 現在のビルド・実行・テスト結果
3. 最新の HANDOFF.md
4. この CLAUDE.md
5. 過去チャットの説明・古い引き継ぎ資料

## 7. CLAUDE.md / HANDOFF.md の役割分担

- `CLAUDE.md`（このファイル）: プロジェクト全体で長期間変わらないルール・設計制約・運用ルール。
- `HANDOFF.md`: 現在の開発状況・完了済み内容・未解決事項・次の作業のみを簡潔に記録。過去の作業履歴を永久に蓄積しない（解決済みの古いエラー全文・長い調査ログ・不要な試行錯誤は削除・要約する）。

チャットを切り替える目安（機能完成・別系統への移行・コンテキスト肥大化等）が来たら `HANDOFF.md` を更新すること。
