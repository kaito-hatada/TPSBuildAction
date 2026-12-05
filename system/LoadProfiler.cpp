#include "system/LoadProfiler.h"
#include "system/BuildConfig.h"
#include "system/DebugOutputPath.h"

#include <windows.h>
#include <atomic>
#include <cstdio>
#include <mutex>

namespace LoadProfiler {
namespace {
std::mutex g_mutex;
double g_totals[static_cast<int>(Cat::Count)] = {};
int g_counts[static_cast<int>(Cat::Count)] = {};
double g_lastMark = -1.0;
const char* const kCatNames[] = { "shader", "texture", "model", "clip", "font" };

bool Enabled()
{
#if GAME_ENABLE_DEBUG_UI
    return true;
#else
    static const bool on = DebugOutput::GetEnv("TPS_LOAD_PROFILE") == "1";
    return on;
#endif
}

// プロセスが始まってからの時間(ミリ秒)。
double SinceProcessStartMs()
{
    FILETIME create{}, exitTime{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &create, &exitTime, &kernel, &user);
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    const auto toU64 = [](const FILETIME& f) { return (static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return static_cast<double>(toU64(now) - toU64(create)) / 10000.0;
}

void WriteLine(const char* text)
{
    FILE* fp = nullptr;
    if (fopen_s(&fp, DebugOutput::Path("load_profile.txt").c_str(), "a") == 0 && fp) {
        fputs(text, fp);
        fputc('\n', fp);
        fclose(fp);
    }
}
}

double NowMs()
{
    LARGE_INTEGER freq{}, counter{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

void Add(Cat cat, double ms)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_totals[static_cast<int>(cat)] += ms;
    ++g_counts[static_cast<int>(cat)];
}

void Mark(const char* name)
{
    if (!Enabled()) {
        return;
    }
    const double now = SinceProcessStartMs();
    char line[256];
    if (g_lastMark < 0.0) {
        sprintf_s(line, "== launch ==");
        WriteLine(line);
        g_lastMark = 0.0;
    }
    sprintf_s(line, "  %-28s +%8.1f ms   (from start %8.1f ms)", name, now - g_lastMark, now);
    WriteLine(line);
    g_lastMark = now;
}

void Report(const char* label)
{
    if (!Enabled()) {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    char line[256];
    sprintf_s(line, "  [%s] totals:", label);
    WriteLine(line);
    for (int i = 0; i < static_cast<int>(Cat::Count); ++i) {
        sprintf_s(line, "    %-8s %8.1f ms  (%d)", kCatNames[i], g_totals[i], g_counts[i]);
        WriteLine(line);
        g_totals[i] = 0.0;
        g_counts[i] = 0;
    }
}

}
