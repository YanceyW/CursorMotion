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
        '• 修复任务栏应用缩略图、Windows 开始菜单、Windows 搜索等高层级界面上鼠标指针消失的问题：当目标窗口 band 高于覆盖层时，自动切换为按当前主题与 DPI 运行时生成的主题系统箭头兜底（白轮廓 + 主题色内芯，热点对齐箭头尖端），离开后立即恢复覆盖层自绘与全部特效。',
        '• 高阶层级兜底只替换系统箭头槽位，其它 15 个系统光标槽位保持 Windows 原版可见与正确语义；普通桌面、窗口、任务栏、托盘菜单等仍使用覆盖层自绘主题指针和指针摆头、按压回弹、拖拽、拖尾、光晕、点击、滚轮提示等全部动态与附加特效。',
        '• UIAccess 增强显示继续将覆盖层提升到 band 2，并按目标窗口 band 自动选择覆盖层自绘或主题系统箭头兜底，无需常驻全局主题光标；退出、暂停与锁屏后仍完整恢复系统光标。',
        '• 包含 v1.0.3 的全部功能与更新协议兼容（内置更新源、多镜像下载与自动检查更新）；已安装旧版本的用户可直接在软件内检查更新升级。'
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
# Mainland-China mirrors: jsDelivr only serves the small update.json (it rejects .exe files with
# HTTP 403), so installer downloads go through GitHub release accelerators that verify SHA-256.
$mirrorList = @()
if ($repoReady) {
    $official = "https://github.com/$Repo/releases/download/v$Version/$setupName"
    $mirrorList += "https://gh-proxy.com/$official"
    $mirrorList += "https://ghproxy.net/$official"
}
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
$notesMd = "# CursorMotion v$Version`r`n`r`n$Notes`r`n`r`n## 下载`r`n`r`n- 推荐安装：``$setupName```r`n- 免安装主程序：``$portableName```r`n- 源码：``$sourceName```r`n- 完整备份：``$backupName```r`n- 校验：``SHA256SUMS.txt```r`n`r`n## 签名说明`r`n`r`n当前发布包沿用此前的未签名发布方式；安装时按需生成的 UIAccess「增强显示」副本仍使用仅本机信任的自签证书签名。`r`n"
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
    Write-Host "  jsDelivr manifest mirror: https://fastly.jsdelivr.net/gh/$Repo@mirror/update.json"
    Write-Host "  installer mirrors:       gh-proxy.com / ghproxy.net (written into update.json)"
    Write-Host "  mirror payload:          release\mirror\ (push to orphan 'mirror' branch; publish_github.ps1 does it automatically)"
}
Get-ChildItem -LiteralPath $release -File | Select-Object Name, Length | Format-Table -AutoSize
