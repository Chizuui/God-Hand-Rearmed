// A texture of the port's own: see texture.h.
#include "kamite/render/textures/texture.h"

#include <algorithm>
#include <cstring>

// XXH3, the hash PCSX2's pack names use (thirdparty/pcsx2/3rdparty/include/xxhash.h, 0.8.3, BSD 2-clause; it moves with
// this code when pcsx2gs goes).
#ifndef XXH_INLINE_ALL
#define XXH_STATIC_LINKING_ONLY 1
#define XXH_INLINE_ALL 1
#endif
#include <xxhash.h>

namespace kamite::tex
{
	namespace
	{
		struct Tex0Bits
		{
			u32 tbp, tbw, psm, tw, th;
			explicit Tex0Bits(u64 v)
				: tbp(static_cast<u32>(v & 0x3FFF))
				, tbw(static_cast<u32>((v >> 14) & 0x3F))
				, psm(static_cast<u32>((v >> 20) & 0x3F))
				, tw(static_cast<u32>((v >> 26) & 0xF))
				, th(static_cast<u32>((v >> 30) & 0xF))
			{
			}
		};
		struct Rect
		{
			int l, t, r, b;
		};
		// PCSX2's GIFRegTEXA: TA0 0-7, AEM 15, TA1 32-39
		struct Texa
		{
			u32 ta0, ta1;
			bool aem;
			explicit Texa(u64 v)
				: ta0(static_cast<u32>(v & 0xFF))
				, ta1(static_cast<u32>((v >> 32) & 0xFF))
				, aem(((v >> 15) & 1) != 0)
			{
			}
		};

		// PCSX2's GSLocalMemory::psm_t::fmt (0: 32-bit, 1: 24-bit, 2: 16-bit, 3: 8-bit palette, 4: 4-bit palette...),
		// what HashCacheKey reads it for: a direct format below 32 bits takes TEXA into the name.
		inline bool TexaInName(u32 psm) { return psm == PSM_CT24 || psm == PSM_CT16 || psm == PSM_CT16S; }

		// The colour of a direct-format texel as PCSX2's rtx expands it (GSBlock's Expand24to32 / Expand16to32).
		inline u32 Expand(u32 psm, u32 raw, const Texa& a)
		{
			switch (psm)
			{
				case PSM_CT24:
				{
					const u32 c = raw & 0x00FFFFFFu;
					return c | ((a.aem && c == 0) ? 0u : (a.ta0 << 24));
				}
				case PSM_CT16:
				case PSM_CT16S:
				{
					const u32 c = raw & 0xFFFFu;
					const u32 rgb = ((c << 3) & 0xF8u) | ((c << 6) & 0xF800u) | ((c << 9) & 0xF80000u);
					const u32 ta = (c & 0x8000u) ? a.ta1 : a.ta0;
					return rgb | ((a.aem && c == 0) ? 0u : (ta << 24));
				}
				default:
					return raw;
			}
		}

		Rect TexRect(const Desc& d, int tw, int th)
		{
			return {d.region.HasX() ? d.region.MinX() : 0, d.region.HasY() ? d.region.MinY() : 0,
				d.region.HasX() ? d.region.MaxX() : tw, d.region.HasY() ? d.region.MaxY() : th};
		}
		Rect AlignOut(const Rect& r, const Psm& p)
		{
			const int bx = p.bsx, by = p.bsy;
			auto down = [](int v, int a) { return v & ~(a - 1); };
			auto up = [](int v, int a) { return (v + a - 1) & ~(a - 1); };
			return {down(r.l, bx), down(r.t, by), up(r.r, bx), up(r.b, by)};
		}
	} // namespace

	Region Region::FromClamp(u64 tex0, u64 clamp)
	{
		// PCSX2's GSTextureCache::SourceRegion::Create
		Region region;
		const Tex0Bits t(tex0);
		const u32 wms = static_cast<u32>(clamp & 3), wmt = static_cast<u32>((clamp >> 2) & 3);
		const u32 minu = static_cast<u32>((clamp >> 4) & 0x3FF), maxu = static_cast<u32>((clamp >> 14) & 0x3FF);
		const u32 minv = static_cast<u32>((clamp >> 24) & 0x3FF), maxv = static_cast<u32>((clamp >> 34) & 0x3FF);
		if (wms == 2 && maxu >= minu)
		{
			const u32 rw = maxu - minu + 1;
			if (rw < (1u << t.tw) || maxu >= (1u << t.tw))
				region.SetX(static_cast<int>(minu), static_cast<int>(maxu + 1));
		}
		else if (wms == 3 && minu != 0)
		{
			const u32 rw = ((minu | maxu) - maxu) + 1;
			if (rw < (1u << t.tw) || (maxu != 0 && (rw <= (1u << t.tw))))
				region.SetX(static_cast<int>(maxu), static_cast<int>((minu | maxu) + 1));
		}
		if (wmt == 2 && maxv >= minv)
		{
			const u32 rh = maxv - minv + 1;
			if (rh < (1u << t.th) || maxv >= (1u << t.th))
				region.SetY(static_cast<int>(minv), static_cast<int>(maxv + 1));
		}
		else if (wmt == 3 && minv != 0)
		{
			const u32 rh = ((minv | maxv) - maxv) + 1;
			if (rh < (1u << t.th) || (maxv != 0 && (rh <= (1u << t.th))))
				region.SetY(static_cast<int>(maxv), static_cast<int>((minv | maxv) + 1));
		}
		return region;
	}

	int Desc::Width() const { return region.HasX() ? region.Width() : (1 << Tex0Bits(tex0).tw); }
	int Desc::Height() const { return region.HasY() ? region.Height() : (1 << Tex0Bits(tex0).th); }

	std::size_t KeyHasher::operator()(const Key& k) const
	{
		u64 h = k.tex0_hash ^ (k.clut_hash * 0x9E3779B97F4A7C15ull) ^ (k.tex0 << 7) ^ (k.texa * 0xC2B2AE3D27D4EB4Full) ^
				(static_cast<u64>(k.rw) << 32) ^ (static_cast<u64>(k.rh) << 48);
		return static_cast<std::size_t>(h ^ (h >> 29));
	}

	bool Supported(const Memory& mem, const Desc& d, bool have_palette, u32* newest)
	{
		const Tex0Bits t(d.tex0);
		const Psm& p = PsmOf(t.psm);
		if (!p.known || (p.pal != 0 && !have_palette))
			return false;
		if ((t.tw > 10 && !d.region.HasX()) || (t.th > 10 && !d.region.HasY()))
			return false;
		const int tw = d.Width(), th = d.Height();
		if (tw <= 0 || th <= 0)
			return false;
		const Rect r = TexRect(d, tw, th);
		bool unknown = false;
		const u32 stamp = mem.Scan(t.psm, t.tbp, t.tbw, r.l, r.t, r.r, r.b, unknown);
		if (newest)
			*newest = stamp;
		return !unknown;
	}

	Key MakeKey(const Memory& mem, const Desc& d, const u32* pal, u32 count)
	{
		const Tex0Bits t(d.tex0);
		const Psm& p = PsmOf(t.psm);
		Key k;
		k.tex0 = d.tex0 & 0x00000003FFF00000ull;
		k.texa = (p.pal == 0 && TexaInName(t.psm)) ? (d.texa & 0x000000FF000080FFull) : 0;
		k.clut_hash = (p.pal != 0 && pal) ? XXH3_64bits(pal, sizeof(u32) * count) : 0;
		k.rw = static_cast<u16>(d.region.Width());
		k.rh = static_cast<u16>(d.region.Height());

		// PCSX2's HashTextureLevel (base level only: GHR's lookups hash a mip range of 0 .. 0)
		const int tw = d.Width(), th = d.Height();
		const Rect r = TexRect(d, tw, th);
		const Rect br = AlignOut(r, p);
		if (tw < p.bsx || th < p.bsy || p.fmsk != 0xFFFFFFFFu || d.region.MaxX() > 0 || d.region.MinY() > 0)
		{
			// the texels expanded (palette formats: one index byte a texel; direct formats: RGBA8 through TEXA), each row
			// from its byte (r.l - br.l) on, tw bytes / words long (PCSX2 offsets the RGBA rows by bytes, not texels:
			// kept, as the names depend on it)
			const bool palette = p.pal != 0;
			const int esz = palette ? 1 : 4;
			const Texa a(d.texa);
			const int width = br.r - br.l;
			std::vector<u8> row(static_cast<std::size_t>(width) * 4 + 64, 0);
			const std::size_t row_size = static_cast<std::size_t>(tw) * esz;
			const std::size_t skip = static_cast<std::size_t>(r.l - br.l);
			XXH3_state_t st;
			XXH3_64bits_reset(&st);
			for (int y = r.t; y < r.t + th; ++y)
			{
				for (int x = 0; x < width; ++x)
				{
					const u32 raw = mem.Texel(t.psm, t.tbp, t.tbw, static_cast<u32>(br.l + x), static_cast<u32>(y));
					if (palette)
						row[static_cast<std::size_t>(x)] = static_cast<u8>(raw);
					else
					{
						const u32 c = Expand(t.psm, raw, a);
						std::memcpy(&row[static_cast<std::size_t>(x) * 4], &c, 4);
					}
				}
				XXH3_64bits_update(&st, row.data() + skip, row_size);
			}
			k.tex0_hash = XXH3_64bits_digest(&st);
		}
		else
		{
			// the blocks one after another, hashed in one go (the same hash as fed a block at a time, about twice as fast)
			thread_local std::vector<u8> blocks;
			blocks.resize(static_cast<std::size_t>((br.r - br.l) / p.bsx) * static_cast<std::size_t>((br.b - br.t) / p.bsy) * 256);
			const std::size_t n = mem.Gather(t.psm, t.tbp, t.tbw, r.l, r.t, r.r, r.b, blocks.data());
			k.tex0_hash = XXH3_64bits(blocks.data(), n);
		}
		return k;
	}

	void Decode(const Memory& mem, const Desc& d, const u32* pal, Texels& out)
	{
		const Tex0Bits t(d.tex0);
		const Psm& p = PsmOf(t.psm);
		const int tw = d.Width(), th = d.Height();
		const Rect r = TexRect(d, tw, th);
		const Texa a(d.texa);
		out.w = tw;
		out.h = th;
		out.rgba.resize(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th));
		u32 amin = 255, amax = 0;
		u32* o = out.rgba.data();
		for (int y = 0; y < th; ++y)
			for (int x = 0; x < tw; ++x)
			{
				const u32 raw = mem.Texel(t.psm, t.tbp, t.tbw, static_cast<u32>(r.l + x), static_cast<u32>(r.t + y));
				const u32 c = p.pal != 0 ? pal[raw & (p.pal - 1u)] : Expand(t.psm, raw, a);
				*o++ = c;
				amin = std::min(amin, c >> 24);
				amax = std::max(amax, c >> 24);
			}
		out.alpha_min = static_cast<u8>(amin);
		out.alpha_max = static_cast<u8>(amax);
	}
} // namespace kamite::tex
