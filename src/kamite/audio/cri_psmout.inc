// Native audio step 1b part 2: the PSMOUT thread's period of cri_adxi.irx (f_55F8) and the callback it runs (f_2030),
// members of class Cri (cri_native.cpp includes this inside the class). The reference is the audio kit's
// find/S1c_tree.c (proven against the original words); the layouts are cri_layout.h.

public:
// f_55F8(out): one period of a core's PSMOUT (out = PSMOUT + core * 0xA8: the PSMOUT thread 0x5890 calls it each time
// the ADMA interrupt 0x5D40 signals it). The half libsd's sceSdBlockTransStatus reports is stored; when it changed, the
// blocks the SPU2 has finished (half 1: 0 .. n/2 - 1, half 0: n/2 .. n - 1) go DATA -> FREE on their side's out SJUNI
// (block i: side i & 1). Then the callback (+0x20, its argument +0x24) runs, changed half or not.
void psmoutPeriod(uint32_t out)
{
    if (out == 0u || m.rs8(out + L::Out::started) != 1u)
        return;
    const uint32_t core = m.rs8(out + L::Out::core);
    const uint32_t last = m.r32(out + L::Out::lastHalf);
    const uint32_t half = blockTransHalf(core);
    m.w32(out + L::Out::lastHalf, half);
    if (half != last)
    {
        const uint32_t blocks = m.r32(out + L::Out::blocks);
        const uint32_t mid = u32(s32(blocks + (blocks >> 31)) >> 1);
        if (half == 0u)
        {
            // the second half; the guest reads the block count again at each step
            if (s32(mid) < s32(blocks))
            {
                uint32_t i = mid;
                do
                    freeBlock(out, i++);
                while (s32(i) < s32(m.r32(out + L::Out::blocks)));
            }
        }
        else
            for (uint32_t i = 0; s32(i) < s32(mid);)
                freeBlock(out, i++);
    }
    const uint32_t callback = m.r32(out + L::Out::callback);
    if (callback == 0u)
        return;
    if (callback != at(L::kPsmoutCallback))
        decline("PSMOUT callback", callback - m_base);
    psmoutCallback(m.r32(out + L::Out::callbackArg));
}

private:
// one block of the finished half: GetChunk(DATA, 0x200) then PutChunk(FREE, that chunk) on its side's out SJUNI
void freeBlock(uint32_t out, uint32_t block)
{
    if (++m_psmoutSteps > kLoopLimit) // a block count the guest would take ages over
        decline("PSMOUT block count", m.r32(out + L::Out::blocks));
    const uint32_t entry = out + (u32(s32(block) % 2) << 2) + L::Out::output; // the guest's signed remainder
    Chunk chunk;
    get(m.r32(entry), kData, 0x200u, chunk);
    put(m.r32(entry), kFree, chunk);
}

// f_2030(core): f_2028 (an empty stub: 0) stamped before the RCV pass, between it and the core's mixer, and after
void psmoutCallback(uint32_t core)
{
    m.w32(at(L::kCallbackStamps), 0u);
    rcvPass();
    m.w32(at(L::kCallbackStamps) + 4u, 0u);
    mixer(m.r32(at(L::kMixByCore) + (core << 2)));
    m.w32(at(L::kCallbackStamps) + 8u, 0u);
}

// sceSdBlockTransStatus(core, 0) >> 24 as f_55F8 takes it: libsd's half[(s16) core] & 0xFF (the MADR bits below it are
// the hardware's, read without side effects, and dropped). half[] is where libsd's own code reads it (cri_layout.h Libsd).
uint32_t blockTransHalf(uint32_t core)
{
    if (m_dma == nullptr || m_dma->services == nullptr)
        decline("no kernel services (sceSdBlockTransStatus)");
    using S = L::Libsd;
    const uint32_t exported = m_dma->services->importTarget(S::library, S::blockTransStatus);
    if (exported == 0u)
        decline("libsd's sceSdBlockTransStatus not exported");
    for (uint32_t i = 0; i < S::exportWords; ++i)
        if (S::exportCode[i] != 0u && m.r32(exported + i * 4u) != S::exportCode[i])
            decline("libsd's sceSdBlockTransStatus is other code", i * 4u);
    const uint32_t call = m.r32(exported + S::exportCall);
    if (call >> 26 != 3u) // jal
        decline("libsd's sceSdBlockTransStatus is other code", S::exportCall);
    const uint32_t fn = ((exported + S::exportCall + 4u) & 0xF0000000u) | ((call & 0x03FFFFFFu) << 2);
    for (uint32_t i = 0; i < S::words; ++i)
        if (S::code[i] != 0u && m.r32(fn + i * 4u) != S::code[i])
            decline("libsd's sceSdBlockTransStatus is other code", 0x100u + i * 4u);
    for (const auto &[offset, top] : S::relocated)
        if (m.r32(fn + offset) >> 16 != top)
            decline("libsd's sceSdBlockTransStatus is other code", 0x100u + offset);
    const uint32_t lo = m.r32(fn + S::halfLo) & 0xFFFFu;
    const uint32_t halves = (m.r32(fn + S::halfHi) << 16) + u32(static_cast<int16_t>(lo));
    const uint32_t index = u32(s32(core << 16) >> 16); // the export's sll / sra 16
    return m.r32(halves + (index << 2)) & 0xFFu;
}

uint32_t m_psmoutSteps = 0u;
