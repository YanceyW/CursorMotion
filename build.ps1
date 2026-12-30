param(
    [switch]$SkipSetup,
    [switch]$SkipMain,
    [switch]$NoLto,
    [string]$Repo = '',
    [string]$Mirror = ''
)
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

function Find-MingwBin {
    $g = Get-Command g++.exe -ErrorAction SilentlyContinue
    if ($g) { return (Split-Path $g.Source -Parent) }
    $cands = Get-ChildItem "$env:LOCALAPPDATA\Microsoft\WinGet\Packages" -Directory -Filter 'BrechtSanders.WinLibs*' -ErrorAction SilentlyContinue |
        ForEach-Object { Join-Path $_.FullName 'mingw64\bin' } | Where-Object { Test-Path (Join-Path $_ 'g++.exe') }
    if ($cands) { return $cands[0] }
    throw 'MinGW g++ not found'
}

$bin = Find-MingwBin
$gpp = Join-Path $bin 'g++.exe'
$windres = Join-Path $bin 'windres.exe'
Write-Host "MinGW: $bin"

New-Item -ItemType Directory -Force -Path build, dist, src\assets | Out-Null

# Parse versions from source and generate PE VERSIONINFO resources so SignPath
# metadata restrictions (product-name/product-version/file-version) can be enforced.
function Read-SourceVersion([string]$relPath, [string]$pattern) {
    $src = [System.IO.File]::ReadAllText((Join-Path $root $relPath), [System.Text.Encoding]::UTF8)
    $m = [regex]::Match($src, $pattern)
    if (-not $m.Success) { throw "version not found in $relPath" }
    return $m.Groups[1].Value
}
$appVersion = Read-SourceVersion 'src\common.h' 'kAppVersion\[\]\s*=\s*L"([^"]+)"'
$setupVersion = Read-SourceVersion 'setup\setup_main.cpp' 'kSetupVersion\[\]\s*=\s*L"([^"]+)"'
if ($setupVersion -ne $appVersion) { throw "Version mismatch: src/common.h kAppVersion=$appVersion setup/setup_main.cpp kSetupVersion=$setupVersion" }
if ($appVersion -notmatch '^(\d+)\.(\d+)\.(\d+)$') { throw "Unsupported version format '$appVersion' (expected X.Y.Z)" }
$verQuad = "$($Matches[1]),$($Matches[2]),$($Matches[3]),0"
function Write-VersionResource([string]$Path, [string]$Description, [string]$InternalName, [string]$OriginalFilename, [string]$Version, [string]$Quad) {
    $content = @"
#include <winver.h>
1 VERSIONINFO
FILEVERSION $Quad
PRODUCTVERSION $Quad
FILEFLAGSMASK 0x3fL
FILEFLAGS 0x0L
FILEOS VOS_NT_WINDOWS32
FILETYPE VFT_APP
FILESUBTYPE 0x0L
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "040904b0"
        BEGIN
            VALUE "CompanyName", "YanceyW"
            VALUE "FileDescription", "$Description"
            VALUE "FileVersion", "$Version"
            VALUE "InternalName", "$InternalName"
            VALUE "LegalCopyright", "MIT License"
            VALUE "OriginalFilename", "$OriginalFilename"
            VALUE "ProductName", "CursorMotion"
            VALUE "ProductVersion", "$Version"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x0409, 1200
    END
END
"@
    [System.IO.File]::WriteAllText($Path, $content + "`r`n", (New-Object System.Text.UTF8Encoding($false)))
}
$appVersionRc = Join-Path $root 'build\app_version.rc'
$setupVersionRc = Join-Path $root 'build\setup_version.rc'
Write-VersionResource $appVersionRc 'CursorMotion' 'CursorMotion' 'CursorMotion.exe' $appVersion $verQuad
Write-VersionResource $setupVersionRc 'CursorMotion Setup' 'CursorMotionSetup' 'CursorMotionSetup.exe' $appVersion $verQuad
& $windres $appVersionRc -O coff -o (Join-Path $root 'build\app_version_res.o')
if ($LASTEXITCODE -ne 0) { throw 'windres app_version.rc failed' }
& $windres $setupVersionRc -O coff -o (Join-Path $root 'build\setup_version_res.o')
if ($LASTEXITCODE -ne 0) { throw 'windres setup_version.rc failed' }
Write-Host "PE version metadata: ProductName=CursorMotion ProductVersion=$appVersion FileVersion=$appVersion"

# Patched specs: drop MinGW's auto default-manifest (app.rc embeds the real one)
$specsPath = Join-Path $root 'build\nodefmanifest.specs'
$specs = ((& $gpp -dumpspecs) -join "`n")
$specs = [regex]::Replace($specs, '%\{!shared:%:if-exists\(default-manifest\.o%s\)\}', '')
Set-Content -Path $specsPath -Value $specs -Encoding UTF8

# Generate app icon once from assets\cursors\arrow.svg (tools\make_icon.ps1)
$icoPath = Join-Path $root 'src\assets\app.ico'
if (-not (Test-Path $icoPath)) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'tools\make_icon.ps1')
    if (-not (Test-Path $icoPath)) { throw 'app icon generation failed' }
}

# Resources for main app
Push-Location src
& $windres app.rc -O coff -o ..\build\app_res.o
$wr = $LASTEXITCODE
Pop-Location
if ($wr -ne 0) { throw 'windres app.rc failed' }

# Extract cursor SVG path data -> build\cursor_svg_data.inc (single vector source: assets\cursors\*.svg)
$cursorKinds = @('arrow', 'ibeam', 'hand', 'wait', 'appstarting', 'cross', 'up', 'sizens', 'sizewe',
    'sizenwse', 'sizenesw', 'sizeall', 'no', 'help', 'pin', 'person')
$cursorDir = Join-Path $root 'assets\cursors'
function Format-CursorW([string[]]$parts) {
    $joined = ($parts | Where-Object { $_ -and $_.Length -gt 0 }) -join ' '
    if (-not $joined) { return 'nullptr' }
    return 'LR"(' + $joined + ')"'
}
$inc = New-Object System.Text.StringBuilder
[void]$inc.AppendLine('// Generated by build.ps1 from assets/cursors/*.svg. Do not edit by hand.')
[void]$inc.AppendLine('struct SvgCursorDef {')
[void]$inc.AppendLine('    const wchar_t* outer;')
[void]$inc.AppendLine('    const wchar_t* inner;')
[void]$inc.AppendLine('    const wchar_t* core;')
[void]$inc.AppendLine('    const wchar_t* spin;')
[void]$inc.AppendLine('    float spinCx;')
[void]$inc.AppendLine('    float spinCy;')
[void]$inc.AppendLine('    const wchar_t* hole;')
[void]$inc.AppendLine('};')
[void]$inc.AppendLine('inline constexpr SvgCursorDef kSvgCursors[16] = {')
$inv = [System.Globalization.CultureInfo]::InvariantCulture
foreach ($k in $cursorKinds) {
    $svgPath = Join-Path $cursorDir "$k.svg"
    if (-not (Test-Path $svgPath)) { throw "missing cursor svg: $svgPath" }
    $text = [System.IO.File]::ReadAllText($svgPath, [System.Text.Encoding]::UTF8)
    $outer = @(); $inner = @(); $core = @(); $spin = @(); $hole = @()
    $spinCx = 0.0; $spinCy = 0.0
    foreach ($m in [regex]::Matches($text, '<path\b[^>]*?/>')) {
        $tag = $m.Value
        $dm = [regex]::Match($tag, 'd="([^"]*)"')
        if (-not $dm.Success) { continue }
        $d = $dm.Groups[1].Value
        $lm = [regex]::Match($tag, 'data-layer="([^"]*)"')
        $layer = if ($lm.Success) { $lm.Groups[1].Value } else { 'core' }
        switch ($layer) {
            'outer' { $outer += $d }
            'inner' { $inner += $d }
            'core' { $core += $d }
            'spin' {
                $spin += $d
                $cxm = [regex]::Match($tag, 'data-cx="([^"]*)"')
                $cym = [regex]::Match($tag, 'data-cy="([^"]*)"')
                if ($cxm.Success) { $spinCx = [double]::Parse($cxm.Groups[1].Value, $inv) }
                if ($cym.Success) { $spinCy = [double]::Parse($cym.Groups[1].Value, $inv) }
            }
            'hole' { $hole += $d }
            default { }
        }
    }
    $cxStr = $spinCx.ToString('0.0###', $inv) + 'f'
    $cyStr = $spinCy.ToString('0.0###', $inv) + 'f'
    [void]$inc.AppendLine("    { $(Format-CursorW $outer), $(Format-CursorW $inner), $(Format-CursorW $core), $(Format-CursorW $spin), $cxStr, $cyStr, $(Format-CursorW $hole) }, // $k")
}
[void]$inc.AppendLine('};')
$incPath = Join-Path $root 'build\cursor_svg_data.inc'
[System.IO.File]::WriteAllText($incPath, $inc.ToString(), (New-Object System.Text.UTF8Encoding($false)))
Write-Host "embedded cursor svg data -> build\cursor_svg_data.inc"

# Main exe
$outExe = Join-Path $root 'dist\CursorMotion.exe'
if (-not $SkipMain) {
    $srcs = Get-ChildItem src -Filter *.cpp | ForEach-Object { $_.FullName }
    $argsList = @("-specs=$specsPath", '-std=c++20', '-O2', '-municode', '-mwindows', '-DUNICODE', '-D_UNICODE', '-finput-charset=UTF-8',
        '-ffunction-sections', '-fdata-sections', '-static', '-static-libgcc', '-static-libstdc++', '-s', '-Isrc', '-Ibuild')
    if (-not $NoLto) { $argsList += '-flto' }
    $repoVal = if ($Repo) { $Repo } else { 'OWNER/CursorMotion' }
    $mirrorVal = if ($Mirror) { $Mirror } else { '' }
    $esc = { param($t) $t.Replace('\', '\\').Replace('"', '\"') }
    $updateCfg = @(
        '#pragma once',
        ('#define CM_UPDATE_REPO "' + (& $esc $repoVal) + '"'),
        ('#define CM_UPDATE_MIRROR "' + (& $esc $mirrorVal) + '"')
    ) -join "`r`n"
    [System.IO.File]::WriteAllText((Join-Path $root 'build\update_config.h'), $updateCfg + "`r`n", (New-Object System.Text.UTF8Encoding($false)))
    $argsList += '-Wl,--gc-sections'
    $argsList += @('-o', $outExe)
    $argsList += $srcs
    $argsList += (Join-Path $root 'build\app_res.o')
    $argsList += (Join-Path $root 'build\app_version_res.o')
    $argsList += @('-ld2d1', '-ldwrite', '-ld3d11', '-ldxgi', '-ldcomp', '-lwindowscodecs', '-lshcore', '-lwtsapi32',
        '-lwinhttp', '-lshell32', '-lole32', '-luuid', '-ladvapi32', '-luser32', '-lgdi32', '-lwinmm', '-lcomdlg32')
    & $gpp @argsList
    if ($LASTEXITCODE -ne 0) { throw 'main exe build failed' }
    $sz = [math]::Round((Get-Item $outExe).Length / 1KB, 1)
    Write-Host "built dist\CursorMotion.exe ($sz KB)"
} else {
    if (-not (Test-Path $outExe)) { throw 'SkipMain requires an existing dist\CursorMotion.exe' }
    Write-Host 'skipped main exe build (reusing dist\CursorMotion.exe)'
}

if (-not $SkipSetup -and (Test-Path (Join-Path $root 'setup\setup_main.cpp'))) {
    Push-Location setup
    & $windres setup.rc -O coff -o ..\build\setup_res.o
    $wr2 = $LASTEXITCODE
    Pop-Location
    if ($wr2 -ne 0) { throw 'windres setup.rc failed' }
    $setupOut = Join-Path $root 'dist\CursorMotionSetup.exe'
    $sargs = @("-specs=$specsPath", '-std=c++20', '-O2', '-municode', '-mwindows', '-DUNICODE', '-D_UNICODE',
        '-ffunction-sections', '-fdata-sections', '-static', '-static-libgcc', '-static-libstdc++', '-s', '-Wl,--gc-sections',
        '-o', $setupOut, (Join-Path $root 'setup\setup_main.cpp'), (Join-Path $root 'build\setup_res.o'),
        (Join-Path $root 'build\setup_version_res.o'),
        '-lole32', '-luuid', '-lshell32', '-ladvapi32', '-luser32', '-lgdi32', '-lcomdlg32', '-lcomctl32')
    & $gpp @sargs
    if ($LASTEXITCODE -ne 0) { throw 'setup exe build failed' }
    $sz2 = [math]::Round((Get-Item $setupOut).Length / 1KB, 1)
    Write-Host "built dist\CursorMotionSetup.exe ($sz2 KB)"
}
