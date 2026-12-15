// Rung 5's native rasterizer inside pcsx2gs (the tech deck's claude/rung5-map.md "1c design", K's grill answers of Dec
// 3): build 1c draws each native draw (the scenery strip) itself, with its own shaders, into scratch copies of the
// targets just before the GS draws the same packet; build 1d compares the two (dev builds, KAMITE_NATIVE_RENDER=shadow).
//
// What a native draw borrows from the GS's own draw of the packet (K, Dec 3: our own lookups are step 1e): the render
// and depth targets, the texture and its sampler, the screen transform and scissor, the draw's alpha range. Everything
// that makes the picture is its own: the vertices from the record, the GS's culling and vertex buffer, Precise Depth (the
// helper GSRendererHW shares), Perspective Shading, fog, the alpha test's passes, the blend, the depth test. Each of its
// decisions is checked against the GS's (counted in render.txt).
#pragma once

#include "GS/GSDrawingContext.h"
#include "GS/GSDrawingEnvironment.h"
#include "GS/Renderers/Common/GSDevice.h"

#include <cstdint>
#include <string>
#include <vector>

class GSDeviceVK;
struct Pcsx2GsNativeDraw; // pcsx2gs_api.h (only the DLL's own files see it)
struct Pcsx2GsNativeVertex;

namespace pcsx2gs::native
{
	// The GS's draw of a native draw's packet, read at GSRendererHW::KamiteNativeShadow (just before RenderHW).
	struct GsDraw
	{
		// borrowed (step 1e replaces these with our own lookups)
		GSTexture* rt = nullptr;
		GSTexture* ds = nullptr;
		GSTexture* tex = nullptr; // null with no_texture
		bool no_texture = false; // Draw's m_process_texture false: the shader's TFX 4 (the vertex colour), nothing sampled
		GSHWDrawConfig::SamplerSelector sampler;
		u32 sw_aniso = 0;
		bool automatic_lod = false;
		GSVector2 vertex_scale, vertex_offset, st_scale;
		GSVector4i scissor;  // render-target pixels
		GSVector4i drawarea; // the GS's
		bool rta_correction = false;
		int alpha_min = 0, alpha_max = 255; // the draw's alpha range (vertices x texture)
		int ate_alpha_min = 0, ate_alpha_max = 255; // the range GSRendererHW::Draw's TryAlphaTest saw (earlier, coarser)
		bool ate2_valid = false;                    // its second try on the source's range ran (when the first could not tell)
		int ate2_alpha_min = 0, ate2_alpha_max = 255;
		bool tex_path_plain = false;        // the texture path native_draw.glsl has (else declined)
		GSVector2i rt_size, ds_size;        // the targets' sizes (live: after the resize the derivation planned)
		bool live = false;                  // live (HW::Live): no GS draw to compare; Draw plans, Submit draws
		bool no_rt = false;                 // live: no colour target (Draw's no_rt path): depth only, rt null
		// the registers and the GS state the native draw works from
		GIFRegPRIM prim;
		const GSDrawingContext* ctx = nullptr;
		const GSDrawingEnvironment* env = nullptr;
		GSVector4i scissor_cull, xyof;
		bool nativeres = false;
		u32 max_vertex_count = 0;
		// the GS's own decisions (checked, never used)
		const GSHWDrawConfig* conf = nullptr;
		u32 gs_verts = 0, gs_indices = 0;
		u8 gs_depth_outcome = 0;
		u32 gs_order_first = 0;
	};

	enum class DrawResult : u8
	{
		Declined, // the native shader can't draw it (counted; live: the GS draws it)
		Nothing,  // nothing to draw (live: the draw's bookkeeping still applies)
		Planned,  // live: Draw kept the plan; Submit draws it
		Drawn,
	};
	// Batching (K, Dec 4; rung5-map.md "Batching"): a native draw is the GS's own draw of a run of records, as the GS
	// merges their packets; a record joins the open batch when its packet has ended (a flush at its start is the batch's).
	// Draw classes (render.txt's split by native program; the characters build, K's grill Dec 5): a batch's class is its
	// records' programs (bit 1 << program: the strip 1, the plain character program 2, character + specular 3, clip
	// scenery 4, the effects' billboards 5, the 2D 6).
	enum DrawClass : u8
	{
		K_SCENERY,
		K_CHARACTERS,
		K_SPECULAR,
		K_CLIP,
		K_EFFECTS,
		K_HUD,   // the 2D: HUD, menus (the tech deck's hud-map.md)
		K_MIXED, // records of several programs, or of another program
		K_CLASSES
	};
	inline constexpr const char* kClassNames[K_CLASSES] = {"scenery", "characters", "specular", "clip", "effects", "2D", "mixed"};
	inline u8 ClassOf(u32 programs)
	{
		return programs == 2u ? K_SCENERY : programs == 4u ? K_CHARACTERS : programs == 8u ? K_SPECULAR : programs == 16u ? K_CLIP : programs == 32u ? K_EFFECTS : programs == 64u ? K_HUD : K_MIXED;
	}
	// The primitives a record's packet may set (its PRIM write): clip scenery's pieces are fans, everything else strips.
	// The GS buffers both into one draw (the same class: no flush between them, GSState::TestDrawChanged).
	inline bool StripOrFan(u32 prim) { return prim == GS_TRIANGLESTRIP || prim == GS_TRIANGLEFAN; }
	u8 BatchClass();                            // the open batch's, from the records that joined it so far
	void BatchBegin();                          // a new batch (pcsx2gs_native_draw, or a flush inside a record's packet)
	void RecordBegin(const Pcsx2GsNativeDraw& draw); // pcsx2gs_native_draw: the record, kept aside until its packet ends
	void RecordEnd();                           // pcsx2gs_native_draw_end: the record joins the open batch
	void FieldTick();                           // Bridge.cpp's Vsync: live's draws in the field just ended, to the log
	u32 ShaderDeclines(const u64*& counts, const char* const*& names); // NativeRenderVK.cpp: its declines so far, by reason
	u32 BatchRecords();                         // the open batch's records
	DrawResult Draw(const GsDraw& gs);          // shadow: before the GS's RenderHW, into scratch copies; live: HW::Live's plan
	DrawResult Submit(const GsDraw& gs);        // live: the plan into the real targets (gs: the targets after the resize)
	void Compare();                             // after the GS's RenderHW: build 1d's diff
	void NoDraw(const GSDrawingContext& ctx, const GIFRegPRIM& prim, const GSVector4i& xyof, bool nativeres,
		bool scissor_invalid, u32 gs_flush_indices, u32 gs_draw_line, bool gs_skip_no_output, bool gs_skip_empty_rect,
		const GSVector4i& gs_rect, bool ate_seen, int ate_alpha_min, int ate_alpha_max); // pcsx2gs_native_draw_end: the packet made no GS draw
	void End();                                 // the batch closes (the GS flushed it, or it kept no triangle)
	std::string Report();                       // render.txt's native rasterizer and diff lines
	u32 Evidence(const char* base);             // the first differing draws as PNGs: <base>.render.<k>.{gs,native,diff}.png
	void ReleaseDevice(GSDeviceVK* dev, bool gpu_idle); // GSDeviceVK::Destroy: before (false) and after (true) the GPU is idle
	// Boot-time full precompile (PS2X_GS_PRECOMPILE_BOOT): builds all learned native pipelines before play starts.
	size_t PrepareBootWarmup(GSDeviceVK* dev);
	void LaunchBootWarmup(GSDeviceVK* dev);
	bool BootWarmupRunning();
	void BootWarmupProgress(size_t& done, size_t& total);
	void FinishBootWarmup(GSDeviceVK* dev);

	// The picture digest (the live grill's Q5 (c); dev replays, pcsx2gs_set_option("native_picture", "1")).
	void Picture(GSTexture* current);           // GSRenderer::Merge, before Shade Boost / FXAA: hash this frame's output
	void PictureVSync();                         // GSRenderer::VSync, after Merge: the frame ends
	u32 Pictures(const char* base);              // <base>.pic.bin (+ the dump's <base>.pic.<frame>.png); the frames written
	void PictureDump(const char* frames);        // native_picture_dump=<frames> ("566,600-610"): those frames as PNGs

	// The live grill's learning check (Q5 (a)): Precise Depth's state as the GS's Draw of the pair found it (shadow).
	const std::vector<u8>& PreciseDepthBefore();

	// Build 1e (compat/NativeRender.cpp, compat/NativeCapture.h): the native draw's own derivation.
	void Begin1e();                             // Begin: a new pair
	void LiveEnd();                             // pcsx2gs_native_draw_end of a live pair: a hand-back check never reached
	std::string Report1e();                     // render.txt's "own lookups (1e)" lines
	// The open batch's records as the GS's vertex queue would hold them at FlushPrim: the buffer up to its tail (culled
	// triangles' vertices and the last strip's last two included) and the kept triangles' indices. False: no record.
	bool Vertices(const GSDrawingContext& ctx, const GSVector4i& xyof, bool nativeres, std::vector<GSVertex>& buf,
		std::vector<u16>& idx);

	// B (rung5-map.md "B grill" rounds 1-2, "B's build notes"): a live batch's running queue, kicked a record at a time at
	// the record's packet (GSState::GIFPackedRegHandlerSTQRGBAXYZF2, after its CheckFlushes); the GS takes the record's
	// part of it instead of parsing the packet (HW::Take), and KickCached draws from it when it holds the whole batch.
	enum TakeRefusal : u8 // why a record's packet was parsed by the GS (render.txt)
	{
		T_NONE,      // taken (or, the check: kicked beside the GS's parse)
		T_NO_PRIM,   // the packet does not write PRIM (no queue restart)
		T_COUNT,     // the packet's vertices are not the record's
		T_AGAIN,     // a second vertex run in the record's packet
		T_GS_STATE,  // a GS state VertexKick reacts to that the queue has not (AA1, scissor invalid, a depth / buffering hack)
		T_STATE,     // the GS's queue isn't where the batch expects (other packets' vertices pending)
		T_INPUTS,    // the cull, XYOFFSET or native resolution differ from the batch's earlier records'
		T_QUEUE,     // an earlier record of the batch was parsed (the queue no longer holds the batch)
		T_UNREACHED, // the record's packet never reached the handler whole (split across transfers)
		T_COUNT_REASONS
	};
	struct QueueAt // the GS's queue at the record's packet and what its VertexKick reads
	{
		u32 head, tail, next, idx, count;
		u32 uv; // m_v.UV, carried into every vertex
		GSVector4i xyof, cull;
		bool nativeres;
		u8 gs_state; // T_GS_STATE when the GS has such a state
		u32 prim;    // the GS's primitive at the packet (m_env.PRIM.PRIM: what its VertexKick kicks)
	};
	struct QueueKicked // the record in the queue: what the GS's queue becomes
	{
		const GSVertex* buf = nullptr; // the queue's buffer; [start, tail) the record's part
		const u16* idx = nullptr;      // the queue's indices; [idx0, idx1) the record's
		u32 start = 0, head = 0, tail = 0, next = 0, idx0 = 0, idx1 = 0;
		u32 grow_tail = 0;             // the highest tail at VertexKick's growth checks (0: none)
		GSVertex last = {};            // the record's last vertex as the handler decodes it (m_v)
		float last_q = 0.0f;           // its Q as sent (m_q)
		const Pcsx2GsNativeVertex* rec = nullptr; // the record's vertices
		u32 count = 0;
		bool fan = false;              // a fan: VertexKick keeps the first vertex's XY (xyhead)
	};
	u8 KickRecord(const QueueAt& at, QueueKicked& out); // T_NONE: kicked; else the GS parses the packet
	bool QueueOn();                                       // the open batch keeps a queue (live)
	u64 TakenVertices();                                  // the vertices the GS took from the native queue (render.txt)
	// Step 6 (rung5-map.md "6a map"): the open batch's running queue (virtual contents live here until materialised) and
	// the open record
	const GSVertex* QueueVertices();                      // [0, the queue's tail); null with no live batch
	const u16* QueueIndices(u32& count);
	const Pcsx2GsNativeVertex* RecordVertices(u32& count); // the open record's vertices; null with none
	// a batch closing with virtual vertices (no triangle kept): its queue kept aside instead of copied (Detach); dropped
	// once nothing can read it (a new virtual run, or materialised)
	void QueueDetach();
	bool QueueDetached();
	void QueueDetachedDrop();
	enum MaterialiseWhy : u8 { M_CLOSE, M_MIXED, M_HANDBACK, M_TRACE, M_DUMP, M_COUNT };
}
