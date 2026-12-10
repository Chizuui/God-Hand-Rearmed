// The swap's step 1 inside pcsx2gs (the tech deck's claude/swap-plan.md, "Textures of our own"): the port's own GS memory,
// palette and textures (src/kamite/render/textures) fed with the GS's own writes, in its order, from GSState's hooks.
//
// native_textures (pcsx2gs_set_option; the port sets it from KAMITE_NATIVE_TEXTURES in dev replays):
//   0 = off (nothing fed, nothing paid)
//   1 = check: fed, and every live native draw's texture lookup compared with the GS cache's answer for it (name, palette,
//       the GS memory it reads, size, texels once a name, alpha range, what the derivation reads of the source)
//   2 = live: live native draws take their textures from the port's own cache (decoded from the port's own GS memory, kept by
//       PCSX2's pack names); a texture this model does not cover, or one a pack replaces (the prompts too), is the GS cache's
//       as before (counted by reason). render.txt "own textures"
// Switched on mid-run, it starts from the GS's memory and CLUT as they are then.
#pragma once

#include "GS/GSRegs.h"

#include <atomic>
#include <cstddef>
#include <string>

namespace pcsx2gs::native
{
	struct SourceView; // NativeCapture.h
}

namespace kamite::tex
{
	class Memory; // kamite/render/textures/gs_memory.h
}

namespace pcsx2gs::tex
{
	extern std::atomic<int> g_mode;
	extern std::atomic<bool> g_timed; // the render.txt timers (dev replays: native_render.cpp's report())
	inline bool Fed() { return g_mode.load(std::memory_order_relaxed) != 0; }
	inline bool Live() { return g_mode.load(std::memory_order_relaxed) == 2; }

	// GSState::Write / FlushWrite: a host -> local transfer's next bytes, as the GS's wi wrote them from (tx, ty); (ptx, pty)
	// where the GS's write left the transfer (checked against ours); gs_start: Ticks() before the GS's own write (its time
	// is reported next to ours)
	u64 Ticks();
	void Write(u32 psm, int tx, int ty, const u8* src, int len, const GIFRegBITBLTBUF& blit, const GIFRegTRXPOS& pos,
		const GIFRegTRXREG& reg, int ptx, int pty, u64 gs_start);
	void Move(const GIFRegBITBLTBUF& blit, const GIFRegTRXPOS& pos, const GIFRegTRXREG& reg); // GSState::Move
	void Reset();                                   // GSState::Reset (the CLUT's reset)
	void Load(const u8* data, std::size_t size);    // the port's save-state load (Bridge.cpp LoadVram)
	void Tex0(const GIFRegTEX0& TEX0, const GIFRegTEXCLUT& TEXCLUT); // GSState::ApplyTEX0, before the GS's CLUT load

	// check: the live derivation's texture lookup (compat/NativeRender.cpp, LiveOracle::Source) and the GS cache's
	// answer (a GSTextureCache::Source, or null)
	void CheckSource(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GIFRegCLAMP& CLAMP, bool hash_lod, const void* source);

	// live: the derivation's texture lookup answered from the port's own cache (v: what the derivation reads, the GPU texture
	// included); false: declined, the GS cache's lookup runs as before
	bool OwnSource(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GIFRegCLAMP& CLAMP, bool hash_lod, pcsx2gs::native::SourceView& v);
	void HandBackAfterOwn(); // live: a draw handed back to the GS after its texture came from the port's own cache (counted)
	void ReleaseDevice();    // GSDeviceVK::Destroy, before its texture pool goes: the cache's GPU textures back to it

	std::string Report(); // render.txt's "own textures" lines (empty when never on)

	// The swap's step 3: the memory these hooks keep (null when off), for the frame list's check (NativeFrame.cpp)
	const kamite::tex::Memory* Own();
} // namespace pcsx2gs::tex
