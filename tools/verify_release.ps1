param(
    [string]$Root = '',
    [switch]$RequireSigned,
    [switch]$IncludeRelease,
    [string]$ExpectedSigner = 'SignPath Foundation',
    [switch]$AllowMissingTimestamp
)

$ErrorActionPreference = 'Stop'
if (-not $Root) {
    $Root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
} else {
    $Root = (Resolve-Path -LiteralPath $Root).Path
}

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Get-AppVersion {
    $common = [System.IO.File]::ReadAllText((Join-Path $Root 'src\common.h'), [System.Text.Encoding]::UTF8)
    $m = [regex]::Match($common, 'kAppVersion\[\]\s*=\s*L"([^"]+)"')
    if (-not $m.Success) { throw 'kAppVersion not found in src\common.h' }
    return $m.Groups[1].Value
}

Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

public static class CursorMotionPeResource {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr LoadLibraryExW(string lpFileName, IntPtr hFile, uint dwFlags);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool FreeLibrary(IntPtr hModule);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr FindResourceW(IntPtr hModule, IntPtr lpName, IntPtr lpType);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint SizeofResource(IntPtr hModule, IntPtr hResInfo);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr LoadResource(IntPtr hModule, IntPtr hResInfo);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr LockResource(IntPtr hResData);

    public static string Sha256OfResource(string path, int resourceName, int resourceType) {
        const uint LOAD_LIBRARY_AS_DATAFILE = 0x00000002;
        IntPtr h = LoadLibraryExW(path, IntPtr.Zero, LOAD_LIBRARY_AS_DATAFILE);
        if (h == IntPtr.Zero) throw new Exception("LoadLibraryEx failed: " + Marshal.GetLastWin32Error());
        try {
            IntPtr info = FindResourceW(h, new IntPtr(resourceName), new IntPtr(resourceType));
            if (info == IntPtr.Zero) throw new Exception("FindResource failed: " + Marshal.GetLastWin32Error());
            uint size = SizeofResource(h, info);
            if (size == 0) throw new Exception("SizeofResource failed: " + Marshal.GetLastWin32Error());
            IntPtr res = LoadResource(h, info);
            IntPtr data = LockResource(res);
            if (data == IntPtr.Zero) throw new Exception("LockResource failed: " + Marshal.GetLastWin32Error());
            byte[] buf = new byte[size];
            Marshal.Copy(data, buf, 0, (int)size);
            using (SHA256 sha = SHA256.Create()) {
                byte[] digest = sha.ComputeHash(buf);
                return BitConverter.ToString(digest).Replace("-", "").ToLowerInvariant();
            }
        } finally {
            FreeLibrary(h);
        }
    }
}
"@

function Test-PeMetadata([string]$Path, [string]$Label, [string]$Version, [string]$OriginalFilename) {
    if (-not (Test-Path -LiteralPath $Path)) { throw "$Label missing: $Path" }
    $vi = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($Path)
    if ($vi.ProductName -ne 'CursorMotion') { throw "$Label ProductName='$($vi.ProductName)' expected 'CursorMotion'" }
    if ($vi.ProductVersion -ne $Version) { throw "$Label ProductVersion='$($vi.ProductVersion)' expected '$Version'" }
    if ($vi.FileVersion -ne $Version) { throw "$Label FileVersion='$($vi.FileVersion)' expected '$Version'" }
    if ($vi.OriginalFilename -ne $OriginalFilename) { throw "$Label OriginalFilename='$($vi.OriginalFilename)' expected '$OriginalFilename'" }
    Write-Host "  version metadata OK: $Label ProductName=$($vi.ProductName) ProductVersion=$($vi.ProductVersion) FileVersion=$($vi.FileVersion)"
}

function Test-Signature([string]$Path, [string]$Label) {
    if (-not (Test-Path -LiteralPath $Path)) { throw "$Label missing: $Path" }
    $sig = Get-AuthenticodeSignature -FilePath $Path
    if ($RequireSigned) {
        if ($sig.Status -ne 'Valid') {
            throw "$Label signature invalid: status=$($sig.Status) msg=$($sig.StatusMessage)"
        }
        $subject = if ($sig.SignerCertificate) { $sig.SignerCertificate.Subject } else { '' }
        if (-not $subject) { throw "$Label has no signer certificate" }
        if ($ExpectedSigner -and ($subject -notmatch [regex]::Escape($ExpectedSigner))) {
            throw "$Label signer '$subject' does not contain expected '$ExpectedSigner'"
        }
        if (-not $AllowMissingTimestamp -and -not $sig.TimeStamperCertificate) {
            throw "$Label has no timestamp certificate"
        }
        Write-Host "  signed OK: $Label [$subject]"
    } else {
        Write-Host "  signature (info): $Label status=$($sig.Status)"
    }
}

$ver = Get-AppVersion
$mainExe = Join-Path $Root 'dist\CursorMotion.exe'
$setupExe = Join-Path $Root 'dist\CursorMotionSetup.exe'
Test-PeMetadata $mainExe 'CursorMotion.exe' $ver 'CursorMotion.exe'
Test-PeMetadata $setupExe 'CursorMotionSetup.exe' $ver 'CursorMotionSetup.exe'
Test-Signature $mainExe 'CursorMotion.exe'
Test-Signature $setupExe 'CursorMotionSetup.exe'

$mainHash = Get-Sha256 $mainExe
$embeddedHash = [CursorMotionPeResource]::Sha256OfResource($setupExe, 301, 10)
if ($embeddedHash -ne $mainHash) {
    throw "Embedded setup payload mismatch: setup resource=$embeddedHash dist main=$mainHash"
}
Write-Host "  embedded payload matches dist main: $mainHash"

if ($IncludeRelease) {
    $release = Join-Path $Root 'release'
    $relSetup = Join-Path $release "CursorMotionSetup-v$ver.exe"
    $relPortable = Join-Path $release "CursorMotion-portable-v$ver.exe"
    Test-Signature $relSetup "release CursorMotionSetup-v$ver.exe"
    Test-Signature $relPortable "release CursorMotion-portable-v$ver.exe"

    $relSetupHash = Get-Sha256 $relSetup
    $relPortableHash = Get-Sha256 $relPortable
    if ($relSetupHash -ne (Get-Sha256 $setupExe)) { throw 'release setup does not match dist setup' }
    if ($relPortableHash -ne $mainHash) { throw 'release portable does not match dist main' }
    $relEmbedded = [CursorMotionPeResource]::Sha256OfResource($relSetup, 301, 10)
    if ($relEmbedded -ne $relPortableHash) {
        throw "Release setup embedded payload mismatch: resource=$relEmbedded portable=$relPortableHash"
    }

    $updatePath = Join-Path $release 'update.json'
    if (-not (Test-Path -LiteralPath $updatePath)) { throw 'release\update.json missing' }
    $upd = Get-Content -LiteralPath $updatePath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($upd.version -ne $ver) { throw "update.json version=$($upd.version) expected=$ver" }
    if ($upd.setup -ne "CursorMotionSetup-v$ver.exe") { throw "update.json setup=$($upd.setup) unexpected" }
    if ([int64]$upd.size -ne (Get-Item -LiteralPath $relSetup).Length) { throw 'update.json size mismatch' }
    if (([string]$upd.sha256).ToLowerInvariant() -ne $relSetupHash) { throw 'update.json sha256 mismatch' }
    $mirrorUrls = @($upd.mirrors)
    if ($mirrorUrls.Count -lt 1) { throw 'update.json mirrors missing' }
    foreach ($mu in $mirrorUrls) {
        if ([string]$mu -notmatch '^https://') { throw "update.json mirror must be HTTPS: $mu" }
    }
    if (-not ($mirrorUrls | Where-Object { $_ -match '^https://gh-proxy\.com/' })) {
        throw 'update.json mirrors missing gh-proxy.com installer mirror'
    }
    if (-not ($mirrorUrls | Where-Object { $_ -match '^https://ghproxy\.net/' })) {
        throw 'update.json mirrors missing ghproxy.net installer mirror'
    }

    $mirrorDir = Join-Path $release 'mirror'
    $mirrorSetup = Join-Path $mirrorDir $upd.setup
    $mirrorJson = Join-Path $mirrorDir 'update.json'
    if (-not (Test-Path -LiteralPath $mirrorSetup)) { throw 'release\mirror installer missing' }
    if (-not (Test-Path -LiteralPath $mirrorJson)) { throw 'release\mirror\update.json missing' }
    if ((Get-Sha256 $mirrorSetup) -ne $relSetupHash) { throw 'mirror installer hash mismatch' }
    $mupd = Get-Content -LiteralPath $mirrorJson -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($mupd.version -ne $upd.version -or $mupd.setup -ne $upd.setup -or
        [int64]$mupd.size -ne [int64]$upd.size -or ([string]$mupd.sha256).ToLowerInvariant() -ne $relSetupHash) {
        throw 'mirror update.json does not match release update.json'
    }

    $sumsPath = Join-Path $release 'SHA256SUMS.txt'
    if (-not (Test-Path -LiteralPath $sumsPath)) { throw 'release\SHA256SUMS.txt missing' }
    foreach ($line in (Get-Content -LiteralPath $sumsPath -Encoding UTF8)) {
        if (-not $line.Trim()) { continue }
        $m = [regex]::Match($line, '^([0-9a-fA-F]{64})\s+(.+?)\s*$')
        if (-not $m.Success) { throw "bad SHA256SUMS line: $line" }
        $expected = $m.Groups[1].Value.ToLowerInvariant()
        $name = $m.Groups[2].Value
        $file = Join-Path $release $name
        if (-not (Test-Path -LiteralPath $file)) { throw "SHA256SUMS asset missing: $name" }
        if ((Get-Sha256 $file) -ne $expected) { throw "SHA256SUMS hash mismatch: $name" }
    }
    Write-Host "  release manifests, mirror and SHA256SUMS OK (v$ver)"
}

Write-Host 'verify_release OK'
