# HANDOFF

更新日: 2026-09-25

- 新チャットではまず `CLAUDE.md` とこの `HANDOFF.md` を読む。依頼者への返答・報告はすべて**日本語**。
- 参考資料: [docs/チュートリアルステージ_実装仕様書.md](docs/チュートリアルステージ_実装仕様書.md) / [docs/シャドウマップ_実装仕様書.md](docs/シャドウマップ_実装仕様書.md)（シェーダーを触る前に必ず読む）/ [docs/カメラ_仕様書.md](docs/カメラ_仕様書.md) / [docs/TCP検証サーバ_実装仕様書.md](docs/TCP検証サーバ_実装仕様書.md)

## 作業フォルダ（最重要。詳細は `CLAUDE.md` §4.0）

| フォルダ | ブランチ | 使う人 |
|---|---|---|
| `...\就職作品\TPSBuildAction` | `hatada` | **依頼者**。Claude はビルド・テスト・編集をしない（読むのは可） |
| `...\就職作品\TPSBuildAction_claude`（git worktree） | `claude-work` | **Claude**。実装・ビルド・テスト・コミットはすべてここ |

- チャットのカレントは依頼者のフォルダ。**コマンドは必ず絶対パスで Claude のフォルダを指す**（相対パスや `cd` の失敗で依頼者のフォルダで動かした事故あり。PowerShell は `Set-Location -LiteralPath` ＋ `Join-Path` を使い、`.ps1` に日本語のパスを書かない）。
- 作業の始め: ① Claude のフォルダで `git merge hatada` ② 依頼者のフォルダから `GameSceneDebugSettings.txt` / `GameSettings.txt` / `PlayerPRSSettings.txt` / `StageLayout.txt` を写す（コミットしない）。**写したら `PlayerJumpPower 327` / `PlayerGravity 595` になっているか確認**（依頼者がまだ変えていなければ写しだけ直す）。
- 作業の終わり: `claude-work` にコミット → 依頼者に確認してから依頼者のフォルダで `git merge --ff-only claude-work`。
- **現在: `hatada` = `ece2272`（JumpAir の補間まで取り込み済み）、`claude-work` はその先に「Animation Editor の ← / → のコマ送り」1件（未取り込み）**。依頼者は 9/28 から `JumpAir.clip.txt` を自分で調整中（未コミット。**Claude は上書きしない**）。`origin/hatada` は `d1ebf26` のまま（**未 push が多数**）。
- 依頼者のフォルダの未コミット（触らない）: 設定ファイル4つ、`imgui.ini`、`Application.cpp`、調整中の `TutorialStageLayout*.txt`、`assets/animation/custom/BuildSwing.clip.txt`（依頼者が Save）、`assets/texture/Title_BG.png.png`、テストが作った `DebugBootScene.txt` / `DebugStage.txt`（依頼者に削除をお願い済み。環境変数ゲートがあるので無害）。

---

## 1. 今回実装した内容（9/24〜9/25 アニメーション編）

### ① モデル: Mixamo の Y Bot
- `assets/model/player/ybot/YBot.fbx`（27,850頂点・65本の骨 `mixamorig:*`）。色は Setup の `bodyColor` / `jointColor` で銀灰色に上書き（`ApplyModelColorOverride`）。Meshy はダウンロードが有料で不採用。
- **関節の隙間の修正**（`RetargetAnimationToModel`）: Mixamo のアニメ9本は前のキャラの骨の長さを位置キーに持つので、読み込み時に**回転だけ使い、位置はモデルの初期位置に置き換え**（腰だけ比率で縮める）。FBX の `$AssimpFbx$` 補助ノードは本物のノードにまとめてから位置を取る。Setup の `retargetClipsToModel`。

### ② 自作キーフレーム（授業のキーフレームアニメーションを移植）
- `system/CAnimationCurve`（授業のまま）/ `CCurveEditor`（授業のまま・関節数チェックだけ可変）/ `CAnimationClip`（16関節固定 → **ボーン名で持つ**）/ `CAnimationClipIO`（1行1キーのテキスト）。
- クリップは `assets/animation/custom/*.clip.txt`（起動時に全部読む）。値は「ずらし量」（回転=度・位置=cm・拡大率）。**Additive**＝今の姿勢に足す / **Override**＝Tポーズ＋ずらし量。
- 差し込み口: `CAnimationMesh::SetLocalPoseModifier`（ローカル姿勢ができた直後・行列の前。`CAnimationMesh::Update` と `CAnimationMeshBlender::UpdateBlended` から呼ぶ）。
- 重ね方（`PlayerAnimationComponent::ApplyOverlayToPose` → `ApplyClipLayer`）: ①空中の層（`JumpAir`）→ ②1回再生の層（`BuildSwing` / `JumpLand` / エディタのプレビュー）。
- **建築できた時に `BuildSwing`**（右腕を前へ振る 0.45 秒。`GameSceneBuild.cpp` の `TryPlacePreviewWall` 成功時）。中身は叩き台で、依頼者が調整中。

### ③ Animation Editor（Debug/Develop 限定。`Component/Player/PlayerAnimationEditor.*`）
- クリップの作成・保存・読み直し / 骨の選択は**「部位 → 関節」の2段のプルダウン**（頭・胴 / 右腕 / 左腕 / 右足 / 左足 / 右手の指 / 左手の指）/ Rot deg で自動キー / プレビュー（再生ヘッド）/ Play In Game / 授業のカーブエディタ（別窓）。
- **値を変えた瞬間に遊んでいるゲームに反映**（Save はファイルに残すため）。Save 先は実行フォルダの `assets/animation/custom/`。
- **ステージエディタでも出る**（`GameSceneDraw.cpp` のエディタ描画の最後で描く。`BringWindowToDisplayFront` で最前面。**プルダウンなどのポップアップが開いている間は最前面にしない**＝一覧が隠れて選べなかった不具合の修正）。停止中はアニメ未読み込みでプレビューが効かない（Play か Pause 中に使う）。
- **Ctrl+Z / Ctrl+Y（9/25）**: Animation Editor かカーブエディタの窓にフォーカスがある時だけ。毎フレーム編集前のクリップを控え、中身が変わったら変わる前を積む（ドラッグは押して離すまでで1回、最大200回）。窓にも Undo / Redo ボタン。**その間はステージエディタの Ctrl+Z / Ctrl+Y を動かさない**（`PlayerAnimationEditor::HasKeyboardFocus()` を `StageEditorApply.cpp` で見る）。文字入力中は動かさない。Reload で履歴は消える。
- **腰（9/28 依頼者指定・未取り込み）**: 「頭・胴」の一番上の「腰」は実際の骨ではなく **`Waist`（`PlayerAnimationComponent::kWaistJointName`）**。`ApplyClipLayer` で角度を背骨3本(Spine/Spine1/Spine2)へ等分して足す（重ね方の設定に関わらず今の姿勢に足す）。**X マイナス=前のめり / プラス=後ろへ反る**、脚は動かない。前の「腰」(Hips) は「腰の根元(全身ごと)」に改名（脚ごと全身が傾く）。
- **コマの操作（9/28 依頼者指定・未取り込み）**: コマ＝その時刻の全部の骨のキー。`DrawFrameSection`。
  - Copy / Cut / Paste（Ctrl+C / X / V。窓にフォーカスがある時だけ。その間はステージエディタの Ctrl+C / V を動かさない）。Paste は今の再生ヘッドのコマへ。Cut→Paste は同じクリップの中の「移動」（元のコマのキーを消す）。移動のあと控えは移動先のコピーになる。
  - Delete Frame（今のコマ）/ Delete Frames (keep checked)（チェックを外したコマを一括で消す）。消した間は残ったキーから自動でなめらかにつながる（接線は自動で付け直し）。
  - **変更は必ず確認ダイアログ**（変更前のコマ → 変更後のコマ・書くキー数・上書きされるキー数・骨の一覧 / 消すコマと残るコマ）。取り消し(Ctrl+Z)で戻せる（フレーム単位の差分の仕組みにそのまま乗る）。
  - keys: の列は窓の幅で折り返し、**今いるコマはオレンジ**。
  - **← / → で前 / 次のキーのあるコマへ送る（9/28 依頼者指定・未取り込み）**。窓（かカーブエディタ）にフォーカスがある時だけ・押しっぱなしで続けて送る・端では止まる（`StepToKeyFrame`）。矢印を使うため Animation Editor の窓は `ImGuiWindowFlags_NoNavInputs`（ImGui のキーボードで項目を選ぶ操作を切る）。
  - 「→」は既定のフォントに字が無く ? になるので、画面の文字では "->" を使う。
- **B案（Claude が補間する）**: 依頼者が決めたコマを Save → Claude が `JumpAir.clip.txt` を読み、参考動画のコマ（`歩くアニメーション.mp4` の踏み切り 15.65 秒 + 進み具合 × 1.05 秒）と見比べて間のキーを足す。依頼者の調整中のファイルなので、足す前に依頼者の版を読み、書き換えてよいか確認する。
  - **9/28 実施**: 依頼者の 0.00 / 0.25 / 0.50 / 0.80 / 1.00（12:13 保存）に 0.12 / 0.38 / 0.65 / 0.90 / 0.95 を足した（144キー）。値は今の自動補間の曲線の値。着地の前（0.90 / 0.95）だけ脚（太もも・膝・足首）を 0.80→1.00 の 40% / **25%** の所に置いて早めに伸ばす（10% だと 0.95 がまっすぐすぎると依頼者指摘）。値が変わらないチャンネル・前後どちらかにキーが無い時刻には足さない。スクリプトは scratchpad の `interp_jumpair.ps1`（**PowerShell 5.1 は BOM 無しの日本語コメントで行が壊れる**ので BOM 付きで保存）。
  - **キーが1個の区間の先は最後の値のまま保たれる**（空中の層が着地で 0.1 秒かけて消える時に一気に戻る）。依頼者の意図と違ったので、補間の前に **腰 X の 0.25 に 0**（踏み切りの時だけ前のめり）と、**1.00 にキーが無く 0 以外で終わる 11 チャンネル（足首・肘の Z・肩・膝のひねり）の 1.00 に 0** を足した。首（0.00 だけ 6.5）は依頼が無いので触っていない。

### ④ ジャンプ（参考: 依頼者提供の Fortnite 動画 `C:\Users\kaito\Downloads\歩くアニメーション.mp4` の 15.6〜16.7秒）
- 物理: 最高点 90（1マス）のまま滞空を約1.1秒に。**踏み切り 327・重力 595**（コードの既定値。依頼者の `GameSceneDebugSettings.txt` にも同じ2行が必要＝依頼済み）。
- 見た目（Setup `keyframeJump`）: 空中は Mixamo のジャンプを使わず**待機の上半身＋`JumpAir.clip.txt`**。`JumpAir` の時刻は秒ではなく**空中の進み具合**（0=踏み切り / 0.5=頂点 / 1=着地の直前）で、上昇中は上向きの速さ、下降中は踏み切った高さへの着地までの残り時間から決める（`UpdateAirLayer`）。着地の瞬間に `JumpLand.clip.txt`（軽い沈み）を1回重ねる。
- **9/27 作り直し（依頼者の Animation Editor 版が悪化したため上書き OK で作り直し・未取り込み）**: 参考動画を分析し直した（踏み切り 15.65 秒・着地 16.70 秒、滞空約1.05秒）。
  - 脚: **太ももはほぼ真下のまま、すねを後ろへたたむ**（UpLeg X は -10〜-12 だけ、Leg X は頂点で 90〜95）。前の版は太ももを前へ -40 出して座る形、依頼者版は Z で外へ ±18 開いてがに股だった。
  - 交差の防ぎ方: Z で開くとがに股になるので、**太ももを Y で外へねじる（右 +20・左 -20）**。後ろから見て交差が消えることを6通り比べて確認（Leg の Z、UpLeg の Z/Y）。
  - 上半身（新規）: 上がる間(0〜0.3)に腕を前へ上げて肘を曲げ（Arm X 25・Z 右 -10/左 +10・ForeArm X 45）、空中は保つ。胸は上がる時に少し起こす（Spine1 X +3）。
  - 着地 `JumpLand`（0.28 → 0.5 秒）: 前からの軽い沈み込みに、腕が一気に下がってゆっくり戻る（Arm X -12→0、Z 右 -6/左 +6）と、上体が少し前へ沈む（Spine1 X -6）を足した。
- **骨の軸（確定）**: 右腕 RightArm X+=前へ振り上げ / Z+=横へ上げ（**左腕 LeftArm は Z-=横へ上げ**）。肘 ForeArm X+=前へ曲げる。足の付け根 UpLeg **X-=太ももを前へ**、膝 Leg **X+=曲げる（すねが後ろへ）**、UpLeg **Y で外へねじると膝を曲げても交差しない（右 +・左 -）**。**向きは横からではなく後ろ・前から（お尻や膝の関節パーツの位置で）判断する**（横から取り違えて膝が逆に曲がった）。

### ⑤ ダッシュの始まり / 終わり（9/25 B案。参考: `C:\Users\kaito\Downloads\0秒から10秒までジャンプ、10秒以降がダッシュ.mp4` の 19〜27秒）
- 動画の分析: 始まりは**しゃがまずに**約0.2秒で前傾＋腕の大振りへ。終わりは**止まらずに歩きへ**、約0.15秒で上体が起きる（動画の「背中へ手を伸ばす」はピッケルの出し入れなので入れない＝B案）。
- **DashStart は Mixamo の `Anim_DashStart.fbx` をやめ、Dash の最初を使う**（あのクリップはしゃがみ込むスタートダッシュだった）。Setup `dashStartAnimationFileName`（`ShareDashStartFromDashClip`。途中から始めるので DashStart はループ扱い）。
- 始まりに `DashStart.clip.txt`（背骨を一瞬前へ -4°×2）、終わり（歩き・DashFin へ）に `DashStop.clip.txt`（一瞬後ろへ +3°×2）を重ねる（`PlayDashTransitionOverlay`。建築の腕振りなどほかの重ね再生中は邪魔しない）。**背骨 Spine/Spine1 は X-=前へ倒す**（太もも X-=前 と並べて確認済み）。
- 切り替えの時間: 歩き→ダッシュ `dashStartBlendSeconds` 0.20 / ダッシュ→それ以外 `dashStopBlendSeconds` 0.18（ほかは従来の 0.14）。
- **歩き⇔ダッシュは足の運びを揃えて始める**（`syncLocomotionPhase`・`CalculatePhaseSyncedStartFrame`）。2本のクリップの太もも(UpLeg)の回転が一番似る位相のずれを探し、前のクリップの1周の位置に足して次のクリップを始める。DashStart → 歩き は WalkStart を挟まず Walk へ。
  - 効果（遠隔で10回ずつ切り替え）: 混ぜている間の太ももの近さの最小値 **揃える 0.87〜0.89 / 揃えない 0.73**（揃えないと約90°食い違う瞬間がある）。1=同じ。歩きとダッシュは振りの大きさが違うので 1 にはならない。
- 移動中はキャラがカメラの向きを向くので、**走っている姿を横から撮れない**（前傾の向きは止まった状態の横撮りで確認）。

### ⑥ 足場から落ちた時の空中歩きを無くす（9/25。依頼者の録画 `C:\Users\kaito\Videos\Captures\TPSBuildAction 2026-09-25 00-56-29.mp4` の 5.0〜5.3秒）
- 原因: 空中の姿勢（Jump）へはジャンプした時しか入らず、**ジャンプせずに穴へ落ちると歩きのまま落ちていた**。
- 修正: 足が地面から離れて下へ動いている時間が `ledgeFallDelaySeconds` 0.10 秒を超えたら Jump へ（階段を下りる時の一瞬の浮きでは切り替えない）。この時は着地の高さが分からないので `JumpAir` の進み具合を `ledgeFallAirPhase` で固定（0.65 → 9/26 依頼者指定 B案で **0.9**＝脚はまっすぐ寄り。未取り込み。ジャンプの形は変えない）し、着地で `JumpLand` を重ねる（`m_airLayer.fromLedge`）。
- 確認: 歩きながら空中へ移す → 0.09 秒で Jump、着地で Walk。階段を歩き・ダッシュで下りても Jump にならない。

### ⑦ 横・後ろへ動く時のアニメーション（9/26。参考: `C:\Users\kaito\Downloads\MicrosoftTeams-video.mp4`）
- 動画の分析: 横へ動く時は**上半身はほぼ正面（カメラの向き）のまま、腰から下を進む向きへひねって**脚を運ぶ（5.0〜6.9秒など）。
- 後ろ: 素材にあって使っていなかった Mixamo の `Anim_WalkBack.fbx` を新しい状態 **`WalkBack`** にした（`walkBackAngleDegrees` 112.5° より後ろへ動く時。ダッシュ中は足をダッシュの倍率だけ速く運ぶ）。後ろ歩きの出入りは歩き始め・止まる時のクリップを挟まない。
- 左右・斜め: 歩き・ダッシュ・後ろ歩きのクリップに、**腰(Hips)を縦の軸でひねり、背骨3本(Spine/Spine1/Spine2)で上半身を正面へ戻す**層を重ねる（`UpdateStrafeTwist` / `ApplyStrafeTwist`。`strafeHipYawMaxDegrees` 70 / `strafeTorsoCounterRatio` 0.9 / `strafeTwistResponse` 12）。真横は +70°(右)/-70°(左)、斜め前は ±45°、斜め後ろは後ろ歩きを ±45°。横へ大きくひねっている時は止まる時のクリップ（前へ歩く形）を挟まない。
- 動く向きは `PlayerControllerComponent::GetLocalMoveAngle()`（カメラの正面から見た角度。0=前 / +90°=右）。
- **腰の骨の軸（確定）**: Hips は Y が縦（Z で回すと体が寝る）。+ で右を向く（モデルの正面は -Z・右は -X）。`ANIM_STRAFE_FORCE <度>` で止まったまま確かめられる。
- 歩き・ダッシュ・後ろ歩きの間の切り替えも足の運びを揃える（⑤の仕組みを後ろ歩きまで広げた）。
- **横歩きの上半身（9/26 依頼者指定。動画 4.8〜5.5秒）**: 胸は進む向きへ少し回る（`strafeTorsoCounterRatio` 0.9 → **0.6**＝真横で約28°）/ 進む向きへ傾く（`strafeLeanDegrees` 7）/ 一歩ごとに肩が左右に揺れる（`strafeSwayDegrees` 4。足の運びの位置から）。すべて横歩きの度合い（腰のひねり÷上限）に比例。
  - **腕は前後に歩く時と同じ（9/26 依頼者指定 A案）**: `strafeArmSwingDamping` 0.9 → **0**、`StrafeUpper.clip.txt` の値はすべて 0（構えを足したい時の置き場として残す。時刻0の値だけを横歩きの度合いで効かせる）。
  - **Animation Editor の Play とゲーム中の見え方は一致しない**（依頼者の質問）: エディタは止まった待機の姿勢に 100% で重ねる / ゲーム中は歩き・ダッシュの姿勢に、胸の回り・傾き・揺れを足したうえで横歩きの度合いで重ねる。Additive は土台の姿勢が違うと形が変わる。
  - **腕の骨の軸（確定）**: 肩 Arm の RotX+ で前へ振る / 肘 ForeArm の RotX+ で前へ曲げる（RotY はねじり、RotZ は横）。背骨の roll + で右へ傾く。

### ⑧ 迫る壁の板にカメラが入り込む（9/26）
- 原因: カメラの遮蔽掃査（`UpdateCameraDistanceAndCollision`）が建築ピースしか見ておらず、迫る壁（ステージのギミック）を素通りして板の裏へ回り込んでいた（画面全体が板で埋まる）。
- 修正: `GameScene::FindNearestCrusherHitDistance`（左右2枚の板を半径ぶん膨らませた箱と線分の交差）を掃査に加えた。確認: CR_B のそばで板の方へ向く → アームの長さ 118 → 27.5（板の手前）。

### ⑨ ポーズ画面の文字のにじみ（9/26）
- 原因: 「PAUSE」と設定画面の見出し（タブ名・分類名・キー入力待ち）を `SetWindowFontScale` で**小さい文字の画像を引き伸ばして**描いていた。
- 修正: クリア画面と同じく、その大きさで焼いた HUD フォントで描く（PAUSE=Large、見出し・分類・入力待ち=Body）。HUD フォントは太字で、表示倍率で大きさが変わる。
- 遠隔コマンドはポーズ中も進むようにした（`KEY ESC` で開閉して撮影できる）。台本 `OPEN_SETTINGS KEYBOARD|MOUSE|AUDIO|GAME`。
- 注意: ファイルを別の場所から書き戻すと更新日時が古いままで**再コンパイルされない**（前後比較の時にハマった）。書き戻したら日時を更新してからビルドする。

### 台本コマンド・遠隔コマンド（追加分）
- `OVERLAY_PLAY <名前>` / `ASSERT_OVERLAY <名前|none>` / `SELFTEST_ANIMCURVE`（授業資料の数値例と保存の往復）/ `SELFTEST_ANIM_UNDO`（取り消しの自己テスト）/ `ANIM_EDITOR_OPEN <名前> <秒> [partcombo]`。
- `SELFTEST_ANIM_FRAMEOPS`（コマのコピー・移動・削除と腰の等分）/ `ANIM_EDITOR_FRAMEOP copy|cut|paste|delete|ok|cancel|undo|bulk <秒>` / `ANIM_EDITOR_BONE <骨>`（エディタの見た目の撮影用）/ `ASSERT_ANIM_STATE <状態名>` / `ANIM_PHASE_SYNC 1|0`（足の運びを揃えるか。記録も消す）/ `ASSERT_LEG_MATCH_MIN <値>`（歩き⇔ダッシュを混ぜている間の太ももの近さの最小値）/ `ASSERT_STRAFE_YAW <最小> <最大>`（腰のひねり・度）/ `ANIM_STRAFE_FORCE <度>|off` / `OPEN_SETTINGS <タブ>`。
- 遠隔 `GET ANIM` に `overlay= ow= ot= custom= air= aw= strafe=`。`LOG ANIM` の列に `legmatch,overlay,ow` を追加。`GET CLIPS` は 10 本（WalkBack 追加）。
- **`tools/tps.ps1 -Start` をパイプや `| Select` 付きで呼ぶと、起動したゲームが出力をつかんで終わらない**。起動は `Start-Job` などで別にし、コマンドは別の呼び出しで送る。
- 遠隔で歩き⇔ダッシュを試す時は `KEYDOWN W` → `KEYDOWN Shift` / `KEYUP Shift`。**`tools/tps.ps1 -StopGame` は依頼者のゲームも閉じる**ので使わず、パスが `TPSBuildAction_claude` の exe だけ止める。
- **台本の `WAIT` はミリ秒**。遠隔の `SHOT SEQ` は1枚ごとに時間がかかるので、時間の計測には使わない（`GET POS` / `GET ANIM` の `t=` を使う）。

---

## 2. 現在正常に動作している内容

- 本編の通しプレイ（新チュートリアル）: 移動・ジャンプ・ダッシュ・建築・編集・ギミック・ゴール・死亡と復活。
- Y Bot で9本の Mixamo アニメが関節の隙間なく動く。建築時の腕振り、ジャンプの足の曲げ伸ばしと着地の沈み。
- Animation Editor（通常プレイ・ステージエディタの両方）。プルダウン・プレビュー・カーブエディタ・保存。
- 以前からの機能: ステージ進捗バー、ゲームモード（難易度）、遠隔検証サーバ、ステージエディタ（9/24 に分割済み）。

---

## 3. 主な変更ファイル（アニメーション編）

| 追加・変更 | 内容 |
|---|---|
| `system/CAnimationCurve.*` / `CCurveEditor.*` / `CAnimationClip.*` / `CAnimationClipIO.*` | **新規**。授業のキーフレームの移植と保存形式 |
| `system/CAnimationMesh.{h,cpp}` / `CAnimationMeshBlender.cpp` / `CMaterial.h` / `CStaticMeshRenderer.h` | 姿勢の差し込み口・マテリアル色の変更（**CP932。バイト単位で ASCII だけ追記**） |
| `Component/Player/PlayerAnimationComponent.{h,cpp}` | Y Bot・リターゲット・色・自作クリップの重ね再生・空中の層・ジャンプ・ダッシュの始まり/終わりと足の運びの同期 |
| `assets/animation/custom/{DashStart,DashStop}.clip.txt` | **新規**。ダッシュの始まり / 終わりに重ねる前傾 |
| `Component/Player/PlayerAnimationEditor.{h,cpp}` | **新規**。Animation Editor（部位→関節・Undo/Redo） |
| `Component/Player/PlayerGroundCollisionComponent.h` / `PlayerControllerComponent.h` / `GameObject/Player/PlayerFactory.h` / `scene/GameScene/GameScene.h` | 上下の速さの取得、ジャンプの既定値 327 / 595 |
| `scene/GameScene/GameSceneBuild.cpp` / `GameSceneDraw.cpp` / `GameScene.cpp` / `GameSceneDebugScript.cpp` / `GameSceneRemoteControl.cpp` / `GameSceneInternal.h` | 腕振りの再生・エディタの描画・台本/遠隔コマンド |
| `scene/StageEditor/StageEditorApply.cpp` | Animation Editor にフォーカスがある時は Ctrl+Z / Ctrl+Y を譲る |
| `assets/model/player/ybot/YBot.fbx` / `assets/animation/custom/{BuildSwing,JumpAir,JumpLand}.clip.txt` | **新規**。モデルとクリップ |
| `DebugScript.txt` / `EditorScript.txt` / `TPSBuildAction.vcxproj(.filters)` | 自己テスト・腕振りの ASSERT、ジャンプ中の積み上げ確認を 0.2 秒待ちに、ファイル登録 |

---

## 4. 実施済みのビルド・テスト・検証

- **Debug / Develop / Release x64 ビルド成功**（最終 9/28、Animation Editor の腰・コマの操作の後）。Release の exe にエディタの文字列が入らないことを確認済み。
- **回帰テスト6本（Develop）全件通過**（最終 9/28）: DebugScript 684/684（コマの操作と腰の自己テストを追加）・TutorialScript 401/401（迫る壁のカメラを追加）・TutorialPlaythrough 239/239・Prototype 30/30・TutorialEditor 318/318（14 PASS）・EditorScript 2581/2581。
  - FPS の ASSERT（`ASSERT_GAME_FPS 45` / `ASSERT_MIN_FPS 40`）は**マシンの負荷で時々落ちる**（9/28 は EditorScript が変更前の exe でも FPS 30 で落ちた。**依頼者のフォルダのゲームが起動中だと GPU を分け合って FPS 30〜40 になる**。DebugScript 620 行の ASSERT_OVERLAY も全体実行の時だけ落ちることがあり、単独では通る）（Chrome の 3D 画面・依頼者のプレイ中など）。流し直すか、変更前の exe でも落ちるかで切り分ける。
  - `DebugStage.txt` に FreeBuild が残っていると DebugScript が `ASSERT_LIVES` で落ちる（遠隔で `-Stage FreeBuild` 起動した後は消す）。
- 見た目は遠隔サーバの撮影で確認: Y Bot の関節、腕振り（歩き＋重ね）、ジャンプ（横・後ろ）、Animation Editor（通常・ステージエディタ・プルダウンの一覧）。
- **Ctrl+Z / Ctrl+Y のキー操作そのものは自動では確かめられない**（自走起動では ImGui にキーを送れない）。仕組みは `SELFTEST_ANIM_UNDO` で確認済み。
- FPS: Y Bot と前のモデルで差なし（Claude の環境で 16.4 vs 16.4、Chrome を閉じると両方 60）。

---

## 5. 未解決の問題

1. **Animation Editor の腰・コマの操作は取り込みと実機確認が未**（`claude-work` の最新コミット）。ジャンプの作り直しも実機確認が未（依頼者が自分で調整中）。段から落ちた時の脚（B案）・横歩きの腕（A案）も実機確認が未。横歩きの上半身も実機確認が未。横・後ろの歩き／迫る壁のカメラ／ポーズ画面の文字も実機確認が未。横歩きの見た目（ひねり・傾き・腕の構え）は依頼者の好みで調整する。Ctrl+Z / Ctrl+Y の実機確認も未。
2. 依頼者の `GameSceneDebugSettings.txt` はまだ `PlayerJumpPower 420` / `PlayerGravity 980`（9/25 夕方時点。327 / 595 への書き換えが未）。
3. 腕振り（BuildSwing）の見た目は依頼者が Animation Editor で調整中。**直した値は依頼者のフォルダの `*.clip.txt`（未コミット）にある**ので、Claude が同じファイルを直す時は先に依頼者の版を読む（JumpAir は 9/27 に作り直し済み）。
4. 依頼者の環境で Develop が 55 FPS 前後になることがある（Claude の環境ではモデルとの関係は見つからず）。
5. `JumpAir` は Play / Play In Game では実際のジャンプと同じ見え方にならない（時刻＝空中の進み具合のため）。確かめるにはゲームでジャンプする。
6. 未 push が多数（`d1ebf26` より後）。push するか依頼者に確認する。
7. 以前からの課題: 設計勉強資料のパス表記が古い（`tools/study_deck.json`）／Play→Stop ログが Release でも動く／ツールバーが幅1280pxで切れる／階段の継ぎ目のうねり。

---

## 6. 次に行う作業

1. Animation Editor の腰・コマの操作を取り込み（確認してから。依頼者の未コミットの `JumpAir.clip.txt` とはぶつからない）→ 実機確認（腰の X で前のめり / 反る、Copy・Cut・Paste・Delete Frame・一括削除の確認ダイアログと Ctrl+Z）。そのほか（ジャンプで脚がそろってすねを後ろへたたむ・腕が上がって着地で下がる、段から歩いて降りる時に脚がまっすぐ寄り、A / D で腕が前後に歩く時と同じに振れる、A / D / S / 斜めで歩く・走る、迫る壁のそばで板の方を向く、Esc のポーズと設定画面の文字）。Ctrl+Z / Ctrl+Y の実機確認（Animation Editor で値を変えて Ctrl+Z / Ctrl+Y、ステージエディタで Animation Editor 以外をクリックした時はステージの取り消しが効くこと）。
2. アニメーションの続き: 依頼者の希望を聞いて次の自作クリップ（編集中の手の動き・建築モードに入る構えなど）。新しいクリップを場面で再生するには、コードに `PlayOverlayClip("<名前>")` を1行足す。
3. 依頼者の調整後のジャンプ・腕振りの確認。滞空・高さの変更を求められたら、ステージ（1マスに乗れる前提）への影響を先に説明する。
4. 以前からの課題（§5-7）から選んで対応。未 push の扱いを決める。
5. 第1回審査会（10/10）に向けた資料・動画の仕上げ。

---

## 7. 現在の完了条件（Definition of Done）

- Claude のフォルダで Debug / Develop / Release x64 ビルドが成功する（通常の出力先）。
- **回帰テスト6本が全件通過**。新しい検証には逆の期待値の確認（`EXPECT_FAIL`）を入れる。移動が絡む修正は `WALK` か `KEY` で実際に動かして確かめる。
- テストが落ちた時は、まず「今回の変更が原因か」を切り分ける（変更を stash して同じテストを流す）。環境要因なら報告に根拠を添える。
- 見た目の修正は、**直す前の症状を撮影で再現**し、直した後も撮影で確かめる（可能なら「修正を外すと症状が出る」ことも確かめる）。
- 新規 C++ ファイルは **UTF-8 BOM 付き・CRLF**。`sed -i` は改行を LF にするので、C++ には使わないか、使ったら CRLF に戻す。CP932 のファイルはバイト単位で編集する。`.vcxproj`（BOM なし）と `.vcxproj.filters`（BOM あり）の**両方**に登録する。
- 検証は**遠隔サーバを第一手段**にする。資料用の画面は `DEBUG_UI off` で撮る。
- 依頼者のフォルダを変えていない（取り込み・push は確認してから）。
- 見た目・操作感は依頼者の実機で OK をもらって完了。報告には必ず「実機確認」の手順を付ける。

---

## 8. リポジトリ外の成果物（審査会で使う）

| 場所 | 内容 |
|---|---|
| `C:\Users\kaito\Videos\Captures\編集済み\TPSBuildAction_紹介動画.mp4` | 紹介動画 A案（字幕あり）。同フォルダに B案（字幕なし）・字幕ファイル |
| `...\就職作品資料\就職作品資料説明_ver2.0関連\就職作品資料説明_ver2.4.pptx` | 就職作品の説明資料（16枚。4つのピラー） |
| 同フォルダ `TPSBuildAction_設計勉強資料.pptx` | 設計勉強資料（23枚。パス表記が古い） |

- 動画は **ffmpeg**（パスは `CLAUDE.md` §4.1）。Blender 5.2 がある（`C:\Program Files\Blender Foundation\Blender 5.2\blender.exe -b --python ...` で FBX の骨の長さ・頂点数を調べられる）。**Python と poppler は無い**。
