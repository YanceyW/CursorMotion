#pragma once
#include <windows.h>
#include <string>

namespace updater {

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

// Opens the graphical update window: checks the manifest, shows release notes, downloads with
// progress/speed/ETA (cancellable), verifies size + SHA-256 and launches the installer when confirmed.
// Runs its own modal loop; safe to call from the tray menu or the settings dialog.
void CheckAndPrompt(HWND owner);

// Diagnostic: fetch + parse a manifest URL, optionally download and verify the setup payload.
// Returns 0 on success. Writes a human-readable report to outPath when non-empty.
int RunUpdateSelfTest(const std::wstring& manifestUrl, const std::wstring& outPath);

// Offline validation tests for manifest fields and URL/path hardening.
bool SelfTestManifestValidation();

}  // namespace updater
