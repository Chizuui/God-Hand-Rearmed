// Native audio step 1b part 1: the main thread's vblank work of cri_adxi.irx (f_11B4), members of class Cri
// (cri_native.cpp includes this inside the class). The reference is the audio kit's find/S1b_tree.c (proven against the
// original words); the layouts are cri_layout.h. The SIF DMA of each reply is planned here (DmaPlan) and sent by the
// caller once the whole tick has succeeded, so a decline never leaves a reply half sent.

public:
// f_11B4: every used IOPRNA with its drain flag set is drained, then the DTX exchange (f_952C -> f_0E14)
void mainTick()
{
    for (uint32_t i = 0; i < L::kRna.count; ++i)
    {
        const uint32_t rna = at(L::kRna.offset) + i * L::kRna.stride;
        if (m.rs8(rna + L::Rna::used) == 1u)
            drain(rna);
    }
    dtxTick();
}

// the sceSifSetDma calls of one tick, in order: what each sends and the id it is given (DmaPlan::predict follows
// IopRpcBridge::setDma's counter: ids from 1, back to 1 past INT32_MAX)
struct DmaPlan
{
    ps2x::iop::NativeServices *services = nullptr;
    uint32_t nextId = 1u;
    struct Request
    {
        uint32_t channel, descriptor, id;
    };
    std::vector<Request> requests;
    uint32_t predict()
    {
        const uint32_t id = nextId++;
        if (nextId == 0u || nextId > 0x7FFFFFFFu)
            nextId = 1u;
        return id;
    }
};
void setDmaPlan(DmaPlan *plan) { m_dma = plan; }

private:
DmaPlan *m_dma = nullptr;

// f_10C0: every DATA chunk of every input ring goes back to FREE, pass after pass under the drain lock, until a pass
// finds nothing in any channel
void drain(uint32_t rna)
{
    if (m.rs8(rna + L::Rna::drain) != 1u)
        return;
    uint32_t passes = 0u;
    for (;;)
    {
        if (++passes > kLoopLimit)
            decline("IOPRNA drain never ends");
        lock(L::kRnaLockNest, L::kRnaLockResult, L::kRnaLockSaved);
        uint32_t empty = 0u;
        for (uint32_t ch = 0; s32(ch) < s32(m.r32(rna + L::Rna::curCh)); ++ch)
        {
            const uint32_t link = rna + L::Rna::input + ch * 4u;
            Chunk chunk;
            get(m.r32(link), kData, 0x7FFFFFFFu, chunk);
            if (s32(chunk.len) <= 0)
                ++empty;
            else
                put(m.r32(link), kFree, chunk);
        }
        unlock(L::kRnaLockNest, L::kRnaLockResult, L::kRnaLockSaved);
        if (empty == m.r32(rna + L::Rna::curCh))
            return;
    }
}

// f_0E14 (through f_952C): every open channel, under the SJ lock
void dtxTick()
{
    lock(kSjNest, kSjResult, kSjSaved);
    for (uint32_t i = 0; i < L::kDtx.count; ++i)
    {
        const uint32_t chan = at(L::kDtx.offset) + i * L::kDtx.stride;
        if (m.rs8(chan + L::Dtx::used) == 1u)
            exchange(chan);
    }
    unlock(kSjNest, kSjResult, kSjSaved);
}

// f_0B24: take the EE's packet if a newer one came, then send ours
void exchange(uint32_t chan)
{
    using L::Dtx;
    m.w32(at(L::kDtxTicks), m.r32(at(L::kDtxTicks)) + 1u);
    if (m.rs8(chan + Dtx::state) == 1u)
    {
        const uint32_t peerSeq = m.r32(m.r32(chan + Dtx::header) + Dtx::headerSeq);
        if (s32(m.r32(chan + Dtx::seq)) < s32(peerSeq))
        {
            if (const uint32_t callback = m.r32(chan + Dtx::recv); callback != 0u)
                dtxCallback(callback, m.r32(chan + Dtx::recvArg), m.r32(chan + Dtx::buffer), m.r32(chan + Dtx::payload));
            const uint32_t seq = m.r32(m.r32(chan + Dtx::header) + Dtx::headerSeq);
            m.w8(chan + Dtx::state, 0u);
            m.w32(chan + Dtx::seq, seq);
        }
        // (the module then reads the header's seq every 120th call and drops it)
    }
    if (m.rs8(chan + Dtx::state) != 0u)
        return;
    if (const uint32_t callback = m.r32(chan + Dtx::send); callback != 0u)
        dtxCallback(callback, m.r32(chan + Dtx::sendArg), m.r32(chan + Dtx::buffer), m.r32(chan + Dtx::payload));
    const uint32_t seq = m.r32(chan + Dtx::seq) + 1u;
    const uint32_t header = m.r32(chan + Dtx::header);
    m.w32(chan + Dtx::seq, seq);
    m.w32(header + Dtx::headerSeq, seq);
    const uint32_t source = m.r32(chan + Dtx::buffer), destination = m.r32(chan + Dtx::peer), size = m.r32(chan + Dtx::length);
    m.w32(chan + Dtx::dma + 0xCu, 0u);
    m.w32(chan + Dtx::dma, source);
    m.w32(chan + Dtx::dma + 4u, destination);
    m.w32(chan + Dtx::dma + 8u, size);
    // sceSifSetDma under the SJ lock, retried while it refuses: ours refuses only descriptors it can never take (the
    // module would retry forever), so a refusal declines; an accepted one is sent by the caller after the tick
    lock(kSjNest, kSjResult, kSjSaved);
    if (m_dma == nullptr || m_dma->services == nullptr)
        decline("no SIF DMA service");
    if (!m_dma->services->sifDmaAccepts(chan + Dtx::dma, 1u))
        decline("sceSifSetDma refused (the module retries forever)", chan);
    const uint32_t id = m_dma->predict();
    m_dma->requests.push_back(DmaPlan::Request{chan, chan + Dtx::dma, id});
    m.w32(chan + Dtx::dmaId, id);
    unlock(kSjNest, kSjResult, kSjSaved);
    m.w8(chan + Dtx::state, 1u);
}

// the channels' callbacks: SJX on channel 0, IOPRNA on channel 1 in this game
void dtxCallback(uint32_t callback, uint32_t arg, uint32_t packet, uint32_t size)
{
    (void)arg;
    (void)size;
    switch (callback - m_base)
    {
    case 0x9360u:
        sjxReceive(packet);
        return;
    case 0x940Cu:
        sjxSend(packet);
        return;
    case 0x0EA0u:
        rnaReceive(packet);
        return;
    case 0x1078u:
        m.w32(packet + L::kPacketCount, 0u); // f_1078: the IOP has nothing to say on channel 1 (count 0)
        return;
    default:
        decline("DTX callback", callback - m_base);
    }
}

// f_9360: the EE's DATA chunks into the IOP rings
void sjxReceive(uint32_t packet)
{
    if (packet == 0u)
        decline("SJX packet 0 (f_9360 spins)");
    const uint32_t count = m.r32(packet + L::kPacketCount);
    lock(kSjNest, kSjResult, kSjSaved);
    for (uint32_t i = 0; s32(i) < s32(count); ++i)
    {
        const uint32_t record = packet + L::kPacketRecords + i * L::SjxRecord::size;
        if (m.rs8(record + L::SjxRecord::kind) != 0u)
            continue;
        const uint32_t entry = m.r32(record + L::SjxRecord::handle); // trusted, as the module does
        Chunk chunk{m.r32(record + L::SjxRecord::chunk), m.r32(record + L::SjxRecord::chunk + 4u)};
        const Chunk sent = chunk;
        put(m.r32(entry + L::Sjx::ring), kData, chunk);
        if (chunk.addr != sent.addr || chunk.len != sent.len) // the chunk lives in the packet: a ring error clears it
        {
            m.w32(record + L::SjxRecord::chunk, chunk.addr);
            m.w32(record + L::SjxRecord::chunk + 4u, chunk.len);
        }
    }
    unlock(kSjNest, kSjResult, kSjSaved);
}

// f_940C: every used SJX entry's chunks of its line (FREE) back to the EE, up to 0x80 records (then no further entry)
void sjxSend(uint32_t packet)
{
    lock(kSjNest, kSjResult, kSjSaved);
    uint32_t count = 0u;
    for (uint32_t i = 0; i < L::kSjx.count && count != L::kPacketMaxRecords; ++i)
    {
        const uint32_t entry = at(L::kSjx.offset) + i * L::kSjx.stride;
        if (m.rs8(entry + L::Sjx::used) != 1u)
            continue;
        while (count != L::kPacketMaxRecords)
        {
            Chunk chunk;
            get(m.r32(entry + L::Sjx::ring), m.r32(entry + L::Sjx::line), 0x7FFFFFFFu, chunk);
            if (chunk.len == 0u)
                break;
            const uint32_t record = packet + L::kPacketRecords + count * L::SjxRecord::size;
            m.w8(record + L::SjxRecord::kind, 0u);
            m.w32(record + L::SjxRecord::handle, m.r32(entry + L::Sjx::eeObject));
            m.w8(record + L::SjxRecord::line, m.r32(entry + L::Sjx::line));
            m.w32(record + L::SjxRecord::chunk, chunk.addr);
            m.w32(record + L::SjxRecord::chunk + 4u, chunk.len);
            m.w16(record + L::SjxRecord::xid, m.r16(entry + L::Sjx::xid));
            ++count;
        }
    }
    m.w32(packet + L::kPacketCount, count);
    unlock(kSjNest, kSjResult, kSjSaved);
}

// f_0EA0: the EE's IOPRNA records (S1_cri.md section 3; jump table +0xC7B0: kinds 0..13, others skipped)
void rnaReceive(uint32_t packet)
{
    using L::Rna;
    if (packet == 0u)
        decline("IOPRNA packet 0 (f_0EA0 spins)");
    const uint32_t count = m.r32(packet + L::kPacketCount);
    for (uint32_t i = 0; s32(i) < s32(count); ++i)
    {
        const uint32_t record = packet + L::kPacketRecords + i * L::RnaRecord::size;
        const uint32_t kind = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(m.r16(record + L::RnaRecord::kind))));
        const uint32_t rna = m.r32(record + L::RnaRecord::handle);
        if (kind >= 0xEu)
            continue;
        const auto byteArg = [&] { return m.ru8(record + L::RnaRecord::arg); };
        switch (kind)
        {
        case 0: // start
            psmStart(m.r32(rna + Rna::psm));
            break;
        case 1: // stop
            psmStop(m.r32(rna + Rna::psm));
            break;
        case 2: // 1 = start, else stop
            if (m.r32(record + L::RnaRecord::arg) == 1u)
                psmStart(m.r32(rna + Rna::psm));
            else
                psmStop(m.r32(rna + Rna::psm));
            break;
        case 3: // channel count (the RNA's own first)
        {
            const uint32_t channels = m.r32(record + L::RnaRecord::arg);
            m.w32(rna + Rna::curCh, channels);
            psmSetChannels(m.r32(rna + Rna::psm), channels);
            break;
        }
        case 4: // sample rate
            psmSetRate(m.r32(rna + Rna::psm), m.r32(record + L::RnaRecord::arg));
            break;
        case 5: // gain: every channel up to the RNA's max
            m.w32(rna + Rna::gain, m.r32(record + L::RnaRecord::arg2));
            for (uint32_t ch = 0; s32(ch) < s32(m.r32(rna + Rna::maxCh)); ++ch)
                psmSetGain(m.r32(rna + Rna::psm), ch, m.r32(rna + Rna::gain));
            break;
        case 8: // drain flag
            m.w8(rna + Rna::drain, byteArg());
            break;
        case 9: // pan of one channel
            psmSetPan(m.r32(rna + Rna::psm), m.r32(record + L::RnaRecord::arg), m.r32(record + L::RnaRecord::arg2));
            break;
        case 10: // stream type (a signed byte)
        {
            const uint32_t value = byteArg();
            m.w8(rna + Rna::stmType, value);
            psmSetStmType(m.r32(rna + Rna::psm), u32(static_cast<int8_t>(value)));
            break;
        }
        case 12: // core (a signed byte)
        {
            const uint32_t value = byteArg();
            m.w8(rna + Rna::core, value);
            psmSetCore(m.r32(rna + Rna::psm), u32(static_cast<int8_t>(value)));
            break;
        }
        case 13: // balance
            psmSetBalance(m.r32(rna + Rna::psm), m.r32(record + L::RnaRecord::arg));
            break;
        default: // 6, 7, 11: nothing
            break;
        }
    }
}
