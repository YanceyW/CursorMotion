param(
    [Parameter(Mandatory = $true)][string]$Owner,
    [string]$Repo = 'CursorMotion',
    [string]$Tag = '',
    [string]$Notes = '',
    [switch]$SkipBuild,
    [switch]$CreateRepo,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Set-Location $root

$common = [System.IO.File]::ReadAllText((Join-Path $root 'src\common.h'), [System.Text.Encoding]::UTF8)
$m = [regex]::Match($common, 'kAppVersion\[\]\s*=\s*L"([^"]+)"')
if (-not $m.Success) { throw 'kAppVersion not found in src\common.h' }
$Version = $m.Groups[1].Value
if (-not $Tag) { $Tag = "v$Version" }
$slug = "$Owner/$Repo"

if (-not (Test-Path (Join-Path $root '.git'))) {
    & git init -b main | Out-Host
}
try { & git config user.name | Out-Null } catch { }
if (-not (& git config user.name 2>$null)) { & git config user.name 'CursorMotion release' | Out-Null }
if (-not (& git config user.email 2>$null)) { & git config user.email 'cursormotion@users.noreply.github.com' | Out-Null }

if (-not $SkipBuild) {
    & (Join-Path $root 'tools\package_release.ps1') -Repo $slug -Notes $Notes -NoBackupCopy
    if ($LASTEXITCODE -ne 0) { throw 'package failed' }
} elseif (-not (Test-Path (Join-Path $root "release\CursorMotionSetup-v$Version.exe"))) {
    & (Join-Path $root 'tools\package_release.ps1') -Repo $slug -Notes $Notes -SkipBuild -NoBackupCopy
    if ($LASTEXITCODE -ne 0) { throw 'package failed' }
}

& git add -A | Out-Host
$changes = (& git status --porcelain)
if ($changes) {
    & git commit -m "release: CursorMotion $Tag" | Out-Host
}
$existingTag = (& git tag -l $Tag)
if (-not $existingTag) { & git tag -a $Tag -m "CursorMotion $Tag" | Out-Host }

if ($DryRun) {
    Write-Host "DryRun: repo=$slug tag=$Tag ready. Run without -DryRun to push and create the GitHub release."
    exit 0
}

$gh = Get-Command gh -ErrorAction SilentlyContinue
$hasGhAuth = $false
if ($gh) {
    & gh auth status *> $null
    $hasGhAuth = ($LASTEXITCODE -eq 0)
}

$remote = (& git remote 2>$null)
if (-not ($remote -contains 'origin')) {
    if (-not ($gh -and $hasGhAuth)) {
        Write-Warning ("> gh CLI 未安装或未登录（gh auth login）。已完成本地提交与 tag $Tag。`n" +
            "请手动创建 GitHub 仓库 $slug 后执行：`n" +
            "  git remote add origin https://github.com/$slug.git`n" +
            "  git push -u origin main`n" +
            "  git push origin $Tag`n" +
            "并把 release\ 目录下的文件上传到 Release（可用 GitHub 网页手动上传，或安装 gh 后运行本脚本）。")
        exit 0
    }
    if ($CreateRepo) {
        & gh repo create $slug --public --source . --remote origin | Out-Host
    } else {
        & git remote add origin "https://github.com/$slug.git" | Out-Host
    }
}

& git push -u origin HEAD | Out-Host
& git push origin $Tag | Out-Host
if ($LASTEXITCODE -ne 0) { throw 'git push failed（请检查 GitHub 登录/网络）' }

# Orphan `mirror` branch -> jsDelivr (cdn.jsdelivr.net/gh/<repo>@mirror/update.json) for mainland China.
$mirrorSource = Join-Path $root 'release\mirror'
if (Test-Path (Join-Path $mirrorSource 'update.json')) {
    $mirrorWt = Join-Path $root 'build\_mirror_wt'
    $prevEap = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'  # git writes progress to stderr; avoid NativeCommandError under 'Stop'
    try {
        if (Test-Path $mirrorWt) { & git worktree remove --force $mirrorWt | Out-Null; Remove-Item -LiteralPath $mirrorWt -Recurse -Force -ErrorAction SilentlyContinue }
        & git worktree add --detach $mirrorWt | Out-Null
        if ($LASTEXITCODE -eq 0) {
            & git -C $mirrorWt checkout --orphan mirror | Out-Null
            Get-ChildItem -LiteralPath $mirrorWt -Force | Where-Object { $_.Name -ne '.git' } | Remove-Item -Recurse -Force
            Copy-Item (Join-Path $mirrorSource '*') $mirrorWt -Force
            & git -C $mirrorWt add -A | Out-Null
            & git -C $mirrorWt commit -m "mirror: CursorMotion $Tag" | Out-Null
            & git -C $mirrorWt push --force origin HEAD:refs/heads/mirror | Out-Host
            if ($LASTEXITCODE -eq 0) {
                Write-Host "Mirror branch published (jsDelivr, mainland China): https://cdn.jsdelivr.net/gh/$slug@mirror/update.json"
            } else {
                Write-Warning "mirror 分支推送失败；可手动把 release\mirror\ 推到名为 mirror 的孤儿分支。"
            }
        }
    } catch {
        Write-Warning ("发布 mirror 分支失败：" + $_.Exception.Message)
    } finally {
        $ErrorActionPreference = $prevEap
        if (Test-Path $mirrorWt) { & git worktree remove --force $mirrorWt | Out-Null; Remove-Item -LiteralPath $mirrorWt -Recurse -Force -ErrorAction SilentlyContinue }
    }
}

if ($gh -and $hasGhAuth) {
    $assets = @()
    $assets += (Join-Path $root "release\CursorMotionSetup-v$Version.exe")
    $assets += (Join-Path $root "release\CursorMotion-portable-v$Version.exe")
    Get-ChildItem (Join-Path $root 'release') -Filter 'CursorMotion-v*-source.zip' | ForEach-Object { $assets += $_.FullName }
    Get-ChildItem (Join-Path $root 'release') -Filter 'CursorMotion-v*-backup-*.zip' | ForEach-Object { $assets += $_.FullName }
    $assets += (Join-Path $root 'release\update.json')
    $assets += (Join-Path $root 'release\SHA256SUMS.txt')
    $assets += (Join-Path $root 'release\INSTALL.txt')
    & gh release create $Tag $assets --title "CursorMotion $Tag" --notes-file (Join-Path $root 'release\RELEASE_NOTES.md') | Out-Host
    Write-Host "Released: https://github.com/$slug/releases/tag/$Tag"
} else {
    Write-Warning "已推送代码与 tag $Tag。未检测到已登录的 gh CLI，请到 GitHub 仓库手动创建 Release 并上传 release\ 下的文件。"
}
