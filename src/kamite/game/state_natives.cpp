// The state handlers' natives (Native 60 FPS chat D, kamite/game/handler.h): one registration a family, so native.cpp has one
// line for all of them.

namespace kamite::game
{
    namespace gene
    {
        void registerMashNatives();     // gene/mash_moves.cpp
        void registerMashMoreNatives(); // gene/mash_more.cpp: the pit of room 700, the rush punch
    }

    namespace objects
    {
        void registerOmTickNatives();     // objects/om_ticks.cpp: the props' recoils, mode ticks and shakes
        void registerOmBreakNatives();    // objects/om_breaks.cpp: props breaking
        void registerOmBigBreakNatives(); // objects/om_big_breaks.cpp: ... the big ones
        void registerOmStateNatives();    // objects/om_states.cpp: the props' other states
    }
    namespace enemies // the hit reactions (modes 1 and 2)
    {
        void registerHitANatives(); // enemies/hit_a.cpp .. hit_e.cpp
        void registerHitBNatives();
        void registerHitCNatives();
        void registerHitDNatives();
        void registerHitENatives();
        void registerActANatives(); // enemies/act_a.cpp: grabs and throws of mode 0
    }
    namespace events
    {
        void registerArenaNatives(); // events/arena.cpp: the coliseum, the arena's waves, the dog race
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
    }
}
