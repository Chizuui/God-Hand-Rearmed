// The swap's step 1 inside pcsx2gs: see NativeTextures.h.
#include "NativeTextures.h"

#include "NativeCapture.h"
#include "GS/Renderers/HW/GSRendererHW.h"

#include "GS/GSLocalMemory.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/Common/GSRenderer.h"
#include "GS/Renderers/HW/GSTextureCache.h"
#include "GS/Renderers/HW/GSTextureReplacements.h"

#include "kamite/render/textures/gs_clut.h"
#include "kamite/render/textures/gs_memory.h"
#include "kamite/render/textures/texture.h"

#ifndef XXH_INLINE_ALL
#define XXH_STATIC_LINKING_ONLY 1
#define XXH_INLINE_ALL 1
#endif
#include <xxhash.h>

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace pcsx2gs
{
	extern std::atomic<uint32_t> g_frame; // Bridge.cpp: fields presented
}

namespace pcsx2gs::tex
{
	std::atomic<int> g_mode{0};
	std::atomic<bool> g_timed{false};
}

namespace
{
	using kamite::tex::Key;
	using kamite::tex::KeyHasher;

	struct Stats
	{
		u64 syncs = 0, pos_differ = 0;
		u64 resent = 0, resent_bytes = 0, whole = 0, whole_bytes = 0; // whole transfers in one part; the same bytes to the same place, untouched since
		double resent_ms = 0.0;
		u64 lookups = 0, no_source = 0, from_target = 0, unsupported = 0, region_heuristic = 0, tex0_differ = 0;
		u64 reuse_same = 0, reuse_differ = 0; // check: a name kept while its blocks did not change, against a fresh one
		u64 names_same = 0, names_differ = 0, palettes_differ = 0, clut_buffers_differ = 0, blocks_differ = 0, sizes_differ = 0;
		u64 texels_compared = 0, texels_differ = 0, alpha_differ = 0, replaced = 0;
		u64 views_same = 0, views_differ = 0;
		// live
		u64 own = 0, own_reused = 0, own_new_names = 0, own_cache_hits = 0, own_created = 0, own_aged = 0, own_bytes = 0, handbacks_after_own = 0;
		u64 declined[8] = {}; // DeclineWhy
		u64 target_overlap_memory = 0, target_overlap_missed = 0; // check: ours would decline, the GS used memory / ours would serve, the GS used a target
		double own_ms = 0.0, decode_ms = 0.0;
		double write_ms = 0.0, clut_ms = 0.0, check_ms = 0.0, gs_write_ms = 0.0; // gs_write: the GS's own writes of the same transfers
		u32 first_frame = 0;
		std::vector<std::string> notes;
	};

	enum DeclineWhy : u8 { D_FORMAT, D_PALETTE, D_UNKNOWN, D_TARGET, D_PACK, D_ALLOC, D_COUNT };
	constexpr const char* kDeclineNames[D_COUNT] = {"format / size", "palette not modelled", "GS memory not known here",
		"a GS target overlaps it", "a pack replaces it", "no GPU texture"};

	int g_applied = 0;
	std::unique_ptr<kamite::tex::Memory> g_mem;
	kamite::tex::Clut g_clut;
	Stats g_s;
	std::unordered_map<Key, std::pair<u8, u8>, KeyHasher> g_seen; // names whose texels were compared, and their alpha range

	using Clock = std::chrono::steady_clock;
	// the render.txt timers: a clock read only where one is written (play pays none); an untimed start is the epoch
	Clock::time_point Now() { return pcsx2gs::tex::g_timed.load(std::memory_order_relaxed) ? Clock::now() : Clock::time_point{}; }
	double Ms(Clock::time_point a)
	{
		return a == Clock::time_point{} ? 0.0 : std::chrono::duration<double, std::milli>(Clock::now() - a).count();
	}

	void Note(const char* fmt, ...)
	{
		if (g_s.notes.size() >= 24)
			return;
		char line[320];
		va_list ap;
		va_start(ap, fmt);
		std::vsnprintf(line, sizeof(line), fmt, ap);
		va_end(ap);
		g_s.notes.emplace_back(line);
	}

	// On the GS thread at every hook: a change of mode takes effect here; switched on, the port's memory and CLUT start
	// as the GS's are now.
	bool Ready()
	{
		const int m = pcsx2gs::tex::g_mode.load(std::memory_order_relaxed);
		if (m != g_applied && g_gs_renderer) // (a hook from the renderer's own construction waits for the next one)
		{
			std::fprintf(stderr, "[pcsx2-gs] own textures: mode %d (was %d)\n", m, g_applied);
			g_applied = m;
			if (m != 0)
			{
				if (!g_mem)
					g_mem = std::make_unique<kamite::tex::Memory>();
				const GSLocalMemory& mem = g_gs_renderer->m_mem;
				g_mem->Load(mem.m_vm8, GSLocalMemory::m_vmsize);
				g_clut.Set(mem.m_clut.KamiteBuffer(), mem.m_clut.KamiteCBP(0), mem.m_clut.KamiteCBP(1));
				++g_s.syncs;
				g_s.first_frame = pcsx2gs::g_frame.load(std::memory_order_relaxed);
			}
		}
		return m != 0 && g_mem;
	}

	// PCSX2's PreloadTexture on the CPU: the texels its hash cache uploads for a source.
	void Pcsx2Texels(const GSLocalMemory& cmem, const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, GSTextureCache::SourceRegion region,
		std::vector<u32>& out, int& w, int& h)
	{
		GSLocalMemory& mem = const_cast<GSLocalMemory&>(cmem); // the readers take it non-const; they only read
		const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
		const int tw = region.HasX() ? region.GetWidth() : (1 << TEX0.TW);
		const int th = region.HasY() ? region.GetHeight() : (1 << TEX0.TH);
		const GSVector4i rect(region.GetRect(tw, th));
		const GSVector4i block_rect(rect.ralign<Align_Outside>(psm.bs));
		const GSOffset off(mem.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM));
		const u32 pitch = (static_cast<u32>(block_rect.width()) * 4u + 31u) & ~31u;
		static std::vector<u8> buff;
		buff.assign(static_cast<size_t>(pitch) * static_cast<size_t>(block_rect.height() + 1) + 64, 0);
		psm.rtx(mem, off, block_rect, buff.data(), static_cast<int>(pitch), TEXA);
		const u8* ptr = buff.data() + (pitch * static_cast<u32>(rect.top - block_rect.top)) + (static_cast<u32>(rect.left - block_rect.left) << 2);
		w = tw;
		h = th;
		out.resize(static_cast<size_t>(tw) * static_cast<size_t>(th));
		for (int y = 0; y < th; y++)
			std::memcpy(&out[static_cast<size_t>(y) * static_cast<size_t>(tw)], ptr + static_cast<size_t>(y) * pitch, static_cast<size_t>(tw) * 4u);
	}
	// The texture's rectangle in its buffer (the region's, else 0, 0 .. 1 << TW, 1 << TH)
	GSVector4i TexRect(const kamite::tex::Desc& d)
	{
		const int l = d.region.HasX() ? d.region.MinX() : 0, t = d.region.HasY() ? d.region.MinY() : 0;
		return GSVector4i(l, t, l + d.Width(), t + d.Height());
	}

	// The source view the derivation gets for one of the port's own textures (no GPU texture yet in the check): as the
	// GS cache makes a memory source from its hash cache (CreateSource / LookupHashCache, the palette expanded on the CPU).
	void OwnView(const GIFRegTEX0& TEX0, const kamite::tex::Desc& d, bool hash_lod, std::pair<u8, u8> alpha, pcsx2gs::native::SourceView& v)
	{
		v = {};
		const int tw = d.Width(), th = d.Height();
		v.id = &g_s; // a source of ours (any stable non-null address)
		v.tex_size = GSVector2i(tw, th);
		v.tex_mips = !hash_lod ? 1 : GSConfig.HWMipmap ? std::min(1, GSDevice::GetMipmapLevelsForSize(tw, th)) : GSDevice::GetMipmapLevelsForSize(tw, th);
		v.TEX0 = TEX0;
		v.unscaled = GSVector2i(tw, th);
		v.scale = 1.0f;
		v.region = d.region.bits;
		v.from_hash_cache = true;
		v.valid_alpha_minmax = true;
		v.alpha_min = alpha.first;
		v.alpha_max = alpha.second;
	}
} // namespace

namespace
{
	// How many whole transfers send the same bytes to the same place again, with nothing written there since (what
	// skipping such writes would save; measured before it is built)
	struct ResendKey
	{
		u64 a, b;
		bool operator==(const ResendKey& o) const { return a == o.a && b == o.b; }
	};
	struct ResendHasher
	{
		std::size_t operator()(const ResendKey& k) const { return static_cast<std::size_t>(k.a * 0x9E3779B97F4A7C15ull ^ k.b); }
	};
	struct Resend
	{
		u64 hash = 0;
		u32 stamp = 0; // the newest stamp of its blocks after it was written
	};
	std::unordered_map<ResendKey, Resend, ResendHasher> g_resends;

	u32 NewestStampRect(u32 bp, u32 bw, u32 psm, int l, int t, int r, int b)
	{
		if (!kamite::tex::PsmOf(psm).known)
			return 0;
		bool unknown = false;
		return g_mem->Scan(psm, bp, bw, l, t, r, b, unknown);
	}
} // namespace

u64 pcsx2gs::tex::Ticks()
{
	// 1 when untimed: still "fed" for GSState's hooks, no clock read
	return g_timed.load(std::memory_order_relaxed) ? static_cast<u64>(Clock::now().time_since_epoch().count()) : 1u;
}

void pcsx2gs::tex::Write(u32 psm, int tx, int ty, const u8* src, int len, const GIFRegBITBLTBUF& blit, const GIFRegTRXPOS& pos,
	const GIFRegTRXREG& reg, int ptx, int pty, u64 gs_start)
{
	if (gs_start > 1)
		g_s.gs_write_ms += std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch() - Clock::duration(gs_start)).count();
	if (!Ready())
		return;
	const int total = static_cast<int>((reg.RRW * reg.RRH * GSLocalMemory::m_psm[psm].trbpp + 7) >> 3);
	// (measured in the check only, so a live run's CPU is what play would pay)
	const bool whole = g_applied == 1 && tx == static_cast<int>(pos.DSAX) && ty == static_cast<int>(pos.DSAY) && len == total && reg.RRW && reg.RRH;
	Resend* rs = nullptr;
	bool same = false;
	if (whole)
	{
		const auto tr = Now();
		const ResendKey k{(static_cast<u64>(blit.DBP) | (static_cast<u64>(blit.DBW) << 14) | (static_cast<u64>(psm) << 20)) |
							  (static_cast<u64>(pos.DSAX) << 26) | (static_cast<u64>(pos.DSAY) << 37),
			static_cast<u64>(reg.RRW) | (static_cast<u64>(reg.RRH) << 12)};
		const u64 h = XXH3_64bits(src, static_cast<size_t>(len));
		rs = &g_resends[k];
		same = rs->hash == h && rs->stamp != 0 &&
			   rs->stamp == NewestStampRect(blit.DBP, blit.DBW, psm, static_cast<int>(pos.DSAX), static_cast<int>(pos.DSAY),
								 static_cast<int>(pos.DSAX + reg.RRW), static_cast<int>(pos.DSAY + reg.RRH));
		rs->hash = h;
		++g_s.whole;
		g_s.whole_bytes += static_cast<u64>(len);
		if (same)
		{
			++g_s.resent;
			g_s.resent_bytes += static_cast<u64>(len);
		}
		g_s.resent_ms += Ms(tr);
		if (g_resends.size() > 8192)
			g_resends.clear();
	}
	const auto t0 = Now();
	int x = tx, y = ty;
	g_mem->WriteImage(psm, x, y, src, len, blit.DBP, blit.DBW, static_cast<int>(pos.DSAX), static_cast<int>(pos.DSAY),
		static_cast<int>(reg.RRW), static_cast<int>(reg.RRH));
	g_s.write_ms += Ms(t0);
	if (rs)
	{
		const auto tr = Now();
		rs->stamp = NewestStampRect(blit.DBP, blit.DBW, psm, static_cast<int>(pos.DSAX), static_cast<int>(pos.DSAY),
			static_cast<int>(pos.DSAX + reg.RRW), static_cast<int>(pos.DSAY + reg.RRH));
		g_s.resent_ms += Ms(tr);
	}
	if (x != ptx || y != pty)
	{
		++g_s.pos_differ;
		Note("transfer psm %02x %ux%u at %u,%u bp %x bw %u: the GS left it at %d,%d, ours at %d,%d", psm, reg.RRW, reg.RRH, pos.DSAX,
			pos.DSAY, blit.DBP, blit.DBW, ptx, pty, x, y);
	}
}

void pcsx2gs::tex::Move(const GIFRegBITBLTBUF& blit, const GIFRegTRXPOS& pos, const GIFRegTRXREG& reg)
{
	if (!Ready())
		return;
	g_mem->Move(blit.SBP, blit.SBW, blit.SPSM, static_cast<int>(pos.SSAX), static_cast<int>(pos.SSAY), blit.DBP, blit.DBW, blit.DPSM,
		static_cast<int>(pos.DSAX), static_cast<int>(pos.DSAY), static_cast<int>(reg.RRW), static_cast<int>(reg.RRH), pos.DIRX != 0,
		pos.DIRY != 0);
}

void pcsx2gs::tex::Reset()
{
	if (!Ready())
		return;
	g_clut.Reset();
}

const kamite::tex::Memory* pcsx2gs::tex::Own()
{
	return Ready() ? g_mem.get() : nullptr;
}

void pcsx2gs::tex::Load(const u8* data, std::size_t size)
{
	if (!Ready())
		return;
	g_mem->Load(data, size);
}

void pcsx2gs::tex::Tex0(const GIFRegTEX0& TEX0, const GIFRegTEXCLUT& TEXCLUT)
{
	if (!Ready())
		return;
	const auto t0 = Now();
	g_clut.Apply(TEX0.U64, TEXCLUT.U64, *g_mem);
	g_s.clut_ms += Ms(t0);
}

namespace
{
	const Key& NameOf(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const kamite::tex::Desc& d, const u32* pal, u32 count, u32 stamp, bool& reused);
} // namespace

void pcsx2gs::tex::CheckSource(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GIFRegCLAMP& CLAMP, bool hash_lod, const void* source)
{
	if (!Ready() || g_applied != 1 || !g_gs_renderer)
		return;
	const auto t0 = Now();
	const auto* src = static_cast<const GSTextureCache::Source*>(source);
	const GSLocalMemory& mem = g_gs_renderer->m_mem;
	++g_s.lookups;
	if (!src)
	{
		++g_s.no_source;
		return;
	}
	kamite::tex::Desc d;
	d.tex0 = TEX0.U64;
	d.texa = TEXA.U64;
	d.region = kamite::tex::Region::FromClamp(TEX0.U64, CLAMP.U64);
	const bool overlap = pcsx2gs::native::HW::TargetOverlaps(TEX0.TBP0, TEX0.TBW, TEX0.PSM, TexRect(d));
	if (src->m_target || src->m_from_target || src->m_shared_texture)
	{
		++g_s.from_target;
		if (!overlap)
		{
			++g_s.target_overlap_missed; // live would have served its own texture where the GS used a target: must stay 0
			Note("TEX0 %016llx: the GS took it from a target that the overlap test missed", static_cast<unsigned long long>(TEX0.U64));
		}
		return;
	}
	if (overlap)
		++g_s.target_overlap_memory; // live declines it, the GS used memory (only costs)
	if (d.region.bits != src->m_region.bits)
	{
		// the GS cache's own region heuristics (a recent upload's size: CreateSource) took another region
		++g_s.region_heuristic;
		Note("TEX0 %016llx CLAMP %016llx: region %016llx from CLAMP, the GS cache's %016llx", static_cast<unsigned long long>(TEX0.U64),
			static_cast<unsigned long long>(CLAMP.U64), static_cast<unsigned long long>(d.region.bits),
			static_cast<unsigned long long>(src->m_region.bits));
		d.region.bits = src->m_region.bits;
	}
	const u64 shape = 0x00000003FFFFFFFFull; // TBP0 TBW PSM TW TH
	if ((src->m_TEX0.U64 ^ TEX0.U64) & shape)
	{
		++g_s.tex0_differ;
		Note("TEX0 %016llx: the GS cache's source has %016llx", static_cast<unsigned long long>(TEX0.U64), static_cast<unsigned long long>(src->m_TEX0.U64));
	}
	const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
	u32 pal[256];
	u32 count = 0;
	bool have_pal = false;
	if (psm.pal > 0)
	{
		have_pal = g_clut.Read32(TEX0.U64, pal, count);
		if (std::memcmp(g_clut.Buffer(), mem.m_clut.KamiteBuffer(), 1024) != 0)
			++g_s.clut_buffers_differ;
		if (have_pal && std::memcmp(pal, static_cast<const u32*>(mem.m_clut), count * 4u) != 0)
		{
			++g_s.palettes_differ;
			Note("TEX0 %016llx: palette (CBP %x CSA %u) differs", static_cast<unsigned long long>(TEX0.U64), static_cast<u32>(TEX0.CBP),
				static_cast<u32>(TEX0.CSA));
		}
	}
	u32 stamp = 0;
	if (!kamite::tex::Supported(*g_mem, d, have_pal, &stamp))
	{
		++g_s.unsupported;
		g_s.check_ms += Ms(t0);
		return;
	}
	// the GS memory the texture reads, ours against the GS's
	{
		const kamite::tex::Psm& p = kamite::tex::PsmOf(TEX0.PSM);
		const int tw = d.Width(), th = d.Height();
		const int l = d.region.HasX() ? d.region.MinX() : 0, t = d.region.HasY() ? d.region.MinY() : 0;
		const int r = l + tw, b = t + th;
		bool differ = false;
		for (int y = t & ~(p.bsy - 1); y < b && !differ; y += p.bsy)
			for (int x = l & ~(p.bsx - 1); x < r && !differ; x += p.bsx)
			{
				const u32 blk = kamite::tex::BlockOf(TEX0.TBP0, TEX0.TBW, TEX0.PSM, static_cast<u32>(x), static_cast<u32>(y));
				if (std::memcmp(g_mem->Block(blk), mem.m_vm8 + (static_cast<size_t>(blk) << 8), 256) != 0)
				{
					differ = true;
					Note("TEX0 %016llx: block %x differs from the GS's", static_cast<unsigned long long>(TEX0.U64), blk);
				}
			}
		if (differ)
			++g_s.blocks_differ;
	}
	const Key ours = kamite::tex::MakeKey(*g_mem, d, have_pal ? pal : nullptr, count);
	{
		// live's name: kept while the texture's blocks' newest stamp stays (a stamp moves only when a block's bytes change)
		bool reused = false;
		const Key& kept = NameOf(TEX0, TEXA, d, have_pal ? pal : nullptr, count, stamp, reused);
		if (reused)
		{
			if (kept == ours)
				++g_s.reuse_same;
			else
			{
				++g_s.reuse_differ;
				Note("TEX0 %016llx region %016llx: the kept name %016llx is stale, now %016llx", static_cast<unsigned long long>(TEX0.U64),
					static_cast<unsigned long long>(d.region.bits), static_cast<unsigned long long>(kept.tex0_hash),
					static_cast<unsigned long long>(ours.tex0_hash));
			}
		}
	}
	GSTextureCache::SourceRegion region;
	region.bits = src->m_region.bits;
	const GSTextureCache::HashCacheKey theirs =
		GSTextureCache::HashCacheKey::Create(src->m_TEX0, TEXA, psm.pal > 0 ? static_cast<const u32*>(mem.m_clut) : nullptr, nullptr, region);
	if (ours.tex0_hash == theirs.TEX0Hash && ours.clut_hash == theirs.CLUTHash && ours.tex0 == theirs.TEX0.U64 && ours.texa == theirs.TEXA.U64 &&
		ours.rw == theirs.region_width && ours.rh == theirs.region_height)
		++g_s.names_same;
	else
	{
		++g_s.names_differ;
		Note("TEX0 %016llx region %016llx: name %016llx-%016llx, the GS's %016llx-%016llx", static_cast<unsigned long long>(TEX0.U64),
			static_cast<unsigned long long>(d.region.bits), static_cast<unsigned long long>(ours.tex0_hash),
			static_cast<unsigned long long>(ours.clut_hash), static_cast<unsigned long long>(theirs.TEX0Hash),
			static_cast<unsigned long long>(theirs.CLUTHash));
	}
	if (src->m_unscaled_size.x != d.Width() || src->m_unscaled_size.y != d.Height())
	{
		++g_s.sizes_differ;
		Note("TEX0 %016llx: size %dx%d, the GS cache's %dx%d", static_cast<unsigned long long>(TEX0.U64), d.Width(), d.Height(),
			src->m_unscaled_size.x, src->m_unscaled_size.y);
	}
	if (src->m_from_hash_cache && src->m_from_hash_cache->is_replacement)
		++g_s.replaced;
	auto seen = g_seen.find(ours);
	if (seen == g_seen.end())
	{
		kamite::tex::Texels t;
		kamite::tex::Decode(*g_mem, d, have_pal ? pal : nullptr, t);
		seen = g_seen.emplace(ours, std::make_pair(t.alpha_min, t.alpha_max)).first;
		std::vector<u32> theirs_texels;
		int w = 0, h = 0;
		Pcsx2Texels(mem, src->m_TEX0, TEXA, region, theirs_texels, w, h);
		++g_s.texels_compared;
		if (w != t.w || h != t.h || std::memcmp(theirs_texels.data(), t.rgba.data(), theirs_texels.size() * 4u) != 0)
		{
			++g_s.texels_differ;
			Note("TEX0 %016llx (%dx%d): texels differ", static_cast<unsigned long long>(TEX0.U64), t.w, t.h);
		}
		if (src->m_valid_alpha_minmax && !(src->m_from_hash_cache && src->m_from_hash_cache->is_replacement) &&
			(src->m_alpha_minmax.first != t.alpha_min || src->m_alpha_minmax.second != t.alpha_max))
		{
			++g_s.alpha_differ;
			Note("TEX0 %016llx: alpha %u..%u, the GS cache's %u..%u", static_cast<unsigned long long>(TEX0.U64), t.alpha_min, t.alpha_max,
				src->m_alpha_minmax.first, src->m_alpha_minmax.second);
		}
	}

	// What the derivation reads of the source (compat/NativeRender.cpp: SnapSource's fields), ours against the GS cache's
	if (!(src->m_from_hash_cache && src->m_from_hash_cache->is_replacement))
	{
		pcsx2gs::native::SourceView v;
		OwnView(TEX0, d, hash_lod, seen->second, v);
		const GSVector2i tex_size = src->m_texture ? src->m_texture->GetSize() : GSVector2i(0, 0);
		const int tex_mips = src->m_texture ? src->m_texture->GetMipmapLevels() : 1;
		const char* field = nullptr;
		if ((v.TEX0.U64 ^ src->m_TEX0.U64) & 0x00000003FFFFFFFFull) field = "TEX0"; // TBP0 .. TH (it reads PSM, TW, TH)
		else if (v.unscaled != src->m_unscaled_size) field = "unscaled size";
		else if (v.tex_size != tex_size) field = "texture size";
		else if (v.tex_mips != tex_mips) field = "mip levels";
		else if (v.scale != src->m_scale) field = "scale";
		else if (v.region != src->m_region.bits) field = "region";
		else if (v.b32 != src->m_32_bits_fmt) field = "32-bit";
		else if (!v.valid_rect.eq(src->m_valid_rect)) field = "valid rect";
		else if ((v.palette != nullptr) != (src->m_palette != nullptr)) field = "palette texture";
		else if (v.from_hash_cache != (src->m_from_hash_cache != nullptr)) field = "hash cache";
		else if (v.valid_alpha_minmax != src->m_valid_alpha_minmax) field = "alpha range known";
		else if (v.alpha_min != src->m_alpha_minmax.first || v.alpha_max != src->m_alpha_minmax.second) field = "alpha range";
		if (field)
		{
			++g_s.views_differ;
			Note("TEX0 %016llx: the source's %s differs (ours / the GS cache's: %dx%d / %dx%d, mips %d / %d, alpha %u..%u / %u..%u)",
				static_cast<unsigned long long>(TEX0.U64), field, v.unscaled.x, v.unscaled.y, src->m_unscaled_size.x, src->m_unscaled_size.y,
				v.tex_mips, tex_mips, v.alpha_min, v.alpha_max, src->m_alpha_minmax.first, src->m_alpha_minmax.second);
		}
		else
			++g_s.views_same;
	}
	g_s.check_ms += Ms(t0);
}

namespace
{
	// live: one GPU texture per name (PCSX2's hash cache, ours), and per draw-side identity (TEX0's shape, the region, the
	// palette) the name last computed for it with the newest stamp of the blocks it read: unchanged blocks, no new hash.
	struct Entry
	{
		GSTexture* tex = nullptr;
		u8 alpha_min = 0, alpha_max = 255;
		int levels = 1;
		bool lod = false; // made for a draw that hashes its mip levels (hash_lod: HW mipmapping or forced trilinear)
		u32 used = 0;     // the field it was last used in
	};
	std::unordered_map<Key, Entry, KeyHasher> g_cache;
	struct SlotKey
	{
		u64 tex0, region, texa, clut;
		bool operator==(const SlotKey& o) const { return tex0 == o.tex0 && region == o.region && texa == o.texa && clut == o.clut; }
	};
	struct SlotHasher
	{
		std::size_t operator()(const SlotKey& k) const
		{
			const u64 h = k.tex0 * 0x9E3779B97F4A7C15ull ^ k.region * 0xC2B2AE3D27D4EB4Full ^ k.clut ^ (k.texa << 17);
			return static_cast<std::size_t>(h ^ (h >> 31));
		}
	};
	struct Slot
	{
		Key key;
		u32 stamp = 0; // the newest stamp of the texture's blocks when the key was made
	};
	std::unordered_map<SlotKey, Slot, SlotHasher> g_slots;
	u32 g_aged_at = 0;

	// PCSX2's hash cache ages entries unused for 30 fields out (GSTextureCache::AgeHashCache); so does ours
	void Age(u32 frame)
	{
		if (frame == g_aged_at)
			return;
		g_aged_at = frame;
		for (auto it = g_cache.begin(); it != g_cache.end();)
		{
			if (frame - it->second.used > 30)
			{
				g_gs_device->Recycle(it->second.tex);
				++g_s.own_aged;
				it = g_cache.erase(it);
			}
			else
				++it;
		}
	}
} // namespace

namespace
{
	// A texture's name: the identity's (TEX0's shape, region, TEXA where it counts, palette) last one while the newest
	// stamp of its blocks is the same (stamps move only when a block's bytes change), else hashed again.
	const Key& NameOf(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const kamite::tex::Desc& d, const u32* pal, u32 count, u32 stamp, bool& reused)
	{
		const SlotKey sk{TEX0.U64 & 0x00000003FFFFFFFFull, d.region.bits,
			(GSLocalMemory::m_psm[TEX0.PSM].pal == 0 && (TEX0.PSM == PSMCT24 || TEX0.PSM == PSMCT16 || TEX0.PSM == PSMCT16S)) ?
				(TEXA.U64 & 0x000000FF000080FFull) :
				0,
			pal ? XXH3_64bits(pal, count * 4u) : 0};
		if (g_slots.size() > 4096 && g_slots.find(sk) == g_slots.end())
			g_slots.clear(); // identities only save a hash; the names stay
		Slot& slot = g_slots[sk];
		reused = slot.stamp == stamp && stamp != 0;
		if (!reused)
		{
			slot.key = kamite::tex::MakeKey(*g_mem, d, pal, count);
			slot.stamp = stamp;
		}
		return slot.key;
	}
} // namespace

bool pcsx2gs::tex::OwnSource(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GIFRegCLAMP& CLAMP, bool hash_lod,
	pcsx2gs::native::SourceView& v)
{
	if (!Ready() || g_applied != 2 || !g_gs_device)
		return false;
	const auto t0 = Now();
	const u32 frame = pcsx2gs::g_frame.load(std::memory_order_relaxed);
	Age(frame);
	auto decline = [&](DeclineWhy why) {
		++g_s.declined[why];
		g_s.own_ms += Ms(t0);
		return false;
	};
	kamite::tex::Desc d;
	d.tex0 = TEX0.U64;
	d.texa = TEXA.U64;
	d.region = kamite::tex::Region::FromClamp(TEX0.U64, CLAMP.U64);
	const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
	u32 pal[256];
	u32 count = 0;
	bool have_pal = false;
	if (psm.pal > 0 && !(have_pal = g_clut.Read32(TEX0.U64, pal, count)))
		return decline(D_PALETTE);
	u32 stamp = 0; // the newest stamp among the texture's blocks (a block's moves only when its bytes change)
	if (!kamite::tex::Supported(*g_mem, d, have_pal, &stamp))
		return decline(kamite::tex::PsmOf(TEX0.PSM).known ? D_UNKNOWN : D_FORMAT);
	// a texture where a GS target lies: the GS cache may take it from the target (drawn there, not in memory)
	if (pcsx2gs::native::HW::TargetOverlaps(TEX0.TBP0, TEX0.TBW, TEX0.PSM, TexRect(d)))
		return decline(D_TARGET);

	bool reused = false;
	const Key& key = NameOf(TEX0, TEXA, d, have_pal ? pal : nullptr, count, stamp, reused);
	++(reused ? g_s.own_reused : g_s.own_new_names);

	// a texture a pack replaces (the prompts are such): the GS cache's, which loads it (step 4 moves that here)
	if (GSConfig.LoadTextureReplacements && GSTextureReplacements::HasAnyReplacementTextures())
	{
		GSTextureCache::HashCacheKey hk;
		hk.TEX0Hash = key.tex0_hash;
		hk.CLUTHash = key.clut_hash;
		hk.TEX0.U64 = key.tex0;
		hk.TEXA.U64 = key.texa;
		hk.region_width = key.rw;
		hk.region_height = key.rh;
		if (GSTextureReplacements::HasReplacementTexture(hk))
			return decline(D_PACK);
	}

	auto it = g_cache.find(key);
	if (it != g_cache.end() && it->second.lod != hash_lod)
	{
		// trilinear switched in the options while playing: the GS cache empties itself (GSUpdateConfig); ours makes this
		// one again with the levels the draw now wants
		g_gs_device->Recycle(it->second.tex);
		g_cache.erase(it);
		it = g_cache.end();
	}
	if (it == g_cache.end())
	{
		const auto t1 = Now();
		kamite::tex::Texels t;
		kamite::tex::Decode(*g_mem, d, have_pal ? pal : nullptr, t);
		const int levels = !hash_lod ? 1 : GSConfig.HWMipmap ? std::min(1, GSDevice::GetMipmapLevelsForSize(t.w, t.h)) : -1;
		GSTexture* tex = g_gs_device->CreateTexture(t.w, t.h, levels, GSTexture::Format::Color);
		if (!tex)
			return decline(D_ALLOC);
		tex->Update(GSVector4i(0, 0, t.w, t.h), t.rgba.data(), static_cast<u32>(t.w) * 4u, 0);
		g_s.own_bytes += static_cast<u64>(t.rgba.size()) * 4u;
		++g_s.own_created;
		Entry e;
		e.tex = tex;
		e.alpha_min = t.alpha_min;
		e.alpha_max = t.alpha_max;
		e.levels = tex->GetMipmapLevels();
		e.lod = hash_lod;
		it = g_cache.emplace(key, e).first;
		g_s.decode_ms += Ms(t1);
	}
	else
		++g_s.own_cache_hits;
	Entry& e = it->second;
	e.used = frame;
	OwnView(TEX0, d, hash_lod, std::make_pair(e.alpha_min, e.alpha_max), v);
	v.id = &e;
	v.texture = e.tex;
	v.tex_mips = e.levels;
	++g_s.own;
	g_s.own_ms += Ms(t0);
	return true;
}

void pcsx2gs::tex::HandBackAfterOwn()
{
	++g_s.handbacks_after_own;
}

void pcsx2gs::tex::ReleaseDevice()
{
	if (!g_gs_device)
		return;
	for (auto& kv : g_cache)
		g_gs_device->Recycle(kv.second.tex);
	g_cache.clear();
	g_slots.clear();
}

std::string pcsx2gs::tex::Report()
{
	if (!g_mem)
		return {};
	const kamite::tex::Memory::Counts& m = g_mem->counts();
	const kamite::tex::Clut::Counts& c = g_clut.counts();
	const u32 fields = pcsx2gs::g_frame.load(std::memory_order_relaxed) - g_s.first_frame;
	std::string out;
	char line[1024];
	std::snprintf(line, sizeof(line),
		"own textures (swap step 1, mode %d): synced %llu; uploads %llu (%llu bytes; %llu whole blocks, %llu texels one at a time; "
		"not laid out here: %llu Z / odd 4-bit %llu / wider than the buffer %llu; moves %llu; loads %llu), transfer ends differ %llu; "
		"TEX0s %llu, CLUT loads %llu (not modelled %llu)\n",
		g_applied, static_cast<unsigned long long>(g_s.syncs), static_cast<unsigned long long>(m.writes), static_cast<unsigned long long>(m.bytes),
		static_cast<unsigned long long>(m.fast_blocks), static_cast<unsigned long long>(m.slow_texels),
		static_cast<unsigned long long>(m.unknown_writes - m.odd_t4), static_cast<unsigned long long>(m.odd_t4),
		static_cast<unsigned long long>(m.wide), static_cast<unsigned long long>(m.moves), static_cast<unsigned long long>(m.loads),
		static_cast<unsigned long long>(g_s.pos_differ), static_cast<unsigned long long>(c.tex0), static_cast<unsigned long long>(c.loads),
		static_cast<unsigned long long>(c.unknown_loads));
	out += line;
	std::snprintf(line, sizeof(line),
		"  own textures' CPU (GS thread): uploads %.1f ms (the GS's own writes of them %.1f ms), CLUT %.1f ms, the check %.1f ms over %u fields (%.3f / %.3f ms a field); "
		"whole transfers %llu (%llu bytes), the same bytes to the same place untouched since %llu (%llu bytes; telling took %.1f ms)\n",
		g_s.write_ms, g_s.gs_write_ms, g_s.clut_ms, g_s.check_ms, fields, fields ? g_s.write_ms / fields : 0.0, fields ? g_s.clut_ms / fields : 0.0,
		static_cast<unsigned long long>(g_s.whole), static_cast<unsigned long long>(g_s.whole_bytes), static_cast<unsigned long long>(g_s.resent),
		static_cast<unsigned long long>(g_s.resent_bytes), g_s.resent_ms);
	out += line;
	if (g_s.lookups)
	{
		std::snprintf(line, sizeof(line),
			"  own textures' check: lookups %llu (no source %llu, from a target %llu, not ours %llu; region from the GS cache's heuristics %llu, "
			"TEX0 differs %llu; a target overlaps: ours declines where the GS used memory %llu, the GS used a target ours would not decline %llu); names same %llu / differ %llu (kept names same %llu / stale %llu); palettes differ %llu (CLUT buffers %llu); GS memory differs %llu; sizes differ %llu; "
			"texels compared %llu (names) / differ %llu; alpha ranges differ %llu; pack replacements %llu; source views same %llu / differ %llu\n",
			static_cast<unsigned long long>(g_s.lookups), static_cast<unsigned long long>(g_s.no_source),
			static_cast<unsigned long long>(g_s.from_target), static_cast<unsigned long long>(g_s.unsupported),
			static_cast<unsigned long long>(g_s.region_heuristic), static_cast<unsigned long long>(g_s.tex0_differ),
			static_cast<unsigned long long>(g_s.target_overlap_memory), static_cast<unsigned long long>(g_s.target_overlap_missed),
			static_cast<unsigned long long>(g_s.names_same), static_cast<unsigned long long>(g_s.names_differ),
			static_cast<unsigned long long>(g_s.reuse_same), static_cast<unsigned long long>(g_s.reuse_differ),
			static_cast<unsigned long long>(g_s.palettes_differ), static_cast<unsigned long long>(g_s.clut_buffers_differ),
			static_cast<unsigned long long>(g_s.blocks_differ), static_cast<unsigned long long>(g_s.sizes_differ),
			static_cast<unsigned long long>(g_s.texels_compared), static_cast<unsigned long long>(g_s.texels_differ),
			static_cast<unsigned long long>(g_s.alpha_differ), static_cast<unsigned long long>(g_s.replaced),
			static_cast<unsigned long long>(g_s.views_same), static_cast<unsigned long long>(g_s.views_differ));
		out += line;
	}
	u64 declined_any = 0;
	for (u64 n : g_s.declined)
		declined_any += n;
	if (g_s.own || declined_any)
	{
		std::snprintf(line, sizeof(line),
			"  own textures, live: served %llu (names reused %llu / hashed %llu; cache hits %llu, textures made %llu (%.1f MB), aged out %llu, "
			"held %zu); hand-backs after one %llu; CPU %.1f ms (decoding and uploading %.1f ms); to the GS cache:",
			static_cast<unsigned long long>(g_s.own), static_cast<unsigned long long>(g_s.own_reused),
			static_cast<unsigned long long>(g_s.own_new_names), static_cast<unsigned long long>(g_s.own_cache_hits),
			static_cast<unsigned long long>(g_s.own_created), static_cast<double>(g_s.own_bytes) / 1048576.0,
			static_cast<unsigned long long>(g_s.own_aged), g_cache.size(), static_cast<unsigned long long>(g_s.handbacks_after_own), g_s.own_ms,
			g_s.decode_ms);
		out += line;
		for (int i = 0; i < D_COUNT; ++i)
		{
			std::snprintf(line, sizeof(line), "%s %s %llu", i ? "," : "", kDeclineNames[i], static_cast<unsigned long long>(g_s.declined[i]));
			out += line;
		}
		out += "\n";
	}
	for (const std::string& n : g_s.notes)
		out += "    " + n + "\n";
	return out;
}
