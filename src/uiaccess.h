#pragma once
#include <string>
#include <vector>

namespace uiaccess {

bool IsCurrentProcessUIAccess();
bool IsInstalled();  // Program Files copy exists
std::wstring InstalledDir();
std::wstring InstalledExe();
std::wstring LocalFallbackExe();

// UI helpers: spawn a UAC-elevated helper process (return false if the user cancelled UAC).
bool LaunchInstall(bool quiet);
bool LaunchRemove();
bool LaunchCleanupAndWait();

// Returns -1 when args contain no uiaccess CLI command.
int CliMain(const std::vector<std::wstring>& args);

}  // namespace uiaccess
