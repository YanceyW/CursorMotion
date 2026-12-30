#pragma once
#include "common.h"
#include <cstdint>

Config GetConfig();
uint64_t GetConfigVersion();
void SetConfigAndSave(const Config& c);
void LoadConfig();
bool ConfigFileCreatedOnLoad();
