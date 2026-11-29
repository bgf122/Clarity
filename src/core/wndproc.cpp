#include "wndproc.h"

#include "game.h"
#include "log.h"
#include "perf.h"

#include <atomic>

namespace prk::wndproc {

namespace {

constexpr int kMaxHandlers = 16;
Handler g_handlers[kMaxHandlers];
const char* g_names[kMaxHandlers];
std::atomic<int> g_count{0};

WNDPROC g_prev = nullptr;
HWND g_hooked = nullptr;
bool g_unicode = false;
std::atomic<DWORD> g_gameThread{0};

// The game is closing (Alt+F4, the window closed): it tears its interface down while the window still gets
// messages - a handler's timer then asked a half-deleted window if it's visible (Window::IsVisible -> a null
// view) and the game crashed on the way out (AnarchyCrashLog.txt). From the first close message on, the
// handlers don't run any more and no other window is hooked.
std::atomic<bool> g_closing{false};

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    g_gameThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    // (Alt+F4: the game takes its interface apart without a WM_CLOSE first - the key and the close command count.)
    if (msg == WM_CLOSE || msg == WM_DESTROY || msg == WM_NCDESTROY || msg == WM_QUIT || (msg == WM_ENDSESSION && wp) ||
        (msg == WM_SYSCOMMAND && (wp & 0xFFF0) == SC_CLOSE) || (msg == WM_SYSKEYDOWN && wp == VK_F4))
        g_closing.store(true, std::memory_order_relaxed);
    if (g_closing.load(std::memory_order_relaxed))
        return g_unicode ? CallWindowProcW(g_prev, hwnd, msg, wp, lp) : CallWindowProcA(g_prev, hwnd, msg, wp, lp);
    const int n = g_count.load(std::memory_order_acquire);
    for (int i = 0; i < n; ++i) {
        LRESULT result = 0;
        perf::Slow slow(g_names[i], msg);
        if (g_handlers[i](hwnd, msg, wp, lp, &result))
            return result;
    }
    return g_unicode ? CallWindowProcW(g_prev, hwnd, msg, wp, lp) : CallWindowProcA(g_prev, hwnd, msg, wp, lp);
}

} // namespace

void Add(Handler handler, const char* name)
{
    const int n = g_count.load();
    if (n >= kMaxHandlers)
        return;
    g_handlers[n] = handler;
    g_names[n] = name;
    g_count.store(n + 1, std::memory_order_release);
}

void Tick()
{
    HWND hwnd = game::GameWindow();
    if (!hwnd || hwnd == g_hooked || g_count.load() == 0 || g_closing.load())
        return;
    g_unicode = IsWindowUnicode(hwnd) != FALSE;
    g_hooked = hwnd;
    const LONG_PTR proc = reinterpret_cast<LONG_PTR>(&Proc);
    g_prev = reinterpret_cast<WNDPROC>(g_unicode ? SetWindowLongPtrW(hwnd, GWLP_WNDPROC, proc)
                                                 : SetWindowLongPtrA(hwnd, GWLP_WNDPROC, proc));
    Log("[wnd] game window %p hooked (previous procedure %p, %d handlers)", hwnd, g_prev, g_count.load());
}

DWORD GameThread()
{
    return g_gameThread.load(std::memory_order_relaxed);
}

} // namespace prk::wndproc
