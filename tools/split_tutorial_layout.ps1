# 通しのチュートリアル(TutorialStageLayout.txt)を、移動・建築・編集の3つのステージへ座標そのままで切り出す。
# 仕様: docs/チュートリアル3分割_仕様書.md §2・§3。1回だけ使う道具(作った後のファイルは依頼者がエディタで調整する)。
# 例: powershell -ExecutionPolicy Bypass -File tools/split_tutorial_layout.ps1 -Source ..\TPSBuildAction\TutorialStageLayout.txt -OutDir .
#   出力: <OutDir>\Tutorial1Layout.txt / .objects.txt、Tutorial2…、Tutorial3…
#   objects は元の TutorialStageLayout.objects.txt の行(迫る壁・とげ・建築禁止・カメラ演出)をそのまま振り分け、
#   スタート/ゴール/矢印/最初の文だけ新しく書く。
param(
    [Parameter(Mandatory = $true)][string]$Source,
    [string]$OutDir = "."
)
$ErrorActionPreference = "Stop"
$inv = [Globalization.CultureInfo]::InvariantCulture
function Num([string]$s) { return [double]::Parse($s, $inv) }

$sourceObjects = $Source -replace '\.txt$', '.objects.txt'
$layoutLines = Get-Content -LiteralPath $Source -Encoding UTF8
$objectLines = Get-Content -LiteralPath $sourceObjects -Encoding UTF8
New-Item -ItemType Directory -Force $OutDir | Out-Null

# ---- 範囲(ワールド座標 x0 z0 x1 z1。端を含む)。ピースの位置(壁は線の上の中点、床・階段は中心)で振り分ける ----
# 1マス = 90。行 r は z = (r-1)*90 〜 r*90、列 A は x = 0 〜 90。
$regions = @{
    1 = @(
        @(-180, 0, 450, 1800),    # A〜C 列 1〜20 行 + 迫る壁A の両脇の箱(-B〜-A / D〜E)
        @(0, 1800, 270, 2070)     # A〜C 列 21〜23 行(ゴールのある通路)
    )
    2 = @(
        @(0, 1800, 2160, 2700),   # 21〜30 行(迫る壁B・溝・とげの庭・階段)
        @(1890, 2700, 2160, 3150) # V〜X 列 31〜35 行(段4 の着地点)
    )
    # 範囲が1つの時は , を付けて「範囲の配列」のままにする(付けないと4つの数に崩れる)。
    3 = @(
        , @(-180, 2700, 2160, 3150) # 31〜35 行(壁編集・床編集・ゴール)
    )
}

# ---- 切り口に足す灰色の壁(type x y z sx sy sz yaw)。高さは隣の外周の壁と同じ段数 ----
$extraWalls = @{
    1 = @(
        # C 列の右端(x = 270)、21〜23 行。通路の先へ道が続いて見えないように。
        "0 270 45 1845 90 90 1 1", "0 270 135 1845 90 90 1 1", "0 270 225 1845 90 90 1 1",
        "0 270 45 1935 90 90 1 1", "0 270 135 1935 90 90 1 1", "0 270 225 1935 90 90 1 1",
        "0 270 45 2025 90 90 1 1", "0 270 135 2025 90 90 1 1", "0 270 225 2025 90 90 1 1"
    )
    2 = @(
        # A〜C 列の手前(z = 1800)。迫る壁A の出口だった所。
        "0 45 45 1800 90 90 1 0", "0 45 135 1800 90 90 1 0", "0 45 225 1800 90 90 1 0",
        "0 135 45 1800 90 90 1 0", "0 135 135 1800 90 90 1 0", "0 135 225 1800 90 90 1 0",
        "0 225 45 1800 90 90 1 0", "0 225 135 1800 90 90 1 0", "0 225 225 1800 90 90 1 0"
    )
    3 = @(
        # V〜X 列の手前(z = 2700)、段4 の上。段3 へ続いていた所(落ちないように)。
        "0 1935 405 2700 90 90 1 0", "0 1935 495 2700 90 90 1 0",
        "0 2025 405 2700 90 90 1 0", "0 2025 495 2700 90 90 1 0",
        "0 2115 405 2700 90 90 1 0", "0 2115 495 2700 90 90 1 0"
    )
}

function In-Regions([double]$x, [double]$z, $rects) {
    foreach ($r in $rects) {
        if ($x -ge $r[0] - 0.5 -and $x -le $r[2] + 0.5 -and $z -ge $r[1] - 0.5 -and $z -le $r[3] + 0.5) { return $true }
    }
    return $false
}

# ---- objects: 元の行を名前で引く ----
function Find-Object([string]$kind, [string]$name) {
    foreach ($l in $objectLines) {
        if ($l -match "^$kind\s" -and $l -match "name=$name(\s|$)") { return $l }
    }
    throw "objects に $kind $name がありません"
}
$goalLine = ($objectLines | Where-Object { $_ -match '^GOAL\s' } | Select-Object -First 1)
$spawnLine = ($objectLines | Where-Object { $_ -match '^SPAWN\s' } | Select-Object -First 1)
$camIntro = Find-Object "CAMCUE" "CAM_INTRO"
function With-Look([string]$line, [string]$look) { return ($line -replace 'look=\S+', "look=$look") }
function With-Zoom([string]$line, [string]$fov) { return ($line -replace 'zoomFov=\S+', "zoomFov=$fov") }

# 最初に出す文(仕様 §2.3。文は仮で、実機確認の時に依頼者が言い回しを確認する)。出し方は元の TX_INTRO と同じ。
# 開始時の演出で③(ゴールで止まる)に「ゴールを目指せ！！」が出る前に消えるよう、2.2 秒で消す。
function Intro-Text([string]$title, [string]$desc, [string]$area) {
    return @(
        "TEXTUI name=TX_TITLE text=`"$title`" pos=0.5,0.3 size=64 scale=1 rot=0 color=1,0.86,0.2,1 shadow=1 area=$area seconds=2.2 fadeIn=0.25 fadeOut=0.4 once=1",
        "TEXTUI name=TX_DESC text=`"$desc`" pos=0.5,0.4 size=36 scale=1 rot=0 color=1,1,1,1 shadow=1 area=$area seconds=2.2 fadeIn=0.25 fadeOut=0.4 once=1"
    )
}

# 開始時のゴールのアピール(docs/ゴールのアピール演出_仕様書.md §2・§6)。
# 俯瞰でゴールの上空へ飛び、ゴールの上の矢印(MK_GOAL)を弾ませ、その間だけ「ゴールを目指せ！！」を出す。
function Goal-Appeal([string]$goal) {
    return @(
        "CAMCUE name=CAM_INTRO start=spawn look=$goal turn=0.6 hold=2 return=0.8 zoomFov=45 zoomIn=0.6 lock=1 once=1 style=flyover height=600 dist=600 rise=0.8 travel=1.6 marker=MK_GOAL",
        "MARKER name=MK_GOAL target=goal kind=arrow color=1,0.86,0.2,1 size=1 height=320 bob=1 spin=1 beam=1 show=cue,always,near",
        "TEXTUI name=TX_GOAL text=`"ゴールを目指せ！！`" pos=0.5,0.62 size=64 scale=1 rot=0 color=1,0.86,0.2,1 shadow=1 area=0,0,0..0,0,0 seconds=0 fadeIn=0.25 fadeOut=0.4 once=1 cue=CAM_INTRO"
    )
}

$objects = @{
    1 = @(
        $spawnLine,
        "GOAL pos=135,90,1935 radius=42 pole=240 clothYaw=0",
        (Find-Object "CRUSHER" "CR_A"),
        (Find-Object "SPIKES" "SP_BRIDGE"),
        (Find-Object "SPIKES" "SP_JUMP")
    ) + (Goal-Appeal "135,90,1935") + (Intro-Text "チュートリアル1　移動" "走る・跳ぶ・ダッシュでゴールを目指せ！！" "0,60,0..270,360,450")
    2 = @(
        "SPAWN pos=135,90,1935 yaw=90",
        "GOAL pos=2025,360,2925 radius=42 pole=240 clothYaw=0",
        (Find-Object "CRUSHER" "CR_B"),
        (Find-Object "CRUSHER" "CR_EX"),
        (Find-Object "SPIKES" "SP_TRENCH"),
        (Find-Object "SPIKES" "SP_YARD"),
        (Find-Object "NOBUILD" "NB_YARD"),
        "GUIDE order=1 pos=2025,90,1935 radius=135",
        # ゴール(段4)はスタートから壁の陰だが、俯瞰なら上から見せられる(この後 CAM_BRACE がヒントの CR_EX を見せる)。
        (Find-Object "CAMCUE" "CAM_BRACE")
    ) + (Goal-Appeal "2025,360,2925") + (Intro-Text "チュートリアル2　建築" "壁・床・階段を置いて道を作れ！！" "0,60,1800..270,360,2070")
    3 = @(
        "SPAWN pos=2025,360,2925 yaw=270",
        $goalLine,
        (Find-Object "NOBUILD" "NB_EDIT")
    ) + (Goal-Appeal (($goalLine -replace '^.*pos=(\S+).*$', '$1'))) + (Intro-Text "チュートリアル3　編集" "壁と床を編集して通り道を開けろ！！" "1890,330,2700..2160,630,3150")
}

$utf8 = New-Object Text.UTF8Encoding $false
foreach ($n in 1, 2, 3) {
    $out = New-Object System.Collections.Generic.List[string]
    foreach ($l in $layoutLines) {
        $t = $l.Trim() -split '\s+'
        if ($t.Count -lt 8) { continue }
        if (-not (In-Regions (Num $t[1]) (Num $t[3]) $regions[$n])) { continue }
        $line = $l.Trim()
        # チュートリアル2 ではまだ編集を教えないので、着地点の西の端(x = 1890)の編集できる壁は普通の壁にする。
        if ($n -eq 2 -and $t[0] -eq "0" -and [math]::Abs((Num $t[1]) - 1890) -lt 0.5) {
            $line = ($line -replace '\s+EDITABLE', '')
        }
        $out.Add($line)
    }
    foreach ($w in $extraWalls[$n]) { $out.Add($w) }
    $layoutPath = Join-Path $OutDir "Tutorial${n}Layout.txt"
    [IO.File]::WriteAllText($layoutPath, (($out -join "`r`n") + "`r`n"), $utf8)

    $objectsText = "# TPSBuildAction stage objects v1`n" + (($objects[$n] | Where-Object { $_ }) -join "`n") + "`n"
    [IO.File]::WriteAllText((Join-Path $OutDir "Tutorial${n}Layout.objects.txt"), $objectsText, $utf8)
    "Tutorial$n : pieces={0}" -f $out.Count
}
