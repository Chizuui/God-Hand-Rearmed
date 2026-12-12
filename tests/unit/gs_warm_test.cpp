// Android Vulkan warm-up policy and worker -> GS ownership without a GPU or game image.
#include "GSWarmList.h"

#include <filesystem>
#include <stdexcept>

namespace
{
void check(bool ok, const char* msg)
{
    if (!ok)
        throw std::runtime_error(msg);
}

void testLists(const std::filesystem::path& dir)
{
    const auto local = (dir / "learned.bin").string();
    const auto shipped = (dir / "shipped.bin").string();
    GSWarm::List list;
    list.Open(1, 1, 1, "", local);
    for (const char c : std::string("cbaa"))
        list.Learn(&c);
    list.Open(1, 1, 2, "", local);
    list.Learn("x");
    list.Open(1, 1, 1, "", shipped);
    list.Learn("d");
    list.Learn("a");
    list.Open(1, 1, 2, "", shipped);
    list.Learn("y");

    using Keys = std::vector<std::string>;
    unsetenv("PS2X_GS_WARMUP");
    list.Open(1, 1, 1, shipped, local);
    check(list.StartupWork(false) == Keys{"d"}, "desktop: no extra replay by default");
    list.Open(1, 1, 1, shipped, local, 2);
    check(list.StartupWork(false) == Keys{"c", "b", "d"}, "file-order prefix + only missing shipped entries");
    setenv("PS2X_GS_WARMUP", "0", 1);
    check(list.StartupWork(true).empty(), "off: no jobs");
    list.Learn("e");
    unsetenv("PS2X_GS_WARMUP");
    list.Open(1, 1, 1, shipped, local, 2);
    check(list.StartupWork(true) == Keys{"a", "b", "c", "d", "e"}, "fresh: rebuild union; off kept learning");
    list.Open(1, 1, 2, shipped, local, 2);
    check(list.StartupWork(false) == Keys{"x", "y"}, "foreign entries preserved but never mixed");
    list.Open(1, 1, 3, shipped, local, 2);
    check(list.StartupWork(false).empty(), "unknown feature tag: no speculative jobs");
}

void testHandoff()
{
    // Simulated handles are unique and nonzero. Include embedded nulls as in serialized selectors.
    GSWarm::Handoff<unsigned> pending;
    const std::vector<std::string> keys{std::string("a\0x", 3), std::string("a\0y", 3), "c", "d", "e"};
    pending.Prepare(keys, 4);
    check(pending.Publish(keys[0], 1), "worker first");
    check(pending.Claim(keys[0]) == 1 && !pending.Claim(keys[0]), "take exactly once");
    check(!pending.Claim(keys[1]) && !pending.Needed(keys[1]), "draw first: regular build, skip queued job");
    check(!pending.Publish(keys[1], 2), "late handle stays with worker");
    check(pending.Publish(keys[2], 3) && !pending.Publish(keys[2], 4), "no overwrite");
    check(pending.Needed(keys[4]) && !pending.Publish(keys[4], 5), "above cap: disk only");
    check(!pending.Claim("missing"), "unknown selector: regular build");
    std::vector<unsigned> released;
    pending.Close([&](unsigned h) { released.push_back(h); });
    check(released == std::vector<unsigned>{3}, "only unused live handles released on shutdown");

    // Race publication and draw for the same keys. Every built handle must have exactly one owner.
    std::vector<std::string> jobs;
    for (unsigned i = 1; i <= 512; ++i)
        jobs.push_back(std::to_string(i));
    pending.Prepare(jobs, 128);
    GSWarm::Pool pool;
    std::atomic<unsigned> built{0}, discarded{0};
    pool.Start(jobs, 4, false, [&](const std::string& key) {
        if (pending.Needed(key))
        {
            ++built;
            if (!pending.Publish(key, static_cast<unsigned>(std::stoul(key))))
                ++discarded;
        }
    });
    unsigned adopted = 0;
    for (size_t i = 0; i < jobs.size(); i += 2)
    {
        if (const unsigned h = pending.Claim(jobs[i]))
        {
            check(h == i + 1, "exact selector");
            ++adopted;
        }
    }
    pool.Wait();
    unsigned unused = 0;
    pending.Close([&](unsigned) { ++unused; });
    check(pool.Done() == jobs.size(), "all jobs processed");
    check(unused == 64 && adopted + unused <= 128, "retention cap survives concurrent claims");
    check(built == discarded + adopted + unused, "no orphaned or double-owned handles");
}
} // namespace

int main()
{
    char pattern[] = "/tmp/ghr-warm-XXXXXX";
    if (!mkdtemp(pattern))
        return 1;
    int result = 0;
    try
    {
        testLists(pattern);
        testHandoff();
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "gs warm test: %s\n", e.what());
        result = 1;
    }
    std::filesystem::remove_all(pattern);
    return result;
}
