#pragma once

// The natives' shared undo log (the sweep's lean memory layer, claude/sweep-map.md (2)). A native whose checks can fail
// part-way writes RAM at once, in the original's order, and saves each write's old bytes here; a decline puts them back
// newest first, so the recompiled function then runs on RAM as it was. One buffer per thread, allocated once: a save is
// an entry and a copy, nothing grows. GridMem (collision_mem.h), JournalEnv (motion.cpp) and Journal (packet.cpp) log
// here; each keeps its own busy flag (a second one of the same kind inside declines, as before), and they nest: each
// takes a mark at its start, rolls back to its mark, and the log empties when the outermost one ends.
// Measured (K's A/B, Dec 3, claude/sweep-map.md (2)): the layers' share of the host thread 0.40% -> 0.19%; in play the
// log peaks at 5,645 entries / 55 KB.

#include "kamite/native/native_function.h"

#include <cstdint>
#include <cstring>
#include <memory>

namespace kamite::native
{
    struct UndoLog
    {
        struct Entry
        {
            uint32_t at;   // RAM offset
            uint32_t size; // bytes
            uint32_t old;  // where its old bytes start in `bytes`
        };
        static constexpr uint32_t kEntries = 1u << 18;
        static constexpr uint32_t kBytes = 1u << 22;
        std::unique_ptr<Entry[]> entries{new Entry[kEntries]};
        std::unique_ptr<uint8_t[]> bytes{new uint8_t[kBytes]};
        uint32_t count = 0, used = 0;
        uint32_t depth = 0; // layers open
    };

    inline UndoLog &undoLog()
    {
        thread_local UndoLog log;
        return log;
    }

    struct UndoMark
    {
        uint32_t count, used;
    };
    inline UndoMark undoOpen(UndoLog &log)
    {
        ++log.depth;
        return UndoMark{log.count, log.used};
    }
    // memcpy with the common sizes as fixed-size copies (inlined; the rest a call)
    KM_NATIVE_INLINE void undoCopy(void *to, const void *from, uint32_t size)
    {
        switch (size)
        {
        case 4:
            std::memcpy(to, from, 4);
            break;
        case 8:
            std::memcpy(to, from, 8);
            break;
        case 16:
            std::memcpy(to, from, 16);
            break;
        case 32:
            std::memcpy(to, from, 32);
            break;
        case 64:
            std::memcpy(to, from, 64);
            break;
        default:
            std::memcpy(to, from, size);
        }
    }
    // Saves [p, p + size) (RAM offset `at`); false when the log is full (the caller declines: nothing written).
    KM_NATIVE_INLINE bool undoSave(UndoLog &log, uint32_t at, const uint8_t *p, uint32_t size)
    {
        if (log.count == UndoLog::kEntries || size > UndoLog::kBytes - log.used)
            return false;
        log.entries[log.count++] = UndoLog::Entry{at, size, log.used};
        undoCopy(log.bytes.get() + log.used, p, size);
        log.used += size;
        return true;
    }
    // The RAM pointer a rollback writes through: an env that logs (JournalEnv) gives its own env's (rawAt), so a
    // rollback inside it never logs (its log may be the full one being rolled back).
    template <class Env>
    KM_NATIVE_INLINE uint8_t *undoAt(Env &env, uint32_t offset, uint32_t size)
    {
        if constexpr (requires { env.rawAt(offset, size); })
            return env.rawAt(offset, size);
        else
            return env.at(offset, size);
    }
    // Puts back every save since `mark`, newest first.
    template <class Env>
    inline void undoRollback(UndoLog &log, Env &env, UndoMark mark)
    {
        for (uint32_t i = log.count; i-- > mark.count;)
        {
            const UndoLog::Entry &w = log.entries[i];
            std::memcpy(undoAt(env, w.at, w.size), log.bytes.get() + w.old, w.size);
        }
        log.count = mark.count;
        log.used = mark.used;
    }
    inline void undoClose(UndoLog &log)
    {
        if (--log.depth == 0u)
            log.count = log.used = 0;
    }
    // A write the log couldn't save lands here (the caller has declined; nothing reads it).
    inline uint8_t *undoScratch()
    {
        alignas(16) thread_local uint8_t scratch[64 * 1024];
        return scratch;
    }
}
