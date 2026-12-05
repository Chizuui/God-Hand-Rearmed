// Native VU1 program: the character program (spec: claude/native-vu1.md "Character"). The game's microprogram at
// 0x00B8 of the character images (c7e9 / d905; uploaded at 0x0000 with its init program) draws one batch of a skinned
// model as a triangle strip: each vertex blends three bone matrices by its weights, then perspective, lighting
// (one directional matrix, clamped, then a colour matrix plus ambient), texture coordinates, and the ADC bit (vertex
// kicks no triangle) for triangles flagged in the data, crossing the clip test or facing away. It never clips.
// The loop is character_batch.h's (shared with character + specular, character_specular.cpp).
#include "kamite/render/vu1_programs.h"
#include "kamite/render/character_batch.h"

namespace kamite::render
{
    namespace
    {
        constexpr chr::ProgramPcs kPcs{0x0520u /* end; MSCNT "b 0x00B8" */, 0x0378u /* FCAND */, 0x0508u /* XGKICK */,
                                       kNativeDrawCharacter};

        bool run(Vu1NativeRun &r) { return chr::runBatch<false>(r, kPcs); }
    }

    Vu1NativeProgram characterSkinProgram() { return &run; }
}
