#include "log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <share.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace prk {

namespace {
CRITICAL_SECTION g_lock;
FILE* g_file = nullptr;
} // namespace

const std::wstring& ModuleDir()
{
    static std::wstring dir = [] {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, MAX_PATH);
        std::wstring s(path);
        return s.substr(0, s.find_last_of(L"\\/") + 1);
    }();
    return dir;
}

void LogInit()
{
    InitializeCriticalSection(&g_lock);
    // A game each its own file: with several running from one folder, the second takes Clarity-2.log and so on (they
    // used to write over each other's lines in one file). A log that's open can't be written by another.
    for (int n = 1; n <= 9 && !g_file; ++n) {
        const std::wstring path = ModuleDir() + (n == 1 ? L"Clarity.log" : L"Clarity-" + std::to_wstring(n) + L".log");
        // The last session's log is kept: after a crash the game is started again and the new log replaced it.
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
        g_file = _wfsopen(path.c_str(), L"w", _SH_DENYWR);
    }
}

void Log(const char* fmt, ...)
{
    if (!g_file)
        return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    EnterCriticalSection(&g_lock);
    fprintf(g_file, "%02d:%02d:%02d.%03d ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list args;
    va_start(args, fmt);
    vfprintf(g_file, fmt, args);
    va_end(args);
    fputc('\n', g_file);
    fflush(g_file);
    LeaveCriticalSection(&g_lock);
}

} // namespace prk
