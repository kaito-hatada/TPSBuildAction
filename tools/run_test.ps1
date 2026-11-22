# 自走検証を1本流す(AI 用。TPS_ENABLE_*_SCRIPT=1 で起動するので、依頼者のマウス・フォーカスは奪わない)。
# 例: powershell -File tools/run_test.ps1 -Mode debug -Config Develop -Script tests/scripts/Flow/TutorialScript.txt -Stage Tutorial -UseStageLayout -LayoutFile tests/TutorialStageLayout.txt
# ルートはこのスクリプトの1つ上のフォルダ(= 実行した作業フォルダ)。
# 起動する Scene・開くステージ・書き出し先は環境変数で渡す(ファイルを書かない)ので、-OutDir を分ければ同時に何本も流せる(2026-11-16)。
param(
    [ValidateSet("debug","editor")][string]$Mode = "debug",
    [string]$Config = "Develop",
    [string]$Script = "",
    [string]$Stage = "",
    [switch]$UseStageLayout,
    [int]$TimeoutSec = 400,
    [string]$LayoutFile = "",
    # LayoutFile(と同じ名前の .objects.txt)を書き出し先へ写してから読む。Apply で保存するテスト用(元のファイルを書き換えない)。
    [switch]$WorkOnCopy,
    # クリア画面の「次のステージへ」を自動で決定する(TPS_AUTO_NEXT_STAGE=1)。チュートリアルを続けて進むテスト用。
    # Script / LayoutFile の %STAGE% は、続けて始まったステージの名前(Tutorial2 など)に置き換わる。
    [switch]$AutoNextStage,
    # 書き出し先(ルートからの相対)。スクリーンショット・状態ファイル・imgui.ini・テストが保存する設定はここへ書く。
    # 同時に流す時は1本ごとに別のフォルダにする(run_all_tests.ps1 は debug_output/run/<名前>)。
    [string]$OutDir = "debug_output",
    # ステージの倍率の確かめ(2026-11-22): "<グリッド>[,<壁の高さの割合>]" で、大きさの試しをオンにして始める(TPS_TEST_GRID)。
    [string]$Grid = ""
)
$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$exe = Join-Path $root "x64\$Config\TPSBuildAction.exe"
$outFull = Join-Path $root $OutDir
New-Item -ItemType Directory -Force $outFull | Out-Null
$statusName = if ($Mode -eq "debug") { "debug_script_status.txt" } else { "editor_script_status.txt" }
$status = Join-Path $outFull $statusName
if (Test-Path $status) { Remove-Item $status -Force }
$selftest = Join-Path $outFull "stage_editor_selftest.txt"
if ($Mode -eq "editor" -and (Test-Path $selftest)) { Remove-Item $selftest -Force }

$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $exe
$psi.WorkingDirectory = $root
$psi.UseShellExecute = $false
foreach ($k in @("TPS_ENABLE_DEBUG_SCRIPT","TPS_ENABLE_EDITOR_SCRIPT","TPS_DEBUG_SCRIPT_FILE","TPS_EDITOR_SCRIPT_FILE","TPS_SCRIPT_USE_STAGE_LAYOUT","TPS_SCRIPT_LAYOUT_FILE","TPS_AUTO_NEXT_STAGE","TPS_OUTPUT_DIR","TPS_BOOT_SCENE","TPS_DEBUG_STAGE","TPS_TEST_GRID")) {
    if ($psi.EnvironmentVariables.ContainsKey($k)) { $psi.EnvironmentVariables.Remove($k) }
}
$psi.EnvironmentVariables["TPS_OUTPUT_DIR"] = $OutDir
if ($AutoNextStage) { $psi.EnvironmentVariables["TPS_AUTO_NEXT_STAGE"] = "1" }
if ($Mode -eq "debug") {
    $psi.EnvironmentVariables["TPS_BOOT_SCENE"] = "GameScene"
    $psi.EnvironmentVariables["TPS_ENABLE_DEBUG_SCRIPT"] = "1"
    if ($Script) { $psi.EnvironmentVariables["TPS_DEBUG_SCRIPT_FILE"] = $Script }
} else {
    $psi.EnvironmentVariables["TPS_ENABLE_EDITOR_SCRIPT"] = "1"
    if ($Script) { $psi.EnvironmentVariables["TPS_EDITOR_SCRIPT_FILE"] = $Script }
}
# 開くステージ。指定が無い時は "-" を渡して、前の検証の残りの DebugStage.txt を読まないようにする。
$psi.EnvironmentVariables["TPS_DEBUG_STAGE"] = if ($Stage) { $Stage } else { "-" }
if ($WorkOnCopy -and $LayoutFile) {
    $base = [IO.Path]::GetFileNameWithoutExtension($LayoutFile)
    $srcObjects = $LayoutFile -replace '\.txt$', '.objects.txt'
    Copy-Item (Join-Path $root $LayoutFile) (Join-Path $outFull "$base.work.txt") -Force
    Copy-Item (Join-Path $root $srcObjects) (Join-Path $outFull "$base.work.objects.txt") -Force
    Remove-Item (Join-Path $outFull "$base.work.hierarchy.txt") -Force -ErrorAction SilentlyContinue
    $LayoutFile = "$OutDir/$base.work.txt"
}
if ($UseStageLayout) { $psi.EnvironmentVariables["TPS_SCRIPT_USE_STAGE_LAYOUT"] = "1" }
if ($LayoutFile) { $psi.EnvironmentVariables["TPS_SCRIPT_LAYOUT_FILE"] = $LayoutFile }
if ($Grid) { $psi.EnvironmentVariables["TPS_TEST_GRID"] = $Grid }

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
"elapsed {0:N0}s done={1} exited={2}" -f $sw.Elapsed.TotalSeconds, $done, $p.HasExited
if (Test-Path $status) { Get-Content $status }
if ($Mode -eq "editor" -and (Test-Path $selftest)) { Get-Content $selftest | Select-String -Pattern "FAIL|TOTAL|Script:" }
