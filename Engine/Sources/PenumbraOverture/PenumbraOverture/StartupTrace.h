/*
 * Small synchronous startup trace used to diagnose loading-screen stalls.
 * Writes each record immediately so a hard hang still leaves the last stage.
 */
#ifndef PENUMBRA_STARTUP_TRACE_H
#define PENUMBRA_STARTUP_TRACE_H

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>

inline bool PenumbraStartupTraceEnabled()
{
    // Startup tracing was added while recovering the x64 port and is extremely
    // expensive if left enabled in the per-frame physics path: every record
    // opens, flushes and closes a file. Keep diagnostics available, but make
    // them explicitly opt-in for normal gameplay. The render-trace switch is
    // accepted too so the diagnostic command previously given to testers still
    // collects the startup/physics log alongside render statistics.
    static const bool enabled = []() {
        const char* startup = std::getenv("PENUMBRA_STARTUP_TRACE");
        if (startup && startup[0] == '1') return true;
        const char* render = std::getenv("PENUMBRA_LEVEL_RENDER_TRACE");
        return render && render[0] == '1';
    }();
    return enabled;
}

inline void PenumbraStartupTrace(const char* format, ...)
{
    if (!PenumbraStartupTraceEnabled()) return;
    using clock_type = std::chrono::steady_clock;
    static const clock_type::time_point origin = clock_type::now();
    static std::mutex traceMutex;
    const std::lock_guard<std::mutex> lock(traceMutex);

    FILE* file = NULL;
#if defined(_MSC_VER)
    if (fopen_s(&file, "PenumbraStartup.trace.log", "ab") != 0) file = NULL;
#else
    file = std::fopen("PenumbraStartup.trace.log", "ab");
#endif
    if (!file) return;

    const double elapsedMs = std::chrono::duration<double, std::milli>(clock_type::now() - origin).count();
    std::fprintf(file, "[%12.3f ms] ", elapsedMs);
    va_list args;
    va_start(args, format);
    std::vfprintf(file, format, args);
    va_end(args);
    std::fflush(file);
    std::fclose(file);
}

#endif /* PENUMBRA_STARTUP_TRACE_H */
