# 回帰テスト6本をまとめて流し、結果を1行ずつ出す(AI 用)。
# 例: powershell -File tools/run_all_tests.ps1 -Config Develop
param([string]$Config = "Develop")
$run = Join-Path $PSScriptRoot "run_test.ps1"
$layout = "tests/TutorialStageLayout.txt"
$suites = @(
    @{ Name = "DebugScript";          Args = @{ Mode = "debug";  TimeoutSec = 400 } },
    @{ Name = "TutorialScript";       Args = @{ Mode = "debug";  Script = "TutorialScript.txt"; Stage = "Tutorial"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 300 } },
    @{ Name = "TutorialPlaythrough";  Args = @{ Mode = "debug";  Script = "TutorialPlaythroughScript.txt"; Stage = "Tutorial"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 300 } },
    @{ Name = "PrototypeScript";      Args = @{ Mode = "debug";  Script = "PrototypeScript.txt"; Stage = "Prototype"; UseStageLayout = $true; TimeoutSec = 200 } },
    @{ Name = "TutorialEditorScript"; Args = @{ Mode = "editor"; Script = "TutorialEditorScript.txt"; UseStageLayout = $true; LayoutFile = $layout; TimeoutSec = 500 } },
    @{ Name = "EditorScript";         Args = @{ Mode = "editor"; TimeoutSec = 900 } }
)
foreach ($s in $suites) {
    $a = $s.Args
    $out = & $run -Config $Config @a
    $line = ($out | Select-String "^Line " | Select-Object -First 1)
    $st = ($out | Select-String "^Status " | Select-Object -First 1)
    $total = ($out | Select-String "^TOTAL:" | Select-Object -First 1)
    "{0,-22} {1} | {2} {3}" -f $s.Name, $line, $st, $total
}
