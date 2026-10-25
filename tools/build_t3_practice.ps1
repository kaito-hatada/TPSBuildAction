# チュートリアル3 に編集の練習場を足す(docs/練習場と編集の直し_仕様書.md §5)。1回だけ当てる道具。
# 例: powershell -File tools/build_t3_practice.ps1 -Layout Tutorial3Layout.txt
#   レイアウト(<名前>.txt)と objects(<名前>.objects.txt)を書き換える。もう当ててあれば何もしない。
# 練習場 = 今のスタート(x 1890〜2160・段4 = y 360)の1段上(段5 = y 450)。x 1980〜3060・3マス幅(z 2790〜3060、マス z 31〜33)。1マス = 90。
#   ① 壁 x 2520 の線 : 通路をふさぐ壁3枚。真ん中だけ木目(編集できる)、両脇は灰色。その上の段も灰色
#     目印の開けるマスは、東から来たキャラから見た「左のドア」(ピースの向きのマスでは ###/#../#..。-Z 寄りの下の2×2)
#   ② 床 x 1980〜2070 : 西の端(今のスタートの真上)の真ん中に木目の床1枚。西の半分(2マス)を抜くと段4 の今のスタートへ降りる
param(
    [Parameter(Mandatory = $true)][string]$Layout
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if (-not [IO.Path]::IsPathRooted($Layout)) { $Layout = Join-Path $root $Layout }
$objectsPath = $Layout -replace '\.txt$', '.objects.txt'
$utf8 = New-Object Text.UTF8Encoding $false

# ---------------- レイアウト ----------------
$lines = [IO.File]::ReadAllLines($Layout, [Text.Encoding]::UTF8)
if ($lines | Where-Object { $_ -match '^1 3015 449 2925 ' }) {
    Write-Output "already applied: $Layout"
    exit 0
}
$out = New-Object System.Collections.Generic.List[string]
foreach ($line in $lines) {
    $t = $line.Trim()
    # 今のスタートの東の壁は、段5 の高さ(y 450〜540)の通路の3マス分だけ開ける(段4 の高さは今のまま)
    if ($t -match '^0 2160 495 (2835|2925|3015) 90 90 1 1$') { continue }
    $out.Add($line)
}
$add = New-Object System.Collections.Generic.List[string]
function Wall([int]$x, [int]$y, [int]$z, [int]$yaw, [string]$flag = "") {
    $s = "0 $x $y $z 90 90 1 $yaw"
    if ($flag) { $s += " $flag" }
    $add.Add($s)
}
function Floor([int]$x, [int]$y, [int]$z, [string]$flag = "") {
    $s = "1 $x $y $z 90 2 90 0"
    if ($flag) { $s += " $flag" }
    $add.Add($s)
}

$zs = 2835, 2925, 3015
for ($cx = 22; $cx -le 33; $cx++) {
    $x = $cx * 90 + 45
    foreach ($z in $zs) {
        # 西の端の真ん中だけ木目の床(②)
        if ($cx -eq 22 -and $z -eq 2925) { Floor $x 449 $z "EDITABLE" } else { Floor $x 449 $z }
    }
    # 両脇の壁。今のスタートの上(マス 22・23)は、下の段(y 360〜450)に置くと今のスタートの通路をふさぐので置かない
    $tiers = @(495, 585)
    if ($cx -ge 24) { $tiers = @(405) + $tiers }
    foreach ($y in $tiers) { Wall $x $y 2790 0; Wall $x $y 3060 0 }
}
foreach ($z in $zs) {
    # 西の端(行き止まり)と東の端
    foreach ($y in 495, 585) { Wall 1980 $y $z 1 }
    foreach ($y in 405, 495, 585) { Wall 3060 $y $z 1 }
    # ① 通路をふさぐ壁: 真ん中だけ木目。上の段は灰色
    if ($z -eq 2925) { Wall 2520 495 $z 1 "EDITABLE" } else { Wall 2520 495 $z 1 }
    Wall 2520 585 $z 1
}

$all = New-Object System.Collections.Generic.List[string]
$all.AddRange($out)
$all.AddRange($add)
[IO.File]::WriteAllLines($Layout, $all, $utf8)
Write-Output "layout: removed $($lines.Count - $out.Count) / added $($add.Count) -> $Layout"

# ---------------- objects ----------------
$objLines = [IO.File]::ReadAllLines($objectsPath, [Text.Encoding]::UTF8)
$objOut = New-Object System.Collections.Generic.List[string]
foreach ($line in $objLines) {
    $t = $line.Trim()
    if ($t -match '^SPAWN ') { $objOut.Add('SPAWN pos=3015,450,2925 yaw=270'); continue }
    # 建築禁止の範囲を練習場の東の端まで伸ばす(編集の練習場で壁を建てて越えられないように)
    if ($t -match '^NOBUILD name=NB_EDIT ') { $objOut.Add(($t -replace 'box=[^ ]+', 'box=0,60,2705..3060,900,3150')); continue }
    if ($t -match '^TEXTUI name=(TX_TITLE|TX_DESC) ') {
        $objOut.Add(($t -replace 'area=[^ ]+', 'area=2880,420,2790..3060,700,3060')); continue
    }
    $objOut.Add($line)
}
$objAdd = @(
    'LESSON name=L_EDIT title="編集の練習" area=1980,420,2790..3060,700,3060 doneText="練習おしまい！ この先は自分で開けて進もう"',
    'STEP lesson=L_EDIT order=1 text="木目の壁を見て F を押そう（灰色の壁は編集できない）" done="edit:start" key=edit',
    'STEP lesson=L_EDIT order=2 text="ホイールで「形のお手本」を選んでみよう" done="edit:pattern|edit:applied" key=wheel',
    'STEP lesson=L_EDIT order=3 text="黄色いマスを開けて、扉を作ろう（なぞって離す ／ お手本なら F で決定）" done="ghost:GE_DOOR" key=confirm',
    'STEP lesson=L_EDIT order=4 text="開けた扉を通ろう" done="area:1980,420,2790..2500,560,3060"',
    'STEP lesson=L_EDIT order=5 text="木目の床を見て F、黄色いマスを開けて下へ降りよう" done="area:1890,330,2700..2160,420,3150" key=edit',
    'GHOST name=GE_DOOR kind=editwall grid=28,5,32 yaw=1 cells=###/#../#.. step=L_EDIT:3',
    'GHOST name=GE_FLOOR kind=editfloor grid=22,5,32 yaw=0 cells=.#/.# step=L_EDIT:5'
)
$objOut.AddRange([string[]]$objAdd)
[IO.File]::WriteAllLines($objectsPath, $objOut, $utf8)
Write-Output "objects: $($objLines.Count) -> $($objOut.Count) lines -> $objectsPath"
