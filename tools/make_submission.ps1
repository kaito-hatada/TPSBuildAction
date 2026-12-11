# 授業の課題（タイトル画面）・作品を送る時の提出一式を作る。2026-12-11。
# 外す物の理由は docs/提出物から外す物.md。
#   実行環境\ReachTheBuilzon\   … Release の exe と、動かすのに要るファイルだけ
#   プロジェクト一式\TPSBuildAction\ … コミットしてあるソース（HEAD）から外す物を除いた物。Release は external\ の assimp・DirectXTK でビルドできる
# 使い方: 先に Release をビルドしてから
#   powershell -ExecutionPolicy Bypass -File tools\make_submission.ps1 [-OutDir <出力先>] [-Zip]
param(
    [string]$OutDir = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) '提出_ReachTheBuilzon'),
    [switch]$Zip
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$exe = Join-Path $root 'x64\Release\TPSBuildAction.exe'
if (-not (Test-Path $exe)) { throw "Release の exe がありません。先に Release をビルドしてください: $exe" }
$dirty = git status --porcelain --untracked-files=no -- '*.cpp' '*.h' '*.hlsl' 'TPSBuildAction.vcxproj'
if ($dirty) { Write-Warning "コミットしていないソースの変更があります（exe とプロジェクト一式がずれます）:`n$dirty" }

# --- 使う素材（Release の exe が読む物だけ）---
function Test-UsedAsset([string]$p) {
    if ($p -like 'assets/model/player/animation/ue_retarget/*') { return $false }   # UE の素材を写した物
    if ($p -like 'assets/model/player/*') { return $true }
    if ($p -like 'assets/animation/*') { return $true }
    if ($p -like 'assets/preview/*') { return $true }
    if ($p -like 'assets/sound/*') { return ($p -notlike '*placeholder.wav' -or $p -like '*se_action_placeholder.wav') }
    $keep = @(
        'assets/texture/Build_Wood.png', 'assets/texture/Stage_Common.png',
        'assets/texture/TitleGameLogo.png', 'assets/texture/Loading_BG.png',
        'assets/font/MelodyLine-free.otf', 'assets/font/OFL.txt'
    )
    if ($keep -contains $p) { return $true }
    if ($p -like 'assets/font/NotoSansJP-*.otf') { return $true }
    return $false
}

# exe が読む設定・ステージのファイル（ルート）
$runtimeRootFiles = @(
    'EditPatterns.txt', 'GameSceneDebugSettings.txt', 'GameSettings.txt', 'PlayerPRSSettings.txt',
    'StageLayout.txt', 'TestStageLayout.txt',
    'TutorialStageLayout.txt', 'TutorialStageLayout.objects.txt', 'TutorialStageLayout.hierarchy.txt',
    'Tutorial1Layout.txt', 'Tutorial1Layout.objects.txt',
    'Tutorial2Layout.txt', 'Tutorial2Layout.objects.txt',
    'Tutorial3Layout.txt', 'Tutorial3Layout.objects.txt',
    'Stage1Layout.txt', 'Stage1Layout.objects.txt'
)

# プロジェクト一式から外す物（ルートの開発用メモ・調べ物）
$projectExcludeExact = @(
    'imgui.ini', 'DebugBootScene.txt', 'DebugStage.txt', 'PlayerProgress.txt',
    'Stage1Layout_old.txt', 'Stage1Layout_old.objects.txt',
    'handoff_2026-08-20.md', 'handoff_2026-08-22.md', 'HANDOFF.md', 'CLAUDE.md',
    'Claude向け引き継ぎ書_2026-08-22.md', 'ShinsaMode.bat - ショートカット.lnk'
)

$runDir = Join-Path $OutDir '実行環境\ReachTheBuilzon'
$projDir = Join-Path $OutDir 'プロジェクト一式\TPSBuildAction'
# 作り直す時は2つのフォルダだけ消す（ドキュメント・動画は残す）
foreach ($d in (Join-Path $OutDir '実行環境'), (Join-Path $OutDir 'プロジェクト一式')) { if (Test-Path $d) { Remove-Item -Recurse -Force $d } }
New-Item -ItemType Directory -Force $runDir, $projDir | Out-Null

# git の中の名前を日本語のまま受け取る
$files = git -c core.quotepath=false ls-files
$headFiles = git -c core.quotepath=false ls-tree -r --name-only HEAD
$files = $files | Where-Object { $headFiles -contains $_ }

function Copy-RepoFile([string]$rel, [string]$destRoot) {
    $src = Join-Path $root ($rel -replace '/', '\')
    if (-not (Test-Path -LiteralPath $src)) { return }
    $dst = Join-Path $destRoot ($rel -replace '/', '\')
    New-Item -ItemType Directory -Force (Split-Path -Parent $dst) | Out-Null
    if ($changedFiles -contains $rel) {
        # 作業フォルダの設定ファイルは依頼者の物を写してあることがあるので、コミットした中身を書き出す
        cmd /c "git cat-file --filters `"HEAD:$rel`" > `"$dst`"" | Out-Null
    } else {
        Copy-Item -LiteralPath $src $dst
    }
}
$changedFiles = git -c core.quotepath=false diff --name-only HEAD

# --- 実行環境 ---
Copy-Item $exe $runDir
foreach ($f in $runtimeRootFiles) { Copy-RepoFile $f $runDir }
foreach ($f in $files) {
    if ($f -like 'shader/*' -or ($f -like 'assets/*' -and (Test-UsedAsset $f))) { Copy-RepoFile $f $runDir }
}

# --- プロジェクト一式 ---
foreach ($f in $files) {
    if ($projectExcludeExact -contains $f) { continue }
    if ($f -like 'docs/*') { continue }                 # 開発の資料（ほかのゲームの動画の切り抜きを含む）
    if ($f -like 'assets/*' -and -not (Test-UsedAsset $f)) { continue }
    if ($f -like 'tools/anim_retarget/*') { continue }  # UE の素材を写す道具
    Copy-RepoFile $f $projDir
}

# 外部ライブラリ（Release でビルドする分だけ）を external\ に入れ、Release の参照先をそこへ向ける
$ext = Join-Path $projDir 'external'
New-Item -ItemType Directory -Force "$ext\assimp\lib", "$ext\directxtk\lib" | Out-Null
Copy-Item -Recurse 'C:\assimp\6.0.5-mt\include' "$ext\assimp\include"
Copy-Item 'C:\assimp\6.0.5-mt\lib\assimp-vc143-mt.lib', 'C:\assimp\6.0.5-mt\lib\zlibstatic.lib' "$ext\assimp\lib"
Copy-Item 'C:\assimp\assimp-6.0.5\LICENSE' "$ext\assimp\LICENSE.txt"
Copy-Item -Recurse 'C:\directxtk\include' "$ext\directxtk\include"
Copy-Item 'C:\directxtk\lib\x64\Release\DirectXTK.lib' "$ext\directxtk\lib"
Set-Content -Encoding utf8 "$ext\directxtk\LICENSE.txt" "DirectX Tool Kit for DirectX 11 (Microsoft) - MIT License`r`nhttps://github.com/microsoft/DirectXTK"

$vcx = Join-Path $projDir 'TPSBuildAction.vcxproj'
$text = [IO.File]::ReadAllText($vcx)
$text = $text.Replace('C:\directxtk\include;C:\assimp\6.0.5-mt\include', '$(ProjectDir)external\directxtk\include;$(ProjectDir)external\assimp\include')
$text = $text.Replace('C:\directxtk\lib\x64\Release;C:\assimp\6.0.5-mt\lib', '$(ProjectDir)external\directxtk\lib;$(ProjectDir)external\assimp\lib')
[IO.File]::WriteAllText($vcx, $text, (New-Object Text.UTF8Encoding $true))
if ($text -notmatch 'external\\assimp\\lib') { throw 'vcxproj の Release の参照先を書き換えられませんでした' }

$size = { param($d) '{0:N0} MB' -f ((Get-ChildItem -Recurse -File $d | Measure-Object Length -Sum).Sum / 1MB) }
Write-Host ("実行環境: " + (& $size $runDir))
Write-Host ("プロジェクト一式: " + (& $size $projDir))

if ($Zip) {
    Compress-Archive -Force -Path (Join-Path $OutDir '実行環境\*') -DestinationPath (Join-Path $OutDir '実行環境.zip')
    Compress-Archive -Force -Path (Join-Path $OutDir 'プロジェクト一式\*') -DestinationPath (Join-Path $OutDir 'プロジェクト一式.zip')
}
Write-Host "できた: $OutDir"
