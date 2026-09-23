param(
    [Parameter(Mandatory = $true)][string]$Json,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$PngDir = ""
)
$ErrorActionPreference = "Stop"

function RGBv([int]$r, [int]$g, [int]$b) { return ($r + $g * 256 + $b * 65536) }

$COL_TITLE_BG = RGBv 26 32 48
$COL_TITLE_TX = RGBv 255 255 255
$COL_ACCENT   = RGBv 242 178 38
$COL_BODY_TX  = RGBv 28 32 40
$COL_CODE_BG  = RGBv 240 241 245
$COL_CODE_TX  = RGBv 30 40 70
$COL_NOTE_BG  = RGBv 255 247 224
$COL_FLOW_BG  = RGBv 232 240 252
$COL_MUTED    = RGBv 110 118 132

$FONT_JP = "Meiryo"
$FONT_MONO = "Consolas"

$data = [IO.File]::ReadAllText($Json, [Text.Encoding]::UTF8) | ConvertFrom-Json

$app = New-Object -ComObject PowerPoint.Application
$pres = $app.Presentations.Add(0)
$pres.PageSetup.SlideWidth = 960
$pres.PageSetup.SlideHeight = 540

function AddText($slide, $x, $y, $w, $h, $text, $size, $color, $bold, $font) {
    $box = $slide.Shapes.AddTextbox(1, $x, $y, $w, $h)
    $box.TextFrame.WordWrap = -1
    $box.TextFrame.AutoSize = 0
    $box.TextFrame.MarginLeft = 0
    $box.TextFrame.MarginRight = 0
    $box.TextFrame.MarginTop = 0
    $box.TextFrame.MarginBottom = 0
    $tr = $box.TextFrame.TextRange
    $tr.Text = $text
    $tr.Font.Size = $size
    $tr.Font.Color.RGB = $color
    $tr.Font.Bold = $(if ($bold) { -1 } else { 0 })
    $tr.Font.Name = $font
    $tr.Font.NameFarEast = $font
    $tr.ParagraphFormat.SpaceWithin = 1.15
    return $box
}

function AddPanel($slide, $x, $y, $w, $h, $fill) {
    $shape = $slide.Shapes.AddShape(5, $x, $y, $w, $h)   # 5 = msoShapeRoundedRectangle
    $shape.Fill.ForeColor.RGB = $fill
    $shape.Line.Visible = 0
    $shape.Adjustments.Item(1) = 0.04
    $shape.TextFrame.TextRange.Text = ""
    return $shape
}

$index = 0
foreach ($s in $data.slides) {
    $index++
    Write-Output ("slide " + $index + ": " + $s.title)
    $slide = $pres.Slides.Add($index, 12)   # 12 = ppLayoutBlank
    $slide.FollowMasterBackground = 0
    $slide.Background.Fill.ForeColor.RGB = (RGBv 255 255 255)
    $slide.Background.Fill.Solid()

    # 見出し帯
    $bar = $slide.Shapes.AddShape(1, 0, 0, 960, 62)
    $bar.Fill.ForeColor.RGB = $COL_TITLE_BG
    $bar.Line.Visible = 0
    AddText $slide 36 14 700 34 $s.title 22 $COL_TITLE_TX $true $FONT_JP | Out-Null
    if ($s.chapter) {
        AddText $slide 750 20 176 22 $s.chapter 12 $COL_ACCENT $false $FONT_JP | Out-Null
    }

    $topY = 84
    if ($s.image) { Write-Output ("  image=" + $s.image + " exists=" + (Test-Path $s.image)) }
    $hasImage = ($s.image -and (Test-Path $s.image))

    if ($hasImage) {
        $imgW = 520.0
        $imgH = 292.5
        $imgPath = (Resolve-Path -LiteralPath $s.image).ProviderPath
        $pic = $slide.Shapes.AddPicture($imgPath, 0, -1, 36, $topY, $imgW, $imgH)
        $pic.Line.Visible = -1
        $pic.Line.ForeColor.RGB = (RGBv 200 204 214)
        $pic.Line.Weight = 1
        if ($s.caption) {
            AddText $slide 36 ($topY + $imgH + 6) $imgW 40 $s.caption 11 $COL_MUTED $false $FONT_JP | Out-Null
        }
        $rightX = 586
        $rightW = 338
    }
    else {
        $rightX = 36
        $rightW = 888
    }

    $y = $topY

    if ($s.bullets -and $s.bullets.Count -gt 0) {
        $text = ($s.bullets -join "`r`n")
        $lines = $s.bullets.Count
        $h = [Math]::Max(40, $lines * 22 + 8)
        AddText $slide $rightX $y $rightW $h $text 13 $COL_BODY_TX $false $FONT_JP | Out-Null
        $y += $h + 12
    }

    if ($s.code -and $s.code.Count -gt 0) {
        $h = $s.code.Count * 17 + 26
        $panel = AddPanel $slide $rightX $y $rightW $h $COL_CODE_BG
        AddText $slide ($rightX + 14) ($y + 12) ($rightW - 28) ($h - 20) ($s.code -join "`r`n") 11 $COL_CODE_TX $false $FONT_MONO | Out-Null
        $y += $h + 12
    }

    if ($s.flow -and $s.flow.Count -gt 0) {
        $h = $s.flow.Count * 21 + 30
        $panel = AddPanel $slide $rightX $y $rightW $h $COL_FLOW_BG
        AddText $slide ($rightX + 14) ($y + 10) ($rightW - 28) 18 "処理の流れ" 11 $COL_MUTED $true $FONT_JP | Out-Null
        AddText $slide ($rightX + 14) ($y + 30) ($rightW - 28) ($h - 36) ($s.flow -join "`r`n") 12 $COL_BODY_TX $false $FONT_JP | Out-Null
        $y += $h + 12
    }

    if ($s.note) {
        # 画像がある時は、画像の下の空きにこの枠を置いて左右の高さを揃える。
        $noteX = $rightX
        $noteY = $y
        $noteW = $rightW
        if ($hasImage) {
            $noteX = 36
            $noteY = 432
            $noteW = 520
        }
        $h = 62
        $panel = AddPanel $slide $noteX $noteY $noteW $h $COL_NOTE_BG
        AddText $slide ($noteX + 14) ($noteY + 10) ($noteW - 28) 16 "なぜこうしたか" 11 $COL_MUTED $true $FONT_JP | Out-Null
        AddText $slide ($noteX + 14) ($noteY + 28) ($noteW - 28) ($h - 34) $s.note 12 $COL_BODY_TX $false $FONT_JP | Out-Null
        $y += $h + 12
    }

    # フッター
    AddText $slide 36 512 500 18 $data.footer 10 $COL_MUTED $false $FONT_JP | Out-Null
    AddText $slide 880 512 44 18 ("{0}" -f $index) 10 $COL_MUTED $false $FONT_JP | Out-Null
}

$pres.SaveAs($Out)
if ($PngDir -ne "") {
    if (Test-Path $PngDir) { Remove-Item $PngDir -Recurse -Force }
    New-Item -ItemType Directory -Force $PngDir | Out-Null
    $pres.Export($PngDir, "PNG", 1280, 720)
}
$pres.Close()
$app.Quit()
Write-Output ("OK slides={0} out={1}" -f $index, $Out)
