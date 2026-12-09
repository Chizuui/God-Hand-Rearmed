// Speed (and sameness) of the port's own GS memory writes against PCSX2's on a real upload stream: a capture made by
// gsplay/tex_capture.patch (KAMITE_TEX_CAPTURE=<file> on a cloud replay: every transfer the GS writes, and the loads).
//
// Build: as tools/textures/tex_check.cpp (its header), with this file in place of tex_check.cpp and -O2 kept.
//   /tmp/tex_bench <capture> [rounds] [psm (hex): only that format's transfers]
// Prints the stream's bytes by format, ms for the whole stream through each side (best of the rounds), and whether the two
// memories are the same at the end (blocks written in a format ours does not lay out left out).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "GS/GSLocalMemory.h"

#include "kamite/render/textures/gs_memory.h"

namespace
{
	struct Rec
	{
		u32 psm, tx, ty, len, dbp, dbw, dsax, dsay, rrw, rrh;
		const u8* data; // a load when len is the load's size and psm == ~0u
	};
	using Clock = std::chrono::steady_clock;
} // namespace

int main(int argc, char** argv)
{
	if (argc < 2)
	{
		std::fprintf(stderr, "tex_bench <capture> [rounds]\n");
		return 1;
	}
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 3;
	const long only = argc > 3 ? std::strtol(argv[3], nullptr, 16) : -1;
	FILE* f = std::fopen(argv[1], "rb");
	if (!f)
		return 1;
	std::fseek(f, 0, SEEK_END);
	const long size = std::ftell(f);
	std::fseek(f, 0, SEEK_SET);
	std::vector<u8> buf(static_cast<size_t>(size));
	if (std::fread(buf.data(), 1, buf.size(), f) != buf.size())
		return 1;
	std::fclose(f);

	std::vector<Rec> recs;
	std::map<u32, std::pair<u64, u64>> by_psm;
	for (size_t o = 0; o + 8 <= buf.size();)
	{
		u32 h[11];
		std::memcpy(h, buf.data() + o, 8);
		if (h[0] == 0x4Cu)
		{
			if (o + 8 + h[1] > buf.size())
				break;
			recs.push_back({~0u, 0, 0, h[1], 0, 0, 0, 0, 0, 0, buf.data() + o + 8});
			o += 8 + h[1];
			continue;
		}
		if (o + 44 > buf.size())
			break;
		std::memcpy(h, buf.data() + o, 44);
		if (o + 44 + h[4] > buf.size())
			break;
		if (only >= 0 && h[1] != static_cast<u32>(only))
		{
			o += 44 + h[4];
			continue;
		}
		recs.push_back({h[1], h[2], h[3], h[4], h[5], h[6], h[7], h[8], h[9], h[10], buf.data() + o + 44});
		by_psm[h[1]].first += h[4];
		++by_psm[h[1]].second;
		o += 44 + h[4];
	}
	u64 total = 0;
	for (auto& [psm, v] : by_psm)
	{
		std::printf("psm %02x: %8.1f MB in %7llu transfers\n", psm, v.first / 1e6, static_cast<unsigned long long>(v.second));
		total += v.first;
	}

	auto pm = std::make_unique<GSLocalMemory>();
	auto om = std::make_unique<kamite::tex::Memory>();
	double best_p = 1e30, best_o = 1e30;
	for (int round = 0; round < rounds; ++round)
	{
		auto t0 = Clock::now();
		for (const Rec& r : recs)
		{
			if (r.psm == ~0u)
			{
				std::memcpy(pm->m_vm8, r.data, std::min<size_t>(r.len, GSLocalMemory::m_vmsize));
				continue;
			}
			GIFRegBITBLTBUF blit = {};
			blit.DBP = r.dbp;
			blit.DBW = r.dbw;
			blit.DPSM = r.psm;
			GIFRegTRXPOS pos = {};
			pos.DSAX = r.dsax;
			pos.DSAY = r.dsay;
			GIFRegTRXREG reg = {};
			reg.RRW = r.rrw;
			reg.RRH = r.rrh;
			int tx = static_cast<int>(r.tx), ty = static_cast<int>(r.ty);
			GSLocalMemory::m_psm[r.psm].wi(*pm, tx, ty, r.data, static_cast<int>(r.len), blit, pos, reg);
		}
		best_p = std::min(best_p, std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
		t0 = Clock::now();
		for (const Rec& r : recs)
		{
			if (r.psm == ~0u)
			{
				om->Load(r.data, r.len);
				continue;
			}
			int tx = static_cast<int>(r.tx), ty = static_cast<int>(r.ty);
			om->WriteImage(r.psm, tx, ty, r.data, static_cast<int>(r.len), r.dbp, r.dbw, static_cast<int>(r.dsax),
				static_cast<int>(r.dsay), static_cast<int>(r.rrw), static_cast<int>(r.rrh));
		}
		best_o = std::min(best_o, std::chrono::duration<double, std::milli>(Clock::now() - t0).count());
	}
	u32 differ = 0, unknown = 0;
	for (u32 b = 0; b < kamite::tex::kBlocks; ++b)
	{
		if (om->Unknown(b))
		{
			++unknown;
			continue;
		}
		if (std::memcmp(om->Block(b), pm->m_vm8 + static_cast<size_t>(b) * 256, 256) != 0)
			++differ;
	}
	std::printf("%zu transfers, %.1f MB: PCSX2 %.1f ms (%.2f GB/s), ours %.1f ms (%.2f GB/s, %.2fx); memory at the end: "
				"%u blocks differ, %u unknown here\n",
		recs.size(), total / 1e6, best_p, total / best_p / 1e6, best_o, total / best_o / 1e6, best_o / best_p, differ, unknown);
	return differ != 0;
}
