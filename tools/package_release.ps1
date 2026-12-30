param(
    [string]$Repo = '',
    [string]$Version = '',
    [string]$Date = '',
    [string]$Notes = '',
    [string[]]$Mirrors = @(),
    [switch]$SkipBuild,
    [switch]$NoBackupCopy,
    [string]$BackupDir = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Set-Location $root
Add-Type -AssemblyName System.IO.Compression.FileSystem

if (-not $Version) {
    $common = [System.IO.File]::ReadAllText((Join-Path $root 'src\common.h'), [System.Text.Encoding]::UTF8)
    $m = [regex]::Match($common, 'kAppVersion\[\]\s*=\s*L"([^"]+)"')
    if (-not $m.Success) { throw 'kAppVersion not found in src\common.h' }
    $Version = $m.Groups[1].Value
}
if (-not $Date) { $Date = Get-Date -Format 'yyyyMMdd' }
$setupSrc = [System.IO.File]::ReadAllText((Join-Path $root 'setup\setup_main.cpp'), [System.Text.Encoding]::UTF8)
$setupVerMatch = [regex]::Match($setupSrc, 'kSetupVersion\[\]\s*=\s*L"([^"]+)"')
if (-not $setupVerMatch.Success) { throw 'kSetupVersion not found in setup/setup_main.cpp' }
if ($setupVerMatch.Groups[1].Value -ne $Version) {
    throw "Version mismatch: src/common.h kAppVersion=$Version but setup/setup_main.cpp kSetupVersion=$($setupVerMatch.Groups[1].Value)"
}
if (-not $Repo) {
    try {
        $url = (& git remote get-url origin 2>$null | Select-Object -First 1)
        if ($url -and $url -match 'github\.com[:/]([^/]+)/([^/.]+)') { $Repo = "$($Matches[1])/$($Matches[2])" }
    } catch { }
}
if (-not $Repo) { $Repo = 'OWNER/CursorMotion' }
if ($Repo -eq 'OWNER/CursorMotion' -or $Repo -notmatch '^[^/\s]+/[^/\s]+$') {
    throw 'Refusing to package a release without a real update source. Pass -Repo owner/repository (or configure a git origin on GitHub).'
}
if (-not $Notes) {
    $Notes = @(
        '• CursorMotion 正式发布从 v1.0.0 开始：全新的版本起点，后续版本按 v1.0.x / v1.x 递增。',
        '• 指针避让（新增，默认开启）：I 形文本指针时自动淡化光晕、拖尾、粒子等特效，方便选择文本；手形可交互指针悬停按钮/链接时同样淡化其它特效，避免遮挡点击位置；两个开关可在设置「外观 → 指针避让」中独立关闭。',
        '• 45 款可选特效：移动拖尾 11 款、光晕呼吸 8 款、点击特效 9 款、晃动聚光 6 款、拖拽特效 6 款、滚轮提示 5 款；点击星光、拖尾星屑、光晕星环/星轨、聚光星环等均使用真实星形并带柔光与闪烁。',
        '• 四页自绘设置 + 实时预览：特效/配色/外观/系统四页，卡片式开关、下拉选择、主色与点缀色自定义及取色器；右侧实时预览支持全部效果与 6 类单独预览。',
        '• 动画与聚光优化：聚光展开与收起为平滑线性动画，触发更克制、不易误触；修正关闭效果时的残留、拖尾尾端、呼吸起点跳变与快速移动偶发第二个鼠标指针等问题。',
        '• 更新更省心：图形化更新窗口显示检查更新 → 下载安装包 → 校验文件 → 开始安装四阶段，实时显示进度、网速与预计剩余时间；安装器显示安装进度并自动重启，更新完成后托盘气泡提醒。',
        '• 推荐默认配置：微弧拖尾关闭，移动拖尾=流光、光晕呼吸=星轨、点击=烟花、晃动聚光=星环、拖拽=牵引线、滚轮=圆环，特效强度=强；设置窗口全局唯一，点击「保存」仅保存并留在当前面板。',
        '• 代码签名：正式发布流水线接入 SignPath Foundation 免费开源代码签名（SignPath.io）；当前首批 v1.0.0 为未签名构建，SignPath 审核通过后将用签名包替换同一版本。'
    ) -join "`n"
}

if (-not $SkipBuild) {
    & (Join-Path $root 'build.ps1') -Repo $Repo
    if ($LASTEXITCODE -ne 0) { throw 'build failed' }
}

$distSetup = Join-Path $root 'dist\CursorMotionSetup.exe'
$distPortable = Join-Path $root 'dist\CursorMotion.exe'
if (-not (Test-Path $distSetup) -or -not (Test-Path $distPortable)) { throw 'dist outputs not found; run build.ps1 first' }
$infoTmp = Join-Path $root 'build\_update_info.txt'
Remove-Item -LiteralPath $infoTmp -ErrorAction SilentlyContinue
$infoProc = Start-Process -FilePath $distPortable -ArgumentList @('--update-info', "--out=$infoTmp") -NoNewWindow -Wait -PassThru
if ($infoProc.ExitCode -ne 0 -or -not (Test-Path $infoTmp)) { throw 'Built binary failed --update-info verification.' }
$infoText = [System.IO.File]::ReadAllText($infoTmp, [System.Text.Encoding]::UTF8)
if ($infoText -notmatch ('(?m)^repo=' + [regex]::Escape($Repo) + '\s*$')) {
    throw "Built binary update source mismatch (expected $Repo). Rebuild with build.ps1 -Repo $Repo."
}
if ($infoText -notmatch '(?m)^has_source=1\s*$') { throw 'Built binary has no usable update source.' }
Remove-Item -LiteralPath $infoTmp -ErrorAction SilentlyContinue

$release = Join-Path $root 'release'
if (-not (Test-Path $release)) { New-Item -ItemType Directory -Force -Path $release | Out-Null }
Get-ChildItem -LiteralPath $release -File | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force }
$mirrorOut = Join-Path $release 'mirror'
if (Test-Path $mirrorOut) { Remove-Item -LiteralPath $mirrorOut -Recurse -Force }

$setupName = "CursorMotionSetup-v$Version.exe"
$portableName = "CursorMotion-portable-v$Version.exe"
$sourceName = "CursorMotion-v$Version-source.zip"
$backupName = "CursorMotion-v$Version-backup-$Date.zip"
$setupPath = Join-Path $release $setupName
$portablePath = Join-Path $release $portableName
$sourcePath = Join-Path $release $sourceName
$backupPath = Join-Path $release $backupName

Copy-Item $distSetup $setupPath -Force
Copy-Item $distPortable $portablePath -Force
Copy-Item (Join-Path $root 'README.md') (Join-Path $release 'README.md') -Force

$install = [System.IO.File]::ReadAllText((Join-Path $root 'docs\INSTALL.txt'), [System.Text.Encoding]::UTF8)
$install = $install.Replace('{{VERSION}}', $Version).Replace('{{DATE}}', $Date)
[System.IO.File]::WriteAllText((Join-Path $release 'INSTALL.txt'), $install, (New-Object System.Text.UTF8Encoding($true)))

function New-ZipFromDir([string]$srcDir, [string]$zipPath) {
    if (Test-Path $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    [System.IO.Compression.ZipFile]::CreateFromDirectory($srcDir, $zipPath, [System.IO.Compression.CompressionLevel]::Optimal, $false)
}

# Source zip (no build/dist/release/.git)
$stage = Join-Path $root 'build\_pkg_source'
if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
foreach ($item in @('src', 'setup', 'tools', 'docs', 'assets', 'signing', '.github')) {
    $p = Join-Path $root $item
    if (Test-Path $p) { Copy-Item -Recurse $p (Join-Path $stage $item) }
}
foreach ($f in @('build.ps1', 'README.md', 'LICENSE', '.gitignore')) {
    $p = Join-Path $root $f
    if (Test-Path $p) { Copy-Item $p (Join-Path $stage $f) }
}
# strip build outputs that might have slipped in
Get-ChildItem -Path $stage -Recurse -Directory -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -in @('__pycache__') } | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force }
New-ZipFromDir $stage $sourcePath
Remove-Item -LiteralPath $stage -Recurse -Force

function Sha256Lower([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLower() }
$setupSha = Sha256Lower $setupPath
$portableSha = Sha256Lower $portablePath
$sourceSha = Sha256Lower $sourcePath

$sums = @(
    "$setupSha  $setupName",
    "$portableSha  $portableName",
    "$sourceSha  $sourceName"
) -join "`r`n"
[System.IO.File]::WriteAllText((Join-Path $release 'SHA256SUMS.txt'), $sums + "`r`n", (New-Object System.Text.UTF8Encoding($false)))

# update.json (flat fields parsed by the in-app updater)
function JsonEscape([string]$s) {
    $s.Replace('\', '\\').Replace('"', '\"').Replace("`r", '').Replace("`n", '\n')
}
$setupSize = (Get-Item $setupPath).Length
$repoReady = ($Repo -and $Repo -ne 'OWNER/CursorMotion')
$baseUrl = if ($repoReady) { "https://github.com/$Repo/releases/download/v$Version" } else { "https://github.com/OWNER/CursorMotion/releases/download/v$Version" }
# Mainland-China mirror: jsDelivr serves the orphan `mirror` branch (update.json + installer).
$mirrorList = @()
if ($repoReady) { $mirrorList += "https://cdn.jsdelivr.net/gh/$Repo@mirror/$setupName" }
if ($Mirrors) { $mirrorList += $Mirrors }
$mirrorList = @($mirrorList | Where-Object { $_ } | Select-Object -Unique)
$mirrorJson = if ($mirrorList.Count -gt 0) { ($mirrorList | ForEach-Object { '"' + (JsonEscape $_) + '"' }) -join ', ' } else { '' }
$updateJson = @"
{
  "schema": 2,
  "version": "$Version",
  "notes": "$(JsonEscape $Notes)",
  "setup": "$setupName",
  "sha256": "$setupSha",
  "size": $setupSize,
  "url": "$baseUrl/$setupName",
  "mirrors": [$mirrorJson],
  "page": "https://github.com/$Repo/releases/tag/v$Version"
}
"@
[System.IO.File]::WriteAllText((Join-Path $release 'update.json'), $updateJson, (New-Object System.Text.UTF8Encoding($false)))
# Payload for the orphan `mirror` branch -> jsDelivr: /gh/<repo>@mirror/update.json + installer
New-Item -ItemType Directory -Force -Path $mirrorOut | Out-Null
Copy-Item $setupPath (Join-Path $mirrorOut $setupName) -Force
Copy-Item (Join-Path $release 'update.json') (Join-Path $mirrorOut 'update.json') -Force

# Release notes
$privacyUrl = "https://github.com/$Repo/blob/main/docs/PRIVACY.md"
$notesMd = "# CursorMotion v$Version`r`n`r`n$Notes`r`n`r`n## 下载`r`n`r`n- 推荐安装：``$setupName```r`n- 免安装主程序：``$portableName```r`n- 源码：``$sourceName```r`n- 完整备份：``$backupName```r`n- 校验：``SHA256SUMS.txt```r`n`r`n## Code signing policy`r`n`r`nFree code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org).`r`n`r`n- Committers and reviewers: [YanceyW](https://github.com/YanceyW) (repository owner)`r`n- Approvers: [YanceyW](https://github.com/YanceyW) (repository owner)`r`n- Privacy policy: [$privacyUrl]($privacyUrl)`r`n"
[System.IO.File]::WriteAllText((Join-Path $release 'RELEASE_NOTES.md'), $notesMd, (New-Object System.Text.UTF8Encoding($false)))

# Backup zip (installer + portable + source + docs + checksums + update.json)
$stage2 = Join-Path $root 'build\_pkg_backup'
if (Test-Path $stage2) { Remove-Item -LiteralPath $stage2 -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage2 | Out-Null
foreach ($f in @($setupName, $portableName, $sourceName, 'README.md', 'INSTALL.txt', 'SHA256SUMS.txt', 'update.json')) {
    Copy-Item (Join-Path $release $f) (Join-Path $stage2 $f) -Force
}
New-ZipFromDir $stage2 $backupPath
Remove-Item -LiteralPath $stage2 -Recurse -Force
$backupSha = Sha256Lower $backupPath

if (-not $NoBackupCopy) {
    if (-not $BackupDir) { $BackupDir = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'CursorMotion-Backup' }
    New-Item -ItemType Directory -Force -Path $BackupDir | Out-Null
    Get-ChildItem -LiteralPath $BackupDir -File -ErrorAction SilentlyContinue | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force }
    Copy-Item $backupPath (Join-Path $BackupDir $backupName) -Force
    Copy-Item $setupPath (Join-Path $BackupDir $setupName) -Force
    Copy-Item (Join-Path $release 'INSTALL.txt') (Join-Path $BackupDir 'INSTALL.txt') -Force
}

Write-Host "packaged v$Version"
Write-Host "  $setupName sha256=$setupSha"
Write-Host "  $portableName sha256=$portableSha"
Write-Host "  $sourceName sha256=$sourceSha"
Write-Host "  $backupName sha256=$backupSha"
Write-Host "  repo=$Repo"
if ($repoReady) {
    Write-Host "  jsDelivr mirror: https://cdn.jsdelivr.net/gh/$Repo@mirror/update.json"
    Write-Host "  mirror payload:  release\mirror\ (push to orphan 'mirror' branch; publish_github.ps1 does it automatically)"
}
Get-ChildItem -LiteralPath $release -File | Select-Object Name, Length | Format-Table -AutoSize
