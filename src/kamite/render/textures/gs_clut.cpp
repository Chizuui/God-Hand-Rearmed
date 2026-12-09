// The GS's palette buffer: see gs_clut.h.
#include "kamite/render/textures/gs_clut.h"

#include <algorithm>
#include <cstring>

namespace kamite::tex
{
	namespace
	{
		struct Tex0Bits
		{
			u32 psm, cbp, cpsm, csm, csa, cld;
			explicit Tex0Bits(u64 v)
				: psm(static_cast<u32>((v >> 20) & 0x3F))
				, cbp(static_cast<u32>((v >> 37) & 0x3FFF))
				, cpsm(static_cast<u32>((v >> 51) & 0xF))
				, csm(static_cast<u32>((v >> 55) & 1))
				, csa(static_cast<u32>((v >> 56) & 0x1F))
				, cld(static_cast<u32>((v >> 61) & 7))
			{
			}
		};
		// The GS tells an 8-bit from a 4-bit texture by the format's low three bits (PCSX2's GSClut constructor).
		inline bool EightBit(u32 psm) { return (psm & 7) == 3; }
		inline bool FourBit(u32 psm) { return (psm & 7) == 4; }
	} // namespace

	void Clut::Reset()
	{
		std::memset(m_buf, 0, sizeof(m_buf));
		m_cbp[0] = m_cbp[1] = 0;
		std::memset(m_unknown, 0, sizeof(m_unknown));
	}

	void Clut::Set(const u16 halves[512], u32 cbp0, u32 cbp1)
	{
		std::memcpy(m_buf, halves, sizeof(m_buf));
		m_cbp[0] = cbp0;
		m_cbp[1] = cbp1;
		std::memset(m_unknown, 0, sizeof(m_unknown));
	}

	bool Clut::Apply(u64 tex0, u64 /*texclut*/, const Memory& mem)
	{
		const Tex0Bits t(tex0);
		++m_counts.tex0;
		// PCSX2's GSClut::WriteTest / CanLoadCLUT: no palette format, no load (and CBP0 / CBP1 stay)
		if ((t.psm & 7) < 3)
			return false;
		switch (t.cld)
		{
			case 1:
				break;
			case 2:
				m_cbp[0] = t.cbp;
				break;
			case 3:
				m_cbp[1] = t.cbp;
				break;
			case 4:
				if (m_cbp[0] == t.cbp)
					return false;
				m_cbp[0] = t.cbp;
				break;
			case 5:
				if (m_cbp[1] == t.cbp)
					return false;
				m_cbp[1] = t.cbp;
				break;
			default: // 0, and 6 / 7 (PCSX2: never loads)
				return false;
		}
		const bool eight = EightBit(t.psm), four = FourBit(t.psm);
		if (!eight && !four)
			return false; // PCSX2's WriteCLUT_NULL
		const bool ct32 = t.cpsm == PSM_CT32 || t.cpsm == PSM_CT24;
		if (t.csm != 0 || !ct32)
		{
			// CSM2, or a CT16 / CT16S palette (or an invalid CPSM): not modelled; what it may have written is unknown
			if (t.csm != 0 || t.cpsm == PSM_CT16 || t.cpsm == PSM_CT16S)
			{
				++m_counts.unknown_loads;
				std::memset(m_unknown, 1, sizeof(m_unknown));
			}
			return true;
		}
		++m_counts.loads;
		if (four)
		{
			// 16 entries: an 8 x 2 CT32 picture at CBP, into group CSA & 15
			const u32 g = t.csa & 15;
			u32 pic[16];
			mem.Picture32(t.cbp, 8, 2, pic);
			for (u32 e = 0; e < 16; ++e)
			{
				const u32 c = pic[e];
				m_buf[g * 16 + e] = static_cast<u16>(c);
				m_buf[256 + g * 16 + e] = static_cast<u16>(c >> 16);
			}
			m_unknown[g] = 0;
		}
		else
		{
			// 256 entries: a 16 x 16 CT32 picture at CBP, CSM1's order (entries 8-15 and 16-23 of every 32 swapped);
			// groups below CSA & 15 are not loaded (PCSX2's WriteCLUT_T32_I8_CSM1 starts at that group)
			u32 pic[256];
			mem.Picture32(t.cbp, 16, 16, pic);
			for (u32 g = t.csa & 15; g < 16; ++g)
			{
				for (u32 j = 0; j < 16; ++j)
				{
					const u32 e = g * 16 + j;
					const u32 l = (e & 0xE7u) | ((e & 0x08u) << 1) | ((e & 0x10u) >> 1);
					const u32 c = pic[l]; // texel (l & 15, l >> 4)
					m_buf[e] = static_cast<u16>(c);
					m_buf[256 + e] = static_cast<u16>(c >> 16);
				}
				m_unknown[g] = 0;
			}
		}
		return true;
	}

	bool Clut::Read32(u64 tex0, u32 out[256], u32& count) const
	{
		const Tex0Bits t(tex0);
		count = 0;
		const Psm& p = PsmOf(t.psm);
		if (!p.known || p.pal == 0)
			return false;
		if (!(t.cpsm == PSM_CT32 || t.cpsm == PSM_CT24) || t.csm != 0)
			return false; // a CT16 palette's TEXA expansion / CSM2's reads: not modelled
		count = p.pal;
		if (p.pal == 256)
		{
			// PCSX2's ReadCLUT_T32_I8: group g reads from min(16 g + 16 (CSA & 15), 240)
			const u32 offset = (t.csa & 15) << 4;
			for (u32 i = 0; i < 256; i += 16)
			{
				const u32 from = std::min(i + offset, 240u);
				if (m_unknown[from >> 4])
					return false;
				for (u32 j = 0; j < 16; ++j)
					out[i + j] = static_cast<u32>(m_buf[from + j]) | (static_cast<u32>(m_buf[256 + from + j]) << 16);
			}
		}
		else
		{
			const u32 from = (t.csa & 15) << 4;
			if (m_unknown[from >> 4])
				return false;
			for (u32 j = 0; j < 16; ++j)
				out[j] = static_cast<u32>(m_buf[from + j]) | (static_cast<u32>(m_buf[256 + from + j]) << 16);
		}
		return true;
	}
} // namespace kamite::tex
