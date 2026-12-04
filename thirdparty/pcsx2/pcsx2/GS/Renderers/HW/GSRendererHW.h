// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "GSTextureCache.h"
#include "GS/Renderers/Common/GSFunctionMap.h"
#include "GS/Renderers/Common/GSRenderer.h"
#include "GS/Renderers/SW/GSTextureCacheSW.h"
#include "GS/GSState.h"
#include "NativeCapture.h" // pcsx2gs (Kamite): rung 5 build 1e's capture points and friend (compat/)
#include "GS/MultiISA.h"

class GSRendererHW;
MULTI_ISA_DEF(class GSRendererHWFunctions;)

// pcsx2gs (Kamite): Precise Depth's plan for one draw, shared by GSRendererHW::ApplyPreciseDepth and rung 5's native
// rasterizer (compat/NativeRenderVK.cpp): GSRendererHW.cpp PlanPreciseDepth / ApplyPreciseDepthPlan.
enum KmDepth : u8
{
	KM_DEPTH_OFF,       // Precise Depth off
	KM_DEPTH_NA,        // not a draw it looks at (no triangles / depth read / 16-bit depth / 3 vertices)
	KM_DEPTH_NOTPERSP,  // no TME or FST: integer depth
	KM_DEPTH_BADVERT,   // a vertex past 0xFFFF or with Q <= 0: integer depth
	KM_DEPTH_NOLINE,    // no line fits: integer depth
	KM_DEPTH_PTF_STEP,  // pass-then-fail that can't order its ties: whole steps, one up
	KM_DEPTH_LINE,      // a line's depth with 8 bits of fraction
	KM_DEPTH_LINE_TIES, // a line's, triangle by triangle with the frame's lifts (order_ties)
};

struct PreciseDepthInput
{
	bool applies = false;        // triangles, a 16-bit depth buffer that is read, 3+ vertices
	const GSVertex* verts = nullptr;
	u32 nverts = 0;
	bool has_indices = false;
	u32 nindices = 0;
	u32 max_vertex_count = 0;
	bool tie = false;            // no depth write, ZTST GEQUAL
	bool persp = false;          // TME and not FST
	bool pass_then_fail = false; // the alpha test's pass-then-fail emulation
	u32 max_depth = 0xFFFFFFFFu; // the vertex shader's depth clamp
	bool commit = true;          // learn from the draw (the GS's own draw)
	u32 order_first = 0;         // when not committing: the first order-tie triangle the GS's draw used
};

struct PreciseDepthPlan
{
	enum Kind : u8
	{
		None,       // depths unchanged
		StepUp,     // integer depth one step up (pass-then-fail that can't order its ties)
		IntegerTie, // integer depth, scaled, one step up (a tie draw that gets no line)
		Line,       // the line's depth, scaled
		LineTies,   // the line's depth, scaled, every triangle its own vertices with its lift
	};
	Kind kind = None;
	u8 outcome = KM_DEPTH_OFF; // KmDepth, | 0x80 for a tie draw
	bool tie = false;
	double a = 0.0, b = 0.0;
	u32 step_limit = 0xFFFFu;
	u32 order_first = 0;
};

PreciseDepthPlan PlanPreciseDepth(const PreciseDepthInput& in);
void ApplyPreciseDepthPlan(const PreciseDepthPlan& plan, GSVertex* verts, u32 n, const u16* indices, u32 nindices,
	GSVertex* out_verts, u16* out_indices);
// pcsx2gs (Kamite): rung 5's learning check (shadow): Precise Depth's per-frame state (its lines, the frame, the
// order-tie count) saved, put back and compared field by field (GSRendererHW.cpp)
void PreciseDepthStateSave(std::vector<u8>& out);
void PreciseDepthStateLoad(const std::vector<u8>& in);
bool PreciseDepthStateEqual(const std::vector<u8>& a, const std::vector<u8>& b);
MULTI_ISA_DEF(void GSRendererHWPopulateFunctions(GSRendererHW& renderer);)

class GSHwHack;

enum ClearType
{
	NotClear,
	NormalClear,
	ClearWithDraw
};

class GSRendererHW : public GSRenderer
{
	MULTI_ISA_FRIEND(GSRendererHWFunctions);
	friend GSHwHack;
	friend struct pcsx2gs::native::HW; // pcsx2gs (Kamite): rung 5's one friend (compat/NativeCapture.h)

public:
	static constexpr int MAX_FRAMEBUFFER_HEIGHT = 1280;

private:
	static constexpr float SSR_UV_TOLERANCE = 1.0f;

	using GSC_Ptr = bool(*)(GSRendererHW& r, int& skip);	// GSC - Get Skip Count
	using OI_Ptr = bool(*)(GSRendererHW& r, GSTexture* rt, GSTexture* ds, GSTextureCache::Source* t); // OI - Before draw
	using MV_Ptr = bool(*)(GSRendererHW& r); // MV - Move

	// We modify some of the context registers to optimize away unnecessary operations.
	// Instead of messing with the real context, we copy them and use those instead.
	struct HWCachedCtx
	{
		GIFRegTEX0 TEX0;
		GIFRegTEXA TEXA;
		GIFRegCLAMP CLAMP;
		GIFRegTEST TEST;
		GIFRegFRAME FRAME;
		GIFRegZBUF ZBUF;

		__ri bool DepthRead() const { return TEST.ZTE && (TEST.ZTST == ZTST_GEQUAL || TEST.ZTST == ZTST_GREATER); }

		__ri bool DepthWrite() const
		{
			// Alpha test, all pixels fail, z buffer is not updated.
			if (TEST.ATE && TEST.ATST == ATST_NEVER && TEST.AFAIL != AFAIL_ZB_ONLY)
			{
				return false;
			}

			// Depth test enabled, all pixels fail.
			if (TEST.ZTE && TEST.ZTST == ZTST_NEVER)
			{
				return false;
			}

			return ZBUF.ZMSK == 0 && TEST.ZTE != 0; // ZTE == 0 is bug on the real hardware, write is blocked then
		}
	};

	// Require special argument
	bool OI_BlitFMV(GSTextureCache::Target* _rt, GSTextureCache::Source* t, const GSVector4i& r_draw);
	bool TryGSMemClear(bool no_rt, bool preserve_rt, bool invalidate_rt, u32 rt_end_bp, bool no_ds,
		bool preserve_z, bool invalidate_z, u32 ds_end_bp);
	void ClearGSLocalMemory(const GSOffset& off, const GSVector4i& r, u32 vert_color);
	bool DetectDoubleHalfClear(bool& no_rt, bool& no_ds);
	bool DetectStripedDoubleClear(bool& no_rt, bool& no_ds);
	bool DetectRedundantBufferClear(bool& no_rt, bool& no_ds, u32 fm_mask);
	bool TryTargetClear(GSTextureCache::Target* rt, GSTextureCache::Target* ds, bool preserve_rt_color, bool preserve_depth);
	void SetNewFRAME(u32 bp, u32 bw, u32 psm);
	void SetNewZBUF(u32 bp, u32 psm);

	u16 Interpolate_UV(float alpha, int t0, int t1);
	float alpha0(int L, int X0, int X1);
	float alpha1(int L, int X0, int X1);
	void SwSpriteRender();
	bool CanUseSwSpriteRender();
	int IsScalingDraw(GSTextureCache::Source* src, bool no_gaps);
	ClearType IsConstantDirectWriteMemClear();
	u32 GetConstantDirectWriteMemClearColor() const;
	u32 GetConstantDirectWriteMemClearDepth() const;
	bool IsReallyDithered() const;
	bool AreAnyPixelsDiscarded();
	bool IsDiscardingDstColor();
	bool IsDiscardingDstRGB();
	bool IsDiscardingDstAlpha() const;
	bool TextureCoversWithoutGapsNotEqual();

	using PS_ATST  = GSShader::PS_ATST;
	using PS_AFAIL = GSShader::PS_AFAIL;

	enum class CLUTDrawTestResult
	{
		NotCLUTDraw,
		CLUTDrawOnCPU,
		CLUTDrawOnGPU,
	};

	enum ShuffleProcessing
	{
		SHUFFLE_READ = 1,
		SHUFFLE_WRITE,
		SHUFFLE_READWRITE,
	};

	// Intermediate struct for determining DATE config.
	struct DATEOptions
	{
		bool enabled;
		bool barrier;
		bool primid;
		bool stencil_one;
	};

	// Internal enum for classifying texture shuffles.
	enum class TextureShuffleType
	{
		None,
		Copy,
		Offset,
		RegionRepeat8,
		RegionRepeat16,
		Reverse,
		Swizzle,
		SwizzleTex32,
		TwoPixel,
		GappedSwizzle,
		HackShuffle,
	};

	// Enum for determining which channels to read/write in a texture shuffle.
	enum TextureShuffleChannels : u32
	{
		TextureShuffleChannels_None = 0x0,
		TextureShuffleChannels_RedToBlue = 0x1,
		TextureShuffleChannels_BlueToRed = 0x2,
		TextureShuffleChannels_GreenToAlpha = 0x4,
		TextureShuffleChannels_AlphaToGreen = 0x8,
		TextureShuffleChannels_RedCopy = 0x10,
		TextureShuffleChannels_GreenCopy = 0x20,
		TextureShuffleChannels_BlueCopy = 0x40,
		TextureShuffleChannels_AlphaCopy = 0x80,
		TextureShuffleChannels_BlueToAlpha = 0x100,

		TextureShuffleChannels_ReadRed = TextureShuffleChannels_RedToBlue | TextureShuffleChannels_RedCopy,
		TextureShuffleChannels_ReadGreen = TextureShuffleChannels_GreenToAlpha | TextureShuffleChannels_GreenCopy,
		TextureShuffleChannels_ReadBlue = TextureShuffleChannels_BlueToRed | TextureShuffleChannels_BlueCopy |
		                                  TextureShuffleChannels_BlueToAlpha,
		TextureShuffleChannels_ReadAlpha = TextureShuffleChannels_AlphaToGreen | TextureShuffleChannels_AlphaCopy,

		TextureShuffleChannels_WriteRed = TextureShuffleChannels_BlueToRed | TextureShuffleChannels_RedCopy,
		TextureShuffleChannels_WriteGreen = TextureShuffleChannels_AlphaToGreen | TextureShuffleChannels_GreenCopy,
		TextureShuffleChannels_WriteBlue = TextureShuffleChannels_RedToBlue | TextureShuffleChannels_BlueCopy,
		TextureShuffleChannels_WriteAlpha = TextureShuffleChannels_GreenToAlpha | TextureShuffleChannels_AlphaCopy |
		                                    TextureShuffleChannels_BlueToAlpha,

		TextureShuffleChannels_ReadRedGreen = TextureShuffleChannels_ReadRed | TextureShuffleChannels_ReadGreen,
		TextureShuffleChannels_ReadBlueAlpha = TextureShuffleChannels_ReadBlue | TextureShuffleChannels_ReadAlpha,

		TextureShuffleChannels_WriteRedGreen = TextureShuffleChannels_WriteRed | TextureShuffleChannels_WriteGreen,
		TextureShuffleChannels_WriteBlueAlpha = TextureShuffleChannels_WriteBlue | TextureShuffleChannels_WriteAlpha,

		TextureShuffleChannels_ShuffleAcross = TextureShuffleChannels_RedToBlue | TextureShuffleChannels_GreenToAlpha |
		                                       TextureShuffleChannels_BlueToRed | TextureShuffleChannels_AlphaToGreen |
		                                       TextureShuffleChannels_BlueToAlpha,

		// It's not actually possible to do a C16->C16 texture shuffle of B to A as they are the same group
		// However you can do it by using C32 and offsetting the target vertices to point to B A, then mask as appropriate.
		TextureShuffleChannels_SameGroup = TextureShuffleChannels_BlueToAlpha,
	};

	// Intermediate struct for texture shuffle detection.
	struct TextureShuffleInfo
	{
		TextureShuffleType type = TextureShuffleType::None;
		TextureShuffleChannels channels = TextureShuffleChannels_None;
		bool real_16_bit_source = false;

		operator bool() const
		{
			return type != TextureShuffleType::None;
		}

		void Disable()
		{
			type = TextureShuffleType::None;
		}

		bool SameGroupShuffle() const
		{
			return (channels & TextureShuffleChannels_SameGroup) != 0;
		}
	};

	bool HasEEUpload(GSVector4i r);
	CLUTDrawTestResult PossibleCLUTDraw();
	CLUTDrawTestResult PossibleCLUTDrawAggressive();
	bool CanUseSwPrimRender(bool no_rt, bool no_ds, bool draw_sprite_tex);
	bool (*SwPrimRender)(GSRendererHW&, bool invalidate_tc, bool add_ee_transfer);

	template <bool linear>
	void RoundSpriteOffset();

	void DrawPrims(GSTextureCache::Target* rt, GSTextureCache::Target* ds, GSTextureCache::Source* tex, const TextureMinMaxResult& tmm);

	void ResetStates();
	void HandleFlatShadedVertices();
	void SetupIA(float target_scale, float sx, float sy, bool req_vert_backup, const bool no_rt);
	void EmulateTextureShuffleAndFbmask(GSTextureCache::Target* rt, GSTextureCache::Source* tex);
	u32 EmulateChannelShuffle(GSTextureCache::Target* src, bool test_only, GSTextureCache::Target* rt = nullptr);
	void EmulateBlending(int rt_alpha_min, int rt_alpha_max, DATEOptions& date_options, GSTextureCache::Target* rt,
		bool can_scale_rt_alpha, bool& new_rt_alpha_scale);
	void CleanupDraw(bool invalidate_temp_src);

	void EmulateTextureSampler(const GSTextureCache::Target* rt, const GSTextureCache::Target* ds,
		GSTextureCache::Source* tex, const TextureMinMaxResult& tmm, GSDevice::RecycledTexture& src_copy);
	void HandleTextureHazards(const GSTextureCache::Target* rt, const GSTextureCache::Target* ds,
		const GSTextureCache::Source* tex, const TextureMinMaxResult& tmm, GSTextureCache::SourceRegion& source_region,
		bool& target_region, GSVector2i& unscaled_size, float& scale, GSDevice::RecycledTexture& src_copy);
	bool CanUseTexIsFB(const GSTextureCache::Target* rt, const GSTextureCache::Source* tex,
		const TextureMinMaxResult& tmm);

	void EmulateZbuffer(const GSTextureCache::Target* ds);
	void ApplyPreciseDepth(); // pcsx2gs (Kamite): depth from Q for perspective-textured draws
	void ApplyPerspectiveShading(); // pcsx2gs (Kamite): vertex colour interpolated with perspective
	void KamiteDumpDraw(GSTextureCache::Target* rt, GSTextureCache::Target* ds); // pcsx2gs (Kamite): the Shift+F10 draw dump
	void ApplySeeThrough(float rtscale); // pcsx2gs (Kamite): the see-through oval round the player
	// pcsx2gs (Kamite), rung 5's decision census (dev, shadow only): what ApplyPreciseDepth did to this draw (KmDepth),
	// and the decisions of a draw whose PATH1 packet a native draw stands for, sent to compat/Bridge.cpp.
	u8 m_km_depth_outcome = 0;
	u32 m_km_order_first = 0; // ApplyPreciseDepth: the first order-tie triangle this draw used
	int m_km_ate_alpha_min = 0, m_km_ate_alpha_max = 255; // the alpha range TryAlphaTest saw (rung 5's native draw)
	bool m_km_ate2_valid = false; // the second TryAlphaTest (the source's alpha range) ran, and on what range
	int m_km_ate2_alpha_min = 0, m_km_ate2_alpha_max = 255;
	bool m_km_ate_seen = false;      // rung 5's diff: Draw reached the first TryAlphaTest (m_km_ate_alpha_* are this draw's)
	bool m_km_skip_no_output = false; // rung 5's diff: Draw skipped the draw for no colour nor depth output
	bool m_km_skip_empty_rect = false; // rung 5's diff: Draw skipped the draw for an empty rectangle (m_r_no_scissor is its)
	u32 m_km_draw_line = 0; // rung 5's diff: the last checkpoint Draw / DrawPrims reached
	pcsx2gs::native::Capture m_km_cap; // rung 5 build 1e: what Draw computed and the cache returned (shadow, dev)
	u16 m_km_path[160] = {}; // rung 5's census 3: the branches Draw took (source lines; KM_PATH in GSRendererHW.cpp)
	u32 m_km_path_n = 0;
	void KamiteNativeDecision();
	void KamiteNativeShadow(bool after); // rung 5 build 1c / 1d: the native draw and its diff (compat/NativeRenderVK.cpp)

public:
	void KamiteNativeNoDraw(bool prim_flushed); // pcsx2gs (Kamite): compat/Bridge.cpp, a native batch that made no GS draw
	const u16* KamiteNativePath(u32& n) const { n = m_km_path_n; return m_km_path; } // census 3: the last Draw's branches
	void KamiteNativePathReset() { m_km_path_n = 0; } // census 3: at a native draw's pair start

private:
	void EmulateAA1();
	static void GetAlphaTestConfigPS(const u32 atst, const u8 aref, const bool invert_test, PS_ATST& ps_atst_out, float& aref_out);
	void EmulateAlphaTest(DATEOptions& date_options);
	void EmulateAlphaTestSecondPass();
	void ConfigureDepthFeedback(bool rov_depth = false);

	void CalculateAlphaRange(GSTextureCache::Target* rt, GSTextureCache::Target* ds, DATEOptions& date_options,
		int& blend_alpha_min, int& blend_alpha_max, int& rt_new_alpha_min, int& rt_new_alpha_max);
	void DetermineAlphaScaling(GSTextureCache::Target* rt, GSTextureCache::Source* tex,
		bool req_source_update, int rt_new_alpha_max, bool& can_scale_rt_alpha, bool& new_scale_rt_alpha);

	bool EmulateDATEEarlyFail(DATEOptions& date, GSTextureCache::Target* rt);
	void EmulateDATESelectMethod(DATEOptions& date, GSTextureCache::Target* rt, int& blend_alpha_min, int& blend_alpha_max);
	void EmulateDATEGetConfig(DATEOptions& date, bool scale_rt_alpha, GSDevice::RecycledTexture& temp_ds);

	void EmulateDither();

	void DetermineVSConfig(GSTextureCache::Target* rt, float rtscale, const GSVector2i& rtsize,
		const GSVector2i& unscaled_size, float& vs_scale_x, float& vs_scale_y);
	void DetermineBarriers(GSTextureCache::Target* rt, GSTextureCache::Source* tex);

	void GetForcedROVUsage(bool& color_cov, bool& depth_rov); // Whether having color or depth with the current config forces the other.
	void DetermineROVUsage(GSTextureCache::Target* rt, GSTextureCache::Target* ds); // Heuristics to determine whether to enable/disable ROV
	void ConfigureROV(bool color_rov, bool depth_rov); // Actual config for ROV
	void ConvertTextureTypeROV(GSTextureCache::Target* rt, GSTextureCache::Target* ds); // Convert to RW capable textures if needed.
	void ConvertTextureTypeROVSingle(GSTextureCache::Target* tgt, bool shader_write); // Helper to do the above.

	void SetTCOffset();
	bool NextDrawColClip() const;
	bool IsPossibleChannelShuffle() const;
	bool IsPageCopy() const;
	bool NextDrawMatchesShuffle() const;

	// Texture shuffle functions.
	bool IsSplitTextureShuffle(GIFRegTEX0& rt_TEX0, GSVector4i& valid_area);
	void FixSplitTextureShuffleState();
	GSVector4i GetSplitTextureShuffleDrawRect() const;
	u32 GetEffectiveTextureShuffleFbmsk() const;
	template<u32 primclass, bool fst>
	TextureShuffleInfo DetectTextureShuffleImpl();
	void DetectTextureShuffle();
	void DetectTextureShuffleSecondPass(GSTextureCache::Target* rt, GSTextureCache::Source* tex);
	template<u32 primclass, bool fst>
	void ConvertSpriteTextureShuffleImpl(GSTextureCache::Target* rt, GSTextureCache::Source* tex);
	void ConvertSpriteTextureShuffle(GSTextureCache::Target* rt, GSTextureCache::Source* tex);

	static u32 Convert32BitTo16BitMask(u32 m);

	static GSVector4i GetDrawRectForPages(u32 bw, u32 psm, u32 num_pages);
	bool IsSinglePageDraw() const;
	bool TryToResolveSinglePageFramebuffer(GIFRegFRAME& FRAME, bool only_next_draw);

	bool IsSplitClearActive() const;
	bool CheckNextDrawForSplitClear(const GSVector4i& r, u32* pages_covered_by_this_draw) const;
	bool IsStartingSplitClear();
	bool ContinueSplitClear();
	void FinishSplitClear();

	bool NeedsBlending();
	bool IsRTWritten();
	bool IsDepthAlwaysPassing();
	bool IsUsingCsInBlend();
	bool IsUsingAsInBlend();

	// CRC Hacks
	bool IsBadFrame();
	GSC_Ptr m_gsc = nullptr;
	OI_Ptr m_oi = nullptr;
	MV_Ptr m_mv = nullptr;
	int m_skip = 0;
	int m_skip_offset = 0;

	bool m_process_texture = false;
	bool m_downscale_source = false;

	TextureShuffleInfo m_texture_shuffle;

	u32 m_split_texture_shuffle_pages = 0;
	u32 m_split_texture_shuffle_pages_high = 0;
	u32 m_split_texture_shuffle_start_FBP = 0;
	u32 m_split_texture_shuffle_start_TBP = 0;
	u32 m_split_texture_shuffle_fbw = 0;

	u32 m_last_channel_shuffle_fbmsk = 0;
	u32 m_last_channel_shuffle_fbp = 0;
	u32 m_last_channel_shuffle_tbp = 0;
	u32 m_last_channel_shuffle_end_block = 0;
	u32 m_channel_shuffle_width = 0;
	GSVector4i m_channel_shuffle_src_valid = GSVector4i::zero();
	bool m_full_screen_shuffle = false;

	GSTextureCache::Target* m_last_rt;

	GIFRegFRAME m_split_clear_start = {};
	GIFRegZBUF m_split_clear_start_Z = {};
	u32 m_split_clear_pages = 0; // if zero, inactive
	u32 m_split_clear_color = 0;

	bool m_userhacks_tcoffset = false;
	float m_userhacks_tcoffset_x = 0.0f;
	float m_userhacks_tcoffset_y = 0.0f;

	GSVector2i m_lod = {}; // Min & Max level of detail

	GIFRegALPHA m_optimized_blend = {}; // Save for ROV setup

	GSHWDrawConfig m_conf = {};
	HWCachedCtx m_cached_ctx;

	// software sprite renderer state
	std::vector<GSVertexSW> m_sw_vertex_buffer;
	std::unique_ptr<GSTextureCacheSW::Texture> m_sw_texture[7 + 1];
	std::unique_ptr<GSVirtualAlignedClass<32>> m_sw_rasterizer;

public:
	GSRendererHW();
	virtual ~GSRendererHW() override;

	__fi static GSRendererHW* GetInstance() { return static_cast<GSRendererHW*>(g_gs_renderer.get()); }
	__fi HWCachedCtx* GetCachedCtx() { return &m_cached_ctx; }
	__fi u32 GetLastChannelShuffleFBP() { return m_last_channel_shuffle_fbp; }
	void Destroy() override;

	void UpdateRenderFixes() override;

	bool CanUpscale() override;
	float GetUpscaleMultiplier() override;
	void Lines2Sprites();
	bool VerifyIndices();
	void ExpandLineIndices();
	GSVector4 RealignTargetTextureCoordinate(const GSTextureCache::Source* tex);
	GSVector4i ComputeBoundingBoxRT(const GSVector2i& rtsize, float rtscale);
	GSVector4i ComputeBoundingBoxTex(const GSVector2i& texsize, const GSVector4i& coverage, const GSVector4i& region, float texscale);
	void MergeSprite(GSTextureCache::Source* tex);
	float GetTextureScaleFactor() override;
	GSVector2i GetValidSize(const GSTextureCache::Source* tex = nullptr, const bool is_shuffle = false);
	GSVector2i GetTargetSize(const GSTextureCache::Source* tex = nullptr, const bool can_expand = true, const bool is_shuffle = false);

	void Reset(bool hardware_reset) override;
	void UpdateSettings(const Pcsx2Config::GSOptions& old_config) override;
	void VSync(u32 field, bool registers_written, bool idle_frame) override;

	GSTexture* GetOutput(int i, float& scale, int& y_offset) override;
	GSTexture* GetFeedbackOutput(float& scale) override;
	void InvalidateVideoMem(const GIFRegBITBLTBUF& BITBLTBUF, const GSVector4i& r) override;
	void InvalidateLocalMem(const GIFRegBITBLTBUF& BITBLTBUF, const GSVector4i& r, bool clut = false) override;
	void Move() override;
	void Draw() override;

	void PurgeTextureCache(bool sources, bool targets, bool hash_cache) override;
	void ReadbackTextureCache() override;

	GSTexture* LookupPaletteSource(u32 CBP, u32 CPSM, u32 CBW, GSVector2i& offset, float* scale, const GSVector2i& size) override;

	/// Called by the texture cache to know for certain whether there is a channel shuffle.
	bool TestChannelShuffle(GSTextureCache::Target* src);

	/// Returns true if the Frame and TEX0 are sharing channels
	bool ChannelsSharedTEX0FRAME();

	/// Returns true if the specified texture address matches the frame or Z buffer.
	bool IsTBPFrameOrZ(u32 tbp, bool frame_only = false);

	/// Returns true if the draws appear to be a manual deswizzle.
	void HandleManualDeswizzle();

	/// Offsets the current draw, used for RT-in-RT. Offsets are relative to the *current* FBP, not the new FBP.
	void OffsetDraw(s32 fbp_offset, s32 zbp_offset, s32 xoffset, s32 yoffset);

	/// Replaces vertices with the specified fullscreen quad.
	void ReplaceVerticesWithSprite(const GSVector4i& unscaled_rect, const GSVector4i& unscaled_uv_rect,
		const GSVector2i& unscaled_size, const GSVector4i& scissor);
	void ReplaceVerticesWithSprite(const GSVector4i& unscaled_rect, const GSVector2i& unscaled_size);

	/// Starts a HLE'ed hardware draw, which can be further customized by the caller.
	GSHWDrawConfig& BeginHLEHardwareDraw(
		GSTexture* rt, GSTexture* ds, float rt_scale, GSTexture* tex, float tex_scale, const GSVector4i& unscaled_rect);

	/// Submits a previously set up HLE hardware draw, copying any textures as needed if there's hazards.
	void EndHLEHardwareDraw(bool force_copy_on_hazard = false);

	/// Compute the drawlist (if not already present) and bounding boxes for the current draw.
	std::size_t ComputeDrawlistGetSize(float scale);

	/// Does the current draw allow using AA1 coverage (if AA1 is enabled).
	bool IsCoverageAlphaSupported() override;
};
