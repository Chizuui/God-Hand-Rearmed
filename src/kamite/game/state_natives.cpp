// The state handlers' natives (Native 60 FPS chat D, kamite/game/handler.h): one registration a family, so native.cpp has one
// line for all of them.

namespace kamite::game
{
    namespace gene
    {
        void registerMashNatives();     // gene/mash_moves.cpp
        void registerMashMoreNatives(); // gene/mash_more.cpp: the pit of room 700, the rush punch
        void registerStatesANatives(); // gene/states_a.cpp: his throws, finishers and being held
        void registerStatesBNatives(); // gene/states_b.cpp: his God Hand and item states, 0x1101A8..0x116000
        void registerStatesCNatives(); // gene/states_c.cpp: his dispatcher, running, dodging and attacks
    }

    namespace objects
    {
        void registerOmTickNatives();     // objects/om_ticks.cpp: the props' recoils, mode ticks and shakes
        void registerOmBreakNatives();    // objects/om_breaks.cpp: props breaking
        void registerOmBigBreakNatives(); // objects/om_big_breaks.cpp: ... the big ones
        void registerOmStateNatives();    // objects/om_states.cpp: the props' other states
        void registerOmMoreNatives(); // objects/om_more.cpp: the props and weapons left after the first batches
    }
    namespace enemies // the hit reactions (modes 1 and 2)
    {
        void registerHitANatives(); // enemies/hit_a.cpp .. hit_e.cpp
        void registerHitBNatives();
        void registerHitCNatives();
        void registerHitDNatives();
        void registerHitENatives();
        void registerActANatives(); // enemies/act_a.cpp: grabs and throws of mode 0
        void registerClsANatives(); // enemies/cls_a.cpp: enemy classes' own states (0x277568..)
        void registerClsBNatives(); // enemies/cls_b.cpp: ... (0x27E3F8..)
        void registerActBNatives(); // enemies/act_b.cpp: attacks of mode 0
        void registerClsCNatives(); // enemies/cls_c.cpp: ... (0x285F78..)
        void registerActCNatives(); // enemies/act_c.cpp: more attacks of mode 0
        void registerActDNatives(); // enemies/act_d.cpp: bosses' and prompts' states of mode 0
        void registerActENatives(); // enemies/act_e.cpp: idling, circling and other states of mode 0
        void registerActFNatives(); // enemies/act_f.cpp: waiting, walking and turning in mode 0
        void registerBigANatives(); // enemies/big_a.cpp: the big handlers (standing and walking, two knock-backs)
        void registerDecisionNatives(); // enemies/attack_decision.cpp: the attack decision's small callees
        void registerDecideNatives();   // enemies/cEm00_decide.cpp: the attack decision func_00262AA8
        void registerChecksNatives();   // enemies/cEm00_checks.cpp: the jump chances, the knock-backs' wall test
        void registerDispatch0Natives(); // enemies/cEm00_dispatch0.cpp: mode 0's dispatcher (family em_core)
        void registerUpdateNatives();    // enemies/cEm00_update.cpp: the enemies' common update and its callees
        void registerSteps0Natives();    // enemies/cEm00_steps0.cpp: mode 0's common sub-steps (idle chooser, approach, turns)
        void registerBigBNatives();      // enemies/big_b.cpp: two big mode 0 handlers from the decomp's C (family em_phases0)
        void registerPhasesANatives();   // enemies/cEm00_phases_a.cpp: mode 0 phase handlers 0x224090..0x22F698
        void registerPhasesBNatives();   // enemies/cEm00_phases_b.cpp: mode 0 phase handlers 0x231300..0x248738
        void registerHitsFNatives();     // enemies/cEm00_hits_f.cpp: the hit reactions' handlers left (mode 1) and 0x24A0B0
        void registerKindsNatives();     // enemies/cEm00_kinds.cpp: enemy kinds' own code (class updates, swings, 0x2873B8)
    }
    namespace events
    {
        void registerArenaNatives(); // events/arena.cpp: the coliseum, the arena's waves, the dog race
        void registerCockpitNatives(); // events/cockpit.cpp: the HUD's and menus' own steps, Gene pummelled
    }

    void registerStateNatives()
    {
        gene::registerMashNatives();
        gene::registerMashMoreNatives();
        objects::registerOmTickNatives();
        objects::registerOmBreakNatives();
        objects::registerOmBigBreakNatives();
        objects::registerOmStateNatives();
        events::registerArenaNatives();
        enemies::registerHitANatives();
        enemies::registerHitBNatives();
        enemies::registerHitCNatives();
        enemies::registerHitDNatives();
        enemies::registerHitENatives();
        enemies::registerActANatives();
        enemies::registerClsANatives();
        enemies::registerClsBNatives();
        enemies::registerActBNatives();
        enemies::registerClsCNatives();
        enemies::registerActCNatives();
        enemies::registerActDNatives();
        enemies::registerActENatives();
        enemies::registerActFNatives();
        gene::registerStatesANatives();
        enemies::registerBigANatives();
        gene::registerStatesBNatives();
        gene::registerStatesCNatives();
        events::registerCockpitNatives();
        objects::registerOmMoreNatives();
        enemies::registerDecisionNatives();
        enemies::registerDecideNatives();
        enemies::registerChecksNatives();
        enemies::registerDispatch0Natives();
        enemies::registerUpdateNatives();
        enemies::registerSteps0Natives();
        enemies::registerBigBNatives();
        enemies::registerPhasesANatives();
        enemies::registerPhasesBNatives();
        enemies::registerHitsFNatives();
        enemies::registerKindsNatives();
    }
}
