// The GS's palette buffer (CLUT) for the port's own textures (swap-plan.md step 1): loaded from the port's own GS memory
// (gs_memory.h) when the game writes TEX0 / TEX2 with a CLUT load, read as PCSX2's GSClut::Read32 reads it (the 32-bit
// palette a texture's texels index; its XXH3 is the CLUT half of a pack name).
//
// The buffer is laid out as the GS's (and PCSX2's): 256 16-bit low halves, then the 256 high halves; a CT32 entry k is
// low[k] | high[k] << 16. Loads: CSM1 with a CT32 / CT24 palette (every load God Hand makes: swap-plan.md's census).
// A CT16 / CT16S or CSM2 load is not modelled: what it writes is marked unknown, and a palette that reads it says so
// (the texture is then left to the GS's cache, counted).
#pragma once

#include "kamite/render/textures/gs_memory.h"

namespace kamite::tex
{
	class Clut
	{
	public:
		Clut() { Reset(); }
		void Reset(); // as PCSX2's GSClut::Reset (a GS reset or a save state's load): zeros, CBP0 = CBP1 = 0
		// Started from another model's state (pcsx2gs's, when the port's own textures are switched on mid-run)
		void Set(const u16 halves[512], u32 cbp0, u32 cbp1);

		// A TEX0 the GS applies (TEX0_1 / TEX0_2, or TEX2 merged into one): when its CLD loads the CLUT (and moves
		// CBP0 / CBP1), the palette at TEX0.CBP is read from mem. Returns true when it loaded.
		bool Apply(u64 tex0, u64 texclut, const Memory& mem);

		// The palette a texture in TEX0's format reads (16 or 256 entries; 32-bit, PCSX2's m_buff32 after Read32).
		// false: the palette reads entries this model does not know (a CT16 / CSM2 load), or TEX0 has no palette.
		bool Read32(u64 tex0, u32 out[256], u32& count) const;

		const u16* Buffer() const { return m_buf; } // the 512 halves (checked against PCSX2's)
		u32 Cbp(int i) const { return m_cbp[i & 1]; }
		struct Counts
		{
			u64 tex0 = 0, loads = 0, unknown_loads = 0;
		};
		const Counts& counts() const { return m_counts; }

	private:
		u16 m_buf[512] = {};
		u32 m_cbp[2] = {};
		u8 m_unknown[16] = {}; // per group of 16 entries (both halves): written by a load not modelled here
		Counts m_counts;
	};
} // namespace kamite::tex
