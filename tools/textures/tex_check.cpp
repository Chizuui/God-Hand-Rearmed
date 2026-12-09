// Offline check of the port's own GS memory, palette, pack names and decode (src/kamite/render/textures, swap-plan.md step
// 1) against PCSX2's: random uploads in every format, CLUT loads and textures, the same inputs to both, byte for byte.
//
// Build (cloud, after ghr-sandbox/gsplay/gs_setup.sh built /tmp/gsb; R = the repository; C = /tmp/gsb/CMakeFiles/pcsx2gs.dir/compat):
//   g++ -std=gnu++20 -O2 -msse4.1 -w -D_M_X86=1 -DPCSX2GS_LIBRARY -DENABLE_VULKAN -DX11_API -DCPUINFO_SUPPORTED_PLATFORM=1 \
//     -I$R/src -I$R/thirdparty/pcsx2 -I$R/thirdparty/pcsx2/pcsx2 -I$R/thirdparty/pcsx2-gs/compat \
//     -I$R/thirdparty/pcsx2/3rdparty/{fmt,imgui,fast_float,vulkan,cpuinfo}/include -I$R/thirdparty/pcsx2/3rdparty/xbyak \
//     -I$R/thirdparty/pcsx2/3rdparty/include $R/tools/textures/tex_check.cpp $R/src/kamite/render/textures/{gs_memory,gs_clut,texture}.cpp \
//     $C/{Bridge,NativeRender,NativeRenderVK,NativeScreen,NativeTextures}.cpp.o /tmp/gsb/libpcsx2_{gs,gs_host,common,fmt,imgui}.a \
//     /tmp/gsb/cpuinfo/libcpuinfo.a -lpthread -ldl -o /tmp/tex_check
//   /tmp/tex_check [iterations] [seed]
// Prints one line per area (uploads, CLUT loads / reads, names, texels) with its count and mismatches, and the first
// mismatches in full.
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "GS/GSLocalMemory.h"
#include "GS/GSClut.h"

#include "kamite/render/textures/gs_clut.h"
#include "kamite/render/textures/gs_memory.h"
#include "kamite/render/textures/texture.h"

#define XXH_STATIC_LINKING_ONLY 1
#define XXH_INLINE_ALL 1
#include <xxhash.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
	using kamite::tex::u32;
	using kamite::tex::u64;
	using kamite::tex::u8;

	u64 g_rng = 0x9E3779B97F4A7C15ull;
	u64 Next()
	{
		g_rng ^= g_rng << 13;
		g_rng ^= g_rng >> 7;
		g_rng ^= g_rng << 17;
		return g_rng;
	}
	u32 Rand(u32 n) { return n ? static_cast<u32>(Next() % n) : 0; }

	struct Tally
	{
		const char* name;
		u64 n = 0, bad = 0, printed = 0;
		void Fail(const char* fmt, ...) __attribute__((format(printf, 2, 3)))
		{
			++bad;
			if (printed++ < 8)
			{
				std::va_list ap;
				va_start(ap, fmt);
				std::printf("  %s: ", name);
				std::vprintf(fmt, ap);
				std::printf("\n");
				va_end(ap);
			}
		}
	};

	// GSClut's 512 halves: its 32-bit palette (m_buff32) sits 2 KB after them (GSClut's constructor)
	const kamite::tex::u16* Halves(const GSClut& c)
	{
		return reinterpret_cast<const kamite::tex::u16*>(reinterpret_cast<const u8*>(static_cast<const u32*>(c)) - 2048);
	}

	constexpr u32 kFormats[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH};

	// PCSX2's HashTextureLevel (GSTextureCache.cpp), on a given memory: the name PCSX2 gives a texture.
	u64 Pcsx2Hash(GSLocalMemory& mem, const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const kamite::tex::Region& region, std::vector<u8>& temp)
	{
		const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
		const GSVector2i& bs = psm.bs;
		const int tw = region.HasX() ? region.Width() : (1 << TEX0.TW);
		const int th = region.HasY() ? region.Height() : (1 << TEX0.TH);
		const GSVector4i rect(region.HasX() ? region.MinX() : 0, region.HasY() ? region.MinY() : 0, region.HasX() ? region.MaxX() : tw,
			region.HasY() ? region.MaxY() : th);
		const GSVector4i block_rect(rect.ralign<Align_Outside>(bs));
		const GSOffset off = mem.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM);
		XXH3_state_t st;
		XXH3_64bits_reset(&st);
		if (tw < bs.x || th < bs.y || psm.fmsk != 0xFFFFFFFFu || region.MaxX() > 0 || region.MinY() > 0)
		{
			const bool palette = (psm.pal > 0);
			const u32 pitch = ((static_cast<u32>(block_rect.z) << (palette ? 0 : 2)) + 31) & ~31u;
			const u32 row_size = static_cast<u32>(tw) << (palette ? 0 : 2);
			const GSLocalMemory::readTexture rtx = palette ? psm.rtxP : psm.rtx;
			temp.assign(static_cast<size_t>(pitch) * (block_rect.height() + 2) + 64, 0);
			rtx(mem, off, block_rect, temp.data(), pitch, TEXA);
			u8* ptr = temp.data() + (pitch * static_cast<u32>(rect.top - block_rect.top)) + static_cast<u32>(rect.left - block_rect.left);
			for (int y = 0; y < th; y++, ptr += pitch)
				XXH3_64bits_update(&st, ptr, row_size);
		}
		else
		{
			GSOffset::BNHelper bn = off.bnMulti(block_rect.left, block_rect.top);
			const int right = block_rect.right >> off.blockShiftX();
			const int bottom = block_rect.bottom >> off.blockShiftY();
			for (; bn.blkY() < bottom; bn.nextBlockY())
				for (; bn.blkX() < right; bn.nextBlockX())
					XXH3_64bits_update(&st, mem.BlockPtr(bn.value()), 256);
		}
		return XXH3_64bits_digest(&st);
	}

	// PCSX2's PreloadTexture, to a buffer: the texture's texels as its hash cache uploads them.
	void Pcsx2Texels(GSLocalMemory& mem, const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const kamite::tex::Region& region,
		std::vector<u32>& out, int& w, int& h)
	{
		const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
		const int tw = region.HasX() ? region.Width() : (1 << TEX0.TW);
		const int th = region.HasY() ? region.Height() : (1 << TEX0.TH);
		const GSVector4i rect(region.HasX() ? region.MinX() : 0, region.HasY() ? region.MinY() : 0, region.HasX() ? region.MaxX() : tw,
			region.HasY() ? region.MaxY() : th);
		const GSVector4i block_rect(rect.ralign<Align_Outside>(psm.bs));
		const GSOffset off(mem.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM));
		const u32 pitch = (static_cast<u32>(block_rect.width()) * 4 + 31) & ~31u;
		std::vector<u8> buff(static_cast<size_t>(pitch) * (block_rect.height() + 2) + 64);
		psm.rtx(mem, off, block_rect, buff.data(), pitch, TEXA);
		const u8* ptr = buff.data() + (pitch * static_cast<u32>(rect.top - block_rect.top)) + (static_cast<u32>(rect.left - block_rect.left) << 2);
		w = tw;
		h = th;
		out.resize(static_cast<size_t>(tw) * th);
		for (int y = 0; y < th; y++)
			std::memcpy(&out[static_cast<size_t>(y) * tw], ptr + static_cast<size_t>(y) * pitch, static_cast<size_t>(tw) * 4);
	}
} // namespace

int main(int argc, char** argv)
{
	const int iterations = argc > 1 ? std::atoi(argv[1]) : 2000;
	if (argc > 2)
		g_rng = std::strtoull(argv[2], nullptr, 0) | 1;

	auto pm = std::make_unique<GSLocalMemory>();
	pm->m_clut.Reset(); // as the GS's reset at open (the buffer is not cleared before)
	auto om = std::make_unique<kamite::tex::Memory>();
	kamite::tex::Clut oc;
	Tally up{"uploads"}, cl{"CLUT loads"}, cr{"CLUT reads"}, nm{"names"}, tx{"texels"}, al{"alpha range"}, bk{"SIMD blocks"},
		st{"stamps"}, rs{"re-sends"};
	std::vector<u8> before(kamite::tex::kBytes);
	std::vector<u32> stamps_before(kamite::tex::kBlocks);
	auto snapshot = [&] {
		std::memcpy(before.data(), om->Data(), kamite::tex::kBytes);
		for (u32 b = 0; b < kamite::tex::kBlocks; ++b)
			stamps_before[b] = om->Stamp(b);
	};
	{
		// the SIMD block writers against the plain table walk (the one platforms without SSE2 run): random rows and strides
		std::vector<u8> rows(4096);
		u8 a[256], b[256];
		for (int i = 0; i < iterations * 8; ++i)
		{
			for (auto& v : rows)
				v = static_cast<u8>(Next());
			const u32 psm = std::array<u32, 3>{kamite::tex::PSM_CT32, kamite::tex::PSM_T8, kamite::tex::PSM_T4}[Rand(3)];
			const std::size_t stride = (psm == kamite::tex::PSM_CT32 ? 32 : 16) + Rand(8) * 16 + Rand(2) * 4; // row bytes and more
			const u8* src = rows.data() + Rand(16);
			kamite::tex::WriteBlock(psm, a, src, stride, true);
			kamite::tex::WriteBlock(psm, b, src, stride, false);
			++bk.n;
			if (std::memcmp(a, b, 256) != 0)
			{
				int at = 0;
				while (a[at] == b[at])
					++at;
				bk.Fail("psm %02x stride %zu: byte %d %02x vs plain %02x", psm, stride, at, a[at], b[at]);
			}
		}
	}
	std::vector<u8> data, temp;
	std::vector<u32> palette_cbps;
	u32 pal_ours[256], pal_count = 0;

	for (int it = 0; it < iterations; ++it)
	{
		// ---- an upload ----
		{
			const u32 psm = (Rand(4) == 0) ? kFormats[Rand(9)] : (Rand(3) == 0 ? PSMCT32 : (Rand(2) ? PSMT8 : PSMT4));
			GIFRegBITBLTBUF blit = {};
			GIFRegTRXPOS pos = {};
			GIFRegTRXREG reg = {};
			blit.DBP = Rand(16384);
			blit.DBW = 1 + Rand(16);
			if ((psm == PSMT8 || psm == PSMT4) && Rand(8))
				blit.DBW = (blit.DBW + 1) & ~1u;
			blit.DPSM = psm;
			const bool aligned = Rand(2) == 0;
			const kamite::tex::Psm& p = kamite::tex::PsmOf(psm);
			pos.DSAX = aligned ? p.bsx * Rand(8) : Rand(600);
			pos.DSAY = aligned ? p.bsy * Rand(8) : Rand(600);
			reg.RRW = aligned ? p.bsx * (1 + Rand(8)) : 1 + Rand(200);
			reg.RRH = aligned ? p.bsy * (1 + Rand(6)) : 1 + Rand(120);
			if (p.trbpp == 4 && Rand(8))
				pos.DSAX &= ~1u; // mostly from an even x (from an odd one ours marks it unknown, as for an odd width below)
			if (p.trbpp == 4)
				reg.RRW = (reg.RRW + 1) & ~1u; // odd-width 4-bit transfers: PCSX2's own path scatters them (ours marks them unknown)
			const u32 page_w = (p.bpp == 8 || p.bpp == 4) ? 128 : 64;
			if (Rand(6) == 0 && pos.DSAX + reg.RRW <= page_w)
				blit.DBW = Rand(2); // "wide": DBW 0 (or 1 for 8 / 4-bit) inside the first page column, as the game's palettes
			else if (Rand(5)) // mostly inside the buffer's width (wider ones are marked unknown by ours: PCSX2's two paths differ)
			{
				const u32 need = (pos.DSAX + reg.RRW + 63) / 64;
				blit.DBW = std::max<u32>(blit.DBW, need);
				if (p.bpp == 8 || p.bpp == 4)
					blit.DBW = (blit.DBW + 1) & ~1u;
				if (blit.DBW > 63)
					continue;
			}
			if (psm == PSMCT32 && Rand(3) == 0) // a palette: 16 x 16 or 8 x 2 at a block
			{
				pos.DSAX = pos.DSAY = 0;
				reg.RRW = Rand(2) ? 16 : 8;
				reg.RRH = reg.RRW == 16 ? 16 : 2;
				blit.DBW = 1;
				palette_cbps.push_back(blit.DBP);
			}
			const u32 total = (reg.RRW * reg.RRH * GSLocalMemory::m_psm[psm].trbpp + 7) >> 3;
			data.resize(total + 64);
			for (auto& b : data)
				b = static_cast<u8>(Next());
			int ptx = pos.DSAX, pty = pos.DSAY, otx = pos.DSAX, oty = pos.DSAY;
			u32 done = 0;
			const bool whole = Rand(2) == 0;
			const bool stamps = up.n < 3000; // every block's bytes and stamp before and after (4 MB a time: the first ones only)
			if (stamps)
				snapshot();
			while (done < total)
			{
				u32 len = whole ? total : std::min<u32>(total - done, 16u * (1 + Rand(64)));
				GSLocalMemory::m_psm[psm].wi(*pm, ptx, pty, data.data() + done, static_cast<int>(len), blit, pos, reg);
				om->WriteImage(psm, otx, oty, data.data() + done, static_cast<int>(len), blit.DBP, blit.DBW, static_cast<int>(pos.DSAX), static_cast<int>(pos.DSAY), static_cast<int>(reg.RRW), static_cast<int>(reg.RRH));
				done += len;
			}
			++up.n;
			if (stamps)
			{
				// a block whose bytes changed must have a new stamp (else a cached texture would not see it)
				++st.n;
				for (u32 b = 0; b < kamite::tex::kBlocks; ++b)
					if (std::memcmp(before.data() + b * 256, om->Block(b), 256) != 0 && om->Stamp(b) == stamps_before[b])
					{
						st.Fail("psm %02x %ux%u at %u,%u bp %x bw %u: block %x changed, its stamp did not", psm, reg.RRW, reg.RRH, pos.DSAX, pos.DSAY,
							blit.DBP, blit.DBW, b);
						break;
					}
				// the same transfer again, whole, after a whole one (24-bit parts drop bytes, so a re-send after parts is not the
				// same bytes): a plain one (no unknown marks) moves no stamp
				const bool small = p.bpp == 8 || p.bpp == 4;
				const u32 width = small ? (blit.DBW >> 1) * 128 : blit.DBW * 64;
				if (whole && p.known && !(p.trbpp == 4 && (pos.DSAX & 1)) && pos.DSAX + reg.RRW <= width && Rand(3) == 0)
				{
					snapshot();
					ptx = otx = pos.DSAX;
					pty = oty = pos.DSAY;
					GSLocalMemory::m_psm[psm].wi(*pm, ptx, pty, data.data(), static_cast<int>(total), blit, pos, reg);
					om->WriteImage(psm, otx, oty, data.data(), static_cast<int>(total), blit.DBP, blit.DBW, static_cast<int>(pos.DSAX),
						static_cast<int>(pos.DSAY), static_cast<int>(reg.RRW), static_cast<int>(reg.RRH));
					++rs.n;
					for (u32 b = 0; b < kamite::tex::kBlocks; ++b)
						if (om->Stamp(b) != stamps_before[b])
						{
							rs.Fail("psm %02x %ux%u at %u,%u bp %x bw %u: block %x's stamp moved, its bytes %s", psm, reg.RRW, reg.RRH, pos.DSAX,
								pos.DSAY, blit.DBP, blit.DBW, b, std::memcmp(before.data() + b * 256, om->Block(b), 256) ? "changed" : "did not");
							break;
						}
				}
			}
			if (ptx != otx || pty != oty)
				up.Fail("psm %02x %ux%u at %u,%u bp %x bw %u: position %d,%d vs ours %d,%d", psm, reg.RRW, reg.RRH, pos.DSAX, pos.DSAY, blit.DBP, blit.DBW, ptx, pty, otx, oty);
			size_t at = kamite::tex::kBytes;
			for (u32 b = 0; b < kamite::tex::kBlocks && at == kamite::tex::kBytes; ++b)
				if (!om->Unknown(b) && std::memcmp(pm->m_vm8 + b * 256, om->Block(b), 256) != 0)
					for (at = b * 256; pm->m_vm8[at] == om->Data()[at];)
						++at;
			if (at != kamite::tex::kBytes)
			{
				up.Fail("psm %02x %ux%u at %u,%u bp %x bw %u%s: first byte off at %zx (block %zx): %02x vs ours %02x", psm, reg.RRW, reg.RRH,
					pos.DSAX, pos.DSAY, blit.DBP, blit.DBW, whole ? "" : " (in parts)", at, at >> 8, pm->m_vm8[at], om->Data()[at]);
			}
			std::memcpy(const_cast<u8*>(om->Data()), pm->m_vm8, kamite::tex::kBytes); // go on from the same memory (unknown blocks too)
		}

		// ---- a TEX0 with a CLUT load, then its palette ----
		GIFRegTEX0 TEX0 = {};
		TEX0.PSM = (Rand(3) == 0) ? kFormats[Rand(9)] : (Rand(2) ? PSMT8 : PSMT4);
		TEX0.CPSM = Rand(6) == 0 ? PSMCT24 : PSMCT32;
		TEX0.CSM = 0;
		TEX0.CSA = Rand(32);
		TEX0.CLD = Rand(8);
		TEX0.CBP = (!palette_cbps.empty() && Rand(4)) ? palette_cbps[Rand(static_cast<u32>(palette_cbps.size()))] : Rand(16384);
		GIFRegTEXCLUT TEXCLUT = {};
		GIFRegTEXA TEXA = {};
		TEXA.TA0 = Rand(256);
		TEXA.TA1 = Rand(256);
		TEXA.AEM = Rand(2);
		{
			bool p_load = false;
			if ((TEX0.PSM & 7) >= 3 && pm->m_clut.CanLoadCLUT(TEX0, true))
			{
				pm->m_clut.Write(TEX0, TEXCLUT);
				p_load = true;
			}
			const bool o_load = oc.Apply(TEX0.U64, TEXCLUT.U64, *om);
			++cl.n;
			if (p_load != o_load)
				cl.Fail("TEX0 %016llx: PCSX2 %s, ours %s", static_cast<unsigned long long>(TEX0.U64), p_load ? "loads" : "no load", o_load ? "loads" : "no load");
			else if (std::memcmp(Halves(pm->m_clut), oc.Buffer(), 1024) != 0 && oc.counts().unknown_loads == 0)
			{
				int at = 0;
				while (Halves(pm->m_clut)[at] == oc.Buffer()[at])
					++at;
				cl.Fail("TEX0 %016llx: half %d %04x vs ours %04x", static_cast<unsigned long long>(TEX0.U64), at, Halves(pm->m_clut)[at], oc.Buffer()[at]);
			}
		}
		TEX0.TBP0 = Rand(16384);
		TEX0.TBW = 1 + Rand(12);
		if (Rand(4))
			TEX0.TBW = (TEX0.TBW + 1) & ~1u;
		TEX0.TW = Rand(9);
		TEX0.TH = Rand(9);
		const kamite::tex::Psm& tp = kamite::tex::PsmOf(TEX0.PSM);
		bool have_pal = false;
		if (tp.pal)
		{
			pm->m_clut.Read32(TEX0, TEXA);
			have_pal = oc.Read32(TEX0.U64, pal_ours, pal_count);
			if (have_pal)
			{
				++cr.n;
				if (std::memcmp(static_cast<const u32*>(pm->m_clut), pal_ours, pal_count * 4) != 0)
					cr.Fail("TEX0 %016llx (CSA %u, %u entries) differs", static_cast<unsigned long long>(TEX0.U64), static_cast<u32>(TEX0.CSA), pal_count);
			}
		}

		// ---- the texture's name and texels ----
		GIFRegCLAMP CLAMP = {};
		if (Rand(4) == 0)
		{
			CLAMP.WMS = 2 + Rand(2);
			CLAMP.WMT = 2 + Rand(2);
			CLAMP.MINU = Rand(1u << TEX0.TW);
			CLAMP.MAXU = CLAMP.MINU + Rand(64);
			CLAMP.MINV = Rand(1u << TEX0.TH);
			CLAMP.MAXV = CLAMP.MINV + Rand(64);
		}
		kamite::tex::Desc d;
		d.tex0 = TEX0.U64;
		d.texa = TEXA.U64;
		d.region = kamite::tex::Region::FromClamp(TEX0.U64, CLAMP.U64);
		if (d.Width() <= 0 || d.Height() <= 0 || d.Width() > 1024 || d.Height() > 1024)
			continue;
		if (!kamite::tex::Supported(*om, d, have_pal))
			continue;
		const u32* pal = tp.pal ? pal_ours : nullptr;
		const kamite::tex::Key k = kamite::tex::MakeKey(*om, d, pal, pal_count);
		const u64 ph = Pcsx2Hash(*pm, TEX0, TEXA, d.region, temp);
		const u64 pclut = tp.pal ? XXH3_64bits(static_cast<const u32*>(pm->m_clut), sizeof(u32) * tp.pal) : 0;
		++nm.n;
		if (k.tex0_hash != ph || k.clut_hash != pclut)
			nm.Fail("TEX0 %016llx region %016llx (%dx%d): %016llx/%016llx vs ours %016llx/%016llx", static_cast<unsigned long long>(TEX0.U64),
				static_cast<unsigned long long>(d.region.bits), d.Width(), d.Height(), static_cast<unsigned long long>(ph),
				static_cast<unsigned long long>(pclut), static_cast<unsigned long long>(k.tex0_hash), static_cast<unsigned long long>(k.clut_hash));
		kamite::tex::Texels t;
		kamite::tex::Decode(*om, d, pal, t);
		std::vector<u32> ptex;
		int pw = 0, ph2 = 0;
		Pcsx2Texels(*pm, TEX0, TEXA, d.region, ptex, pw, ph2);
		++tx.n;
		if (pw != t.w || ph2 != t.h || std::memcmp(ptex.data(), t.rgba.data(), ptex.size() * 4) != 0)
		{
			size_t at = 0;
			while (at < ptex.size() && ptex[at] == t.rgba[at])
				++at;
			tx.Fail("TEX0 %016llx region %016llx (%dx%d): texel %zu %08x vs ours %08x", static_cast<unsigned long long>(TEX0.U64),
				static_cast<unsigned long long>(d.region.bits), pw, ph2, at, at < ptex.size() ? ptex[at] : 0, at < t.rgba.size() ? t.rgba[at] : 0);
		}
		u32 amin = 255, amax = 0;
		for (u32 c : ptex)
		{
			amin = std::min(amin, c >> 24);
			amax = std::max(amax, c >> 24);
		}
		++al.n;
		if (amin != t.alpha_min || amax != t.alpha_max)
			al.Fail("%u..%u vs ours %u..%u", amin, amax, t.alpha_min, t.alpha_max);
	}
	for (const Tally* t : {&bk, &up, &st, &rs, &cl, &cr, &nm, &tx, &al})
		std::printf("%-12s %8llu checked, %llu differ\n", t->name, static_cast<unsigned long long>(t->n), static_cast<unsigned long long>(t->bad));
	const auto& c = om->counts();
	std::printf("ours: %llu fast blocks, %llu texels one at a time, %llu odd 4-bit / %llu wider than their buffer (unknown)\n",
		static_cast<unsigned long long>(c.fast_blocks), static_cast<unsigned long long>(c.slow_texels), static_cast<unsigned long long>(c.odd_t4),
		static_cast<unsigned long long>(c.wide));
	return (bk.bad | up.bad | st.bad | rs.bad | cl.bad | cr.bad | nm.bad | tx.bad | al.bad) ? 1 : 0;
}
