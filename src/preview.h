#pragma once
#include "common.h"
#include <string>

int RunRenderPreview(const std::wstring& outPngPath, bool forceWarp);
int RunBenchmark(const std::wstring& outPath);
int RunVerifyLive(const std::wstring& outDir);
