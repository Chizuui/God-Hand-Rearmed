// Native VU1 program: character + specular (spec: claude/native-vu1.md "Character + specular"). The game's
// microprogram at 0x00B8 of image eab1 (uploaded at 0x0000 with its init program) is the character program's batch
// (the same vertex layout, skinning, lighting, packet) plus a specular term: the blended normal against data 208,
// clamped to 0..1 and squared data 210.x times, multiplies the vertex alpha. The GS draws these batches with TEX0.TFX
// HIGHLIGHT2, which adds that alpha to the colour (the highlight) and takes the texture's alpha. The loop is
// character_batch.h's; this program differs in its normal (no + vf00, no ERLENG), the term, its cycles and end state.
#include "kamite/render/vu1_programs.h"
#include "kamite/render/character_batch.h"

namespace kamite::render
{
    namespace
    {
        constexpr chr::ProgramPcs kPcs{0x06F8u /* end; MSCNT "b 0x00B8" */, 0x0638u /* FCAND */, 0x06E0u /* XGKICK */,
                                       kNativeDrawCharacterSpecular};

        bool run(Vu1NativeRun &r) { return chr::runBatch<true>(r, kPcs); }
    }

    Vu1NativeProgram characterSpecularProgram() { return &run; }
}
