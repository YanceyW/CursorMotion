#include "hook.h"
#include "util.h"

static MouseHook* g_hook = nullptr;

bool MouseHook::Start() {
    g_hook = this;
    installed_.store(false);
    if (!wakeEvent_) wakeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    thread_ = std::thread([this] { Run(); });
    for (int i = 0; i < 200 && !installed_.load(); ++i) Sleep(10);
    return installed_.load();
}

void MouseHook::Stop() {
    if (threadId_) PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
    if (thread_.joinable()) thread_.join();
    threadId_ = 0;
    if (wakeEvent_) {
        CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
    }
    g_hook = nullptr;
}

void MouseHook::Run() {
    threadId_ = GetCurrentThreadId();
    hook_ = SetWindowsHookExW(WH_MOUSE_LL, Proc, GetModuleHandleW(nullptr), 0);
    installed_.store(hook_ != nullptr);
    if (hook_) {
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        UnhookWindowsHookEx(hook_);
        hook_ = nullptr;
    }
}

LRESULT CALLBACK MouseHook::Proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && g_hook) {
        const MSLLHOOKSTRUCT* ms = (const MSLLHOOKSTRUCT*)lParam;
        MouseEvent ev;
        ev.x = (float)ms->pt.x;
        ev.y = (float)ms->pt.y;
        bool force = false;
        switch (wParam) {
            case WM_MOUSEMOVE: ev.type = MouseEventType::Move; break;
            case WM_LBUTTONDOWN: ev.type = MouseEventType::LDown; force = true; break;
            case WM_LBUTTONUP: ev.type = MouseEventType::LUp; force = true; break;
            case WM_RBUTTONDOWN: ev.type = MouseEventType::RDown; force = true; break;
            case WM_RBUTTONUP: ev.type = MouseEventType::RUp; force = true; break;
            case WM_MBUTTONDOWN: ev.type = MouseEventType::MDown; force = true; break;
            case WM_MBUTTONUP: ev.type = MouseEventType::MUp; force = true; break;
            case WM_MOUSEWHEEL:
                ev.type = MouseEventType::Wheel;
                ev.data = (int16_t)HIWORD(ms->mouseData);
                force = true;
                break;
            case WM_MOUSEHWHEEL:
                ev.type = MouseEventType::WheelH;
                ev.data = (int16_t)HIWORD(ms->mouseData);
                force = true;
                break;
            case WM_XBUTTONDOWN:
            case WM_XBUTTONUP:
                ev.type = (wParam == WM_XBUTTONDOWN) ? MouseEventType::XDown : MouseEventType::XUp;
                ev.data = (int)HIWORD(ms->mouseData);  // XBUTTON1 = 1, XBUTTON2 = 2
                force = true;
                break;
            default:
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }
        g_hook->Push(force, ev);
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void MouseHook::Push(bool force, const MouseEvent& ev) {
    uint32_t t = tail_.load(std::memory_order_relaxed);
    uint32_t h = head_.load(std::memory_order_acquire);
    bool wasEmpty = (t == h);
    if (t - h >= kCap) {
        if (!force) return;
        head_.store(h + 1, std::memory_order_release);
    }
    ring_[t & (kCap - 1)] = ev;
    tail_.store(t + 1, std::memory_order_release);
    if (wasEmpty && wakeEvent_) SetEvent(wakeEvent_);
}

bool MouseHook::Pop(MouseEvent& ev) {
    uint32_t h = head_.load(std::memory_order_relaxed);
    if (h == tail_.load(std::memory_order_acquire)) return false;
    ev = ring_[h & (kCap - 1)];
    head_.store(h + 1, std::memory_order_release);
    return true;
}
