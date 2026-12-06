// Guest calls from natives on fibers: guest_call.h says what and why.

#include "kamite/game/guest_call.h"
#include "kamite/native/ee_ctx.h"

#include "runtime/ee_scheduler.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <utility>
#include <xmmintrin.h>

// minicoro (thirdparty/minicoro, Unlicense / MIT-0). Windows: its fibers mode (C++ exceptions such as
// EeDispatcherTransfer unwind on a Windows fiber as on any thread; K's round 2: the asm mode only once checked there).
// Elsewhere its asm switch with stacks from a virtual-memory reservation. 16 MB: what GHR.exe's own stack is
// (/STACK:16777216, src/CMakeLists.txt): the callees' C++ frames run on it.
#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#define MINICORO_IMPL
#define MCO_NO_MULTITHREAD
#if defined(_WIN32)
#define MCO_USE_FIBERS
#else
#define MCO_USE_VMEM_ALLOCATOR
#endif
#define MCO_DEFAULT_STACK_SIZE (16u * 1024u * 1024u)
#include "minicoro.h"

extern const char *(*g_ps2xSaveStateBlocker)(); // runtime ps2_save_state.cpp: save states wait while it says why

namespace kamite::game::guest
{
    namespace
    {
        using kamite::native::RealEnv;
        namespace ee = kamite::native::ee;

        enum class State : uint8_t
        {
            Idle,    // free
            Running, // on its fiber now
            Parked,  // waiting for its trampoline
            Done,    // the body returned (the resumer reads the result and frees it)
        };

        struct Worker
        {
            mco_coro *co = nullptr;
            State state = State::Idle;
            int index = 0;
            uint32_t trampoline = 0;
            uint32_t site = 0;         // the original's return address for the call it makes now (siteOf)
            Body body = nullptr;
            RealEnv env{nullptr, nullptr};
            R5900Context *ctx = nullptr;
            int threadId = 0;
            bool result = false;
            bool parkedOnce = false;
            unsigned int mxcsr = 0;      // the resumer's (the game thread's: chop + DAZ / FTZ), set on the fiber
            std::exception_ptr error;   // a throw on the fiber, rethrown on the resumer's stack
        };

        std::array<Worker, kTrampolines> g_workers;
        PS2Runtime *g_runtime = nullptr;
        bool g_begun = false;
        int g_parked = 0;
        Worker *g_current = nullptr; // the worker whose fiber runs now (EE thread only)
#if !defined(KAMITE_RELEASE)
        // KAMITE_GUEST_PARK=1 (dev, K's round 2 Q3: the forced-park replay, its own run): every guest call of a
        // fiber native parks before it is made, so the trampoline path runs on every call. Its timing differs from a
        // normal run (a dispatch per park): never in a batch with other work.
        bool g_forcePark = false;
#endif

        const char *stateBlocker() { return g_parked > 0 ? "a native is parked on a fiber (guest call)" : nullptr; }

        void park(Worker &w)
        {
            w.state = State::Parked;
            w.parkedOnce = true;
            ++g_parked;
            mco_yield(w.co);
            // resumed by the trampoline (State::Running set there); the float mode is the fiber's own on Windows
            _mm_setcsr(w.mxcsr);
        }

        void workerMain(mco_coro *co)
        {
            Worker &w = *static_cast<Worker *>(mco_get_user_data(co));
            for (;;)
            {
                _mm_setcsr(w.mxcsr);
                try
                {
                    w.result = w.body(w.env, w.ctx);
                }
                catch (...) // the body's own throw (a callee's is caught at the call): carried to the resumer
                {
                    w.error = std::current_exception();
                    w.result = true;
                }
                w.state = State::Done;
                mco_yield(co);
            }
        }

        template <int I>
        void trampoline(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

        template <int... I>
        void registerTrampolines(PS2Runtime &runtime, std::integer_sequence<int, I...>)
        {
            ((g_workers[I].index = I, g_workers[I].trampoline = kTrampolineBase + 4u * I,
              runtime.registerFunction(kTrampolineBase + 4u * I, &trampoline<I>)),
             ...);
        }

        void begin(PS2Runtime *runtime)
        {
            if (g_begun)
                return;
            g_begun = true;
            g_runtime = runtime;
            registerTrampolines(*runtime, std::make_integer_sequence<int, kTrampolines>{});
            g_ps2xSaveStateBlocker = &stateBlocker;
#if !defined(KAMITE_RELEASE)
            const char *force = std::getenv("KAMITE_GUEST_PARK");
            g_forcePark = force && *force && *force != '0';
            if (g_forcePark)
                std::fprintf(stderr, "[guest_call] KAMITE_GUEST_PARK: every fiber native's guest call parks\n");
#endif
        }

        Worker *acquire()
        {
            for (Worker &w : g_workers)
            {
                if (w.state != State::Idle)
                    continue;
                if (!w.co)
                {
                    mco_desc desc = mco_desc_init(&workerMain, 0u);
                    desc.user_data = &w;
                    if (mco_create(&w.co, &desc) != MCO_SUCCESS)
                    {
                        w.co = nullptr;
                        std::fprintf(stderr, "[guest_call] can't create a fiber\n");
                        return nullptr;
                    }
                }
                return &w;
            }
            static bool told = false;
            if (!told)
                std::fprintf(stderr, "[guest_call] all %d trampolines hold parked natives: the original runs instead\n",
                             kTrampolines);
            told = true;
            return nullptr;
        }

        // Switch to w's fiber; back here once it finishes or parks. true = ran (finished or parked), false = declined.
        bool resume(Worker &w)
        {
            w.mxcsr = _mm_getcsr();
            Worker *previous = g_current;
            g_current = &w;
            mco_resume(w.co);
            g_current = previous;
            if (w.state == State::Done)
            {
                const bool result = w.result, parkedOnce = w.parkedOnce;
                std::exception_ptr error = w.error;
                w.error = nullptr;
                w.state = State::Idle;
                if (error)
                    std::rethrow_exception(error);
                if (!result && parkedOnce)
                    std::fprintf(stderr, "[guest_call] native at 0x%08X declined after it parked (a native bug)\n",
                                 w.ctx ? w.ctx->pc : 0u);
                return result || parkedOnce;
            }
            if (w.error) // parked on a callee's throw: the throw goes on from here (the thread waits in the callee)
            {
                std::exception_ptr error = w.error;
                w.error = nullptr;
                std::rethrow_exception(error);
            }
            return true;
        }

        template <int I>
        void trampoline(uint8_t *, R5900Context *ctx, PS2Runtime *runtime)
        {
            Worker &w = g_workers[I];
            const int thread = runtime->eeScheduler().currentThreadId();
            if (w.state != State::Parked || ctx != w.ctx || thread != w.threadId)
            {
                std::fprintf(stderr, "[guest_call] trampoline 0x%08X entered with no native parked for it (state %d, "
                                     "thread %d / %d)\n",
                             w.trampoline, static_cast<int>(w.state), thread, w.threadId);
                runtime->requestStop();
                return;
            }
            --g_parked;
            w.state = State::Running;
            resume(w);
        }
    }

    bool run(Body body, RealEnv &env, R5900Context *ctx)
    {
        begin(env.runtime);
        Worker *w = acquire();
        if (!w)
            return false;
        w->body = body;
        w->env = env;
        w->env.fiber = true;
        w->env.ctx = ctx;
        w->ctx = ctx;
        w->threadId = env.runtime->eeScheduler().currentThreadId();
        w->parkedOnce = false;
        w->error = nullptr;
        w->state = State::Running;
        return resume(*w);
    }

    int parked() { return g_parked; }

    void abandonParked()
    {
        for (Worker &w : g_workers)
            if (w.state == State::Parked)
            {
                mco_destroy(w.co);
                w.co = nullptr;
                w.error = nullptr;
                w.state = State::Idle;
            }
        g_parked = 0;
    }

    uint32_t siteOf(uint32_t ra)
    {
        const uint32_t i = (ra - kTrampolineBase) / 4u;
        if (ra < kTrampolineBase || i >= static_cast<uint32_t>(kTrampolines) || (ra & 3u) != 0u)
            return ra;
        return g_workers[i].site;
    }

    void call(RealEnv &env, R5900Context *ctx, uint32_t target, kamite::native::Ra ra, bool indirect)
    {
        Worker &w = *g_current;
        w.site = ra.value;
        ee::setS32(ctx, ee::ra, w.trampoline);
#if !defined(KAMITE_RELEASE)
        if (g_forcePark)
        {
            ctx->pc = target;
            ctx->in_delay_slot = false;
            park(w);
            return;
        }
#endif
        bool returned = false;
        try
        {
            returned = indirect ? env.runtime->callGuestFunctionIndirect(env.ram, ctx, target, target, w.trampoline)
                                : env.runtime->callGuestFunction(env.ram, ctx, target, target, w.trampoline);
        }
        catch (...) // the callee waits (EeDispatcherTransfer): park; the throw goes on from the resumer's stack
        {
            w.error = std::current_exception();
            park(w);
            return;
        }
        if (!returned) // due before the call (pc = the callee) or the callee yielded part-way: the thread comes back
            park(w);   // to the trampoline when the callee returns
    }

    void hostCall(RealEnv &env, R5900Context *ctx, uint32_t target)
    {
        if (!env.runtime->hasFunction(target))
            return;
        const PS2Runtime::RecompiledFunction fn = env.runtime->lookupFunction(target);
        if (!fn)
            return;
        ctx->pc = target; // a hooked function finds its hook by the pc
        env.runtime->eeScheduler().beginHostCall();
        fn(env.ram, ctx, env.runtime);
        env.runtime->eeScheduler().endHostCall();
    }

    void backEdge(RealEnv &env, uint32_t cycles)
    {
        if (!env.runtime->eeCheckpointDue(cycles))
            return;
        Worker &w = *g_current;
        env.ctx->pc = w.trampoline; // the scheduler dispatches it as it would the original's loop head
        env.ctx->in_delay_slot = false;
        park(w);
    }
}
