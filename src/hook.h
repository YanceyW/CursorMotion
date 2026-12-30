#pragma once
#include "common.h"
#include <atomic>
#include <thread>

class MouseHook {
public:
    bool Start();
    void Stop();
    bool Pop(MouseEvent& ev);
    HANDLE WakeEvent() const { return wakeEvent_; }

private:
    static constexpr uint32_t kCap = 4096;
    MouseEvent ring_[kCap];
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    std::thread thread_;
    DWORD threadId_ = 0;
    HHOOK hook_ = nullptr;
    HANDLE wakeEvent_ = nullptr;
    std::atomic<bool> installed_{false};

    static LRESULT CALLBACK Proc(int nCode, WPARAM wParam, LPARAM lParam);
    void Push(bool force, const MouseEvent& ev);
    void Run();
};
