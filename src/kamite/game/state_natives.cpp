// The state handlers' natives (Native 60 FPS chat D, kamite/game/handler.h): one registration a family, so native.cpp has one
// line for all of them.

namespace kamite::game
{
    namespace gene
    {
        void registerMashNatives(); // gene/mash_moves.cpp
    }

    void registerStateNatives()
    {
        gene::registerMashNatives();
    }
}
