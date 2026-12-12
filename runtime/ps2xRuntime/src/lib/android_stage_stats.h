#pragma once

#if defined(__ANDROID__)
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <sched.h>
#include <time.h>

// One instance per worker, used only when its existing diagnostic switch is on.
// CPU time includes spin. The second field of schedstat is runnable queue delay,
// not sleep time. Android can hide this file, or the kernel may not account delay.
namespace ps2x::diagnostics
{
    struct Window
    {
        using Clock = std::chrono::steady_clock;
        static double threadMs()
        {
            timespec time{};
            return clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time) == 0
                ? 1000.0 * time.tv_sec + time.tv_nsec / 1e6 : -1.0;
        }
        static double runnableMs()
        {
            FILE *f = std::fopen("/proc/thread-self/schedstat", "r");
            if (!f)
                return -1.0;
            unsigned long long running = 0, wait = 0;
            const int fields = std::fscanf(f, "%llu %llu", &running, &wait);
            std::fclose(f);
            return fields == 2 && running ? wait / 1e6 : -1.0;
        }
        Clock::time_point begin = Clock::now();
        double cpu = threadMs(), queued = runnableMs();
        uint32_t samples[9]{}, items = 0;
        double waitMs = 0.0;
        void sample()
        {
            const unsigned id = static_cast<unsigned>(sched_getcpu());
            ++samples[id < 8 ? id : 8];
        }
        void report(const char *stage, Clock::time_point now, const char *waitName = "wait")
        {
            const double current = threadMs(), queue = runnableMs();
            const double elapsed = std::chrono::duration<double, std::milli>(now - begin).count();
            std::fprintf(stderr, "[stage] %s t=%.2f wall=%.0f cpu=%.1f runnable=%.1f %s=%.2f ms n=%u "
                         "cpu0..7/other=%u/%u/%u/%u/%u/%u/%u/%u/%u\n",
                         stage, std::chrono::duration<double>(now.time_since_epoch()).count(), elapsed,
                         cpu >= 0 && current >= cpu ? current - cpu : -1.0,
                         queued >= 0 && queue >= queued ? queue - queued : -1.0, waitName, waitMs, items,
                         samples[0], samples[1], samples[2], samples[3], samples[4], samples[5], samples[6],
                         samples[7], samples[8]);
            for (auto &n : samples)
                n = 0;
            items = 0;
            waitMs = 0.0;
            begin = now;
            cpu = current;
            queued = queue;
        }
        void chunk(const char *name, const char *waitName)
        {
            if ((items++ & 15u) != 0u)
                return;
            sample();
            const auto now = Clock::now();
            if (now - begin >= std::chrono::seconds(2))
                report(name, now, waitName);
        }
    };

    // Owned by the VU worker. The interpreter and AOT code can share a run.
    struct VuPaths
    {
        double gifFullMs = 0.0;
        uint64_t native = 0, vertices = 0, aot = 0, pairs = 0;
    };
    inline thread_local VuPaths *activeVu = nullptr;
}
#endif
