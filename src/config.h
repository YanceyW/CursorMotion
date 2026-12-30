#pragma once
#include "common.h"
#include <cstdint>

Config GetConfig();
uint64_t GetConfigVersion();
bool SetConfigAndSave(const Config& c);
bool SaveConfigFileAtomic(const Config& c, const std::wstring& path);
void LoadConfig();
bool ConfigFileCreatedOnLoad();
