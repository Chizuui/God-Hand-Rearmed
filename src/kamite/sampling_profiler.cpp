#include "kamite/sampling_profiler.h"

#if defined(__ANDROID__) && defined(__aarch64__)
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <map>
#include <signal.h>
#include <string>
#include <sys/syscall.h>
#include <thread>
#include <ucontext.h>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kamite::sampling_profiler
{
    namespace
    {
        constexpr int kSlots = 96;
        constexpr uint32_t kRing = 2048; // 8 s of one busy thread at 250 Hz; the collector empties the rings every second
        constexpr int kWriteSeconds = 10, kSummarySeconds = 30;

        struct Sample
        {
            uintptr_t pc, lr;
        };
        // One sampled thread. The signal handler runs on that thread and is the ring's only writer; the collector reads.
        struct Slot
        {
            int tid = 0;
            int timer = -1; // the kernel's timer id
            std::string name;
            std::atomic<uint32_t> head{0}, tail{0}, dropped{0};
            Sample ring[kRing];
        };
        Slot *g_slots = nullptr;

        void onSample(int, siginfo_t *info, void *context)
        {
            const int saved = errno;
            const int index = info->si_value.sival_int;
            if (index >= 0 && index < kSlots)
            {
                Slot &slot = g_slots[index];
                const auto *uc = static_cast<const ucontext_t *>(context);
                const uint32_t head = slot.head.load(std::memory_order_relaxed);
                if (head - slot.tail.load(std::memory_order_acquire) >= kRing)
                    slot.dropped.fetch_add(1u, std::memory_order_relaxed);
                else
                {
                    slot.ring[head % kRing] = {static_cast<uintptr_t>(uc->uc_mcontext.pc),
                                               static_cast<uintptr_t>(uc->uc_mcontext.regs[30])};
                    slot.head.store(head + 1u, std::memory_order_release);
                }
            }
            errno = saved;
        }

        // A thread's CPU-time clock (the kernel's MAKE_THREAD_CPUCLOCK(tid, CPUCLOCK_SCHED)).
        clockid_t threadClock(int tid) { return static_cast<clockid_t>((~static_cast<uint32_t>(tid) << 3) | 6u); }

        bool arm(Slot &slot, int index, long periodNs)
        {
            sigevent sev{};
            sev.sigev_notify = SIGEV_THREAD_ID;
            sev.sigev_signo = SIGPROF;
            sev.sigev_value.sival_int = index;
            sev.sigev_notify_thread_id = slot.tid;
            int id = -1;
            if (syscall(__NR_timer_create, threadClock(slot.tid), &sev, &id) != 0)
                return false;
            itimerspec its{};
            its.it_interval.tv_nsec = periodNs;
            its.it_value.tv_nsec = periodNs;
            if (syscall(__NR_timer_settime, id, 0, &its, nullptr) != 0)
            {
                syscall(__NR_timer_delete, id);
                return false;
            }
            slot.timer = id;
            return true;
        }

        void disarm(Slot &slot)
        {
            if (slot.timer >= 0)
                syscall(__NR_timer_delete, slot.timer);
            slot.timer = -1;
            slot.tid = 0;
        }

        std::string threadName(int tid)
        {
            char path[64];
            std::snprintf(path, sizeof(path), "/proc/self/task/%d/comm", tid);
            std::string name;
            if (std::FILE *file = std::fopen(path, "r"))
            {
                char line[64] = {};
                if (std::fgets(line, sizeof(line), file))
                    name = line;
                std::fclose(file);
            }
            while (!name.empty() && (name.back() == '\n' || name.back() == ' '))
                name.pop_back();
            return name.empty() ? "?" : name;
        }

        std::vector<int> threads()
        {
            std::vector<int> tids;
            if (DIR *dir = opendir("/proc/self/task"))
            {
                while (dirent *entry = readdir(dir))
                    if (const int tid = std::atoi(entry->d_name); tid > 0)
                        tids.push_back(tid);
                closedir(dir);
            }
            return tids;
        }

        // The loaded modules' code (dl_iterate_phdr): a program counter becomes a module and its link-time address.
        struct Module
        {
            uintptr_t start, end, bias;
            std::string name;
        };
        std::vector<Module> g_modules;

        void readModules()
        {
            g_modules.clear();
            dl_iterate_phdr(
                [](dl_phdr_info *info, size_t, void *) -> int {
                    const char *full = info->dlpi_name && *info->dlpi_name ? info->dlpi_name : "?";
                    const char *base = std::strrchr(full, '/');
                    for (int i = 0; i < info->dlpi_phnum; ++i)
                    {
                        const ElfW(Phdr) &ph = info->dlpi_phdr[i];
                        if (ph.p_type == PT_LOAD && (ph.p_flags & PF_X))
                            g_modules.push_back({info->dlpi_addr + ph.p_vaddr, info->dlpi_addr + ph.p_vaddr + ph.p_memsz,
                                                 info->dlpi_addr, base ? base + 1 : full});
                    }
                    return 0;
                },
                nullptr);
        }

        // The phone's own libraries (libc, the Vulkan driver, ...) are not in the build's symbol files: their exported symbol
        // (dladdr) is named here. GHR's own libraries are left to symbolize_profile.py (dladdr would name only the nearest
        // exported function, usually a wrong one).
        bool ours(const std::string &module)
        {
            return module.rfind("libGHR", 0) == 0 || module.rfind("libpcsx2gs", 0) == 0 || module.rfind("libSDL3", 0) == 0 ||
                   module.rfind("libshaderc", 0) == 0;
        }

        // "module+0xaddress" (the address as llvm-symbolizer reads it from the file), "?+0xpc" outside every module;
        // a system library's exported symbol after it, as " [name+0xoffset]".
        std::string where(uintptr_t pc)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                for (const Module &m : g_modules)
                    if (pc >= m.start && pc < m.end)
                    {
                        char text[320];
                        int n = std::snprintf(text, sizeof(text), "%s+0x%llx", m.name.c_str(), static_cast<unsigned long long>(pc - m.bias));
                        Dl_info info{};
                        if (!ours(m.name) && dladdr(reinterpret_cast<void *>(pc), &info) && info.dli_sname && info.dli_saddr &&
                            n > 0 && static_cast<size_t>(n) < sizeof(text))
                            std::snprintf(text + n, sizeof(text) - static_cast<size_t>(n), " [%s+0x%llx]", info.dli_sname,
                                          static_cast<unsigned long long>(pc - reinterpret_cast<uintptr_t>(info.dli_saddr)));
                        return text;
                    }
                if (pass == 0)
                    readModules(); // a library loaded since
            }
            char text[48];
            std::snprintf(text, sizeof(text), "?+0x%llx", static_cast<unsigned long long>(pc));
            return text;
        }

        struct Counts
        {
            uint64_t samples = 0, dropped = 0;
            std::unordered_map<uintptr_t, uint32_t> pcs, lrs;
        };

        std::vector<std::pair<uintptr_t, uint32_t>> top(const std::unordered_map<uintptr_t, uint32_t> &map, size_t n)
        {
            std::vector<std::pair<uintptr_t, uint32_t>> v(map.begin(), map.end());
            const size_t keep = std::min(n, v.size());
            std::partial_sort(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(keep), v.end(),
                              [](const auto &a, const auto &b) { return a.second > b.second; });
            v.resize(keep);
            return v;
        }

        void writeProfile(const std::string &path, const std::map<std::string, Counts> &all, int hz, long seconds)
        {
            const std::string temp = path + ".part";
            std::FILE *file = std::fopen(temp.c_str(), "w");
            if (!file)
                return;
            uint64_t total = 0;
            for (const auto &[name, c] : all)
                total += c.samples;
            std::fprintf(file, "# GHR sampling profile: %d Hz of each thread's CPU time, %ld s, %llu samples\n# modules:", hz,
                         seconds, static_cast<unsigned long long>(total));
            for (const Module &m : g_modules)
                std::fprintf(file, " %s@0x%llx", m.name.c_str(), static_cast<unsigned long long>(m.bias));
            std::fprintf(file, "\n");
            std::vector<std::pair<std::string, const Counts *>> order;
            for (const auto &[name, c] : all)
                order.emplace_back(name, &c);
            std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.second->samples > b.second->samples; });
            for (const auto &[name, c] : order)
            {
                if (c->samples < 10)
                    continue;
                std::fprintf(file, "\nthread %s: %llu samples (%.1f%% of all, %.1f s of CPU), %llu dropped\n", name.c_str(),
                             static_cast<unsigned long long>(c->samples), total ? 100.0 * c->samples / total : 0.0,
                             static_cast<double>(c->samples) / hz, static_cast<unsigned long long>(c->dropped));
                for (const auto &[pc, n] : top(c->pcs, 120))
                    std::fprintf(file, "  pc %6u %5.2f%% %s\n", n, 100.0 * n / c->samples, where(pc).c_str());
                for (const auto &[lr, n] : top(c->lrs, 40))
                    std::fprintf(file, "  lr %6u %5.2f%% %s\n", n, 100.0 * n / c->samples, where(lr).c_str());
            }
            std::fclose(file);
            std::rename(temp.c_str(), path.c_str());
        }

        void summary(const std::map<std::string, Counts> &window, int seconds)
        {
            uint64_t total = 0;
            for (const auto &[name, c] : window)
                total += c.samples;
            if (total == 0)
                return;
            std::vector<std::pair<std::string, const Counts *>> order;
            for (const auto &[name, c] : window)
                order.emplace_back(name, &c);
            std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.second->samples > b.second->samples; });
            std::string line = "[prof] last " + std::to_string(seconds) + " s, CPU by thread:";
            for (size_t i = 0; i < order.size() && i < 8; ++i)
            {
                char cell[96];
                std::snprintf(cell, sizeof(cell), " %s %.1f%%", order[i].first.c_str(), 100.0 * order[i].second->samples / total);
                line += cell;
            }
            std::fprintf(stderr, "%s\n", line.c_str());
            for (size_t i = 0; i < order.size() && i < 5; ++i)
            {
                const Counts &c = *order[i].second;
                std::string hot = "[prof]   " + order[i].first + ":";
                for (const auto &[pc, n] : top(c.pcs, 6))
                {
                    char cell[200];
                    std::snprintf(cell, sizeof(cell), " %s %.1f%%", where(pc).c_str(), 100.0 * n / c.samples);
                    hot += cell;
                }
                std::fprintf(stderr, "%s\n", hot.c_str());
            }
        }

        void collect(std::string path, int hz)
        {
            const long periodNs = 1000000000L / hz;
            const int self = static_cast<int>(gettid());
            std::map<std::string, Counts> all, window;
            readModules();
            const auto begin = std::chrono::steady_clock::now();
            for (int tick = 1;; ++tick)
            {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                // threads gone: their timers go; new threads: a slot and a timer each
                const std::vector<int> live = threads();
                for (int i = 0; i < kSlots; ++i)
                    if (g_slots[i].tid && std::find(live.begin(), live.end(), g_slots[i].tid) == live.end())
                        disarm(g_slots[i]);
                for (const int tid : live)
                {
                    if (tid == self)
                        continue;
                    bool known = false;
                    for (int i = 0; i < kSlots && !known; ++i)
                        known = g_slots[i].tid == tid;
                    if (known)
                        continue;
                    for (int i = 0; i < kSlots; ++i)
                        if (!g_slots[i].tid)
                        {
                            Slot &slot = g_slots[i];
                            slot.tid = tid;
                            slot.name = threadName(tid);
                            slot.tail.store(slot.head.load(std::memory_order_acquire), std::memory_order_release);
                            if (!arm(slot, i, periodNs))
                                slot.tid = 0;
                            break;
                        }
                }
                // the rings into the counts, by thread name (a renamed thread is read again when it is new)
                for (int i = 0; i < kSlots; ++i)
                {
                    Slot &slot = g_slots[i];
                    const uint32_t head = slot.head.load(std::memory_order_acquire);
                    uint32_t tail = slot.tail.load(std::memory_order_relaxed);
                    if (head == tail && !slot.dropped.load(std::memory_order_relaxed))
                        continue;
                    if (slot.tid && (tick % 5) == 0)
                        slot.name = threadName(slot.tid);
                    Counts &a = all[slot.name], &w = window[slot.name];
                    const uint32_t dropped = slot.dropped.exchange(0u, std::memory_order_relaxed);
                    a.dropped += dropped;
                    w.dropped += dropped;
                    for (; tail != head; ++tail)
                    {
                        const Sample s = slot.ring[tail % kRing];
                        ++a.samples, ++w.samples;
                        ++a.pcs[s.pc], ++w.pcs[s.pc];
                        ++a.lrs[s.lr];
                    }
                    slot.tail.store(tail, std::memory_order_release);
                }
                const long seconds = static_cast<long>(
                    std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - begin).count());
                if (tick % kWriteSeconds == 0)
                    writeProfile(path, all, hz, seconds);
                if (tick % kSummarySeconds == 0)
                {
                    summary(window, kSummarySeconds);
                    window.clear();
                }
            }
        }
    }

    void start()
    {
        // On unless KAMITE_PROFILE=0 (the optimisation test builds; a few thousand signals a second at most)
        const char *setting = std::getenv("KAMITE_PROFILE");
        const char *value = setting && *setting ? setting : "1";
        if (*value == '0')
            return;
        int hz = std::atoi(value);
        hz = hz <= 1 ? 250 : std::clamp(hz, 50, 2000);
        const char *log = std::getenv("KAMITE_LOG_FILE");
        std::string path = log && *log ? std::string(log) : std::string("profile.txt");
        if (const size_t slash = path.find_last_of('/'); slash != std::string::npos)
            path = path.substr(0, slash + 1) + "profile.txt";
        g_slots = new Slot[kSlots];
        struct sigaction action{};
        action.sa_sigaction = onSample;
        action.sa_flags = SA_SIGINFO | SA_RESTART;
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGPROF, &action, nullptr) != 0)
        {
            std::fprintf(stderr, "[prof] off: no SIGPROF handler (errno %d)\n", errno);
            return;
        }
        std::fprintf(stderr, "[prof] sampling every thread at %d Hz of its CPU time into %s (KAMITE_PROFILE=%s)\n", hz,
                     path.c_str(), value);
        // the speed beside the samples: the runtime's "[fps]" line each second (unless GHR.ini says PS2X_FPS_LOG=0)
        setenv("PS2X_FPS_LOG", "1", 0);
        std::thread([path, hz] { collect(path, hz); }).detach();
    }
}
#else
namespace kamite::sampling_profiler
{
    void start() {}
}
#endif
