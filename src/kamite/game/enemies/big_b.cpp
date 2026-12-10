// Mode 0 phase handlers, group B, native (family "em_phases0"; the decomp's src/cod/0021a538.c and 0021fd50.c): the enemies'
// big step machines of mode 0, one update a call, on the step byte (+0x2F6).
//   func_0021FD50: the swing / throw phases (step 0 picks the motion and effect by enemy, odd steps play it).
//   func_0021A538: the long phase (step 0 picks the action by enemy, step 1 plays it, the later steps follow).
// Frame-rate lines are marked [fr]: at k = 1 (30 FPS) they do nothing (the decomp's logic); at k > 1 they are what the fps60
// hooks of the recompiled functions did (recomp/kamite.toml): the step stores the step hold reads (stepInto) and the countdowns
// that step once a 30 FPS frame (handler.h exactLoad). A step store without a hook is a plain store.
// The motion calls (StoreMotionParams, Set_Fields, InitRenderStruct) share their jal in the original (the compiler merged the
// tails): a call's ra here is the jal it ends in, so some calls of the C have the same ra.

#include "kamite/game/enemies/enemy_handler.h"

namespace kamite::game::enemies
{
    namespace
    {
        using kamite::native::RealEnv;
        using kamite::native::ShadowEnv;

        constexpr uint32_t kFrame = 0xC0u;
        constexpr uint32_t kSave = 0x569B70u;    // D_00569B70, cCoreSave
        constexpr uint32_t kManage = 0x5864F0u;  // D_005864F0, cEmManage

        // The part of every handler here: the callees the decomp's C names
        template <class Env>
        struct Phase0 : Enemy<Env>
        {
            using E = Enemy<Env>;
            using E::call;
            using E::irand;
            using E::moveMotion;
            using E::startMotion;
            using E::turnTo;
            Phase0(Env &e, R5900Context *c) : E(e, c, kFrame) {}

            bool begin() { return this->enter(view::cEm00Layout::size, kFrame); }

            template <class T> view::Field<Env, T> f(uint32_t offset) const { return this->template field<T>(offset); }
            template <class T> view::Field<Env, T> mem(uint32_t address) const { return this->E::template mem<T>(address); }

            // ---- guest calls ----
            uint32_t getPlayer(uint32_t ra) { return call(0x2DB6B0u, ra, {}); }                  // Getplayer()
            uint32_t playerPos(uint32_t ra)                                                  // Getplayer()->pos
            {
                const uint32_t gene = getPlayer(ra);
                return this->template mem<uint32_t>(gene + 0xF0u);
            }
            int32_t gameLevel(uint32_t ra) { return static_cast<int32_t>(call(0x1FA010u, ra, {word(kSave)})); } // GAME_LEVEL()
            // StoreMotionParams_2609E0 / StoreMotionParamsBoth_2609A8 / Set_Fields_1884_1894_2609F8 (self, a, b, c, d, e)
            void storeMotionParams(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                call(0x2609E0u, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            void storeMotionParamsBoth(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                call(0x2609A8u, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            void setFields(uint32_t ra, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
            {
                call(0x2609F8u, ra, {this->s(), word(a), word(b), word(c), word(d), word(e)});
            }
            // InitRenderStruct_2A8608(self, kind, no, a, mode, follow)
            void render(uint32_t ra, uint32_t kind, uint32_t no, uint32_t a, uint32_t mode, uint32_t follow)
            {
                call(0x2A8608u, ra, {this->s(), word(kind), word(no), word(a), word(mode), word(follow)});
            }
            // Turn_dest(from, to; f12 = current, f13 = most): the turn
            float turnDest(uint32_t ra, uint32_t from, float current, uint32_t to, float most)
            {
                call(0x2DA038u, ra, {word(from), word(to)}, {current, most});
                return this->f0();
            }
            float adjustTheta(uint32_t ra, float x) // Adjust_theta
            {
                call(0x1F7D48u, ra, {}, {x});
                return this->f0();
            }
            uint32_t actorId(uint32_t obj) const { return this->template mem<uint16_t>(obj + 0x2FEu); }
            // cEm00_setState-style: the four stores that set the enemy's next action
            void setAction(uint8_t newMode, uint8_t newPhase, uint8_t arg) const
            {
                mode() = newMode;
                phase() = newPhase;
                step() = 0;
                stepArg() = arg;
            }
            view::Field<Env, uint32_t> pos() const { return f<uint32_t>(0xF0u); }
            view::Field<Env, uint32_t> pack() const { return f<uint32_t>(0x304u); } // the pack of records
            // EM_RES_SLOT(res, offset): the pack's table entry
            uint32_t slot(uint32_t res, uint32_t offset) const { return this->template mem<uint32_t>(res + offset); }
            view::Field<Env, uint8_t> mode() const { return f<uint8_t>(0x2F4u); }
            view::Field<Env, uint8_t> phase() const { return f<uint8_t>(0x2F5u); }
            view::Field<Env, uint8_t> step() const { return f<uint8_t>(0x2F6u); }
            view::Field<Env, uint8_t> stepArg() const { return f<uint8_t>(0x2F7u); }
        };

        // func_0021A538: the long phase
        template <class Env>
        struct A538 : Phase0<Env>
        {
            using P = Phase0<Env>;
            using P::P;
            using P::getPlayer;
            using P::playerPos;
            using P::gameLevel;
            using P::storeMotionParams;
            using P::storeMotionParamsBoth;
            using P::setFields;
            using P::render;
            using P::turnDest;
            using P::adjustTheta;
            using P::actorId;
            using P::setAction;
            using P::step;
            using P::stepArg;
            using P::pack;
            using P::pos;
            using P::slot;
            using P::phase;
            using P::mode;
            using P::call;
            using P::irand;
            using P::moveMotion;
            using P::startMotion;
            using P::turnTo;
            using P::record;
            using P::exactLoad;
            using P::stepInto;
            using P::nextStepInto;
            using P::leave;
            using P::begin;

            view::Field<Env, float> rotY() const { return this->template f<float>(0x104u); }
            view::Field<Env, float> nullSpeedZ() const { return this->template f<float>(0x338u); }
            view::Field<Env, uint16_t> seqFlags() const { return this->template f<uint16_t>(0x3ACu); }
            view::Field<Env, int32_t> emNo() const { return this->template f<int32_t>(0x564u); }
            view::Field<Env, float> speedRate() const { return this->template f<float>(0x5A8u); }
            view::Field<Env, int32_t> timerA() const { return this->template f<int32_t>(0x5F0u); }
            view::Field<Env, int32_t> timerB() const { return this->template f<int32_t>(0x5F4u); }
            view::Field<Env, int32_t> timerC() const { return this->template f<int32_t>(0x5FCu); }
            view::Field<Env, float> timer() const { return this->template f<float>(0x600u); }
            view::Field<Env, float> timer2() const { return this->template f<float>(0x604u); }
            view::Field<Env, float> timer3() const { return this->template f<float>(0x608u); }
            view::Field<Env, float> unk60C() const { return this->template f<float>(0x60Cu); }
            view::Field<Env, float> playerDist() const { return this->template f<float>(0x618u); }
            view::Field<Env, uint32_t> weapon366() const { return this->template f<uint32_t>(0x6F0u); }
            view::Field<Env, uint32_t> weapon36D() const { return this->template f<uint32_t>(0x6F4u); }
            view::Field<Env, int32_t> fx4() const { return this->template f<int32_t>(0x700u); }
            view::Field<Env, uint32_t> weapon375() const { return this->template f<uint32_t>(0x704u); }
            view::Field<Env, int32_t> fx6() const { return this->template f<int32_t>(0x708u); }
            view::Field<Env, uint32_t> weapon369() const { return this->template f<uint32_t>(0x734u); }
            view::Field<Env, uint32_t> unk744() const { return this->template f<uint32_t>(0x744u); }
            view::Field<Env, float> unk760() const { return this->template f<float>(0x760u); }
            view::Field<Env, int32_t> emFlags() const { return this->template f<int32_t>(0x16D0u); }
            view::Field<Env, uint32_t> emFlags2() const { return this->template f<uint32_t>(0x16D4u); }
            view::Field<Env, float> idleTimer() const { return this->template f<float>(0x16E4u); }
            view::Field<Env, float> unk1770() const { return this->template f<float>(0x1770u); }
            view::Field<Env, uint8_t> unk17C3() const { return this->template f<uint8_t>(0x17C3u); }
            view::Field<Env, float> unk17D4() const { return this->template f<float>(0x17D4u); }
            view::Field<Env, uint8_t> unk1864() const { return this->template f<uint8_t>(0x1864u); }
            view::Field<Env, uint8_t> unk1865() const { return this->template f<uint8_t>(0x1865u); }
            view::Field<Env, uint8_t> unk186A() const { return this->template f<uint8_t>(0x186Au); }
            view::Field<Env, uint8_t> unk186B() const { return this->template f<uint8_t>(0x186Bu); }

            void run()
            {
                uint32_t genePos = 0;
                int32_t var_t0 = 0;
                int32_t var_t1 = 0;
                int32_t var_a1_5 = 0;
                int32_t var_s5 = 0;
                float temp_f0 = 0.0f;
                float temp_f1 = 0.0f;
                float temp_f1_2 = 0.0f;
                float temp_f1_3 = 0.0f;
                float turnScale = 0.0f;
                int32_t fx1 = 0;
                int32_t fx2 = 0;
                uint32_t child4 = 0;
                uint32_t child5 = 0;
                uint32_t child6 = 0;
                uint32_t child7 = 0;
                uint32_t child8 = 0;
                uint32_t child9 = 0;
                int32_t temp_a1_150 = 0;
                int32_t fx3 = 0;
                int32_t temp_a2_2 = 0;
                uint32_t from = 0;
                int32_t emNo1 = 0;
                int32_t level = 0;
                int32_t temp_v0_168 = 0;
                int32_t emNo2 = 0;
                uint16_t motSel = 0;
                int32_t emNo3 = 0;
                int32_t temp_v1_100 = 0;
                int32_t emNo4 = 0;
                int32_t emNo5 = 0;
                uint32_t roll1 = 0;
                uint32_t roll2 = 0;
                uint32_t roll3 = 0;
                uint32_t roll4 = 0;
                uint32_t roll5 = 0;
                int32_t roll6 = 0;
                uint32_t roll7 = 0;
                int32_t roll8 = 0;
                uint32_t roll9 = 0;
                uint32_t slot1 = 0;
                int32_t var_s0 = 0;
                int32_t var_s6 = 0;
                uint32_t slot2 = 0;
                uint32_t slot3 = 0;
                uint32_t slot4 = 0;
                uint16_t temp_v1_103 = 0;
                uint32_t temp_a0_10 = 0;
                uint32_t temp_a0_3 = 0;
                uint32_t slot5 = 0;
                uint32_t slot6 = 0;
                uint32_t slot7 = 0;
                uint32_t slot8 = 0;
                uint32_t slot9 = 0;
                uint32_t slot10 = 0;
                uint32_t slot11 = 0;
                uint32_t slot12 = 0;
                uint32_t slot13 = 0;
                uint32_t slot14 = 0;
                uint32_t slot15 = 0;
                uint32_t slot16 = 0;
                uint32_t slot17 = 0;
                uint32_t slot18 = 0;
                uint32_t slot19 = 0;
                uint32_t slot20 = 0;
                uint32_t slot21 = 0;
                uint32_t slot22 = 0;
                uint32_t pick1 = 0;
                uint32_t pick2 = 0;
                uint32_t pick3 = 0;
                uint32_t pick4 = 0;
                uint32_t pick5 = 0;
                uint32_t pick6 = 0;
                uint32_t pick7 = 0;
                uint32_t pick8 = 0;
                uint32_t pick9 = 0;
                uint32_t pick10 = 0;
                uint32_t pick11 = 0;
                uint32_t temp_hi_5 = 0;
                uint32_t pick12 = 0;
                uint32_t pick13 = 0;
                uint32_t pick14 = 0;
                uint32_t pick15 = 0;
                uint32_t pick16 = 0;
                uint32_t temp_v0_63 = 0;
                uint32_t slot23 = 0;
                uint32_t slot24 = 0;
                uint32_t slot25 = 0;
                uint32_t var_s0_3 = 0;
                uint8_t temp_v0 = 0;
                uint32_t player = 0;
                uint32_t res22 = 0;
                uint32_t res24 = 0;
                uint32_t res25 = 0;
                uint32_t res26 = 0;
                uint32_t res28 = 0;
                uint32_t res35 = 0;
                uint32_t res37 = 0;
                uint32_t res40 = 0;
                uint32_t res48 = 0;
                uint32_t res49 = 0;
                uint32_t res50 = 0;
                uint32_t res51 = 0;
                uint32_t res52 = 0;
                uint32_t res70 = 0;
                uint32_t res77 = 0;
                uint32_t res78 = 0;
                uint32_t res84 = 0;
                uint32_t res107 = 0;
                uint32_t res138 = 0;
                uint32_t res175 = 0;
                uint32_t res178 = 0;
                uint32_t res180 = 0;
                uint32_t res182 = 0;
                uint32_t res184 = 0;
                uint32_t res189 = 0;
                uint32_t res191 = 0;
                uint32_t res193 = 0;
                uint32_t res197 = 0;
                uint32_t res199 = 0;
                uint32_t res225 = 0;
                uint32_t res229 = 0;
                uint32_t motB = 0;
                uint32_t motA = 0;

                var_s5 = 1;
                var_s6 = 0x4E2;
                player = getPlayer(0x21A578u);
                unk186A() = 2u;
                emFlags2() = emFlags2() | 0x400;
                var_t0 = 0;
                call(0x262A10u, 0x21A59Cu, {this->s()});
                var_t1 = 0;
                if (emNo() == 0x23B)
                {
                    idleTimer() = 60.0f;
                }
                temp_v0 = static_cast<uint8_t>(step());
                switch (temp_v0)
                {
                case 0:
                    unk1864() = 0u;
                    motSel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x21A5E4u, {this->s()})));
                    timerB() = 0;
                    timerC() = 0;
                    timerA() = 0xF;
                    timer3() = 1.0f;
                    storeMotionParamsBoth(0x21A620u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                    emNo3 = emNo();
                    timer2() = 0.0f;
                    unk60C() = 0;
                    switch (emNo3)
                    {
                    default:
                        switch (gameLevel(0x21A668u))
                        {
                        case 1:
                        default:
                            storeMotionParamsBoth(0x21A69Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            if ((irand(0x21A6A4u) & 1) != 0)
                            {
                                {
                                    motA = record(0x1AC);
                                    motB = record(0x1B0);
                                }
                                if (gameLevel(0x21A7D4u) == 5)
                                {
                                    motB = record(0x1B4);
                                }
                            }
                            else
                            {
                                {
                                    motA = record(0x150);
                                    motB = record(0x154);
                                }
                                if (gameLevel(0x21A6D4u) == 5)
                                {
                                    motB = record(0x158);
                                }
                            }
                            break;
                        case 2:
                        case 3:
                        case 4:
                        case 5:
                            storeMotionParamsBoth(0x21A704u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            switch (irand(0x21A70Cu) % 3u)
                            {
                            default:
                            case 0:
                                storeMotionParamsBoth(0x21A754u, 0xF, 0, 0x37, 0xFFFFFFFFu, 0);
                                {
                                    motA = record(0x12C);
                                    motB = record(0x130);
                                }
                                if (gameLevel(0x21A770u) == 5)
                                {
                                    motB = record(0x134);
                                }
                                break;
                            case 1:
                                {
                                    motA = record(0x150);
                                    motB = record(0x154);
                                }
                                if (gameLevel(0x21A7A0u) == 5)
                                {
                                    motB = record(0x158);
                                }
                                break;
                            case 2:
                                {
                                    motA = record(0x1AC);
                                    motB = record(0x1B0);
                                }
                                if (gameLevel(0x21A7D4u) == 5)
                                {
                                    motB = record(0x1B4);
                                }
                                break;
                            }
                            break;
                        }
                        if ((emNo() == 0x214) && (irand(0x21A804u) & 1) != 0)
                        {
                            storeMotionParamsBoth(0x21A828u, 0x14, 0x11, 0x4E, 0xFFFFFFFFu, 0);
                            motA = record(0x1B18);
                            motB = record(0x1B1C);
                            if (gameLevel(0x21A848u) == 5)
                            {
                                motB = record(0x1B20);
                            }
                        }
                        if ((irand(0x21A868u) & 1) != 0)
                        {
                            emNo1 = emNo();
                            timerA() = 0x1E;
                            temp_a0_10 = emNo1 - 0x200;
                            if (temp_a0_10 < 0x3Bu)
                            {
                                switch (emNo1)
                                {
                                case 0x200:
                                case 0x227:
                                    if (unk186B() >= 5)
                                    {
                                        storeMotionParamsBoth(0x21A8D0u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                        motA = record(0x21C);
                                        motB = record(0x220);
                                        if (gameLevel(0x21A8F0u) == 5)
                                        {
                                            {
                                                motB = record(0x224);
                                            }
                                        }
                                    }
                                    break;
                                case 0x201:
                                case 0x228:
                                    storeMotionParamsBoth(0x21A924u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                    motA = record(0x22C);
                                    motB = record(0x230);
                                    if (gameLevel(0x21A94Cu) == 5)
                                    {
                                        motB = record(0x234);
                                    }
                                    if ((unk186B() >= 5) && (call(0x31CEF8u, 0x21A978u, {}) & 1) != 0)
                                    {
                                        if ((irand(0x21A98Cu) & 1) != 0)
                                        {
                                            storeMotionParamsBoth(0x21A9B0u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                            motA = record(0x21C);
                                            motB = record(0x220);
                                            if (gameLevel(0x21A9CCu) == 5)
                                            {
                                                {
                                                    motB = record(0x224);
                                                }
                                            }
                                        }
                                        else
                                        {
                                            storeMotionParamsBoth(0x21A9F8u, 0x14, 7, 0x37, 0xFFFFFFFFu, 0);
                                            motA = record(0x1FC);
                                            motB = record(0x200);
                                            if (gameLevel(0x21AA14u) == 5)
                                            {
                                                {
                                                    motB = record(0x204);
                                                }
                                            }
                                        }
                                    }
                                    break;
                                case 0x204:
                                case 0x23A:
                                    pick8 = irand(0x21AA30u) % 5u;
                                    switch (pick8)
                                    {
                                    default:
                                    case 0:
                                        storeMotionParamsBoth(0x21AA84u, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                                        motA = record(0x1DC);
                                        motB = record(0x1E0);
                                        if (gameLevel(0x21AAA4u) == 5)
                                        {
                                            {
                                                motB = record(0x1E4);
                                            }
                                        }
                                        break;
                                    case 1:
                                        storeMotionParamsBoth(0x21AAD8u, 0x14, 7, 0x37, 0xFFFFFFFFu, 0);
                                        motA = record(0x1FC);
                                        motB = record(0x200);
                                        if (gameLevel(0x21AAF8u) == 5)
                                        {
                                            {
                                                motB = record(0x204);
                                            }
                                        }
                                        break;
                                    case 2:
                                        storeMotionParamsBoth(0x21AB2Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                        motA = record(0x20C);
                                        motB = record(0x210);
                                        if (gameLevel(0x21AB4Cu) == 5)
                                        {
                                            {
                                                motB = record(0x214);
                                            }
                                        }
                                        break;
                                    case 3:
                                        storeMotionParamsBoth(0x21AB80u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                        motA = record(0x21C);
                                        motB = record(0x220);
                                        if (gameLevel(0x21ABA0u) == 5)
                                        {
                                            {
                                                motB = record(0x224);
                                            }
                                        }
                                        break;
                                    case 4:
                                        storeMotionParamsBoth(0x21ABD4u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                        motA = record(0x22C);
                                        motB = record(0x230);
                                        if (gameLevel(0x21ABF4u) == 5)
                                        {
                                            {
                                                motB = record(0x234);
                                            }
                                        }
                                        break;
                                    }
                                    break;
                                }
                            }
                        }
                        if (flt(2.89f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21AC48u, 0x14, 1, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x144);
                            motB = record(0x148);
                            if (gameLevel(0x21AC68u) == 5)
                            {
                                motB = record(0x14C);
                            }
                        }
                        if (flt(4.0f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21ACB8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            if ((irand(0x21ACC0u) & 1) != 0)
                            {
                                motA = record(0x18C);
                                motB = record(0x190);
                                if (gameLevel(0x21ACE8u) == 5)
                                {
                                    motB = record(0x194);
                                }
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21AD20u, 0xF, 0, 0x37, 0xFFFFFFFFu, 0);
                                motA = record(0x19C);
                                motB = record(0x1A0);
                                if (gameLevel(0x21AD40u) == 5)
                                {
                                    motB = record(0x1A4);
                                }
                                timerB() = 1;
                            }
                            temp_v1_100 = emNo();
                            switch (temp_v1_100)
                            {
                            case 0x227:
                                if ((irand(0x21AD88u) & 1) != 0)
                                {
                                    motA = record(0x6B8);
                                    motB = record(0x6C0);
                                    storeMotionParamsBoth(0x21ADC0u, 0x28, 0, 0x3F, 0xFFFFFFFFu, 0);
                                    timerA() = 0x32;
                                    timer3() = 2.0f;
                                }
                                break;
                            case 0x228:
                                temp_v1_100 = 0;
                                break;
                            case 0x229:
                            default:
                                break;
                            }
                        }
                        else
                        {
                        }
                        break;
                    case 0x23B:
                        storeMotionParamsBoth(0x21ADF4u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if ((irand(0x21ADFCu) & 1) != 0)
                        {
                            {
                                motA = record(0x1AC);
                                motB = record(0x1B0);
                            }
                        }
                        else
                        {
                            {
                                motA = record(0x150);
                                motB = record(0x154);
                            }
                        }
                        if (flt(2.89f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21AE60u, 0x14, 1, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x144);
                            motB = record(0x148);
                        }
                        if (flt(4.0f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21AEACu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            if ((irand(0x21AEB4u) & 1) != 0)
                            {
                                res138 = pack();
                                slot3 = slot(res138, 0x18C);
                                slot23 = slot(res138, 0x190);
                                motA = slot3 + res138;
                                motB = slot23 + res138;
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21AEE8u, 0xF, 0, 0x37, 0xFFFFFFFFu, 0);
                                motA = record(0x19C);
                                motB = record(0x1A0);
                                timerB() = 1;
                            }
                        }
                        break;
                    case 0x204:
                        timerA() = 0x1E;
                        pick1 = irand(0x21AF14u) % 5u;
                        switch (pick1)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21AF68u, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1DC);
                            motB = record(0x1E4);
                            if (gameLevel(0x21AF88u) == 5)
                            {
                                {
                                    motB = record(0x1E4);
                                }
                            }
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21AFBCu, 0x14, 7, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1FC);
                            motB = record(0x204);
                            if (gameLevel(0x21AFDCu) == 5)
                            {
                                {
                                    motB = record(0x204);
                                }
                            }
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21B010u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x20C);
                            motB = record(0x214);
                            if (gameLevel(0x21B030u) == 5)
                            {
                                {
                                    motB = record(0x214);
                                }
                            }
                            break;
                        case 3:
                            storeMotionParamsBoth(0x21B064u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x21C);
                            motB = record(0x224);
                            if (gameLevel(0x21B084u) == 5)
                            {
                                {
                                    motB = record(0x224);
                                }
                            }
                            break;
                        case 4:
                            storeMotionParamsBoth(0x21B0B8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x22C);
                            motB = record(0x234);
                            if (gameLevel(0x21B0D8u) == 5)
                            {
                                {
                                    motB = record(0x234);
                                }
                            }
                            break;
                        }
                        if (flt(4.0f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21B128u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            if ((irand(0x21B130u) & 1) != 0)
                            {
                                motA = record(0x18C);
                                motB = record(0x194);
                                if (gameLevel(0x21B158u) == 5)
                                {
                                    motB = record(0x194);
                                }
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21B190u, 0xF, 0, 0x37, 0xFFFFFFFFu, 0);
                                motA = record(0x19C);
                                motB = record(0x1A4);
                                if (gameLevel(0x21B1B0u) == 5)
                                {
                                    {
                                        motB = record(0x1A4);
                                    }
                                }
                                timerB() = 1;
                            }
                        }
                        break;
                    case 0x202:
                    case 0x203:
                    case 0x216:
                        storeMotionParamsBoth(0x21B1E4u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 2.89f))
                        {
                            pick9 = irand(0x21B210u) % 3u;
                            switch (pick9)
                            {
                            default:
                            case 0:
                                if (gameLevel(0x21B250u) >= 2)
                                {
                                    storeMotionParamsBoth(0x21B274u, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                                    res77 = pack();
                                    slot25 = slot(res77, 0x6F8);
                                    motA = record(0x6F4);
                                    motB = slot25 + res77;
                                    if (gameLevel(0x21B644u) == 5)
                                    {
                                        motB = record(0x6FC);
                                    }
                                    break;
                                }
                                else
                                {
                                    storeMotionParamsBoth(0x21B2A8u, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                                    res78 = pack();
                                    slot24 = slot(res78, 0x6A8);
                                    motA = record(0x6A4);
                                    motB = slot24 + res78;
                                    if (gameLevel(0x21B300u) == 5)
                                    {
                                        motB = record(0x6AC);
                                    }
                                    break;
                                }
                                break;
                            case 1:
                                storeMotionParamsBoth(0x21B2DCu, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                                res70 = pack();
                                slot24 = slot(res70, 0x6A4);
                                motB = record(0x6A8);
                                motA = slot24 + res70;
                                if (gameLevel(0x21B300u) == 5)
                                {
                                    motB = record(0x6AC);
                                }
                                break;
                            case 2:
                                storeMotionParamsBoth(0x21B334u, 0x3C, 2, 0x3E, 0xFFFFFFFFu, 0);
                                timerA() = 0x32;
                                motA = record(0x6B0);
                                motB = record(0x6B4);
                                break;
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21B36Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            pick10 = irand(0x21B374u) % 3u;
                            switch (pick10)
                            {
                            case 2:
                                switch (gameLevel(0x21B3B0u))
                                {
                                case 1:
                                default:
                                block_125:
                                    storeMotionParamsBoth(0x21B3ECu, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                                    motA = record(0x69C);
                                    motB = record(0x6A0);
                                    timerA() = 0x32;
                                    break;
                                case 2:
                                case 3:
                                case 4:
                                case 5:
                                    storeMotionParamsBoth(0x21B424u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                    motA = record(0x6DC);
                                    motB = record(0x6E0);
                                    if (gameLevel(0x21B440u) == 5)
                                    {
                                        motB = record(0x6E4);
                                    }
                                    timerA() = 0xF;
                                    break;
                                }
                                break;
                            default:
                            case 0:
                            case 1:
                                goto block_125;
                            }
                            if (emNo() == 0x216)
                            {
                                if ((irand(0x21B478u) & 1) != 0)
                                {
                                    motA = record(0x6D0);
                                    motB = record(0x6D4);
                                    if (gameLevel(0x21B4A0u) == 5)
                                    {
                                        motB = record(0x6D8);
                                    }
                                    storeMotionParamsBoth(0x21B4D0u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                    timerA() = 0x8C;
                                }
                            }
                        }
                        break;
                    case 0x229:
                        storeMotionParamsBoth(0x21B4F8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 2.89f))
                        {
                            if (!(irand(0x21B524u) & 1))
                            {
                                goto block_142;
                            }
                            storeMotionParamsBoth(0x21B548u, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x730);
                            motB = record(0x734);
                            if (gameLevel(0x21B568u) == 5)
                            {
                                motB = record(0x738);
                            }
                        }
                        else
                        {
                            if (!(irand(0x21B58Cu) & 1))
                            {
                                goto block_147;
                            }
                            storeMotionParamsBoth(0x21B5B0u, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                            {
                                motA = record(0x69C);
                                motB = record(0x6A0);
                            }
                            timerA() = 0x32;
                            break;
                        }
                        break;
                    case 0x22A:
                    case 0x24B:
                        storeMotionParamsBoth(0x21B5E0u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 2.89f))
                        {
                        block_142:
                            storeMotionParamsBoth(0x21B620u, 0x14, 2, 0x37, 0xFFFFFFFFu, 0);
                            res84 = pack();
                            slot25 = slot(res84, 0x6F4);
                            motB = record(0x6F8);
                            motA = slot25 + res84;
                            if (gameLevel(0x21B644u) == 5)
                            {
                                motB = record(0x6FC);
                            }
                        }
                        else
                        {
                            if (!(irand(0x21B668u) & 1))
                            {
                                goto block_147;
                            }
                            storeMotionParamsBoth(0x21B68Cu, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                            {
                                motA = record(0x69C);
                                motB = record(0x6A0);
                            }
                            timerA() = 0x32;
                            break;
                        block_147:
                            storeMotionParamsBoth(0x21B6BCu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x6DC);
                            motB = record(0x6E0);
                            if (gameLevel(0x21B6DCu) == 5)
                            {
                                motB = record(0x6E4);
                            }
                            timerA() = 0xF;
                            break;
                        }
                        break;
                    case 0x213:
                    case 0x217:
                        storeMotionParamsBoth(0x21B714u, 0x14, 2, 0x3E, 0xFFFFFFFFu, 0);
                        motA = record(0x2F60);
                        motB = record(0x2F64);
                        if (gameLevel(0x21B734u) == 5)
                        {
                            fx2 = fx6();
                            motB = record(0x2F68);
                            if (fx2 != 0)
                            {
                                call(0x1D0678u, 0x21B758u, {word(fx2), word(1)});
                            }
                        }
                        else
                        {
                            fx2 = fx6();
                            if (fx2 != 0)
                            {
                                call(0x1D0678u, 0x21B770u, {word(fx2), word(0)});
                            }
                        }
                        break;
                    case 0x242:
                        if (!(irand(0x21B780u) & 1))
                        {
                            goto block_172;
                        }
                        storeMotionParamsBoth(0x21B7A4u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        motA = record(0x3604);
                        motB = record(0x3608);
                        if (gameLevel(0x21B7C4u) == 5)
                        {
                            motB = record(0x360C);
                        }
                        timerA() = 0x37;
                        break;
                    case 0x243:
                        if ((irand(0x21B7E4u) & 1) != 0)
                        {
                            storeMotionParamsBoth(0x21B808u, 0x28, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x3678);
                            motB = record(0x367C);
                            if (gameLevel(0x21B828u) == 5)
                            {
                                motB = record(0x3680);
                            }
                            timerA() = 0x20;
                        }
                        else if ((irand(0x21B854u) & 1) != 0)
                        {
                            storeMotionParamsBoth(0x21B878u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x3604);
                            motB = record(0x3608);
                            if (gameLevel(0x21B898u) == 5)
                            {
                                motB = record(0x360C);
                            }
                            timerA() = 0x37;
                        }
                        else
                        {
                            goto block_172;
                        }
                        break;
                    case 0x244:
                        if ((irand(0x21B8B8u) & 1) != 0)
                        {
                            storeMotionParams(0x21B8DCu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21B8FCu, 0x14, 2, 0x4E, 0xFFFFFFFFu, 0);
                            motA = record(0x3684);
                            motB = record(0x3688);
                            if (gameLevel(0x21B918u) == 5)
                            {
                                {
                                    motB = record(0x368C);
                                }
                            }
                            timerA() = 0x3C;
                        }
                        else if ((irand(0x21B938u) & 1) != 0)
                        {
                            storeMotionParamsBoth(0x21B95Cu, 0x28, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x366C);
                            motB = record(0x3670);
                            if (gameLevel(0x21B97Cu) == 5)
                            {
                                motB = record(0x3674);
                            }
                            timerA() = 0x37;
                        }
                        else
                        {
                        block_172:
                            setFields(0x21B9BCu, 0x1E, 2, 0x3E, 0xFFFFFFFFu, 0);
                            storeMotionParams(0x21B9DCu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x365C);
                            motB = record(0x3660);
                            if (gameLevel(0x21B9F8u) == 5)
                            {
                                motB = record(0x3664);
                            }
                            timerA() = 0x50;
                        }
                        break;
                    case 0x21A:
                    case 0x21C:
                    case 0x21D:
                    case 0x21E:
                    case 0x22C:
                    case 0x22E:
                    case 0x22F:
                    case 0x248:
                    case 0x249:
                    case 0x24C:
                    case 0x24E:
                    case 0x25A:
                        if (!(irand(0x21BA24u) & 3) && (weapon366() == 0))
                        {
                            storeMotionParamsBoth(0x21BA54u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1134);
                            motB = record(0x1138);
                            if (gameLevel(0x21BA74u) == 5)
                            {
                                motB = record(0x113C);
                            }
                            timerA() = 0xF;
                            break;
                        }
                        var_s0 = 1;
                        pick11 = irand(0x21BA98u) % 3u;
                        switch (pick11)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21BAE0u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x114C);
                            motB = record(0x1150);
                            if (gameLevel(0x21BB00u) == 5)
                            {
                                {
                                    motB = record(0x1154);
                                }
                            }
                            timerB() = var_s0;
                            timerA() = 0x32;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21BB30u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1158);
                            motB = record(0x115C);
                            if (gameLevel(0x21BB50u) == 5)
                            {
                                {
                                    motB = record(0x1160);
                                }
                            }
                            timerB() = var_s0;
                            timerA() = 0x32;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21BB7Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1164);
                            motB = record(0x1168);
                            if (gameLevel(0x21BB9Cu) == 5)
                            {
                                {
                                    motB = record(0x116C);
                                }
                            }
                            timerB() = var_s0;
                            timerA() = 0x32;
                            break;
                        }
                        break;
                    case 0x21B:
                    case 0x22D:
                        if ((irand(0x21BBBCu) & 1) != 0 && (weapon366() == 0))
                        {
                            storeMotionParamsBoth(0x21BBECu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1504);
                            motB = record(0x1508);
                            if (gameLevel(0x21BC0Cu) == 5)
                            {
                                {
                                    motB = record(0x150C);
                                }
                            }
                            timerA() = 0x1E;
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21BC3Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x114C);
                            motB = record(0x1150);
                            if (gameLevel(0x21BC5Cu) == 5)
                            {
                                {
                                    motB = record(0x1154);
                                }
                            }
                            timerB() = 1;
                            timerA() = 0x32;
                        }
                        break;
                    case 0x225:
                    case 0x24D:
                        roll1 = irand(0x21BC7Cu) & 3;
                        switch (roll1)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21BCC0u, 0x14, 0, 0x37, 0, 0xF0);
                            motA = record(0x3CC8);
                            motB = record(0x3CCC);
                            if (gameLevel(0x21BCE0u) == 5)
                            {
                                motB = record(0x3CD0);
                            }
                            timerA() = 0x23;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21BD1Cu, 0x14, 0, 0x37, 0, 0xF0);
                            motA = record(0x3CD4);
                            motB = record(0x3CD8);
                            if (gameLevel(0x21BD3Cu) == 5)
                            {
                                {
                                    motB = record(0x3CDC);
                                }
                            }
                            timerA() = 0x3C;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21BD6Cu, 0x14, 0, 0x3E, 0, 0xF0);
                            motA = record(0x3D10);
                            motB = record(0x3D14);
                            if (gameLevel(0x21BD8Cu) == 5)
                            {
                                {
                                    motB = record(0x3D18);
                                }
                            }
                            timerA() = 0x14;
                            break;
                        case 3:
                            storeMotionParams(0x21BDB8u, 0x14, 0, 0x37, 0, 0xF0);
                            setFields(0x21BDD8u, 0x14, 0, 0x3E, 0, 0xF0);
                            motA = record(0x3D1C);
                            motB = record(0x3D20);
                            if (gameLevel(0x21BDF4u) == 5)
                            {
                                {
                                    motB = record(0x3D24);
                                }
                            }
                            timerA() = 0x14;
                            break;
                        }
                        break;
                    case 0x252:
                        roll2 = irand(0x21BE14u) & 3;
                        switch (roll2)
                        {
                        default:
                        case 0:
                            var_t1 = static_cast<int32_t>(weapon369());
                            storeMotionParams(0x21BE60u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21BE80u, 0x14, 0, 0x3E, 0xFFFFFFFFu, 0);
                            var_s6 = 0xAA;
                            var_t0 = 2;
                            var_s5 = 0xD;
                            motA = record(0x2534);
                            motB = record(0x2538);
                            if (gameLevel(0x21BEACu) == 5)
                            {
                                var_s5 = 0xE;
                                {
                                    motB = record(0x253C);
                                }
                            }
                            timerA() = 0x32;
                            break;
                        case 1:
                            var_t1 = static_cast<int32_t>(weapon369());
                            storeMotionParams(0x21BEE8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21BF08u, 0x14, 0, 0x3E, 0xFFFFFFFFu, 0);
                            var_s6 = 0xAA;
                            var_t0 = 2;
                            var_s5 = 0xF;
                            motA = record(0x2540);
                            motB = record(0x2544);
                            if (gameLevel(0x21BF34u) == 5)
                            {
                                var_s5 = 0x10;
                                {
                                    motB = record(0x2548);
                                }
                            }
                            timerA() = 0x32;
                            break;
                        case 2:
                            storeMotionParams(0x21BF6Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21BF8Cu, 0x14, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2570);
                            motB = record(0x2574);
                            if (gameLevel(0x21BFA8u) == 5)
                            {
                                {
                                    motB = record(0x2578);
                                }
                            }
                            timerA() = 0x32;
                            break;
                        case 3:
                            storeMotionParams(0x21BFD8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21BFF8u, 0x14, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2564);
                            motB = record(0x2568);
                            if (gameLevel(0x21C014u) == 5)
                            {
                                {
                                    motB = record(0x256C);
                                }
                            }
                            timerA() = 0x32;
                            break;
                        }
                        if (call(0x12C530u, 0x21C03Cu, {word(player)}) != 0)
                        {
                            if ((irand(0x21C04Cu) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21C070u, 5, 3, 0x37, 0xFFFFFFFFu, 0);
                                res107 = pack();
                                var_a1_5 = 0x32;
                                slot1 = slot(res107, 0x257C);
                                slot4 = slot(res107, 0x2580);
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21C09Cu, 5, 3, 0x37, 0xFFFFFFFFu, 0);
                                res107 = pack();
                                var_a1_5 = 0x32;
                                slot1 = slot(res107, 0x2584);
                                slot4 = slot(res107, 0x2588);
                            }
                            timerA() = var_a1_5;
                            motB = slot4 + res107;
                            motA = slot1 + res107;
                            timerB() = 0;
                        }
                        break;
                    case 0x207:
                        if ((irand(0x21C0C8u) & 3) != 0)
                        {
                            storeMotionParamsBoth(0x21C0ECu, 0x14, 8, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1610);
                            motB = record(0x1614);
                            if (gameLevel(0x21C10Cu) == 5)
                            {
                                {
                                    motB = record(0x1618);
                                }
                            }
                            timerA() = 0x3C;
                            break;
                        }
                    case 0x205:
                        storeMotionParamsBoth(0x21C140u, 0x14, 0, 0x37, 0, 0xFF);
                        {
                            motA = record(0x15DC);
                            motB = record(0x15E0);
                        }
                        timerA() = 0xF;
                        break;
                    case 0x241:
                        pick16 = irand(0x21C168u) % 3u;
                        if (call(0x12C4F0u, 0x21C188u, {word(player)}) != 0)
                        {
                            temp_a0_3 = 2u;
                        }
                        else
                        {
                            temp_a0_3 = pick16;
                        }
                        switch (temp_a0_3)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21C1C8u, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x3A40);
                            motB = record(0x3A44);
                            if (gameLevel(0x21C1E8u) == 5)
                            {
                                {
                                    motB = record(0x3A48);
                                }
                            }
                            timerA() = 0x19;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21C218u, 0x14, 0, 0x3C, 0xFFFFFFFFu, 0);
                            motA = record(0x3A4C);
                            motB = record(0x3A50);
                            if (gameLevel(0x21C238u) == 5)
                            {
                                {
                                    motB = record(0x3A54);
                                }
                            }
                            timerA() = 0x14;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21C26Cu, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x3A58);
                            motB = record(0x3A5C);
                            if (gameLevel(0x21C28Cu) == 5)
                            {
                                {
                                    motB = record(0x3A60);
                                }
                            }
                            timerA() = 0x14;
                            break;
                        }
                        break;
                    case 0x224:
                        if (stepArg() == 0)
                        {
                            if ((irand(0x21C2B8u) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21C2DCu, 0x28, 0, 0x37, 0, 0xFF);
                                motA = record(0x18C4);
                                motB = record(0x18C8);
                                if (gameLevel(0x21C2FCu) == 5)
                                {
                                    {
                                        motB = record(0x18CC);
                                    }
                                }
                                timerA() = 0x14;
                                break;
                            }
                            storeMotionParamsBoth(0x21C330u, 0x14, 8, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x1610);
                            motB = record(0x1614);
                            if (gameLevel(0x21C350u) == 5)
                            {
                                {
                                    motB = record(0x1618);
                                }
                            }
                            timerA() = 0x3C;
                            break;
                        }
                        storeMotionParamsBoth(0x21C380u, 0x28, 0, 0x37, 0, 0xFF);
                        motA = record(0x18D0);
                        motB = record(0x18D4);
                        if (gameLevel(0x21C3A0u) == 5)
                        {
                            {
                                motB = record(0x18D8);
                            }
                        }
                        timerA() = 0x14;
                        break;
                    case 0x206:
                        if (flt(playerDist(), 4.0f))
                        {
                            if ((irand(0x21C3E0u) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21C404u, 0x14, 0, 0x37, 0, 0xF0);
                                motA = record(0x1860);
                                motB = record(0x1864);
                                if (gameLevel(0x21C424u) == 5)
                                {
                                    {
                                        motB = record(0x1868);
                                    }
                                }
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21C458u, 0x1E, 0, 0x3E, 0, 0xF0);
                                motA = record(0x1878);
                                motB = record(0x187C);
                                if (gameLevel(0x21C478u) == 5)
                                {
                                    {
                                        motB = record(0x1880);
                                    }
                                }
                            }
                            timerA() = 0xD;
                        }
                        else if ((irand(0x21C4A4u) & 1) != 0)
                        {
                            storeMotionParams(0x21C4C8u, 0xF, 5, 0x37, 0, 0xF0);
                            setFields(0x21C4E8u, 0xF, 4, 0x37, 0, 0xF0);
                            motA = record(0x1884);
                            motB = record(0x1888);
                            if (gameLevel(0x21C504u) == 5)
                            {
                                motB = record(0x188C);
                            }
                            timerA() = 0x1C;
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21C540u, 0x1E, 0, 0x3E, 0, 0xF0);
                            motA = record(0x186C);
                            motB = record(0x1870);
                            if (gameLevel(0x21C560u) == 5)
                            {
                                motB = record(0x1874);
                            }
                            timerA() = 0xF;
                            break;
                        }
                        break;
                    case 0x209:
                        var_s6 = 0x61;
                        var_t1 = static_cast<int32_t>(weapon375());
                        temp_v0_63 = irand(0x21C58Cu);
                        var_t0 = 2;
                        temp_hi_5 = temp_v0_63 % 5u;
                        switch (temp_hi_5)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21C5E8u, 0x32, 0x16, 0x37, 0, 0xF0);
                            motA = record(0x347C);
                            motB = record(0x3480);
                            if (gameLevel(0x21C608u) == 5)
                            {
                                var_s5 = 2;
                                {
                                    motB = record(0x3484);
                                }
                            }
                            else
                            {
                                var_s5 = 1;
                            }
                            timerA() = 0x14;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21C640u, 0x32, 0x16, 0x37, 0, 0xF0);
                            motA = record(0x3488);
                            motB = record(0x348C);
                            if (gameLevel(0x21C660u) == 5)
                            {
                                var_s5 = 4;
                                {
                                    motB = record(0x3490);
                                }
                            }
                            else
                            {
                                var_s5 = 3;
                            }
                            timerA() = 0x14;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21C698u, 0x32, 0x16, 0x44, 0, 0xF0);
                            motA = record(0x3494);
                            motB = record(0x3498);
                            if (gameLevel(0x21C6B8u) == 5)
                            {
                                var_s5 = 6;
                                {
                                    motB = record(0x349C);
                                }
                            }
                            else
                            {
                                var_s5 = 5;
                            }
                            timerA() = 0x14;
                            break;
                        case 3:
                            storeMotionParamsBoth(0x21C6F0u, 0x32, 0x17, 0x44, 0, 0xF0);
                            motA = record(0x34AC);
                            motB = record(0x34B0);
                            if (gameLevel(0x21C710u) == 5)
                            {
                                var_s5 = 0xA;
                                {
                                    motB = record(0x34B4);
                                }
                            }
                            else
                            {
                                var_s5 = 9;
                            }
                            timerA() = 0x14;
                            break;
                        case 4:
                            storeMotionParams(0x21C748u, 0x1E, 0x16, 0x37, 0, 0xF0);
                            setFields(0x21C768u, 0x32, 0x16, 0x44, 0, 0xF0);
                            motA = record(0x34DC);
                            motB = record(0x34E0);
                            if (gameLevel(0x21C784u) == 5)
                            {
                                var_s5 = 0x12;
                                motB = record(0x34E4);
                            }
                            else
                            {
                                var_s5 = 0x11;
                            }
                            timerA() = 0x4B;
                            timer2() = 75.0f;
                            break;
                        }
                        break;
                    case 0x21F:
                        var_s6 = 0x77;
                        var_s5 = 3;
                        var_t0 = 2;
                        var_t1 = static_cast<int32_t>(weapon375());
                        if ((emFlags2() & 0x100000) != 0)
                        {
                            storeMotionParamsBoth(0x21C7FCu, 0x14, 0x1A, 0x37, 0, 0xF0);
                            motA = record(0x35AC);
                            motB = record(0x35B0);
                            if (gameLevel(0x21C81Cu) == 5)
                            {
                                var_s5 = 0x1A;
                                {
                                    motB = record(0x35B4);
                                }
                            }
                            else
                            {
                                var_s5 = 0x19;
                            }
                            timerA() = 0x14;
                            break;
                        }
                        roll3 = irand(0x21C840u) & 3;
                        switch (roll3)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21C884u, 0x32, 0x16, 0x37, 0, 0xF0);
                            motA = record(0x3514);
                            motB = record(0x3518);
                            if (gameLevel(0x21C8A4u) == 5)
                            {
                                {
                                    motB = record(0x351C);
                                }
                            }
                            else
                            {
                                var_s5 = 2;
                            }
                            timerA() = 0x14;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21C8D4u, 0x32, 0x16, 0x37, 0, 0xF0);
                            motA = record(0x3520);
                            motB = record(0x3524);
                            if (gameLevel(0x21C8F4u) == 5)
                            {
                                var_s5 = 5;
                                {
                                    motB = record(0x3528);
                                }
                            }
                            else
                            {
                                var_s5 = 4;
                            }
                            timerA() = 0x14;
                            break;
                        case 2:
                            storeMotionParams(0x21C928u, 0x23, 0x16, 0x37, 0, 0xF0);
                            setFields(0x21C948u, 0x23, 0x1A, 0x37, 0, 0xF0);
                            motA = record(0x352C);
                            motB = record(0x3530);
                            if (gameLevel(0x21C964u) == 5)
                            {
                                var_s5 = 7;
                                {
                                    motB = record(0x3534);
                                }
                            }
                            else
                            {
                                var_s5 = 6;
                            }
                            timerA() = 0x28;
                            break;
                        case 3:
                            storeMotionParams(0x21C998u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21C9B8u, 0x28, 0x1A, 0x37, 0, 0xF0);
                            motA = record(0x3564);
                            motB = record(0x3568);
                            if (gameLevel(0x21C9D4u) == 5)
                            {
                                var_s5 = 0x10;
                                {
                                    motB = record(0x356C);
                                }
                            }
                            else
                            {
                                var_s5 = 0xF;
                            }
                            timerA() = 0x28;
                            break;
                        }
                        break;
                    case 0x208:
                        storeMotionParamsBoth(0x21CA18u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        fx3 = fx4();
                        motA = record(0x15DC);
                        motB = record(0x15E0);
                        timerA() = 0xF;
                        if (fx3 != 0)
                        {
                            if (call(0x1D0B08u, 0x21CA44u, {word(fx3)}) == 0)
                            {
                                storeMotionParamsBoth(0x21CA68u, 0x14, 0, 0x37, 0, 0xF0);
                                motA = record(0x1E70);
                                motB = record(0x1E74);
                                if (gameLevel(0x21CA88u) == 5)
                                {
                                    motB = record(0x1E78);
                                }
                                call(0x26AF20u, 0x21CAACu, {this->s(), word(fx4()), word(1)});
                            }
                        }
                        timerA() = 0xF;
                        break;
                    case 0x20F:
                        storeMotionParamsBoth(0x21CCE8u, 2, 2, 0x37, 0xFFFFFFFFu, 0);
                        motA = record(0xDB0);
                        motB = record(0xDB4);
                        if (gameLevel(0x21CD08u) == 5)
                        {
                            motB = record(0xDB8);
                        }
                        break;
                    case 0x210:
                    case 0x211:
                    case 0x226:
                        if (flt(playerDist(), 4.0f))
                        {
                            if ((irand(0x21CAFCu) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21CB20u, 0xF, 2, 0x37, 0, 0xF0);
                                motA = record(0xE24);
                                motB = record(0xE28);
                                if (gameLevel(0x21CB40u) == 5)
                                {
                                    motB = record(0xE2C);
                                }
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21CB74u, 0xF, 2, 0x37, 0, 0xF0);
                                motA = record(0xE30);
                                motB = record(0xE34);
                                if (gameLevel(0x21CB94u) == 5)
                                {
                                    motB = record(0xE38);
                                }
                            }
                        }
                        else if ((irand(0x21CBB8u) & 1) != 0)
                        {
                            storeMotionParams(0x21CBDCu, 5, 0, 0x37, 0, 0xF0);
                            setFields(0x21CBFCu, 5, 2, 0x37, 0, 0xF0);
                            motA = record(0xE00);
                            motB = record(0xE04);
                            if (gameLevel(0x21CC18u) == 5)
                            {
                                motB = record(0xE08);
                            }
                        }
                        else
                        {
                            storeMotionParams(0x21CC4Cu, 5, 0, 0x37, 0, 0xF0);
                            setFields(0x21CC6Cu, 5, 2, 0x37, 0, 0xF0);
                            motA = record(0xDF4);
                            motB = record(0xDF8);
                            if (gameLevel(0x21CC88u) == 5)
                            {
                                motB = record(0xDFC);
                            }
                        }
                        break;
                    case 0x270:
                    case 0x271:
                    case 0x272:
                    case 0x273:
                    case 0x274:
                        if ((irand(0x21CCACu) & 1) != 0 || (unk186B() == 3))
                        {
                            storeMotionParamsBoth(0x21CCE8u, 5, 2, 0x37, 1, 0x20);
                            motA = record(0xDB0);
                            motB = record(0xDB4);
                            if (gameLevel(0x21CD08u) == 5)
                            {
                                motB = record(0xDB8);
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21CD3Cu, 0x3C, 2, 0x38, 0, 0x112);
                            motA = record(0x2218);
                            motB = record(0x221C);
                            if (gameLevel(0x21CD5Cu) == 5)
                            {
                                motB = record(0x2220);
                            }
                        }
                        break;
                    case 0x20A:
                    case 0x20D:
                    case 0x245:
                    case 0x247:
                        storeMotionParamsBoth(0x21CD94u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 2.89f))
                        {
                            roll4 = irand(0x21CDC0u) & 3;
                            switch (roll4)
                            {
                            default:
                            case 0:
                                storeMotionParamsBoth(0x21CE04u, 0xF, 2, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x93C);
                                motB = record(0x940);
                                if (gameLevel(0x21CE24u) == 5)
                                {
                                    {
                                        motB = record(0x944);
                                    }
                                }
                                break;
                            case 1:
                                res175 = pack();
                                slot9 = slot(res175, 0x8D8);
                                motA = slot9 + res175;
                                motB = record(0x8DC);
                                if (gameLevel(0x21CE58u) == 5)
                                {
                                    motB = record(0x8E0);
                                }
                                storeMotionParamsBoth(0x21CF20u, 0x14, 0, 0x3C, 0, 0xF6);
                                break;
                            case 2:
                                storeMotionParamsBoth(0x21CE9Cu, 0xF, 2, 0x37, 0xFFFFFFFFu, 0);
                                motA = record(0x918);
                                motB = record(0x91C);
                                if (gameLevel(0x21CEBCu) == 5)
                                {
                                    {
                                        motB = record(0x920);
                                    }
                                }
                                break;
                            case 3:
                                res178 = pack();
                                slot10 = slot(res178, 0x8CC);
                                motA = slot10 + res178;
                                motB = record(0x8D0);
                                if (gameLevel(0x21CEF0u) == 5)
                                {
                                    motB = record(0x8D4);
                                }
                                storeMotionParamsBoth(0x21CF20u, 0x14, 0, 0x37, 0, 0xF6);
                                break;
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21CF40u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            roll5 = irand(0x21CF48u) & 3;
                            switch (roll5)
                            {
                            default:
                            case 0:
                                motA = record(0x8CC);
                                motB = record(0x8D0);
                                storeMotionParamsBoth(0x21CFA4u, 0x14, 0, 0x37, 0, 0xF6);
                                if (gameLevel(0x21CFACu) == 5)
                                {
                                    {
                                        motB = record(0x8D4);
                                    }
                                }
                                break;
                            case 1:
                                motA = record(0x8CC);
                                motB = record(0x8D0);
                                storeMotionParamsBoth(0x21CFF4u, 0x14, 0, 0x37, 0, 0xF6);
                                if (gameLevel(0x21CFFCu) == 5)
                                {
                                    {
                                        motB = record(0x8D4);
                                    }
                                }
                                break;
                            case 2:
                                res180 = pack();
                                slot11 = slot(res180, 0x924);
                                motA = slot11 + res180;
                                motB = record(0x928);
                                if (gameLevel(0x21D034u) == 5)
                                {
                                    {
                                        motB = record(0x92C);
                                    }
                                }
                                break;
                            case 3:
                                storeMotionParamsBoth(0x21D064u, 0xF, 0xC, 0x37, 0xFFFFFFFFu, 0);
                                motA = record(0x930);
                                motB = record(0x934);
                                if (gameLevel(0x21D084u) == 5)
                                {
                                    {
                                        motB = record(0x938);
                                    }
                                }
                                break;
                            }
                        }
                        if (stepArg() == 1)
                        {
                            var_s6 = 0x4E2;
                            if ((irand(0x21D0B4u) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21D0D8u, 0xF, 2, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x93C);
                                motB = record(0x940);
                                if (gameLevel(0x21D0F8u) == 5)
                                {
                                    {
                                        motB = record(0x944);
                                    }
                                }
                            }
                            else
                            {
                                storeMotionParamsBoth(0x21D12Cu, 0x14, 0, 0x37, 0, 0xF6);
                                motA = record(0x8CC);
                                motB = record(0x8D0);
                                if (gameLevel(0x21D14Cu) == 5)
                                {
                                    {
                                        motB = record(0x8D4);
                                    }
                                }
                            }
                        }
                        if ((flt(0.5235988f, unk760())) && ((irand(0x21D190u) % 3u) == 0))
                        {
                            storeMotionParamsBoth(0x21D1C8u, 0x14, 0, 0x3E, 0, 0xF6);
                            motA = record(0x8F0);
                            motB = record(0x8F4);
                            if (gameLevel(0x21D1E8u) == 5)
                            {
                                motB = record(0x8F8);
                            }
                        }
                        if (gameLevel(0x21D210u) >= 2)
                        {
                            if ((irand(0x21D224u) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21D248u, 0x14, 0, 0x37, 0, 0xF6);
                                slot12 = slot(pack(), 0x8E8);
                                motA = record(0x8E4);
                                motB = slot12 + pack();
                                if (gameLevel(0x21D6E0u) == 5)
                                {
                                    {
                                        motB = record(0x8EC);
                                    }
                                }
                                timerB() = 1;
                                break;
                            }
                        }
                        break;
                    case 0x218:
                    case 0x246:
                        storeMotionParamsBoth(0x21D26Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 6.25f))
                        {
                            roll6 = irand(0x21D294u) & 1;
                            switch (roll6)
                            {
                            default:
                            case 1:
                                res184 = pack();
                                slot14 = slot(res184, 0xCC8);
                                motA = slot14 + res184;
                                motB = record(0xCCC);
                                if (gameLevel(0x21D2CCu) == 5)
                                {
                                    motB = record(0xCD0);
                                }
                                storeMotionParamsBoth(0x21D33Cu, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                                break;
                            case 2:
                                res182 = pack();
                                slot13 = slot(res182, 0x3B54);
                                motA = slot13 + res182;
                                motB = record(0x3B58);
                                if (gameLevel(0x21D30Cu) == 5)
                                {
                                    motB = record(0x3B5C);
                                }
                                storeMotionParamsBoth(0x21D33Cu, 0x1E, 3, 0x3E, 0xFFFFFFFFu, 0);
                                break;
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21D35Cu, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x908);
                            motB = record(0x90C);
                            if (gameLevel(0x21D37Cu) == 5)
                            {
                                motB = record(0x910);
                            }
                        }
                        if (((gameLevel(0x21D3A0u) >= 2) && (irand(0x21D3B4u) & 1) != 0) || (stepArg() != 0))
                        {
                            storeMotionParamsBoth(0x21D3E4u, 0x28, 0x29, 0x3E, 0, 0xF6);
                            motA = record(0x3B48);
                            motB = record(0x3B4C);
                            if (gameLevel(0x21D404u) == 5)
                            {
                                motB = record(0x3B50);
                            }
                        }
                        break;
                    case 0x278:
                        storeMotionParamsBoth(0x21D43Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 6.25f))
                        {
                            pick12 = irand(0x21D464u) % 3u;
                            switch (pick12)
                            {
                            default:
                            case 0:
                                res193 = pack();
                                slot17 = slot(res193, 0x93C);
                                motA = slot17 + res193;
                                motB = record(0x940);
                                if (gameLevel(0x21D4B4u) == 5)
                                {
                                    motB = record(0x944);
                                }
                                storeMotionParamsBoth(0x21D578u, 0x1E, 2, 0x3E, 0xFFFFFFFFu, 0);
                                break;
                            case 1:
                                res189 = pack();
                                slot15 = slot(res189, 0x8CC);
                                motA = slot15 + res189;
                                motB = record(0x8D0);
                                if (gameLevel(0x21D4F4u) == 5)
                                {
                                    motB = record(0x8D4);
                                }
                                storeMotionParamsBoth(0x21D524u, 0x1E, 0, 0x37, 0, 0xF6);
                                break;
                            case 2:
                                res191 = pack();
                                slot16 = slot(res191, 0xCC8);
                                motA = slot16 + res191;
                                motB = record(0xCCC);
                                if (gameLevel(0x21D548u) == 5)
                                {
                                    motB = record(0xCD0);
                                }
                                storeMotionParamsBoth(0x21D578u, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                                break;
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21D598u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            roll7 = irand(0x21D5A0u) & 1;
                            switch (roll7)
                            {
                            default:
                            case 0:
                                storeMotionParamsBoth(0x21D5D0u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x908);
                                motB = record(0x90C);
                                if (gameLevel(0x21D5F0u) == 5)
                                {
                                    {
                                        motB = record(0x910);
                                    }
                                }
                                break;
                            case 1:
                                storeMotionParamsBoth(0x21D620u, 0x1E, 0xC, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x930);
                                motB = record(0x934);
                                if (gameLevel(0x21D640u) == 5)
                                {
                                    {
                                        motB = record(0x938);
                                    }
                                }
                                break;
                            }
                        }
                        if (((gameLevel(0x21D664u) >= 2) && (irand(0x21D678u) & 1) != 0) || (stepArg() != 0))
                        {
                            if ((irand(0x21D698u) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21D6BCu, 0x14, 0, 0x37, 0, 0xF6);
                                slot12 = slot(pack(), 0x8E8);
                                motA = record(0x8E4);
                                motB = slot12 + pack();
                                if (gameLevel(0x21D6E0u) == 5)
                                {
                                    {
                                        motB = record(0x8EC);
                                    }
                                }
                                timerB() = 1;
                                break;
                            }
                            storeMotionParamsBoth(0x21D720u, 0x28, 0x29, 0x3E, 0, 0xF6);
                            motA = record(0x200C);
                            motB = record(0x2010);
                            if (gameLevel(0x21D740u) == 5)
                            {
                                motB = record(0x2014);
                            }
                        }
                        break;
                    case 0x279:
                        storeMotionParamsBoth(0x21D778u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                        if (flt(playerDist(), 6.25f))
                        {
                            roll8 = irand(0x21D7A0u) & 1;
                            switch (roll8)
                            {
                            default:
                            case 0:
                                res199 = pack();
                                slot19 = slot(res199, 0x2018);
                                motA = slot19 + res199;
                                motB = record(0x201C);
                                if (gameLevel(0x21D7D4u) == 5)
                                {
                                    motB = record(0x2020);
                                }
                                storeMotionParams(0x21D804u, 0x1E, 0, 0x37, 0, 0xF6);
                                setFields(0x21D820u, 0x1E, 0, 0x3E, 0, 0xF6);
                                break;
                            case 1:
                                res197 = pack();
                                slot18 = slot(res197, 0xCC8);
                                motA = slot18 + res197;
                                motB = record(0xCD0);
                                if (gameLevel(0x21D844u) == 5)
                                {
                                    motB = record(0xCD4);
                                }
                                storeMotionParamsBoth(0x21D874u, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                                break;
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21D894u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x908);
                            motB = record(0x910);
                            if (gameLevel(0x21D8B4u) == 5)
                            {
                                motB = record(0x914);
                            }
                        }
                        break;
                    case 0x20B:
                        if (flt(playerDist(), 2.89f))
                        {
                            var_s0 = irand(0x21D8FCu) & 1;
                            switch (static_cast<uint32_t>(var_s0))
                            {
                            default:
                            case 0:
                                storeMotionParamsBoth(0x21D92Cu, 0x14, 0, 0x3E, 0, 0x111);
                                motA = record(0x1DB4);
                                motB = record(0x1DB8);
                                if (gameLevel(0x21D94Cu) == 5)
                                {
                                    {
                                        motB = record(0x1DBC);
                                    }
                                }
                                timerA() = 0x19;
                                break;
                            case 1:
                                storeMotionParamsBoth(0x21D988u, 0xA, 0, 0x37, 0, 0x111);
                                motA = record(0x1DFC);
                                motB = record(0x1E00);
                                if (gameLevel(0x21D9A8u) == 5)
                                {
                                    motB = record(0x1E04);
                                }
                                timerB() = var_s0;
                                timerA() = 0x28;
                                break;
                            }
                            break;
                        }
                        storeMotionParamsBoth(0x21D9E0u, 0x14, 0, 0x3C, 0, 0x111);
                        motA = record(0x1E08);
                        motB = record(0x1E0C);
                        if (gameLevel(0x21DA00u) == 5)
                        {
                            motB = record(0x1E10);
                        }
                        timerA() = 0x2D;
                        break;
                    case 0x20C:
                        if ((irand(0x21DA2Cu) & 1) != 0)
                        {
                            storeMotionParamsBoth(0x21DA50u, 0xA, 0, 0x3D, 0, 0xF0);
                            motA = record(0x1F00);
                            motB = record(0x1F04);
                            if (gameLevel(0x21DA70u) == 5)
                            {
                                {
                                    motB = record(0x1F08);
                                }
                            }
                            timerB() = 1;
                            timerA() = 0x32;
                            break;
                        }
                        storeMotionParamsBoth(0x21DAB8u, 0x14, 0, 0x37, 0, 0xF0);
                        motA = record(0x1EF0);
                        motB = record(0x1EF4);
                        if (gameLevel(0x21DAD8u) == 5)
                        {
                            {
                                motB = record(0x1EF8);
                            }
                        }
                        timerA() = 0x14;
                        break;
                    case 0x24F:
                        var_s0 = 1;
                        pick13 = irand(0x21DAF8u) % 3u;
                        switch (pick13)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21DB40u, 0xA, 0, 0x3D, 0, 0xF0);
                            motA = record(0x1F00);
                            motB = record(0x1F04);
                            if (gameLevel(0x21DB60u) == 5)
                            {
                                {
                                    motB = record(0x1F08);
                                }
                            }
                            timerB() = var_s0;
                            timerA() = 0x32;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21DBA0u, 0x14, 0, 0x37, 0, 0xF0);
                            motA = record(0x1EF0);
                            motB = record(0x1EF4);
                            if (gameLevel(0x21DBC0u) == 5)
                            {
                                {
                                    motB = record(0x1EF8);
                                }
                            }
                            timerA() = 0x14;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21DBECu, 0x14, 0, 0x37, 0, 0xF0);
                            motA = record(0x1F4C);
                            motB = record(0x1F50);
                            if (gameLevel(0x21DC0Cu) == 5)
                            {
                                {
                                    motB = record(0x1F54);
                                }
                            }
                            timerA() = 0x3C;
                            break;
                        }
                        break;
                    case 0x20E:
                        pick14 = irand(0x21DC38u) % 3u;
                        switch (pick14)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21DC84u, 0x1E, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2FD4);
                            motB = record(0x2FD8);
                            if (gameLevel(0x21DCA4u) == 5)
                            {
                                {
                                    motB = record(0x2FDC);
                                }
                            }
                            timerA() = 0x14;
                            break;
                        case 1:
                            storeMotionParams(0x21DCE0u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21DD00u, 0x14, 2, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2FE0);
                            motB = record(0x2FE4);
                            if (gameLevel(0x21DD1Cu) == 5)
                            {
                                {
                                    motB = record(0x2FE8);
                                }
                            }
                            timerA() = 0x1E;
                            break;
                        case 2:
                            storeMotionParams(0x21DD4Cu, 0x14, 2, 0x3E, 0xFFFFFFFFu, 0);
                            setFields(0x21DD6Cu, 0x14, 2, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x3000);
                            motB = record(0x3004);
                            if (gameLevel(0x21DD88u) == 5)
                            {
                                {
                                    motB = record(0x3008);
                                }
                            }
                            timerA() = 0x32;
                            break;
                        }
                        break;
                    case 0x250:
                    case 0x251:
                        storeMotionParamsBoth(0x21DDBCu, 0x28, 0, 0x37, 1, 0x28);
                        roll9 = irand(0x21DDC4u) & 3;
                        switch (roll9)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21DE08u, 0x3C, 0, 0x3E, 1, 0x28);
                            motA = record(0x1974);
                            if ((irand(0x21DE18u) & 1) != 0)
                            {
                                motB = record(0x197C);
                            }
                            else
                            {
                                motB = record(0x1980);
                            }
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21DE4Cu, 0x3C, 0, 0x3E, 1, 0x28);
                            motA = record(0x19D0);
                            if ((irand(0x21DE5Cu) & 1) != 0)
                            {
                                motB = record(0x19D4);
                            }
                            else
                            {
                                motB = record(0x19DC);
                            }
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21DE90u, 0x3C, 0, 0x3E, 1, 0x28);
                            motA = record(0x19E0);
                            motB = record(0x19E4);
                            break;
                        case 3:
                            storeMotionParamsBoth(0x21DEBCu, 0x3C, 0, 0x3C, 1, 0x28);
                            motA = record(0x924);
                            motB = record(0x928);
                            if (gameLevel(0x21DEDCu) == 5)
                            {
                                slot2 = slot(pack(), 0x92C);
                                motB = slot2 + pack();
                                break;
                            }
                            break;
                        }
                        if ((gameLevel(0x21DF04u) >= 2) && !(irand(0x21DF18u) & 3) && (flt(playerDist(), 4.84f)))
                        {
                            storeMotionParamsBoth(0x21DF60u, 0x32, 0x1B, 0x45, 1, 0x28);
                            var_s6 = 0x4E2;
                            res22 = pack();
                            motA = record(0x19E8);
                            slot20 = slot(res22, 0x19EC);
                            timer2() = 35.0f;
                            motB = slot20 + res22;
                            if (gameLevel(0x21DF8Cu) == 5)
                            {
                                timer2() = 25.0f;
                                motB = record(0x19F0);
                            }
                        }
                        break;
                    case 0x260:
                        pick15 = irand(0x21DFBCu) % 5u;
                        switch (pick15)
                        {
                        default:
                        case 0:
                            storeMotionParams(0x21E010u, 0x46, 0x30, 0x37, 1, 0x28);
                            setFields(0x21E030u, 0x46, 0x30, 0x3E, 1, 0x28);
                            motA = record(0x3080);
                            motB = record(0x3084);
                            if (gameLevel(0x21E04Cu) >= 5)
                            {
                                motB = record(0x3088);
                            }
                            timerA() = 0x28;
                            timer2() = 30.0f;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21E090u, 0x46, 0x31, 0x3E, 1, 0x28);
                            res24 = pack();
                            slot21 = slot(res24, 0x30CC);
                            motA = slot21 + res24;
                            motB = record(0x30D0);
                            if (gameLevel(0x21E0B0u) >= 5)
                            {
                                motB = record(0x30D4);
                            }
                            timerA() = 0xF;
                            timer2() = 30.0f;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21E0F4u, 0x46, 0x30, 0x3E, 1, 0x28);
                            res25 = pack();
                            slot22 = slot(res25, 0x308C);
                            motA = slot22 + res25;
                            motB = record(0x3090);
                            if (gameLevel(0x21E114u) >= 5)
                            {
                                motB = record(0x3094);
                            }
                            timerA() = 0x1E;
                            timer2() = 30.0f;
                            break;
                        case 3:
                            storeMotionParamsBoth(0x21E158u, 0x46, 0x31, 0x3E, 1, 0x28);
                            res26 = pack();
                            slot5 = slot(res26, 0x30A4);
                            motA = slot5 + res26;
                            motB = record(0x30A8);
                            if (gameLevel(0x21E178u) >= 5)
                            {
                                motB = record(0x30AC);
                            }
                            timerA() = 0x1E;
                            timer2() = 30.0f;
                            break;
                        case 4:
                            storeMotionParams(0x21E1BCu, 0x46, 0x30, 0x37, 1, 0x28);
                            setFields(0x21E1DCu, 0x46, 0x31, 0x3E, 1, 0x28);
                            motA = record(0x30B0);
                            motB = record(0x30B4);
                            if (gameLevel(0x21E1F8u) >= 5)
                            {
                                motB = record(0x30B8);
                            }
                            timerA() = 0x32;
                            timer2() = 30.0f;
                            break;
                        }
                        if ((gameLevel(0x21E234u) >= 2) && !(irand(0x21E248u) & 3) && (flt(playerDist(), 4.84f)))
                        {
                            storeMotionParamsBoth(0x21E290u, 0x46, 0x1B, 0x45, 1, 0x28);
                            var_s6 = 0x4E2;
                            res28 = pack();
                            motA = record(0x30D8);
                            slot6 = slot(res28, 0x30DC);
                            timer2() = 35.0f;
                            motB = slot6 + res28;
                            if (gameLevel(0x21E2BCu) == 5)
                            {
                                timer2() = 25.0f;
                                motB = record(0x30E0);
                            }
                        }
                        break;
                    case 0x264:
                        if ((irand(0x21E2ECu) & 1) != 0)
                        {
                            storeMotionParamsBoth(0x21E310u, 0x50, 0x33, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x328C);
                            motB = record(0x3290);
                            if (gameLevel(0x21E330u) == 5)
                            {
                                motB = record(0x3294);
                            }
                            timer2() = 30.0f;
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21E364u, 0x50, 0x36, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x32B8);
                            motB = record(0x32BC);
                            if (gameLevel(0x21E384u) == 5)
                            {
                                motB = record(0x32C0);
                            }
                            timer2() = 30.0f;
                        }
                        break;
                    case 0x265:
                        if ((emFlags2() & 0x20000000) != 0)
                        {
                            pick2 = irand(0x21E3BCu) % 3u;
                            switch (pick2)
                            {
                            default:
                            case 0:
                                storeMotionParamsBoth(0x21E408u, 0x50, 0x39, 0x3E, 0, 0xF0);
                                motA = record(0x38F0);
                                motB = record(0x38F4);
                                if (gameLevel(0x21E428u) == 5)
                                {
                                    motB = record(0x38F8);
                                }
                                break;
                            case 1:
                                storeMotionParamsBoth(0x21E45Cu, 0x28, 0x39, 0x37, 0, 0xF0);
                                motA = record(0x38FC);
                                motB = record(0x3900);
                                if (gameLevel(0x21E47Cu) == 5)
                                {
                                    motB = record(0x3904);
                                }
                                break;
                            case 2:
                                storeMotionParamsBoth(0x21E4B0u, 0x50, 0x39, 0x37, 0, 0xF0);
                                motA = record(0x391C);
                                motB = record(0x3920);
                                if (gameLevel(0x21E4D0u) == 5)
                                {
                                    motB = record(0x3924);
                                }
                                break;
                            }
                        }
                        else
                        {
                            pick3 = irand(0x21E4F4u) % 3u;
                            switch (pick3)
                            {
                            default:
                            case 0:
                                storeMotionParamsBoth(0x21E540u, 0x50, 0x38, 0x37, 0, 0xF0);
                                motA = record(0x37A0);
                                if (gameLevel(0x21E558u) == 5)
                                {
                                    child6 = unk744();
                                    motB = record(0x37A8);
                                    if (child6 != 0)
                                    {
                                        call(0x27EA50u, 0x21E57Cu, {word(child6), word(8)});
                                    }
                                }
                                else
                                {
                                    child7 = unk744();
                                    motB = record(0x37A4);
                                    if (child7 != 0)
                                    {
                                        call(0x27EA50u, 0x21E59Cu, {word(child7), word(7)});
                                    }
                                }
                                break;
                            case 1:
                                storeMotionParamsBoth(0x21E5BCu, 0x50, 0x39, 0x3E, 0, 0xF0);
                                motA = record(0x37D0);
                                if (gameLevel(0x21E5D4u) == 5)
                                {
                                    child4 = unk744();
                                    motB = record(0x37D4);
                                    if (child4 != 0)
                                    {
                                        call(0x27EA50u, 0x21E5F8u, {word(child4), word(0xA)});
                                    }
                                }
                                else
                                {
                                    child5 = unk744();
                                    motB = record(0x37D4);
                                    if (child5 != 0)
                                    {
                                        call(0x27EA50u, 0x21E618u, {word(child5), word(9)});
                                    }
                                }
                                break;
                            case 2:
                                storeMotionParams(0x21E638u, 0x50, 0x38, 0x37, 0, 0xF0);
                                setFields(0x21E658u, 0x78, 0x39, 0x3E, 0, 0xF0);
                                motA = record(0x37DC);
                                if (gameLevel(0x21E66Cu) == 5)
                                {
                                    child8 = unk744();
                                    motB = record(0x37E4);
                                    if (child8 != 0)
                                    {
                                        call(0x27EA50u, 0x21E690u, {word(child8), word(0xC)});
                                    }
                                }
                                else
                                {
                                    child9 = unk744();
                                    motB = record(0x37E0);
                                    if (child9 != 0)
                                    {
                                        call(0x27EA50u, 0x21E6B0u, {word(child9), word(0xB)});
                                    }
                                }
                                break;
                            }
                        }
                        timer2() = 30.0f;
                        break;
                    case 0x220:
                        if (flt(4.0f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21E6F8u, 0x28, 0xD, 0x3E, 0xFFFFFFFFu, 0);
                            res35 = pack();
                            slot3 = slot(res35, 0x1C44);
                            slot23 = slot(res35, 0x1C48);
                            motA = slot3 + res35;
                            motB = slot23 + res35;
                            break;
                        }
                        storeMotionParamsBoth(0x21E720u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                        motA = record(0x1C30);
                        motB = record(0x1C34);
                        if (gameLevel(0x21E740u) == 5)
                        {
                            var_s6 = 0x58;
                            motB = record(0x1C38);
                            var_s5 = 0x4D;
                        }
                        else
                        {
                            var_s6 = 0x58;
                            var_s5 = 0x4C;
                        }
                        break;
                    case 0x221:
                        storeMotionParamsBoth(0x21E77Cu, 0x32, 0, 0x3E, 0, 0xF0);
                        if ((emFlags() & 0x10000000) != 0)
                        {
                            unk17C3() = 1u;
                        }
                        else
                        {
                            unk17C3() = 0u;
                        }
                        motSel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x21E7A4u, {this->s()})));
                        if (flt(4.0f, playerDist()))
                        {
                            if ((irand(0x21E7CCu) & 1) != 0)
                            {
                                storeMotionParamsBoth(0x21E7F0u, 0x32, 0, 0x3E, 0, 0xF0);
                                res37 = pack();
                                slot3 = slot(res37, 0x1C28);
                                slot23 = slot(res37, 0x1C2C);
                                motA = slot3 + res37;
                                motB = slot23 + res37;
                                break;
                            }
                            storeMotionParamsBoth(0x21E818u, 0x32, 0, 0x3E, 0, 0xF0);
                            motA = record(0x1CC4);
                            motB = record(0x1CC8);
                            if (gameLevel(0x21E838u) == 5)
                            {
                                motB = record(0x1CCC);
                            }
                        }
                        else if ((irand(0x21E85Cu) & 1) != 0)
                        {
                            res225 = pack();
                            slot7 = slot(res225, 0x1CB8);
                            motA = slot7 + res225;
                            motB = record(0x1CBC);
                            if (gameLevel(0x21E884u) == 5)
                            {
                                motB = record(0x1CC0);
                            }
                        }
                        else
                        {
                            storeMotionParamsBoth(0x21E8BCu, 0x32, 0, 0x3E, 0, 0xF0);
                            motA = record(0x1C30);
                            motB = record(0x1C34);
                            if (gameLevel(0x21E8DCu) == 5)
                            {
                                var_s6 = 0x58;
                                motB = record(0x1C38);
                                var_s5 = 0xAF;
                            }
                            else
                            {
                                var_s6 = 0x58;
                                var_s5 = 0xAE;
                            }
                        }
                        break;
                    case 0x222:
                        if (flt(4.0f, playerDist()))
                        {
                            storeMotionParamsBoth(0x21E93Cu, 0x3C, 0xD, 0x3E, 0xFFFFFFFFu, 0);
                            res40 = pack();
                            slot3 = slot(res40, 0x1C44);
                            slot23 = slot(res40, 0x1C4C);
                            motA = slot3 + res40;
                            motB = slot23 + res40;
                            break;
                        }
                        storeMotionParamsBoth(0x21E964u, 0x1E, 0x22, 0x37, 0, 0xF0);
                        motA = record(0x1C70);
                        motB = record(0x1C74);
                        if (gameLevel(0x21E984u) == 5)
                        {
                            motB = record(0x1C78);
                        }
                        break;
                    case 0x223:
                        timer2() = 30.0f;
                        if ((irand(0x21E9B0u) & 1) != 0 && (weapon36D() != 0))
                        {
                            pick4 = irand(0x21E9D0u) % 3u;
                            switch (pick4)
                            {
                            default:
                            case 0:
                                res229 = pack();
                                slot8 = slot(res229, 0x2DB8);
                                motA = slot8 + res229;
                                motB = record(0x2DBC);
                                if (gameLevel(0x21EA20u) == 5)
                                {
                                    motB = record(0x2DC0);
                                }
                                storeMotionParams(0x21EA50u, 0x1E, 0x2B, 0x37, 0xFFFFFFFFu, 0);
                                setFields(0x21EA6Cu, 0x1E, 0x2B, 0x3E, 0xFFFFFFFFu, 0);
                                break;
                            case 1:
                                storeMotionParamsBoth(0x21EA8Cu, 0x28, 0x2E, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x2D94);
                                motB = record(0x2D98);
                                if (gameLevel(0x21EAACu) == 5)
                                {
                                    {
                                        motB = record(0x2D9C);
                                    }
                                }
                                break;
                            case 2:
                                storeMotionParamsBoth(0x21EADCu, 0x28, 0x2E, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x2DA0);
                                motB = record(0x2DA4);
                                if (gameLevel(0x21EAFCu) == 5)
                                {
                                    {
                                        motB = record(0x2DA8);
                                    }
                                }
                                break;
                            }
                            timerA() = 0x32;
                            break;
                        }
                        if ((irand(0x21EB1Cu) & 1) != 0)
                        {
                            storeMotionParams(0x21EB40u, 0x1E, 0x2F, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21EB60u, 0x1E, 0x2F, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2D7C);
                            motB = record(0x2D80);
                            if (gameLevel(0x21EB7Cu) == 5)
                            {
                                {
                                    motB = record(0x2D84);
                                }
                            }
                            timerA() = 0x32;
                            break;
                        }
                        storeMotionParamsBoth(0x21EBB8u, 0x28, 0x2F, 0x3E, 0xFFFFFFFFu, 0);
                        motA = record(0x2E00);
                        motB = record(0x2E04);
                        if (gameLevel(0x21EBD8u) == 5)
                        {
                            {
                                motB = record(0x2E08);
                            }
                        }
                        timerA() = 0x1E;
                        break;
                    case 0x275:
                    case 0x276:
                        if (flt(playerDist(), 9.0f))
                        {
                            var_s0_3 = irand(0x21EC24u) % 3u;
                            if ((emFlags2() & 0x80) != 0)
                            {
                                var_s0_3 = 1u;
                                if ((irand(0x21EC4Cu) & 1) != 0)
                                {
                                    var_s0_3 = 3u;
                                }
                            }
                            temp_a2_2 = emFlags2();
                            if ((temp_a2_2 & 0x100) != 0)
                            {
                                var_s0_3 = 1u;
                            }
                            if ((temp_a2_2 & 0x10000) != 0)
                            {
                                var_s0_3 = 1u;
                            }
                            if ((temp_a2_2 & 0x200) != 0)
                            {
                                var_s0_3 = (temp_a2_2 & 0x80) != 0 ? 3u : 1u;
                            }
                            if ((flt(0.7853982f, unk760())) && !(temp_a2_2 & 0x10380))
                            {
                                motA = record(0x2310);
                                motB = record(0x2314);
                                storeMotionParamsBoth(0x21ECE8u, 0x1E, 0x2A, 0x39, 0, 0xF5);
                            }
                            else
                            {
                                switch (var_s0_3)
                                {
                                default:
                                case 0:
                                    motA = record(0x22BC);
                                    motB = record(0x22C0);
                                    if (gameLevel(0x21ED34u) == 5)
                                    {
                                        motB = record(0x22C4);
                                    }
                                    storeMotionParamsBoth(0x21EDE8u, 0x1E, 0x27, 0x38, 0, 0xF5);
                                    break;
                                case 1:
                                    motA = record(0x22C8);
                                    motB = record(0x22CC);
                                    if (gameLevel(0x21ED74u) == 5)
                                    {
                                        motB = record(0x22D0);
                                    }
                                    storeMotionParamsBoth(0x21EDE8u, 0x1E, 0x26, 0x38, 0, 0xF5);
                                    break;
                                case 2:
                                    motA = record(0x22D4);
                                    motB = record(0x22D8);
                                    if (gameLevel(0x21EDB8u) == 5)
                                    {
                                        motB = record(0x22DC);
                                    }
                                    storeMotionParamsBoth(0x21EDE8u, 0x32, 0x28, 0x38, 0, 0xF5);
                                    break;
                                case 3:
                                    motA = record(0x2318);
                                    motB = record(0x231C);
                                    if (gameLevel(0x21EE0Cu) == 5)
                                    {
                                        motB = record(0x2320);
                                    }
                                    storeMotionParamsBoth(0x21EE88u, 0x32, 0, 0x3E, 0xFFFFFFFFu, 0);
                                    break;
                                }
                            }
                        }
                        else if ((emFlags2() & 0x80) != 0)
                        {
                            motA = record(0x22EC);
                            motB = record(0x22F0);
                            if (gameLevel(0x21EE58u) == 5)
                            {
                                motB = record(0x22F4);
                            }
                            storeMotionParamsBoth(0x21EE88u, 0x32, 0xA, 0x3E, 0xFFFFFFFFu, 0);
                        }
                        else
                        {
                            motA = record(0x2324);
                            motB = record(0x2328);
                            if (gameLevel(0x21EEACu) == 5)
                            {
                                motB = record(0x232C);
                            }
                            storeMotionParamsBoth(0x21EEDCu, 0x1E, 0xA, 0x3E, 0xFFFFFFFFu, 0);
                        }
                        timer2() = 35.0f;
                        break;
                    case 0x256:
                        pick5 = irand(0x21EEF4u) % 6u;
                        switch (pick5)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21EF48u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2A8C);
                            motB = record(0x2A90);
                            if ((emFlags2() & 0x04000000) != 0)
                            {
                                motB = record(0x2A94);
                            }
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21EF94u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2A98);
                            motB = record(0x2A9C);
                            if ((emFlags2() & 0x04000000) != 0)
                            {
                                motB = record(0x2AA0);
                            }
                            break;
                        case 3:
                            storeMotionParams(0x21EFE0u, 0x28, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21EFFCu, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2AB0);
                            motB = record(0x2AB4);
                            if ((emFlags2() & 0x04000000) != 0)
                            {
                                motB = record(0x2AB8);
                            }
                            break;
                        case 4:
                            if (gameLevel(0x21F038u) >= 3)
                            {
                                storeMotionParamsBoth(0x21F05Cu, 0x28, 0x11, 0x4E, 0xFFFFFFFFu, 0);
                                motA = record(0x2ABC);
                                motB = record(0x2AC0);
                                if ((emFlags2() & 0x04000000) != 0)
                                {
                                    motB = record(0x2AC4);
                                }
                                break;
                            }
                        case 2:
                            storeMotionParamsBoth(0x21F0A8u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            motA = record(0x2AA4);
                            motB = record(0x2AA8);
                            if ((emFlags2() & 0x04000000) != 0)
                            {
                                motB = record(0x2AAC);
                            }
                            break;
                        case 5:
                            if (emNo() == 0x256)
                            {
                                storeMotionParams(0x21F100u, 0x28, 0, 0x37, 0xFFFFFFFFu, 0);
                                setFields(0x21F11Cu, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                                motA = record(0x2AE4);
                                motB = record(0x2AE8);
                                if ((emFlags2() & 0x04000000) != 0)
                                {
                                    motB = record(0x2AEC);
                                }
                            }
                            else
                            {
                                storeMotionParams(0x21F2A8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                setFields(0x21F2C4u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                motA = record(0x2B70);
                                motB = record(0x2B74);
                                if ((emFlags2() & 0x04000000) != 0)
                                {
                                    motB = record(0x2B78);
                                }
                            }
                            break;
                        }
                        break;
                    case 0x27E:
                        pick6 = irand(0x21F154u) % 6u;
                        switch (pick6)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21F1A8u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            res48 = pack();
                            slot3 = slot(res48, 0x2A8C);
                            slot23 = slot(res48, 0x2A94);
                            motA = slot3 + res48;
                            motB = slot23 + res48;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21F1D4u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            res49 = pack();
                            slot3 = slot(res49, 0x2A98);
                            slot23 = slot(res49, 0x2AA0);
                            motA = slot3 + res49;
                            motB = slot23 + res49;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21F200u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            res50 = pack();
                            slot3 = slot(res50, 0x2AA4);
                            slot23 = slot(res50, 0x2AAC);
                            motA = slot3 + res50;
                            motB = slot23 + res50;
                            break;
                        case 3:
                            storeMotionParams(0x21F22Cu, 0x28, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21F248u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                            res51 = pack();
                            slot3 = slot(res51, 0x2AB0);
                            slot23 = slot(res51, 0x2AB8);
                            motA = slot3 + res51;
                            motB = slot23 + res51;
                            break;
                        case 4:
                            storeMotionParamsBoth(0x21F274u, 0x28, 0x11, 0x4E, 0xFFFFFFFFu, 0);
                            res52 = pack();
                            slot3 = slot(res52, 0x2ABC);
                            slot23 = slot(res52, 0x2AC4);
                            motA = slot3 + res52;
                            motB = slot23 + res52;
                            break;
                        case 5:
                            storeMotionParams(0x21F2A8u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x21F2C4u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2B70);
                            motB = record(0x2B74);
                            if ((emFlags2() & 0x04000000) != 0)
                            {
                                motB = record(0x2B78);
                            }
                            break;
                        }
                        break;
                    case 0x25B:
                        pick7 = irand(0x21F2FCu) % 7u;
                        switch (pick7)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x21F350u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2CAC);
                            motB = record(0x2CB0);
                            if (gameLevel(0x21F370u) == 5)
                            {
                                {
                                    motB = record(0x2CB4);
                                }
                            }
                            break;
                        case 1:
                            storeMotionParamsBoth(0x21F3A4u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2CB8);
                            motB = record(0x2CBC);
                            if (gameLevel(0x21F3C4u) == 5)
                            {
                                {
                                    motB = record(0x2CC0);
                                }
                            }
                            break;
                        case 2:
                            storeMotionParamsBoth(0x21F3F8u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2CE8);
                            motB = record(0x2CEC);
                            if (gameLevel(0x21F418u) == 5)
                            {
                                {
                                    motB = record(0x2CF0);
                                }
                            }
                            break;
                        case 3:
                            storeMotionParamsBoth(0x21F44Cu, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2CDC);
                            motB = record(0x2CE0);
                            if (gameLevel(0x21F46Cu) == 5)
                            {
                                {
                                    motB = record(0x2CF0);
                                }
                            }
                            unk1770() = 15.0f;
                            break;
                        case 4:
                            storeMotionParamsBoth(0x21F4A0u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2D24);
                            motB = record(0x2D28);
                            if (gameLevel(0x21F4C0u) == 5)
                            {
                                {
                                    motB = record(0x2D2C);
                                }
                            }
                            unk1770() = 15.0f;
                            break;
                        case 5:
                            storeMotionParamsBoth(0x21F504u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2CC4);
                            motB = record(0x2CC8);
                            if (gameLevel(0x21F524u) == 5)
                            {
                                {
                                    motB = record(0x2CCC);
                                }
                            }
                            break;
                        case 6:
                        case 7:
                            storeMotionParamsBoth(0x21F558u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            motA = record(0x2CD0);
                            motB = record(0x2CD4);
                            if (gameLevel(0x21F578u) == 5)
                            {
                                {
                                    motB = record(0x2CD8);
                                }
                            }
                            break;
                        }
                        if (unk17C3() != 0)
                        {
                            motSel = static_cast<uint16_t>(motSel & ~2);
                        }
                        else
                        {
                            motSel = static_cast<uint16_t>(motSel | 2);
                        }
                        break;
                    }
                    turnScale = 1.0f;
                    level = gameLevel(0x21F5B4u);
                    switch (level)
                    {
                    case 5:
                        break;
                    default:
                    case 1:
                        turnScale = 0.75f;
                        break;
                    case 2:
                        turnScale = 0.8f;
                        break;
                    case 3:
                    case 4:
                        turnScale = 0.9f;
                        break;
                    }
                    emNo4 = emNo();
                    if (emNo4 < 0x245)
                    {
                        if (emNo4 >= 0x242)
                        {
                            turnScale = 1.0f;
                        }
                    }
                    timerA() = static_cast<int32_t>(fmul(static_cast<float>(timerA()), turnScale));
                    startMotion(0x21F660u, motA, motB, 0xA, 0.0f, motSel);
                    if (motA == record(0x2218))
                    {
                        if (gameLevel(0x21F680u) == 5)
                        {
                            switch (emNo())
                            {
                            case 0x270:
                                render(0x21F778u, 0xC8, 0x10, 0, 2, 0);
                                break;
                            case 0x271:
                                render(0x21F778u, 0xC8, 0x12, 0, 2, 0);
                                break;
                            case 0x272:
                                render(0x21F778u, 0xC8, 0x16, 0, 2, 0);
                                break;
                            case 0x273:
                                render(0x21F778u, 0xC8, 0x14, 0, 2, 0);
                                break;
                            case 0x274:
                                render(0x21F778u, 0xC8, 0xE, 0, 2, 0);
                                break;
                            }
                        }
                        else
                        {
                            switch (emNo())
                            {
                            case 0x270:
                                render(0x21F778u, 0xC8, 0xF, 0, 2, 0);
                                break;
                            case 0x271:
                                render(0x21F778u, 0xC8, 0x11, 0, 2, 0);
                                break;
                            case 0x272:
                                render(0x21F778u, 0xC8, 0x15, 0, 2, 0);
                                break;
                            case 0x273:
                                render(0x21F778u, 0xC8, 0x13, 0, 2, 0);
                                break;
                            case 0x274:
                                render(0x21F79Cu, 0xC8, 0xD, 0, 2, 0);
                                break;
                            }
                        }
                    }
                    if ((var_s6 ^ 0x4E2) != 0)
                    {
                        render(0x21F7C0u, var_s6, var_s5, 0, var_t0, var_t1);
                    }
                    timer() = rotY();
                    nextStepInto(); // [fr] km_fps60_step_ft_s2_v0
                    // falls through
                case 1:
                    temp_f1 = timer2();
                    if (flt(0.0f, temp_f1))
                    {
                        emFlags() = emFlags() | 0x800000;
                        timer2() = fsub(temp_f1, speedRate());
                    }
                    temp_v0_168 = static_cast<int32_t>(exactLoad(view::cEm00Layout::timerA)); // [fr] km_fps60_em_cd_s2_5f0
                    if (temp_v0_168 != 0)
                    {
                        from = pos();
                        timerA() = temp_v0_168 - 1;
                        genePos = playerPos(0x21F820u);
                        temp_f0 = turnDest(0x21F844u, from, timer(), genePos, fmul(speedRate(), 0.19634955f));
                        temp_f1_2 = fadd(timer(), temp_f0);
                        timer() = temp_f1_2;
                        timer() = adjustTheta(0x21F85Cu, temp_f1_2);
                        temp_f1_3 = fadd(rotY(), temp_f0);
                        rotY() = temp_f1_3;
                        rotY() = adjustTheta(0x21F874u, temp_f1_3);
                    }
                    if (moveMotion(0x21F880u) != 0)
                    {
                        call(fn::kNullRotation, 0x21F89Cu, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x21F8A8u, {this->s()}, {1.0f});
                        if (call(0x12C530u, 0x21F8B0u, {word(player)}) == 0)
                        {
                            call(0x2705D8u, 0x21F8C0u, {this->s()});
                        }
                        else
                        {
                            goto block_799;
                        }
                    }
                    else
                    {
                        nullSpeedZ() = fmul(nullSpeedZ(), timer3());
                        call(fn::kNullRotation, 0x21F8E8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x21F8F4u, {this->s()}, {1.0f});
                        default:
                        if (timerB() == 0)
                        {
                            if (emNo() == 0x222)
                            {
                                temp_v1_103 = static_cast<uint16_t>(seqFlags());
                                if ((temp_v1_103 & 2) != 0)
                                {
                                    seqFlags() = static_cast<uint16_t>(temp_v1_103 & 0xFFFD);
                                    unk1865() = 2u;
                                    unk17D4() = 6.0f;
                                }
                            }
                            if (timerB() != 0)
                            {
                                goto block_761;
                            }
                        }
                        else
                        {
                        block_761:
                            emNo2 = emNo();
                            switch (emNo2)
                            {
                            case 0x250:
                            case 0x251:
                                storeMotionParamsBoth(0x21F98Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FB2Cu, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                                }
                                break;
                            case 0x260:
                                storeMotionParamsBoth(0x21F9C0u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FB2Cu, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                                }
                                break;
                            case 0x20B:
                                storeMotionParamsBoth(0x21F9F4u, 0xA, 0, 0x37, 0, 0x111);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FA1Cu, 0x14, 0, 0x3E, 0, 0x111);
                                }
                                break;
                            case 0x20C:
                            case 0x24F:
                                storeMotionParamsBoth(0x21FA40u, 0xA, 0, 0x3D, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FA68u, 0x14, 0, 0x3E, 0, 0xF0);
                                }
                                break;
                            case 0x220:
                            case 0x221:
                            case 0x222:
                                storeMotionParamsBoth(0x21FA8Cu, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FB2Cu, 0x14, 0, 0x3F, 0xFFFFFFFFu, 0);
                                }
                                break;
                            case 0x278:
                            case 0x279:
                                storeMotionParamsBoth(0x21FAC8u, 0x28, 0, 0x3E, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FB2Cu, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                }
                                break;
                            case 0x256:
                            case 0x27E:
                                storeMotionParamsBoth(0x21FB04u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FB2Cu, 0x14, 0, 0x3E, 0xFFFFFFFFu, 0);
                                }
                                break;
                            default:
                                storeMotionParamsBoth(0x21FB50u, 0xF, 0, 0x3D, 0xFFFFFFFFu, 0);
                                if ((seqFlags() & 2) != 0)
                                {
                                    storeMotionParamsBoth(0x21FB78u, 0x14, 0, 0x37, 0xFFFFFFFFu, 0);
                                }
                                break;
                            }
                        }
                        if (emNo() == 0x208)
                        {
                            fx1 = fx4();
                            if ((fx1 != 0) && (call(0x1D0B08u, 0x21FB9Cu, {word(fx1)}) == 0))
                            {
                                emFlags() = emFlags() | 0x80000000u;
                            }
                        }
                        if (emNo() == 0x224)
                        {
                            temp_a1_150 = static_cast<int32_t>(weapon375());
                            if (temp_a1_150 != 0)
                            {
                                if ((seqFlags() & 2) != 0)
                                {
                                    call(0x26AF20u, 0x21FBE4u, {this->s(), word(temp_a1_150), word(9)});
                                }
                                else
                                {
                                    call(0x26AF20u, 0x21FBF4u, {this->s(), word(temp_a1_150), word(8)});
                                }
                                if ((seqFlags() & 0x10) != 0 && (irand(0x21FC0Cu) & 1) != 0 && (gameLevel(0x21FC20u) >= 2))
                                {
                                    step() = 0u;
                                    stepArg() = 1u;
                                }
                            }
                            seqFlags() = static_cast<uint16_t>(seqFlags() & 0xFFED);
                        }
                        call(0x260B30u, 0x21FC4Cu, {this->s()});
                        if ((gameLevel(0x21FC58u) >= 3) && (seqFlags() & 0x10) != 0)
                        {
                            if (call(0x12C530u, 0x21FC7Cu, {word(player)}) != 0)
                            {
                            block_799:
                                stepArg() = 0u;
                                mode() = 0u;
                                step() = 0u;
                                phase() = 0x6Cu;
                                break;
                            }
                            if (emNo() == 0x25B)
                            {
                                unk1864() = 0u;
                            }
                            if ((unk1864() != 0) || (call(0x262AA8u, 0x21FCBCu, {this->s()}) == 0))
                            {
                                goto block_804;
                            }
                        }
                        else
                        {
                        block_804:
                            if (timerC() != 0)
                            {
                                emFlags2() = emFlags2() & 0xFFFFFBFFu;
                            }
                            emNo5 = emNo();
                            if (emNo5 != 0x260)
                            {
                                if (emNo5 >= 0x260)
                                {
                                    if (emNo5 < 0x266)
                                    {
                                        if (emNo5 >= 0x264)
                                        {
                                            goto block_810;
                                        }
                                    }
                                }
                            }
                            else
                            {
                            block_810:
                                seqFlags() = static_cast<uint16_t>(seqFlags() & 0xFEFF);
                            }
                        }
                    }
                    break;
                }
            }
        };

        // func_0021FD50: the swing / throw phases
        template <class Env>
        struct Fd50 : Phase0<Env>
        {
            using P = Phase0<Env>;
            using P::P;
            using P::getPlayer;
            using P::playerPos;
            using P::gameLevel;
            using P::storeMotionParams;
            using P::storeMotionParamsBoth;
            using P::setFields;
            using P::render;
            using P::turnDest;
            using P::adjustTheta;
            using P::actorId;
            using P::setAction;
            using P::step;
            using P::stepArg;
            using P::pack;
            using P::pos;
            using P::slot;
            using P::phase;
            using P::mode;
            using P::call;
            using P::irand;
            using P::moveMotion;
            using P::startMotion;
            using P::turnTo;
            using P::record;
            using P::exactLoad;
            using P::stepInto;
            using P::nextStepInto;
            using P::leave;
            using P::begin;

            view::Field<Env, float> rotY() const { return this->template f<float>(0x104u); }
            view::Field<Env, int32_t> objFlags() const { return this->template f<int32_t>(0x250u); }
            view::Field<Env, uint16_t> seqFlags() const { return this->template f<uint16_t>(0x3ACu); }
            view::Field<Env, int32_t> emNo() const { return this->template f<int32_t>(0x564u); }
            view::Field<Env, int16_t> unk568() const { return this->template f<int16_t>(0x568u); }
            view::Field<Env, float> speedRate() const { return this->template f<float>(0x5A8u); }
            view::Field<Env, int32_t> timerA() const { return this->template f<int32_t>(0x5F0u); }
            view::Field<Env, int32_t> timerB() const { return this->template f<int32_t>(0x5F4u); }
            view::Field<Env, int32_t> unk5F8() const { return this->template f<int32_t>(0x5F8u); }
            view::Field<Env, int32_t> timerC() const { return this->template f<int32_t>(0x5FCu); }
            view::Field<Env, float> timer() const { return this->template f<float>(0x600u); }
            view::Field<Env, float> timer2() const { return this->template f<float>(0x604u); }
            view::Field<Env, float> playerDist() const { return this->template f<float>(0x618u); }
            view::Field<Env, uint32_t> unk6EC() const { return this->template f<uint32_t>(0x6ECu); }
            view::Field<Env, uint32_t> weapon366() const { return this->template f<uint32_t>(0x6F0u); }
            view::Field<Env, uint32_t> weapon36D() const { return this->template f<uint32_t>(0x6F4u); }
            view::Field<Env, int32_t> fx4() const { return this->template f<int32_t>(0x700u); }
            view::Field<Env, uint32_t> weapon375() const { return this->template f<uint32_t>(0x704u); }
            view::Field<Env, int32_t> fx6() const { return this->template f<int32_t>(0x708u); }
            view::Field<Env, int32_t> emFlags() const { return this->template f<int32_t>(0x16D0u); }
            view::Field<Env, uint32_t> emFlags2() const { return this->template f<uint32_t>(0x16D4u); }
            view::Field<Env, float> idleTimer() const { return this->template f<float>(0x16E4u); }
            view::Field<Env, uint8_t> unk1864() const { return this->template f<uint8_t>(0x1864u); }
            view::Field<Env, uint8_t> unk186A() const { return this->template f<uint8_t>(0x186Au); }
            view::Field<Env, uint8_t> unk186B() const { return this->template f<uint8_t>(0x186Bu); }

            void run()
            {
                uint32_t genePos = 0;
                uint32_t gene = 0;
                uint32_t left = 0;
                int32_t mode = 0;
                int32_t fxKind = 0;
                int32_t fxNo = 0;
                int32_t fxMode = 0;
                uint32_t fxFollow = 0;
                uint16_t sel = 0;
                int32_t recA = 0;
                int32_t recB = 0;
                float angle = 0.0f;
                uint32_t from = 0;

                mode = 0xA;
                fxKind = 0x4E2;
                fxNo = 1;
                fxMode = 0;
                fxFollow = 0;
                unk186A() = 2u;
                emFlags2() = emFlags2() | 0x400;
                switch (emNo())
                {
                case 0x20B:
                case 0x220:
                case 0x221:
                case 0x222:
                case 0x225:
                case 0x242:
                case 0x243:
                case 0x244:
                case 0x24D:
                case 0x260:
                    if (step() == 0)
                    {
                        step() = 2u;
                    }
                    break;
                case 0x256:
                case 0x27E:
                    if (step() == 0 && (irand(0x21FE04u) & 3) != 0)
                    {
                        step() = 8u;
                    }
                    break;
                case 0x223:
                    if (step() == 0 && weapon36D() == 0)
                    {
                        step() = 2u;
                    }
                    break;
                case 0x204:
                case 0x218:
                case 0x21B:
                case 0x21F:
                case 0x22D:
                case 0x25B:
                    if (step() == 0 && (irand(0x21FE4Cu) & 1) != 0)
                    {
                        step() = 2u;
                    }
                    break;
                }
                if (unk6EC() != 0 && step() == 0)
                {
                    stepInto(2); // [fr] km_fps60_step_ft_s1_v0
                }
                switch (emNo())
                {
                case 0x220:
                case 0x221:
                case 0x222:
                    objFlags() = objFlags() & 0xFFFBFFFFu;
                    break;
                }
                if (emNo() == 0x23B)
                {
                    idleTimer() = 60.0f;
                }
                call(0x262A10u, 0x21FED0u, {this->s()});
                switch (step())
                {
                case 0:
                    unk1864() = 0u;
                    timer2() = 0.0f;
                    timerB() = 1;
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x21FF10u, {this->s()})));
                    switch (emNo())
                    {
                    default:
                    case 0x200:
                        recA = record(0x138);
                        recB = record(0x13C);
                        if (gameLevel(0x21FF60u) == 5)
                        {
                            recB = record(0x140);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x21FF9Cu, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x23B:
                        recA = record(0x138);
                        recB = record(0x13C);
                        timerA() = 0x32;
                        storeMotionParams(0x21FFE8u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x201:
                        recA = record(0x174);
                        recB = record(0x178);
                        if (gameLevel(0x22001Cu) == 5)
                        {
                            recB = record(0x17C);
                        }
                        timerA() = 0x3C;
                        storeMotionParamsBoth(0x22167Cu, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        break;
                    case 0x228:
                        recA = record(0x174);
                        recB = record(0x178);
                        if (gameLevel(0x220070u) == 5)
                        {
                            recB = record(0x17C);
                        }
                        timerA() = 0x5A;
                        storeMotionParams(0x2200ACu, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x22B:
                        recA = record(0x168);
                        recB = record(0x16C);
                        if (gameLevel(0x2200E0u) == 5)
                        {
                            recB = record(0x170);
                        }
                        timerA() = 0x3C;
                        storeMotionParams(0x22011Cu, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x204:
                    case 0x25B:
                        // retail reads 0x1F4 for both the motion and its level 5 alternate
                        recA = record(0x1EC);
                        recB = record(0x1F4);
                        if (gameLevel(0x220150u) == 5)
                        {
                            recB = record(0x1F4);
                        }
                        timerA() = 0x64;
                        storeMotionParams(0x22018Cu, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x23A:
                        switch (irand(0x2201A8u) & 3)
                        {
                        default:
                        case 0:
                            recA = record(0x138);
                            recB = record(0x13C);
                            if (gameLevel(0x2201F0u) == 5)
                            {
                                recB = record(0x140);
                            }
                            timerA() = 0x32;
                            storeMotionParams(0x22022Cu, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 1:
                            recA = record(0x6C4);
                            recB = record(0x6C8);
                            if (gameLevel(0x22025Cu) == 5)
                            {
                                recB = record(0x6CC);
                            }
                            timerA() = 0x32;
                            storeMotionParams(0x220298u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                            break;
                        case 2:
                            recA = record(0x168);
                            recB = record(0x16C);
                            if (gameLevel(0x2202CCu) == 5)
                            {
                                recB = record(0x170);
                            }
                            timerA() = 0x3C;
                            storeMotionParams(0x220308u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 3:
                            // retail's level 5 alternate is the 0x6CC motion of case 1
                            recA = record(0x700);
                            recB = record(0x704);
                            if (gameLevel(0x220338u) == 5)
                            {
                                recB = record(0x6CC);
                            }
                            timerA() = 0x4B;
                            storeMotionParams(0x220374u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                            break;
                        }
                        break;
                    case 0x214:
                        recA = record(0x1B24);
                        recB = record(0x1B28);
                        if (gameLevel(0x2203A8u) == 5)
                        {
                            recB = record(0x1B2C);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x2203E4u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x220400u, 0xA, 0, 0x37, 0, 0xF6);
                        break;
                    case 0x202:
                    case 0x203:
                    case 0x216:
                        recA = record(0x6C4);
                        recB = record(0x6C8);
                        if (gameLevel(0x220428u) == 5)
                        {
                            recB = record(0x6CC);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x220464u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x229:
                        recA = record(0x6C4);
                        recB = record(0x6C8);
                        if (gameLevel(0x220498u) == 5)
                        {
                            recB = record(0x6CC);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x2204D4u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x22A:
                        if ((irand(0x2204F0u) & 1) != 0)
                        {
                            recA = record(0x6C4);
                            recB = record(0x6C8);
                            if (gameLevel(0x220518u) == 5)
                            {
                                recB = record(0x6CC);
                            }
                            timerA() = 0x32;
                            storeMotionParams(0x220554u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        }
                        else
                        {
                            recA = record(0x700);
                            recB = record(0x704);
                            if (gameLevel(0x220584u) == 5)
                            {
                                recB = record(0x6CC);
                            }
                            timerA() = 0x4B;
                            storeMotionParams(0x2205C0u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        }
                        break;
                    case 0x24B:
                        recA = record(0x724);
                        recB = record(0x728);
                        if (gameLevel(0x2205F4u) == 5)
                        {
                            recB = record(0x72C);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x220630u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x213:
                    case 0x217:
                        recA = record(0x2F34);
                        recB = record(0x2F38);
                        if (gameLevel(0x220664u) == 5)
                        {
                            recB = record(0x2F3C);
                            if (fx6() != 0)
                            {
                                call(0x1D0758u, 0x220688u, {word(static_cast<uint32_t>(fx6())), word(1)});
                            }
                        }
                        else if (fx6() != 0)
                        {
                            call(0x1D0758u, 0x2206A0u, {word(static_cast<uint32_t>(fx6())), word(0)});
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x2206C4u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x21A:
                    case 0x21B:
                    case 0x21C:
                    case 0x21D:
                    case 0x21E:
                    case 0x22C:
                    case 0x22D:
                    case 0x22E:
                    case 0x22F:
                    case 0x248:
                    case 0x249:
                    case 0x24C:
                    case 0x24E:
                    case 0x25A:
                        if (weapon366() != 0 && (flt(4.0f, playerDist()) || (emNo() == 0x21C && gameLevel(0x220718u) >= 3)))
                        {
                            if (gameLevel(0x22072Cu) == 5)
                            {
                                call(0x1D0508u, 0x220740u, {word(weapon366()), word(1)});
                            }
                            else
                            {
                                call(0x1D0508u, 0x220750u, {word(weapon366()), word(0)});
                            }
                            recA = record(0x117C);
                            recB = record(0x1180);
                            if (gameLevel(0x22076Cu) == 5)
                            {
                                recB = record(0x1184);
                            }
                            timerA() = 0x32;
                            storeMotionParams(0x2207A8u, 0xA, 0x14, 0x3D, 0, 0xF5);
                            setFields(0x2207C4u, 0x14, 0x14, 0x3E, 0, 0xF5);
                            break;
                        }
                        switch (emNo())
                        {
                        default:
                            recA = record(0x1140);
                            recB = record(0x1144);
                            if (gameLevel(0x220814u) == 5)
                            {
                                recB = record(0x1148);
                            }
                            timerA() = 0x32;
                            storeMotionParams(0x220850u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 0x21A:
                            if (unk186B() >= 6)
                            {
                                recA = record(0x11B8);
                                recB = record(0x11BC);
                                if (gameLevel(0x22088Cu) == 5)
                                {
                                    recB = record(0x11C0);
                                }
                                timerA() = 0x46;
                                storeMotionParams(0x2208C8u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                                setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            }
                            else
                            {
                                recA = record(0x1140);
                                recB = record(0x1144);
                                if (gameLevel(0x2208F4u) == 5)
                                {
                                    recB = record(0x1148);
                                }
                                timerA() = 0x32;
                                storeMotionParams(0x220930u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                                setFields(0x221004u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            }
                            break;
                        case 0x21C:
                            recA = record(0x11C4);
                            recB = record(0x11C8);
                            if (gameLevel(0x220960u) == 5)
                            {
                                recB = record(0x11CC);
                            }
                            timerA() = 0x50;
                            storeMotionParams(0x22099Cu, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 0x22C:
                            recA = record(0x11B8);
                            recB = record(0x11BC);
                            if (gameLevel(0x2209CCu) == 5)
                            {
                                recB = record(0x11C0);
                            }
                            timerA() = 0x46;
                            storeMotionParams(0x220A08u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 0x21D:
                        case 0x22E:
                            recA = record(0x11C4);
                            recB = record(0x11C8);
                            if (gameLevel(0x220A38u) == 5)
                            {
                                recB = record(0x11CC);
                            }
                            timerA() = 0x50;
                            storeMotionParams(0x220A74u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 0x21E:
                        case 0x22F:
                        case 0x25A:
                            recA = record(0x11D0);
                            recB = record(0x11D4);
                            if (gameLevel(0x220AA4u) == 5)
                            {
                                recB = record(0x11D8);
                            }
                            timerA() = 0x50;
                            storeMotionParams(0x220AE0u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 0x249:
                        case 0x24E:
                            switch (irand(0x220AFCu) & 1)
                            {
                            case 0:
                            default:
                                recA = record(0x11B8);
                                recB = record(0x11BC);
                                if (gameLevel(0x220B2Cu) == 5)
                                {
                                    recB = record(0x11C0);
                                }
                                timerA() = 0x46;
                                storeMotionParams(0x220B68u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                                setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                                break;
                            case 1:
                                recA = record(0x11D0);
                                recB = record(0x11D4);
                                if (gameLevel(0x220B94u) == 5)
                                {
                                    recB = record(0x11D8);
                                }
                                timerA() = 0x50;
                                storeMotionParams(0x220BD0u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                                setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                                break;
                            }
                            break;
                        }
                        break;
                    case 0x252:
                        switch (irand(0x220BECu) & 3)
                        {
                        default:
                        case 0:
                            recA = record(0x2540);
                            recB = record(0x2544);
                            if (gameLevel(0x220C34u) == 5)
                            {
                                recB = record(0x2548);
                            }
                            timerA() = 0x32;
                            storeMotionParams(0x220C70u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                            break;
                        case 1:
                            recA = record(0x11C4);
                            recB = record(0x11C8);
                            if (gameLevel(0x220CA0u) == 5)
                            {
                                recB = record(0x11CC);
                            }
                            timerA() = 0x50;
                            storeMotionParams(0x220CDCu, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 2:
                            recA = record(0x11B8);
                            recB = record(0x11BC);
                            if (gameLevel(0x220D10u) == 5)
                            {
                                recB = record(0x11C0);
                            }
                            timerA() = 0x46;
                            storeMotionParams(0x220D4Cu, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        case 3:
                            recA = record(0x11D0);
                            recB = record(0x11D4);
                            if (gameLevel(0x220D7Cu) == 5)
                            {
                                recB = record(0x11D8);
                            }
                            timerA() = 0x46;
                            storeMotionParams(0x220DB8u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221004u, 0xA, 8, 0x37, 0xFFFFFFFFu, 0);
                            break;
                        }
                        break;
                    case 0x20C:
                    case 0x24F:
                        recA = record(0x1F00);
                        recB = record(0x1F04);
                        timerA() = 0x32;
                        storeMotionParamsBoth(0x220E04u, 5, 0, 0x3D, 0, 0xF0);
                        break;
                    case 0x250:
                    case 0x251:
                        recA = record(0x19BC);
                        recB = record(0x19C4);
                        if (gameLevel(0x220E2Cu) >= 2 && (irand(0x220E40u) & 1) != 0)
                        {
                            recB = record(0x19C0);
                        }
                        timerA() = 0x46;
                        storeMotionParams(0x220E7Cu, 0x1E, 0, 0x3D, 1, 0x28);
                        setFields(0x220F14u, 0x28, 0, 0x3E, 1, 0x28);
                        break;
                    case 0x260:
                        recA = record(0x19BC);
                        recB = record(0x19C0);
                        if (gameLevel(0x220EA8u) >= 2 && (irand(0x220EBCu) & 1) != 0)
                        {
                            recB = record(0x19C4);
                        }
                        timerA() = 0x46;
                        storeMotionParams(0x220EF8u, 0x3C, 0, 0x3D, 1, 0x28);
                        setFields(0x220F14u, 0x50, 0, 0x3E, 1, 0x28);
                        break;
                    case 0x205:
                    case 0x207:
                    case 0x224:
                        recA = record(0x15E4);
                        recB = record(0x15E8);
                        if (gameLevel(0x220F3Cu) == 5)
                        {
                            recB = record(0x15EC);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x220F78u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x241:
                        recA = record(0x3A64);
                        recB = record(0x3A68);
                        if (gameLevel(0x220FACu) == 5)
                        {
                            recB = record(0x3A6C);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x220FE8u, 5, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221004u, 0xA, 3, 0x3C, 0xFFFFFFFFu, 0);
                        break;
                    case 0x206:
                    case 0x208:
                        recA = record(0x15E4);
                        recB = record(0x15E8);
                        if (gameLevel(0x22102Cu) == 5)
                        {
                            recB = record(0x15EC);
                        }
                        timerA() = 0x32;
                        storeMotionParams(0x221068u, 5, 0, 0x3D, 0, 0xF0);
                        setFields(0x221270u, 0xA, 0, 0x3E, 0, 0xF0);
                        break;
                    case 0x209:
                        fxFollow = weapon375();
                        fxKind = 0x61;
                        fxNo = 0x10;
                        fxMode = 2;
                        if ((irand(0x221090u) & 1) != 0)
                        {
                            recA = record(0x34D0);
                            recB = record(0x34D4);
                            if (gameLevel(0x2210B8u) == 5)
                            {
                                recB = record(0x34D8);
                            }
                            else
                            {
                                fxNo = 0xF;
                            }
                            timerA() = 0x5A;
                            storeMotionParams(0x2210F4u, 0x1E, 0x16, 0x37, 0, 0xF0);
                            setFields(0x221270u, 0x32, 0x16, 0x3E, 0, 0xF0);
                        }
                        else
                        {
                            recA = record(0x34C4);
                            recB = record(0x34C8);
                            if (gameLevel(0x221120u) == 5)
                            {
                                fxNo = 0xE;
                                recB = record(0x34CC);
                            }
                            else
                            {
                                fxNo = 0xD;
                            }
                            timerA() = 0x5A;
                            storeMotionParams(0x221160u, 0x1E, 0x16, 0x37, 0, 0xF0);
                            setFields(0x221270u, 0x32, 0x17, 0x3E, 0, 0xF0);
                        }
                        break;
                    case 0x21F:
                        fxKind = 0x77;
                        fxNo = 0xD;
                        fxMode = 2;
                        fxFollow = weapon375();
                        if ((irand(0x221184u) & 1) != 0)
                        {
                            recA = record(0x3550);
                            recB = record(0x3554);
                            if (gameLevel(0x2211ACu) == 5)
                            {
                                recB = record(0x3558);
                            }
                            else
                            {
                                fxNo = 0xC;
                            }
                            timerA() = 0x5A;
                            storeMotionParams(0x2211E8u, 0x14, 0x18, 0x37, 0, 0xF0);
                            setFields(0x221270u, 0x1E, 0x18, 0x3E, 0, 0xF0);
                        }
                        else
                        {
                            recA = record(0x3570);
                            recB = record(0x3574);
                            if (gameLevel(0x221214u) == 5)
                            {
                                fxNo = 0x12;
                                recB = record(0x3578);
                            }
                            else
                            {
                                fxNo = 0x11;
                            }
                            timerA() = 0x5A;
                            storeMotionParams(0x221254u, 0x14, 0x16, 0x37, 0, 0xF0);
                            setFields(0x221270u, 0x1E, 0x17, 0x3E, 0, 0xF0);
                        }
                        break;
                    case 0x275:
                    case 0x276:
                        if ((emFlags2() & 0x80) != 0)
                        {
                            recA = record(0x22EC);
                            recB = record(0x22F0);
                            if (gameLevel(0x2212A4u) == 5)
                            {
                                recB = record(0x22F4);
                            }
                            storeMotionParamsBoth(0x2212D4u, 0x32, 0xA, 0x3E, 0xFFFFFFFFu, 0);
                            unk5F8() = 0;
                        }
                        else
                        {
                            // retail's level 5 alternate is the same motion
                            recA = record(0x2304);
                            recB = record(0x2308);
                            if (gameLevel(0x2212F8u) == 5)
                            {
                                recB = record(0x2308);
                            }
                            timerA() = 0x37;
                            unk5F8() = 1;
                        }
                        timer2() = 40.0f;
                        break;
                    case 0x223:
                        recA = record(0x2DD0);
                        recB = record(0x2DD4);
                        if (gameLevel(0x221358u) == 5)
                        {
                            recB = record(0x2DD8);
                        }
                        timerA() = 0x4B;
                        if (gameLevel(0x22137Cu) == 5)
                        {
                            timerA() = 0x3A;
                        }
                        storeMotionParams(0x2213A4u, 0x14, 0x2E, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221470u, 0x1E, 0x2D, 0x3E, 0xFFFFFFFFu, 0);
                        timer2() = 30.0f;
                        break;
                    case 0x256:
                    case 0x27E:
                        // the second motion is 0x2C68, not 0x2C64
                        if (emNo() == 0x256 || (irand(0x2213CCu) & 1) != 0)
                        {
                            recA = record(0x2C60);
                            recB = record(0x2C68);
                            timerA() = 0x50;
                            mode = 3;
                            storeMotionParams(0x221454u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221470u, 0x32, 2, 0x3E, 0xFFFFFFFFu, 0);
                            timer2() = 30.0f;
                        }
                        else
                        {
                            recA = record(0x29D8);
                            recB = record(0x29DC);
                            timerA() = 0x28;
                            mode = 3;
                            storeMotionParams(0x221454u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            setFields(0x221470u, 0x32, 2, 0x3E, 0xFFFFFFFFu, 0);
                            timer2() = 30.0f;
                        }
                        break;
                    case 0x218:
                    case 0x246:
                        switch (irand(0x221488u) & 3)
                        {
                        default:
                        case 0:
                            storeMotionParamsBoth(0x2214CCu, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            recA = record(0x3B60);
                            recB = record(0x3B64);
                            if (gameLevel(0x2214ECu) == 5)
                            {
                                recB = record(0x3B68);
                            }
                            timerA() = 0x4B;
                            break;
                        case 1:
                            storeMotionParamsBoth(0x221528u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            recA = record(0x3B6C);
                            recB = record(0x3B70);
                            if (gameLevel(0x221548u) == 5)
                            {
                                recB = record(0x3B74);
                            }
                            timerA() = 0x50;
                            break;
                        case 2:
                            storeMotionParamsBoth(0x221584u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            recA = record(0x3B78);
                            recB = record(0x3B7C);
                            if (gameLevel(0x2215A4u) == 5)
                            {
                                recB = record(0x3B80);
                            }
                            timerA() = 0x6E;
                            break;
                        case 3:
                            storeMotionParamsBoth(0x2215DCu, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                            recA = record(0x3B84);
                            recB = record(0x3B88);
                            if (gameLevel(0x2215FCu) == 5)
                            {
                                recB = record(0x3B8C);
                            }
                            timerA() = 0x5F;
                            break;
                        }
                        break;
                    case 0x247:
                        recA = record(0x3C38);
                        recB = record(0x3C3C);
                        if (gameLevel(0x221640u) == 5)
                        {
                            recB = record(0x3C40);
                        }
                        timerA() = 0x32;
                        storeMotionParamsBoth(0x22167Cu, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x278:
                    case 0x279:
                        recA = record(0x2024);
                        recB = record(0x2028);
                        if (gameLevel(0x2216A4u) == 5)
                        {
                            recB = record(0x202C);
                        }
                        timerA() = 0x64;
                        storeMotionParams(0x2216E0u, 0xA, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x2216FCu, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    }
                    timerC() = 0;
                    startMotion(0x221720u, recA, recB, mode, 0.0f, sel);
                    if ((fxKind != 0x4E2))
                    {
                        render(0x221744u, fxKind, fxNo, 0, fxMode, fxFollow);
                    }
                    timer() = rotY();
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v0
                    // falls through
                case 1:
                    if (flt(0.0f, timer2()))
                    {
                        emFlags() = emFlags() | 0x800000;
                        timer2() = fsub(timer2(), speedRate());
                    }
                    if (emNo() == 0x208 && fx4() != 0 && call(0x1D0B08u, 0x2217B0u, {word(static_cast<uint32_t>(fx4()))}) == 0)
                    {
                        emFlags() = emFlags() | 0x80000000u;
                    }
                    left = exactLoad(view::cEm00Layout::timerA); // [fr] km_fps60_em_cd_s1_5f0
                    if (left != 0u)
                    {
                        from = pos();
                        timerA() = static_cast<int32_t>(left - 1u);
                        genePos = playerPos(0x2217E0u);
                        angle = turnDest(0x221804u, from, timer(), genePos, fmul(speedRate(), 0.09817477f));
                        timer() = fadd(timer(), angle);
                        timer() = adjustTheta(0x22181Cu, timer());
                        rotY() = fadd(rotY(), angle);
                        rotY() = adjustTheta(0x221834u, rotY());
                    }
                    if (moveMotion(0x221840u) != 0)
                    {
                        call(fn::kNullRotation, 0x2232C8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2232D4u, {this->s()}, {1.0f});
                        call(0x2705D8u, 0x2232DCu, {this->s()});
                        return;
                    }
                    call(fn::kNullRotation, 0x222024u, {this->s()}, {1.0f});
                    call(fn::kNullSpeed, 0x222030u, {this->s()}, {1.0f});
                    break;
                case 2:
                    unk1864() = 0u;
                    timer2() = 0.0f;
                    timerB() = 1;
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x221868u, {this->s()})));
                    switch (emNo())
                    {
                    default:
                        recA = record(0x1C7C);
                        recB = record(0x1C80);
                        if (gameLevel(0x2218B8u) == 5)
                        {
                            recB = record(0x1C84);
                        }
                        storeMotionParams(0x221C58u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221C74u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x222:
                        recA = record(0x1C7C);
                        recB = record(0x1C88);
                        if (gameLevel(0x221900u) == 5)
                        {
                            recB = record(0x1C8C);
                        }
                        storeMotionParams(0x221C58u, 5, 0, 0x3D, 0xFFFFFFFFu, 0);
                        setFields(0x221C74u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x221:
                        recA = record(0x1C7C);
                        recB = record(0x1C80);
                        if (gameLevel(0x221948u) == 5)
                        {
                            recB = record(0x1C84);
                        }
                        storeMotionParams(0x221BE0u, 5, 0, 0x3D, 0, 0xF0);
                        setFields(0x221BFCu, 0xA, 0, 0x3E, 0, 0xF0);
                        break;
                    case 0x20B:
                        recA = record(0x1DC0);
                        recB = record(0x1DC4);
                        if (gameLevel(0x221990u) == 5)
                        {
                            recB = record(0x1DC8);
                        }
                        storeMotionParams(0x2219C0u, 5, 0, 0x37, 0, 0x111);
                        setFields(0x2219DCu, 0xA, 0, 0x3E, 0, 0x111);
                        break;
                    case 0x242:
                    case 0x243:
                        recA = record(0x3614);
                        recB = record(0x3618);
                        if (gameLevel(0x221A04u) == 5)
                        {
                            recB = record(0x361C);
                        }
                        storeMotionParams(0x221C58u, 5, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221C74u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x244:
                        recA = record(0x3638);
                        recB = record(0x363C);
                        if (gameLevel(0x221A3Cu) == 5)
                        {
                            recB = record(0x3640);
                        }
                        storeMotionParams(0x221C58u, 5, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221C74u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x260:
                        recA = record(0x30E4);
                        recB = record(0x30E8);
                        if (gameLevel(0x221A74u) == 5)
                        {
                            recB = record(0x30EC);
                        }
                        storeMotionParamsBoth(0x221AA4u, 0x1E, 0x32, 0x3E, 0xFFFFFFFFu, 0);
                        timer2() = 45.0f;
                        break;
                    case 0x223:
                        recA = record(0x2DDC);
                        recB = record(0x2DE0);
                        if (gameLevel(0x221AD4u) == 5)
                        {
                            recB = record(0x2DE4);
                        }
                        storeMotionParams(0x221B04u, 5, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221B20u, 0xA, 3, 0x3E, 0xFFFFFFFFu, 0);
                        timer2() = 30.0f;
                        break;
                    case 0x21F:
                        recA = record(0x357C);
                        recB = record(0x3580);
                        if (gameLevel(0x221B50u) == 5)
                        {
                            recB = record(0x3584);
                        }
                        storeMotionParams(0x221B80u, 0xF, 0x16, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221C74u, 0xF, 0x16, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x225:
                    case 0x24D:
                        recA = record(0x3CE0);
                        recB = record(0x3CE4);
                        if (gameLevel(0x221BB0u) == 5)
                        {
                            recB = record(0x3CE8);
                        }
                        storeMotionParams(0x221BE0u, 0xA, 0, 0x37, 0, 0xF0);
                        setFields(0x221BFCu, 0xA, 0, 0x3E, 0, 0xF0);
                        break;
                    case 0x204:
                    case 0x25B:
                        recA = record(0x23C);
                        recB = record(0x240);
                        if (gameLevel(0x221C24u) == 5)
                        {
                            recB = record(0x244);
                        }
                        storeMotionParams(0x221C58u, 5, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x221C74u, 0xA, 0, 0x3E, 0xFFFFFFFFu, 0);
                        break;
                    case 0x218:
                        recA = record(0x3B90);
                        recB = record(0x3B94);
                        if (gameLevel(0x221C9Cu) == 5)
                        {
                            recB = record(0x3B98);
                        }
                        storeMotionParamsBoth(0x221CCCu, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    case 0x21A:
                    case 0x21B:
                    case 0x21C:
                    case 0x21D:
                    case 0x21E:
                    case 0x22C:
                    case 0x22D:
                    case 0x22E:
                    case 0x22F:
                    case 0x248:
                    case 0x249:
                    case 0x24C:
                    case 0x24E:
                    case 0x25A:
                        recA = record(0x11DC);
                        recB = record(0x11E0);
                        if (gameLevel(0x221CF4u) == 5)
                        {
                            recB = record(0x11E4);
                        }
                        storeMotionParamsBoth(0x221D24u, 0xA, 9, 0x37, 0xFFFFFFFFu, 0);
                        break;
                    }
                    if (unk6EC() != 0)
                    {
                        recA = record(0x4C0);
                        recB = record(0x4C4);
                        if (gameLevel(0x221D4Cu) == 5)
                        {
                            recB = record(0x4C8);
                        }
                        // weapon 0x368 has its own entry with the default swing
                        switch (actorId(unk6EC()))
                        {
                        default:
                        case 0x361:
                            storeMotionParams(0x221EA8u, 0x14, 0x13, 0x3A, 0, 0x111);
                            setFields(0x221EC4u, 0x28, 0x12, 0x3B, 0, 0x111);
                            break;
                        case 0x362:
                            storeMotionParams(0x221DECu, 0x14, 0x13, 0x3A, 0, 0x112);
                            setFields(0x221E08u, 0x28, 0x12, 0x3B, 0, 0x112);
                            break;
                        case 0x3B7:
                        case 0x363:
                            storeMotionParams(0x221E28u, 0x14, 0x13, 0x3A, 0, 0x11D);
                            setFields(0x221E44u, 0x28, 0x12, 0x3B, 0, 0x11D);
                            break;
                        case 0x380:
                            storeMotionParams(0x221E68u, 5, 0x13, 0x3A, 0, 0xEA);
                            setFields(0x221E84u, 0xA, 0x12, 0x3B, 0, 0xEA);
                            break;
                        case 0x368:
                            storeMotionParams(0x221EA8u, 0x14, 0x13, 0x3A, 0, 0x111);
                            setFields(0x221EC4u, 0x28, 0x12, 0x3B, 0, 0x111);
                            break;
                        case 0x379:
                            storeMotionParams(0x221EE4u, 0x14, 0x13, 0x38, 0, 0x112);
                            setFields(0x221F00u, 0x28, 0x12, 0x39, 0, 0x112);
                            break;
                        }
                    }
                    timerC() = 0;
                    startMotion(0x221F24u, recA, recB, 5, 0.0f, sel);
                    timer() = rotY();
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v0
                    // falls through
                case 3:
                    {
                        from = pos();
                        genePos = playerPos(0x221F40u);
                        angle = turnDest(0x221F64u, from, timer(), genePos, fmul(speedRate(), 0.09817477f));
                        timer() = fadd(timer(), angle);
                        timer() = adjustTheta(0x221F7Cu, timer());
                        rotY() = fadd(rotY(), angle);
                        rotY() = adjustTheta(0x221F94u, rotY());
                    }
                    if (flt(0.0f, timer2()))
                    {
                        emFlags() = emFlags() | 0x800000;
                        timer2() = fsub(timer2(), speedRate());
                    }
                    if (moveMotion(0x221FD4u) != 0)
                    {
                        if (call(0x293120u, 0x221FE8u, {word(kManage)}) != 0 || call(0x293100u, 0x221FF8u, {word(kManage)}) != 0)
                        {
                            step() = 6u;
                            break;
                        }
                        step() = 4u;
                    }
                    call(fn::kNullRotation, 0x222024u, {this->s()}, {1.0f});
                    call(fn::kNullSpeed, 0x222030u, {this->s()}, {1.0f});
                    break;
                case 4:
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x222040u, {this->s()})));
                    if (unk6EC() != 0)
                    {
                        recA = record(0x4CC);
                        if (gameLevel(0x222068u) == 5)
                        {
                            startMotion(0x222098u, recA, record(0x4D0), 2, 0.0f, sel);
                            render(0x2220ECu, 0x58, 0x81, 0, 2, unk6EC());
                        }
                        else
                        {
                            startMotion(0x2220D0u, recA, record(0x4D0), 2, 0.0f, sel);
                            render(0x2220ECu, 0x58, 0x7C, 0, 2, unk6EC());
                        }
                    }
                    else
                    {
                        switch (emNo())
                        {
                        default:
                            recA = record(0x1C90);
                            recB = record(0x1C94);
                            if (gameLevel(0x222144u) == 5)
                            {
                                recB = record(0x1C98);
                            }
                            break;
                        case 0x222:
                            recA = record(0x1C90);
                            recB = record(0x1C9C);
                            if (gameLevel(0x222180u) == 5)
                            {
                                recB = record(0x1CA0);
                            }
                            break;
                        case 0x20B:
                            recA = record(0x1DCC);
                            recB = record(0x1DD0);
                            if (gameLevel(0x2221BCu) == 5)
                            {
                                recB = record(0x1DD4);
                            }
                            break;
                        case 0x242:
                        case 0x243:
                            recA = record(0x3620);
                            recB = record(0x3624);
                            if (gameLevel(0x2221F8u) == 5)
                            {
                                recB = record(0x3628);
                            }
                            break;
                        case 0x244:
                            recA = record(0x3644);
                            recB = record(0x3648);
                            if (gameLevel(0x222234u) == 5)
                            {
                                recB = record(0x364C);
                            }
                            break;
                        case 0x260:
                            recA = record(0x30F0);
                            recB = record(0x30F4);
                            if (gameLevel(0x222270u) == 5)
                            {
                                recB = record(0x30F8);
                            }
                            break;
                        case 0x223:
                            recA = record(0x2DE8);
                            recB = record(0x2DEC);
                            if (gameLevel(0x2222ACu) == 5)
                            {
                                recB = record(0x2DF0);
                            }
                            break;
                        case 0x21F:
                            fxFollow = weapon375();
                            fxKind = 0x77;
                            fxNo = 0x14;
                            fxMode = 2;
                            recA = record(0x3588);
                            recB = record(0x358C);
                            if (gameLevel(0x2222FCu) == 5)
                            {
                                recB = record(0x3590);
                            }
                            else
                            {
                                fxNo = 0x13;
                            }
                            break;
                        case 0x225:
                        case 0x24D:
                            recA = record(0x3CEC);
                            recB = record(0x3CF0);
                            if (gameLevel(0x222338u) == 5)
                            {
                                recB = record(0x3CF4);
                            }
                            break;
                        case 0x204:
                        case 0x25B:
                            recA = record(0x248);
                            recB = record(0x24C);
                            if (gameLevel(0x222374u) == 5)
                            {
                                recB = record(0x250);
                            }
                            break;
                        case 0x218:
                            recA = record(0x3B9C);
                            recB = record(0x3BA0);
                            if (gameLevel(0x2223B0u) == 5)
                            {
                                recB = record(0x3BA4);
                            }
                            break;
                        case 0x21A:
                        case 0x21B:
                        case 0x21C:
                        case 0x21D:
                        case 0x21E:
                        case 0x22C:
                        case 0x22D:
                        case 0x22E:
                        case 0x22F:
                        case 0x248:
                        case 0x249:
                        case 0x24C:
                        case 0x24E:
                        case 0x25A:
                            recA = record(0x11E8);
                            recB = record(0x11EC);
                            if (gameLevel(0x2223ECu) == 5)
                            {
                                recB = record(0x11F0);
                            }
                            break;
                        }
                        startMotion(0x222424u, recA, recB, 2, 0.0f, sel);
                        if ((fxKind != 0x4E2))
                        {
                            render(0x222448u, fxKind, fxNo, 0, fxMode, fxFollow);
                        }
                    }
                    unk568() = 1;
                    if (gameLevel(0x222458u) >= 3 && (irand(0x22246Cu) & 1) != 0)
                    {
                        unk568() = 2;
                    }
                    switch (emNo())
                    {
                    case 0x21A:
                    case 0x21B:
                    case 0x21C:
                    case 0x21D:
                    case 0x21E:
                    case 0x227:
                    case 0x228:
                    case 0x229:
                    case 0x22A:
                    case 0x22B:
                    case 0x22C:
                    case 0x22D:
                    case 0x22E:
                    case 0x22F:
                    case 0x23A:
                    case 0x248:
                    case 0x249:
                    case 0x24B:
                    case 0x24C:
                    case 0x24E:
                    case 0x25A:
                        if ((irand(0x2224B0u) & 1) != 0)
                        {
                            unk568() = static_cast<int16_t>(unk568() + 1);
                        }
                        break;
                    case 0x242:
                    case 0x243:
                    case 0x244:
                        switch (irand(0x2224D0u) % 3)
                        {
                        case 0:
                        default:
                            unk568() = 3;
                            break;
                        case 1:
                            unk568() = 4;
                            break;
                        case 2:
                            unk568() = 5;
                            break;
                        }
                        break;
                    case 0x223:
                    case 0x260:
                        unk568() = 2;
                        if (gameLevel(0x222508u) >= 3 && (irand(0x22251Cu) & 1) != 0)
                        {
                            unk568() = 3;
                        }
                        break;
                    case 0x21F:
                        switch (irand(0x222538u) % 3)
                        {
                        case 0:
                        default:
                            unk568() = 3;
                            break;
                        case 1:
                            unk568() = 4;
                            break;
                        case 2:
                            unk568() = 5;
                            break;
                        }
                        break;
                    }
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v0
                    // falls through
                case 5:
                    {
                        from = pos();
                        genePos = playerPos(0x222588u);
                        angle = turnDest(0x2225ACu, from, timer(), genePos, fmul(speedRate(), 0.09817477f));
                        timer() = fadd(timer(), angle);
                        timer() = adjustTheta(0x2225C4u, timer());
                        rotY() = fadd(rotY(), angle);
                        rotY() = adjustTheta(0x2225DCu, rotY());
                    }
                    if (moveMotion(0x2225E8u) != 0)
                    {
                        unk568() = static_cast<int16_t>(unk568() - 1);
                        if (emNo() != 0x260)
                        {
                            if (unk568() <= 0 || flt(16.0f, playerDist()))
                            {
                                step() = 6u;
                            }
                        }
                        else if (unk568() <= 0)
                        {
                            step() = 6u;
                        }
                        if (unk1864() != 0)
                        {
                            step() = 6u;
                        }
                        if (call(0x293120u, 0x22266Cu, {word(kManage)}) != 0 || call(0x293100u, 0x22267Cu, {word(kManage)}) != 0)
                        {
                            step() = 6u;
                        }
                    }
                    if (emNo() == 0x204)
                    {
                        call(fn::kNullRotation, 0x2226A8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2226B8u, {this->s()}, {2.0f});
                    }
                    else
                    {
                        call(fn::kNullRotation, 0x2226D0u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2226DCu, {this->s()}, {1.0f});
                    }
                    if (emNo() == 0x260)
                    {
                        if ((seqFlags() & 1) != 0 && call(0x270DB0u, 0x222704u, {this->s()}) != 0)
                        {
                            gene = getPlayer(0x222714u);
                            call(0x129718u, 0x222724u, {word(gene), this->s(), word(0xB)});
                            setAction(0, 0x5C, 0);
                            return;
                        }
                        seqFlags() = static_cast<uint16_t>(seqFlags() & 0xFFFE);
                    }
                    break;
                case 6:
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x222740u, {this->s()})));
                    if (unk6EC() != 0)
                    {
                        recA = record(0x4E0);
                        switch (actorId(unk6EC()))
                        {
                        default:
                        case 0x361:
                        case 0x363:
                        case 0x380:
                        case 0x3B7:
                            if (gameLevel(0x222798u) == 5)
                            {
                                startMotion(0x2227C8u, recA, record(0x4E4), 2, 0.0f, sel);
                                render(0x222880u, 0x58, 0x82, 0, 2, unk6EC());
                            }
                            else
                            {
                                startMotion(0x222864u, recA, record(0x4E4), 2, 0.0f, sel);
                                render(0x222880u, 0x58, 0x7D, 0, 2, unk6EC());
                            }
                            break;
                        case 0x362:
                        case 0x368:
                        case 0x379:
                            if (gameLevel(0x2227FCu) == 5)
                            {
                                startMotion(0x22282Cu, recA, record(0x4E8), 2, 0.0f, sel);
                                render(0x222880u, 0x58, 0x82, 0, 2, unk6EC());
                            }
                            else
                            {
                                startMotion(0x222864u, recA, record(0x4E8), 2, 0.0f, sel);
                                render(0x222880u, 0x58, 0x7D, 0, 2, unk6EC());
                            }
                            break;
                        }
                    }
                    else
                    {
                        switch (emNo())
                        {
                        default:
                            recA = record(0x1CA4);
                            recB = record(0x1CA8);
                            if (gameLevel(0x2228D4u) == 5)
                            {
                                recB = record(0x1CAC);
                            }
                            break;
                        case 0x222:
                            recA = record(0x1CA4);
                            recB = record(0x1CB0);
                            if (gameLevel(0x22290Cu) == 5)
                            {
                                recB = record(0x1CB4);
                            }
                            break;
                        case 0x20B:
                            recA = record(0x1DD8);
                            recB = record(0x1DDC);
                            if (gameLevel(0x222944u) == 5)
                            {
                                recB = record(0x1DE0);
                            }
                            break;
                        case 0x242:
                        case 0x243:
                            recA = record(0x362C);
                            recB = record(0x3630);
                            if (gameLevel(0x22297Cu) == 5)
                            {
                                recB = record(0x3634);
                            }
                            break;
                        case 0x244:
                            recA = record(0x3650);
                            recB = record(0x3654);
                            if (gameLevel(0x2229B4u) == 5)
                            {
                                recB = record(0x3658);
                            }
                            break;
                        case 0x260:
                            recA = record(0x30FC);
                            recB = record(0x3100);
                            break;
                        case 0x223:
                            recA = record(0x2DF4);
                            recB = record(0x2DF8);
                            if (gameLevel(0x222A04u) == 5)
                            {
                                recB = record(0x2DFC);
                            }
                            break;
                        case 0x21F:
                            fxFollow = weapon375();
                            fxKind = 0x77;
                            fxNo = 0x16;
                            fxMode = 2;
                            recA = record(0x3594);
                            recB = record(0x3598);
                            if (gameLevel(0x222A50u) == 5)
                            {
                                recB = record(0x359C);
                            }
                            else
                            {
                                fxNo = 0x15;
                            }
                            break;
                        case 0x225:
                        case 0x24D:
                            recA = record(0x3CF8);
                            recB = record(0x3CFC);
                            if (gameLevel(0x222A88u) == 5)
                            {
                                recB = record(0x3D00);
                            }
                            break;
                        case 0x204:
                        case 0x25B:
                            recA = record(0x254);
                            recB = record(0x258);
                            if (gameLevel(0x222AC0u) == 5)
                            {
                                recB = record(0x25C);
                            }
                            break;
                        case 0x218:
                            recA = record(0x3BA8);
                            recB = record(0x3BAC);
                            if (gameLevel(0x222AF8u) == 5)
                            {
                                recB = record(0x3BB0);
                            }
                            break;
                        case 0x21A:
                        case 0x21B:
                        case 0x21C:
                        case 0x21D:
                        case 0x21E:
                        case 0x22C:
                        case 0x22D:
                        case 0x22E:
                        case 0x22F:
                        case 0x248:
                        case 0x249:
                        case 0x24C:
                        case 0x24E:
                        case 0x25A:
                            recA = record(0x11F4);
                            recB = record(0x11F8);
                            if (gameLevel(0x222B30u) == 5)
                            {
                                recB = record(0x11FC);
                            }
                            break;
                        }
                        startMotion(0x222B68u, recA, recB, 2, 0.0f, sel);
                        if ((fxKind != 0x4E2))
                        {
                            render(0x222B8Cu, fxKind, fxNo, 0, fxMode, fxFollow);
                        }
                    }
                    timerA() = 0xA;
                    unk1864() = 0u;
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v1
                    // falls through
                case 7:
                    left = exactLoad(view::cEm00Layout::timerA); // [fr] km_fps60_em_cd_s1_5f0
                    if (left != 0u)
                    {
                        from = pos();
                        timerA() = static_cast<int32_t>(left - 1u);
                        genePos = playerPos(0x222BBCu);
                        angle = turnDest(0x222BE0u, from, timer(), genePos, fmul(speedRate(), 0.09817477f));
                        timer() = fadd(timer(), angle);
                        timer() = adjustTheta(0x222BF8u, timer());
                        rotY() = fadd(rotY(), angle);
                        rotY() = adjustTheta(0x222C10u, rotY());
                    }
                    if (moveMotion(0x222C1Cu) != 0)
                    {
                        switch (emNo())
                        {
                        case 0x220:
                        case 0x221:
                        case 0x222:
                            setAction(0, 0x12, 1);
                            return;
                            // retail's jump table also lists these enemies, with nothing to do
                        case 0x20B:
                        case 0x21A:
                        case 0x21B:
                        case 0x21C:
                        case 0x21D:
                        case 0x21E:
                        case 0x22C:
                        case 0x22D:
                        case 0x22E:
                        case 0x22F:
                        case 0x248:
                        case 0x249:
                        case 0x24C:
                        case 0x24E:
                        case 0x25A:
                            break;
                        }
                        call(fn::kNullRotation, 0x2232C8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2232D4u, {this->s()}, {1.0f});
                        call(0x2705D8u, 0x2232DCu, {this->s()});
                        return;
                    }
                    call(fn::kNullRotation, 0x222C74u, {this->s()}, {1.0f});
                    call(fn::kNullSpeed, 0x222C80u, {this->s()}, {1.0f});
                    if (unk1864() != 0)
                    {
                        timerB() = 0;
                    }
                    break;
                case 8:
                    unk1864() = 0u;
                    timerB() = 1;
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x222CA8u, {this->s()})));
                    if (flt(4.0f, playerDist()))
                    {
                        recA = record(0x2B0C);
                        recB = record(0x2B10);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2B14);
                        }
                        timerA() = 0x32;
                        storeMotionParamsBoth(0x222D80u, 0x28, 0, 0x37, 0xFFFFFFFFu, 0);
                    }
                    else if (emNo() == 0x256 || (irand(0x222D28u) & 1) != 0)
                    {
                        recA = record(0x2A50);
                        recB = record(0x2A54);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2A58);
                        }
                        timerA() = 0x32;
                        storeMotionParamsBoth(0x222D80u, 0xF, 0, 0x3D, 0xFFFFFFFFu, 0);
                    }
                    else
                    {
                        recA = record(0x2B58);
                        recB = record(0x2B5C);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2B60);
                        }
                        timerA() = 0x32;
                        storeMotionParamsBoth(0x222DD4u, 0xF, 0, 0x3D, 0xFFFFFFFFu, 0);
                    }
                    startMotion(0x222DF4u, recA, recB, 3, 0.0f, sel);
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v0
                    // falls through
                case 9:
                    left = exactLoad(view::cEm00Layout::timerA); // [fr] km_fps60_em_cd_s1_5f0
                    if (left != 0u)
                    {
                        timerA() = static_cast<int32_t>(left - 1u);
                        genePos = playerPos(0x222E14u);
                        turnTo(0x222E34u, genePos, 0.19634955f);
                    }
                    if (moveMotion(0x222E3Cu) != 0)
                    {
                        call(fn::kNullRotation, 0x2232C8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2232D4u, {this->s()}, {1.0f});
                        call(0x2705D8u, 0x2232DCu, {this->s()});
                        return;
                    }
                    call(fn::kNullRotation, 0x222E58u, {this->s()}, {1.0f});
                    call(fn::kNullSpeed, 0x222E64u, {this->s()}, {1.0f});
                    if ((seqFlags() & 0x10) != 0)
                    {
                        if (flt(playerDist(), 16.0f) && flt(6.25f, playerDist()) && (irand(0x222EB8u) & 1) != 0)
                        {
                            if ((irand(0x222ECCu) & 1) != 0)
                            {
                                setAction(0, 0x4B, 0);
                            }
                            else
                            {
                                setAction(0, 0x17, 0);
                            }
                            break;
                        }
                        if ((irand(0x222EE8u) & 1) != 0)
                        {
                            setAction(0, 0x4B, 0);
                            return;
                        }
                        step() = static_cast<uint8_t>(step() + 1);
                        return;
                    }
                    break;
                case 10:
                    unk1864() = 0u;
                    timerB() = 1;
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x222F2Cu, {this->s()})));
                    if ((irand(0x222F34u) & 1) != 0)
                    {
                        storeMotionParams(0x222F58u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                        setFields(0x222F74u, 0x1E, 0, 0x37, 0xFFFFFFFFu, 0);
                        recA = record(0x2B18);
                        recB = record(0x2B1C);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2B20);
                        }
                        timerA() = 0x32;
                    }
                    else if (emNo() == 0x256 || (irand(0x222FB8u) & 1) != 0)
                    {
                        storeMotionParamsBoth(0x222FDCu, 0xF, 0, 0x3D, 0xFFFFFFFFu, 0);
                        recA = record(0x2A5C);
                        recB = record(0x2A60);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2A64);
                        }
                        timerA() = 0x32;
                    }
                    else
                    {
                        storeMotionParamsBoth(0x223020u, 0xF, 0, 0x3D, 0xFFFFFFFFu, 0);
                        recA = record(0x2B64);
                        recB = record(0x2B68);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2B6C);
                        }
                        timerA() = 0x32;
                    }
                    startMotion(0x223074u, recA, recB, 3, 0.0f, sel);
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v0
                    // falls through
                case 11:
                    left = exactLoad(view::cEm00Layout::timerA); // [fr] km_fps60_em_cd_s1_5f0
                    if (left != 0u)
                    {
                        timerA() = static_cast<int32_t>(left - 1u);
                        genePos = playerPos(0x223094u);
                        turnTo(0x2230B4u, genePos, 0.19634955f);
                    }
                    if (moveMotion(0x2230BCu) != 0)
                    {
                        call(fn::kNullRotation, 0x2232C8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2232D4u, {this->s()}, {1.0f});
                        call(0x2705D8u, 0x2232DCu, {this->s()});
                        return;
                    }
                    call(fn::kNullRotation, 0x2230D8u, {this->s()}, {1.0f});
                    call(fn::kNullSpeed, 0x2230E4u, {this->s()}, {1.0f});
                    if ((seqFlags() & 0x10) != 0 && flt(playerDist(), 16.0f))
                    {
                        if (flt(6.25f, playerDist()) && (irand(0x223138u) & 1) != 0)
                        {
                            if ((irand(0x22314Cu) % 3) == 0)
                            {
                                setAction(0, 0x4B, 0);
                            }
                            else
                            {
                                setAction(0, 0x17, 0);
                            }
                        }
                        else
                        {
                            step() = static_cast<uint8_t>(step() + 1);
                        }
                    }
                    break;
                case 12:
                    unk1864() = 0u;
                    timerB() = 1;
                    sel = static_cast<uint16_t>(static_cast<uint16_t>(call(0x276468u, 0x2231A0u, {this->s()})));
                    if ((irand(0x2231A8u) & 1) != 0)
                    {
                        storeMotionParamsBoth(0x2231CCu, 0x32, 0, 0x3E, 0xFFFFFFFFu, 0);
                        recA = record(0x2B34);
                        recB = record(0x2B38);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2B3C);
                        }
                        timerA() = 0x32;
                    }
                    else
                    {
                        storeMotionParamsBoth(0x223210u, 0x32, 0, 0x3E, 0xFFFFFFFFu, 0);
                        recA = record(0x2A8C);
                        recB = record(0x2A90);
                        if ((emFlags2() & 0x4000000) != 0)
                        {
                            recB = record(0x2A94);
                        }
                        timerA() = 0x32;
                    }
                    startMotion(0x223264u, recA, recB, 3, 0.0f, sel);
                    nextStepInto(); // [fr] km_fps60_step_ft_s1_v0
                    // falls through
                case 13:
                    left = exactLoad(view::cEm00Layout::timerA); // [fr] km_fps60_em_cd_s1_5f0
                    if (left != 0u)
                    {
                        timerA() = static_cast<int32_t>(left - 1u);
                        genePos = playerPos(0x223284u);
                        turnTo(0x2232A4u, genePos, 0.19634955f);
                    }
                    if (moveMotion(0x2232ACu) != 0)
                    {
                        call(fn::kNullRotation, 0x2232C8u, {this->s()}, {1.0f});
                        call(fn::kNullSpeed, 0x2232D4u, {this->s()}, {1.0f});
                        call(0x2705D8u, 0x2232DCu, {this->s()});
                        return;
                    }
                    call(fn::kNullRotation, 0x2232F4u, {this->s()}, {1.0f});
                    call(fn::kNullSpeed, 0x223300u, {this->s()}, {1.0f});
                    break;
                }
                switch (emNo())
                {
                case 0x275:
                case 0x276:
                    if (unk5F8() != 0)
                    {
                        if ((seqFlags() & 2) != 0)
                        {
                            storeMotionParamsBoth(0x22334Cu, 0x1E, 0x26, 0x38, 0, 0xF5);
                        }
                        if ((seqFlags() & 1) != 0)
                        {
                            storeMotionParamsBoth(0x223374u, 0x1E, 0x27, 0x38, 0, 0xF5);
                        }
                        if ((seqFlags() & 3) == 3)
                        {
                            storeMotionParamsBoth(0x2233A4u, 0x32, 0x28, 0x38, 0, 0xF5);
                        }
                    }
                    break;
                }
                if (timerB() != 0)
                {
                    call(0x260B30u, 0x2233B8u, {this->s()});
                }
                if (gameLevel(0x2233C4u) >= 3 && call(0x26F1D8u, 0x2233D8u, {this->s()}) == 0 && unk1864() == 0 && (seqFlags() & 0x10) != 0 && call(0x262AA8u, 0x223400u, {this->s()}) != 0)
                {
                    return;
                }
                if ((seqFlags() & 3) != 0)
                {
                    timerC() = 1;
                }
                if (timerC() != 0)
                {
                    emFlags2() = emFlags2() & ~0x400;
                }
            }
        };

        template <class Env, template <class> class Fn>
        bool act(Env &env, R5900Context *ctx)
        {
            Fn<Env> h(env, ctx);
            if (!h.begin())
                return false;
            h.run();
            return h.leave();
        }
        template <template <class> class Fn>
        void add(const char *name, uint32_t address, uint32_t size)
        {
            kamite::native::registerFunction(
                handlerNative(name, address, size, "em_phases0", true, &guest::onFiber<&act<RealEnv, Fn>>, &act<ShadowEnv, Fn>));
        }
    }

    // Family "em_phases0" (KAMITE_NATIVE_OFF=em_phases0: the recompiled functions with their hooks).
    void registerBigBNatives()
    {
        add<A538>("func_0021A538", 0x21A538u, 0x5818u);
        add<Fd50>("func_0021FD50", 0x21FD50u, 0x3720u);
    }
}
