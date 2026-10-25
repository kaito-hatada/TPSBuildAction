# チュートリアル2 に建築の練習場を足す(docs/練習場と編集の直し_仕様書.md §4)。1回だけ当てる道具。
# 例: powershell -File tools/build_t2_practice.ps1 -Layout Tutorial2Layout.txt
#   レイアウト(<名前>.txt)と objects(<名前>.objects.txt)を書き換える。もう当ててあれば何もしない。
# 練習場 = x -1260〜0・通路と同じ幅(z 1800〜2070、マス z 20〜22)。1マス = 90。
#   ① 壁   x -1170〜-810 : ゆっくりの迫る壁(板1枚・北から・やられない)。目印の壁はマス x -12 の z 1980 の線
#   ② 床   x -810〜-450  : 2マス(x -720〜-540)の穴。底は段0。底の南の列に西の縁へ戻る階段
#   ③ 階段 x -450〜0     : 東の3マス(x -270〜0)が段2。その手前(マス x -4)に目印の階段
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
if ($lines | Where-Object { $_ -match '^1 -1215 89 1935 ' }) {
    Write-Output "already applied: $Layout"
    exit 0
}
$out = New-Object System.Collections.Generic.List[string]
foreach ($line in $lines) {
    $t = $line.Trim()
    # 見本(CR_EX)の中の木目の壁を消す
    if ($t -match '^0 (360|450) 135 (2115|2205) 90 90 1 1 EDITABLE$') { continue }
    # 今のスタートの西の壁は、段2 の高さ(y 180〜270)だけ開ける(下の段は段2 の床の東の面になる)
    if ($t -match '^0 0 225 (1845|1935|2025) 90 90 1 1$') { continue }
    # 迫る壁B を x 270〜1260 へ伸ばす: 板が引っ込む所(z 2070 の線)にある壁と、今の板の箱の横の壁(x 630・1170)を外す
    # (板が引っ込む所にステージの壁があると、板はそこで止まって閉じなくなる)。箱は下で伸ばした形に作り直す。
    if ($t -match '^0 (585|1215) (135|225) 2070 90 90 1 0$') { continue }
    if ($t -match '^0 (630|1170) (135|225) (2115|2205) 90 90 1 1$') { continue }
    # 迫る壁B を西へ伸ばしたので、x 270〜 の復活の範囲をスタートの所(x 0〜270)へ
    if ($t -eq '1 450 180 1935 360 180 270 0 RESPAWNZONE 405 90 1935') {
        $out.Add('1 135 180 1935 270 180 270 0 RESPAWNZONE 135 90 1935')
        continue
    }
    $out.Add($line)
}
$add = New-Object System.Collections.Generic.List[string]
function Wall([int]$x, [int]$y, [int]$z, [int]$yaw) { $add.Add("0 $x $y $z 90 90 1 $yaw") }
function Floor([int]$x, [int]$y, [int]$z) { $add.Add("1 $x $y $z 90 2 90 0") }

# 見本の入口(z 2070、x 270〜540)は壁でふさがない。伸ばした迫る壁B の板が、開いた時にここへ引っ込む
# (開いている間は板が入口をふさぎ、閉じている間は板の後ろになるので入れない)。
# 迫る壁B の板の箱(後ろ z 2160・横 x 270 と 1260)を伸ばした分だけ足す(今の箱は x 630〜1170)。
foreach ($x in 315, 405, 495, 585, 1215) { foreach ($y in 135, 225) { Wall $x $y 2160 0 } }
foreach ($x in 270, 1260) { foreach ($y in 135, 225) { Wall $x $y 2115 1 } }
# 練習の迫る壁の板の箱(後ろ z 2160・横 x -1080 と -900)
foreach ($x in -1035, -945) { foreach ($y in 135, 225) { Wall $x $y 2160 0 } }
foreach ($x in -1080, -900) { foreach ($y in 135, 225) { Wall $x $y 2115 1 } }

$zs = 1845, 1935, 2025
for ($cx = -14; $cx -le -1; $cx++) {
    $x = $cx * 90 + 45
    # 床の段: 穴(マス -8・-7)は段0、東の3マス(-3〜-1)は段2、ほかは段1
    $floorY = 89
    if ($cx -eq -8 -or $cx -eq -7) { $floorY = -1 }
    elseif ($cx -ge -3) { $floorY = 179 }
    foreach ($z in $zs) { Floor $x $floorY $z }
    # 両脇の壁(段2 の所は1段高く)
    $tiers = @(45, 135, 225)
    if ($cx -ge -3) { $tiers += 315 }
    foreach ($y in $tiers) {
        Wall $x $y 1800 0
        # 練習の迫る壁(マス -12・-11)の北は、板が引っ込む所なので板の高さ(段1〜2)の壁を置かない
        if (($cx -eq -12 -or $cx -eq -11) -and $y -ge 135) { continue }
        Wall $x $y 2070 0
    }
}
foreach ($z in $zs) {
    # 西の端
    foreach ($y in 45, 135, 225) { Wall (-1260) $y $z 1 }
    # 穴の西と東の面(段0〜1 の間)
    Wall (-720) 45 $z 1
    Wall (-540) 45 $z 1
    # 段2 の西の面(段1〜2 の間)
    Wall (-270) 135 $z 1
}
# 穴の底から西の縁へ戻る階段(南の列。向き 3 = -X へ登る)
$add.Add("2 -675 45 1845 90 2 90 3")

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
    # 見本(CR_EX)と、その演出・文を消す
    if ($t -match '^(CRUSHER name=CR_EX |CAMCUE name=CAM_BRACE |TEXTUI name=TX_BRACE |TEXTUI name=TX_BRACE_SUB )') { continue }
    if ($t -match '^SPAWN ') { $objOut.Add('SPAWN pos=-1215,90,1935 yaw=90'); continue }
    if ($t -match '^CRUSHER name=CR_B ') {
        # 11マス(x 270〜1260)。復活はスタートの所。仕様書の「開いて待つ 0.8 秒」のままでは、開き始めにダッシュで入ると抜けられた
        # (開く途中から通れるため)。開く速さ 300・開いて待つ 0.4 秒にして、いちばん早く走り込んでも挟まれるようにした。
        $t = $t -replace 'center=[^ ]+', 'center=765,90,1935' -replace 'length=[^ ]+', 'length=990' `
               -replace 'openHold=[^ ]+', 'openHold=0.4' -replace 'openSpeed=[^ ]+', 'openSpeed=300' -replace 'respawn=[^ ]+', 'respawn=135,90,1935'
        $objOut.Add($t); continue
    }
    if ($t -match '^TEXTUI name=(TX_TITLE|TX_DESC) ') {
        $objOut.Add(($t -replace 'area=[^ ]+', 'area=-1260,60,1800..-1080,360,2070')); continue
    }
    if ($t -match '^TEXTUI name=TX_CRB ') {
        $objOut.Add(($t -replace 'area=[^ ]+', 'area=90,60,1800..270,270,2070')); continue
    }
    $objOut.Add($line)
}
$objAdd = @(
    'CRUSHER name=CR_PRACTICE mode=Cycle axis=Z center=-990,90,1935 lane=270 length=180 height=180 thickness=90 closeSpeed=50 openSpeed=60 closedHold=1 openHold=1.5 startDelay=0 kill=0 respawn=-1215,90,1935 plates=1 side=B',
    'LESSON name=L_BUILD title="建築の練習" area=-1260,0,1800..0,450,2070 doneText="練習おしまい！ この先は自分で建てて進もう"',
    'STEP lesson=L_BUILD order=1 text="T を押して、壁の建築モードにしよう" done="build:wall" key=wall',
    'STEP lesson=L_BUILD order=2 text="黄色い所を見て、左クリックで壁を置こう（迫る壁が止まる）" done="ghost:G_WALL" key=place',
    'STEP lesson=L_BUILD order=3 text="マウスホイールを回して、床に切り替えよう（V でもOK）" done="build:floor" key=wheel',
    'STEP lesson=L_BUILD order=4 text="黄色い所に床を置いて、穴を渡ろう" done="area:-540,60,1800..-450,300,2070" key=place',
    'STEP lesson=L_BUILD order=5 text="ホイールで階段に切り替えよう（R でもOK）" done="build:stairs" key=wheel',
    'STEP lesson=L_BUILD order=6 text="黄色い所に階段を置いて、上の段に登ろう" done="area:-270,170,1800..0,450,2070" key=place',
    'GHOST name=G_WALL kind=wall grid=-12,1,22 yaw=0 step=L_BUILD:2',
    'GHOST name=G_FLOOR1 kind=floor grid=-8,1,21 yaw=0 step=L_BUILD:4',
    'GHOST name=G_FLOOR2 kind=floor grid=-7,1,21 yaw=0 step=L_BUILD:4',
    'GHOST name=G_STAIRS kind=stairs grid=-4,1,21 yaw=1 step=L_BUILD:6'
)
$objOut.AddRange([string[]]$objAdd)
[IO.File]::WriteAllLines($objectsPath, $objOut, $utf8)
Write-Output "objects: $($objLines.Count) -> $($objOut.Count) lines -> $objectsPath"
