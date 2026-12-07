// The state handlers' natives (Native 60 FPS chat D, kamite/game/handler.h): one registration a family, so native.cpp has one
// line for all of them.

namespace kamite::game
{
    namespace gene
    {
        void registerMashNatives(); // gene/mash_moves.cpp
    }

    namespace objects
    {
        void registerOmTickNatives();     // objects/om_ticks.cpp: the props' recoils, mode ticks and shakes
        void registerOmBreakNatives();    // objects/om_breaks.cpp: props breaking
        void registerOmBigBreakNatives(); // objects/om_big_breaks.cpp: ... the big ones
        void registerOmStateNatives();    // objects/om_states.cpp: the props' other states
    }
    namespace events
    {
        void registerArenaNatives(); // events/arena.cpp: the coliseum, the arena's waves, the dog race
    }

    void registerStateNatives()
    {
        gene::registerMashNatives();
        objects::registerOmTickNatives();
        objects::registerOmBreakNatives();
        objects::registerOmBigBreakNatives();
        objects::registerOmStateNatives();
        events::registerArenaNatives();
    }
}
