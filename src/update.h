#pragma once
#include <windows.h>
#include <atomic>
#include <string>
#include <vector>

namespace updater {

struct Manifest {
    std::wstring version;
    std::wstring notes;
    std::wstring setup;
    std::wstring sha256;
    std::wstring url;
    std::wstring page;
    std::vector<std::wstring> mirrors;
    long long size = 0;
    bool valid = false;
};

// True when this build/config has a real update source (not the placeholder owner/repo).
bool HasUpdateSource();
// True when the compiled build itself embeds a real repository or mirror.
bool HasCompiledUpdateSource();
std::wstring CompiledRepo();
std::wstring CompiledMirror();
// Diagnostic text for --update-info (no network, no dialogs).
std::string UpdateInfoText();

// Human-readable formatting shared by the update UI and self tests.
std::wstring FormatByteSize(unsigned long long bytes);
std::wstring FormatSpeed(double bytesPerSec);
std::wstring FormatEta(long long seconds);

// Single source of truth for manifest candidates. Existing endpoints must never be removed or
// renamed (old clients still query them); new fallbacks may only be appended.
std::vector<std::wstring> BuildManifestUrls();
// Fetches all available manifest candidates and returns the highest-versioned valid manifest.
// Silent (no UI); safe to call from a background worker with an optional cancel flag.
bool FetchLatestManifest(Manifest& out, const std::atomic<bool>* cancel = nullptr);
bool SelfTestManifestContract();

// Persists the last auto-notified version in update_state.ini so a version is only announced once.
std::wstring GetNotifiedUpdateVersion();
bool SetNotifiedUpdateVersion(const std::wstring& version);
void PruneNotifiedUpdateVersion();
bool ShouldNotifyForVersion(const std::wstring& foundVersion, const std::wstring& notifiedVersion);
bool SelfTestAutoUpdateState();

// Opens the graphical update window: checks the manifest, shows release notes, downloads with
// progress/speed/ETA (cancellable), verifies size + SHA-256 and launches the installer when confirmed.
// Runs its own modal loop; safe to call from the tray menu or the settings dialog.
// When preloaded is non-null the dialog skips the manifest fetch and shows that result directly.
void CheckAndPrompt(HWND owner, const Manifest* preloaded = nullptr);

// Diagnostic: fetch + parse a manifest URL, optionally download and verify the setup payload.
// Returns 0 on success. Writes a human-readable report to outPath when non-empty.
int RunUpdateSelfTest(const std::wstring& manifestUrl, const std::wstring& outPath);

// Offline validation tests for manifest fields and URL/path hardening.
bool SelfTestManifestValidation();

}  // namespace updater
