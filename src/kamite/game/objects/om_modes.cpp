// The breakable map objects' mode handlers, native (Native 60 FPS pilot: claude/native-60-map.md, decisions in
// claude/native-60-plan.md). Fourteen cOl* / cOm* classes (their RTTI names below) share these modes:
//   mode 0  cOmBase_checkDamage: hp <= 0 -> mode 2, another hit -> mode 1 (not native: no frame-rate rule)
//   mode 1  the hit recoil: a 15-frame wait in which the object takes no damage, then mode 0     <- here
//   mode 2  the break: effect, sound, item drop, debris; 30 frames, a 15-frame fade, then mode 3 (batch 2)
//   mode 3  cOmBase_dieCommon -> ReleaseObj
// The decomp has these as func_XXXXXXXX (13 of the 14 mode 1s are one source, src/cod/00173e60.c); the functions keep
// its names. The classes have no decomp headers: their +0x654 timer is read raw (the name goes upstream).
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they are the decomp's logic; at 60 they do what the patches
// they replace did (km_fps60_countdown_self: the timer steps on the tick only).

#include "kamite/game/game_native.h"
#include "kamite/game/view/cObj.h"

namespace kamite::game::objects
{
    namespace
    {
        using kamite::native::NativeFunction;
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kModeTimer = 0x654u; // s16: the current mode's frame timer (these classes; no decomp name)

        // Mode 1, the hit recoil (func_00173E60; cOl18's 0x1793D0 also plays a sound at its start: batch 2).
        template <class Env>
        bool hitRecoil(Env &env, R5900Context *ctx)
        {
            uint32_t at;
            if (!recordAt(ee::u32(ctx, ee::a0), kModeTimer + 2u, at))
                return false;
            const view::cObj<Env> self{env, at};
            const auto timer = view::raw<int16_t>(self, kModeTimer);
            switch (self.phase())
            {
            case 0:
                timer = 15;
                self.phase() = 1;
                self.step() = 0;
                self.stepArg() = 0;
                [[fallthrough]];
            case 1:
                if (tick(env)) // [fr] one step per 30 FPS frame
                    timer -= 1;
                if (timer > 0)
                {
                    backEdge(env); // retail returns through a back-edge
                    return returnToCaller(ctx);
                }
                self.stepArg() = 0;
                self.mode() = 0;
                self.phase() = 0;
                self.step() = 0;
                return returnToCaller(ctx);
            default:
                return returnToCaller(ctx);
            }
        }

        struct Class
        {
            const char *rtti;
            const char *mode1;
            uint32_t mode1Address;
            bool checked = false; // calls at both rates, 0 mismatches over all cases (on by default)
        };
        // The classes whose mode 1 is hitRecoil as it stands (cOl18's waits for batch 2's guest calls).
        constexpr Class kClasses[] = {
            {"cOl0e", "func_00173E60", 0x173E60u}, {"cOl10", "func_00174C28", 0x174C28u},
            {"cOl19", "func_0017A180", 0x17A180u}, {"cOl1d", "func_0017CA90", 0x17CA90u},
            {"cOl2d", "func_00181C98", 0x181C98u}, {"cOm00", "func_00186E08", 0x186E08u},
            {"cOm08", "func_0018B718", 0x18B718u}, {"cOm09", "func_0018C520", 0x18C520u, true},
            {"cOm0a", "func_0018D310", 0x18D310u}, {"cOm0b", "func_0018E0C8", 0x18E0C8u},
            {"cOm24", "func_00199440", 0x199440u}, {"cOm31", "func_0019C9F8", 0x19C9F8u},
            {"cOm3e", "func_0019F528", 0x19F528u},
        };
    }

    // Native 60 FPS family "om_modes" (KAMITE_NATIVE_OM_MODES; KAMITE_NATIVE_OFF=om_modes: the recompiled functions with
    // their patches). Each is shadowed until cases call it at both rates with 0 mismatches; then checked (on by default).
    // cOm09 (taru): K's BREAKABLES_NATIVE60FPS case, Dec 5 (15 / 15 at 30, 30 / 30 at 60).
    void registerNatives()
    {
        for (const Class &c : kClasses)
        {
            // The class dispatchers (func_00173CB0 and its 13 twins) call the mode through the class's mode table and
            // write a0 / a1 before their next call: void, compared by what lasts. One possible checkpoint (the
            // back-edge at the end): charged at the end.
            NativeFunction fn{c.mode1, c.mode1Address, "om_modes", c.checked, &hitRecoil<RealEnv>, &hitRecoil<ShadowEnv>,
                              nullptr};
            fn.flags = NativeFunction::kRenderPath | NativeFunction::kChargeAtEnd;
            fn.returns = 0u;
            kamite::native::registerFunction(fn);
        }
    }
}
