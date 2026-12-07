# 回帰テスト(既存6本 + ステージ1の3本 + 3つに分けたチュートリアルの4本 + 迫る壁・編集・エディタの続けて進む流れ)をまとめて流し、結果を1行ずつ出す(AI 用)。
# どの変更でどれを流すかは docs/テスト一覧.md。
# 例: powershell -File tools/run_all_tests.ps1 -Config Develop            … 全部(push の前だけ)
#     powershell -File tools/run_all_tests.ps1 -Tags edit,lesson          … 分類で選ぶ(ふだんはこちら)
#     powershell -File tools/run_all_tests.ps1 -Only Lesson,EditReEdit    … 名前で選ぶ
#     powershell -File tools/run_all_tests.ps1 -List                      … 分類と名前を出すだけ
# 1本ごとの秒数を出し、debug_output/test_times.txt にも書く。
#     powershell -File tools/run_all_tests.ps1 -Parallel 3                 … 同時に3本流す(初めは2。空きメモリが MinFreeMB より少ない時は待つ)
#     書き出し先は1本ごとに debug_output/run/<名前>(スクリーンショットもそこ)。
param(
    [string]$Config = "Develop",
    [string[]]$Tags = @(),
    [string[]]$Only = @(),
    [switch]$List,
    # 同時に流す本数(2026-11-16。このPCはメモリが少ないので初めは2)。
    [int]$Parallel = 2,
    # 空きメモリがこれより少ない時は、次のテストを始めずに待つ(MB)。
    [int]$MinFreeMB = 1500,
    # ステージの倍率の確かめ(2026-11-22): 全部のテストを "<グリッド>[,<壁の高さの割合>]" で流す(run_test.ps1 の -Grid)。
    [string]$Grid = ""
)
# 分類: core=動き全般 / ground=足場・落下・段差 / build=建築 / edit=編集 / crusher=迫る壁 / lesson=やることリスト / ui=画面の表示 /
#       editor=ステージエディタ / flow=ステージの流れ / death=やられた時 / spike=とげ / turret=砲台 / pad=コントローラー / shinsa=審査会モード / t1,t2,t3,s1,tutorial,prototype=ステージ
$tagMap = @{
    DebugScript = 'core,ground,build,edit'; TutorialScript = 'tutorial,build,edit,crusher'; TutorialPlaythrough = 'tutorial,flow'
    PrototypeScript = 'prototype'; TutorialEditorScript = 'tutorial,editor'; EditorScript = 'editor,ground'
    Stage1Playthrough = 's1,flow,crusher,ground'; Stage1Answers = 's1,crusher,build,ground'; Stage1EditorScript = 's1,editor'; Stage1SavedReload = 's1,editor'
    Tutorial1Playthrough = 't1,flow,ground'; Tutorial2Playthrough = 't2,flow,lesson,ground'; Tutorial3Playthrough = 't3,flow,lesson,edit,ground'
    TutorialChain = 'flow,ui'; EditorChain = 'flow,editor,ui'
    CrusherRule = 'crusher,t2'; EditPattern = 'edit'; BuildWheel = 'build'; BuildHold = 'build'; CueHud = 'ui,t1'; DashGap = 'ground,t1'; FootEdge = 'ground,t1'; StairsJump = 'ground'; MoveSpeed = 'move,t1'; CrusherCheckpoint = 'crusher,t2'; DenyReason = 'build,edit,ui'; GuideArrow = 'ui,t1'
    CrusherHint = 'crusher,t2,ui'; EditReEdit = 'edit'; Lesson = 'lesson'; LessonCard = 'lesson,ui,t1'; LessonCardT2 = 'lesson,ui,t2'; LessonEdit = 'lesson,edit,t3'; ClearScreen = 'ui,flow'; CrusherBacks = 'crusher'; LessonEditor = 'lesson,editor'; EditorUnsaved = 'editor'; EditorPause = 'editor,pad,ui'; EditorLeave = 'editor,pad,ui'; EditorFreeBuild = 'editor,build'; EditorBuildingInspector = 'editor,build,root'; FortniteTrial = 'build,pad,editor'; JogAnim = 'move,anim,t1'; DashBuild = 'move,build,pad,t1'; BuildHoldPlace = 'build,pad,t1'; EditView = 'edit,pad,t1'; PerfFreeBuild = 'perf'; PerfTutorial1 = 'perf,t1'; BuildLimitFreeBuild = 'build'; WallHeightTrial = 'build,edit,root,editor'; EditToBuild = 'build,edit,pad'; AnimInterp = 'move,anim'; FootSlide = 'move,anim'; DashFeel = 'move'; UiScale = 'ui'; PauseStageSelect = 'ui,pad,t1'; DropShadow = 'ui,t1';EdgeLookDown = 'build,root'; EditedPieceAimed = 'build,edit'; SettingsTest = 'ui,pad'; StageScaleT1 = 'scale,t1'; StageScaleT2 = 'scale,t2'; StageScaleT3 = 'scale,t3'; StageScaleS1 = 'scale,s1'
    DeathSequence = 'death,ui,flow,t1'; RisingSpikes = 'spike,death,t1'; Turret = 'turret,death,build,edit,t1'; CrusherRide = 'crusher,ground,build,t1'; Pad = 'pad,ui,build,edit,t1'; Presentation = 'shinsa,ui,flow,death,t2'; CrusherSqueeze = 'crusher,death,t2'; CrusherOpening = 'crusher,death,t1'; DashWall = 'move,ground'; StairsWall = 'ground,build'; CollisionProbe = 'move,ground,build'; CrusherWallSqueeze = 'crusher,death,t2'; FloatNeighbor = 'edit,build'; BuildLimit = 'build,ui'; FloorHoleFall = 'ground,edit'; LedgeWalkOff = 'ground,move'; Tutorial2Gap = 't2,ground,lesson'; StairsStack = 'build,ground,t1'; StairsBehind = 'build,ground,t2'; RootLines = 'build,edit,root'; CrusherRespawnT1 = 'crusher,death,t1'; CrusherRespawnT2 = 'crusher,death,t2'; CrusherRespawnS1 = 'crusher,death,s1'
}
$run = Join-Path $PSScriptRoot "run_test.ps1"
$layout = "tests/TutorialStageLayout.txt"
$stage1 = "tests/Stage1Layout.txt"
$suites = @(
    @{ Name = "DebugScript";          Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/DebugScript.txt";  TimeoutSec = 400 } },
    @{ Name = "TutorialScript";       Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/TutorialScript.txt"; Stage = "Tutorial"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 300 } },
    @{ Name = "TutorialPlaythrough";  Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/TutorialPlaythroughScript.txt"; Stage = "Tutorial"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 300 } },
    @{ Name = "PrototypeScript";      Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/PrototypeScript.txt"; Stage = "Prototype"; UseStageLayout = $true; TimeoutSec = 200 } },
    @{ Name = "TutorialEditorScript"; Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/TutorialEditorScript.txt"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 500 } },
    @{ Name = "EditorScript";         Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorScript.txt"; TimeoutSec = 900 } },
    @{ Name = "Stage1Playthrough";    Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/Stage1PlaythroughScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = $stage1; TimeoutSec = 300 } },
    # ステージ1 の区間ごとの答えと抜け穴(docs/応用ステージ_仕様書.md)。
    @{ Name = "Stage1Answers";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/Stage1AnswersScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = $stage1; TimeoutSec = 300 } },
    # エディタで保存(写しへ) → その写しをゲームとして読み直す。この2本は続けて流す。
    @{ Name = "Stage1EditorScript";   Group = "Stage1Save"; Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/Stage1EditorScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = $stage1; WorkOnCopy = $true; TimeoutSec = 200 } },
    @{ Name = "Stage1SavedReload";    Group = "Stage1Save"; Args = @{ Mode = "debug";  Script = "tests/scripts/Editor/Stage1ReloadScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = "%OUT%/Stage1Layout.work.txt"; TimeoutSec = 200 } },
    # 3つに分けたチュートリアル(docs/チュートリアル3分割_仕様書.md)。通し3本と、1 → 2 → 3 → ステージ1 と続けて進む1本。
    @{ Name = "Tutorial1Playthrough"; Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/Tutorial1PlaythroughScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "Tutorial2Playthrough"; Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/Tutorial2PlaythroughScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "Tutorial3Playthrough"; Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/Tutorial3PlaythroughScript.txt"; Stage = "Tutorial3"; UseStageLayout = $true; LayoutFile = "tests/Tutorial3Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "TutorialChain";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/TutorialChain_%STAGE%.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/%STAGE%Layout.txt"; AutoNextStage = $true; TimeoutSec = 300 } },
    # 迫る壁の止め方(docs/迫る壁_止め方_仕様書.md)。
    @{ Name = "CrusherRule";          Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherRuleScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/CrusherRuleLayout.txt"; TimeoutSec = 300 } },
    # 編集の見直し(docs/編集の見直し_仕様書.md)。
    @{ Name = "EditPattern";          Args = @{ Mode = "debug";  Script = "tests/scripts/Edit/EditPatternScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 300 } },
    # エディタの Play でチュートリアルを続けて進む(1 → 2 → 3 → ステージ1)。
    @{ Name = "EditorChain";          Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorChain_%STAGE%.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/%STAGE%Layout.txt"; TimeoutSec = 300 } },
    # ホイールで建築の切り替え(docs/宙に浮く編集とホイール切り替え_仕様書.md §2)。宙に浮く編集は EditPattern の中。
    @{ Name = "BuildWheel";           Args = @{ Mode = "debug";  Script = "tests/scripts/Build/BuildWheelScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 200 } },
    # 左クリックの長押しで続けて建築する。
    @{ Name = "BuildHold";            Args = @{ Mode = "debug";  Script = "tests/scripts/Build/BuildHoldScript.txt"; TimeoutSec = 120 } },
    # 俯瞰カメラの間は操作の UI を出さない。
    @{ Name = "CueHud";               Args = @{ Mode = "debug";  Script = "tests/scripts/UI/CueHudScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 60 } },
    # ダッシュだけでは1マスの隙間を渡れない。
    @{ Name = "DashGap";              Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/DashGapScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    # 床の端に立てる広さ(足元の円)。
    @{ Name = "FootEdge";             Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/FootEdgeScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 60 } },
    # 階段へジャンプしても空中で止まらない。
    @{ Name = "StairsJump";           Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/StairsJumpScript.txt"; TimeoutSec = 60 } },
    # 横・後ろの速さの倍率と、キーを離した時の減速。
    @{ Name = "MoveSpeed";            Args = @{ Mode = "debug";  Script = "tests/scripts/Player/MoveSpeedScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 60 } },
    # 歩き・走りのアニメ(小走りのクリップ・足の運びを動く速さに合わせる。2026-11-17)。
    @{ Name = "JogAnim";              Args = @{ Mode = "debug";  Script = "tests/scripts/Player/JogAnimScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    # ダッシュ中は素手・ダッシュの入力(切り替え/押している間)・ダッシュ中のカメラの揺れ(2026-11-17)。
    @{ Name = "DashBuild";            Args = @{ Mode = "debug";  Script = "tests/scripts/Player/DashBuildScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    @{ Name = "BuildHoldPlace";       Args = @{ Mode = "debug";  Script = "tests/scripts/Build/BuildHoldPlaceScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    @{ Name = "BuildLimitFreeBuild";  Args = @{ Mode = "debug";  Script = "tests/scripts/Build/BuildLimitFreeBuildScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "WallHeightTrial";      Args = @{ Mode = "editor"; Script = "tests/scripts/Build/WallHeightTrialScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; WorkOnCopy = $true; TimeoutSec = 120 } },
    @{ Name = "EditToBuild";          Args = @{ Mode = "debug";  Script = "tests/scripts/Build/EditToBuildScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "AnimInterp";           Args = @{ Mode = "debug";  Script = "tests/scripts/Player/AnimInterpScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "FootSlide";            Args = @{ Mode = "debug";  Script = "tests/scripts/Player/FootSlideScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 180 } },
    @{ Name = "DashFeel";             Args = @{ Mode = "debug";  Script = "tests/scripts/Player/DashFeelScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 90 } },
    @{ Name = "UiScale";              Args = @{ Mode = "debug";  Script = "tests/scripts/UI/UiScaleScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "PauseStageSelect";     Args = @{ Mode = "debug";  Script = "tests/scripts/UI/PauseStageSelectScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    # 落下地点の丸い影(課題用・一時的。課題を出したらこの行ごと消す)
    @{ Name = "DropShadow";           Args = @{ Mode = "debug";  Script = "tests/scripts/UI/DropShadowScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    @{ Name = "StairsAim";            Args = @{ Mode = "debug";  Script = "tests/scripts/Build/StairsAimScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "EditThroughHole";      Args = @{ Mode = "debug";  Script = "tests/scripts/Edit/EditThroughHoleScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "EditTallHole";         Args = @{ Mode = "debug";  Script = "tests/scripts/Edit/EditTallHoleScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "PlacementPoints";      Args = @{ Mode = "debug";  Script = "tests/scripts/Build/PlacementPointsScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "AimSlot";              Args = @{ Mode = "debug";  Script = "tests/scripts/Build/AimSlotScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "EditedPieceAimed";     Args = @{ Mode = "debug";  Script = "tests/scripts/Build/EditedPieceAimedScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "EdgeLookDown";         Args = @{ Mode = "debug";  Script = "tests/scripts/Build/EdgeLookDownScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "SettingsTest";         Args = @{ Mode = "debug";  Script = "tests/scripts/UI/SettingsTestScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 120 } },
    @{ Name = "StageScaleT1";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/StageScaleScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "StageScaleT2";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/StageScaleScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "StageScaleT3";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/StageScaleScript.txt"; Stage = "Tutorial3"; UseStageLayout = $true; LayoutFile = "tests/Tutorial3Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "StageScaleS1";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/StageScaleScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = "tests/Stage1Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "EditView";             Args = @{ Mode = "debug";  Script = "tests/scripts/Edit/EditViewScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    @{ Name = "PerfFreeBuild";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/PerfFreeBuildScript.txt"; Stage = "FreeBuild"; TimeoutSec = 150 } },
    @{ Name = "PerfTutorial1";        Args = @{ Mode = "debug";  Script = "tests/scripts/Flow/PerfStageScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    # 迫る壁の中ではチェックポイントを更新しない。
    @{ Name = "CrusherCheckpoint";    Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherCheckpointScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 90 } },
    # できない理由を返す・ゴールの方向の矢印の強調(docs/できない理由とゴール矢印_仕様書.md)。
    @{ Name = "DenyReason";           Args = @{ Mode = "debug";  Script = "tests/scripts/Build/DenyReasonScript.txt"; TimeoutSec = 200 } },
    @{ Name = "GuideArrow";           Args = @{ Mode = "debug";  Script = "tests/scripts/UI/GuideArrowScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 200 } },
    # 迫る壁の見本の伝え方・迫る壁B を1枚に(docs/迫る壁の見本と1枚化_仕様書.md)。
    @{ Name = "CrusherHint";          Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherHintScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 200 } },
    # 編集の直し(docs/練習場と編集の直し_仕様書.md §2)。
    @{ Name = "EditReEdit";           Args = @{ Mode = "debug";  Script = "tests/scripts/Edit/EditReEditScript.txt"; TimeoutSec = 200 } },
    # 練習のやることリスト・目印・札の点滅(docs/練習場と編集の直し_仕様書.md §3)。
    @{ Name = "LessonEdit";           Args = @{ Mode = "debug";  Script = "tests/scripts/UI/LessonEditScript.txt"; Stage = "Tutorial3"; UseStageLayout = $true; LayoutFile = "tests/Tutorial3Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "Lesson";               Args = @{ Mode = "debug";  Script = "tests/scripts/UI/LessonScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 200 } },
    # 練習の説明の札と、入力を絞る(2026-11-26。第2回審査会の指摘「1つずつフォーカスし、決定で次へ。その間は入力を絞る」)。
    @{ Name = "LessonCard";           Args = @{ Mode = "debug";  Script = "tests/scripts/UI/LessonCardScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 120 } },
    @{ Name = "LessonCardT2";         Args = @{ Mode = "debug";  Script = "tests/scripts/UI/LessonCardT2Script.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 120 } },
    # 迫る壁が最後まで伸びても板の後ろに入れない(板の奥の面は動かない。ステージ1・チュートリアル1 は通しの台本の頭で同じ確かめ)。
    # クリア画面(ゲーム画面の上に重ねる)とフェード(docs/クリア画面とフェード_仕様書.md)。
    @{ Name = "ClearScreen";          Args = @{ Mode = "debug";  Script = "tests/scripts/UI/ClearScreenScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "CrusherBacks";         Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherBacksScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "LessonEditor";         Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/LessonEditorScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; WorkOnCopy = $true; TimeoutSec = 200 } },
    # エディタの未保存の判定と、Apply To Stage で設定値もまとめて保存する。
    @{ Name = "EditorUnsaved";        Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorUnsavedScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; WorkOnCopy = $true; TimeoutSec = 60 } },
    @{ Name = "EditorPause";          Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorPauseScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; WorkOnCopy = $true; TimeoutSec = 90 } },
    @{ Name = "EditorLeave";          Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorLeaveScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; WorkOnCopy = $true; TimeoutSec = 90 } },
    # エディタの Play のフリービルドで、地面の上に壁・床・階段を建てられる(地面のあるステージはエディタでも地面を支えにする)。
    @{ Name = "EditorBuildingInspector"; Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorBuildingInspectorScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; WorkOnCopy = $true; TimeoutSec = 90 } },
    @{ Name = "EditorFreeBuild";      Args = @{ Mode = "editor"; Script = "tests/scripts/Editor/EditorFreeBuildScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; WorkOnCopy = $true; TimeoutSec = 90 } },
    # Fortnite 寄せ(試し)の切り替え(大きさと速さ・床を1マス先・コントローラーですぐ置く)。
    @{ Name = "FortniteTrial";        Args = @{ Mode = "editor"; Script = "tests/scripts/Build/FortniteTrialScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; WorkOnCopy = $true; TimeoutSec = 90 } },
    # やられた時の共通の演出(止まる → 跳ねて落ちる → 丸く閉じる → 復活して丸く開く)と、ゲームオーバー画面。
    @{ Name = "DeathSequence";        Args = @{ Mode = "debug";  Script = "tests/scripts/Player/DeathSequenceScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 90 } },
    # 上がるとげ(docs/動く壁と上がるとげ_仕様書.md §2)。予告ではやられない・上がるとやられる・床の下で止まる・復活直後は無敵。
    @{ Name = "RisingSpikes";         Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/RisingSpikesScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 120 } },
    # 砲台(docs/砲台_仕様書.md)。決まった間隔で撃つ・当たるとやられる・壁で止まり3発で壊れる・印の無いステージの壁は壊れない・床の穴だけ抜ける。
    @{ Name = "Turret";               Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/TurretScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    # 動く壁に乗る(docs/動く壁に乗る_仕様書.md)。板の上に立てる・押されない・引っ込むと落ちる・上には置けない・壊せるステージの壁。
    @{ Name = "CrusherRide";          Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherRideScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    # コントローラー(docs/コントローラー対応_仕様書.md §6.1)。読み取った値を台本で差し替えて、割り当て・デッドゾーン・建築・編集・ポーズ・設定を確かめる。
    @{ Name = "Pad";                  Args = @{ Mode = "debug";  Script = "tests/scripts/Player/PadScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "Presentation";         Args = @{ Mode = "debug";  Script = "tests/scripts/UI/PresentationScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 200 } },
    @{ Name = "CrusherSqueeze";       Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherSqueezeScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "CrusherOpening";       Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherOpeningScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "DashWall";             Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/DashWallScript.txt"; TimeoutSec = 90 } },
    @{ Name = "StairsWall";           Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/StairsWallScript.txt"; TimeoutSec = 90 } },
    @{ Name = "CrusherWallSqueeze";   Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherWallSqueezeScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 120 } },
    @{ Name = "FloatNeighbor";        Args = @{ Mode = "debug";  Script = "tests/scripts/Edit/FloatNeighborScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "BuildLimit";           Args = @{ Mode = "debug";  Script = "tests/scripts/Build/BuildLimitScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "FloorHoleFall";        Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/FloorHoleFallScript.txt"; Stage = "Tutorial3"; UseStageLayout = $true; LayoutFile = "tests/Tutorial3Layout.txt"; TimeoutSec = 90 } },
    @{ Name = "LedgeWalkOff";         Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/LedgeWalkOffScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 60 } },
    @{ Name = "Tutorial2Gap";         Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/Tutorial2GapScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 90 } },
    @{ Name = "StairsStack";          Args = @{ Mode = "debug";  Script = "tests/scripts/Build/StairsStackScript.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "RootLines";            Args = @{ Mode = "debug";  Script = "tests/scripts/Build/RootLinesScript.txt"; Stage = "FreeBuild"; UseStageLayout = $true; TimeoutSec = 150 } },
    @{ Name = "StairsBehind";         Args = @{ Mode = "debug";  Script = "tests/scripts/Build/StairsBehindScript.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 150 } },
    @{ Name = "CrusherRespawnT1";     Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherRespawnT1Script.txt"; Stage = "Tutorial1"; UseStageLayout = $true; LayoutFile = "tests/Tutorial1Layout.txt"; TimeoutSec = 180 } },
    @{ Name = "CrusherRespawnT2";     Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherRespawnT2Script.txt"; Stage = "Tutorial2"; UseStageLayout = $true; LayoutFile = "tests/Tutorial2Layout.txt"; TimeoutSec = 180 } },
    @{ Name = "CrusherRespawnS1";     Args = @{ Mode = "debug";  Script = "tests/scripts/Gimmick/CrusherRespawnS1Script.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = "tests/Stage1Layout.txt"; TimeoutSec = 240 } },
    @{ Name = "CollisionProbe";       Args = @{ Mode = "debug";  Script = "tests/scripts/Collision/CollisionProbeScript.txt"; TimeoutSec = 120 } }
)
# 「-Tags a,b」は PowerShell の外から呼ぶと1つの文字列で届くので、ここで分ける。
$wantTags = @($Tags | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$wantNames = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
# 台本のフォルダ(tests/scripts/<分類>/)の名前も分類にする(-Tags player / collision / build / edit / gimmick / ui / editor / flow)。
function Get-SuiteFolder($s) { if ("$($s.Args.Script)" -match 'tests/scripts/([^/]+)/') { $Matches[1] } else { "" } }
function Get-SuiteTags($s) { @("$($tagMap[$s.Name])" -split ',') + @((Get-SuiteFolder $s).ToLower()) | Where-Object { $_ } }
if ($List) {
    foreach ($s in $suites) { "{0,-10} {1,-22} {2}" -f (Get-SuiteFolder $s), $s.Name, $tagMap[$s.Name] }
    return
}
$root = Split-Path -Parent $PSScriptRoot
# 前の検証の残り(昔の流し方はプロジェクトの直下にファイルを書いていた)。今は環境変数で渡すので読まないが、念のため消す。
Remove-Item (Join-Path $root "DebugBootScene.txt"), (Join-Path $root "DebugStage.txt") -Force -ErrorAction SilentlyContinue

# 流すテストを「組」にまとめる(Group が同じ物は同じ書き出し先で、順番に流す)。
$jobs = New-Object System.Collections.Generic.List[object]
$groupIndex = @{}
foreach ($s in $suites) {
    if ($wantTags.Count -gt 0 -or $wantNames.Count -gt 0) {
        $suiteTags = Get-SuiteTags $s
        $hit = ($wantNames -contains $s.Name) -or (@($wantTags | Where-Object { $suiteTags -contains $_ }).Count -gt 0)
        if (-not $hit) { continue }
    }
    $key = if ($s.Group) { $s.Group } else { $s.Name }
    if (-not $groupIndex.ContainsKey($key)) {
        $groupIndex[$key] = $jobs.Count
        $jobs.Add(@{ Key = $key; Suites = (New-Object System.Collections.Generic.List[object]) })
    }
    $jobs[$groupIndex[$key]].Suites.Add($s)
}

# 前に測った秒数(debug_output/test_times.txt)で、長い組から先に流す(最後に長い1本だけ残らないように)。
$timesPath = Join-Path $root "debug_output\test_times.txt"
$prevTimes = @{}
if (Test-Path $timesPath) {
    foreach ($l in Get-Content $timesPath) { if ($l -match '^\s*(\d+)\s+(\S+)') { $prevTimes[$Matches[2]] = [int]$Matches[1] } }
}
foreach ($j in $jobs) { $j.Est = ($j.Suites | ForEach-Object { if ($prevTimes.ContainsKey($_.Name)) { $prevTimes[$_.Name] } else { 60 } } | Measure-Object -Sum).Sum }
$queue = New-Object System.Collections.Generic.Queue[object]
foreach ($j in ($jobs | Sort-Object { -$_.Est })) { $queue.Enqueue($j) }

# 1つの組を流す(バックグラウンドの PowerShell の中で動く)。
$runGroup = {
    param($run, $config, $root, $outDir, $suiteJson, $grid)
    Set-Location $root
    $outFull = Join-Path $root $outDir
    if (Test-Path $outFull) { Remove-Item $outFull -Recurse -Force -ErrorAction SilentlyContinue }
    # 組のテストは JSON で受け取る(Start-Job に List や入れ子の Hashtable をそのまま渡すと型の変換で落ちるため)。
    $parsed = ConvertFrom-Json $suiteJson   # PowerShell 5.1 はパイプで配列を1つの物として渡すので、foreach で開く
    foreach ($s in $parsed) {
        $a = @{}
        foreach ($p in $s.Args.psobject.Properties) { $a[$p.Name] = $p.Value }
        if ($a.ContainsKey('LayoutFile')) { $a['LayoutFile'] = $a['LayoutFile'].Replace('%OUT%', $outDir) }
        $watch = [Diagnostics.Stopwatch]::StartNew()
        if ($grid) { $a["Grid"] = $grid }
        $out = & $run -Config $config -OutDir $outDir @a
        $seconds = [int]$watch.Elapsed.TotalSeconds
        $line = ($out | Select-String "^Line " | Select-Object -First 1)
        $st = ($out | Select-String "^Status " | Select-Object -First 1)
        $total = ($out | Select-String "^TOTAL:" | Select-Object -First 1)
        # 台本が最後まで進み、エディタの自己テストに失敗が無い(「0 FAIL」は成功)時だけ OK。
        $ok = ("$st" -match "Status Finished") -and -not ("$total" -match '/\s*[1-9]\d*\s+FAIL') -and -not (@($out | Select-String "FAIL \(").Count -gt 0)
        [pscustomobject]@{ Name = $s.Name; Seconds = $seconds; Ok = $ok; Text = ("{0,-22} {1,4}s {2} {3} | {4} {5}" -f $s.Name, $seconds, $(if ($ok) { "OK" } else { "NG" }), $line, $st, $total) }
    }
}

$parallelCount = [Math]::Max(1, $Parallel)
$running = @()
$results = New-Object System.Collections.Generic.List[object]
$minFreeMB = [int]::MaxValue
$maxRunning = 0
$allWatch = [Diagnostics.Stopwatch]::StartNew()
while ($queue.Count -gt 0 -or $running.Count -gt 0) {
    $freeMB = [int]((Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1024)
    $minFreeMB = [Math]::Min($minFreeMB, $freeMB)
    # 空きメモリが MinFreeMB より少ない時は、次を始めずに待つ(1本も動いていない時は始める)。
    if ($queue.Count -gt 0 -and $running.Count -lt $parallelCount -and ($running.Count -eq 0 -or $freeMB -ge $MinFreeMB)) {
        $j = $queue.Dequeue()
        $outDir = "debug_output/run/$($j.Key)"
        $suiteJson = ConvertTo-Json -Depth 6 -Compress -InputObject @($j.Suites | ForEach-Object { @{ Name = $_.Name; Args = $_.Args } })
        $job = Start-Job -ScriptBlock $runGroup -ArgumentList $run, $Config, $root, $outDir, $suiteJson, $Grid
        $running += $job
        $maxRunning = [Math]::Max($maxRunning, $running.Count)
        Start-Sleep -Milliseconds 1500   # 起動の重なり(読み込みが一番重い)を少しずらす
        continue
    }
    $stillRunning = @()
    foreach ($job in $running) {
        if ($job.State -eq 'Running') { $stillRunning += $job; continue }
        foreach ($r in @(Receive-Job $job -Wait)) { if ($r -and $r.Name) { $results.Add($r); $r.Text } }
        Remove-Job $job -Force
    }
    $running = $stillRunning
    Start-Sleep -Milliseconds 1000
}
$ng = @($results | Where-Object { -not $_.Ok })
"TOTAL {0} tests, {1:N1} min, NG {2}, parallel {3} (max {4}), min free {5} MB" -f $results.Count, $allWatch.Elapsed.TotalMinutes, $ng.Count, $parallelCount, $maxRunning, $minFreeMB
if ($ng.Count -gt 0) { "NG: " + (($ng | ForEach-Object { $_.Name }) -join ', ') }
# 秒数は1本ずつ流した時と同じ書式で書く(今回流さなかった物は前の値を残す)。
foreach ($r in $results) { $prevTimes[$r.Name] = $r.Seconds }
$lines = @($prevTimes.Keys | ForEach-Object { "{0,5} {1}" -f $prevTimes[$_], $_ } | Sort-Object -Descending)
New-Item -ItemType Directory -Force (Split-Path $timesPath) | Out-Null
[IO.File]::WriteAllLines($timesPath, [string[]]$lines)
