// The port's own GS memory: see gs_memory.h.
#include "kamite/render/textures/gs_memory.h"

#include <algorithm>
#include <cstring>

namespace kamite::tex
{
	namespace
	{
		// Blocks in a page (GS User's Manual; PCSX2's GSTables.cpp has the same). T8 pages use the 32-bit arrangement,
		// T4 pages the 16-bit one.
		constexpr u8 kBlock32[4][8] = {
			{0, 1, 4, 5, 16, 17, 20, 21},
			{2, 3, 6, 7, 18, 19, 22, 23},
			{8, 9, 12, 13, 24, 25, 28, 29},
			{10, 11, 14, 15, 26, 27, 30, 31},
		};
		constexpr u8 kBlock16[8][4] = {
			{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15},
			{16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31},
		};
		constexpr u8 kBlock16S[8][4] = {
			{0, 2, 16, 18}, {1, 3, 17, 19}, {8, 10, 24, 26}, {9, 11, 25, 27},
			{4, 6, 20, 22}, {5, 7, 21, 23}, {12, 14, 28, 30}, {13, 15, 29, 31},
		};

		// Texels in a block (GT3 Revisited's tables, MIT): a block is 4 columns of 16 words; the 8 / 4-bit formats
		// interleave rows inside each column and swap the two 4-word halves on alternating row pairs.
		constexpr u8 kColumnWords[2][8] = {
			{0, 1, 4, 5, 8, 9, 12, 13},
			{2, 3, 6, 7, 10, 11, 14, 15},
		};
		struct Tables
		{
			u16 col32[8][8] = {};  // word in the block
			u16 col16[8][16] = {}; // halfword in the block
			u16 col8[16][16] = {}; // byte in the block
			u16 col4[16][32] = {}; // nibble in the block
			constexpr Tables()
			{
				for (u32 y = 0; y < 8; ++y)
					for (u32 x = 0; x < 8; ++x)
						col32[y][x] = static_cast<u16>((y >> 1) * 16 + kColumnWords[y & 1][x]);
				for (u32 y = 0; y < 8; ++y)
					for (u32 x = 0; x < 16; ++x)
						col16[y][x] = static_cast<u16>(((y >> 1) * 16 + kColumnWords[y & 1][x & 7]) * 2 + ((x >> 3) & 1));
				for (u32 y = 0; y < 16; ++y)
				{
					const u32 col = y >> 2, r = y & 3;
					const u32 swap = ((r >> 1) ^ (col & 1)) ? 4 : 0;
					for (u32 x = 0; x < 16; ++x)
					{
						const u32 word = col * 16 + kColumnWords[r & 1][(x & 7) ^ swap];
						col8[y][x] = static_cast<u16>(word * 4 + ((x >> 3) & 1) * 2 + (r >> 1));
					}
					for (u32 x = 0; x < 32; ++x)
					{
						const u32 word = col * 16 + kColumnWords[r & 1][(x & 7) ^ swap];
						col4[y][x] = static_cast<u16>(word * 8 + ((x >> 3) & 3) * 2 + (r >> 1));
					}
				}
			}
		};
		constexpr Tables kTables{};

		constexpr u32 kBlockMask = kBlocks - 1;

		// Block numbers as PCSX2's GSOffset::BNHelper computes them: the page row times the buffer's width in pages
		// (bw >> 1 for the 128-texel-wide T8 / T4 pages), the page column, the block in the page, modulo the memory.
		inline u32 Block32(u32 bp, u32 bw, u32 x, u32 y)
		{
			return (bp + (y >> 5) * 32 * bw + (x >> 6) * 32 + kBlock32[(y >> 3) & 3][(x >> 3) & 7]) & kBlockMask;
		}
		inline u32 Block16(u32 bp, u32 bw, u32 x, u32 y)
		{
			return (bp + (y >> 6) * 32 * bw + (x >> 6) * 32 + kBlock16[(y >> 3) & 7][(x >> 4) & 3]) & kBlockMask;
		}
		inline u32 Block16S(u32 bp, u32 bw, u32 x, u32 y)
		{
			return (bp + (y >> 6) * 32 * bw + (x >> 6) * 32 + kBlock16S[(y >> 3) & 7][(x >> 4) & 3]) & kBlockMask;
		}
		inline u32 Block8(u32 bp, u32 bw, u32 x, u32 y)
		{
			return (bp + (y >> 6) * 32 * (bw >> 1) + (x >> 7) * 32 + kBlock32[(y >> 4) & 3][(x >> 4) & 7]) & kBlockMask;
		}
		inline u32 Block4(u32 bp, u32 bw, u32 x, u32 y)
		{
			return (bp + (y >> 7) * 32 * (bw >> 1) + (x >> 7) * 32 + kBlock16[(y >> 4) & 7][(x >> 5) & 3]) & kBlockMask;
		}

		constexpr Psm MakePsm(u8 bpp, u8 trbpp, u8 bsx, u8 bsy, u16 pal, u32 fmsk)
		{
			Psm p;
			p.known = true;
			p.bpp = bpp;
			p.trbpp = trbpp;
			p.bsx = bsx;
			p.bsy = bsy;
			p.pal = pal;
			p.fmsk = fmsk;
			return p;
		}
		struct PsmTable
		{
			Psm t[64] = {};
			constexpr PsmTable()
			{
				t[PSM_CT32] = MakePsm(32, 32, 8, 8, 0, 0xFFFFFFFFu);
				t[PSM_CT24] = MakePsm(32, 24, 8, 8, 0, 0x00FFFFFFu);
				t[PSM_CT16] = MakePsm(16, 16, 16, 8, 0, 0x80F8F8F8u);
				t[PSM_CT16S] = MakePsm(16, 16, 16, 8, 0, 0x80F8F8F8u);
				t[PSM_T8] = MakePsm(8, 8, 16, 16, 256, 0xFFFFFFFFu);
				t[PSM_T4] = MakePsm(4, 4, 32, 16, 16, 0xFFFFFFFFu);
				t[PSM_T8H] = MakePsm(32, 8, 8, 8, 256, 0xFF000000u);
				t[PSM_T4HL] = MakePsm(32, 4, 8, 8, 16, 0x0F000000u);
				t[PSM_T4HH] = MakePsm(32, 4, 8, 8, 16, 0xF0000000u);
			}
		};
		constexpr PsmTable kPsm{};

		inline u32 Load32(const u8* p)
		{
			u32 v;
			std::memcpy(&v, p, 4);
			return v;
		}
		inline void Store32(u8* p, u32 v) { std::memcpy(p, &v, 4); }
		inline u16 Load16(const u8* p)
		{
			u16 v;
			std::memcpy(&v, p, 2);
			return v;
		}
		inline void Store16(u8* p, u16 v) { std::memcpy(p, &v, 2); }
	} // namespace

	const Psm& PsmOf(u32 psm) { return kPsm.t[psm & 63]; }

	u32 Addr32(u32 bp, u32 bw, u32 x, u32 y) { return (Block32(bp, bw, x, y) << 6) + kTables.col32[y & 7][x & 7]; }
	u32 Addr16(u32 bp, u32 bw, u32 x, u32 y) { return (Block16(bp, bw, x, y) << 7) + kTables.col16[y & 7][x & 15]; }
	u32 Addr16S(u32 bp, u32 bw, u32 x, u32 y) { return (Block16S(bp, bw, x, y) << 7) + kTables.col16[y & 7][x & 15]; }
	u32 Addr8(u32 bp, u32 bw, u32 x, u32 y) { return (Block8(bp, bw, x, y) << 8) + kTables.col8[y & 15][x & 15]; }
	u32 Addr4(u32 bp, u32 bw, u32 x, u32 y) { return (Block4(bp, bw, x, y) << 9) + kTables.col4[y & 15][x & 31]; }

	u32 BlockOf(u32 bp, u32 bw, u32 psm, u32 x, u32 y)
	{
		switch (psm)
		{
			case PSM_CT32:
			case PSM_CT24:
			case PSM_T8H:
			case PSM_T4HL:
			case PSM_T4HH:
				return Block32(bp, bw, x, y);
			case PSM_CT16:
				return Block16(bp, bw, x, y);
			case PSM_CT16S:
				return Block16S(bp, bw, x, y);
			case PSM_T8:
				return Block8(bp, bw, x, y);
			case PSM_T4:
				return Block4(bp, bw, x, y);
			default:
				return kBlocks;
		}
	}

	Memory::Memory()
		: m_vm(new u8[kBytes]())
		, m_stamp(new u32[kBlocks]())
		, m_unknown(new u8[kBlocks]())
	{
	}

	void Memory::WriteTexel(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 v)
	{
		u8* vm = m_vm.get();
		switch (psm)
		{
			case PSM_CT32:
				Store32(vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2), v);
				break;
			case PSM_CT24:
			{
				u8* p = vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2);
				Store32(p, (Load32(p) & 0xFF000000u) | (v & 0x00FFFFFFu));
				break;
			}
			case PSM_CT16:
				Store16(vm + (static_cast<std::size_t>(Addr16(bp, bw, x, y)) << 1), static_cast<u16>(v));
				break;
			case PSM_CT16S:
				Store16(vm + (static_cast<std::size_t>(Addr16S(bp, bw, x, y)) << 1), static_cast<u16>(v));
				break;
			case PSM_T8:
				vm[Addr8(bp, bw, x, y)] = static_cast<u8>(v);
				break;
			case PSM_T4:
			{
				const u32 a = Addr4(bp, bw, x, y);
				const u32 shift = (a & 1) << 2;
				u8& b = vm[a >> 1];
				b = static_cast<u8>((b & (0xF0u >> shift)) | ((v & 0x0Fu) << shift));
				break;
			}
			case PSM_T8H:
			{
				u8* p = vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2);
				Store32(p, (Load32(p) & 0x00FFFFFFu) | (v << 24));
				break;
			}
			case PSM_T4HL:
			{
				u8* p = vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2);
				Store32(p, (Load32(p) & 0xF0FFFFFFu) | ((v & 0x0Fu) << 24));
				break;
			}
			case PSM_T4HH:
			{
				u8* p = vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2);
				Store32(p, (Load32(p) & 0x0FFFFFFFu) | ((v & 0x0Fu) << 28));
				break;
			}
			default:
				break;
		}
	}

	u32 Memory::Texel(u32 psm, u32 bp, u32 bw, u32 x, u32 y) const
	{
		const u8* vm = m_vm.get();
		switch (psm)
		{
			case PSM_CT32:
				return Load32(vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2));
			case PSM_CT24:
				return Load32(vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2)) & 0x00FFFFFFu;
			case PSM_CT16:
				return Load16(vm + (static_cast<std::size_t>(Addr16(bp, bw, x, y)) << 1));
			case PSM_CT16S:
				return Load16(vm + (static_cast<std::size_t>(Addr16S(bp, bw, x, y)) << 1));
			case PSM_T8:
				return vm[Addr8(bp, bw, x, y)];
			case PSM_T4:
			{
				const u32 a = Addr4(bp, bw, x, y);
				return (vm[a >> 1] >> ((a & 1) << 2)) & 0x0Fu;
			}
			case PSM_T8H:
				return Load32(vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2)) >> 24;
			case PSM_T4HL:
				return (Load32(vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2)) >> 24) & 0x0Fu;
			case PSM_T4HH:
				return Load32(vm + (static_cast<std::size_t>(Addr32(bp, bw, x, y)) << 2)) >> 28;
			default:
				return 0;
		}
	}

	void Memory::Touch(u32 psm, u32 bp, u32 bw, int x0, int y0, int x1, int y1, bool unknown)
	{
		// Every block of [x0, x1] x [y0, y1] (inclusive). A format not laid out here (Z) marks every block of the pages
		// the rectangle reaches unknown (32 blocks from each page's start, offset as bp is).
		const Psm& p = PsmOf(psm);
		++m_clock;
		if (!p.known)
		{
			const u32 ph = (psm == 0x32 || psm == 0x3A) ? 6 : 5; // 16-bit pages are 64 x 64, the others 64 x 32
			const u32 pages_x = (static_cast<u32>(x1) >> 6) - (static_cast<u32>(x0) >> 6) + 1;
			const u32 pages_y = (static_cast<u32>(y1) >> ph) - (static_cast<u32>(y0) >> ph) + 1;
			for (u32 py = 0; py < pages_y; ++py)
				for (u32 px = 0; px < pages_x; ++px)
				{
					const u32 page = bp / 32 + ((static_cast<u32>(y0) >> ph) + py) * bw + (static_cast<u32>(x0) >> 6) + px;
					for (u32 b = 0; b < 32; ++b)
					{
						const u32 blk = (page * 32 + (bp & 31) + b) & kBlockMask;
						m_stamp[blk] = m_clock;
						m_unknown[blk] = 1;
					}
				}
			return;
		}
		const int bx0 = x0 & ~(p.bsx - 1), by0 = y0 & ~(p.bsy - 1);
		for (int y = by0; y <= y1; y += p.bsy)
			for (int x = bx0; x <= x1; x += p.bsx)
			{
				const u32 blk = BlockOf(bp, bw, psm, static_cast<u32>(x), static_cast<u32>(y));
				m_stamp[blk] = m_clock;
				m_unknown[blk] = unknown ? 1 : 0;
			}
	}

	void Memory::WriteImage(u32 psm, int& tx, int& ty, const u8* src, int len, u32 dbp, u32 dbw, int dsax, int dsay, int rrw, int rrh)
	{
		if (len <= 0 || rrw <= 0)
			return;
		const Psm& p = PsmOf(psm);
		++m_counts.writes;
		m_counts.bytes += static_cast<u64>(len);
		if (psm == PSM_T4 && (rrw & 1))
		{
			// PCSX2's odd-width T4 path (GSLocalMemoryFunctions::WriteImage): rows from DSAY + ty, and its stop point
			++m_counts.odd_t4;
			const int t = dsay + ty;
			Touch(PSM_T4, dbp, dbw, dsax, std::min(ty, t), dsax + rrw, std::max(ty, t) + rrh + 1, true);
			const long long n = static_cast<long long>(len) * 2 - 1;
			if (n < static_cast<long long>(rrw) * rrh)
			{
				tx = dsax + static_cast<int>(n % rrw) - dsax;
				ty = t + static_cast<int>(n / rrw) - dsay;
			}
			return;
		}
		const int y_first = ty;
		// A 4-bit transfer from an odd x: PCSX2's block path starts its rows half a byte off (its texel path does not), so
		// what it writes is not the texels; walked as the GS would, nothing written, its blocks marked unknown.
		const bool odd4 = p.known && p.trbpp == 4 && (dsax & 1) != 0;
		if (!p.known || odd4)
			++m_counts.unknown_writes; // walked as the GS would (tx / ty), nothing written: its blocks are marked unknown
		const bool write = p.known && !odd4;

		// pixels this call carries, as PCSX2's readWriteHelper counts them (T4 and its high-bit kin: two a byte)
		int pixels;
		int xinc = 1;
		switch (p.trbpp)
		{
			case 32: pixels = len / 4; break;
			case 24: pixels = len / 3; break;
			case 16: pixels = len / 2; break;
			case 8: pixels = len; break;
			case 4:
				pixels = len * 2;
				xinc = 2;
				break;
			default: // a Z format (or an invalid value), walked as PCSX2's WriteImageX walks it
				pixels = (psm == 0x31) ? len / 3 : (psm == 0x32 || psm == 0x3A) ? len / 2 : len / 4;
				break;
		}

		const int ex = dsax + rrw;
		int y = ty;
		int rem_x = ex - tx;
		int x0 = tx;
		const u8* s = src;
		// The source's position for a texel of a whole band (the fast path): texel i of the band's rows from s.
		auto src_byte = [&](int i) -> const u8* { return s + ((static_cast<std::size_t>(i) * p.trbpp) >> 3); };

		while (pixels > 0)
		{
			// whole blocks: a row start on a block row, at least a block's rows left, a plain format with whole-byte rows
			if (write && rem_x == rrw && (y & (p.bsy - 1)) == 0 && pixels >= rrw * p.bsy &&
				(psm == PSM_T8 || psm == PSM_CT32 || (psm == PSM_T4 && (rrw & 1) == 0)))
			{
				u8* vm = m_vm.get();
				const int bx_first = (dsax + p.bsx - 1) & ~(p.bsx - 1);
				const int bx_end = ex & ~(p.bsx - 1);
				for (int r = 0; r < p.bsy; ++r)
				{
					// texels outside whole blocks: one at a time
					for (int x = dsax; x < ex; ++x)
					{
						if (x >= bx_first && x < bx_end)
						{
							x = bx_end - 1;
							continue;
						}
						const int i = r * rrw + (x - dsax);
						u32 v;
						if (psm == PSM_T4)
							v = (*src_byte(i) >> ((i & 1) << 2)) & 0x0Fu;
						else if (psm == PSM_T8)
							v = *src_byte(i);
						else
							v = Load32(src_byte(i));
						WriteTexel(psm, dbp, dbw, static_cast<u32>(x), static_cast<u32>(y + r), v);
						++m_counts.slow_texels;
					}
				}
				for (int bx = bx_first; bx < bx_end; bx += p.bsx)
				{
					u8* blk = vm + static_cast<std::size_t>(BlockOf(dbp, dbw, psm, static_cast<u32>(bx), static_cast<u32>(y))) * 256;
					const int col = bx - dsax;
					if (psm == PSM_T8)
					{
						for (int r = 0; r < 16; ++r)
						{
							const u8* row = s + static_cast<std::size_t>(r) * rrw + col;
							const u16* t = kTables.col8[r];
							for (int x = 0; x < 16; ++x)
								blk[t[x]] = row[x];
						}
					}
					else if (psm == PSM_CT32)
					{
						for (int r = 0; r < 8; ++r)
						{
							const u8* row = s + (static_cast<std::size_t>(r) * rrw + col) * 4;
							const u16* t = kTables.col32[r];
							for (int x = 0; x < 8; ++x)
								std::memcpy(blk + t[x] * 4, row + x * 4, 4);
						}
					}
					else // T4: the whole block is rewritten, so its bytes are built from nothing
					{
						u8 out[256] = {};
						for (int r = 0; r < 16; ++r)
						{
							const int base = r * rrw + col;
							const u16* t = kTables.col4[r];
							for (int x = 0; x < 32; ++x)
							{
								const int i = base + x;
								const u32 v = (s[i >> 1] >> ((i & 1) << 2)) & 0x0Fu;
								const u32 nib = t[x];
								out[nib >> 1] = static_cast<u8>(out[nib >> 1] | (v << ((nib & 1) << 2)));
							}
						}
						std::memcpy(blk, out, 256);
					}
					++m_counts.fast_blocks;
				}
				const int band = rrw * p.bsy;
				s = src_byte(band);
				pixels -= band;
				y += p.bsy;
				continue;
			}

			// one row (or what is left of it), texel by texel: PCSX2's readWriteHelper
			const int stop = std::min(rem_x, pixels);
			pixels -= stop;
			rem_x -= stop;
			for (int x = 0; write && x < stop; x += xinc)
			{
				const u32 px = static_cast<u32>(x0 + x), py = static_cast<u32>(y);
				switch (p.trbpp)
				{
					case 32:
						WriteTexel(psm, dbp, dbw, px, py, Load32(s));
						s += 4;
						break;
					case 24:
						WriteTexel(psm, dbp, dbw, px, py, static_cast<u32>(s[0]) | (static_cast<u32>(s[1]) << 8) | (static_cast<u32>(s[2]) << 16));
						s += 3;
						break;
					case 16:
						WriteTexel(psm, dbp, dbw, px, py, Load16(s));
						s += 2;
						break;
					case 8:
						WriteTexel(psm, dbp, dbw, px, py, *s);
						s += 1;
						break;
					default:
						WriteTexel(psm, dbp, dbw, px, py, *s & 0x0Fu);
						WriteTexel(psm, dbp, dbw, px + 1, py, *s >> 4);
						s += 1;
						break;
				}
				m_counts.slow_texels += static_cast<u64>(xinc);
			}
			if (rem_x == 0)
			{
				y++;
				rem_x = rrw;
				x0 = dsax;
			}
			else
				x0 += stop;
		}

		// the blocks reached: every row from the first to the last one written (the T4 pair past a row's end included)
		const int y_last = (rem_x == rrw) ? y - 1 : y;
		if (y_last >= y_first)
		{
			// A transfer wider than its buffer: PCSX2's block path and its texel path place the part past the width
			// differently (tools/textures/tex_check.cpp found it), so the pages it may reach are unknown here; so are a
			// 4-bit transfer's from an odd x (above).
			const bool small = p.bpp == 8 || p.bpp == 4;
			const int width = small ? static_cast<int>(dbw >> 1) * 128 : static_cast<int>(dbw) * 64;
			if (p.known && (ex > width || odd4))
			{
				++(odd4 ? m_counts.odd_t4 : m_counts.wide);
				const u32 ph = (p.bpp == 32) ? 5 : (p.bpp == 4) ? 7 : 6; // page heights: 32, 64 (16 / 8-bit), 128
				const u32 bwp = small ? (dbw >> 1) : dbw;
				const u32 first = (dbp >> 5) + (static_cast<u32>(y_first) >> ph) * bwp;
				const u32 last = (dbp >> 5) + ((static_cast<u32>(y_last) >> ph) + 1) * bwp + 32; // + the most x can spill
				++m_clock;
				for (u32 pg = first; pg <= last; ++pg)
					for (u32 b = 0; b < 32; ++b)
					{
						const u32 blk = (pg * 32 + (dbp & 31) + b) & kBlockMask;
						m_stamp[blk] = m_clock;
						m_unknown[blk] = 1;
					}
			}
			else
				Touch(psm, dbp, dbw, dsax, y_first, ex, y_last);
		}
		tx = ex - rem_x;
		ty = y;
	}

	void Memory::Move(u32 /*sbp*/, u32 /*sbw*/, u32 /*spsm*/, int /*sx*/, int /*sy*/, u32 dbp, u32 dbw, u32 dpsm, int dx, int dy,
		int w, int h, bool /*dirx*/, bool /*diry*/)
	{
		// Not copied (no case has one: swap-plan.md's census): the destination's pages are marked unknown, so a texture
		// reading them is left to the GS's cache (counted) until the next load.
		++m_counts.moves;
		if (w <= 0 || h <= 0)
			return;
		Touch(0x3F /*no layout here*/, dbp, dbw, dx, dy, dx + w - 1, dy + h - 1);
		(void)dpsm;
	}

	void Memory::Load(const u8* data, std::size_t size)
	{
		++m_counts.loads;
		std::memcpy(m_vm.get(), data, std::min<std::size_t>(size, kBytes));
		if (size < kBytes)
			std::memset(m_vm.get() + size, 0, kBytes - size);
		++m_clock;
		for (u32 b = 0; b < kBlocks; ++b)
		{
			m_stamp[b] = m_clock;
			m_unknown[b] = 0;
		}
	}
} // namespace kamite::tex
