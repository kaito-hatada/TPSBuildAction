# チュートリアル3 の通路を3マス幅に広げる(2026-10-30 依頼者指定)。1回だけ当てる道具。
# 例: powershell -File tools/build_t3_width3.ps1 -Layout Tutorial3Layout.txt
#   1マス幅(行33 = z 2880〜2970)の床と、通路を横切る壁を両隣の行(z 2835 / z 3015)へ灰色で写す。
#   木目の壁・床は行33 の1枚のまま。沿った壁は z 2880 / z 2970 の線から z 2790 / z 3060 の線へ動かす。
param(
    [Parameter(Mandatory = $true)][string]$Layout
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Layout)) { $Layout = Join-Path $root $Layout }
$inv = [Globalization.CultureInfo]::InvariantCulture

$lines = [IO.File]::ReadAllLines($Layout, [Text.Encoding]::UTF8)
if ($lines | Where-Object { $_ -match '^1 1125 359 2835 ' }) {
    Write-Output "already applied: $Layout"
    exit 0
}
$out = New-Object System.Collections.Generic.List[string]
foreach ($line in $lines) {
    $t = $line.Trim() -split '\s+'
    if ($t.Count -lt 8 -or ($t -contains 'RESPAWNZONE')) { $out.Add($line); continue }
    $type = [int]$t[0]
    $z = [double]::Parse($t[3], $inv)
    $yaw = [int]$t[7]
    if ($type -eq 0 -and ($yaw % 2) -eq 0) {
        # 沿った壁は外へ1マス動かす
        $t[3] = if ($z -lt 2925) { '2790' } else { '3060' }
        $out.Add($t -join ' ')
        continue
    }
    $out.Add($line)
    # 両隣の行へ写す(灰色)。木目の印は写さない。
    $plain = @($t | Select-Object -First 8)
    foreach ($delta in -90, 90) {
        $copy = $plain.Clone()
        $copy[3] = ($z + $delta).ToString($inv)
        $out.Add($copy -join ' ')
    }
}
[IO.File]::WriteAllLines($Layout, $out, (New-Object Text.UTF8Encoding $false))
Write-Output "OK $Layout lines=$($out.Count)"
