# チュートリアル3 を1マス幅の一直線にする(2026-10-30 依頼者指定)。1回だけ当てる道具。
# 例: powershell -File tools/build_t3_straight.ps1 -Layout Tutorial3Layout.txt
#   残すのは行33(z 2880〜2970)のピースだけ。両脇の壁は今の外周の壁を z 2880 / z 2970 の線へ写す。
#   行33 の上にある編集の壁・床(x 1890 / 1620 / 1350 の壁、x 1035 / 675 / 315 の床)を木目にする。
param(
    [Parameter(Mandatory = $true)][string]$Layout
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Layout)) { $Layout = Join-Path $root $Layout }
$inv = [Globalization.CultureInfo]::InvariantCulture
$rowMin = 2880.0; $rowMax = 2970.0

$lines = [IO.File]::ReadAllLines($Layout, [Text.Encoding]::UTF8)
if (-not ($lines | Where-Object { $_ -match '^1 1035 359 2835 ' })) {
    Write-Output "already applied: $Layout"
    exit 0
}

$editable = @('0 1890 405 2925', '0 1620 405 2925', '1 1035 359 2925', '1 675 269 2925')
$out = New-Object System.Collections.Generic.List[string]
$sideWalls = @{}
foreach ($line in $lines) {
    $t = $line.Trim() -split '\s+'
    if ($t.Count -lt 8) { $out.Add($line); continue }
    $type = [int]$t[0]
    $x = [double]::Parse($t[1], $inv); $y = [double]::Parse($t[2], $inv); $z = [double]::Parse($t[3], $inv)
    $yaw = [int]$t[7]
    if ($t -contains 'RESPAWNZONE') { $out.Add($line); continue }
    if ($type -eq 0 -and ($yaw % 2) -eq 0) {
        # 通路に沿った壁は、外周の高さを控えて後でまとめて作る
        $sideWalls["$($t[1]) $($t[2])"] = $true
        continue
    }
    # 行33 の外は消す
    if ($z -lt $rowMin -or $z -gt $rowMax) { continue }
    $head = "$($t[0]) $($t[1]) $($t[2]) $($t[3])"
    if (($editable -contains $head) -and -not ($t -contains 'EDITABLE')) { $line = $line.TrimEnd() + ' EDITABLE' }
    $out.Add($line)
}
foreach ($key in $sideWalls.Keys) {
    $parts = $key -split ' '
    foreach ($z in 2880, 2970) { $out.Add("0 $($parts[0]) $($parts[1]) $z 90 90 1 0") }
}
[IO.File]::WriteAllLines($Layout, $out, (New-Object Text.UTF8Encoding $false))
Write-Output "OK $Layout lines=$($out.Count)"
