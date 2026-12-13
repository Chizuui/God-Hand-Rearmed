#pragma once

// The built-in sampling profiler (Android; GHR.ini [Runtime] KAMITE_PROFILE: 0 = off, unset or 1 = 250 Hz, else Hz): each
// thread's CPU time sampled by a SIGPROF timer of its own, the interrupted program counters counted by thread and by
// module offset. logs/profile.txt (in the REPORT zip) holds the counts since the start, the log a summary every 30 s;
// tools/android/symbolize_profile.py names the offsets from the build's unstripped libraries.
namespace kamite::sampling_profiler
{
    void start();
}
