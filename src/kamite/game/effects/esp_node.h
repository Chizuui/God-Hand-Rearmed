#pragma once

// The effects' node matrices on the host (cNode: a local scale / rotation / translation, the local and world matrix and
// their "built" flags), for the natives of kamite/game/effects. Each helper is the game's function under its name, its
// guest calls (8 cycles each) and back-edges (32) counted in `calls` / `loops`; the maths is rung 4's (motion_core.h):
// `ok` / `x.ok` false means a value outside its host-exact range, and the native declines before it has changed anything.

#include "kamite/game/game_native.h"
#include "kamite/game/view/cNode.h"
#include "kamite/native/motion_core.h"

namespace kamite::game::effects
{
    struct Vec3
    {
        float v[3];
    };

    template <class Env>
    struct NodeMath
    {
        using Mat4 = kamite::native::motion::Mat4;
        static constexpr uint32_t kScale = 0x20u, kRotation = 0x30u, kTranslation = 0x40u, kWorldSet = 0x90u;
        static constexpr uint32_t kAtanTable = 0x42C350u, kRotTable = 0x3C3C90u, kRotOrders = 0x41EA00u, kRotOrder0 = 0x147788u;
        static constexpr uint32_t kEulerOrders = 0x41EA20u, kEulerOrder0 = 0x147CF8u, kLibVersion = 0x45F024u;

        Env &env;
        kamite::native::motion::Exact x{};
        bool ok = true;
        int calls = 0, loops = 0;

        float f(uint32_t at) const { return kamite::native::bitsFloat(ee::read32(env, at)); }
        void setF(uint32_t at, float v) { ee::write32(env, at, kamite::native::floatBits(v)); }
        Mat4 readMat(uint32_t at) const
        {
            Mat4 m;
            for (uint32_t i = 0; i < 4u; ++i)
                m.r[i] = ee::read128(env, at + 16u * i);
            return m;
        }
        void writeMat(uint32_t at, const Mat4 &m)
        {
            for (uint32_t i = 0; i < 4u; ++i)
                ee::write128(env, at + 16u * i, m.r[i]);
        }
        Mat4 MtxMultiply(const Mat4 &a, const Mat4 &b)
        {
            calls += 2; // itself, sceVu0MulMatrix
            loops += 3;
            ok &= kamite::native::motion::productInputs(a, b);
            return kamite::native::motion::product(a, b);
        }
        Mat4 MtxCopy(uint32_t at)
        {
            calls += 2; // itself, sceVu0CopyMatrix
            return readMat(at);
        }
        // MtxInitRotVec(angles, rotation order 0: X, Y, Z)
        Mat4 MtxInitRotVec(uint32_t angles)
        {
            namespace motion = kamite::native::motion;
            calls += 1 + 6; // itself, three RotMatrix + ecossin
            loops += 9;
            const kamite::native::Vec4 coefficients = ee::read128(env, kRotTable);
            ok &= ee::read32(env, kRotOrders) == kRotOrder0 && kamite::native::libvu0::finiteInputs(coefficients);
            const float a[3] = {f(angles), f(angles + 4u), f(angles + 8u)};
            Mat4 m = motion::unit();
            ok &= motion::rotationByOrder(m, 0u, a, motion::vf0Constant(), coefficients);
            return m;
        }
        Mat4 MtxInitTransVec(uint32_t at)
        {
            ++calls;
            return kamite::native::motion::translation(ee::read32(env, at), ee::read32(env, at + 4u), ee::read32(env, at + 8u));
        }
        // func_002B6328 -> func_002B64C0 -> MtxInitCoord: a node's local matrix, built when flagC is clear (order 0 only)
        Mat4 localMatrix(uint32_t at, bool &built)
        {
            calls += 2;
            built = env.at(at + view::cNodeLayout::flagC, 1u)[0] == 0u;
            if (!built)
                return readMat(at + view::cNodeLayout::matLocal);
            ok &= env.at(at + view::cNodeLayout::flagB, 1u)[0] == 0u;
            ++calls; // MtxInitCoord
            const Mat4 t = MtxInitTransVec(at + kTranslation);
            ++calls; // MtxMulRotVec
            const Mat4 m = MtxMultiply(t, MtxInitRotVec(at + kRotation));
            calls += 2; // MtxMulScaleVec, MtxInitScaleVec
            return MtxMultiply(m, kamite::native::motion::scaling(ee::read32(env, at + kScale), ee::read32(env, at + kScale + 4u), ee::read32(env, at + kScale + 8u)));
        }
        // func_00147C88(m, order 0): Euler angles
        Vec3 eulerAngles(const Mat4 &world)
        {
            float m[12], c[9];
            std::memcpy(m, &world, sizeof(m));
            std::memcpy(c, env.at(kAtanTable, sizeof(c)), sizeof(c));
            calls += 3; // itself, MtxGetScaleVec, func_00150710
            ok &= ee::read32(env, kEulerOrders) == kEulerOrder0;
            float s[3];
            kamite::native::motion::rowLengths(x, m, s);
            Vec3 out{};
            ok = ok && x.ok && kamite::native::motion::matToEuler(x, m, s, 0u, c, static_cast<int32_t>(ee::read32(env, kLibVersion)), out.v, calls, loops);
            ++calls; // func_00150710
            return out;
        }

        // ---- children ----
        static constexpr uint32_t kMaxChildren = 0x400u; // the particle pool's size
        // Every child plain RAM, at most the pool's number of them, none with children of its own.
        bool childrenPlain(uint32_t node) const
        {
            uint32_t n = 0, at;
            for (uint32_t c = ee::read32(env, node + view::cNodeLayout::child); c != 0u; c = ee::read32(env, at + view::cNodeLayout::next))
                if (++n > kMaxChildren || (c & 3u) != 0u || !kamite::native::plainRam(c, 0x94u, at) ||
                    ee::read32(env, at + view::cNodeLayout::child) != 0u)
                    return false;
            return true;
        }
        // func_002B5E58: how many (a loop from the third on). Children checked plain (childrenPlain).
        uint32_t childCount(uint32_t node)
        {
            ++calls;
            uint32_t n = 0;
            for (uint32_t c = ee::read32(env, node + view::cNodeLayout::child); c != 0u; ++n)
                c = ee::read32(env, (c & PS2_RAM_MASK) + view::cNodeLayout::next);
            if (n > 2u)
                loops += static_cast<int>(n - 2u);
            return n;
        }
        // cNode_setLocalScale / func_002B6230 / cNode_setLocalTranslation: func_002B6400 (the local matrix is to be built
        // again; cNode_clearActiveRecursive: so are the world ones, the children's too), then the three words.
        void setLocal(uint32_t node, uint32_t o, const Vec3 &v)
        {
            calls += 3; // itself, func_002B6400, cNode_clearActiveRecursive
            env.at(node + view::cNodeLayout::flagC, 1u)[0] = 0u;
            ++calls; // func_002B6510
            if (const uint32_t set = ee::read32(env, node + kWorldSet); set != 0u)
            {
                const uint32_t n = childCount(node);
                uint32_t c = ee::read32(env, node + view::cNodeLayout::child);
                for (uint32_t i = 0; i < n; ++i)
                {
                    calls += 3; // func_002B5E90 (a walk from the first child), cNode_clearActiveRecursive, func_002B6510
                    loops += i > 1u ? static_cast<int>(i - 1u) : 0;
                    loops += i != 0u;
                    const uint32_t at = c & PS2_RAM_MASK;
                    if (const uint32_t childSet = ee::read32(env, at + kWorldSet); childSet != 0u)
                    {
                        ++calls; // func_002B5E58: none
                        ee::write32(env, at + kWorldSet, childSet & 0xFFFFFFFEu);
                    }
                    c = ee::read32(env, at + view::cNodeLayout::next);
                }
                ee::write32(env, node + kWorldSet, set & 0xFFFFFFFEu);
            }
            for (uint32_t i = 0; i < 3u; ++i)
                setF(node + o + 4u * i, v.v[i]);
        }
    };
}
