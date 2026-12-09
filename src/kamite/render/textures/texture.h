// A texture of the port's own (swap-plan.md step 1): its PCSX2 pack name (so HD packs and the prompts keep their names)
// and its texels decoded to RGBA8, from the port's own GS memory (gs_memory.h) and palette (gs_clut.h).
//
// Both follow PCSX2's GSTextureCache exactly, because both are checked against it: the name is its HashCacheKey (XXH3
// over the texture's GS blocks, or over its expanded texels when it is small, a region or a format that owns part of a
// word; the palette's XXH3; TEX0's format and size; the region's size), the texels its PreloadTexture with the palette
// expanded on the CPU (GHR's GPU palette conversion is off), alpha kept as the GS's 0..128, with GSGetRGBA8AlphaMinMax's
// alpha range.
#pragma once

#include "kamite/render/textures/gs_memory.h"

#include <vector>

namespace kamite::tex
{
	// PCSX2's GSTextureCache::SourceRegion bits: x min / max in the low 32 bits, y min / max in the high (0: none).
	struct Region
	{
		u64 bits = 0;
		bool HasX() const { return static_cast<u32>(bits) != 0; }
		bool HasY() const { return static_cast<u32>(bits >> 32) != 0; }
		int MinX() const { return static_cast<std::int16_t>(bits); }
		int MaxX() const { return static_cast<std::int16_t>((bits >> 16) & 0xFFFFu); }
		int MinY() const { return static_cast<std::int16_t>((bits >> 32) & 0xFFFFu); }
		int MaxY() const { return static_cast<std::int16_t>(bits >> 48); }
		int Width() const { return MaxX() - MinX(); }
		int Height() const { return MaxY() - MinY(); }
		void SetX(int lo, int hi) { bits |= static_cast<u64>(static_cast<u16>(lo)) | (static_cast<u64>(static_cast<u16>(hi)) << 16); }
		void SetY(int lo, int hi) { bits |= (static_cast<u64>(static_cast<u16>(lo)) << 32) | (static_cast<u64>(static_cast<u16>(hi)) << 48); }
		// PCSX2's SourceRegion::Create: region clamp / repeat narrower than the texture
		static Region FromClamp(u64 tex0, u64 clamp);
	};

	// A texture as a draw names it.
	struct Desc
	{
		u64 tex0 = 0;  // TEX0 (TBP0, TBW, PSM, TW, TH; the palette is passed separately)
		u64 texa = 0;  // TEXA (the CT24 / CT16 expansion)
		Region region; // the source region (PCSX2's)
		int Width() const;  // the texture's width / height as PCSX2 sizes its source (the region's, else 1 << TW / TH)
		int Height() const;
	};

	// PCSX2's HashCacheKey: equal keys = the same texture name in a pack.
	struct Key
	{
		u64 tex0_hash = 0, clut_hash = 0;
		u64 tex0 = 0; // TEX0 & PSM, TW, TH
		u64 texa = 0; // TEXA & TA0, AEM, TA1 for the CT24 / CT16 formats, else 0
		u16 rw = 0, rh = 0;
		bool operator==(const Key& o) const
		{
			return tex0_hash == o.tex0_hash && clut_hash == o.clut_hash && tex0 == o.tex0 && texa == o.texa && rw == o.rw && rh == o.rh;
		}
	};
	struct KeyHasher
	{
		std::size_t operator()(const Key& k) const;
	};

	// Whether this model can name and decode the texture: a known format, every block it reads known, a palette given
	// for a palette format.
	// newest: when given, the newest stamp among the texture's blocks (what a name made now stays right for)
	bool Supported(const Memory& mem, const Desc& d, bool have_palette, u32* newest = nullptr);

	// The texture's pack name; pal: the 32-bit palette (count 16 / 256) for a palette format, else null.
	Key MakeKey(const Memory& mem, const Desc& d, const u32* pal, u32 count);

	// The texture's texels (Width() x Height(), RGBA8 rows, top row first) and their alpha range.
	struct Texels
	{
		int w = 0, h = 0;
		std::vector<u32> rgba;
		u8 alpha_min = 0, alpha_max = 255;
	};
	void Decode(const Memory& mem, const Desc& d, const u32* pal, Texels& out);
} // namespace kamite::tex
