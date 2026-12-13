#include "kamite/thread_policy.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(__linux__)
#include <dirent.h>
#include <sched.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace kamite::threadpolicy
{
#if defined(_WIN32)
    namespace
    {
        enum class Mode
        {
            Off,
            Auto,
            Spread,
            Ccx,
        };

        struct Core
        {
            uint64_t mask = 0u; // logical processors of this core inside the process mask
            std::vector<uint32_t> lps;
            uint32_t efficiency = 0u; // higher = faster core (hybrid CPUs); 0 everywhere on the others
            uint64_t l3 = 0u;         // mask of the L3 group (CCX) this core belongs to
            size_t index = 0u;
        };

        struct Placement
        {
            uint32_t lp = 0u;   // ideal processor
            uint64_t mask = 0u; // hard mask (ccx)
            int priority = THREAD_PRIORITY_NORMAL;
        };

        Mode g_mode = Mode::Auto;
        bool g_priority = true;
        std::atomic<bool> g_governorStarted{false};
        std::atomic<uint32_t> g_modeGeneration{0u};
        std::mutex g_modeMutex;
        // Threads with a hard mask in auto/spread (PS2X_THREAD_HARD=<name>,<name>|none). Default: the two OpenGL threads
        // (measured in the Urban Reign port: the NVIDIA driver's threaded-optimization worker goes away).
        std::string g_hardNames = "MainThread,GSThread";
        // Fewer than 4 cores in the process mask: no hard masks at all (ideal processors only).
        bool g_smallMachine = false;

        // The heavy threads, by name; helpers in the order they get cores (heaviest first).
        const char *const kGame = "GameThread";
        const char *const kHelpers[] = {"VUThread", "GIFThread", "GSThread", "MainThread", "IOPThread"};

        std::vector<Core> readCores(uint64_t processMask, size_t &totalCores, size_t &l3Groups)
        {
            std::vector<Core> cores;
            std::vector<uint64_t> l3Masks;
            DWORD length = 0u;
            GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
            std::vector<uint8_t> buffer(length);
            auto *info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(buffer.data());
            if (length == 0u || !GetLogicalProcessorInformationEx(RelationAll, info, &length))
                return cores;
            for (DWORD offset = 0u; offset < length;)
            {
                const auto *entry = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(buffer.data() + offset);
                if (entry->Relationship == RelationProcessorCore && entry->Processor.GroupMask[0].Group == 0u)
                {
                    Core core;
                    core.mask = static_cast<uint64_t>(entry->Processor.GroupMask[0].Mask);
                    core.efficiency = entry->Processor.EfficiencyClass;
                    cores.push_back(core);
                }
                else if (entry->Relationship == RelationCache && entry->Cache.Level == 3u && entry->Cache.GroupMask.Group == 0u)
                {
                    l3Masks.push_back(static_cast<uint64_t>(entry->Cache.GroupMask.Mask));
                }
                offset += entry->Size;
            }
            totalCores = cores.size();
            l3Groups = l3Masks.size();
            std::vector<Core> usable;
            for (Core &core : cores)
            {
                for (uint64_t l3 : l3Masks)
                    if ((l3 & core.mask) != 0u)
                        core.l3 = l3;
                core.mask &= processMask;
                for (uint32_t lp = 0u; lp < 64u; ++lp)
                    if (core.mask & (1ull << lp))
                        core.lps.push_back(lp);
                if (!core.lps.empty())
                {
                    core.index = usable.size();
                    usable.push_back(core);
                }
            }
            return usable;
        }

        std::unordered_map<std::string, Placement> makePlan(uint64_t processMask)
        {
            std::unordered_map<std::string, Placement> plan;
            size_t totalCores = 0u, l3Groups = 0u;
            std::vector<Core> cores = readCores(processMask, totalCores, l3Groups);
            if (cores.empty())
                return plan;
            uint32_t best = 0u;
            for (const Core &core : cores)
                best = std::max(best, core.efficiency);
            // Game core: the first of the fastest cores that does not hold LP 0 (interrupts/DPCs land there most).
            const Core *game = nullptr;
            for (const Core &core : cores)
                if (core.efficiency == best && !(core.mask & 1u))
                {
                    game = &core;
                    break;
                }
            if (!game)
                game = &cores.front();
            std::vector<const Core *> helpers;
            for (const Core &core : cores)
                if (&core != game)
                    helpers.push_back(&core);
            std::stable_sort(helpers.begin(), helpers.end(), [&](const Core *a, const Core *b) {
                if (a->efficiency != b->efficiency)
                    return a->efficiency > b->efficiency;
                const bool aNear = a->l3 == game->l3, bNear = b->l3 == game->l3;
                if (aNear != bNear)
                    return g_mode == Mode::Spread ? !aNear : aNear;
                const bool aZero = (a->mask & 1u) != 0u, bZero = (b->mask & 1u) != 0u;
                if (aZero != bZero)
                    return !aZero;
                return a->index < b->index;
            });
            // Slots: one LP per helper core, then their SMT siblings; the game core's sibling only on a small machine.
            std::vector<std::pair<uint32_t, uint64_t>> slots;
            for (size_t smt = 0u; smt < 2u; ++smt)
                for (const Core *core : helpers)
                    if (smt < core->lps.size())
                        slots.emplace_back(core->lps[smt], core->mask);
            g_smallMachine = cores.size() < 4u;
            if (g_smallMachine && game->lps.size() > 1u)
                slots.emplace_back(game->lps[1], game->mask);
            if (slots.empty())
                slots.emplace_back(game->lps.size() > 1u ? game->lps[1] : game->lps[0], game->mask);

            plan[kGame] = Placement{game->lps[0], game->mask, g_priority ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL};
            std::string text;
            char line[96];
            std::snprintf(line, sizeof(line), "GameThread->LP%u", game->lps[0]);
            text += line;
            for (size_t i = 0u; i < std::size(kHelpers); ++i)
            {
                const auto &slot = slots[i % slots.size()];
                plan[kHelpers[i]] = Placement{slot.first, slot.second, THREAD_PRIORITY_NORMAL};
                std::snprintf(line, sizeof(line), " %s->LP%u", kHelpers[i], slot.first);
                text += line;
            }
            size_t lps = 0u;
            for (const Core &core : cores)
                lps += core.lps.size();
            static const char *const modeNames[] = {"off", "auto", "spread", "ccx"};
            std::fprintf(stderr, "[thread-policy] %s: %zu of %zu cores (%zu logical) in the process mask 0x%llx, %zu L3 groups, "
                                 "hybrid %s; %s%s; hard masks: %s\n",
                         modeNames[static_cast<int>(g_mode)], cores.size(), totalCores, lps,
                         static_cast<unsigned long long>(processMask), l3Groups, best != 0u ? "yes" : "no", text.c_str(),
                         g_priority ? " (GameThread above normal)" : "",
                         g_smallMachine ? "none (fewer than 4 cores)" : g_mode == Mode::Ccx ? "all" : (g_hardNames.empty() ? "none" : g_hardNames.c_str()));
            return plan;
        }

        std::string threadName(HANDLE thread)
        {
            PWSTR wide = nullptr;
            std::string name;
            if (SUCCEEDED(GetThreadDescription(thread, &wide)) && wide)
            {
                for (const wchar_t *c = wide; *c; ++c)
                    name.push_back(static_cast<char>(*c < 128 ? *c : '?'));
                LocalFree(wide);
            }
            return name;
        }

        void apply(HANDLE thread, const std::string &name, const Placement &placement)
        {
            if (!g_smallMachine && (g_mode == Mode::Ccx || ("," + g_hardNames + ",").find("," + name + ",") != std::string::npos))
                SetThreadAffinityMask(thread, static_cast<DWORD_PTR>(placement.mask));
            PROCESSOR_NUMBER ideal{};
            ideal.Group = 0u;
            ideal.Number = static_cast<BYTE>(placement.lp);
            const BOOL idealOk = SetThreadIdealProcessorEx(thread, &ideal, nullptr);
            const BOOL priorityOk = SetThreadPriority(thread, placement.priority);
            if (!idealOk || !priorityOk)
                std::fprintf(stderr, "[thread-policy] %s: ideal %s, priority %s (error %lu)\n", name.c_str(),
                             idealOk ? "ok" : "failed", priorityOk ? "ok" : "failed", GetLastError());
        }

        void governor()
        {
            SetThreadDescription(GetCurrentThread(), L"ThreadPolicy");
            const DWORD pid = GetCurrentProcessId();
            uint64_t planMask = 0u;
            std::unordered_map<std::string, Placement> plan;
            std::unordered_map<DWORD, uint64_t> applied;        // thread id -> process mask its placement was made for
            std::unordered_map<std::string, DWORD> placedNames; // target name -> thread id
            auto lastScan = std::chrono::steady_clock::now() - std::chrono::hours(1);
            for (;;)
            {
                DWORD_PTR processMask = 0u, systemMask = 0u;
                GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask);
                // The affinity can change after launch (Task Manager, a bench): re-plan.
                bool replanned = false;
                if (processMask != planMask)
                {
                    planMask = processMask;
                    plan = makePlan(planMask);
                    replanned = true;
                }
                // The thread snapshot covers every thread of the system (~tens of ms): every second until all the
                // target threads are placed, then every 15 s (threads may be recreated) or when the mask changes.
                const auto now = std::chrono::steady_clock::now();
                const bool allPlaced = placedNames.size() >= plan.size();
                if (replanned || now - lastScan >= std::chrono::seconds(allPlaced ? 15 : 1))
                {
                    lastScan = now;
                    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0u);
                    if (snapshot != INVALID_HANDLE_VALUE)
                    {
                        THREADENTRY32 entry{};
                        entry.dwSize = sizeof(entry);
                        for (BOOL ok = Thread32First(snapshot, &entry); ok; ok = Thread32Next(snapshot, &entry))
                        {
                            if (entry.th32OwnerProcessID != pid)
                                continue;
                            auto known = applied.find(entry.th32ThreadID);
                            if (known != applied.end() && known->second == planMask)
                                continue;
                            HANDLE thread = OpenThread(THREAD_SET_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE,
                                                       entry.th32ThreadID);
                            if (!thread)
                                continue;
                            const std::string name = threadName(thread);
                            auto placement = plan.find(name);
                            if (placement != plan.end())
                            {
                                apply(thread, name, placement->second);
                                applied[entry.th32ThreadID] = planMask;
                                placedNames[name] = entry.th32ThreadID;
                            }
                            else if (!name.empty())
                            {
                                applied[entry.th32ThreadID] = planMask; // not ours to place
                            }
                            CloseHandle(thread);
                        }
                        CloseHandle(snapshot);
                    }
                }
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        }
    }

    void startFromEnvironment()
    {
        // PS2X_PROCESS_AFFINITY=0-7 (or 0,2,4-5): restrict the process to these logical processors from boot, before any
        // thread or GL context exists, to stand in for a smaller machine.
        if (const char *cpus = std::getenv("PS2X_PROCESS_AFFINITY"); cpus && *cpus)
        {
            uint64_t mask = 0u;
            for (const char *c = cpus; *c;)
            {
                char *end = nullptr;
                const unsigned long lo = std::strtoul(c, &end, 10);
                unsigned long hi = lo;
                if (*end == '-')
                    hi = std::strtoul(end + 1, &end, 10);
                for (unsigned long lp = lo; lp <= hi && lp < 64u; ++lp)
                    mask |= 1ull << lp;
                c = *end == ',' ? end + 1 : end;
                if (end == c && *c)
                    break;
            }
            const BOOL ok = mask != 0u && SetProcessAffinityMask(GetCurrentProcess(), static_cast<DWORD_PTR>(mask));
            std::fprintf(stderr, "[thread-policy] process affinity %s -> 0x%llx %s\n", cpus, static_cast<unsigned long long>(mask),
                         ok ? "set" : "FAILED");
        }
        const char *mode = std::getenv("PS2X_THREAD_POLICY");
        if (mode && *mode)
        {
            if (!std::strcmp(mode, "off") || !std::strcmp(mode, "0"))
                g_mode = Mode::Off;
            else if (!std::strcmp(mode, "spread"))
                g_mode = Mode::Spread;
            else if (!std::strcmp(mode, "ccx"))
                g_mode = Mode::Ccx;
        }
        const char *priority = std::getenv("PS2X_THREAD_PRIORITY");
        g_priority = !(priority && *priority == '0');
        if (const char *hard = std::getenv("PS2X_THREAD_HARD"); hard && *hard)
            g_hardNames = std::strcmp(hard, "none") ? hard : "";
        if (g_mode == Mode::Off)
        {
            std::fprintf(stderr, "[thread-policy] off (PS2X_THREAD_POLICY=off)\n");
            return;
        }
        SetThreadDescription(GetCurrentThread(), L"MainThread");
        if (!g_governorStarted.exchange(true))
            std::thread(governor).detach();
    }

    void setVuFree(bool) {} // a PC's cores are all fast enough for VU1 (phones: the Linux / Android plan below)

    void setMode(const char *mode)
    {
        Mode next = Mode::Auto;
        if (mode && *mode)
        {
            if (!std::strcmp(mode, "off") || !std::strcmp(mode, "0"))
                next = Mode::Off;
            else if (!std::strcmp(mode, "spread"))
                next = Mode::Spread;
            else if (!std::strcmp(mode, "ccx"))
                next = Mode::Ccx;
        }
        {
            std::lock_guard<std::mutex> lock(g_modeMutex);
            g_mode = next;
        }
        g_modeGeneration.fetch_add(1u, std::memory_order_release);
        if (next != Mode::Off && !g_governorStarted.exchange(true))
            std::thread(governor).detach();
        std::fprintf(stderr, "[thread-policy] mode set to %s (Windows applies full affinity on next start if turned off)\n",
                     (mode && *mode) ? mode : "auto");
    }
#elif defined(__linux__)
    // Linux (the Deck, Nov 23): no ideal processors here, so "auto" / "spread" keep one physical core for GameThread
    // alone (hard mask: the core and its SMT sibling) and let every helper float on the other cores; "ccx" also pins
    // each helper to one core, as on Windows. Topology from sysfs (core siblings, the L3's CPUs); threads by name from
    // /proc/self/task/<tid>/comm. Priorities need CAP_SYS_NICE, so they stay as they are. Off by default (GHR.ini), as
    // on Windows, until a measurement says otherwise.
    namespace
    {
        enum class Mode
        {
            Off,
            Auto,
            Spread,
            Ccx,
        };
        Mode g_mode = Mode::Auto;
        std::string g_sysRoot; // "" = the real /sys (a test's fake tree otherwise)
        std::mutex g_policyMutex;
        std::condition_variable g_policyCv;
        uint32_t g_policyGen = 0u;
        std::atomic<bool> g_vuFree{false}; // setVuFree: the 60 FPS mode's VU1 load (makePlan, 2-big phones)
        bool g_governorStarted = false;
        bool g_hasInitialMask = false;
        cpu_set_t g_initialMask{};

        Mode parseMode(const char *mode)
        {
            if (mode && *mode)
            {
                if (!std::strcmp(mode, "off") || !std::strcmp(mode, "0"))
                    return Mode::Off;
                if (!std::strcmp(mode, "spread"))
                    return Mode::Spread;
                if (!std::strcmp(mode, "ccx"))
                    return Mode::Ccx;
            }
            return Mode::Auto;
        }

        void captureInitialMaskLocked()
        {
            if (g_hasInitialMask)
                return;
            CPU_ZERO(&g_initialMask);
            if (sched_getaffinity(0, sizeof(g_initialMask), &g_initialMask) == 0)
                g_hasInitialMask = true;
        }

        void resetAllThreadsToMask(const cpu_set_t &mask)
        {
            if (DIR *tasks = opendir("/proc/self/task"))
            {
                while (const dirent *entry = readdir(tasks))
                {
                    const pid_t tid = static_cast<pid_t>(std::atoi(entry->d_name));
                    if (tid > 0)
                        (void)sched_setaffinity(tid, sizeof(mask), &mask);
                }
                closedir(tasks);
            }
        }

        const char *const kGame = "GameThread";
        const char *const kHelpers[] = {"VUThread", "GIFThread", "GSThread", "MainThread", "IOPThread"};

        std::string readText(const std::string &path)
        {
            std::FILE *file = std::fopen(path.c_str(), "r");
            if (!file)
                return {};
            char buffer[256] = {};
            const size_t got = std::fread(buffer, 1, sizeof(buffer) - 1, file);
            std::fclose(file);
            std::string text(buffer, got);
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
                text.pop_back();
            return text;
        }

#if !defined(__ANDROID__)
        // "0-3,8" -> CPU numbers.
        std::vector<int> parseList(const std::string &text)
        {
            std::vector<int> cpus;
            for (const char *c = text.c_str(); *c;)
            {
                char *end = nullptr;
                const long lo = std::strtol(c, &end, 10);
                if (end == c)
                    break;
                long hi = lo;
                if (*end == '-')
                    hi = std::strtol(end + 1, &end, 10);
                for (long cpu = lo; cpu <= hi && cpu < CPU_SETSIZE; ++cpu)
                    cpus.push_back(static_cast<int>(cpu));
                c = *end == ',' ? end + 1 : end;
            }
            return cpus;
        }

        struct Core
        {
            std::vector<int> cpus; // this core's CPUs inside the process mask (SMT siblings)
            std::string l3;        // its L3's CPU list (CCX)
        };

        // The physical cores inside the process's mask, in CPU order.
        std::vector<Core> readCores(const cpu_set_t &process)
        {
            std::vector<Core> cores;
            std::vector<std::string> seen;
            for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu)
            {
                if (!CPU_ISSET(cpu, &process))
                    continue;
                const std::string base = g_sysRoot + "/sys/devices/system/cpu/cpu" + std::to_string(cpu);
                std::string siblings = readText(base + "/topology/thread_siblings_list");
                if (siblings.empty())
                    siblings = std::to_string(cpu);
                if (std::find(seen.begin(), seen.end(), siblings) != seen.end())
                    continue;
                seen.push_back(siblings);
                Core core;
                for (int sibling : parseList(siblings))
                    if (CPU_ISSET(sibling, &process))
                        core.cpus.push_back(sibling);
                core.l3 = readText(base + "/cache/index3/shared_cpu_list");
                if (!core.cpus.empty())
                    cores.push_back(core);
            }
            return cores;
        }

        cpu_set_t setOf(const std::vector<const Core *> &cores)
        {
            cpu_set_t set;
            CPU_ZERO(&set);
            for (const Core *core : cores)
                for (int cpu : core->cpus)
                    CPU_SET(cpu, &set);
            return set;
        }

        std::unordered_map<std::string, cpu_set_t> makePlan(const cpu_set_t &process)
        {
            std::unordered_map<std::string, cpu_set_t> plan;
            const std::vector<Core> cores = readCores(process);
            if (cores.size() < 3u) // a game core plus at least two for the rest, or the scheduler knows better
            {
                std::fprintf(stderr, "[thread-policy] %zu core(s) in the process mask: left to the scheduler\n", cores.size());
                return plan;
            }
            // Game core: the first core without CPU 0 (interrupts land there most).
            const Core *game = &cores[cores.size() > 1u && cores[0].cpus.front() == 0 ? 1 : 0];
            std::vector<const Core *> helpers;
            for (const Core &core : cores)
                if (&core != game)
                    helpers.push_back(&core);
            plan[kGame] = setOf({game});
            std::string text = "GameThread->core of CPU " + std::to_string(game->cpus.front());
            if (g_mode == Mode::Ccx)
            {
                // One core per helper, the game core's L3 first, CPU 0's core last.
                std::stable_sort(helpers.begin(), helpers.end(), [&](const Core *a, const Core *b) {
                    const bool aNear = a->l3 == game->l3, bNear = b->l3 == game->l3;
                    if (aNear != bNear)
                        return aNear;
                    return a->cpus.front() != 0 && b->cpus.front() == 0;
                });
                for (size_t i = 0u; i < std::size(kHelpers); ++i)
                {
                    const Core *core = helpers[i % helpers.size()];
                    plan[kHelpers[i]] = setOf({core});
                    text += std::string(" ") + kHelpers[i] + "->core of CPU " + std::to_string(core->cpus.front());
                }
            }
            else
            {
                const cpu_set_t rest = setOf(helpers);
                for (const char *name : kHelpers)
                    plan[name] = rest;
                text += ", helpers on the other " + std::to_string(helpers.size()) + " cores";
            }
            static const char *const modeNames[] = {"off", "auto", "spread", "ccx"};
            std::fprintf(stderr, "[thread-policy] %s: %zu cores; %s\n", modeNames[static_cast<int>(g_mode)], cores.size(), text.c_str());
            return plan;
        }
#else
        // Phones: big.LITTLE, no SMT. Split CPUs into the fastest cluster(s) and the little cluster.
        // - On 2-big + N-little SoCs (e.g. Helio G85: 2x A75 + 6x A55), EE + GS + VU already need >2 cores, so pinning
        //   IOPThread onto the 2 big cores actively starves GameThread/GSThread/VUThread. Instead, pin background
        //   helpers (IOPThread, GIFThread) to the little cores and leave EE/GS/VU free for ADPF + EAS scheduling.
        // - On SoCs with >=3 big/mid cores, place GameThread/GSThread/VUThread on the fast cluster and helpers on little.
        std::unordered_map<std::string, cpu_set_t> makePlan(const cpu_set_t &process)
        {
            std::unordered_map<std::string, cpu_set_t> plan;
            std::vector<std::pair<long, int>> speeds; // (speed, CPU)
            for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu)
            {
                if (!CPU_ISSET(cpu, &process))
                    continue;
                const std::string base = g_sysRoot + "/sys/devices/system/cpu/cpu" + std::to_string(cpu);
                std::string speed = readText(base + "/cpu_capacity");
                if (speed.empty())
                    speed = readText(base + "/cpufreq/cpuinfo_max_freq");
                speeds.emplace_back(std::atol(speed.c_str()), cpu);
            }
            std::sort(speeds.rbegin(), speeds.rend());
            // Every CPU as fast as the second fastest; nothing when that is the slowest speed too.
            if (speeds.size() < 3u || speeds[1].first <= 0 || speeds[1].first == speeds.back().first)
            {
                std::fprintf(stderr, "[thread-policy] no faster CPUs: left to the scheduler\n");
                return plan;
            }
            cpu_set_t fast, slow;
            CPU_ZERO(&fast);
            CPU_ZERO(&slow);
            size_t fastCount = 0u, slowCount = 0u;
            std::string fastList, slowList;
            for (const auto &[speed, cpu] : speeds)
            {
                if (speed >= speeds[1].first)
                {
                    CPU_SET(cpu, &fast);
                    ++fastCount;
                    fastList += (fastList.empty() ? "" : ",") + std::to_string(cpu);
                }
                else
                {
                    CPU_SET(cpu, &slow);
                    ++slowCount;
                    slowList += (slowList.empty() ? "" : ",") + std::to_string(cpu);
                }
            }
            if (fastCount <= 2u && slowCount >= 2u)
            {
                plan["IOPThread"] = slow;
                plan["GIFThread"] = slow;
                // PS2X_VU_LITTLE: 1 = VUThread on the little cores at 60 FPS too, 0 = never; unset = 30 FPS only
                static const int vuLittle = [] {
                    const char *value = std::getenv("PS2X_VU_LITTLE");
                    return value && (*value == '0' || *value == '1') ? *value - '0' : -1;
                }();
                const bool vuOnLittle = vuLittle == 1 || (vuLittle == -1 && !g_vuFree.load(std::memory_order_relaxed));
                if (slowCount >= 4u && !vuOnLittle)
                {
                    // The 60 FPS mode doubles VU1's work a field: on the little cores it became the slowest stage in
                    // busy fights (Redmi 13C, Dec 13: 14-23 ms a field, 91% of its time on cpu0-5, speed 52-75%). It
                    // gets the whole process mask back, and the scheduler moves it where there is room.
                    plan["VUThread"] = process;
                    std::fprintf(stderr, "[thread-policy] 2-big SoC (%zu fast [%s], %zu little [%s]): IOPThread/GIFThread on little cores, VUThread free (60 FPS), EE/GS on scheduler/ADPF\n",
                                 fastCount, fastList.c_str(), slowCount, slowList.c_str());
                }
                else if (slowCount >= 4u)
                {
                    // On 2-big + 6-little SoCs (e.g. Helio G85), VUThread runs asynchronously (~5-7 ms/field) and
                    // otherwise migrates onto the 2 big cores ~50% of the time, colliding with GameThread/GSThread
                    // and accelerating big-cluster thermal throttling. Keep all 3 helpers on the little cluster so
                    // GameThread (EE) and GSThread (GS) each get a dedicated big core.
                    plan["VUThread"] = slow;
                    std::fprintf(stderr, "[thread-policy] 2-big SoC (%zu fast [%s], %zu little [%s]): VUThread/IOPThread/GIFThread on little cores, EE/GS on scheduler/ADPF\n",
                                 fastCount, fastList.c_str(), slowCount, slowList.c_str());
                }
                else
                {
                    std::fprintf(stderr, "[thread-policy] 2-big SoC (%zu fast [%s], %zu little [%s]): IOPThread/GIFThread on little cores, EE/GS/VU left to scheduler/ADPF\n",
                                 fastCount, fastList.c_str(), slowCount, slowList.c_str());
                }
            }
            else
            {
                plan[kGame] = fast;
                plan["GSThread"] = fast;
                plan["VUThread"] = fast;
                if (slowCount >= 2u)
                {
                    plan["IOPThread"] = slow;
                    plan["GIFThread"] = slow;
                }
                std::fprintf(stderr, "[thread-policy] GameThread/GSThread/VUThread on fast CPUs [%s], helpers on [%s]\n",
                             fastList.c_str(), slowCount >= 2u ? slowList.c_str() : "any");
            }
            return plan;
        }
#endif

        void governor()
        {
            prctl(PR_SET_NAME, "ThreadPolicy", 0, 0, 0);
            cpu_set_t process;
            {
                std::lock_guard<std::mutex> lock(g_policyMutex);
                captureInitialMaskLocked();
                if (!g_hasInitialMask)
                    return;
                process = g_initialMask;
            }
            uint32_t seenGen = ~0u;
            Mode activeMode = Mode::Off;
            std::unordered_map<std::string, cpu_set_t> plan;
            std::unordered_map<pid_t, bool> applied; // thread id -> looked at
            std::unordered_map<std::string, pid_t> placed;
            for (;;)
            {
                bool changed = false;
                {
                    std::lock_guard<std::mutex> lock(g_policyMutex);
                    if (seenGen != g_policyGen)
                    {
                        seenGen = g_policyGen;
                        activeMode = g_mode;
                        changed = true;
                    }
                }
                if (changed)
                {
                    applied.clear();
                    placed.clear();
                    plan.clear();
                    if (activeMode == Mode::Off)
                    {
                        resetAllThreadsToMask(process);
                        std::fprintf(stderr, "[thread-policy] live -> off (all threads restored to process affinity)\n");
                    }
                    else
                    {
                        plan = makePlan(process);
                    }
                }
                if (activeMode == Mode::Off || plan.empty())
                {
                    std::unique_lock<std::mutex> lock(g_policyMutex);
                    g_policyCv.wait(lock, [&] { return g_policyGen != seenGen; });
                    continue;
                }
                if (DIR *tasks = opendir("/proc/self/task"))
                {
                    while (const dirent *entry = readdir(tasks))
                    {
                        const pid_t tid = static_cast<pid_t>(std::atoi(entry->d_name));
                        if (tid <= 0 || applied.count(tid))
                            continue;
                        // The main thread keeps the process's name (renaming it would rename the process in ps / top).
                        const std::string name = tid == getpid() ? std::string("MainThread")
                                                                 : readText("/proc/self/task/" + std::string(entry->d_name) + "/comm");
                        if (name.empty())
                            continue; // still starting: looked at again next time
                        const auto it = plan.find(name);
                        if (it != plan.end())
                        {
                            if (sched_setaffinity(tid, sizeof(it->second), &it->second) != 0 && !placed.count(name))
                                std::fprintf(stderr, "[thread-policy] %s: affinity failed\n", name.c_str());
                            placed[name] = tid;
                        }
                        // A thread named later (pthread_setname_np right after it starts) keeps the name it started
                        // with until then (the IOP worker: GameThread), so ours are looked at again every pass, their
                        // masks set again (a phone resets them when the app moves between its foreground and
                        // background CPU sets); any other is done once its name is settled.
                        if (it == plan.end() && name.rfind("GHR", 0) != 0)
                            applied[tid] = true;
                    }
                    closedir(tasks);
                }
                // Every second until the named threads are placed, then every 5/15 s (threads may be recreated),
                // or wake immediately if the user changes PS2X_THREAD_POLICY in Debug Settings.
#if defined(__ANDROID__)
                const auto delay = std::chrono::seconds(placed.size() >= plan.size() ? 5 : 1);
#else
                const auto delay = std::chrono::seconds(placed.size() >= plan.size() - 1u ? 15 : 1);
#endif
                std::unique_lock<std::mutex> lock(g_policyMutex);
                g_policyCv.wait_for(lock, delay, [&] { return g_policyGen != seenGen; });
            }
        }
    }

    void startFromEnvironment()
    {
        const char *mode = std::getenv("PS2X_THREAD_POLICY");
        bool start = false;
        {
            std::lock_guard<std::mutex> lock(g_policyMutex);
            captureInitialMaskLocked();
            g_mode = parseMode(mode);
            ++g_policyGen;
            if (g_mode == Mode::Off)
            {
                std::fprintf(stderr, "[thread-policy] off (PS2X_THREAD_POLICY=off)\n");
                return;
            }
            if (!g_governorStarted)
            {
                g_governorStarted = true;
                start = true;
            }
        }
        if (start)
            std::thread(governor).detach();
        else
            g_policyCv.notify_all();
    }

    void setVuFree(bool free)
    {
        {
            std::lock_guard<std::mutex> lock(g_policyMutex);
            if (g_vuFree.load(std::memory_order_relaxed) == free)
                return;
            g_vuFree.store(free, std::memory_order_relaxed);
            if (g_mode == Mode::Off || !g_governorStarted)
                return; // read by the next plan
            ++g_policyGen; // the governor makes the plan again
        }
        g_policyCv.notify_all();
    }

    void setMode(const char *mode)
    {
        bool start = false;
        bool resetNow = false;
        cpu_set_t mask{};
        {
            std::lock_guard<std::mutex> lock(g_policyMutex);
            captureInitialMaskLocked();
            g_mode = parseMode(mode);
            ++g_policyGen;
            if (g_mode == Mode::Off)
            {
                if (!g_governorStarted && g_hasInitialMask)
                {
                    resetNow = true;
                    mask = g_initialMask;
                }
            }
            else if (!g_governorStarted)
            {
                g_governorStarted = true;
                start = true;
            }
        }
        if (resetNow)
        {
            resetAllThreadsToMask(mask);
            std::fprintf(stderr, "[thread-policy] live -> off\n");
        }
        if (start)
            std::thread(governor).detach();
        else
            g_policyCv.notify_all();
    }
#else
    // Other platforms: the scheduler places the threads (PS2X_THREAD_POLICY does nothing).
    void startFromEnvironment() {}
    void setMode(const char *) {}
    void setVuFree(bool) {}
#endif
}
