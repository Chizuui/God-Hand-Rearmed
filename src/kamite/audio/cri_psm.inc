// Native audio step 1b: the PSM / PSMSLT / RCV configuration functions of cri_adxi.irx that the IOPRNA record handlers
// of the main tick reach (start, stop, rate, channel count, gain, pan, balance, core, stream type), members of class
// Cri (cri_native.cpp includes this inside the class, private section). The reference is the audio kit's
// find/S1b_tree.c (proven against the original words); offsets in the comments are module offsets of the guest
// functions. Natives run atomically: the guest's stack frames are not kept, only what it leaves in RAM.
//
// Tables, globals and fields: cri_layout.h.

static constexpr uint32_t kPanTable = L::kPanTable, kBalanceTable = L::kBalanceTable;
static constexpr uint32_t kRcvErrorText = L::kRcvErrorText, kRcvErrorCallback = L::kRcvErrorCallback, kRcvErrorArg = L::kRcvErrorArg;
static constexpr uint32_t kMixActive = L::Mix::active;
static constexpr uint32_t kSlotCount0 = L::Slot::count0, kSlotCount1 = L::Slot::count1;
static constexpr uint32_t kRcvWork = L::Rcv::work;

// RCV converters the reset chooses (f_9A50); kConvCopy (0xA6D4) and kConv2x (0xA7C4) are cri_native.cpp's
static constexpr uint32_t kConv3x = 0xAB7Cu, kConv4x = 0xAD18u, kConv3to2 = 0xAEC0u;
static constexpr uint32_t kConvUp = 0xB0D0u;       // in < out, not an exact ratio
static constexpr uint32_t kConvDown = 0xB180u;     // in > out, not a multiple
static constexpr uint32_t kConvDecimate = 0xB270u; // in = n x out
static constexpr uint32_t kDefaultRate = 0xAC44u;  // 44100

// the RCV error messages (module offsets of the strings f_B504 copies)
static constexpr uint32_t kMsgStartNull = 0xCFA4u, kMsgStartRings = 0xCFCCu, kMsgLeastOverMost = 0xD008u;
static constexpr uint32_t kMsgStopNull = 0xD044u;
static constexpr uint32_t kMsgInNull = 0xD1A0u, kMsgInRange = 0xD1CCu, kMsgInBusy = 0xD204u;
static constexpr uint32_t kMsgOutNull = 0xD250u, kMsgOutRange = 0xD27Cu, kMsgOutBusy = 0xD2B4u;
static constexpr uint32_t kMsgMostNull = 0xD300u, kMsgMostRange = 0xD330u, kMsgMostBusy = 0xD368u;
static constexpr uint32_t kMsgLeastNull = 0xD3B4u, kMsgLeastRange = 0xD3E4u, kMsgLeastBusy = 0xD41Cu;
static constexpr uint32_t kMsgStatusNull = 0xD490u;

// ---- PSM (the record handlers' targets) ----

// f_2900: (re)start every channel's PSMSLT under the PSM lock
void psmStart(uint32_t psm)
{
    if (psm == 0u)
        return;
    lock(kPsmNest, kPsmResult, kPsmSaved);
    psmStop(psm);
    for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::curCh)); ++ch)
        slotStart(m.r32(psm + L::Psm::slot + ch * 4u));
    m.w8(psm + L::Psm::started, 1u);
    unlock(kPsmNest, kPsmResult, kPsmSaved);
}

// f_2980: stop every channel's PSMSLT if started (the rings and the mixer slots stay as they are)
void psmStop(uint32_t psm)
{
    if (psm == 0u)
        return;
    lock(kPsmNest, kPsmResult, kPsmSaved);
    if (m.rs8(psm + L::Psm::started) != 0u)
    {
        for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::curCh)); ++ch)
            slotStop(m.r32(psm + L::Psm::slot + ch * 4u));
        m.w8(psm + L::Psm::started, 0u);
    }
    unlock(kPsmNest, kPsmResult, kPsmSaved);
}

// f_2A0C: the input rate of every channel up to the maximum (each RCV refuses it while converting)
void psmSetRate(uint32_t psm, uint32_t rate)
{
    if (psm == 0u)
        return;
    for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::maxCh)); ++ch)
        slotSetRate(m.r32(psm + L::Psm::slot + ch * 4u), rate);
    m.w32(psm + L::Psm::rate, rate);
}

// (x / 255 / 255) to the nearest unit, as f_2A88 computes it: (10 x) / 65025 by its multiply-high, then / 10 rounded
static uint32_t mixLevel(uint32_t product)
{
    const auto tenths = static_cast<uint32_t>((static_cast<uint64_t>(product * 10u) * 0x81018203u) >> 47);
    return tenths / 10u + (tenths % 10u >= 5u ? 1u : 0u);
}
// x / 255 (f_2D70's multiply-high)
static uint32_t div255(uint32_t x) { return static_cast<uint32_t>((static_cast<uint64_t>(x) * 0x80808081u) >> 39); }
uint32_t panFactor(uint32_t table, uint32_t index) { return m.r32(at(table) + (index << 2)); }

// f_2A88: a channel's gain, pan and balance into its mixer slot's left / right gains (no state of its own)
void psmApplyGain(uint32_t psm, uint32_t ch, uint32_t gain, uint32_t pan, uint32_t balance)
{
    if (psm == 0u)
        return;
    const uint32_t left = mixLevel(gain * panFactor(kPanTable, pan + 15u) * panFactor(kBalanceTable, balance + 15u));
    const uint32_t right = mixLevel(gain * panFactor(kPanTable, 15u - pan) * panFactor(kBalanceTable, 15u - balance));
    mixSetGain(m.r32(at(L::kMixByCore) + (m.r32(psm + L::Psm::core) << 2)), m.r32(psm + L::Psm::mixSlot + ch * 4u), 0u, left);
    mixSetGain(m.r32(at(L::kMixByCore) + (m.r32(psm + L::Psm::core) << 2)), m.r32(psm + L::Psm::mixSlot + ch * 4u), 1u, right);
}

// f_2C3C: a channel's volume (clamped to 0..255), applied with its pan and the PSM's balance (no null check)
void psmSetGain(uint32_t psm, uint32_t ch, uint32_t gain)
{
    if (s32(gain) >= 0x100)
        gain = 0xFFu;
    if (s32(gain) < 0)
        gain = 0u;
    const uint32_t balance = m.r32(psm + L::Psm::balance);
    psmApplyGain(psm, ch, gain, m.r32(psm + L::Psm::pan + ch * 4u), balance);
    m.w32(psm + L::Psm::volume + ch * 4u, gain);
}

// f_2CC8: a channel's pan (clamped to -15..15), applied with channel 0's volume as the guest reads it (no null check)
void psmSetPan(uint32_t psm, uint32_t ch, uint32_t pan)
{
    if (s32(pan) < -15)
        pan = u32(-15);
    if (s32(pan) >= 0x10)
        pan = 15u;
    const uint32_t balance = m.r32(psm + L::Psm::balance);
    psmApplyGain(psm, ch, m.r32(psm + L::Psm::volume), pan, balance);
    m.w32(psm + L::Psm::pan + ch * 4u, pan);
}

// f_2D70: the balance (clamped to -15..15) on every channel; -0x80 instead re-applies the stored balance to a stereo
// PSM's volumes (or channel 0 alone otherwise) without storing anything
void psmSetBalance(uint32_t psm, uint32_t balance)
{
    if (psm == 0u)
        return;
    if (balance == u32(-0x80))
    {
        if (m.rs8(psm + L::Psm::curCh) == 2u)
        {
            const uint32_t left = div255(m.r32(psm + L::Psm::volume) * panFactor(kBalanceTable, m.r32(psm + L::Psm::balance) + 15u));
            psmApplyGain(psm, 0u, left, m.r32(psm + L::Psm::pan), 0u);
            const uint32_t right = div255(m.r32(psm + L::Psm::volume) * panFactor(kBalanceTable, 15u - m.r32(psm + L::Psm::balance)));
            psmApplyGain(psm, 1u, right, m.r32(psm + L::Psm::pan + 4u), 0u);
        }
        else
            psmApplyGain(psm, 0u, m.r32(psm + L::Psm::volume), m.r32(psm + L::Psm::pan), 0u);
        return;
    }
    if (s32(balance) < -15)
        balance = u32(-15);
    if (s32(balance) >= 0x10)
        balance = 15u;
    for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::curCh)); ++ch)
        psmApplyGain(psm, ch, m.r32(psm + L::Psm::volume), m.r32(psm + L::Psm::pan + ch * 4u), balance);
    m.w32(psm + L::Psm::balance, balance);
}

// f_2F08: move the PSM's channels to the other core's mixer (core 0 / 1). The guest keeps each channel's volume in a
// two-word stack array while the old slots are silenced and freed; a mixer that cannot take a ring leaves core -1.
void psmSetCore(uint32_t psm, uint32_t core)
{
    if (psm == 0u || core >= 2u)
        return;
    const uint32_t old = m.r32(psm + L::Psm::core);
    if (core == old)
        return;
    std::array<uint32_t, 2> saved{};
    if (old < 2u)
    {
        for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::maxCh)); ++ch)
        {
            if (ch >= 2u) // the third word would overwrite the guest's saved registers
                decline("PSM over 2 channels (f_2F08's stack array)", ch);
            saved[ch] = m.r32(psm + L::Psm::volume + ch * 4u);
            psmSetGain(psm, ch, 0u);
            mixRemoveSlot(m.r32(at(L::kMixByCore) + (m.r32(psm + L::Psm::core) << 2)), m.r32(psm + L::Psm::mixSlot + ch * 4u));
        }
    }
    else if (s32(m.rs8(psm + L::Psm::maxCh)) > 0) // no old core: the guest's array holds stale stack words
        decline("PSM without a core (f_2F08 reads stale stack words)", old);
    m.w32(psm + L::Psm::core, core);
    for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::maxCh)); ++ch)
    {
        if (ch >= 2u)
            decline("PSM over 2 channels (f_2F08's stack array)", ch);
        const uint32_t mixSlot = psm + L::Psm::mixSlot + ch * 4u;
        m.w32(mixSlot, mixAddRing(m.r32(at(L::kMixByCore) + (core << 2)), m.r32(psm + L::Psm::output + ch * 4u)));
        psmSetGain(psm, ch, saved[ch]);
        if (s32(m.r32(mixSlot)) < 0)
        {
            // the guest frees this channel's (failed) slot once per earlier channel, not the earlier channels' slots
            for (uint32_t k = 0; s32(k) < s32(ch); ++k)
                mixRemoveSlot(m.r32(at(L::kMixByCore) + (m.r32(psm + L::Psm::core) << 2)), m.r32(mixSlot));
            m.w32(psm + L::Psm::core, u32(-1));
            return;
        }
    }
}

// f_30A0: the channel count in use (0..max, refused while started); every channel's volume is applied again
void psmSetChannels(uint32_t psm, uint32_t channels)
{
    if (psm == 0u || s32(channels) < 0 || s32(m.rs8(psm + L::Psm::maxCh)) < s32(channels))
        return;
    if (m.rs8(psm + L::Psm::started) != 0u)
        return;
    m.w8(psm + L::Psm::curCh, channels);
    for (uint32_t ch = 0; s32(ch) < s32(m.rs8(psm + L::Psm::maxCh)); ++ch)
        psmSetGain(psm, ch, m.r32(psm + L::Psm::volume + ch * 4u));
}

// f_313C: the stream type (0 / 1; anything else is ignored)
void psmSetStmType(uint32_t psm, uint32_t type)
{
    if (psm != 0u && type < 2u)
        m.w32(psm + L::Psm::stmType, type);
}

// ---- PSMMIX slots ----

// f_5490: the first free mixer slot takes the ring; -1 without a mixer or ring, 32 when all are taken
uint32_t mixAddRing(uint32_t mix, uint32_t ring)
{
    if (mix == 0u || ring == 0u)
        return u32(-1);
    for (uint32_t i = 0; i < Mix::kSlots; ++i)
        if (m.r32(mix + Mix::ring + i * 4u) == 0u)
        {
            m.w32(mix + Mix::ring + i * 4u, ring);
            m.w32(mix + kMixActive, m.r32(mix + kMixActive) + 1u);
            return i;
        }
    return Mix::kSlots;
}

// f_54EC: free a mixer slot (its gains stay)
void mixRemoveSlot(uint32_t mix, uint32_t slot)
{
    if (mix == 0u || slot >= Mix::kSlots)
        return;
    m.w32(mix + Mix::ring + slot * 4u, 0u);
    m.w32(mix + kMixActive, m.r32(mix + kMixActive) - 1u);
}

// f_5584: a mixer slot's gain for one side (0 left, 1 right), clamped to 0..255
void mixSetGain(uint32_t mix, uint32_t slot, uint32_t side, uint32_t gain)
{
    if (mix == 0u || slot >= Mix::kSlots || side >= 2u)
        return;
    if (s32(gain) >= 0x100)
        gain = 0xFFu;
    if (s32(gain) < 0)
        gain = 0u;
    m.w32(mix + Mix::gain + slot * 8u + side * 4u, gain);
}

// ---- PSMSLT ----

// f_6614: (re)start a channel: its counters zeroed, its RCV started
void slotStart(uint32_t slot)
{
    if (slot == 0u)
        return;
    if (m.rs8(slot + Slot::started) != 0u)
        slotStop(slot);
    const uint32_t rcv = m.r32(slot + Slot::rcv);
    m.w32(slot + Slot::totalIn, 0u);
    m.w32(slot + kSlotCount0, 0u);
    m.w32(slot + Slot::totalOut, 0u);
    m.w32(slot + kSlotCount1, 0u);
    rcvStart(rcv);
    m.w8(slot + Slot::started, 1u);
}

// f_6670: stop a started channel's RCV
void slotStop(uint32_t slot)
{
    if (slot == 0u || m.rs8(slot + Slot::started) == 0u)
        return;
    rcvStop(m.r32(slot + Slot::rcv));
    m.w8(slot + Slot::started, 0u);
}

// f_66B4: a channel's input rate (>= 0) to its RCV (which may refuse it) and to the slot (which keeps it anyway)
void slotSetRate(uint32_t slot, uint32_t rate)
{
    if (slot == 0u || s32(rate) < 0)
        return;
    rcvSetInRate(m.r32(slot + Slot::rcv), rate);
    m.w32(slot + Slot::rate, rate);
}

// ---- RCV ----

// f_B504: the error report: the message into the module's buffer, then the error callback if one is set
void rcvError(uint32_t message)
{
    strncpyGuest(at(kRcvErrorText), at(message), 0xFFu);
    if (const uint32_t callback = m.r32(at(kRcvErrorCallback)); callback != 0u)
        decline("RCV error callback", callback - m_base);
}
// sysclib strncpy as our kernel runs it (iop_sysclib.cpp 30): up to n bytes, zeros after the end of the string
void strncpyGuest(uint32_t to, uint32_t from, uint32_t bytes)
{
    uint8_t *dst = m.writeSpan(to, bytes, 1u);
    bool ended = false;
    for (uint32_t i = 0; i < bytes; ++i)
    {
        const uint32_t c = ended ? 0u : m.ru8(from + i);
        ended = c == 0u;
        dst[i] = static_cast<uint8_t>(c);
    }
}

// f_98F8 (RCV_Start): rates and limits defaulted, the converter chosen, started
void rcvStart(uint32_t rcv)
{
    if (rcv == 0u)
    {
        rcvError(kMsgStartNull);
        return;
    }
    if (m.r32(rcv + Rcv::input) == 0u || m.r32(rcv + Rcv::output) == 0u)
    {
        rcvError(kMsgStartRings);
        return;
    }
    rcvDefaults(rcv);
    rcvReset(rcv);
    m.w32(rcv + Rcv::started, 1u);
}

// f_997C: a missing rate takes the other one (both missing: 44100), a missing most 0x7FFFFFFF, a negative least 0
void rcvDefaults(uint32_t rcv)
{
    const uint32_t in = m.r32(rcv + Rcv::inRate);
    if (s32(in) > 0)
    {
        if (s32(m.r32(rcv + Rcv::outRate)) <= 0)
            rcvSetOutRate(rcv, in);
    }
    else if (const uint32_t out = m.r32(rcv + Rcv::outRate); s32(out) > 0)
        rcvSetInRate(rcv, out);
    else
    {
        rcvSetInRate(rcv, kDefaultRate);
        rcvSetOutRate(rcv, kDefaultRate);
    }
    if (s32(m.r32(rcv + Rcv::most)) <= 0)
        rcvSetMost(rcv, 0x7FFFFFFFu);
    if (s32(m.r32(rcv + Rcv::least)) < 0)
        rcvSetLeast(rcv, 0u);
    if (s32(m.r32(rcv + Rcv::most)) < s32(m.r32(rcv + Rcv::least)))
        rcvError(kMsgLeastOverMost);
}

// f_9A50: the converter and its multiplier from the rates (exact 1x 2x 3x 4x 3:2, else by ratio), its state cleared
void rcvReset(uint32_t rcv)
{
    fillGuest(rcv + kRcvWork, 0u, 8u);
    const uint32_t in = m.r32(rcv + Rcv::inRate), out = m.r32(rcv + Rcv::outRate);
    uint32_t mult = 0u, converter = 0u, half = 0u;
    if (out == in)
        mult = 1u, converter = kConvCopy;
    else if (out == in * 2u)
        mult = 2u, converter = kConv2x, half = 1u;
    else if (out == in * 3u)
        mult = 3u, converter = kConv3x;
    else if (out == in * 4u)
        mult = 4u, converter = kConv4x;
    else if (out * 2u == in * 3u)
        mult = 1u, converter = kConv3to2;
    if (converter != 0u)
    {
        m.w32(rcv + Rcv::mult, mult);
        m.w32(rcv + Rcv::phase, 0u);
        m.w32(rcv + Rcv::last, 0u);
        m.w32(rcv + Rcv::half, half);
        m.w32(rcv + Rcv::converter, at(converter));
        return;
    }
    if (remainder(in, out) == 0u) // in = n x out
    {
        const uint32_t n = quotient(m.r32(rcv + Rcv::inRate), m.r32(rcv + Rcv::outRate));
        const uint32_t totalIn = m.r32(rcv + Rcv::totalIn);
        m.w32(rcv + Rcv::phase, 0u);
        m.w32(rcv + Rcv::last, 0u);
        m.w32(rcv + Rcv::mult, n);
        if (totalIn == 0u)
            m.w32(rcv + Rcv::half, 0u);
        m.w32(rcv + Rcv::converter, at(kConvDecimate));
        return;
    }
    rcvPhase(rcv);
    if (m.r32(rcv + Rcv::totalIn) == 0u)
    {
        m.w32(rcv + Rcv::last, 0u);
        m.w32(rcv + Rcv::half, 0u);
    }
    const uint32_t in2 = m.r32(rcv + Rcv::inRate), out2 = m.r32(rcv + Rcv::outRate);
    if (s32(in2) < s32(out2))
    {
        const uint32_t n = quotient(out2, in2);
        m.w32(rcv + Rcv::converter, at(kConvUp));
        m.w32(rcv + Rcv::mult, n);
    }
    else
    {
        const uint32_t n = quotient(in2, m.r32(rcv + Rcv::outRate));
        m.w32(rcv + Rcv::converter, at(kConvDown));
        m.w32(rcv + Rcv::phase, m.r32(rcv + Rcv::phase) - 0x8000u);
        m.w32(rcv + Rcv::mult, n + 1u);
    }
}

// f_9CA8: the phase step (in << 15) / out, both rates halved until they fit 0x8000 (none if a rate is not positive)
void rcvPhase(uint32_t rcv)
{
    uint32_t in = m.r32(rcv + Rcv::inRate);
    if (s32(in) <= 0)
        return;
    uint32_t out = m.r32(rcv + Rcv::outRate);
    if (s32(out) <= 0)
        return;
    while (s32(in) > 0x8000 || s32(out) > 0x8000)
    {
        in = u32(s32(in) >> 1);
        out = u32(s32(out) >> 1);
    }
    if (s32(out) <= 0)
        return;
    m.w32(rcv + Rcv::phase, quotient(in << 15, out));
}

// f_9D2C (RCV_Stop)
void rcvStop(uint32_t rcv)
{
    if (rcv == 0u)
    {
        rcvError(kMsgStopNull);
        return;
    }
    m.w32(rcv + Rcv::started, 0u);
    m.w32(rcv + Rcv::mult, 0u);
    m.w32(rcv + Rcv::converter, 0u);
}

// f_9E80 / f_9F0C / f_9FB8 / f_A050: a positive (least: non-negative) value, refused while converting
void rcvSet(uint32_t rcv, uint32_t field, uint32_t value, bool zeroOk, uint32_t msgNull, uint32_t msgRange, uint32_t msgBusy)
{
    if (rcv == 0u)
        rcvError(msgNull);
    else if (zeroOk ? s32(value) < 0 : s32(value) <= 0)
        rcvError(msgRange);
    else if (rcvStatus(rcv) == 1u)
        rcvError(msgBusy);
    else
        m.w32(rcv + field, value);
}
void rcvSetInRate(uint32_t rcv, uint32_t rate) { rcvSet(rcv, Rcv::inRate, rate, false, kMsgInNull, kMsgInRange, kMsgInBusy); }   // f_9E80
void rcvSetOutRate(uint32_t rcv, uint32_t rate) { rcvSet(rcv, Rcv::outRate, rate, false, kMsgOutNull, kMsgOutRange, kMsgOutBusy); } // f_9F0C
void rcvSetMost(uint32_t rcv, uint32_t n) { rcvSet(rcv, Rcv::most, n, false, kMsgMostNull, kMsgMostRange, kMsgMostBusy); }        // f_9FB8
void rcvSetLeast(uint32_t rcv, uint32_t n) { rcvSet(rcv, Rcv::least, n, true, kMsgLeastNull, kMsgLeastRange, kMsgLeastBusy); }   // f_A050

// f_B308 (RCV_GetStat): the started word (0 and an error report for a null RCV)
uint32_t rcvStatus(uint32_t rcv)
{
    if (rcv == 0u)
    {
        rcvError(kMsgStatusNull);
        return 0u;
    }
    return m.r32(rcv + Rcv::started);
}
