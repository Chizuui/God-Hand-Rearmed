#include <cstdio>
// Mode 0 phase handlers, group F, native (family "em_acts"; the decomp's src/cod/00230f20.c .. 00235d00.c and 0020c000 .. 0021a400):
// the enemies' set pieces and reactions. Each is a step machine on the step byte (+0x2F6), one update a call, two steps a phase
// (an even step starts a motion and falls into the odd one that plays it).
//
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60 hooks
// of the recompiled functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto) and the countdowns that
// step once a 30 FPS frame (handler.h exactLoad). A step store without a hook is a plain store. The timers that run on the speed
// rate (+0x600 and the like) have no hook: they take the rate as the game does.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kGetPlayer = 0x2DB6B0u;   // Getplayer()
        constexpr uint32_t kGameLevel = 0x1FA010u;   // cCoreSave_getGameLevel(&D_00569B70)
        constexpr uint32_t kBlendFrames = 0x276468u; // Obj0000_Get_Byte_17C3_NZ_2_276468(self)
        constexpr uint32_t kRecover = 0x2705D8u;     // func_002705D8(self)
        constexpr uint32_t kCoreSave = 0x569B70u;    // D_00569B70
        constexpr float kLevelScale[3] = {0.75f, 0.8f, 0.9f}; // the timer's scale at game level 1 (and others), 2, 3 and 4
        constexpr float kTurn30 = 0.19634955f;       // pi / 16, the turn of a 30 FPS frame

        // A jump table's group of an enemy number (outside the table: group 0, the switch's default)
        template <size_t N>
        KM_NATIVE_INLINE uint32_t group(const uint8_t (&table)[N], int32_t first, int32_t emNo)
        {
            const uint32_t i = static_cast<uint32_t>(emNo) - static_cast<uint32_t>(first);
            return i < N ? table[i] : 0u;
        }

        // The game level's group of the roll / scale switches (jump tables {0, 1, 2, 2, 3} over levels 1 .. 5; the default is group 0)
        KM_NATIVE_INLINE uint32_t levelGroup(uint32_t level)
        {
            return level == 2u ? 1u : (level == 3u || level == 4u) ? 2u : level == 5u ? 3u : 0u;
        }

        template <class Env, uint32_t Frame>
        struct Act : Enemy<Env>
        {
            using E = Enemy<Env>;
            Act(Env &e, R5900Context *c) : E(e, c, Frame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, Frame); }

            // cEm00's unnamed fields, read raw
            view::Field<Env, int16_t> i16(uint32_t offset) const { return this->template field<int16_t>(offset); }
            view::Field<Env, uint16_t> u16(uint32_t offset) const { return this->template field<uint16_t>(offset); }
            view::Field<Env, int32_t> i32(uint32_t offset) const { return this->template field<int32_t>(offset); }
            view::Field<Env, uint32_t> u32(uint32_t offset) const { return this->template field<uint32_t>(offset); }
            view::Field<Env, uint8_t> u8(uint32_t offset) const { return this->template field<uint8_t>(offset); }
            view::Field<Env, float> f32(uint32_t offset) const { return this->template field<float>(offset); }
            bool seq(uint32_t mask) const { return (static_cast<uint32_t>(this->em().seqFlags()) & mask) != 0u; }

            uint32_t level(uint32_t ra) { return this->call(kGameLevel, ra, {word(kCoreSave)}); }
            uint32_t blend(uint32_t ra) { return this->call(kBlendFrames, ra, {this->s()}) & 0xFFFFu; }
            void recover(uint32_t ra) { this->call(kRecover, ra, {this->s()}); }
            // The pair of records at `offset` / `offset + 4` of the pack, started as a motion
            void play(uint32_t ra, uint32_t offset, uint32_t n, uint32_t blendFrames, float start = 0.0f)
            {
                this->startMotion(ra, this->record(offset), this->record(offset + 4u), n, start, blendFrames);
            }
            // blend frames, then the pair's motion
            void playFrom(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n, float start = 0.0f)
            {
                const uint32_t b = blend(raBlend);
                play(raMotion, offset, n, b, start);
            }
            // The step's own sound: GetSeqSEBase, then the call (bank 1, the base as a short)
            void baseSound(uint32_t raBase, uint32_t raSound, int32_t add = 0)
            {
                const uint32_t base = this->call(fn::kSeBase, raBase, {this->s()});
                this->sound(raSound, 1u, static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(base + static_cast<uint32_t>(add)))));
            }
            uint32_t playerPos(uint32_t ra)
            {
                const uint32_t gene = this->call(kGetPlayer, ra, {});
                return static_cast<uint32_t>(this->template mem<uint32_t>(gene + 0xF0u));
            }
            static int32_t scaled(int32_t n, float k) { return FPU_CVT_W_S(fmul(FPU_CVT_S_W(n), k)); }
            // timerA scaled by the game level: k[0] (level 1 and the others), k[1] (2), k[2] (3, 4); level 5 keeps it
            void scaleTimerByLevel(uint32_t lv, const float (&k)[3]) const
            {
                if (lv == 5u)
                    return;
                const uint32_t i = lv == 2u ? 1u : (lv == 3u || lv == 4u) ? 2u : 0u;
                this->em().timerA() = scaled(this->em().timerA(), k[i]);
            }
            // The yaw copy (+0x600) and the yaw (+0x104) both turn toward Gene by the same Turn_dest, each wrapped by Adjust_theta
            void yawTurn(uint32_t raPlayer, uint32_t raTurn, uint32_t raAdjA, uint32_t raAdjB, float step)
            {
                const uint32_t from = this->em().pos();
                const uint32_t pos = playerPos(raPlayer);
                const float max = fmul(this->em().speedRate(), step);
                this->call(0x2DA038u, raTurn, {word(from), word(pos)}, {this->em().timer(), max}); // Turn_dest
                const float turn = this->f0();
                float yaw = fadd(this->em().timer(), turn);
                this->em().timer() = yaw;
                this->call(0x1F7D48u, raAdjA, {}, {yaw}); // Adjust_theta
                this->em().timer() = this->f0();
                yaw = fadd(this->f32(0x104u), turn);
                this->f32(0x104u) = yaw;
                this->call(0x1F7D48u, raAdjB, {}, {yaw});
                this->f32(0x104u) = this->f0();
            }
            // The enemies' speed rate read as a state (km_fps60_em_rate_f1_*): doubled for an enemy in cEmManage's list [fr]
            bool listed(uint32_t obj) const
            {
                uint32_t slot = this->template mem<uint32_t>(0x5864F0u + 0x500u);
                for (int guard = 0; guard < 128 && slot >= 0x100000u && slot < 0x2000000u - 16u; ++guard)
                {
                    if (this->template mem<uint32_t>(slot + 8u) == obj)
                        return obj != 0u;
                    slot = this->template mem<uint32_t>(slot + 4u);
                }
                return false;
            }
            float stateRate() const
            {
                const float rate = this->em().speedRate();
                return rate::k() > 1u && listed(this->self) ? rate * rate::updates() : rate; // [fr] km_fps60_em_rate_*: x k
            }
            // x = x * keep + target * share on pos.x and pos.z (home as the target), keep + share = 1 [fr] km_rate_em_keep_f3f2: the 0.99
            // becomes its root and the 0.01 the rest of 1, before the first product
            void pullHome()
            {
                float keep = bitsToFloat(0x3F7D70A4u), share = bitsToFloat(0x3C23D70Au);
                if (rate::k() > 1u)
                {
                    keep = rate::root(keep);
                    share = 1.0f - keep;
                }
                const uint32_t pos = this->em().pos();
                const float x = this->template mem<float>(pos);
                this->template mem<float>(pos) = fadd(fmul(x, keep), fmul(this->em().home().x(), share));
                const uint32_t pos2 = this->em().pos();
                const float z = this->template mem<float>(pos2 + 8u);
                this->template mem<float>(pos2 + 8u) = fadd(fmul(z, keep), fmul(this->em().home().z(), share));
            }
            // The x, y, z of a position to another (skipped when it is the same one)
            void copyXyz(uint32_t from, uint32_t to)
            {
                if (to == from)
                    return;
                const uint32_t x = this->template mem<uint32_t>(from), y = this->template mem<uint32_t>(from + 4u), z = this->template mem<uint32_t>(from + 8u);
                this->template mem<uint32_t>(to) = x;
                this->template mem<uint32_t>(to + 4u) = y;
                this->template mem<uint32_t>(to + 8u) = z;
            }
            // The enemies' staggered thinking: D_007476B0 & 7 == the slot word's & 7 [fr] km_fps60_think_*: at 60 FPS the update after the
            // 30 FPS frame's first never thinks (slot + 1 is never the slot), the first reads the 30 FPS frame count
            bool thinkNow(uint32_t slotOffset) const
            {
                const uint32_t slot = this->u32(slotOffset);
                uint32_t clock = this->template mem<uint32_t>(0x7476B0u);
                if (rate::k() > 1u)
                    clock = this->held() ? slot + 1u : rate::frame30(this->env.ram);
                return (clock & 7u) == (slot & 7u);
            }
            uint32_t pos() const { return this->em().pos(); }
        };

        // ================================================================================================================
        // func_0020CAC8, func_0020CD00: whether the enemy takes the counter (a dodge / counter move) now; the checks it
        // shares, then a roll by the game level; the first (arg 1: forced) starts phase 0x46, the second the counter (0x0A)
        // ================================================================================================================
        template <class Env>
        struct F20CAC8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            int32_t run()
            {
                const uint64_t force = ee::u64(this->ctx, ee::a1);
                const uint32_t player = this->call(kGetPlayer, 0x20CAE8u, {});
                const uint32_t kind = this->u8(0x17BCu);
                if (kind == 1u)
                {
                    if ((this->irand(0x20CB20u) & 1u) != 0u)
                        return 0;
                }
                else if (kind != 2u)
                    return 0;
                if (this->template mem<uint8_t>(0x5CB010u) != 0u)
                    return 0;
                if (this->call(0x12C748u, 0x20CB44u, {word(player)}) != 0u) // Obj0000_Get_Field_5FC_NE_Zero_12C748
                    return 0;
                if (this->call(0x26F1D8u, 0x20CB54u, {this->s()}) != 0u)
                    return 0;
                const uint32_t move = this->em().seqFlags();
                if ((move & 0x100u) != 0u || this->i32(0x17ACu) <= 0)
                    return 0;
                if (flt(2.3561945f, this->f32(0x760u)))
                    return 0;
                if (flt(this->stateRate(), 1.0f)) // [fr] em_rate_f1_s0
                    return 0;
                if (flt(0.0f, this->f32(0x1740u)))
                    return 0;
                if ((move & 8u) != 0u || (move & 0x20u) != 0u || (move & 4u) != 0u)
                    return 0;
                const int32_t n = this->template mem<int16_t>(this->u32(0x698u) + 0x46u);
                if (n < 0x17 || (n >= 0x19 && n != 0x1B))
                    return 0;
                static constexpr uint32_t kRoll[4] = {8u, 6u, 4u, 3u}; // one in 8 / 6 / 4 / 3 by the game level
                static constexpr uint32_t kRa[4] = {0x20CC64u, 0x20CC78u, 0x20CC88u, 0x20CC9Cu};
                const uint32_t g = levelGroup(this->level(0x20CC34u));
                bool ok = this->irand(kRa[g]) % kRoll[g] == 0u;
                if (force == 1u)
                    ok = true;
                if (!ok)
                    return 0;
                this->setState(0, 0x46, 0, 0);
                return 1;
            }
        };
        // Em_rollCounter's two kind tables: the kind (damage kind - 1: 0x55 entries) that rolls at all (1), and the roll's group (kind - 0xC: 0x4A entries)
        //   kind group of the roll table: 0 default, 1: kinds 0xC 0xD 0xF, 2: kinds 0x15 .. 0x18 0x1B, 3: none (0x1C 0x2C 0x30 0x36 0x52 0x55)
        constexpr uint8_t kT20CD00_20CE10[0x55] = {1, 1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        constexpr uint8_t kT20CD00_20CE54[0x4a] = {1, 1, 0, 1, 0, 0, 0, 0, 0, 2, 2, 2, 2, 0, 0, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 3};
        template <class Env>
        struct F20CD00 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            bool high(uint32_t ra) { return static_cast<int32_t>(this->level(ra)) >= 2; } // the game level is 2 or more
            // Em_rollCounter: counterReady (+0x17B9) by the roll group; the sites follow the original's code
            bool rollCounter(uint32_t group)
            {
                const uint32_t ready = this->u8(0x17B9u);
                bool ok = false;
                if (group == 0u)
                {
                    if (ready == 1u)
                        ok = high(0x20CEB0u) && (this->irand(0x20CEF0u) & 0x1Fu) == 3u;
                    else if (ready == 2u || ready == 3u)
                        ok = high(0x20CECCu) ? (this->irand(0x20CEE0u) & 0xFu) == 3u : (this->irand(0x20CEF0u) & 0x1Fu) == 3u;
                }
                else if (group == 1u)
                {
                    if (ready == 1u)
                        ok = high(0x20CF44u) && (this->irand(0x20CF58u) & 0x1Fu) == 3u;
                    else if (ready == 2u)
                        ok = high(0x20CF6Cu) ? (this->irand(0x20CF80u) & 0xFu) == 3u : (this->irand(0x20CF90u) & 0x1Fu) == 3u;
                    else if (ready == 3u)
                        ok = high(0x20CFA0u) ? this->irand(0x20CFB4u) % 3u == 2u : (this->irand(0x20CFE0u) & 7u) == 3u;
                    if ((this->em().emFlags2() & 0x4000000u) != 0u)
                        ok = true;
                }
                else if (group == 2u)
                {
                    if (ready == 1u)
                        ok = high(0x20D028u) && (this->irand(0x20D03Cu) & 7u) == 0u;
                    else if (ready == 2u || ready == 3u)
                        ok = (this->irand(0x20D04Cu) & 3u) == 0u;
                    if ((this->em().emFlags2() & 0x4000000u) != 0u)
                        ok = true;
                }
                return ok;
            }
            // Em_restoreCounterVital, the hit sound cleared, and the state: mode 0, `phase`, step 0, `arg`
            void counter(uint32_t phase, uint32_t arg)
            {
                const int32_t cv = this->i32(0x17ACu);
                const int16_t hpMax = this->em().hpMax();
                this->em().hp() = static_cast<int16_t>(cv >= hpMax ? hpMax : cv);
                this->i32(0x17C4u) = -1;
                this->u16(0x17C8u) = uint16_t{0};
                this->setState(0, static_cast<uint8_t>(phase), 0, static_cast<uint8_t>(arg));
            }
            int32_t run()
            {
                const uint32_t player = this->call(kGetPlayer, 0x20CD1Cu, {});
                if ((this->em().emFlags2() & 0x4000000u) == 0u)
                {
                    if (this->template mem<uint8_t>(0x5CB010u) != 0u)
                        return 0;
                    if (this->call(0x12C748u, 0x20CD48u, {word(player)}) != 0u) // Obj0000_Get_Field_5FC_NE_Zero_12C748
                        return 0;
                }
                if (this->call(0x26F1D8u, 0x20CD58u, {this->s()}) != 0u)
                    return 0;
                const uint32_t move = this->em().seqFlags();
                if ((move & 0x100u) != 0u || this->i32(0x17ACu) <= 0)
                    return 0;
                if (flt(2.3561945f, this->f32(0x760u)))
                    return 0;
                if (flt(this->stateRate(), 1.0f)) // [fr] em_rate_f1_s1
                    return 0;
                if (flt(0.0f, this->f32(0x1740u)))
                    return 0;
                if ((move & 8u) != 0u || (move & 0x20u) != 0u || (move & 4u) != 0u)
                    return 0;
                const uint32_t damage = this->u32(0x698u);
                const int32_t kind = this->template mem<int16_t>(damage + 0x46u);
                if (group(kT20CD00_20CE10, 1, kind) == 0u)
                    return 0;
                const int32_t no = this->em().emNo();
                if (no >= 0x220 && no < 0x223)
                {
                    if ((this->irand(0x20D0C0u) & 7u) != 3u)
                        return 0;
                    counter(0x12u, 1u);
                    return 1;
                }
                if (!rollCounter(group(kT20CD00_20CE54, 0xC, kind)))
                    return 0;
                counter(0xAu, 0u);
                return 1;
            }
        };
//REG addValue<F20CAC8>("func_0020CAC8", 0x20CAC8u, 0x238u);
//REG addValue<F20CD00>("func_0020CD00", 0x20CD00u, 0x438u);

        // ================================================================================================================
        // func_00210EE8: the stand-up wait (a motion by enemy), keeping pos pulled toward home, ended by the flag 0x20000000 or the slide timer
        // ================================================================================================================
        // groups of the jump table 0x434470 (emNo 0x202 .. 0x27e; 0 = the default): see kStandRecords210EE8 for what each takes
        constexpr uint8_t kT210EE8_210F60[0x7d] = {1, 1, 0, 15, 15, 15, 15, 17, 7, 7, 14, 7, 7, 18, 18, 18, 0, 1, 4, 4, 1, 1, 7, 0, 4, 4, 4, 4, 4, 17, 19, 19, 19, 20, 15, 5, 18, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 2, 2, 2, 7, 7, 7, 4, 4, 0, 1, 4, 5, 4, 14, 9, 9, 6, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 10, 0, 0, 0, 11, 12, 0, 0, 0, 0, 13, 0, 0, 0, 0, 0, 18, 18, 18, 18, 18, 21, 21, 0, 8, 8, 0, 0, 0, 0, 3};
        //   group 0 = 0x210f88: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x210f98: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x210fa8: 0x242 0x243 0x244
        //   group 3 = 0x210fb8: 0x256 0x27e
        //   group 4 = 0x210fc8: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x25a
        //   group 5 = 0x210fd8: 0x225 0x24d
        //   group 6 = 0x210fe8: 0x252
        //   group 7 = 0x210ff8: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 8 = 0x211008: 0x278 0x279
        //   group 9 = 0x211018: 0x250 0x251
        //   group 10 = 0x211028: 0x260
        //   group 11 = 0x211038: 0x264
        //   group 12 = 0x211048: 0x265
        //   group 13 = 0x211078: 0x26a
        //   group 14 = 0x211088: 0x20c 0x24f
        //   group 15 = 0x211098: 0x205 0x206 0x207 0x208 0x224
        //   group 16 = 0x2110a8: 0x241
        //   group 17 = 0x2110b8: 0x209 0x21f
        //   group 18 = 0x2110c8: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 19 = 0x2110dc: 0x220 0x221 0x222
        //   group 20 = 0x2110ec: 0x223
        //   group 21 = 0x2110fc: 0x275 0x276
        // the two records' offsets of each group (the second of group 18 is the first too)
        constexpr uint32_t kRec210EE8[22][2] = {
            {0x98, 0x9C},     {0x648, 0x9C},   {0x35CC, 0x35D0}, {0x25AC, 0x25B0}, {0x10A8, 0x10AC}, {0x3C88, 0x3C8C}, {0x24EC, 0x24F0}, {0x828, 0x82C},
            {0x1FB0, 0x1FB4}, {0x18F0, 0x18F4}, {0x3038, 0x303C}, {0x326C, 0x3270}, {0x3724, 0x3728}, {0x3D34, 0x3D38}, {0x1EAC, 0x1EB0}, {0x1560, 0x1564},
            {0x3A00, 0x3A04}, {0x3418, 0x341C}, {0xFBC, 0xFBC},   {0x1BC0, 0x1BC4}, {0x2D38, 0x2D3C}, {0x2274, 0x2278},
        };
        template <class Env>
        struct F210EE8 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            // the enemy's position kept (+0x6D0), the way back to the wait (phase 0x75) with its yaw kept (+0x6E0)
            void leaveToWait()
            {
                this->copyXyz(this->em().pos(), 0x6D0u + this->self);
                this->f32(0x6E0u) = this->f32(0x104u);
                this->setState(0, 0x75, 0, 0);
            }
            void start()
            {
                const uint32_t gb = this->blend(0x210F4Cu);
                this->em().emFlags() = this->em().emFlags() | 0x8000;
                const uint32_t g = group(kT210EE8_210F60, 0x202, this->em().emNo());
                uint32_t a = this->record(kRec210EE8[g][0]), b = this->record(kRec210EE8[g][1]);
                if (g == 12u)
                {
                    if (const uint32_t child = this->u32(0x744u); child != 0u)
                        this->call(0x27EA50u, 0x211070u, {word(child), word(0u)}); // ForwardAnimParamPairByIndex_27EA50
                }
                if (this->u32(0x6ECu) != 0u)
                {
                    this->u8(0x2F7u) = uint8_t{0};
                    a = this->record(0x44Cu);
                    b = this->record(0x450u);
                }
                this->startMotion(0x211154u, a, b, 0u, 0.0f, gb);
                this->copyXyz(this->em().pos(), this->self + 0x5C0u);
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                this->em().emFlags() = this->em().emFlags() | 0x400;
                this->call(0x1351D8u, 0x210F28u, {word(0x462FC0u), this->s(), word(0u)}); // cCollisionSolidManage_SetActive
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    if (flt(0.0f, this->f32(0x24Cu)))
                    {
                        this->moveMotion(0x2111B4u);
                        this->nullSpeeds(0x2111C0u, 0x2111CCu);
                        this->pullHome();
                    }
                    if ((this->em().emFlags() & 0x20000000) != 0)
                        leaveToWait();
                    if (flt(0.0f, this->f32(0x16C0u)))
                        leaveToWait();
                }
            }
        };
//REG add<F210EE8>("func_00210EE8", 0x210EE8u, 0x408u);

        // ================================================================================================================
        // func_002112F0: the guard / stand turn toward Gene: a motion by enemy, then turns (step 2: one of two motion sets by the turn side),
        // staggered checks (think) for the end
        // ================================================================================================================
        // kT2112F0_211370: jump table 0x434670, emNo 0x202..0x27e; out of range: group 0 (target 0x211394)
        //   group 0 = 0x211394: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x2113a4: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x2113b4: 0x242 0x243 0x244
        //   group 3 = 0x2113c4: 0x256 0x27e
        //   group 4 = 0x2113d4: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x25a
        //   group 5 = 0x2113e4: 0x225 0x24d
        //   group 6 = 0x2113f4: 0x252
        //   group 7 = 0x211404: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 8 = 0x211414: 0x278 0x279
        //   group 9 = 0x211424: 0x250 0x251
        //   group 10 = 0x211434: 0x260
        //   group 11 = 0x211444: 0x264
        //   group 12 = 0x211454: 0x265
        //   group 13 = 0x211484: 0x26a
        //   group 14 = 0x211494: 0x20c 0x24f
        //   group 15 = 0x2114a4: 0x205 0x206 0x207 0x208 0x224
        //   group 16 = 0x2114b4: 0x241
        //   group 17 = 0x2114c4: 0x209 0x21f
        //   group 18 = 0x2114d4: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 19 = 0x2114e4: 0x220 0x221 0x222
        //   group 20 = 0x2114f4: 0x223
        //   group 21 = 0x211504: 0x275 0x276
        constexpr uint8_t kT2112F0_211370[0x7d] = {1, 1, 0, 15, 15, 15, 15, 17, 7, 7, 14, 7, 7, 18, 18, 18, 0, 1, 4, 4, 1, 1, 7, 0, 4, 4, 4, 4, 4, 17, 19, 19, 19, 20, 15, 5, 18, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 2, 2, 2, 7, 7, 7, 4, 4, 0, 1, 4, 5, 4, 14, 9, 9, 6, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 10, 0, 0, 0, 11, 12, 0, 0, 0, 0, 13, 0, 0, 0, 0, 0, 18, 18, 18, 18, 18, 21, 21, 0, 8, 8, 0, 0, 0, 0, 3};
        
        // kT2112F0_211684: jump table 0x434870, emNo 0x202..0x27e; out of range: group 0 (target 0x2116a8)
        //   group 0 = 0x2116a8: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x2116b8: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x2116c8: 0x242 0x243 0x244
        //   group 3 = 0x2116d8: 0x256 0x27e
        //   group 4 = 0x2116e8: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 5 = 0x2116f8: 0x225 0x24d
        //   group 6 = 0x211708: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 7 = 0x211718: 0x278 0x279
        //   group 8 = 0x211728: 0x250 0x251
        //   group 9 = 0x211738: 0x260
        //   group 10 = 0x211748: 0x264
        //   group 11 = 0x211758: 0x26a
        //   group 12 = 0x211768: 0x20c 0x24f
        //   group 13 = 0x211778: 0x205 0x206 0x207 0x208 0x224
        //   group 14 = 0x211788: 0x241
        //   group 15 = 0x211798: 0x209 0x21f
        //   group 16 = 0x2117a8: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 17 = 0x2117b8: 0x220 0x221 0x222
        //   group 18 = 0x2117c8: 0x223
        //   group 19 = 0x2118b0: 0x265
        //   group 20 = 0x211960: 0x275 0x276
        constexpr uint8_t kT2112F0_211684[0x7d] = {1, 1, 0, 13, 13, 13, 13, 15, 6, 6, 12, 6, 6, 16, 16, 16, 0, 1, 4, 4, 1, 1, 6, 0, 4, 4, 4, 4, 4, 15, 17, 17, 17, 18, 13, 5, 16, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 14, 2, 2, 2, 6, 6, 6, 4, 4, 0, 1, 4, 5, 4, 12, 8, 8, 4, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 9, 0, 0, 0, 10, 19, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0, 16, 16, 16, 16, 16, 20, 20, 0, 7, 7, 0, 0, 0, 0, 3};
        
        // kT2112F0_2117DC: jump table 0x434a70, emNo 0x202..0x27e; out of range: group 0 (target 0x211800)
        //   group 0 = 0x211800: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x211810: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x211820: 0x242 0x243 0x244
        //   group 3 = 0x211830: 0x256 0x27e
        //   group 4 = 0x211840: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 5 = 0x211850: 0x225 0x24d
        //   group 6 = 0x211860: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 7 = 0x211870: 0x278 0x279
        //   group 8 = 0x211880: 0x250 0x251
        //   group 9 = 0x211890: 0x260
        //   group 10 = 0x2118a0: 0x264
        //   group 11 = 0x2118b0: 0x265
        //   group 12 = 0x2118e0: 0x26a
        //   group 13 = 0x2118f0: 0x20c 0x24f
        //   group 14 = 0x211900: 0x205 0x206 0x207 0x208 0x224
        //   group 15 = 0x211910: 0x241
        //   group 16 = 0x211920: 0x209 0x21f
        //   group 17 = 0x211930: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 18 = 0x211940: 0x220 0x221 0x222
        //   group 19 = 0x211950: 0x223
        //   group 20 = 0x211960: 0x275 0x276
        constexpr uint8_t kT2112F0_2117DC[0x7d] = {1, 1, 0, 14, 14, 14, 14, 16, 6, 6, 13, 6, 6, 17, 17, 17, 0, 1, 4, 4, 1, 1, 6, 0, 4, 4, 4, 4, 4, 16, 18, 18, 18, 19, 14, 5, 17, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, 2, 2, 2, 6, 6, 6, 4, 4, 0, 1, 4, 5, 4, 13, 8, 8, 4, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 9, 0, 0, 0, 10, 11, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 17, 17, 17, 17, 17, 20, 20, 0, 7, 7, 0, 0, 0, 0, 3};
        
        // records of table 211370: group -> {first, second, forwardArg or -1}
        constexpr uint32_t kRecs2112F0_211370[22][3] = {
            {0x98u, 0x9Cu, 0xFFFFFFFFu},
            {0x648u, 0x64Cu, 0xFFFFFFFFu},
            {0x35CCu, 0x35D0u, 0xFFFFFFFFu},
            {0x25ACu, 0x25B0u, 0xFFFFFFFFu},
            {0x10A8u, 0x10ACu, 0xFFFFFFFFu},
            {0x3C88u, 0x3C8Cu, 0xFFFFFFFFu},
            {0x24ECu, 0x24F0u, 0xFFFFFFFFu},
            {0x828u, 0x82Cu, 0xFFFFFFFFu},
            {0x1FB0u, 0x1FB4u, 0xFFFFFFFFu},
            {0x18F0u, 0x18F4u, 0xFFFFFFFFu},
            {0x3038u, 0x303Cu, 0xFFFFFFFFu},
            {0x326Cu, 0x3270u, 0xFFFFFFFFu},
            {0x3724u, 0x3728u, 0x0u},
            {0x3D34u, 0x3D38u, 0xFFFFFFFFu},
            {0x1EACu, 0x1EB0u, 0xFFFFFFFFu},
            {0x1560u, 0x1564u, 0xFFFFFFFFu},
            {0x3A00u, 0x3A04u, 0xFFFFFFFFu},
            {0x3418u, 0x341Cu, 0xFFFFFFFFu},
            {0xCF8u, 0xCFCu, 0xFFFFFFFFu},
            {0x1BC0u, 0x1BC4u, 0xFFFFFFFFu},
            {0x2D38u, 0x2D3Cu, 0xFFFFFFFFu},
            {0x2274u, 0x2278u, 0xFFFFFFFFu},
        };
        // records of table 211684: group -> {first, second, forwardArg or -1}
        constexpr uint32_t kRecs2112F0_211684[21][3] = {
            {0xB0u, 0xB4u, 0xFFFFFFFFu},
            {0x650u, 0x654u, 0xFFFFFFFFu},
            {0x35D4u, 0x35D8u, 0xFFFFFFFFu},
            {0x25DCu, 0x25E0u, 0xFFFFFFFFu},
            {0x10B0u, 0x10B4u, 0xFFFFFFFFu},
            {0x3C90u, 0x3C94u, 0xFFFFFFFFu},
            {0x830u, 0x834u, 0xFFFFFFFFu},
            {0x1FB8u, 0x1FBCu, 0xFFFFFFFFu},
            {0x18F8u, 0x18FCu, 0xFFFFFFFFu},
            {0x3040u, 0x3044u, 0xFFFFFFFFu},
            {0x3274u, 0x3278u, 0xFFFFFFFFu},
            {0x3D34u, 0x3D38u, 0xFFFFFFFFu},
            {0x1EB4u, 0x1EB8u, 0xFFFFFFFFu},
            {0x1568u, 0x156Cu, 0xFFFFFFFFu},
            {0x3A08u, 0x3A0Cu, 0xFFFFFFFFu},
            {0x3420u, 0x3424u, 0xFFFFFFFFu},
            {0xD18u, 0xD1Cu, 0xFFFFFFFFu},
            {0x1BC8u, 0x1BCCu, 0xFFFFFFFFu},
            {0x2D48u, 0x2D4Cu, 0xFFFFFFFFu},
            {0x3734u, 0x3738u, 0x4u},
            {0x227Cu, 0x2280u, 0xFFFFFFFFu},
        };
        // records of table 2117DC: group -> {first, second, forwardArg or -1}
        constexpr uint32_t kRecs2112F0_2117DC[21][3] = {
            {0xB0u, 0xB4u, 0xFFFFFFFFu},
            {0x650u, 0x654u, 0xFFFFFFFFu},
            {0x35D4u, 0x35D8u, 0xFFFFFFFFu},
            {0x25DCu, 0x25E0u, 0xFFFFFFFFu},
            {0x10B0u, 0x10B4u, 0xFFFFFFFFu},
            {0x3C90u, 0x3C94u, 0xFFFFFFFFu},
            {0x830u, 0x834u, 0xFFFFFFFFu},
            {0x1FB8u, 0x1FBCu, 0xFFFFFFFFu},
            {0x18F8u, 0x18FCu, 0xFFFFFFFFu},
            {0x3040u, 0x3044u, 0xFFFFFFFFu},
            {0x3274u, 0x3278u, 0xFFFFFFFFu},
            {0x3734u, 0x3738u, 0x4u},
            {0x3D34u, 0x3D38u, 0xFFFFFFFFu},
            {0x1EB4u, 0x1EB8u, 0xFFFFFFFFu},
            {0x1568u, 0x156Cu, 0xFFFFFFFFu},
            {0x3A08u, 0x3A0Cu, 0xFFFFFFFFu},
            {0x3420u, 0x3424u, 0xFFFFFFFFu},
            {0xD20u, 0xD24u, 0xFFFFFFFFu},
            {0x1BC8u, 0x1BCCu, 0xFFFFFFFFu},
            {0x2D48u, 0x2D4Cu, 0xFFFFFFFFu},
            {0x227Cu, 0x2280u, 0xFFFFFFFFu},
        };
        template <class Env>
        struct F2112F0 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            // Turn_dest toward Gene from the enemy's yaw (+0x104), max pi: the turn
            float turnToGene(uint32_t raPlayer, uint32_t raTurn)
            {
                const uint32_t from = this->em().pos();
                const uint32_t pos = this->playerPos(raPlayer);
                this->call(0x2DA038u, raTurn, {word(from), word(pos)}, {this->f32(0x104u), 3.14159274f}); // Turn_dest
                return this->f0();
            }
            static float magnitude(float d) { return flt(d, 0.0f) ? -d : d; }
            void run()
            {
                this->em().emFlags() = this->em().emFlags() | 0x400;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t gb = this->blend(0x211364u);
                    const uint32_t *r = kRecs2112F0_211370[group(kT2112F0_211370, 0x202, this->em().emNo())];
                    uint32_t a = this->record(r[0]), b = this->record(r[1]);
                    if (r[2] != 0xFFFFFFFFu)
                    {
                        if (const uint32_t m = this->u32(0x744u); m != 0u)
                            this->call(0x27EA50u, 0x21147Cu, {word(m), word(r[2])});
                    }
                    if (this->u32(0x6ECu) != 0u)
                    {
                        a = this->record(0x44Cu);
                        b = this->record(0x450u);
                    }
                    this->startMotion(0x211558u, a, b, 10u, 0.0f, gb);
                    this->em().timerA() = 10;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s2_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->moveMotion(0x211584u);
                    }
                    else
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x8000;
                        if (flt(0.0f, this->f32(0x24Cu)))
                        {
                            this->moveMotion(0x2115B8u);
                            this->nullSpeeds(0x2115C4u, 0x2115D0u);
                        }
                    }
                    const float d = turnToGene(0x2115D8u, 0x2115F4u);
                    if (flt(0.34906584f, magnitude(d)))
                        this->em().step() = uint8_t{2};
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        const uint32_t gb = this->blend(0x211640u);
                        const float d = turnToGene(0x21164Cu, 0x211668u);
                        const uint32_t *r = flt(d, 0.0f) ? kRecs2112F0_211684[group(kT2112F0_211684, 0x202, this->em().emNo())]
                                                         : kRecs2112F0_2117DC[group(kT2112F0_2117DC, 0x202, this->em().emNo())];
                        uint32_t a = this->record(r[0]), b = this->record(r[1]);
                        if (r[2] != 0xFFFFFFFFu)
                        {
                            if (const uint32_t m = this->u32(0x744u); m != 0u)
                                this->call(0x27EA50u, 0x2118D8u, {word(m), word(r[2])});
                        }
                        if (this->u32(0x6ECu) != 0u)
                        {
                            a = this->record(0x454u);
                            b = this->record(0x458u);
                        }
                        this->startMotion(0x2119B4u, a, b, 10u, 0.0f, gb);
                        this->nextStepInto(); // [fr]
                    }
                    this->turnTo(0x2119E8u, this->playerPos(0x2119C8u), bitsToFloat(0x3DC90FDBu));
                    if (flt(900.0f, this->em().playerDist()))
                    {
                        if (this->thinkNow(0x17D0u)) // [fr] think_v0_v1
                            this->moveMotion(0x211A28u);
                    }
                    else
                        this->moveMotion(0x211A38u);
                    const float d = turnToGene(0x211A40u, 0x211A5Cu);
                    if (flt(magnitude(d), bitsToFloat(0x3DB2B8C2u)))
                        this->em().step() = uint8_t{0};
                }
                if (flt(this->em().playerDist(), 64.0f) || this->i32(0x16ECu) != 0)
                {
                    if (this->thinkNow(0x17D0u)) // [fr] think_v0_v1
                    {
                        this->em().emFlags2() = this->em().emFlags2() & 0xF7FFFFFFu;
                        this->call(0x2A74E0u, 0x211B04u, {this->s(), word(this->playerPos(0x211AF4u)), word(1u)});
                        if (this->call(0x2A7CA0u, 0x211B10u, {this->s(), word(this->self + 0x16A0u)}) != 0u)
                            this->em().emFlags2() = this->em().emFlags2() | 0x8000000u;
                        if (flt(this->f32(0x510u), 8.0f) || this->i32(0x16ECu) != 0)
                        {
                            this->em().emFlags() = (this->em().emFlags() | 2) & static_cast<int32_t>(0xFFFF7FFFu);
                            if ((this->irand(0x211B6Cu) & 1u) != 0u && fle(this->f32(0x16C0u), 0.0f) && this->i32(0x16ECu) <= 0)
                                this->setState(0, 0x6B, 0, 0);
                            else
                                this->recover(0x211BBCu);
                            return;
                        }
                    }
                }
                if (flt(0.0f, this->f32(0x16C0u)))
                    this->recover(0x211BE4u);
            }
        };
//REG add<F2112F0>("func_002112F0", 0x2112F0u, 0x918u);

        // ================================================================================================================
        // func_00212C08: the camera-grab victim sequence (motions 1D08.., the parts camera on, effect 0x7B); a local effect parameter
        // block is built first, and passed to the effect on step 5's end
        // ================================================================================================================
        template <class Env>
        struct F212C08 : Act<Env, 0xE0u>
        {
            using B = Act<Env, 0xE0u>;
            using B::B;
            // the effect parameter block (cEffectParam) at the frame's start
            void effectParam()
            {
                this->setLocalVec(0x00u, 1.0f, 1.0f, 1.0f, 1.0f);
                this->setLocalVec(0x10u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x20u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->setLocalVec(0x30u, 1.0f, 1.0f, 1.0f, 1.0f);
                this->template local<uint32_t>(0x44u) = 0u;
                this->template local<uint32_t>(0x48u) = 0u;
                this->template local<uint8_t>(0x4Cu) = uint8_t{0xFF};
                this->template local<uint8_t>(0x4Fu) = uint8_t{0xFF};
                this->template local<uint8_t>(0x4Du) = uint8_t{0};
                this->template local<uint8_t>(0x4Eu) = uint8_t{0};
                this->template local<uint32_t>(0x50u) = 0u;
                this->setLocalVec(0x60u, 0.0f, 0.0f, 0.0f, 1.0f);
                this->template local<uint16_t>(0x70u) = uint16_t{0};
                this->template local<uint16_t>(0x72u) = uint16_t{0};
                this->template local<uint8_t>(0x74u) = uint8_t{0};
                this->template local<uint32_t>(0x78u) = 0u;
                this->template local<float>(0x40u) = this->f32(0x114u); // size
            }
            void effect(uint32_t ra, uint32_t id, uint32_t param, uint32_t n)
            {
                this->call(0x306528u, ra, {word(0x7Bu), word(id), this->s(), word(param), word(n), word(0xFFFFFFFFu)}); // SetEffect
            }
            void motion(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n)
            {
                this->playFrom(raBlend, raMotion, offset, n);
            }
            void run()
            {
                const uint32_t player = this->call(kGetPlayer, 0x212C28u, {});
                effectParam();
                const uint32_t step = this->em().step();
                const uint32_t kNull1 = 0x212F58u, kNull2 = 0x212F64u; // the nullSpeeds the cases 1, 3 and 5 share
                if (step == 0u)
                {
                    const uint32_t gb = this->blend(0x212CD4u);
                    const int32_t no = this->em().emNo();
                    if (no == 0x209)
                        this->play(0x212D7Cu, 0x34F4u, 3u, gb);
                    else if (no == 0x223)
                        this->play(0x212D50u, 0x2E4Cu, 3u, gb);
                    else
                        this->play(0x212D50u, 0x1D08u, 3u, gb);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x212D90u))
                        this->recover(0x212DA0u);
                    this->nullSpeeds(kNull1, kNull2);
                    return;
                }
                if (step == 2u)
                {
                    motion(0x212DB0u, 0x212DDCu, 0x1D78u, 0u);
                    this->u8(0x616u) = uint8_t{1};
                    this->nextStepInto(); // [fr]
                }
                if (step <= 3u)
                {
                    this->call(0x138E38u, 0x212E04u, {word(0x463050u), word(0u)}); // cCamManager_setPartsCamera
                    uint32_t a2 = 0, a3 = 0;
                    const uint32_t b = this->u8(0x2B4u);
                    this->template local<uint32_t>(0x80u) = b;
                    if (0x1Bu < b)
                        a2 = static_cast<uint32_t>(this->template mem<uint32_t>(this->u32(0x278u) + 0x6Cu));
                    const uint32_t b2 = this->u8(0x2B4u);
                    this->template local<uint32_t>(0x80u) = b2;
                    if (0x1Cu < b2)
                        a3 = static_cast<uint32_t>(this->template mem<uint32_t>(this->u32(0x278u) + 0x70u));
                    this->call(0x139B68u, 0x212E58u, {word(0x463050u + 0x920u), this->s(), word(a2), word(a3)}); // cPartsCamera_SetParts
                    this->em().hitFlash() = 3.0f;
                    if (this->moveMotion(0x212E6Cu))
                    {
                        this->call(0x124F60u, 0x212E80u, {word(player), word(0u), word(1u)}); // pl00_clearMotionCam
                        this->recover(0x212F40u);
                        this->u8(0x616u) = uint8_t{0};
                    }
                    this->nullSpeeds(kNull1, kNull2);
                    return;
                }
                if (step == 4u)
                {
                    motion(0x212E90u, 0x212EBCu, 0x2EE4u, 0u);
                    effect(0x212EDCu, 0xB9u, 0u, 0xFFFFFFFFu);
                    this->u8(0x616u) = uint8_t{1};
                    if (const uint32_t p = this->u32(0x6F4u); p != 0u)
                        this->call(0x1D07B0u, 0x212EF4u, {word(p)}); // Obj1D00_ClearState_9
                    this->nextStepInto(); // [fr]
                }
                if (step <= 5u)
                {
                    this->em().hitFlash() = 3.0f;
                    if (this->moveMotion(0x212F14u))
                    {
                        effect(0x212F38u, 0xB7u, this->localAddress(0u), 1u);
                        this->recover(0x212F40u);
                        this->u8(0x616u) = uint8_t{0};
                    }
                    this->nullSpeeds(kNull1, kNull2);
                    return;
                }
                if (step == 6u)
                {
                    motion(0x212F74u, 0x212FA0u, 0x3418u, 3u);
                    this->u8(0x616u) = uint8_t{1};
                    this->f32(0x600u) = 30.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 7u)
                {
                    this->em().hitFlash() = 3.0f;
                    this->moveMotion(0x212FDCu);
                    this->nullSpeeds(0x212FE8u, 0x212FF4u);
                    this->f32(0x600u) = fsub(this->f32(0x600u), this->em().speedRate());
                    if (fle(this->f32(0x600u), 0.0f))
                        this->nextStep();
                    return;
                }
                if (step == 8u)
                {
                    motion(0x21302Cu, 0x213058u, 0x3420u, 3u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 9u)
                {
                    this->em().hitFlash() = 3.0f;
                    if (this->moveMotion(0x213078u))
                    {
                        this->recover(0x213088u);
                        this->u8(0x616u) = uint8_t{0};
                    }
                    this->nullSpeeds(0x2130A0u, 0x2130ACu);
                }
            }
        };
//REG add<F212C08>("func_00212C08", 0x212C08u, 0x4C0u);

        // ================================================================================================================
        // func_002130C8: the approach / guard-break wait: a motion (by enemy) while turning to a point; leaves to the next action when Gene
        // is close (a limit by enemy and the hit count), is gone or caught
        // ================================================================================================================
        constexpr uint8_t kT2130C8_213174[0x7d] = {1, 1, 0, 9, 9, 9, 9, 11, 6, 6, 8, 6, 6, 17, 17, 17, 0, 1, 4, 4, 1, 1, 6, 0, 4, 4, 4, 4, 4, 11, 18, 18, 18, 19, 9, 5, 17, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 2, 2, 2, 6, 6, 6, 4, 4, 0, 1, 4, 5, 4, 8, 12, 12, 4, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 13, 0, 0, 0, 14, 15, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 17, 17, 17, 17, 17, 20, 20, 0, 7, 7, 0, 0, 0, 0, 3};
        constexpr uint8_t kT2130C8_2134D0[0x5] = {0, 1, 2, 2, 2};
        // records of table 213174: group -> {first, second, forwardArg or -1}
        constexpr uint32_t kRecs2130C8_213174[21][3] = {
            {0xB0u, 0xB4u, 0xFFFFFFFFu},
            {0x650u, 0x654u, 0xFFFFFFFFu},
            {0x35D4u, 0x35D8u, 0xFFFFFFFFu},
            {0x25DCu, 0x25E0u, 0xFFFFFFFFu},
            {0x10B0u, 0x10B4u, 0xFFFFFFFFu},
            {0x3C90u, 0x3C94u, 0xFFFFFFFFu},
            {0x830u, 0x834u, 0xFFFFFFFFu},
            {0x1FB8u, 0x1FBCu, 0xFFFFFFFFu},
            {0x1EB4u, 0x1EB8u, 0xFFFFFFFFu},
            {0x1568u, 0x156Cu, 0xFFFFFFFFu},
            {0x3A08u, 0x3A0Cu, 0xFFFFFFFFu},
            {0x3420u, 0x3424u, 0xFFFFFFFFu},
            {0x18F8u, 0x18FCu, 0xFFFFFFFFu},
            {0x3040u, 0x3044u, 0xFFFFFFFFu},
            {0x3274u, 0x3278u, 0xFFFFFFFFu},
            {0x3734u, 0x3734u, 5u},
            {0x3D34u, 0x3D38u, 0xFFFFFFFFu},
            {0xD00u, 0xD04u, 0xFFFFFFFFu},
            {0x1BC8u, 0x1BCCu, 0xFFFFFFFFu},
            {0x2D48u, 0x2D4Cu, 0xFFFFFFFFu},
            {0x227Cu, 0x2280u, 0xFFFFFFFFu},
        };
        template <class Env>
        struct F2130C8 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            // 5F4 = irand() % 60 + 0x78
            void rollWait(uint32_t ra) { this->i32(0x5F4u) = static_cast<int32_t>(this->irand(ra) % 60u + 0x78u); }
            void callSound(uint32_t raBase, uint32_t raSound) { this->baseSound(raBase, raSound, 0xA); }
            void start()
            {
                const uint32_t gb = this->blend(0x213168u);
                const uint32_t g = group(kT2130C8_213174, 0x202, this->em().emNo());
                const uint32_t *r = kRecs2130C8_213174[g];
                uint32_t a, b;
                if (g == 15u) // 0x265: the second record and the child's animation by a far roll
                {
                    a = this->record(0x3734u);
                    if (flt(64.0f, this->em().playerDist()) && (this->irand(0x2132B4u) & 1u) != 0u)
                    {
                        b = this->record(0x373Cu);
                        if (const uint32_t m = this->u32(0x744u); m != 0u)
                            this->call(0x27EA50u, 0x2132D8u, {word(m), word(5u)});
                    }
                    else
                    {
                        b = this->record(0x3738u);
                        if (const uint32_t m = this->u32(0x744u); m != 0u)
                            this->call(0x27EA50u, 0x2132F8u, {word(m), word(4u)});
                    }
                }
                else
                {
                    if (g == 18u)
                        callSound(0x213330u, 0x21335Cu);
                    a = this->record(r[0]);
                    b = this->record(r[1]);
                }
                if (this->u32(0x6ECu) != 0u)
                {
                    a = this->record(0x454u);
                    b = this->record(0x458u);
                }
                this->startMotion(0x2133D8u, a, b, 10u, 0.0f, gb);
                rollWait(0x2133E0u);
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                bool flag = true;
                const int32_t no = this->em().emNo();
                if (!((no >= 0x20F && no <= 0x211) || no == 0x226 || (no >= 0x270 && no <= 0x274)))
                    this->em().emFlags() = this->em().emFlags() | 0x400;
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    this->turnTo(0x213430u, this->self + 0x16A0u, bitsToFloat(0x3DC90FDBu));
                    this->moveMotion(0x213438u);
                    this->nullSpeeds(0x213444u, 0x213450u);
                    if (this->seq(0x20u))
                        flag = false;
                    if (flag)
                    {
                        float lim = 16.0f;
                        const int32_t kind = this->em().emNo(); // reloaded after the calls
                        if (kind == 0x264)
                            lim = flt(this->f32(0x75Cu), 0.34906584f) ? 9.0f : 1.0f;
                        else if (kind == 0x265)
                            lim = 1.0f;
                        static constexpr uint32_t kBelow[3] = {1u, 2u, 3u}; // the hit count (+0x16D8) under which the limit is 2.25, by game level
                        const uint32_t gameLevel = this->level(0x2134CCu);
                        if (this->u32(0x16D8u) < kBelow[group(kT2130C8_2134D0, 1, static_cast<int32_t>(gameLevel))])
                            lim = 2.25f;
                        if (this->u32(0x16D8u) >= 3u)
                            lim = 49.0f;
                        if (this->u32(0x16D8u) >= 6u)
                            lim = 121.0f;
                        if (this->em().emNo() == 0x264)
                            lim = 64.0f;
                        if (flt(this->em().playerDist(), lim))
                        {
                            this->recover(0x213654u);
                            return;
                        }
                    }
                    const int32_t w = this->em().emNo();
                    if (w < 0x223 && w >= 0x220)
                    {
                        const uint32_t left = this->exactLoad(0x5F4u); // [fr] em_cd_s1_5f4
                        if (left != 0u)
                            this->i32(0x5F4u) = static_cast<int32_t>(left - 1u);
                        else
                        {
                            rollWait(0x2135C4u);
                            callSound(0x2135ECu, 0x213618u);
                        }
                    }
                }
                const uint32_t player = this->call(kGetPlayer, 0x213620u, {});
                if (this->template mem<int16_t>(player + 0x54Au) <= 0 || this->template mem<uint8_t>(0x5864F0u + 0x5B5u) != 0u ||
                    this->call(0x293100u, 0x213644u, {word(0x5864F0u)}) != 0u) // cEmManage_CkPlCatched
                    this->recover(0x213654u);
                else if (!flag || this->call(0x262AA8u, 0x21366Cu, {this->s()}) == 0u)
                {
                    if (this->i32(0x16ECu) > 0)
                    {
                        if (flt(64.0f, this->em().playerDist()) && static_cast<uint32_t>(this->em().emNo()) - 0x250u < 2u)
                            this->setState(0, 0xB, 0, 0);
                        else
                            this->setState(0, 6, 0, 0);
                    }
                    else if (this->call(0x24BB68u, 0x2136D4u, {this->s()}) == 0u)
                        this->call(0x24BDA0u, 0x2136E4u, {this->s()});
                }
            }
        };
//REG add<F2130C8>("func_002130C8", 0x2130C8u, 0x648u);

        // ================================================================================================================
        // func_00213710: the approach wait with a roll (+0x5F0 the phase 0x66 timer, +0x5F4 the sound timer): a motion (by enemy, with a
        // sound for some), turning toward a point; the end when Gene is close
        // ================================================================================================================
        constexpr uint8_t kT213710_213770[0x7d] = {1, 1, 0, 9, 9, 9, 9, 11, 6, 6, 8, 6, 6, 17, 18, 19, 0, 1, 4, 4, 1, 1, 6, 0, 4, 4, 4, 4, 4, 11, 21, 21, 21, 22, 9, 5, 18, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 2, 2, 2, 6, 6, 6, 4, 4, 0, 1, 4, 5, 4, 8, 12, 12, 4, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 13, 0, 0, 0, 14, 15, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 20, 20, 20, 20, 20, 23, 23, 0, 7, 7, 0, 0, 0, 0, 3};
        constexpr uint8_t kT213710_213B6C[0x5] = {0, 1, 2, 2, 2};
        // records of table 213770: group -> {first, second, forwardArg or -1}
        constexpr uint32_t kRecs213710_213770[24][3] = {
            {0xC0u, 0xC4u, 0xFFFFFFFFu},
            {0x660u, 0x664u, 0xFFFFFFFFu},
            {0x35E4u, 0x35E8u, 0xFFFFFFFFu},
            {0x25F4u, 0x25F8u, 0xFFFFFFFFu},
            {0x10C0u, 0x10C4u, 0xFFFFFFFFu},
            {0x3CA0u, 0x3CA4u, 0xFFFFFFFFu},
            {0x840u, 0x844u, 0xFFFFFFFFu},
            {0x1FC8u, 0x1FCCu, 0xFFFFFFFFu},
            {0x1EC4u, 0x1EC8u, 0xFFFFFFFFu},
            {0x1578u, 0x157Cu, 0xFFFFFFFFu},
            {0x3A18u, 0x3A1Cu, 0xFFFFFFFFu},
            {0x3430u, 0x3434u, 0xFFFFFFFFu},
            {0x1908u, 0x190Cu, 0xFFFFFFFFu},
            {0x3050u, 0x3054u, 0xFFFFFFFFu},
            {0x3274u, 0x3278u, 0xFFFFFFFFu},
            {0x3734u, 0x3734u, 5u},
            {0x3D34u, 0x3D38u, 0xFFFFFFFFu},
            {0xD10u, 0xD14u, 0xFFFFFFFFu},
            {0xD38u, 0xD3Cu, 0xFFFFFFFFu},
            {0x2454u, 0x2458u, 0xFFFFFFFFu},
            {0x2154u, 0x2158u, 0xFFFFFFFFu},
            {0x1BD0u, 0x1BD4u, 0xFFFFFFFFu},
            {0x2D54u, 0x2D58u, 0xFFFFFFFFu},
            {0x228Cu, 0x2290u, 0xFFFFFFFFu},
        };
        template <class Env>
        struct F213710 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void rollSound(uint32_t raRoll, uint32_t raBase, uint32_t raSound, int32_t add)
            {
                this->i32(0x5F4u) = static_cast<int32_t>(this->irand(raRoll) % 60u + 0x78u);
                this->baseSound(raBase, raSound, add);
            }
            void start()
            {
                const uint32_t gb = this->blend(0x213764u);
                const uint32_t g = group(kT213710_213770, 0x202, this->em().emNo());
                const uint32_t *r = kRecs213710_213770[g];
                if (g == 17u)
                    this->baseSound(0x213938u, 0x213964u, 6);
                else if (g == 18u)
                    this->baseSound(0x213984u, 0x2139B0u, 6);
                else if (g == 21u)
                    this->baseSound(0x2139F0u, 0x213A1Cu, 0xA);
                uint32_t a, b;
                if (g == 3u) // 0x256, 0x27E: the second pair while the flag is clear
                {
                    const bool alt = (this->em().emFlags2() & 0x4000000u) == 0u;
                    a = this->record(alt ? 0x25ECu : 0x25F4u);
                    b = this->record(alt ? 0x25F0u : 0x25F8u);
                }
                else if (g == 15u) // 0x265: the second record and the child's animation by a far roll
                {
                    a = this->record(0x3734u);
                    if (flt(64.0f, this->em().playerDist()) && (this->irand(0x2138CCu) & 1u) != 0u)
                    {
                        b = this->record(0x373Cu);
                        if (const uint32_t m = this->u32(0x744u); m != 0u)
                            this->call(0x27EA50u, 0x2138F0u, {word(m), word(5u)});
                    }
                    else
                    {
                        b = this->record(0x3738u);
                        if (const uint32_t m = this->u32(0x744u); m != 0u)
                            this->call(0x27EA50u, 0x213910u, {word(m), word(4u)});
                    }
                }
                else
                {
                    a = this->record(r[0]);
                    b = this->record(r[1]);
                }
                if (const uint32_t q = this->u32(0x6ECu); q != 0u)
                {
                    a = this->record(0x4B8u);
                    b = this->record(0x4BCu);
                    if (static_cast<uint32_t>(this->template mem<uint16_t>(q + 0x2FEu)) == 0x3B7u)
                    {
                        a = this->record(0x4F4u);
                        b = this->record(0x4F8u);
                        this->call(0x2CBA48u, 0x213AB8u, {word(0x5FEE00u), word(2u), word(0x64u), this->s(), word(0u), word(0u), word(0u), word(0u)});
                    }
                }
                this->startMotion(0x213AD8u, a, b, 10u, 0.0f, gb);
                this->em().timerA() = 0x5A;
                this->i32(0x5F4u) = static_cast<int32_t>(this->irand(0x213AE4u) % 60u + 0x78u);
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                this->em().emFlags() = this->em().emFlags() | 0x400;
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    this->turnTo(0x213B3Cu, this->self + 0x16A0u, bitsToFloat(0x3E860A92u));
                    this->moveMotion(0x213B44u);
                    this->nullSpeeds(0x213B50u, 0x213B5Cu);
                    const uint32_t gameLevel = this->level(0x213B68u);
                    float lim = 16.0f;
                    static constexpr uint32_t kBelow[3] = {1u, 2u, 3u}; // the hit count (+0x16D8) under which the limit is 2.25, by game level
                    if (this->u32(0x16D8u) < kBelow[group(kT213710_213B6C, 1, static_cast<int32_t>(gameLevel))])
                        lim = 2.25f;
                    if (this->u32(0x16D8u) >= 3u)
                        lim = 49.0f;
                    if (this->u32(0x16D8u) >= 6u)
                        lim = 121.0f;
                    const int32_t no = this->em().emNo();
                    if (no == 0x264)
                        lim = flt(this->f32(0x75Cu), 0.34906584f) ? 9.0f : 1.0f;
                    else if (no == 0x265)
                        lim = 1.0f;
                    if (flt(this->em().playerDist(), lim))
                        this->recover(0x213C7Cu);
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    const int32_t kind = this->em().emNo(); // reloaded after the call
                    if (left != 0u)
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                    else if (kind == 0x20A || kind == 0x245 || kind == 0x250 || kind == 0x278 || kind == 0x279)
                        this->setState(0, 0x66, 0, 0);
                    const bool first = kind == 0x20F || kind == 0x210 || kind == 0x211 || kind == 0x226 || (kind >= 0x270 && kind <= 0x274);
                    if (first)
                    {
                        const uint32_t cd = this->exactLoad(0x5F4u); // [fr] em_cd_s1_5f4
                        if (cd != 0u)
                            this->i32(0x5F4u) = static_cast<int32_t>(cd - 1u);
                        else
                            rollSound(0x213D50u, 0x213D78u, 0x213DA4u, 6);
                    }
                    if (first || (kind >= 0x220 && kind <= 0x222))
                    {
                        const uint32_t cd = this->exactLoad(0x5F4u); // [fr] em_cd_s1_5f4
                        if (cd != 0u)
                            this->i32(0x5F4u) = static_cast<int32_t>(cd - 1u);
                        else
                            rollSound(0x213DC0u, 0x213DE8u, 0x213E14u, 0xA);
                    }
                }
                const uint32_t player = this->call(kGetPlayer, 0x213E1Cu, {});
                if (this->template mem<int16_t>(player + 0x54Au) <= 0 || this->template mem<uint8_t>(0x5864F0u + 0x5B5u) != 0u ||
                    this->call(0x293100u, 0x213E40u, {word(0x5864F0u)}) != 0u) // cEmManage_CkPlCatched
                    this->recover(0x213E50u);
                else if (this->call(0x262AA8u, 0x213E60u, {this->s()}) == 0u && this->call(0x24BB68u, 0x213E70u, {this->s()}) == 0u)
                    this->call(0x24BDA0u, 0x213E80u, {this->s()});
            }
        };
//REG add<F213710>("func_00213710", 0x213710u, 0x798u);

        // ================================================================================================================
        // func_00213EA8: a motion (by enemy) turning toward Gene to its end; then a close-range / hit-count test calls the common check
        // ================================================================================================================
        // kT213EA8_213F44: jump table 0x435720, emNo 0x202..0x27e; out of range: group 0 (target 0x213f68)
        //   group 0 = 0x213f68: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x213f7c: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x213f90: 0x242 0x243 0x244
        //   group 3 = 0x213fa4: 0x256 0x27e
        //   group 4 = 0x213fb8: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 5 = 0x213fcc: 0x225 0x24d
        //   group 6 = 0x213fe0: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 7 = 0x213ff4: 0x278 0x279
        //   group 8 = 0x214008: 0x20c 0x24f
        //   group 9 = 0x21401c: 0x205 0x206 0x207 0x208 0x224
        //   group 10 = 0x214030: 0x241
        //   group 11 = 0x214044: 0x209 0x21f
        //   group 12 = 0x214058: 0x250 0x251
        //   group 13 = 0x21406c: 0x260
        //   group 14 = 0x214080: 0x264
        //   group 15 = 0x214094: 0x265
        //   group 16 = 0x2140a8: 0x26a
        //   group 17 = 0x2140bc: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 18 = 0x2140d0: 0x220 0x221 0x222
        //   group 19 = 0x2140e4: 0x223
        //   group 20 = 0x2140f8: 0x275 0x276
        constexpr uint8_t kT213EA8_213F44[0x7d] = {1, 1, 0, 9, 9, 9, 9, 11, 6, 6, 8, 6, 6, 17, 17, 17, 0, 1, 4, 4, 1, 1, 6, 0, 4, 4, 4, 4, 4, 11, 18, 18, 18, 19, 9, 5, 17, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 2, 2, 2, 6, 6, 6, 4, 4, 0, 1, 4, 5, 4, 8, 12, 12, 4, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 13, 0, 0, 0, 14, 15, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 17, 17, 17, 17, 17, 20, 20, 0, 7, 7, 0, 0, 0, 0, 3};
        
        // kT213EA8_21420C: jump table 0x435920, emNo 0x1..0x5; out of range: group 0 (target 0x214230)
        //   group 0 = 0x214230: 0x1
        //   group 1 = 0x21423c: 0x2
        //   group 2 = 0x214248: 0x3
        //   group 3 = 0x214254: 0x4
        //   group 4 = 0x214260: 0x5
        constexpr uint8_t kT213EA8_21420C[0x5] = {0, 1, 2, 3, 4};
        
        // records of table 213F44: group -> first (the second is the next word)
        constexpr uint32_t kRecs213EA8[21] = {0xB8u, 0x658u, 0x35DCu, 0x25E4u, 0x10B8u, 0x3C98u, 0x838u, 0x1FC0u, 0x1EBCu, 0x1570u, 0x3A10u,
                                              0x3428u, 0x1900u, 0x3048u, 0x326Cu, 0x3724u, 0x3D34u, 0xD08u, 0x1C00u, 0x2D6Cu, 0x2284u};
        // the hit count (+0x16D8) under which the check runs, by game level (groups of table 21420C)
        constexpr uint32_t kHitsBelow213EA8[5] = {1u, 2u, 3u, 3u, 0x64u};
        template <class Env>
        struct F213EA8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                const int32_t no = this->em().emNo();
                const bool quiet = (no >= 0x20F && no <= 0x211) || no == 0x226 || (no >= 0x270 && no <= 0x274);
                if (!quiet)
                    this->em().emFlags() = this->em().emFlags() | 0x400;
                const uint32_t step = this->em().step();
                bool check = true;
                if (step == 0u)
                {
                    const uint32_t gb = this->blend(0x213F38u);
                    const uint32_t g = group(kT213EA8_213F44, 0x202, this->em().emNo());
                    uint32_t a = this->record(kRecs213EA8[g]), b = this->record(kRecs213EA8[g] + 4u);
                    if (this->u32(0x6ECu) != 0u)
                    {
                        a = this->record(0x45Cu);
                        b = this->record(0x460u);
                    }
                    this->startMotion(0x214140u, a, b, 10u, 0.0f, gb);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->turnTo(0x214174u, this->playerPos(0x214154u), bitsToFloat(0x3DC90FDBu));
                    if (this->moveMotion(0x21417Cu))
                        this->recover(0x21418Cu);
                    this->nullSpeeds(0x2141A0u, 0x2141ACu);
                    if ((static_cast<uint32_t>(this->u16(0x3ACu)) & 0x20u) != 0u)
                        check = false;
                }
                if (!check)
                    return;
                if (this->u8(0x2F7u) == 0u && flt(9.0f, this->em().playerDist()))
                {
                    this->recover(0x2141F4u);
                    return;
                }
                const uint32_t level = this->level(0x214208u);
                if (this->u32(0x16D8u) < kHitsBelow213EA8[group(kT213EA8_21420C, 1, static_cast<int32_t>(level))])
                    this->call(0x262AA8u, 0x21427Cu, {this->s()});
            }
        };
//REG add<F213EA8>("func_00213EA8", 0x213EA8u, 0x3F0u);

        // ================================================================================================================
        // cEm00_stepMotionByEmNo: step 0 turns toward a point and picks a motion by enemy (the pairs by which way it turns, a second
        // table 0x435B40 with the same groups for the other way); both steps run the motion, then a level-dependent check
        // ================================================================================================================
        // site 214354: n=0x7f first=0x200 table=0x435940 default=0x214378
        // kT214298_214354: jump table 0x435940, emNo 0x200..0x27e; out of range: group 0 (target 0x214378)
        //   group 0 = 0x214378: 0x200 0x201 0x204 0x212 0x219 0x220 0x221 0x222 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x214388: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x214398: 0x256 0x27e
        //   group 3 = 0x2143a8: 0x242 0x243 0x244
        //   group 4 = 0x2143b8: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 5 = 0x2143c8: 0x225 0x24d
        //   group 6 = 0x2143d8: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
        //   group 7 = 0x2143e8: 0x278 0x279
        //   group 8 = 0x2143f8: 0x205 0x206 0x207 0x208 0x224
        //   group 9 = 0x214408: 0x241
        //   group 10 = 0x214418: 0x209 0x21f
        //   group 11 = 0x214428: 0x20f
        //   group 12 = 0x21444c: 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 13 = 0x21445c: 0x250 0x251
        //   group 14 = 0x21446c: 0x260
        //   group 15 = 0x21447c: 0x264
        //   group 16 = 0x21448c: 0x265
        //   group 17 = 0x2144d8: 0x275 0x276
        //   group 18 = 0x2144e8: 0x223
        constexpr uint8_t kT214298_214354[0x7f] = {0, 0, 1, 1, 0, 8, 8, 8, 8, 10, 6, 6, 6, 6, 6, 11, 12, 12, 0, 1, 4, 4, 1, 1, 6, 0, 4, 4, 4, 4, 4, 10, 0, 0, 0, 18, 8, 5, 12, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 9, 3, 3, 3, 6, 6, 6, 4, 4, 0, 1, 4, 5, 4, 6, 13, 13, 4, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 0, 0, 14, 0, 0, 0, 15, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 12, 12, 12, 12, 17, 17, 0, 7, 7, 0, 0, 0, 0, 2};
        // site 214500 (the other way): the same groups as above (array identical)
        // site 214500: n=0x7f first=0x200 table=0x435b40 default=0x214524
        // kT214298_214500: jump table 0x435b40, emNo 0x200..0x27e; out of range: group 0 (target 0x214524)
        //   group 0 = 0x214524: 0x200 0x201 0x204 0x212 0x219 0x220 0x221 0x222 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x214534: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x214544: 0x256 0x27e
        //   group 3 = 0x214554: 0x242 0x243 0x244
        //   group 4 = 0x214564: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 5 = 0x214574: 0x225 0x24d
        //   group 6 = 0x214584: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f
        //   group 7 = 0x214594: 0x278 0x279
        //   group 8 = 0x2145a4: 0x205 0x206 0x207 0x208 0x224
        //   group 9 = 0x2145b4: 0x241
        //   group 10 = 0x2145c4: 0x209 0x21f
        //   group 11 = 0x2145d4: 0x20f
        //   group 12 = 0x2145f8: 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 13 = 0x214608: 0x250 0x251
        //   group 14 = 0x214618: 0x260
        //   group 15 = 0x214628: 0x264
        //   group 16 = 0x214638: 0x265
        //   group 17 = 0x214684: 0x275 0x276
        //   group 18 = 0x214694: 0x223
        // records by group: turning one way (A, table 214354) and the other (B, table 214500); groups 11 (0x20F) and 16 (0x265) are special
        constexpr uint32_t kRecs214298A[19] = {0xE4u, 0x684u, 0x25A4u, 0xE4u, 0x10D4u, 0x3CC0u, 0x864u, 0x1FECu, 0x159Cu, 0x3A38u, 0x344Cu, 0xD30u, 0xD48u, 0x192Cu, 0x3070u, 0x3284u, 0x3750u, 0x22ACu, 0x2D64u};
        constexpr uint32_t kRecs214298B[19] = {0xDCu, 0x67Cu, 0x259Cu, 0xDCu, 0x10CCu, 0x3CB8u, 0x85Cu, 0x1FE4u, 0x1594u, 0x3A30u, 0x3454u, 0xD28u, 0xD40u, 0x1924u, 0x3068u, 0x327Cu, 0x3748u, 0x22A4u, 0x2D5Cu};
        // the hit count (+0x16D8) under which the check runs, by game level (groups of table 214744)
        constexpr uint32_t kHitsBelow214298[5] = {1u, 2u, 3u, 3u, 0x64u};
        constexpr uint8_t kT214298_214744[0x5] = {0, 1, 2, 3, 4};
        template <class Env>
        struct FStepMotionByEmNo : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            void start()
            {
                const uint32_t gb = this->blend(0x2142D8u);
                const uint32_t from = this->em().pos();
                this->call(0x2DA038u, 0x2142F8u, {word(from), word(this->self + 0x16A0u)}, {this->f32(0x104u), bitsToFloat(0x40490FDBu)}); // Turn_dest
                const float turn = this->f0();
                bool first = flt(0.0f, turn); // the first table: turning one way
                if (this->u8(0x17C3u) != 0u)
                    first = !first;
                this->em().timer() = fmul(flt(turn, 0.0f) ? -turn : turn, bitsToFloat(0x3F22F983u));
                const uint32_t g = group(kT214298_214354, 0x200, this->em().emNo());
                const uint32_t *recs = first ? kRecs214298A : kRecs214298B;
                uint32_t offset = recs[g];
                if (g == 11u) // 0x20F: the second pair while the step argument is set
                    offset = this->u8(0x2F7u) != 0u ? recs[12] : recs[11];
                else if (g == 16u && (static_cast<uint32_t>(this->em().emFlags2()) & 0x20000000u) != 0u) // 0x265
                    offset = first ? 0x38D8u : 0x38D0u;
                const uint32_t a = this->record(offset), b = this->record(offset + 4u);
                if (g == 16u && offset == recs[16]) // the child's animation
                    if (const uint32_t m = this->u32(0x744u); m != 0u)
                        this->call(0x27EA50u, first ? 0x2144D0u : 0x21467Cu, {word(m), word(first ? 0x1Du : 0x1Cu)});
                this->startMotion(0x2146C8u, a, b, 5u, 0.0f, gb);
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    this->em().emFlags2() = this->em().emFlags2() | 1;
                    if (this->moveMotion(0x2146E8u))
                    {
                        if (this->call(0x262AA8u, 0x2146F8u, {this->s()}) != 0u)
                            return;
                        this->recover(0x214708u);
                    }
                    this->nullSpeeds(0x214714u, 0x214724u, this->em().timer());
                }
                if (this->u8(0x2F7u) != 0u)
                    return;
                const uint32_t level = this->level(0x214740u);
                if (this->u32(0x16D8u) < kHitsBelow214298[group(kT214298_214744, 1, static_cast<int32_t>(level))])
                    this->call(0x262AA8u, 0x2147B4u, {this->s()});
            }
        };
//REG add<FStepMotionByEmNo>("cEm00_stepMotionByEmNo", 0x214298u, 0x538u);

        // ================================================================================================================
        // func_002147D0: a motion (by enemy, a side picked by the step argument) turning toward Gene; then, by enemy, a level-dependent
        // check, nothing, or (0x279) two countdowns that end it
        // ================================================================================================================
        // kT2147D0_214858: jump table 0x435d60, emNo 0x202..0x27e; out of range: group 0 (target 0x21487c)
        //   group 0 = 0x21487c: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x2148a4: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b 0x256 0x27e
        //   group 2 = 0x2148cc: 0x242 0x243 0x244
        //   group 3 = 0x2148f4: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x252 0x25a
        //   group 4 = 0x21491c: 0x225 0x24d
        //   group 5 = 0x214944: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 6 = 0x21496c: 0x20c 0x24f
        //   group 7 = 0x214994: 0x278
        //   group 8 = 0x2149bc: 0x279
        //   group 9 = 0x2149e4: 0x205 0x206 0x207 0x208 0x224
        //   group 10 = 0x214a0c: 0x241
        //   group 11 = 0x214a34: 0x209 0x21f
        //   group 12 = 0x214a5c: 0x250 0x251
        //   group 13 = 0x214a84: 0x260
        //   group 14 = 0x214aac: 0x264
        //   group 15 = 0x214ad4: 0x265
        //   group 16 = 0x214afc: 0x20f 0x210 0x211 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 17 = 0x214b24: 0x220 0x221 0x222
        //   group 18 = 0x214b4c: 0x223
        //   group 19 = 0x214b74: 0x275 0x276
        constexpr uint8_t kT2147D0_214858[0x7d] = {1, 1, 0, 9, 9, 9, 9, 11, 5, 5, 6, 5, 5, 16, 16, 16, 0, 1, 3, 3, 1, 1, 5, 0, 3, 3, 3, 3, 3, 11, 17, 17, 17, 18, 9, 4, 16, 0, 0, 1, 1, 0, 3, 3, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 2, 2, 2, 5, 5, 5, 3, 3, 0, 1, 3, 4, 3, 6, 12, 12, 3, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0, 0, 0, 13, 0, 0, 0, 14, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 16, 16, 16, 16, 19, 19, 0, 7, 8, 0, 0, 0, 0, 1};
        
        // kT2147D0_214C70: jump table 0x435f60, emNo 0x214..0x279; out of range: group 0 (target 0x214c94)
        //   group 0 = 0x214c94: 0x216 0x217 0x218 0x219 0x21f 0x220 0x221 0x222 0x223 0x224 0x226 0x227 0x228 0x229 0x22a 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x241 0x242 0x243 0x244 0x245 0x246 0x247 0x24a 0x24b 0x24f 0x250 0x251 0x253 0x254 0x255 0x256 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x260 0x261 0x262 0x263 0x264 0x265 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x275 0x276 0x277 0x278
        //   group 1 = 0x214d20: 0x279
        //   group 2 = 0x214dc0: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        constexpr uint8_t kT2147D0_214C70[0x66] = {2, 2, 0, 0, 0, 0, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2, 0, 0, 2, 2, 2, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
        
        // kT2147D0_214CA8: jump table 0x436100, emNo 0x1..0x5; out of range: group 0 (target 0x214ccc)
        //   group 0 = 0x214ccc: 0x1
        //   group 1 = 0x214cd8: 0x2
        //   group 2 = 0x214ce4: 0x3
        //   group 3 = 0x214cf0: 0x4
        //   group 4 = 0x214cfc: 0x5
        constexpr uint8_t kT2147D0_214CA8[0x5] = {0, 1, 2, 3, 4};
        
        // records of table 214858: group -> first record of the pair (the second is the next word), {step argument set, clear}
        constexpr uint32_t kRecs2147D0[20][2] = {
            {0xD4u, 0xCCu}, {0x674u, 0x66Cu}, {0x35F4u, 0x35ECu}, {0x10ECu, 0x10E4u}, {0x3CB0u, 0x3CA8u}, {0x854u, 0x84Cu}, {0x1ED8u, 0x1ED0u},
            {0x1FDCu, 0x1FD4u}, {0x1FFCu, 0x1FF4u}, {0x158Cu, 0x1584u}, {0x3A28u, 0x3A20u}, {0x343Cu, 0x3444u}, {0x191Cu, 0x1914u}, {0x3060u, 0x3058u},
            {0x326Cu, 0x326Cu}, {0x3724u, 0x3724u}, {0xD20u, 0xD18u}, {0x1BE0u, 0x1BD8u}, {0x2D38u, 0x2D38u}, {0x229Cu, 0x2294u},
        };
        // the hit count (+0x16D8) under which the check runs, by game level (groups of table 214CA8)
        constexpr uint32_t kHitsBelow2147D0[5] = {1u, 2u, 3u, 3u, 0x64u};
        template <class Env>
        struct F2147D0 : Act<Env, 0x50u>
        {
            using B = Act<Env, 0x50u>;
            using B::B;
            void start()
            {
                uint32_t pick = this->u8(0x2F7u); // the pair picked by the step argument; 2 draws it
                if (pick == 2u)
                    pick = this->irand(0x214834u) & 1u;
                if (this->u8(0x17C3u) != 0u)
                    pick ^= 1u;
                const bool second = pick != 0u;
                const uint32_t gb = this->blend(0x21484Cu);
                const uint32_t g = group(kT2147D0_214858, 0x202, this->em().emNo());
                uint32_t offset = kRecs2147D0[g][second ? 0 : 1];
                if (this->u32(0x6ECu) != 0u)
                    offset = second ? 0x46Cu : 0x464u;
                this->startMotion(0x214BE0u, this->record(offset), this->record(offset + 4u), 0xAu, 0.0f, gb);
                this->f32(0x604u) = bitsToFloat(0x42B40000u);
                this->nextStepInto(); // [fr]
                this->f32(0x600u) = bitsToFloat(0x42B40000u);
            }
            void run()
            {
                const uint32_t player = this->call(kGetPlayer, 0x2147F0u, {});
                this->em().emFlags() = this->em().emFlags() | 0x400;
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    this->turnTo(0x214C24u, this->playerPos(0x214C04u), bitsToFloat(0x3DC90FDBu));
                    if (this->moveMotion(0x214C2Cu) && this->u8(0x2F7u) != 2u)
                        this->recover(0x214C48u);
                    this->nullSpeeds(0x214C5Cu, 0x214C68u);
                }
                const uint32_t g = group(kT2147D0_214C70, 0x214, this->em().emNo());
                if (g == 0u)
                {
                    const uint32_t level = this->level(0x214CA4u);
                    if (this->u32(0x16D8u) < kHitsBelow2147D0[group(kT2147D0_214CA8, 1, static_cast<int32_t>(level))])
                        this->call(0x262AA8u, 0x214D18u, {this->s()});
                }
                else if (g == 1u) // 0x279
                {
                    if (flt(36.0f, this->em().playerDist()))
                    {
                        this->u32(0x600u) = 0u;
                        this->u32(0x604u) = 0u;
                    }
                    const float first = this->f32(0x600u);
                    if (flt(0.0f, first))
                    {
                        this->f32(0x600u) = fsub(first, this->em().speedRate());
                        return;
                    }
                    if (this->call(0x10B5B8u, 0x214D7Cu, {word(player)}) == 0u && this->call(0x262AA8u, 0x214D8Cu, {this->s()}) != 0u)
                        return;
                    const float second = this->f32(0x604u);
                    if (flt(0.0f, second))
                        this->f32(0x604u) = fsub(second, this->em().speedRate());
                    else
                        this->recover(0x214DC0u);
                }
            }
        };
//REG add<F2147D0>("func_002147D0", 0x2147D0u, 0x610u);

        // ================================================================================================================
        // func_00215D40: a walk (one motion, turning), a longer walk toward the wall point with a roll that ends it, and a third motion
        // ================================================================================================================
        template <class Env>
        struct F215D40 : Act<Env, 0x30u>
        {
            using B = Act<Env, 0x30u>;
            using B::B;
            void run()
            {
                this->em().emFlags() = this->em().emFlags() | 0x400;
                const uint32_t step = this->em().step();
                if (step <= 1u)
                {
                    if (step == 0u)
                    {
                        this->i32(0x17D0u) = static_cast<int32_t>(this->irand(0x215D90u) % 5u);
                        this->playFrom(0x215DB0u, 0x215DDCu, 0x1934u, 0xAu);
                        this->nextStepInto(); // [fr]
                    }
                    this->turnTo(0x215E08u, this->self + 0x16A0u, bitsToFloat(0x3DC90FDBu));
                    if (this->moveMotion(0x215E10u))
                        this->em().step() = static_cast<uint8_t>(static_cast<uint32_t>(this->em().step()) + 1u);
                    this->nullSpeeds(0x215E38u, 0x215E44u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->playFrom(0x215E54u, 0x215E80u, 0x193Cu, 0xAu);
                        this->u8(0x2F7u) = static_cast<uint8_t>(this->irand(0x215E88u) & 1u);
                        this->nextStepInto(); // [fr]
                    }
                    this->turnTo(0x215EBCu, this->self + 0x16A0u, bitsToFloat(0x3E490FDBu));
                    this->moveMotion(0x215EC4u);
                    const uint32_t level = this->level(0x215ED0u);
                    this->f32(0x338u) = fmul(this->em().speedRate(), level == 5u ? bitsToFloat(0x3F19999Au) : bitsToFloat(0x3E99999Au));
                    this->nullSpeeds(0x215F1Cu, 0x215F28u);
                    const uint32_t from = this->em().pos();
                    this->call(0x2DA038u, 0x215F44u, {word(from), word(this->self + 0x1690u)}, {this->f32(0x104u), bitsToFloat(0x40490FDBu)}); // Turn_dest
                    float d = this->f0();
                    if (flt(d, 0.0f))
                        d = -d;
                    if (this->u8(0x2F7u) != 0u && flt(this->em().playerDist(), 25.0f))
                        this->recover(0x215F90u);
                    if (flt(bitsToFloat(0x3FC90FDBu), d) || flt(this->em().playerDist(), 6.25f))
                        this->recover(0x215FD8u);
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        this->playFrom(0x215FE8u, 0x216014u, 0x1944u, 0xAu);
                        this->nextStepInto(); // [fr]
                    }
                    if (this->moveMotion(0x216028u))
                        this->recover(0x216038u);
                    this->nullSpeeds(0x21604Cu, 0x216058u);
                }
                this->call(0x262AA8u, 0x216060u, {this->s()});
            }
        };
//REG add<F215D40>("func_00215D40", 0x215D40u, 0x338u);

        // ================================================================================================================
        // func_00216B58: a dash toward a point in six steps (turn while the +0x5F0 timer runs, a motion, a wait to arrive near a
        // linked object, a second motion with the orientation set, a third); +0x5F4 marks that the orientation is to be undone
        // ================================================================================================================
        template <class Env>
        struct F216B58 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            static constexpr int32_t kUp = static_cast<int32_t>(0x80000000u);
            // enemy numbers 0x21E and 0x22F take the other records
            bool other() const
            {
                const int32_t no = this->em().emNo();
                return no == 0x21E || no == 0x22F;
            }
            void orient(uint32_t ra, uint32_t type) { this->call(0x26AF20u, ra, {this->s(), word(this->u32(0x700u)), word(type)}); } // SetOrientByType
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t gb = this->blend(0x216BACu);
                    uint32_t a, b;
                    if (!other())
                    {
                        a = this->record(0x1E68u);
                        b = this->record(0x1E6Cu);
                    }
                    else
                    {
                        a = this->record(0x1518u);
                        b = this->record(0x151Cu);
                        if (this->level(0x216C14u) == 5u)
                            b = this->record(0x1520u);
                    }
                    this->startMotion(0x216C4Cu, a, b, 3u, 0.0f, gb);
                    this->em().timerA() = 0xA;
                    this->scaleTimerByLevel(this->level(0x216C5Cu), kLevelScale);
                    this->u32(0x5F4u) = 1u;
                    this->u32(0x600u) = this->u32(0x104u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if ((static_cast<uint32_t>(this->u16(0x3ACu)) & 0x10u) != 0u)
                        this->em().emFlags() = this->em().emFlags() | kUp;
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x216D30u, 0x216D54u, 0x216D6Cu, 0x216D84u, 0.39269908f);
                    }
                    if (this->moveMotion(0x216D90u))
                        this->em().step() = static_cast<uint8_t>(static_cast<uint32_t>(this->em().step()) + 1u);
                    this->nullSpeeds(0x216DB8u, 0x216DC4u);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->i32(0x17D0u) = static_cast<int32_t>(this->irand(0x216DD4u) % 5u);
                        const uint32_t gb = this->blend(0x216DF4u);
                        const bool o = other();
                        this->startMotion(0x216E5Cu, this->record(o ? 0x10A8u : 0x1560u), this->record(o ? 0x10ACu : 0x1564u), 3u, 0.0f, gb);
                        this->nextStepInto(); // [fr]
                    }
                    this->moveMotion(0x216E78u);
                    this->nullSpeeds(0x216E84u, 0x216E90u);
                    const uint32_t linked = this->u32(0x700u);
                    bool arrived = false;
                    if (linked != 0u)
                    {
                        const uint32_t there = this->template mem<uint32_t>(linked + 0xF0u);
                        this->call(0x1F7EB0u, 0x216EA8u, {word(there), word(this->em().pos())}); // capVu0MagnitudeSqXZ
                        arrived = flt(this->f0(), 2.25f);
                    }
                    if (arrived)
                        this->em().step() = static_cast<uint8_t>(static_cast<uint32_t>(this->em().step()) + 1u);
                    else
                        this->call(0x262AA8u, 0x216EDCu, {this->s()});
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        const uint32_t gb = this->blend(0x216EECu);
                        uint32_t a, b;
                        if (!other())
                        {
                            this->f32(0x54Cu) = 10.0f;
                            a = this->record(0x15A4u);
                            b = this->record(0x15A8u);
                            orient(0x216F40u, 1u);
                        }
                        else
                        {
                            a = this->record(0x1524u);
                            b = this->record(0x1528u);
                            orient(0x216F6Cu, 3u);
                        }
                        this->em().emFlags() = this->em().emFlags() | kUp;
                        this->startMotion(0x216F9Cu, a, b, 3u, 0.0f, gb);
                        this->nextStepInto(); // [fr]
                    }
                    if (!other() || (static_cast<uint32_t>(this->u16(0x3ACu)) & 0x10u) != 0u)
                        this->em().emFlags() = this->em().emFlags() | kUp;
                    if (this->moveMotion(0x216FF4u))
                    {
                        if (other())
                            orient(0x217040u, 2u);
                        else
                            orient(0x217028u, 0u);
                        this->recover(0x217048u);
                    }
                    this->nullSpeeds(0x21705Cu, 0x217068u);
                }
                if ((static_cast<uint32_t>(this->u16(0x3ACu)) & 1u) != 0u && this->u32(0x5F4u) != 0u)
                {
                    this->u32(0x5F4u) = 0u;
                    this->call(0x26B4E8u, 0x217090u, {this->s()});
                }
            }
        };
//REG add<F216B58>("func_00216B58", 0x216B58u, 0x560u);

        // ================================================================================================================
        // func_002170B8 / func_00217310: a short motion (by record), turning toward Gene while the +0x5F0 timer runs; the first
        // switches a model part on (sets the +0x16D4 bit 8, mesh flag 1), the second off
        // ================================================================================================================
        struct TurnWaitCalls
        {
            uint32_t record, blend, motion, level, player, turn, adjustA, adjustB, move, recover, nullA, nullB, flagCall, meshA, meshB;
        };
        constexpr TurnWaitCalls kTurnWait[2] = {
            {0x1C8u, 0x2170F4u, 0x217120u, 0x217134u, 0x2171E0u, 0x217204u, 0x21721Cu, 0x217234u, 0x217240u, 0x217250u, 0x217264u, 0x217270u, 0x2172A0u, 0x2172BCu, 0x2172E0u},
            {0x1D4u, 0x21734Cu, 0x217378u, 0x21738Cu, 0x217438u, 0x21745Cu, 0x217474u, 0x21748Cu, 0x217498u, 0x2174A8u, 0x2174BCu, 0x2174C8u, 0u, 0x2174F8u, 0x217524u},
        };
        template <class Env, uint32_t Which>
        struct TurnWait : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            static constexpr const TurnWaitCalls &c = kTurnWait[Which];
            // the mesh's flag word (+0x380): bit 0 set (on) or cleared (off)
            void meshFlag(uint32_t ra, uint32_t name)
            {
                const uint32_t mesh = this->call(0x14B730u, ra, {this->s(), word(name)}); // cModel_getMeshPtr
                if (mesh == 0u)
                    return;
                const uint32_t flags = this->template mem<uint32_t>(mesh + 0x380u);
                this->template mem<uint32_t>(mesh + 0x380u) = Which == 0u ? (flags | 1u) : (flags & 0xFFFFFFFEu);
            }
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->playFrom(c.blend, c.motion, c.record, 3u);
                    this->em().timerA() = 0x1E;
                    this->scaleTimerByLevel(this->level(c.level), kLevelScale);
                    this->u32(0x600u) = this->u32(0x104u);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(c.player, c.turn, c.adjustA, c.adjustB, 0.39269908f);
                    }
                    if (this->moveMotion(c.move))
                        this->recover(c.recover);
                    this->nullSpeeds(c.nullA, c.nullB);
                }
                if ((static_cast<uint32_t>(this->u16(0x3ACu)) & 1u) == 0u)
                    return;
                if constexpr (Which == 0u)
                {
                    if ((this->em().emFlags2() & 8) != 0)
                        return;
                    this->call(0x26BEF0u, c.flagCall, {this->s(), word(8u), word(0u)});
                    this->em().emFlags2() = this->em().emFlags2() | 8;
                }
                else
                    this->em().emFlags2() = static_cast<int32_t>(static_cast<uint32_t>(this->em().emFlags2()) & ~8u);
                meshFlag(c.meshA, 0x4365A8u);
                meshFlag(c.meshB, 0x4365B0u);
            }
        };
        template <class Env>
        using F2170B8 = TurnWait<Env, 0u>;
        template <class Env>
        using F217310 = TurnWait<Env, 1u>;
//REG add<F2170B8>("func_002170B8", 0x2170B8u, 0x258u);
//REG add<F217310>("func_00217310", 0x217310u, 0x250u);

        // ================================================================================================================
        // func_0021A218: a motion (by enemy) turning toward Gene; a hit-point test then ends or restarts the state
        // ================================================================================================================
        // kT21A218_21A288: jump table 0x436f50, emNo 0x202..0x27e; out of range: group 0 (target 0x21a2ac)
        //   group 0 = 0x21a2ac: 0x204 0x212 0x219 0x227 0x228 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x24a 0x253 0x254 0x255 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x261 0x262 0x263 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x277 0x27a 0x27b 0x27c 0x27d
        //   group 1 = 0x21a2bc: 0x202 0x203 0x213 0x216 0x217 0x229 0x22a 0x24b
        //   group 2 = 0x21a2cc: 0x242 0x243 0x244
        //   group 3 = 0x21a2dc: 0x256 0x27e
        //   group 4 = 0x21a2ec: 0x214 0x215 0x21a 0x21b 0x21c 0x21d 0x21e 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24e 0x25a
        //   group 5 = 0x21a2fc: 0x225 0x24d
        //   group 6 = 0x21a30c: 0x252
        //   group 7 = 0x21a31c: 0x20a 0x20b 0x20d 0x20e 0x218 0x245 0x246 0x247
        //   group 8 = 0x21a32c: 0x278 0x279
        //   group 9 = 0x21a33c: 0x20c 0x24f
        //   group 10 = 0x21a34c: 0x205 0x206 0x207 0x208 0x224
        //   group 11 = 0x21a35c: 0x241
        //   group 12 = 0x21a36c: 0x209 0x21f
        //   group 13 = 0x21a37c: 0x250 0x251
        //   group 14 = 0x21a38c: 0x260
        //   group 15 = 0x21a39c: 0x264
        //   group 16 = 0x21a3ac: 0x265
        //   group 17 = 0x21a3dc: 0x20f 0x210 0x226 0x270 0x271 0x272 0x273 0x274
        //   group 18 = 0x21a3ec: 0x211
        //   group 19 = 0x21a3fc: 0x220 0x221 0x222
        //   group 20 = 0x21a40c: 0x223
        //   group 21 = 0x21a41c: 0x275 0x276
        constexpr uint8_t kT21A218_21A288[0x7d] = {1, 1, 0, 10, 10, 10, 10, 12, 7, 7, 9, 7, 7, 17, 17, 18, 0, 1, 4, 4, 1, 1, 7, 0, 4, 4, 4, 4, 4, 12, 19, 19, 19, 20, 10, 5, 17, 0, 0, 1, 1, 0, 4, 4, 4, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 2, 2, 2, 7, 7, 7, 4, 4, 0, 1, 4, 5, 4, 9, 13, 13, 6, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0, 0, 0, 14, 0, 0, 0, 15, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17, 17, 17, 17, 17, 21, 21, 0, 8, 8, 0, 0, 0, 0, 3};
        // records of table 21A288: group -> first (the second is the next word)
        constexpr uint32_t kRecs21A218[22] = {0x98u, 0x648u, 0x35CCu, 0x25ACu, 0x10A8u, 0x3C88u, 0x24ECu, 0x828u, 0x1FB0u, 0x1EACu, 0x1560u,
                                              0x3A00u, 0x3418u, 0x18F0u, 0x3038u, 0x326Cu, 0x3724u, 0xCF8u, 0x244Cu, 0x1BC0u, 0x2D38u, 0x2274u};
        template <class Env>
        struct F21A218 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                const int32_t flags = this->em().emFlags();
                this->em().emFlags() = flags | 0x400;
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->em().emFlags() = (flags | 0x402) & static_cast<int32_t>(0xFFFF7FFFu);
                    const uint32_t gb = this->blend(0x21A27Cu);
                    const uint32_t g = group(kT21A218_21A288, 0x202, this->em().emNo());
                    uint32_t a = this->record(kRecs21A218[g]), b = this->record(kRecs21A218[g] + 4u);
                    if (g == 16u) // 0x265: the child's animation
                        if (const uint32_t m = this->u32(0x744u); m != 0u)
                            this->call(0x27EA50u, 0x21A3D4u, {word(m), word(0u)});
                    if (this->u32(0x6ECu) != 0u)
                    {
                        a = this->record(0x44Cu);
                        b = this->record(0x450u);
                    }
                    this->startMotion(0x21A470u, a, b, 10u, 0.0f, gb);
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    this->turnTo(0x21A4ACu, this->playerPos(0x21A484u), bitsToFloat(0x3DC90FDBu));
                    this->moveMotion(0x21A4B4u);
                    this->nullSpeeds(0x21A4C0u, 0x21A4CCu);
                }
                if (flt(0.0f, this->f32(0x16C0u)))
                    this->setState(0, 0x13, 0, 0);
                else if ((static_cast<uint32_t>(this->em().emFlags()) & 0x20000000u) != 0u)
                    this->recover(0x21A518u);
            }
        };
//REG add<F21A218>("func_0021A218", 0x21A218u, 0x320u);

        // ================================================================================================================
        // cEm00_stepTurnToLinkedObject: a motion, turning toward the linked object (else the player) for 0x16 updates
        // ================================================================================================================
        template <class Env>
        struct F230F20 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->call(0x262A10u, 0x230F58u, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    this->u8(0x1864u) = uint8_t{0};
                    const uint32_t b = this->blend(0x230F80u);
                    const int32_t no = this->em().emNo();
                    if (no != 0x213 && no != 0x217)
                        this->play(0x230FF4u, 0x1B8u, 5u, b);
                    else
                    {
                        const uint32_t o = static_cast<uint32_t>(this->em().fx6());
                        const uint32_t a = this->record(0x2F6Cu), c = this->record(0x2F70u);
                        if (o != 0u)
                            this->call(0x1D0718u, 0x230FD4u, {word(o)}); // Obj1D00_SetState_7_16
                        this->startMotion(0x230FF4u, a, c, 5u, 0.0f, b);
                    }
                    this->em().timerA() = 0x16;
                    this->i32(0x5F8u) = 0xF;
                    this->nextStepInto(); // [fr]
                    this->em().timerB() = 0;
                    this->em().timerC() = 0;
                }
                if (step <= 1u)
                {
                    const uint32_t cd = this->exactLoad(0x5F8u); // [fr] em_cd_s0_5f8
                    if (cd != 0u)
                        this->i32(0x5F8u) = static_cast<int32_t>(cd - 1u);
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        if (const uint32_t o = this->u32(0x17A0u); o != 0u)
                            this->turnTo(0x231060u, static_cast<uint32_t>(this->template mem<uint32_t>(o + 0xF0u)), kTurn30);
                        else if (this->i32(0x5F8u) <= 0)
                        {
                            const uint32_t p = this->playerPos(0x23107Cu);
                            this->turnTo(0x23109Cu, p, kTurn30);
                        }
                    }
                    if (this->moveMotion(0x2310A4u))
                        this->recover(0x2310B4u);
                    this->nullSpeeds(0x2310C8u, 0x2310D4u);
                }
                if (this->seq(2u) && this->em().timerB() == 0)
                {
                    this->em().timerB() = 1;
                    this->call(0x26EC60u, 0x231100u, {this->s()});
                    this->u32(0x17A0u) = 0u;
                }
                if (this->seq(0x20u))
                    this->call(0x1351D8u, 0x231124u, {word(0x462FC0u), this->s(), word(0u)}); // cCollisionSolidManage_SetActive
                if (this->seq(1u))
                {
                    this->call(0x2609A8u, 0x23114Cu, {this->s(), word(0x1Eu), word(2u), word(0x3Eu), word(0xFFFFFFFFu), word(0u)});
                    this->call(0x260B30u, 0x231154u, {this->s()});
                }
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
//REG add<F230F20>("cEm00_stepTurnToLinkedObject", 0x230F20u, 0x288u);

        // ================================================================================================================
        // func_002311A8: one motion (by enemy group) with its sound, played to its end
        // ================================================================================================================
        // site 2311F0: n=0x70 first=0x20a table=0x439090 default=0x231214
        // kT2311A8_2311F0: jump table 0x439090, emNo 0x20a..0x279; out of range: group 0 (target 0x231214)
        //   group 0 = 0x231214: 0x20f 0x210 0x211 0x212 0x213 0x214 0x215 0x216 0x217 0x219 0x21f 0x220 0x221 0x222 0x223 0x224 0x226 0x227 0x228 0x229 0x22a 0x22b 0x230 0x231 0x232 0x233 0x234 0x235 0x236 0x237 0x238 0x239 0x23a 0x23b 0x23c 0x23d 0x23e 0x23f 0x240 0x241 0x242 0x243 0x244 0x24a 0x24b 0x250 0x251 0x253 0x254 0x255 0x256 0x257 0x258 0x259 0x25b 0x25c 0x25d 0x25e 0x25f 0x260 0x261 0x262 0x263 0x264 0x265 0x266 0x267 0x268 0x269 0x26a 0x26b 0x26c 0x26d 0x26e 0x26f 0x270 0x271 0x272 0x273 0x274 0x275 0x276 0x277
        //   group 1 = 0x231224: 0x20a 0x20b 0x20c 0x20d 0x20e 0x218 0x245 0x246 0x247 0x24f 0x278 0x279
        //   group 2 = 0x231234: 0x21a 0x21b 0x21c 0x21d 0x21e 0x225 0x22c 0x22d 0x22e 0x22f 0x248 0x249 0x24c 0x24d 0x24e 0x252 0x25a
        constexpr uint8_t kT2311A8_2311F0[0x70] = {1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 2, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 2, 0, 0, 2, 2, 2, 1, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1};
        
        constexpr uint32_t kRec2311A8[3] = {0x1C0u, 0x948u, 0x11A0u};
        template <class Env>
        struct F2311A8 : Act<Env, 0x40u>
        {
            using B = Act<Env, 0x40u>;
            using B::B;
            void run()
            {
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    const uint32_t b = this->blend(0x2311E4u);
                    const uint32_t offset = kRec2311A8[group(kT2311A8_2311F0, 0x20A, this->em().emNo())];
                    this->play(0x23125Cu, offset, 0xAu, b);
                    this->baseSound(0x23126Cu, 0x231294u);
                    this->em().hitFlash() = 2.0f;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    if (this->moveMotion(0x2312B4u))
                        this->recover(0x2312C4u);
                    this->nullSpeeds(0x2312D8u, 0x2312E4u);
                }
            }
        };
//REG add<F2311A8>("func_002311A8", 0x2311A8u, 0x158u);

        // ================================================================================================================
        // func_00231AC0: a turn in place (the turn motion by enemy, the facing to turn to), then (enemy 0x21F) the turn back
        // ================================================================================================================
        // kT231AC0_231B88: jump table 0x4398e0, emNo 0x209..0x279 (group 0 = the default)
        //   group 1: 0x20c 0x24f   group 2: 0x218 0x246 0x278 0x279   group 3: 0x209 0x21f   group 4: 0x264   group 5: 0x265
        //   group 6: 0x21c 0x225 0x22c 0x22d 0x22e 0x22f 0x24d 0x252 0x25a
        constexpr uint8_t kT231AC0_231B88[0x71] = {3, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 6, 0, 0, 3, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 6, 6, 6, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 6, 0, 1, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2};
        template <class Env>
        struct F231AC0 : Act<Env, 0x90u>
        {
            using B = Act<Env, 0x90u>;
            using B::B;
            static constexpr float kPi = 3.14159274f;
            // StoreMotionParamsBoth(self, a, b, c, d, e)
            void params(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                this->call(0x2609A8u, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            // timer (+0x600) = rot.y + add, wrapped
            void facing(float add, uint32_t raAdjust)
            {
                const float sum = fadd(this->f32(0x104u), add);
                this->f32(0x600u) = sum;
                this->call(0x1F7D48u, raAdjust, {}, {sum}); // Adjust_theta
                this->f32(0x600u) = this->f0();
            }
            // the motion's records at `offset`: recA, recB (the third for game level 5), kept for the start
            void records(uint32_t raLevel, uint32_t offset)
            {
                recA = this->record(offset);
                recB = this->record(offset + 4u);
                five = this->level(raLevel) == 5u;
                if (five)
                    recB = this->record(offset + 8u);
            }
            bool five = false; // the last records' game level test
            // InitRenderStruct_2A8608(self, id, n, 0, 2, weapon375) by the last game level test
            void render(uint32_t id, uint32_t nFive, uint32_t nOther, uint32_t raFive, uint32_t raOther)
            {
                this->call(0x2A8608u, five ? raFive : raOther, {this->s(), word(id), word(five ? nFive : nOther), word(0u), word(2u), word(this->em().weapon375())});
            }
            uint32_t recA = 0, recB = 0;
            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t sel = this->blend(0x231B50u);
                this->em().timer2() = 0.0f;
                this->em().timer3() = 0.0f;
                facing(kPi, 0x231B7Cu);
                this->em().timerC() = 0;
                switch (group(kT231AC0_231B88, 0x209, this->em().emNo()))
                {
                case 0u:
                case 1u:
                    if (group(kT231AC0_231B88, 0x209, this->em().emNo()) == 0u)
                        params(0x231BECu, 0x14u, 0u, 0x3Eu, 0xFFFFFFFFu, 0u);
                    else
                        params(0x231BECu, 0x14u, 0u, 0x3Eu, 0u, 0xF0u);
                    records(0x231C10u, 0x8FCu);
                    break;
                case 2u:
                    params(0x231C48u, 0x14u, 0x24u, 0x3Eu, 0xFFFFFFFFu, 0u);
                    records(0x231C6Cu, 0xCD8u);
                    this->em().timer2() = 30.0f;
                    break;
                case 3u:
                    params(0x231CA0u, 0x32u, 0x24u, 0x3Eu, 0u, 0xF0u);
                    records(0x231CC4u, 0x34E8u);
                    render(0x61u, 0x14u, 0x13u, 0x231CF4u, 0x231D14u);
                    this->em().timer3() = 16.0f;
                    if (this->level(0x231D28u) == 5u)
                        this->em().timer3() = 13.0f;
                    this->em().timer2() = 30.0f;
                    break;
                case 4u:
                {
                    const bool high = flt(1.9198622f, this->f32(0x760u));
                    const bool right = flt(0.0f, this->f32(0x75Cu));
                    if (high)
                    {
                        if (right)
                        {
                            params(0x231D98u, 0x3Cu, 0x34u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            records(0x231DBCu, 0x32F4u);
                        }
                        else
                        {
                            params(0x231DECu, 0x3Cu, 0x34u, 0x3Eu, 0xFFFFFFFFu, 0u);
                            records(0x231E10u, 0x32E8u);
                        }
                    }
                    else if (right)
                    {
                        params(0x231E58u, 0x3Cu, 0x35u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        records(0x231E7Cu, 0x32C4u);
                        facing(0.785398185f, 0x231F1Cu);
                    }
                    else
                    {
                        params(0x231EC0u, 0x3Cu, 0x35u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        records(0x231EE4u, 0x32D0u);
                        facing(-0.785398185f, 0x231F1Cu);
                    }
                    this->em().timer2() = 30.0f;
                    break;
                }
                case 5u:
                    if (flt(0.0f, this->f32(0x75Cu)))
                    {
                        params(0x231F58u, 0x3Cu, 0x38u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        records(0x231F7Cu, 0x3800u);
                        backEdge(this->env);
                        facing(1.57079637f, 0x231F1Cu);
                    }
                    else
                    {
                        params(0x231FC0u, 0x3Cu, 0x38u, 0x3Eu, 0xFFFFFFFFu, 0u);
                        records(0x231FE4u, 0x37F4u);
                        backEdge(this->env);
                        facing(-1.57079637f, 0x231F1Cu);
                    }
                    this->em().timer2() = 30.0f;
                    break;
                default:
                    params(0x23202Cu, 0x14u, 9u, 0x3Eu, 0xFFFFFFFFu, 0u);
                    records(0x232050u, 0x1200u);
                    this->em().timer2() = 30.0f;
                    break;
                }
                this->startMotion(0x232098u, recA, recB, 3u, 0.0f, sel);
                this->em().timerA() = 30;
                this->scaleTimerByLevel(this->level(0x2320A8u), kLevelScale);
                this->nextStepInto(); // [fr]
            }
            // step 2: the turn back (enemy 0x21F)
            void turnBack()
            {
                const uint32_t sel = this->blend(0x232254u);
                params(0x23227Cu, 0x32u, 0x1Au, 0x37u, 0u, 0xF0u);
                records(0x23229Cu, 0x35A0u);
                this->startMotion(0x2322D0u, recA, recB, 3u, 0.0f, sel);
                five = this->level(0x2322D8u) == 5u;
                render(0x77u, 0x18u, 0x17u, 0x2322F8u, 0x232318u);
                this->em().timerA() = 30;
                this->scaleTimerByLevel(this->level(0x232328u), kLevelScale);
                facing(kPi, 0x2323CCu);
                this->nextStepInto(); // [fr]
                this->em().timerC() = 0;
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->call(0x262A10u, 0x231B08u, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    if (flt(0.0f, this->em().timer2()))
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->em().timer2() = fsub(this->em().timer2(), this->em().speedRate());
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x232180u, 0x2321A4u, 0x2321BCu, 0x2321D4u, kTurn30);
                    }
                    if (this->moveMotion(0x2321E0u))
                        this->recover(0x2321F0u);
                    this->nullSpeeds(0x232204u, 0x232210u);
                    if (this->em().emNo() == 0x21F)
                    {
                        this->em().timer3() = fsub(this->em().timer3(), this->em().speedRate());
                        if (fle(this->em().timer3(), 0.0f))
                            this->em().step() = uint8_t{2};
                    }
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                        turnBack();
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x2323F8u, 0x23241Cu, 0x232434u, 0x23244Cu, kTurn30);
                    }
                    if (this->moveMotion(0x232458u))
                        this->recover(0x232468u);
                    this->nullSpeeds(0x23247Cu, 0x232488u);
                }
                if (this->u8(0x1864u) == 0u)
                    this->call(0x260B30u, 0x23249Cu, {this->s()});
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
//REG add<F231AC0>("func_00231AC0", 0x231AC0u, 0xA40u);

        // ================================================================================================================
        // func_00233248: the wind-up that keeps turning toward Gene (a motion by enemy, scaled timer by the game level)
        // ================================================================================================================
        template <class Env>
        struct F233248 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            void params(uint32_t ra, uint32_t a, uint32_t b, uint32_t c)
            {
                this->call(0x2609A8u, ra, {this->s(), word(a), word(b), word(c), word(0xFFFFFFFFu), word(0u)}); // StoreMotionParamsBoth
            }
            // step 0: the motion's records, the timers, the first update's start
            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x2332B0u);
                this->em().timerB() = 0;
                this->em().timerC() = 0;
                this->em().timerA() = 0xF;
                this->f32(0x608u) = 1.0f;
                params(0x2332ECu, 0x14u, 0u, 0x37u);
                const int32_t no = this->em().emNo();
                this->f32(0x604u) = 0.0f;
                this->f32(0x60Cu) = 0.0f;
                uint32_t a1, a2;
                float fv;
                if (no >= 0x250 && no < 0x252)
                {
                    params(0x233394u, 0x1Eu, 0x1Bu, 0x45u);
                    a1 = this->record(0x19E8u);
                    a2 = this->record(0x19ECu);
                    if (this->level(0x2333B4u) == 5u)
                        a2 = this->record(0x19F0u);
                    this->f32(0x604u) = 20.0f;
                    fv = 3.0f;
                }
                else if (no == 0x260)
                {
                    params(0x2333FCu, 0x46u, 0x1Bu, 0x45u);
                    a1 = this->record(0x30D8u);
                    a2 = this->record(0x30DCu);
                    this->f32(0x604u) = 20.0f;
                    fv = 3.0f;
                }
                else
                {
                    params(0x233334u, 0x14u, 3u, 0x37u);
                    a1 = this->record(0x390u);
                    a2 = this->record(0x394u);
                    if (this->level(0x233354u) == 5u)
                        a2 = this->record(0x398u);
                    fv = 2.0f;
                }
                this->scaleTimerByLevel(this->level(0x233430u), kLevelScale);
                this->startMotion(0x2334D0u, a1, a2, 5u, fv, b);
                if (const uint32_t p = this->u32(0x6F0u); p != 0u)
                    this->call(0x1D04D0u, 0x2334E4u, {word(p)}); // Obj1D00_ClearState_6
                if (const uint32_t p = this->u32(0x708u); p != 0u)
                    this->call(0x1D05C0u, 0x2334F8u, {word(p)}); // Obj1D00_ClearState_7
                this->em().hitFlash() = 5.0f;
                this->f32(0x600u) = this->f32(0x104u);
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->call(0x262A10u, 0x233288u, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    if (flt(0.0f, this->f32(0x604u)))
                    {
                        this->em().emFlags() = this->em().emFlags() | 0x800000;
                        this->f32(0x604u) = fsub(this->f32(0x604u), this->em().speedRate());
                    }
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        this->yawTurn(0x233564u, 0x233588u, 0x2335A0u, 0x2335B8u, kTurn30);
                    }
                    if (this->moveMotion(0x2335C4u))
                    {
                        this->nullSpeeds(0x2335E0u, 0x2335ECu);
                        this->recover(0x2335F4u);
                        return;
                    }
                    this->f32(0x338u) = fmul(this->f32(0x338u), this->f32(0x608u));
                    this->nullSpeeds(0x23361Cu, 0x233628u);
                }
                if (this->em().emNo() == 0x222 && this->seq(2u))
                {
                    this->em().seqFlags() = static_cast<uint16_t>(this->em().seqFlags() & 0xFFFDu);
                    this->u8(0x1865u) = uint8_t{2};
                    this->f32(0x17D4u) = 6.0f;
                }
                if (this->em().emNo() == 0x208)
                {
                    const uint32_t p = this->u32(0x700u);
                    if (p != 0u && this->call(0x1D0B08u, 0x233684u, {word(p)}) == 0u) // Obj1D00_IsSet_Byte_2F4_EqFour_Byte_2F5_1D0B08
                        this->em().emFlags() = this->em().emFlags() | static_cast<int32_t>(0x80000000u);
                }
                this->call(0x260B30u, 0x2336A4u, {this->s()});
                if (static_cast<int32_t>(this->level(0x2336B0u)) >= 3 && this->call(0x26F1D8u, 0x2336C4u, {this->s()}) == 0u && this->seq(0x10u) &&
                    this->u8(0x1864u) == 0u && this->call(0x262AA8u, 0x2336F0u, {this->s()}) != 0u)
                    return;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
//REG add<F233248>("func_00233248", 0x233248u, 0x4F0u);

        // ================================================================================================================
        // func_00233738: the grab / catch wind-up toward Gene: a motion by what the linked enemy (+0x6EC) is, its sound set (render
        // struct) by the game level, the timer scaled by the level; turns toward Gene while the timer runs
        // ================================================================================================================
        // The linked enemy's actor id (+0x2FE): the motion parameter set (e) it picks; 0x368 and any other: 0x140
        KM_NATIVE_INLINE uint32_t linkedKind233738(uint32_t id)
        {
            switch (id)
            {
            case 0x362u: return 0x141u;
            case 0x363u:
            case 0x3B7u: return 0x142u;
            case 0x379u: return 0x112u;
            case 0x380u: return 0xEAu;
            default: return 0x140u;
            }
        }
        template <class Env>
        struct F233738 : Act<Env, 0xA0u>
        {
            using B = Act<Env, 0xA0u>;
            using B::B;
            void params(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t e)
            {
                this->call(0x2609A8u, ra, {this->s(), word(a), word(b), word(c), word(0u), word(e)}); // StoreMotionParamsBoth
            }
            // InitRenderStruct_2A8608(self, 0x58, id, 0, 2, linked): `id` by the game level 5 or not (the call's site is shared except the last
            // motion's other-level one)
            void render(uint32_t raLevel, uint32_t idFive, uint32_t idOther, uint32_t raOther = 0x233BC4u)
            {
                const bool five = this->level(raLevel) == 5u;
                this->call(0x2A8608u, five ? 0x233BC4u : raOther, {this->s(), word(0x58u), word(five ? idFive : idOther), word(0u), word(2u), word(this->u32(0x6ECu))});
            }
            uint32_t linkedId() const { return static_cast<uint32_t>(this->template mem<uint16_t>(this->u32(0x6ECu) + 0x2FEu)); }
            // the two motions that follow the linked enemy's kind: wind-up (b) and the second (c)
            void kindParams(const uint32_t (&ra)[5], uint32_t a, uint32_t aEa, uint32_t c, uint32_t cRes)
            {
                const uint32_t e = linkedKind233738(linkedId());
                const uint32_t ras = e == 0x141u ? ra[0] : e == 0x142u ? ra[2] : e == 0xEAu ? ra[3] : e == 0x112u ? ra[4] : ra[1];
                params(ras, e == 0xEAu ? aEa : a, 0x12u, e == 0x112u ? cRes : c, e);
            }
            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x2337B0u);
                uint32_t a1 = this->record(0x4A4u);
                this->em().timerA() = 0x14;
                if (this->u32(0x6ECu) != 0u)
                {
                    uint32_t a2;
                    if (linkedId() == 0x368u)
                    {
                        a1 = this->record(0x498u);
                        a2 = this->record(0x49Cu);
                        if (this->level(0x2337F8u) == 5u)
                            a2 = this->record(0x4A0u);
                        this->startMotion(0x23382Cu, a1, a2, 3u, 0.0f, b);
                        this->em().timerA() = 0x14;
                        params(0x23384Cu, 0x3Cu, 0x13u, 0x3Bu, 0x111u);
                        render(0x233854u, 0x7Eu, 0x79u);
                    }
                    else if ((this->irand(0x233884u) & 1u) != 0u || this->em().stepArg() != 0u)
                    {
                        a2 = this->record(0x4A8u);
                        if (this->level(0x2338ACu) == 5u)
                            a2 = this->record(0x4A8u);
                        this->startMotion(0x2338E4u, a1, a2, 3u, 0.0f, b);
                        this->em().timerA() = 0x14;
                        if (this->em().stepArg() != 0u)
                            this->em().timerA() = 0xA;
                        constexpr uint32_t ras[5] = {0x23397Cu, 0x2339A0u, 0x2339C0u, 0x2339E4u, 0x233A04u};
                        kindParams(ras, 0x28u, 5u, 0x3Au, 0x38u);
                        render(0x233A0Cu, 0x7Fu, 0x7Au);
                    }
                    else
                    {
                        a1 = this->record(0x474u);
                        a2 = this->record(0x478u);
                        if (this->level(0x233A50u) == 5u)
                            a2 = this->record(0x478u);
                        this->startMotion(0x233A88u, a1, a2, 3u, 0.0f, b);
                        this->em().timerA() = 0x14;
                        constexpr uint32_t ras[5] = {0x233B10u, 0x233B34u, 0x233B54u, 0x233B78u, 0x233B98u};
                        kindParams(ras, 0x3Cu, 0xAu, 0x3Bu, 0x39u);
                        render(0x233BA0u, 0x80u, 0x7Bu, 0x233BE4u);
                    }
                }
                this->scaleTimerByLevel(this->level(0x233BECu), kLevelScale);
                if (this->em().stepArg() != 0u)
                    this->em().timerA() = 0xA;
                this->em().timerC() = 0;
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->call(0x262A10u, 0x233780u, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t p = this->playerPos(0x233CA0u);
                        this->turnTo(0x233CC0u, p, kTurn30);
                    }
                    const bool end = this->moveMotion(0x233CC8u);
                    this->nullSpeeds(end ? 0x233CE0u : 0x233D0Cu, end ? 0x233CECu : 0x233D18u);
                    if (end)
                    {
                        this->recover(0x233CF4u);
                        return;
                    }
                }
                this->call(0x260B30u, 0x233D20u, {this->s()});
                if (static_cast<int32_t>(this->level(0x233D2Cu)) >= 3 && this->call(0x26F1D8u, 0x233D40u, {this->s()}) == 0u && this->seq(0x10u) &&
                    this->u8(0x1864u) == 0u && this->call(0x262AA8u, 0x233D68u, {this->s()}) != 0u)
                    return;
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
//REG add<F233738>("func_00233738", 0x233738u, 0x6A0u);

        // ================================================================================================================
        // func_00233DD8: a swing with the held weapon: one of four swings (enemy 0x21C: two more), the weapon put in the swing's state
        // ================================================================================================================
        template <class Env>
        struct F233DD8 : Act<Env, 0x90u>
        {
            using B = Act<Env, 0x90u>;
            using B::B;
            struct Swing
            {
                uint32_t a, b, c;                    // StoreMotionParamsBoth's three numbers
                uint32_t record, weaponState, timer; // the motion's record offset, the weapon's state function, the turn timer
                uint32_t raParams, raLevelRec, raMotion, raLevelWeapon, raWeaponFive, raWeapon;
            };
            static constexpr Swing kSwings[4] = {
                {0x1E, 0x14, 0x3E, 0x1170, 0x1D04E8, 0x28, 0x233EDC, 0x233F08, 0x233F3C, 0x233F50, 0x233F60, 0x233F70},
                {0x1E, 0x15, 0x45, 0x1188, 0x1D0528, 0x19, 0x233F90, 0x233FBC, 0x233FF0, 0x234004, 0x234014, 0x234024},
                {0x14, 0x14, 0x3E, 0x11A8, 0x1D05A0, 0x28, 0x234044, 0x234070, 0x2340A4, 0x2340B8, 0x2340C8, 0x2340D8},
                {0x1E, 0x15, 0x45, 0x1194, 0x1D0540, 0x19, 0x2340F4, 0x234120, 0x234154, 0x234168, 0x234178, 0x234188},
            };
            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t sel = this->blend(0x233E44u);
                this->em().timerB() = 0;
                uint32_t pick = this->irand(0x233E50u) & 1u;
                if (this->em().emNo() == 0x21C)
                {
                    if (pick == 0u)
                        pick = 2u;
                    if (flt(9.0f, this->em().playerDist()) && (this->irand(0x233E90u) & 1u) != 0u)
                        pick = 3u;
                }
                const Swing &w = kSwings[pick];
                this->call(0x2609A8u, w.raParams, {this->s(), word(w.a), word(w.b), word(w.c), word(0u), word(0xF5u)}); // StoreMotionParamsBoth
                const uint32_t recA = this->record(w.record);
                uint32_t recB = this->record(w.record + 4u);
                if (this->level(w.raLevelRec) == 5u)
                    recB = this->record(w.record + 8u);
                this->startMotion(w.raMotion, recA, recB, 10u, 0.0f, sel);
                if (this->em().weapon366() != 0u)
                {
                    const bool five = this->level(w.raLevelWeapon) == 5u;
                    this->call(w.weaponState, five ? w.raWeaponFive : w.raWeapon, {word(this->em().weapon366()), word(five ? 1u : 0u)}); // reloaded after the call
                }
                this->em().timerA() = static_cast<int32_t>(w.timer);
                this->scaleTimerByLevel(this->level(0x234198u), kLevelScale);
                this->nextStepInto(); // [fr]
                this->em().timerC() = 0;
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->call(0x262A10u, 0x233E1Cu, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s1_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t p = this->playerPos(0x23423Cu);
                        this->turnTo(0x23425Cu, p, kTurn30);
                    }
                    const bool end = this->moveMotion(0x234264u);
                    this->nullSpeeds(end ? 0x23427Cu : 0x2342A8u, end ? 0x234288u : 0x2342B4u);
                    if (end)
                    {
                        this->recover(0x234290u);
                        return;
                    }
                }
                this->call(0x260B30u, 0x2342BCu, {this->s()});
                if (static_cast<int32_t>(this->level(0x2342C8u)) >= 3 && this->call(0x26F1D8u, 0x2342DCu, {this->s()}) == 0u && this->seq(0x10u) &&
                    this->u8(0x1864u) == 0u && this->call(0x262AA8u, 0x234304u, {this->s()}) != 0u)
                    return;
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
//REG add<F233DD8>("func_00233DD8", 0x233DD8u, 0x590u);

        // ================================================================================================================
        // func_00234368: the weapon user's moves toward Gene: steps 0/1 (a), 2/3 (swing, repeated), 4/5 (end), 6/7 (charge), 8/9 (the
        // special: a quarter of the starts take it)
        // ================================================================================================================
        template <class Env>
        struct F234368 : Act<Env, 0x60u>
        {
            using B = Act<Env, 0x60u>;
            using B::B;
            static constexpr float kTurn234368 = 0.09817477f; // pi / 32 (0x3DC90FDB)
            void follow(uint32_t raPlayer, uint32_t raTurn) { this->turnTo(raTurn, this->playerPos(raPlayer), kTurn234368); }
            // blend frames, the pair's motion at `offset`, then the weapon's state function (when it is set)
            void motion(uint32_t raBlend, uint32_t raMotion, uint32_t offset, uint32_t n, uint32_t state, uint32_t raState)
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(raBlend);
                this->play(raMotion, offset, n, b);
                if (const uint32_t p = this->u32(0x708u); p != 0u)
                    this->call(state, raState, {word(p)});
            }
            // the marks' sounds of the weapon: 0x13 five times, or 0xD once
            void marks(bool strong)
            {
                if (strong)
                {
                    static constexpr uint32_t ras[5] = {0x234978u, 0x234988u, 0x234998u, 0x2349A8u, 0x2349B8u};
                    for (uint32_t i = 0; i < 5u; ++i)
                        this->call(0x26BEF0u, ras[i], {this->s(), word(0x13u), word(i)}); // func_0026BEF0
                }
                else
                    this->call(0x26BEF0u, 0x2349CCu, {this->s(), word(0xDu), word(0u)});
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                if (this->em().step() == 0u && (this->irand(0x2343ACu) & 3u) == 0u)
                    this->stepInto(8u); // [fr]
                this->call(0x262A10u, 0x2343C4u, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                {
                    motion(0x2343F8u, 0x234424u, 0x2F24u, 0xAu, 0x1D05D8u, 0x234438u);
                    this->em().timerB() = 1;
                    this->nextStepInto(); // [fr]
                }
                if (step <= 1u)
                {
                    follow(0x234454u, 0x234474u);
                    if (this->moveMotion(0x23447Cu))
                        this->nextStep();
                    this->nullSpeeds(0x234750u, 0x23475Cu);
                }
                else if (step <= 3u)
                {
                    if (step == 2u)
                    {
                        this->u8(0x1864u) = uint8_t{0};
                        const uint32_t t = this->blend(0x2344A0u);
                        const uint32_t r = this->irand(0x2344A8u) & 1u;
                        this->em().stepArg() = static_cast<uint8_t>(r);
                        uint32_t lo, hi;
                        if (r == 0u)
                        {
                            const uint32_t p = this->u32(0x708u);
                            lo = this->record(0x2F4Cu);
                            hi = this->record(0x2F50u);
                            if (p != 0u)
                                this->call(0x1D0618u, 0x2344E8u, {word(p)}); // Obj1D00_SetState_7_6
                        }
                        else
                        {
                            lo = this->record(0x2F54u);
                            hi = this->record(0x2F58u);
                            const bool five = this->level(0x23450Cu) == 5u;
                            const uint32_t p = this->u32(0x708u);
                            if (five)
                                hi = this->record(0x2F5Cu);
                            if (p != 0u)
                                this->call(0x1D0658u, five ? 0x234530u : 0x234548u, {word(p), word(five ? 1u : 0u)}); // Obj1D00_SetState_7_A_a1
                        }
                        this->startMotion(0x234568u, lo, hi, 3u, 0.0f, t);
                        this->nextStepInto(); // [fr]
                    }
                    follow(0x23457Cu, 0x23459Cu);
                    if (this->moveMotion(0x2345A4u))
                    {
                        this->em().step() = flt(36.0f, this->em().playerDist()) ? uint8_t{6} : uint8_t{4};
                        if (static_cast<int32_t>(this->level(0x2345E0u)) >= 2 && (this->irand(0x2345F4u) & 1u) != 0u)
                            this->em().step() = uint8_t{2};
                    }
                    this->nullSpeeds(0x234618u, 0x234624u);
                    const uint32_t fl = this->em().seqFlags();
                    if ((fl & 3u) == 0u)
                        this->em().timerB() = 1;
                    else if (this->em().timerB() != 0)
                    {
                        this->em().timerB() = 0;
                        marks(this->em().stepArg() == 1u || (fl & 2u) != 0u);
                    }
                }
                else if (step <= 5u)
                {
                    if (step == 4u)
                    {
                        motion(0x234678u, 0x2346A4u, 0x2F2Cu, 3u, 0x1D05F8u, 0x2346B8u);
                        this->nextStepInto(); // [fr]
                    }
                    follow(0x2346CCu, 0x2346ECu);
                    if (this->moveMotion(0x2346F4u))
                    {
                        this->nullSpeeds(0x23470Cu, 0x234718u);
                        this->recover(0x234720u);
                        if (const uint32_t p = this->u32(0x708u); p != 0u)
                            this->call(0x1D05C0u, 0x234734u, {word(p)}); // Obj1D00_ClearState_7
                    }
                    else
                        this->nullSpeeds(0x234750u, 0x23475Cu);
                }
                else if (step <= 7u)
                {
                    if (step == 6u)
                    {
                        motion(0x234770u, 0x23479Cu, 0x2F9Cu, 3u, 0x1D0638u, 0x2347B0u);
                        this->em().timerA() = 1;
                        this->nextStepInto(); // [fr]
                    }
                    follow(0x2347CCu, 0x2347ECu);
                    if (this->moveMotion(0x2347F4u))
                        this->em().step() = uint8_t{4};
                    this->nullSpeeds(0x234814u, 0x234820u);
                    if (this->seq(3u) && this->em().timerA() != 0)
                    {
                        this->em().timerA() = 0;
                        this->call(0x2744E0u, 0x234848u, {this->s()});
                    }
                }
                else if (step <= 9u)
                {
                    if (step == 8u)
                    {
                        motion(0x23485Cu, 0x234888u, 0x2F40u, 0xAu, 0x1D0738u, 0x23489Cu);
                        this->em().timerB() = 1;
                        this->nextStepInto(); // [fr]
                    }
                    follow(0x2348B8u, 0x2348D8u);
                    if (this->moveMotion(0x2348E0u))
                        this->setState(0, 0x6C, 0, 0);
                    this->nullSpeeds(0x23490Cu, 0x234918u);
                    if (!this->seq(3u))
                        this->em().timerB() = 1;
                    else if (this->em().timerB() != 0)
                    {
                        this->em().timerB() = 0;
                        this->sound(0x23495Cu, 1u, 0x25u);
                        marks(this->seq(2u));
                    }
                }
            }
        };
//REG add<F234368>("func_00234368", 0x234368u, 0x690u);

        // ================================================================================================================
        // func_002349F8: the wind-up that takes (or puts back) the weapon of kind 0x362 on the motion's mark 2
        // ================================================================================================================
        template <class Env>
        struct F2349F8 : Act<Env, 0x70u>
        {
            using B = Act<Env, 0x70u>;
            using B::B;
            void start()
            {
                this->u8(0x1864u) = uint8_t{0};
                const uint32_t b = this->blend(0x234A5Cu);
                const uint32_t p1 = this->record(0x2030u);
                uint32_t p2 = this->record(0x2034u);
                if (this->level(0x234A84u) == 5u)
                    p2 = this->record(0x2038u);
                this->startMotion(0x234ABCu, p1, p2, 0xAu, 0.0f, b);
                this->em().timerA() = 0x1E;
                this->call(0x2609A8u, 0x234AE0u, {this->s(), word(0x28u), word(0x12u), word(0x3Au), word(0u), word(0x112u)}); // StoreMotionParamsBoth
                this->scaleTimerByLevel(this->level(0x234AE8u), kLevelScale);
                this->em().timerB() = 1;
                this->em().timerC() = 0;
                this->nextStepInto(); // [fr]
            }
            void run()
            {
                this->u8(0x186Au) = uint8_t{2};
                this->em().emFlags2() = this->em().emFlags2() | 0x400u;
                this->call(0x262A10u, 0x234A34u, {this->s()}); // CheckSlotsShort2FEAndSetByte1864_262A10
                const uint32_t step = this->em().step();
                if (step == 0u)
                    start();
                if (step <= 1u)
                {
                    const uint32_t left = this->exactLoad(view::cEm00Layout::timerA); // [fr] em_cd_s0_5f0
                    if (left != 0u)
                    {
                        this->em().timerA() = static_cast<int32_t>(left - 1u);
                        const uint32_t p = this->playerPos(0x234B94u);
                        this->turnTo(0x234BB4u, p, kTurn30);
                    }
                    const bool end = this->moveMotion(0x234BBCu);
                    this->nullSpeeds(end ? 0x234BD4u : 0x234C00u, end ? 0x234BE0u : 0x234C0Cu);
                    if (end)
                    {
                        this->recover(0x234BE8u);
                        return;
                    }
                }
                if (this->seq(2u))
                {
                    if (this->em().timerB() != 0)
                    {
                        this->em().timerB() = 0;
                        if (this->u32(0x6ECu) != 0u)
                            this->call(0x26B1E8u, 0x234C3Cu, {this->s()}); // ReleaseField6ECByTag564_26B1E8
                        else
                        {
                            const uint32_t h = this->call(0x26AA30u, 0x234C50u, {this->s(), word(0x362u)});
                            this->u32(0x6ECu) = h;
                            this->call(0x26AB20u, 0x234C64u, {this->s(), word(h), word(0x362u)});
                        }
                    }
                }
                else
                    this->em().timerB() = 1;
                this->em().seqFlags() = static_cast<uint16_t>(this->em().seqFlags() & 0xFFFDu);
                this->call(0x260B30u, 0x234C84u, {this->s()});
                if (static_cast<int32_t>(this->level(0x234C90u)) >= 3 && this->call(0x26F1D8u, 0x234CA4u, {this->s()}) == 0u && this->seq(0x10u) &&
                    this->u8(0x1864u) == 0u && this->call(0x262AA8u, 0x234CCCu, {this->s()}) != 0u)
                    return;
                if (this->seq(3u))
                    this->em().timerC() = 1;
                if (this->em().timerC() != 0)
                    this->em().emFlags2() = this->em().emFlags2() & 0xFFFFFBFFu;
            }
        };
//REG add<F2349F8>("func_002349F8", 0x2349F8u, 0x338u);

        template <class Env, template <class> class Fn>
        bool act(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            h.run();
            return h.leave();
        }
        // A handler that returns a value (v0)
        template <class Env, template <class> class Fn>
        bool actValue(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            ee::setS32(ctx, ee::v0, static_cast<uint32_t>(h.run()));
            return h.leave();
        }
        template <template <class> class Fn>
        void addValue(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::NativeFunction fn =
                handlerNative(name, address, size, "em_acts", true, &guest::onFiber<&actValue<RealEnv, Fn>>, &actValue<ShadowEnv, Fn>);
            fn.returns = kamite::native::NativeFunction::kReturnsV0;
            kamite::native::registerFunction(fn);
        }
        template <template <class> class Fn>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_acts", true, &guest::onFiber<&act<RealEnv, Fn>>, &act<ShadowEnv, Fn>));
        }

    }

    // Family "em_acts" (KAMITE_NATIVE_OFF=em_acts: the recompiled functions with their hooks).
    void registerActFNatives()
    {
        addValue<F20CAC8>("func_0020CAC8", 0x20CAC8u, 0x238u);
        addValue<F20CD00>("func_0020CD00", 0x20CD00u, 0x438u);
        add<F210EE8>("func_00210EE8", 0x210EE8u, 0x408u);
        add<F2112F0>("func_002112F0", 0x2112F0u, 0x918u);
        add<F212C08>("func_00212C08", 0x212C08u, 0x4C0u);
        add<F2130C8>("func_002130C8", 0x2130C8u, 0x648u);
        add<F213710>("func_00213710", 0x213710u, 0x798u);
        add<F213EA8>("func_00213EA8", 0x213EA8u, 0x3F0u);
        add<FStepMotionByEmNo>("cEm00_stepMotionByEmNo", 0x214298u, 0x538u);
        add<F2147D0>("func_002147D0", 0x2147D0u, 0x610u);
        add<F215D40>("func_00215D40", 0x215D40u, 0x338u);
        add<F216B58>("func_00216B58", 0x216B58u, 0x560u);
        add<F2170B8>("func_002170B8", 0x2170B8u, 0x258u);
        add<F217310>("func_00217310", 0x217310u, 0x250u);
        add<F21A218>("func_0021A218", 0x21A218u, 0x320u);
        add<F230F20>("cEm00_stepTurnToLinkedObject", 0x230F20u, 0x288u);
        add<F2311A8>("func_002311A8", 0x2311A8u, 0x158u);
        add<F231AC0>("func_00231AC0", 0x231AC0u, 0xA40u);
        add<F233248>("func_00233248", 0x233248u, 0x4F0u);
        add<F233738>("func_00233738", 0x233738u, 0x6A0u);
        add<F233DD8>("func_00233DD8", 0x233DD8u, 0x590u);
        add<F234368>("func_00234368", 0x234368u, 0x690u);
        add<F2349F8>("func_002349F8", 0x2349F8u, 0x338u);
    }
}
