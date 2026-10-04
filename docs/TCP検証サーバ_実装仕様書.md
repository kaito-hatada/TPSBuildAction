# TCP 検証サーバ 実装仕様書

作成日: 2026-09-21 / 実装予定: 9/21〜9/23（スケジュールメモ「9/20〜10/10 第1回審査会」の①）

ゲームを起動したまま、外から1行のコマンドを送って操作・状態取得・撮影を行う経路を追加する。
**実装前に `CLAUDE.md` §4（AI自走操作環境）と §4.0.1（環境変数ゲート）を読むこと。** この文書はその前提の上に書いてある。

---

## 1. 目的と非目的

**目的**
- 1つ確かめるたびに exe を起動し直す今のやり方（1回 30〜60 秒）を、**起動したまま 1〜2 秒**にする。
- 「置けない」「めり込む」などの症状を、**推測ではなく再現と内部値**で切り分けられるようにする。
- アニメーションのように**動いている画面でしか分からないもの**を、コマ送りの連番画像として Claude 自身が確認できるようにする。
- 依頼者が迷っている数値（足場判定の余裕、遷移のブレンド時間など）を、再ビルドなしで振って比較できるようにする。

**やらないこと（この仕様の範囲外）**
- OS レベルのキー入力の送出（他アプリは一切操作しない）。
- 製品機能としての遠隔操作。Release バイナリには**一切入れない**。
- 時間の早送り（TIMESCALE）。当たり判定は1フレームの移動量を前提にしているため、本来出ないすり抜けを誘発して判断を誤る。
- 既存のゲームロジック（建築・編集・当たり判定・アニメーションの中身）の変更。
- 既存の `DebugScript.txt` と回帰テスト6本の置き換え。**追加**であって置き換えではない。

---

## 2. 調査結果（設計の前提。再調査不要）

| 事実 | 場所 | 設計への影響 |
|---|---|---|
| キーボードの状態を埋めるのは `GetKeyBuffer()` の1箇所だけ。自走起動時は `m_keybuffer` を **0 で埋めて return** している | `system/CDirectInput.h:298`（判定は `:42` `IsAutomationLaunch`） | **注入点はここ1行**。0 で埋めた直後に遠隔の状態を OR するだけでよい |
| マウスも同様に `GetMouseState()` が自走起動時は空にして return | `system/CDirectInput.h:150` 付近 | 視点回転・クリックも同じ場所に注入できる |
| 入力取得はゲームループの先頭で毎フレーム1回 | `game.cpp:122`（`GetKeyBuffer`）／`game.cpp:123`（`GetMouseState`） | 注入した状態は「その1フレームだけ押されている」形にできる |
| 環境変数ゲートの前例がある（`TPS_ENABLE_DEBUG_SCRIPT`） | `game.cpp:73-89`、`GameScene::LoadDebugScriptIfPresent`（`GameScene.cpp:4539`） | 同じ書き方で `TPS_ENABLE_REMOTE` を作る。**立てなければ窓口を開かない** |
| 台本の1行を解釈する入口が既にある | `GameScene::ExecuteDebugScriptLine`（宣言 `GameScene.h:587`） | `EXEC` は**これをそのまま呼ぶだけ**。40種以上のコマンドが無改造で使える |
| 条件待ちコマンドは `m_debugScriptYield` を立てて「次のフレームでもう一度同じ行を実行」する | `GameScene.h:638`、`UpdateDebugScript`（`GameScene.cpp:4642`） | 遠隔コマンドも**複数フレームにまたがる**。返事は完了時に返す（§4-3） |
| 台本の進行は `OnUpdate` から毎フレーム呼ばれる（通常プレイと StageEditer の2経路） | `GameScene.cpp:1255` / `:1351` | 遠隔キューの消費も**同じ2箇所**に並べて置く |
| スクリーンショットは名前を積んでおき、描画後に裏バッファを PNG 保存する | `CaptureDebugScreenshotIfPending`（`GameScene.cpp:6309`）、要求は `m_pendingScreenshotName` / `GameScene.h:179` | `SHOT` は名前を積むだけ。**撮れたかどうかは次フレームまで分からない**ので返事はその後 |
| Player のアニメーションは公開関数が揃っている（`GetCurrentStateName` / `ChangeState` / `HasClip` / `IsAnimationReady` / `GetLoadedClipCount`） | `Component/Player/PlayerAnimationComponent.h:170-200` 付近 | アニメ用コマンドは**橋渡しだけ**。Component 側は変更しない |
| GameScene は Player のアニメ Component を保持している | `GameScene.h:781`（`m_playerAnimationComponent`）。取得は `GameScene.cpp:823` | GameScene から直接読める。新しい参照経路は不要 |
| Debug/Develop 限定マクロが既にある | `system/BuildConfig.h`（`GAME_ENABLE_DEBUG_TOOLS`） | サーバ本体をこのマクロで囲えば Release から確実に外れる |
| 自走起動中は依頼者のマウス・フォーカスを奪わない規約がある | `CDirectInput::IsAutomationLaunch`（`:42`）、`UpdateCursorCapture`（`:387`） | `TPS_ENABLE_REMOTE` も**この判定に含める**。依頼者の作業を邪魔しない |

---

## 3. 全体構成

```
Claude → tools/tps.ps1 → TCP(127.0.0.1:50501)
                              ↓
                        受信スレッド（1本）
                              ↓  コマンド＋std::promise を積む（mutex）
                        コマンドの行列
                              ↓  毎フレーム取り出す
                        GameScene::UpdateRemoteCommands()
                              ↓
                        既存の処理を呼ぶ（ExecuteDebugScriptLine / 入力注入 / 撮影）
                              ↓  完了したら promise に結果を入れる
                        受信スレッドが1行返す → Claude
```

- **スレッドは受信用の1本だけ**。ゲームのデータに触るのは**必ずゲームスレッド**（キューから取り出した後）。受信スレッドは文字列を積む・結果を待つだけ。
- 同時接続は**1本のみ**。2本目の接続は `NG busy` を返して即切断する。
- ゲーム側は1フレームに**実行中のコマンド1件**だけ進める（既存の台本と同じ流儀）。ただし `GET` / `PING` のような即答できるものは同じフレームで続けて処理してよい。
- 既存の `DebugScript.txt` が実行中（`m_debugScriptActive == true`）の間は、遠隔コマンドを**実行しない**（混ざらないように）。その間は `NG script_busy` を返す。

---

## 4. プロトコル

### 4-1. 接続と書式

- TCP、`127.0.0.1:50501`（環境変数 `TPS_REMOTE_PORT` で変更可）。
- **1行1コマンド**。区切りは `\n`。文字コードは UTF-8。
- 返事も**必ず1行**。`OK` か `OK <値>` か `NG <理由>`。
- 1行の長さは 4096 バイトまで。超えたら `NG too_long`。

### 4-2. 返事の例

```
> PING
OK
> GET POS
OK 300.0,55.0,600.0
> EXEC TELEPORT 300 0 600
OK
> EXEC ASSERT_PIECE_COUNT 5
NG assert_failed:count=4
> ANIM Climb
OK Climb
> SHOT jump_01
OK debug_output/screenshots/jump_01.png
```

### 4-3. 複数フレームにまたがるコマンド

`WALK` や `KEY W 0.6`、`WAIT_POS` のように時間がかかるものは、**完了してから返事を返す**。クライアントはその1行を待ち続ける（同期）。
- ゲーム側は `m_debugScriptYield` と同じ仕組みで、完了するまで同じコマンドを毎フレーム進める。
- 返事が返らないまま**既定 10 秒**（`KEY`/`WALK` は指定秒＋5秒）経ったらクライアント側でタイムアウトし、`TIMEOUT` として扱う。ゲームが固まっても Claude 側が詰まらないようにする。

---

## 5. コマンド一覧

### 5-1. 必須（土台）

| コマンド | 返り値 | 中身 |
|---|---|---|
| `PING` | `OK` | 疎通確認 |
| `EXEC <台本の1行>` | `OK` / `NG <理由>` | `ExecuteDebugScriptLine` をそのまま呼ぶ。既存の全コマンドが使える |
| `GET POS` | `OK x,y,z` | Player のワールド座標 |
| `GET GRID` | `OK gx,gy,gz,yaw` | 今いるグリッド座標と向き |
| `GET FPS` | `OK 59.8` | 実測 FPS |
| `GET INBOUNDS` | `OK 1 enabled=1 cells=162` | 今の位置がステージの範囲(見えない壁の内側)か。enabled=0 は範囲が効いていない時 |
| `GET STATE` | `OK Play life=3 build=Wall` | ゲームの状態・残ライフ・建築モード |
| `GET CAM` | `OK yaw,pitch,dist` | カメラの向きと距離 |
| `SHOT <名前>` | `OK <保存先>` | 既存の撮影経路。保存後に返す |
| `QUIT` | `OK` | 接続を閉じる（ゲームは終了しない） |

### 5-2. 推奨A（入力注入）

| コマンド | 中身 |
|---|---|
| `KEY <キー> <秒>` | 指定秒だけ押しっぱなしにして離す。完了後に返事 |
| `KEYDOWN <キー>` / `KEYUP <キー>` | 押しっぱなし／離す。即返事 |
| `MOUSE <dx> <dy>` | 視点の相対移動量を1フレーム分注入 |
| `CLICK <L\|R>` | 1フレームだけボタンを押した状態にする |

- キー名は `W A S D Space Shift Ctrl E Q R F 1 2 3 4` などを DIK コードへ対応付ける表を持つ。未知のキーは `NG unknown_key`。
- **注入は `GetKeyBuffer()` が 0 で埋めた直後に OR する**だけ。`m_oldkeybuffer` の更新は既存のままなので、トリガー判定（`CheckKeyBufferTrigger`）も自然に効く。

### 5-3. 推奨B（アニメーション）

| コマンド | 返り値 | 中身 |
|---|---|---|
| `GET ANIM` | `OK Dash blend=0.62 t=0.31 ready=1` | 現在の状態・ブレンド率・経過秒 |
| `GET CLIPS` | `OK 9/9 Idle=1 Walk=1 …` | 9状態それぞれの読み込み可否（`HasClip`） |
| `ANIM <状態名>` | `OK <状態名>` | `ChangeState` で強制再生。素材確認・出しにくい状態の確認用 |
| `SHOT SEQ <間隔秒> <枚数>` | `OK <連番の先頭>` | 指定間隔でコマ送り撮影。全部撮り終えてから返す |
| `LOG ANIM on\|off` | `OK` | 毎フレームの状態・ブレンド率・座標を `debug_output/anim_log.txt` へ記録 |

**自動で判定できること（この記録から）**
- 遷移の飛び: `Walk → Idle`（`WalkStop` 抜け）、`Dash → Idle`（`DashFin` 抜け）、着地 0.12 秒以内の復帰。
- 足の滑り: 1歩分の再生時間と実移動距離の比。`dashPlaybackSpeed`（現在 1.15）の妥当性を数値で確認する。

### 5-4. 任意（余力があれば）

| コマンド | 中身 |
|---|---|
| `SET <名前> <値>` | **既にデバッグ設定にある項目だけ**その場で変更（例 `blend` `dashSpeed` `FootRoom` `GridSize`）。未知の名前は `NG unknown_key` |
| `GET SET <名前>` | 現在値を返す |

`SET` は保存しない（`GameSceneDebugSettings.txt` へは書かない）。再起動すれば元に戻る。

---

## 6. 安全ゲート（必須。4重）

1. **ビルド**: サーバ本体を `#if GAME_ENABLE_DEBUG_TOOLS` で囲う。Release には1行も入らない。
2. **環境変数**: `TPS_ENABLE_REMOTE=1` の時だけ窓口を開く。立てなければ `socket` すら作らない（`game.cpp:73-89` と同じ書き方）。
3. **宛先**: `127.0.0.1` に限定して bind する（`INADDR_ANY` は使わない）。同じ PC の外からは接続できない。
4. **同時接続1本**。2本目は `NG busy` で即切断。

加えて、`TPS_ENABLE_REMOTE=1` は `CDirectInput::IsAutomationLaunch()`（`:42`）の判定に**含める**。依頼者のマウス・フォーカス・カーソルを奪わないという既存の規約をそのまま満たす。

---

## 7. クライアント（`tools/tps.ps1`）

```powershell
tools\tps.ps1 "GET POS"                  # 1行送って返事を表示
tools\tps.ps1 -File commands.txt         # 複数行を順に送る
tools\tps.ps1 -Start -Config Develop     # ゲームを起動してから送る
```

- `TcpClient` で接続し、1行送って1行読む。既定タイムアウト 10 秒。
- `-Start` を付けた時は `TPS_ENABLE_REMOTE=1` と `DebugBootScene.txt` を用意して起動し、窓口が開くまで待つ（既存の `tools/run_test.ps1` の待ち方を流用する）。
- **日本語を含む `.ps1` は UTF-8 BOM 付きで保存する**（PowerShell 5.1 は BOM 無しを CP932 として読む。HANDOFF §1.1 で確認済み）。

---

## 8. 触るファイル

| ファイル | 変更 |
|---|---|
| `system/RemoteControlServer.{h,cpp}` | **新規**。Winsock の待ち受け・受信スレッド・キュー・promise（300行程度） |
| `scene/GameScene.h` / `GameScene.cpp` | `UpdateRemoteCommands()` と各コマンドの橋渡しを追加。呼び出しは `:1255` / `:1351` の隣（数十行） |
| `system/CDirectInput.h` | `GetKeyBuffer()` `GetMouseState()` に注入、`IsAutomationLaunch` に `TPS_ENABLE_REMOTE` を追加（数十行）。**CP932 混在ファイルなのでバイト安全に編集する** |
| `tools/tps.ps1` | **新規**。送信用クライアント |
| `TPSBuildAction.vcxproj` / `.vcxproj.filters` | `RemoteControlServer` の登録 |

新規 C++ ファイルに日本語コメントを入れるので、**UTF-8 BOM 付き**で作成する（`CLAUDE.md` §2）。

---

## 9. テスト計画

| 種類 | 内容 |
|---|---|
| 回帰 | 既存6本（`DebugScript` / `TutorialScript` / `TutorialPlaythroughScript` / `TutorialEditorScript` / `PrototypeScript` / `EditorScript`）を Develop で全件通す。**遠隔経路を足しても台本の結果が変わらないこと** |
| ゲート | `TPS_ENABLE_REMOTE` を**立てずに**起動し、`50501` に接続できないこと（`netstat` で LISTEN が無いこと）を確認 |
| ゲート | Release ビルドで `RemoteControlServer` のシンボルが含まれないこと |
| 逆の期待値 | `EXEC ASSERT_PIECE_COUNT <わざと違う数>` が `NG assert_failed` を返すこと（`EXPECT_FAIL` に相当する確認） |
| 入力注入 | `KEY W 0.6` で実際に座標が前へ進むこと（`GET POS` の前後差で判定）。`CLICK L` で壁が1枚増えること（`EXEC ASSERT_PIECE_COUNT`） |
| アニメ | `LOG ANIM on` → 歩く→止まる→ダッシュ→ジャンプ の入力を送り、状態列に `WalkStop` と `DashFin` が現れること |
| 多重接続 | 2本目の接続が `NG busy` で切られること |
| 異常系 | 4096 バイト超で `NG too_long`、未知コマンドで `NG unknown_command`、ゲームが GameScene に居ない時は `NG no_scene` |

---

## 10. 日割り

| 日 | 内容 |
|---|---|
| 9/21 | §5-1 必須（土台）＋ §5-2 推奨A（入力注入）／ビルド3構成 |
| 9/22 | §5-3 推奨B（アニメーション）＋ §5-4 任意（`SET`） |
| 9/23 | §9 のテスト全件・HANDOFF 更新 → ② ファイル分けへ |

削る場合は §5-4（`SET`）→ §5-3（アニメ）の順で切る。その分 9/22 から ② に入れる。

---

## 11. 禁止事項

- `INADDR_ANY` で bind しない。外部からの接続を受けられる形にしない。
- 受信スレッドからゲームのデータ（`GameScene` のメンバ、`BuildingManager` 等）を**直接触らない**。必ずキュー経由でゲームスレッドから触る。
- AI 検証用に既存ロジック（建築配置・座標変換・当たり判定・アニメ遷移）を**別実装しない**。薄い橋渡しだけを足す（`CLAUDE.md` §4）。
- 既存の `DebugScript.txt` / 台本コマンド / テスト6本の意味を変えない。
- 依頼者のフォルダ（`...\就職作品\TPSBuildAction`）でビルド・テストしない（`CLAUDE.md` §4.0）。

---

## 12. 将来の拡張（今回はやらない。必要になったら足す）

- **総当たり検証**: 壁の向き・段・立ち位置を数百通り自動で試し、「置けない組み合わせ」を一覧にする。建築ルールは条件が多いのでここが最も効く。
- **自動撮影**: カメラを指定の構図に置いて連番で撮り、資料の Before/After 図を作り直す作業をコマンド1本にする。
- **性能計測**: 影 ON/OFF・ピース数を変えながら FPS を連続測定して表にする。審査会で実装の理由を数字で説明できる。
- **記録と再生**: 依頼者が手で再現した不具合を記録し、同じ入力を再生して調べる。※FPS 差で完全一致はしない点に注意。

---

## 13. 実装結果（2026-09-21）

範囲は依頼者確定で **必須＋推奨A＋推奨B**。§5-4（任意の `SET`）は入れていない。

### 使い方

```powershell
# ゲームを起動して待ち受けまで待つ(依頼者のフォルダには触れない)
powershell -File tools/tps.ps1 -Start -Config Develop -Stage Tutorial -UseStageLayout -LayoutFile tests/TutorialStageLayout.txt

# 1行ずつ送る(複数指定可)。返事は "<送った行> -> <返事>" で出る
powershell -File tools/tps.ps1 "GET POS" "KEY W 0.6" "GET POS"

# ファイルから順に送る / 終わったらゲームも閉じる
powershell -File tools/tps.ps1 -File commands.txt
powershell -File tools/tps.ps1 "QUIT" -StopGame
```

`-Start` は `TPS_ENABLE_REMOTE=1` と `TPS_DEBUG_SCRIPT_FILE=tools/EmptyScript.txt`（`DebugScript.txt` を実行させないための空の台本）を立てて起動する。

### 実際に確認した応答

| 送った行 | 返事 |
|---|---|
| `PING` | `OK` |
| `GET STATE` | `OK Playing life=5 build=EditableWall` |
| `GET CLIPS` | `OK 9/9 Idle=1 WalkStart=1 … Climb=1`（読み込み途中は `2/9` と返る＝素材の読み込み待ちが見える） |
| `KEY W 0.6` | `OK`（座標が 135.00 → 209.89 へ進む＝入力注入が効いている） |
| `MOUSE 200 0` | `OK`（`GET CAM` の yaw が 0.00 → 40.11） |
| `EXEC TELEPORT 300 90 300` | `OK` |
| `EXEC ASSERT_PIECE_COUNT 0` | `NG ASSERT_PIECE_COUNT: expected 0 actual 1085`（逆の期待値の確認） |
| `ANIM Climb` / `ANIM Nope` | `OK Climb` / `NG unknown_state` |
| `SHOT SEQ 0.05 6 animseq` | `OK debug_output/animseq_01.png x6` |
| 2本目の接続 | `NG busy`（1本目はそのまま使える） |
| `BOGUS` | `NG unknown_command` |

`LOG ANIM on` で記録した状態列（`debug_output/anim_log.txt`）:
`Idle → WalkStart → Walk → WalkStop → Jump → Climb`。**`WalkStop` が飛ばずに入る**ことを目視なしで確認できた。

### 安全ゲートの確認

- `TPS_ENABLE_REMOTE` を立てずに Develop を起動 → `127.0.0.1:50501` へ接続できない（窓口が開かない）。
- Release の exe に `RemoteControlServer` / `NG busy` / `no_scene` / `unknown_command` / `anim_log.txt` の文字列が**入っていない**（Develop には入っている）。

### 実装で決まったこと（仕様からの補足）

- `GameSceneRemoteControl.cpp` は `GameScene.h` を読むだけで `unique_ptr<StageEditorController>` の破棄が要求されるため、**`scene/StageEditorController.h` を `#if` の外で**読む必要がある。
- `EXEC` の失敗は既存の仕組み（ASSERT 失敗で `m_debugScriptActive` が false になる）で拾う。実行前に true を立て、実行後に必ず false へ戻す（`UpdateDebugScript` と混ざらないように）。
- `WAIT` 系の残り時間は遠隔側で自前に減らす（`UpdateDebugScript` は `m_debugScriptActive` が false なので動かないため）。
- `GET GRID` は「今いるマス」を返す用途なので `gridY=0 / yaw=0` で変換している。
