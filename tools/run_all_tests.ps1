# 回帰テスト(既存6本 + ステージ1の3本)をまとめて流し、結果を1行ずつ出す(AI 用)。
# 例: powershell -File tools/run_all_tests.ps1 -Config Develop
param([string]$Config = "Develop")
$run = Join-Path $PSScriptRoot "run_test.ps1"
$layout = "tests/TutorialStageLayout.txt"
$stage1 = "tests/Stage1Layout.txt"
$suites = @(
    @{ Name = "DebugScript";          Args = @{ Mode = "debug";  TimeoutSec = 400 } },
    @{ Name = "TutorialScript";       Args = @{ Mode = "debug";  Script = "TutorialScript.txt"; Stage = "Tutorial"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 300 } },
    @{ Name = "TutorialPlaythrough";  Args = @{ Mode = "debug";  Script = "TutorialPlaythroughScript.txt"; Stage = "Tutorial"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 300 } },
    @{ Name = "PrototypeScript";      Args = @{ Mode = "debug";  Script = "PrototypeScript.txt"; Stage = "Prototype"; UseStageLayout = $true; TimeoutSec = 200 } },
    @{ Name = "TutorialEditorScript"; Args = @{ Mode = "editor"; Script = "TutorialEditorScript.txt"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 500 } },
    @{ Name = "EditorScript";         Args = @{ Mode = "editor"; TimeoutSec = 900 } },
    @{ Name = "Stage1Playthrough";    Args = @{ Mode = "debug";  Script = "Stage1PlaythroughScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = $stage1; TimeoutSec = 200 } },
    # エディタで保存(写しへ) → その写しをゲームとして読み直す。この2本は続けて流す。
    @{ Name = "Stage1EditorScript";   Args = @{ Mode = "editor"; Script = "Stage1EditorScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = $stage1; WorkOnCopy = $true; TimeoutSec = 200 } },
    @{ Name = "Stage1SavedReload";    Args = @{ Mode = "debug";  Script = "Stage1ReloadScript.txt"; Stage = "Stage1"; UseStageLayout = $true; LayoutFile = "debug_output/Stage1Layout.work.txt"; TimeoutSec = 200 } }
)
foreach ($s in $suites) {
    $a = $s.Args
    $out = & $run -Config $Config @a
    $line = ($out | Select-String "^Line " | Select-Object -First 1)
    $st = ($out | Select-String "^Status " | Select-Object -First 1)
    $total = ($out | Select-String "^TOTAL:" | Select-Object -First 1)
    "{0,-22} {1} | {2} {3}" -f $s.Name, $line, $st, $total
}
