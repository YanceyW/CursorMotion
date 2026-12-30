#include "common.h"
#include "app.h"
#include "selftest.h"
#include "preview.h"
#include "settings_ui.h"
#include "cursor.h"
#include "autostart.h"
#include "overlay.h"
#include "uiaccess.h"
#include "update.h"
#include "util.h"
#include <cstdio>
#include <string>
#include <vector>

namespace {

std::wstring ArgAfter(const std::vector<std::wstring>& args, const std::wstring& flag) {
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == flag) return args[i + 1];
    }
    return L"";
}

std::wstring OptValue(const std::vector<std::wstring>& args, const std::wstring& prefix) {
    for (const auto& a : args) {
        if (a.rfind(prefix, 0) == 0) return a.substr(prefix.size());
    }
    return L"";
}

bool HasArg(const std::vector<std::wstring>& args, const std::wstring& f) {
    for (const auto& a : args) {
        if (a == f) return true;
    }
    return false;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
    // Needed before any cursor bitmap inspection: DPI-unaware processes get DPI-virtualized
    // cursor bitmaps, which loses the tiny per-slot tag pixel.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    if (argv) {
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
        LocalFree(argv);
    }

    std::wstring out = OptValue(args, L"--out=");
    bool forceWarp = HasArg(args, L"--force-warp");

    int uiaRc = uiaccess::CliMain(args);
    if (uiaRc >= 0) return uiaRc;

    if (HasArg(args, L"--cursor-state")) {
        std::string rep = cursor::IsSystemArrowBlank() ? "arrow=blank\r\n" : "arrow=normal\r\n";
        rep += IsSessionLocked() ? "session=locked\r\n" : "session=unlocked\r\n";
        int blanks = 0;
        for (int i = 0; i < kCursorSlotCount; ++i) {
            bool b = cursor::IsSystemCursorBlank(kCursorSlots[i].idc);
            if (b) ++blanks;
            char buf[64];
            snprintf(buf, sizeof(buf), "%ls=%s\r\n", CursorKindName(kCursorSlots[i].kind), b ? "blank" : "normal");
            rep += buf;
        }
        {
            char buf[64];
            snprintf(buf, sizeof(buf), "hidden=%d/%d\r\n", blanks, kCursorSlotCount);
            rep += buf;
        }
        {
            POINT pt{};
            GetCursorPos(&pt);
            MonitorCtx mc;
            if (GetMonitorCtxAtPoint(pt, mc)) {
                char buf[128];
                snprintf(buf, sizeof(buf), "display=%dx%d@%dHz dpi=%u\r\n", mc.monitor.right - mc.monitor.left,
                         mc.monitor.bottom - mc.monitor.top, mc.refreshHz, mc.dpi);
                rep += buf;
            }
        }
        WriteTextStdout(rep.c_str());
        if (!out.empty()) {
            FILE* f = nullptr;
            if (_wfopen_s(&f, out.c_str(), L"wb") == 0) {
                fwrite(rep.data(), 1, rep.size(), f);
                fclose(f);
            }
        }
        return 0;
    }
    if (HasArg(args, L"--selftest")) return RunSelfTest(out);
    if (HasArg(args, L"--render-preview")) return RunRenderPreview(ArgAfter(args, L"--render-preview"), forceWarp);
    if (HasArg(args, L"--render-settings")) return RunRenderSettings(ArgAfter(args, L"--render-settings"));
    if (HasArg(args, L"--benchmark")) return RunBenchmark(out);
    if (HasArg(args, L"--verify-live")) return RunVerifyLive(ArgAfter(args, L"--verify-live"));
    if (HasArg(args, L"--update-selftest"))
        return updater::RunUpdateSelfTest(ArgAfter(args, L"--update-selftest"), out);
    if (HasArg(args, L"--update-info")) {
        const std::string rep = updater::UpdateInfoText();
        WriteTextStdout(rep.c_str());
        if (!out.empty()) {
            FILE* f = nullptr;
            if (_wfopen_s(&f, out.c_str(), L"wb") == 0) {
                fwrite(rep.data(), 1, rep.size(), f);
                fclose(f);
            } else {
                return 1;
            }
        }
        return 0;
    }
    if (HasArg(args, L"--check-update")) {
        updater::CheckAndPrompt(nullptr);
        return 0;
    }
    if (HasArg(args, L"--restore")) {
        cursor::RestoreSystemCursors();
        return 0;
    }
    if (HasArg(args, L"--autostart")) return SetAutostartEnabled(true) ? 0 : 1;
    if (HasArg(args, L"--no-autostart")) return SetAutostartEnabled(false) ? 0 : 1;
    if (HasArg(args, L"--overlay-selftest")) {
        Overlay ov;
        bool ok = ov.Start(hInst, nullptr, forceWarp);
        std::string rep = ok ? "overlay-selftest OK" : "overlay-selftest FAILED";
        rep += ov.UsingWarp() ? " (WARP)" : " (HARDWARE)";
        rep += "\r\n";
        WriteTextStdout(rep.c_str());
        if (!out.empty()) {
            FILE* f = nullptr;
            if (_wfopen_s(&f, out.c_str(), L"wb") == 0) {
                fwrite(rep.data(), 1, rep.size(), f);
                fclose(f);
            }
        }
        ov.Stop();
        return ok ? 0 : 1;
    }
    return RunApp(hInst, forceWarp);
}
