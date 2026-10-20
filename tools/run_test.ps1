# 自走検証を1本流す(AI 用。TPS_ENABLE_*_SCRIPT=1 で起動するので、依頼者のマウス・フォーカスは奪わない)。
# 例: powershell -File tools/run_test.ps1 -Mode debug -Config Develop -Script TutorialScript.txt -Stage Tutorial -UseStageLayout -LayoutFile tests/TutorialStageLayout.txt
# ルートはこのスクリプトの1つ上のフォルダ(= 実行した作業フォルダ)。
param(
    [ValidateSet("debug","editor")][string]$Mode = "debug",
    [string]$Config = "Develop",
    [string]$Script = "",
    [string]$Stage = "",
    [switch]$UseStageLayout,
    [int]$TimeoutSec = 400,
    [string]$LayoutFile = "",
    # LayoutFile(と同じ名前の .objects.txt)を debug_output へ写してから読む。Apply で保存するテスト用(元のファイルを書き換えない)。
    [switch]$WorkOnCopy,
    # クリア画面の「次のステージへ」を自動で決定する(TPS_AUTO_NEXT_STAGE=1)。チュートリアルを続けて進むテスト用。
    # Script / LayoutFile の %STAGE% は、続けて始まったステージの名前(Tutorial2 など)に置き換わる。
    [switch]$AutoNextStage
)
$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$exe = Join-Path $root "x64\$Config\TPSBuildAction.exe"
$statusName = if ($Mode -eq "debug") { "debug_script_status.txt" } else { "editor_script_status.txt" }
$status = Join-Path $root "debug_output\$statusName"
if (Test-Path $status) { Remove-Item $status -Force }
$selftest = Join-Path $root "debug_output\stage_editor_selftest.txt"
if ($Mode -eq "editor" -and (Test-Path $selftest)) { Remove-Item $selftest -Force }

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $exe
$psi.WorkingDirectory = $root
$psi.UseShellExecute = $false
foreach ($k in @("TPS_ENABLE_DEBUG_SCRIPT","TPS_ENABLE_EDITOR_SCRIPT","TPS_DEBUG_SCRIPT_FILE","TPS_EDITOR_SCRIPT_FILE","TPS_SCRIPT_USE_STAGE_LAYOUT","TPS_SCRIPT_LAYOUT_FILE","TPS_AUTO_NEXT_STAGE")) {
    if ($psi.EnvironmentVariables.ContainsKey($k)) { $psi.EnvironmentVariables.Remove($k) }
}
if ($AutoNextStage) { $psi.EnvironmentVariables["TPS_AUTO_NEXT_STAGE"] = "1" }
if ($Mode -eq "debug") {
    [IO.File]::WriteAllText((Join-Path $root "DebugBootScene.txt"), "GameScene")
    $psi.EnvironmentVariables["TPS_ENABLE_DEBUG_SCRIPT"] = "1"
    if ($Script) { $psi.EnvironmentVariables["TPS_DEBUG_SCRIPT_FILE"] = $Script }
} else {
    $psi.EnvironmentVariables["TPS_ENABLE_EDITOR_SCRIPT"] = "1"
    if ($Script) { $psi.EnvironmentVariables["TPS_EDITOR_SCRIPT_FILE"] = $Script }
}
if ($Stage) { [IO.File]::WriteAllText((Join-Path $root "DebugStage.txt"), $Stage) }
else { Remove-Item (Join-Path $root "DebugStage.txt") -Force -ErrorAction SilentlyContinue }   # 前の検証の残りで別のステージが開かないように
if ($WorkOnCopy -and $LayoutFile) {
    $workDir = Join-Path $root "debug_output"
    New-Item -ItemType Directory -Force $workDir | Out-Null
    $base = [IO.Path]::GetFileNameWithoutExtension($LayoutFile)
    $srcObjects = $LayoutFile -replace '\.txt$', '.objects.txt'
    Copy-Item (Join-Path $root $LayoutFile) (Join-Path $workDir "$base.work.txt") -Force
    Copy-Item (Join-Path $root $srcObjects) (Join-Path $workDir "$base.work.objects.txt") -Force
    Remove-Item (Join-Path $workDir "$base.work.hierarchy.txt") -Force -ErrorAction SilentlyContinue
    $LayoutFile = "debug_output/$base.work.txt"
}
if ($UseStageLayout) { $psi.EnvironmentVariables["TPS_SCRIPT_USE_STAGE_LAYOUT"] = "1" }
if ($LayoutFile) { $psi.EnvironmentVariables["TPS_SCRIPT_LAYOUT_FILE"] = $LayoutFile }

$p = [System.Diagnostics.Process]::Start($psi)
$sw = [Diagnostics.Stopwatch]::StartNew()
$done = $false
while ($sw.Elapsed.TotalSeconds -lt $TimeoutSec) {
    Start-Sleep -Milliseconds 1000
    if ($p.HasExited) { break }
    if (Test-Path $status) {
        $t = Get-Content $status -Raw -ErrorAction SilentlyContinue
        if ($t -match "Active 0") { $done = $true; Start-Sleep -Milliseconds 1500; break }
    }
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
if ($Mode -eq "debug") { Remove-Item (Join-Path $root "DebugBootScene.txt") -Force -ErrorAction SilentlyContinue }
if ($Stage) { Remove-Item (Join-Path $root "DebugStage.txt") -Force -ErrorAction SilentlyContinue }
"elapsed {0:N0}s done={1} exited={2}" -f $sw.Elapsed.TotalSeconds, $done, $p.HasExited
if (Test-Path $status) { Get-Content $status }
if ($Mode -eq "editor" -and (Test-Path $selftest)) { Get-Content $selftest | Select-String -Pattern "FAIL|TOTAL|Script:" }
