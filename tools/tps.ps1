# 遠隔検証サーバ(TCP)へコマンドを送るクライアント。仕様: docs/TCP検証サーバ_実装仕様書.md
# 例:
#   powershell -File tools/tps.ps1 -Start -Config Develop -Stage Tutorial
#   powershell -File tools/tps.ps1 "GET POS"
#   powershell -File tools/tps.ps1 -File commands.txt
#   powershell -File tools/tps.ps1 "QUIT" -StopGame
[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(Position = 0, ValueFromRemainingArguments = $true)][string[]]$Commands,
    [string]$File = "",
    [int]$Port = 50501,
    [int]$TimeoutSec = 70,
    [switch]$Start,
    [string]$Config = "Develop",
    [string]$Stage = "",
    [switch]$UseStageLayout,
    [string]$LayoutFile = "",
    [switch]$StopGame
)
$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

function Test-Port([int]$p) {
    try {
        $c = New-Object System.Net.Sockets.TcpClient
        $c.Connect("127.0.0.1", $p)
        $c.Close()
        return $true
    } catch { return $false }
}

if ($Start) {
    if (-not (Test-Port $Port)) {
        $exe = Join-Path $root "x64\$Config\TPSBuildAction.exe"
        if (-not (Test-Path $exe)) { Write-Output "NG no_exe $exe"; exit 1 }
        [IO.File]::WriteAllText((Join-Path $root "DebugBootScene.txt"), "GameScene")
        if ($Stage) { [IO.File]::WriteAllText((Join-Path $root "DebugStage.txt"), $Stage) }
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = $exe
        $psi.WorkingDirectory = $root
        $psi.UseShellExecute = $false
        # DebugScript.txt は読ませない(遠隔コマンドだけで動かす)。
        $psi.EnvironmentVariables["TPS_ENABLE_REMOTE"] = "1"
        $psi.EnvironmentVariables["TPS_ENABLE_DEBUG_SCRIPT"] = "1"
        $psi.EnvironmentVariables["TPS_DEBUG_SCRIPT_FILE"] = "tools/EmptyScript.txt"
        $psi.EnvironmentVariables["TPS_REMOTE_PORT"] = "$Port"
        if ($UseStageLayout) { $psi.EnvironmentVariables["TPS_SCRIPT_USE_STAGE_LAYOUT"] = "1" }
        if ($LayoutFile) { $psi.EnvironmentVariables["TPS_SCRIPT_LAYOUT_FILE"] = $LayoutFile }
        [System.Diagnostics.Process]::Start($psi) | Out-Null
    }
    $waited = 0
    while (-not (Test-Port $Port) -and $waited -lt 120) {
        Start-Sleep -Milliseconds 500
        $waited++
    }
    if (-not (Test-Port $Port)) { Write-Output "NG not_listening"; exit 1 }
}

$lines = @()
if ($File) { $lines += (Get-Content $File | Where-Object { $_.Trim() -ne "" -and -not $_.StartsWith("#") }) }
if ($Commands) { $lines += $Commands }
if ($lines.Count -eq 0) { Write-Output "OK listening=$(Test-Port $Port)"; exit 0 }

$client = New-Object System.Net.Sockets.TcpClient
try { $client.Connect("127.0.0.1", $Port) } catch { Write-Output "NG connect_failed"; exit 1 }
$client.ReceiveTimeout = $TimeoutSec * 1000
$stream = $client.GetStream()
$writer = New-Object System.IO.StreamWriter($stream)
$writer.AutoFlush = $true
$reader = New-Object System.IO.StreamReader($stream)

$failed = 0
foreach ($line in $lines) {
    $writer.WriteLine($line)
    try { $reply = $reader.ReadLine() } catch { $reply = "NG timeout" }
    if ($null -eq $reply) { $reply = "NG closed" }
    Write-Output ("{0} -> {1}" -f $line, $reply)
    if ($reply.StartsWith("NG")) { $failed++ }
    if ($line.Trim().ToUpper() -eq "QUIT") { break }
}

$client.Close()
if ($StopGame) {
    Get-Process TPSBuildAction -ErrorAction SilentlyContinue | Stop-Process -Force
}
if ($failed -gt 0) { exit 1 }
exit 0
