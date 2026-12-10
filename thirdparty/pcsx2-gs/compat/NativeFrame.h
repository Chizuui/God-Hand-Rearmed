// The swap's step 2 (the tech deck's claude/swap-plan.md "Step 2"): the check of the frame of our own. The port's GS
// front end builds a renderer-neutral frame list (runtime/gs/gs_frame_list.h) and sends it inside the GIF stream; every
// primitive the GS draws (FlushPrim) is held against it: same order, same vertices, same GPU state, the GS's culling
// applied to ours; a GS draw split for what changes a texture or target must be split in ours too; the screen ops in the
// same places. Dev replays only (pcsx2gs_set_option("frame_check", "1")); render.txt "frame check".
#pragma once

#include "GS/GSDrawingContext.h"
#include "GS/GSDrawingEnvironment.h"
#include "GS/Renderers/Common/GSVertex.h"

#include <cstdint>
#include <string>

namespace pcsx2gs
{
	extern bool g_frameCheck; // GSState::FlushPrim calls GsDraw while set (the GS thread's: Bridge's FrameCheckApply)
}

namespace pcsx2gs::frame
{
	void SetOn(bool on);
	bool On();
	// Bridge's Gif(): a chunk of the frame list (consumed: true) or any other packet
	bool Chunk(const u8* data, u32 qwc);
	// GSState::FlushPrim: the GS's pending draw, before anything changes it (virt: step 6's virtual contents, from the
	// native queue at and past virt_v / virt_i)
	void GsDraw(const GSVertex* v, const u16* idx, u32 count, bool virt, u32 virt_v, u32 virt_i, u32 prim,
		const GSDrawingEnvironment& env, const GSDrawingContext& ctx, bool nativeres, bool aa1, u32 reason);
	void GsScreen(u32 kind); // Bridge: a screen op, after the GS's flush
	void GsFallback(bool on); // Bridge: a screen op the GS draws from its packet (its draws are the op's, not the list's)
	void GsVSync();          // Bridge: a frame ends
	std::string Report();    // render.txt's lines
}
