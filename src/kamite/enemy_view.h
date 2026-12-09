#pragma once

// The Modern camera's "enemies follow the view" filters (patch flag enemy_view; camera.cpp): the hooks in the enemies' AI
// and the natives of the functions they hook call the same code. The camera's state (is the free camera on, its yaw, the
// field of view) is host state in camera.cpp; what a filter reads of the game's RAM goes through the caller's reader, so a
// native reads it through its env (its shadow runs on a scratch copy of the RAM).

#include <cmath>
#include <cstdint>
#include <cstring>

namespace kamite::enemy_view
{
    struct View
    {
        bool on = false;     // the patch flag (camera installed with the enemy view setting known)
        bool swap = false;   // the free camera has the view and the enemies follow it
        float freeYaw = 0.0f; // the free camera's yaw (Gene's convention)
    };
    // The camera's state now.
    [[nodiscard]] View view();
    // A cone (radians) of an enemy at this squared distance to Gene, widened with the view (km_em_wedge / _hold_* / _lunge).
    [[nodiscard]] float cone(float cone, float squaredDistance);

    // Gene's yaw for an enemy standing at (ex, ez) while the free camera has the view: the camera's, or at point-blank range
    // (2.5 m, 2 m on Level 1) whichever of his and the camera's gives the smaller angle. read32(guest address) -> the
    // 32-bit word there.
    template <class Read32>
    float facingYawFrom(const View &v, Read32 read32, float ex, float ez)
    {
        constexpr uint32_t kRamSize = 128u * 1024u * 1024u;
        constexpr float kPi = 3.14159265f;
        const auto f = [&](uint32_t address) {
            const uint32_t bits = read32(address);
            float x;
            std::memcpy(&x, &bits, 4);
            return x;
        };
        const uint32_t gene = read32(0x747A94u) & 0x1FFFFFFFu;
        if (gene < 0x100000u || gene + 0x200u > kRamSize)
            return v.freeYaw;
        const uint32_t genePos = read32(gene + 0xF0u) & 0x1FFFFFFFu;
        if (genePos < 0x100000u || genePos + 12u > kRamSize)
            return v.freeYaw;
        const float dx = ex - f(genePos), dz = ez - f(genePos + 8u);
        const uint32_t save = read32(0x569B70u) & 0x1FFFFFFFu, first = read32(0x3BF160u);
        int16_t points = 0x7FFF;
        if (save >= 0x100000u && save + 0x20u <= kRamSize)
            points = static_cast<int16_t>(read32(save + 0x1Cu) & 0xFFFFu);
        const float pointBlank = static_cast<int32_t>(points) < static_cast<int32_t>(first) ? 2.0f : 2.5f;
        if (dx * dx + dz * dz >= pointBlank * pointBlank)
            return v.freeYaw;
        const float yaw = f(gene + 0x104u);
        const auto off = [&](float y) {
            float a = std::atan2(dx, dz) - y;
            while (a > kPi)
                a -= 2.0f * kPi;
            while (a < -kPi)
                a += 2.0f * kPi;
            return std::fabs(a);
        };
        return off(yaw) < off(v.freeYaw) ? yaw : v.freeYaw;
    }

    // Gene's yaw as the enemy at guest address `enemy` judges in front / behind (km_em_facing*): facingYawFrom its position
    // (+0xF0) while the free camera has the view, else `geneYaw`.
    template <class Read32>
    float facingYaw(const View &v, Read32 read32, uint32_t enemy, float geneYaw)
    {
        if (!v.on || !v.swap)
            return geneYaw;
        const uint32_t pos = read32(enemy + 0xF0u) & 0x1FFFFFFFu;
        if (pos < 0x100000u || pos + 12u > 128u * 1024u * 1024u)
            return v.freeYaw;
        const uint32_t x = read32(pos), z = read32(pos + 8u);
        float ex, ez;
        std::memcpy(&ex, &x, 4);
        std::memcpy(&ez, &z, 4);
        return facingYawFrom(v, read32, ex, ez);
    }

    // A queue walk-to spot (+0x16A0, func_0020F3C0: an offset in Gene's frame put into the world by his matrix) turned by
    // the free camera's yaw less his, round the matrix's translation (km_em_spot): false = left as it is; else out = the
    // spot's new x and z. x' = x cos d + z sin d, z' = z cos d - x sin d (the game's yaw turns (0, 1) to (sin, cos)).
    template <class Read32>
    bool spotTurned(const View &v, Read32 read32, uint32_t spot, float out[2])
    {
        if (!v.on || !v.swap)
            return false;
        constexpr uint32_t kRamSize = 128u * 1024u * 1024u;
        const auto f = [&](uint32_t address) {
            const uint32_t bits = read32(address);
            float x;
            std::memcpy(&x, &bits, 4);
            return x;
        };
        const uint32_t gene = read32(0x747A94u) & 0x1FFFFFFFu;
        spot &= 0x1FFFFFFFu;
        if (gene < 0x100000u || gene + 0x100u > kRamSize || spot < 0x100000u || spot + 12u > kRamSize)
            return false;
        const float delta = v.freeYaw - f(gene + 0x104u);
        const float tx = f(gene + 0xB0u), tz = f(gene + 0xB8u);
        const float x = f(spot) - tx, z = f(spot + 8u) - tz;
        const float c = std::cos(delta), s = std::sin(delta);
        out[0] = tx + x * c + z * s;
        out[1] = tz + z * c - x * s;
        return true;
    }

#ifdef KAMITE_RATE_LAB
    void setForTests(bool on, bool freeCamera, float freeYaw); // the fuzzer: the view's state, a wide field of view
#endif
}
