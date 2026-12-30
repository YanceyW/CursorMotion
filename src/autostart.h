#pragma once
#include "common.h"

bool IsAutostartEnabled();
bool SetAutostartEnabled(bool on);
std::wstring BuildAutostartCommand();
