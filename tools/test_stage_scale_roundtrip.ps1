# ステージの倍率: エディタで保存してもファイルの数がずれないかを、いろいろなグリッドで確かめる(2026-11-22)。
# docs/第3回審査会/ステージの倍率.md
# 1ステージ × 1グリッドごとに、エディタでレイアウトの写しを開き、壁1枚・とげ床1つを足して Apply To Stage する
# (tests/scripts/Editor/EditorScaleRoundTripScript.txt)。保存したファイルを比べる:
#  ・配置: 元のファイルの行が全部そのまま残り、増えたのは2行だけ(壁と、移動の丸めだけで動かした床。床の x・z は 10 の倍数)。
#  ・objects: グリッド 90 で保存した物と、足したとげ床の行(SPIKES)のほかは全部同じ。
# 使い方: powershell -NoProfile -ExecutionPolicy Bypass -File tools/test_stage_scale_roundtrip.ps1 [-Stages Tutorial1,Stage1] [-Grids "114","153,0.75"]
param(
    [string[]]$Stages = @("Tutorial1", "Tutorial2", "Tutorial3", "Stage1"),
    [string[]]$Grids = @("114", "153,0.75", "114,0.75", "300,0.5")
)
$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$script = "tests/scripts/Editor/EditorScaleRoundTripScript.txt"
$ng = 0

function Read-Lines([string]$path) {
    return @([IO.File]::ReadAllLines($path) | Where-Object { $_.Trim() -ne "" })
}

# 多重集合の差(a にあって b に無い行)。
function Get-Missing([string[]]$a, [string[]]$b) {
    $count = @{}
    foreach ($line in $b) { if ($count.ContainsKey($line)) { $count[$line]++ } else { $count[$line] = 1 } }
    $missing = New-Object System.Collections.Generic.List[string]
    foreach ($line in $a) {
        if ($count.ContainsKey($line) -and $count[$line] -gt 0) { $count[$line]-- } else { $missing.Add($line) }
    }
    return ,$missing
}

function Invoke-RoundTrip([string]$stage, [string]$grid) {
    $tag = if ($grid) { $grid -replace '[,\.]', '_' } else { "90" }
    $outDir = "debug_output/run/scale_rt_${stage}_$tag"
    $layout = "tests/${stage}Layout.txt"
    $runArgs = @{ Mode = "editor"; Script = $script; Stage = $stage; UseStageLayout = $true; LayoutFile = $layout; WorkOnCopy = $true; TimeoutSec = 120; OutDir = $outDir }
    if ($grid) { $runArgs.Grid = $grid }
    $log = & (Join-Path $PSScriptRoot "run_test.ps1") @runArgs
    $full = Join-Path $root $outDir
    $selftest = Join-Path $full "stage_editor_selftest.txt"
    $failLines = @()
    if (Test-Path $selftest) { $failLines = @(Get-Content $selftest | Select-String -SimpleMatch -Pattern "FAIL (") }
    $finished = ($log -join "`n") -match "Active 0"
    return [pscustomobject]@{
        Ok = ($finished -and $failLines.Count -eq 0)
        Detail = if (-not $finished) { "did not finish" } elseif ($failLines.Count) { ($failLines | Select-Object -First 2) -join " / " } else { "" }
        Layout = Join-Path $full "${stage}Layout.work.txt"
        Objects = Join-Path $full "${stage}Layout.work.objects.txt"
    }
}

foreach ($stage in $Stages) {
    $original = Read-Lines (Join-Path $root "tests/${stage}Layout.txt")
    $base = Invoke-RoundTrip $stage ""
    if (-not $base.Ok) { "NG {0,-10} grid 90: {1}" -f $stage, $base.Detail; $ng++; continue }
    $baseObjects = Read-Lines $base.Objects
    foreach ($grid in @("") + $Grids) {
        $r = if ($grid) { Invoke-RoundTrip $stage $grid } else { $base }
        $label = if ($grid) { $grid } else { "90" }
        if (-not $r.Ok) { "NG {0,-10} grid {1}: {2}" -f $stage, $label, $r.Detail; $ng++; continue }
        $saved = Read-Lines $r.Layout
        $lost = Get-Missing $original $saved
        $added = Get-Missing $saved $original
        $objects = Read-Lines $r.Objects
        $objLost = @((Get-Missing $baseObjects $objects) | Where-Object { -not $_.StartsWith("SPIKES") })
        $objAdded = @((Get-Missing $objects $baseObjects) | Where-Object { -not $_.StartsWith("SPIKES") })
        $problems = @()
        if ($lost.Count -ne 0) { $problems += "layout lost $($lost.Count) e.g. [$($lost[0])]" }
        if ($added.Count -ne 2) { $problems += "layout added $($added.Count) (want 2)" + $(if ($added.Count) { " e.g. [$($added[0])]" } else { "" }) }
        # 足した床は移動の丸め(10)だけで動かしたので、ファイルの x・z は 10 の倍数(2026-12-11。倍率を掛けた幅で丸める)。
        foreach ($line in $added) {
            $f = $line -split '\s+'
            if ($f[0] -eq "1") {
                foreach ($v in @([double]$f[1], [double]$f[3])) {
                    if ([math]::Abs($v / 10 - [math]::Round($v / 10)) -gt 0.001) { $problems += "added floor is off the move snap (10) [$line]"; break }
                }
            }
        }
        # 足した壁は、ファイルではグリッド 90 の壁(幅 90・高さ 90・高さの中心が 45 + 90×段)になっている(壁の高さの試しでも)。
        foreach ($line in $added) {
            $f = $line -split '\s+'
            if ($f[0] -eq "0") {
                $y = [double]$f[2]; $sx = [double]$f[4]; $sy = [double]$f[5]
                $levelOk = [math]::Abs((($y - 45) / 90) - [math]::Round(($y - 45) / 90)) -lt 0.01
                if ([math]::Abs($sx - 90) -gt 0.01 -or [math]::Abs($sy - 90) -gt 0.01 -or -not $levelOk) { $problems += "added wall is not a grid-90 wall [$line]" }
            }
        }
        if ($objLost.Count -ne 0) { $problems += "objects lost $($objLost.Count) e.g. [$($objLost[0])]" }
        if ($objAdded.Count -ne 0) { $problems += "objects added $($objAdded.Count) e.g. [$($objAdded[0])]" }
        if ($problems.Count) { "NG {0,-10} grid {1}: {2}" -f $stage, $label, ($problems -join "; "); $ng++ }
        else { "OK {0,-10} grid {1}: layout {2} lines kept (+2), objects same as grid 90" -f $stage, $label, $original.Count }
    }
}
"TOTAL NG $ng"
if ($ng) { exit 1 }
