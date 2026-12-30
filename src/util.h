#pragma once
#include "common.h"
#include <algorithm>
#include <cstdint>
#include <string>

template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    ComPtr& operator=(ComPtr&& o) noexcept {
        if (this != &o) {
            Reset();
            p_ = o.p_;
            o.p_ = nullptr;
        }
        return *this;
    }
    void Reset() {
        if (p_) {
            p_->Release();
            p_ = nullptr;
        }
    }
    T* Get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
    T** Put() {
        Reset();
        return &p_;
    }
    void Attach(T* p) {
        Reset();
        p_ = p;
    }

private:
    T* p_ = nullptr;
};

inline int64_t QpcNowUs() {
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (int64_t)((double)c.QuadPart * 1000000.0 / (double)freq.QuadPart);
}

inline float Clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float Lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float EaseOutQuad(float t) {
    return 1.0f - (1.0f - t) * (1.0f - t);
}

struct MonitorCtx {
    RECT monitor{};
    RECT work{};
    float scale = 1.0f;
    UINT dpi = 96;
    int refreshHz = 60;
};

bool GetMonitorCtxAtPoint(POINT pt, MonitorCtx& out);
bool IsSessionLocked();
std::wstring GetModulePath();
std::wstring GetExeDirPath();
std::wstring GetAppDataDir();
bool EnsureDir(const std::wstring& dir);
bool FileExists(const std::wstring& path);
bool WriteAllBytes(const std::wstring& path, const void* data, size_t size);
void WriteTextStdout(const char* utf8);
