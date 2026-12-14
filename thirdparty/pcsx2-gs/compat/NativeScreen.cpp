#include "NativeScreen.h"

#include "pcsx2gs_api.h"

#include "GS/GS.h"
#include "GS/Renderers/HW/GSRendererHW.h"
#include "GS/Renderers/HW/GSTextureCache.h"
#include "GS/Renderers/Vulkan/GSDeviceVK.h"
#include "GS/Renderers/Vulkan/GSTextureVK.h"
#include "GS/Renderers/Vulkan/VKBuilders.h"
#include "GS/Renderers/Vulkan/VKShaderCache.h"

#include "common/Console.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace pcsx2gs
{
	extern std::atomic<bool> g_drawDof; // compat/Bridge.cpp: pcsx2gs_set_option("dof")
}

// GSTextureCache's friend: the GS's target at a frame buffer page (512 wide), what its memory got meanwhile included.
struct pcsx2gs::screen::Targets
{
	static GSTextureCache::Target* At(int type, u32 page)
	{
		for (GSTextureCache::Target* t : g_texture_cache->m_dst[type])
			if (t->m_TEX0.TBP0 == page * 32u && t->m_TEX0.TBW == 8 && t->m_texture)
			{
				if (!t->m_dirty.empty())
					t->Update();
				return t;
			}
		return nullptr;
	}

	// The same, left alone: one that is 32 bits a pixel (a depth target: 16), up to date and drawn 512 x 448, or nothing.
	static GSTextureCache::Target* Whole(int type, u32 page)
	{
		for (GSTextureCache::Target* t : g_texture_cache->m_dst[type])
			if (t->m_TEX0.TBP0 == page * 32u && t->m_texture)
				return t->m_TEX0.TBW == 8 && t->m_TEX0.PSM == (type == GSTextureCache::RenderTarget ? PSMCT32 : PSMZ16S) && t->m_dirty.empty() &&
							   t->m_valid.eq(GSVector4i(0, 0, 512, 448)) ?
						   t : nullptr;
		return nullptr;
	}

	// The swap's step 3 probe: every target the cache holds (type, base, width, format) with its largest unscaled and texture
	// sizes and scale, and the output's sizes
	struct Seen
	{
		u32 type, tbp0, tbw, psm;
		int uw, uh, tw, th;
		float scale;
		u64 vsyncs;
	};
	static std::vector<Seen>& Seens() { static std::vector<Seen> v; return v; }
	static void Note()
	{
		std::vector<Seen>& v = Seens();
		for (int type = 0; type < 2; type++)
			for (GSTextureCache::Target* t : g_texture_cache->m_dst[type])
			{
				if (!t->m_texture)
					continue;
				Seen* f = nullptr;
				for (Seen& x : v)
					if (x.type == static_cast<u32>(type) && x.tbp0 == t->m_TEX0.TBP0 && x.tbw == t->m_TEX0.TBW && x.psm == t->m_TEX0.PSM)
						f = &x;
				if (!f)
				{
					if (v.size() >= 24)
						continue;
					v.push_back(Seen{static_cast<u32>(type), t->m_TEX0.TBP0, t->m_TEX0.TBW, t->m_TEX0.PSM, 0, 0, 0, 0, 0.0f, 0});
					f = &v.back();
				}
				f->uw = std::max(f->uw, t->GetUnscaledWidth()), f->uh = std::max(f->uh, t->GetUnscaledHeight());
				f->tw = std::max(f->tw, t->m_texture->GetWidth()), f->th = std::max(f->th, t->m_texture->GetHeight());
				f->scale = t->m_scale;
				++f->vsyncs;
			}
		if (GSTexture* cur = g_gs_device->GetCurrent())
		{
			const u32 key = 0xFFFFFFFFu;
			Seen* f = nullptr;
			for (Seen& x : v)
				if (x.type == 9 && x.tbp0 == key && x.tw == cur->GetWidth() && x.th == cur->GetHeight())
					f = &x;
			if (!f && v.size() < 32)
			{
				v.push_back(Seen{9, key, 0, 0, 0, 0, cur->GetWidth(), cur->GetHeight(), 0.0f, 0});
				f = &v.back();
			}
			if (f)
				++f->vsyncs;
		}
	}

	// What a draw of the GS's leaves noted.
	static void Drawn(GSTextureCache::Target* t)
	{
		t->m_age = 0;
		t->m_used = true;
		t->m_last_draw = GSState::s_n;
		t->UpdateDrawn(GSVector4i(0, 0, 512, 448), false);
		g_texture_cache->InvalidateVideoMem(g_gs_renderer->m_mem.GetOffset(t->m_TEX0.TBP0, 8, t->m_TEX0.PSM), GSVector4i(0, 0, 512, 448), false);
	}
};

namespace
{
	enum Pass : u32
	{
		P_DEPTH_SMALL,
		P_DEPTH_BLUR,
		P_DEPTH_OVER,
		P_FOCUS_OVER,
		P_LAST,
		P_TONE,
		P_GLOW_PICK,
		P_GLOW_BLUR,
		P_GLOW_ADD,
		P_HAZE_PUFF,
		P_HAZE,
		P_ZOOM_SMALL,
		P_ZOOM,
		P_ZOOM_ADD,
		P_SHOW,
		P_FAN, // from here on with the picture's depth
		P_FAN_ADD,
		P_FILL,
		P_FILL_ADD,
		P_MOVIE,
		P_COUNT
	};
	struct PassInfo
	{
		const char* macro;
		GSTexture::Format format; // what it draws to
		bool over, add;           // over the picture by its alpha, or added to it; the picture's alpha stays
	};
	constexpr PassInfo kPasses[P_COUNT] = {
		{"SCR_DEPTH_SMALL", GSTexture::Format::ColorHDR, false, false},
		{"SCR_DEPTH_BLUR", GSTexture::Format::ColorHDR, false, false},
		{"SCR_DEPTH_OVER", GSTexture::Format::Color, true, false},
		{"SCR_FOCUS_OVER", GSTexture::Format::Color, true, false},
		{"SCR_LAST", GSTexture::Format::Color, true, false},
		{"SCR_TONE", GSTexture::Format::Color, true, false},
		{"SCR_GLOW_PICK", GSTexture::Format::Color, false, false},
		{"SCR_GLOW_BLUR", GSTexture::Format::Color, false, false},
		{"SCR_GLOW_ADD", GSTexture::Format::Color, false, true},
		{"SCR_HAZE_PUFF", GSTexture::Format::Color, true, false},
		{"SCR_HAZE", GSTexture::Format::Color, true, false},
		{"SCR_ZOOM_SMALL", GSTexture::Format::Color, false, false},
		{"SCR_ZOOM", GSTexture::Format::Color, true, false},
		{"SCR_ZOOM_ADD", GSTexture::Format::Color, false, true},
		{"SCR_SHOW", GSTexture::Format::Color, false, false},
		{"SCR_FAN", GSTexture::Format::Color, true, false}, // the depth only tested
		{"SCR_FAN_ADD", GSTexture::Format::Color, false, true},
		{"SCR_FILL", GSTexture::Format::Color, true, false}, // only written
		{"SCR_FILL_ADD", GSTexture::Format::Color, false, true},
		{"SCR_MOVIE", GSTexture::Format::Color, false, false},
	};

	struct PC // native_screen.glsl's
	{
		float picture[4];
		float value[4];
		u32 taps[16];
	};
	static_assert(sizeof(PC) == 96);

	struct Image // a scratch image or a table, kept
	{
		GSTexture* tex = nullptr;
		std::vector<u32> content; // a table's, as uploaded
	};

	struct State
	{
		GSDeviceVK* dev = nullptr;
		bool failed = false;
		VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
		VkPipelineLayout layout = VK_NULL_HANDLE;
		VkPipeline pipes[P_COUNT] = {};
		Image small[3], glow[2], depth_table, tone_table;
		Image haze, zoom, movie; // the movie's frame: content
		std::vector<PC> puffs; // the haze's, until its last op
		u64 ran[16] = {}, skipped[16] = {}; // by kind; skipped: a target it needs was not there
	} s;

	VkFormat FormatOf(GSTexture::Format f)
	{
		return f == GSTexture::Format::ColorHDR ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
	}

	bool EnsureDevice(GSDeviceVK* dev)
	{
		if (s.dev == dev)
			return !s.failed;
		s.dev = dev;
		s.failed = true;
		const VkDevice vd = dev->GetDevice();
		const std::optional<std::string> source = GSDevice::ReadShaderSource("shaders/vulkan/native_screen.glsl");
		if (!source)
		{
			Console.Error("pcsx2gs: shaders/vulkan/native_screen.glsl missing: the screen effects stay the GS's");
			return false;
		}
		Vulkan::DescriptorSetLayoutBuilder dslb;
		dslb.SetPushFlag();
		for (u32 b = 0; b < 4; b++)
			dslb.AddBinding(b, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
		Vulkan::PipelineLayoutBuilder plb;
		if ((s.dsl = dslb.Create(vd)) == VK_NULL_HANDLE)
			return false;
		plb.AddPushConstants(VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PC));
		plb.AddDescriptorSet(s.dsl);
		if ((s.layout = plb.Create(vd)) == VK_NULL_HANDLE)
			return false;
		const VkShaderModule vs = g_vulkan_shader_cache->GetVertexShader("#version 460 core\n#define VERTEX_SHADER 1\n" + *source);
		const VkShaderModule fan = g_vulkan_shader_cache->GetVertexShader("#version 460 core\n#define FAN_VERTEX_SHADER 1\n" + *source);
		const VkShaderModule square = g_vulkan_shader_cache->GetVertexShader("#version 460 core\n#define SQUARE_VERTEX_SHADER 1\n" + *source);
		const VkShaderModule zoom = g_vulkan_shader_cache->GetVertexShader("#version 460 core\n#define ZOOM_VERTEX_SHADER 1\n" + *source);
		const VkShaderModule picture_fan = g_vulkan_shader_cache->GetVertexShader("#version 460 core\n#define PICTURE_FAN_VERTEX_SHADER 1\n" + *source);
		const VkShaderModule fill = g_vulkan_shader_cache->GetVertexShader("#version 460 core\n#define VERTEX_SHADER 1\n#define FILL 1\n" + *source);
		bool good = vs != VK_NULL_HANDLE && fan != VK_NULL_HANDLE && square != VK_NULL_HANDLE && zoom != VK_NULL_HANDLE && picture_fan != VK_NULL_HANDLE && fill != VK_NULL_HANDLE;
		for (u32 i = 0; i < P_COUNT && good; i++)
		{
			const PassInfo& p = kPasses[i];
			const VkShaderModule fs =
				g_vulkan_shader_cache->GetFragmentShader(std::string("#version 460 core\n#define ") + p.macro + " 1\n" + *source);
			if (fs != VK_NULL_HANDLE)
			{
				Vulkan::GraphicsPipelineBuilder gpb;
				gpb.SetPipelineLayout(s.layout);
				gpb.SetRenderPass(dev->GetRenderPass(FormatOf(p.format), i >= P_FAN ? dev->LookupNativeFormat(GSTexture::Format::DepthStencil) : VK_FORMAT_UNDEFINED), 0);
				gpb.SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
				gpb.SetRasterizationState(VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE);
				gpb.SetDynamicViewportAndScissorState();
				if (i >= P_FAN)
					gpb.SetDepthState(true, i >= P_FILL, i < P_FILL ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_ALWAYS);
				else
					gpb.SetNoDepthTestState();
				gpb.SetVertexShader(i == P_HAZE_PUFF ? fan : i == P_HAZE ? square : i >= P_FILL ? fill : i >= P_FAN ? picture_fan : i == P_ZOOM || i == P_ZOOM_ADD ? zoom : vs);
				gpb.SetFragmentShader(fs);
				constexpr VkColorComponentFlags rgb = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
				gpb.SetBlendAttachment(0, p.over || p.add, p.over ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_ONE,
					p.over ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE,
					VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, p.over || p.add ? rgb : rgb | VK_COLOR_COMPONENT_A_BIT);
				s.pipes[i] = gpb.Create(vd, g_vulkan_shader_cache->GetPipelineCache(true));
				vkDestroyShaderModule(vd, fs, nullptr);
			}
			good = s.pipes[i] != VK_NULL_HANDLE;
		}
		for (const VkShaderModule m : {vs, fan, square, zoom, picture_fan, fill})
			if (m != VK_NULL_HANDLE)
				vkDestroyShaderModule(vd, m, nullptr);
		if (!good)
			Console.Error("pcsx2gs: the screen effects' shaders failed: they stay the GS's");
		s.failed = !good;
		return good;
	}

	GSTexture* Scratch(Image& image, int w, int h, GSTexture::Format format)
	{
		if (!image.tex)
			image.tex = g_gs_device->CreateRenderTarget(w, h, format, false);
		return image.tex;
	}

	// A 256 x 1 table of RGBA8, uploaded when it changes (a room keeps its own).
	GSTexture* Table(Image& image, const u32* table)
	{
		if (!image.tex)
			image.tex = g_gs_device->CreateTexture(256, 1, 1, GSTexture::Format::Color);
		else if (image.content.size() == 256 && std::memcmp(image.content.data(), table, 1024) == 0)
			return image.tex;
		if (image.tex && image.tex->Update(GSVector4i(0, 0, 256, 1), table, 1024))
			image.content.assign(table, table + 256);
		return image.tex;
	}

	// Fills 0, 0 - w, h of dst, or area of it; or draws count shapes over it.
	void Draw(Pass pass, GSTexture* dst, int w, int h, GSTexture* a, GSTexture* b, GSTexture* table, const PC& pc, GSTexture* c = nullptr,
		const GSVector4i* part = nullptr, size_t count = 0, GSTexture* depth = nullptr)
	{
		GSDeviceVK* const dev = s.dev;
		GSTextureVK* const to = static_cast<GSTextureVK*>(dst);
		a = a ? a : Scratch(s.glow[0], 128, 112, GSTexture::Format::Color); // a pass that reads nothing
		if (!a)
			return;
		GSTextureVK* in[4] = {static_cast<GSTextureVK*>(a), static_cast<GSTextureVK*>(b ? b : a), static_cast<GSTextureVK*>(table ? table : a),
			static_cast<GSTextureVK*>(c ? c : a)};
		dev->EndRenderPass();
		for (GSTextureVK* t : in)
		{
			t->CommitClear();
			if (t->GetLayout() != GSTextureVK::Layout::ShaderReadOnly)
				t->TransitionToLayout(GSTextureVK::Layout::ShaderReadOnly);
		}
		const bool keeps = kPasses[pass].over || kPasses[pass].add;
		if (keeps)
			to->CommitClear();
		const GSVector4i area = part ? *part : GSVector4i(0, 0, w, h);
		GSTextureVK* const ds = static_cast<GSTextureVK*>(depth);
		if (ds)
			ds->CommitClear();
		dev->OMSetRenderTargets(to, ds, area);
		to->SetState(GSTexture::State::Dirty);
		dev->BeginRenderPass(dev->GetRenderPass(to->GetVkFormat(), ds ? ds->GetVkFormat() : VK_FORMAT_UNDEFINED,
								 keeps ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE),
			GSVector4i::loadh(to->GetSize()), kPasses[pass].macro); // the [gpu-pass] log's "by SCR_GLOW_PICK"
		const VkCommandBuffer cmd = dev->GetCurrentCommandBuffer();
		const VkViewport vp = {0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f};
		const VkRect2D sc = {{area.x, area.y}, {static_cast<u32>(area.width()), static_cast<u32>(area.height())}};
		vkCmdSetViewport(cmd, 0, 1, &vp);
		vkCmdSetScissor(cmd, 0, 1, &sc);
		Vulkan::DescriptorSetUpdateBuilder dsub;
		for (u32 i = 0; i < 4; i++)
			dsub.AddCombinedImageSamplerDescriptorWrite(VK_NULL_HANDLE, i, in[i]->GetView(), dev->GetLinearSampler());
		dsub.PushUpdate(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, s.dsl, 0);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipes[pass]);
		for (const PC* p = &pc; p == &pc || p < &pc + count; p++)
		{
			vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(*p), p);
			vkCmdDraw(cmd, !count ? 3 : pass == P_HAZE ? 6 : 12, 1, 0, 0);
			dev->NoteUtilityDraw();
		}
		dev->EndRenderPass();
		const u64 fence = dev->GetCurrentFenceCounter();
		for (GSTextureVK* t : in)
			t->SetUseFenceCounter(fence);
		to->SetUseFenceCounter(fence);
		if (ds)
			ds->SetUseFenceCounter(fence);
		dev->InvalidateCachedState();
	}
}

// The PS2's half-size copy of the picture, centred.
static GSTexture* SmallCopy(GSTexture* rt, PC pc)
{
	GSTexture* const to = Scratch(s.zoom, 256, 224, GSTexture::Format::Color);
	pc.picture[2] = 1.0f / static_cast<float>(rt->GetWidth());
	pc.picture[3] = 1.0f / static_cast<float>(rt->GetHeight());
	if (to)
		Draw(P_ZOOM_SMALL, to, 256, 224, rt, nullptr, nullptr, pc);
	return to;
}

void pcsx2gs::screen::Prepare(GSDeviceVK* dev)
{
	EnsureDevice(dev);
}

bool pcsx2gs::screen::Ready()
{
	return s.dev && !s.failed;
}

// The finished picture to the shown one; the new picture's start; a plain rectangle. False: a target isn't there as it has to be.
static bool BetweenFrames(const Pcsx2GsScreenOp& op)
{
	using Targets = pcsx2gs::screen::Targets;
	GSTextureCache::Target* const picture = Targets::Whole(GSTextureCache::RenderTarget, 0x70);
	if (!picture || !EnsureDevice(static_cast<GSDeviceVK*>(g_gs_device.get())))
		return false;
	if (op.kind == PCSX2GS_SCREEN_FILL)
	{
		GSTextureCache::Target* const depth = Targets::Whole(GSTextureCache::DepthStencil, 0xF8);
		if (!depth || depth->m_scale != picture->m_scale || depth->m_texture->GetSize() != picture->m_texture->GetSize())
			return false;
		const u32* const at = op.table + PCSX2GS_SCREEN_FILL_AT;
		const auto edge = [&](u32 v) { return static_cast<int>(std::ceil(static_cast<float>(v & 0xFFFFu) / 16.0f * picture->m_scale)); };
		const GSVector4i area(edge(at[0]), edge(at[0] >> 16), edge(at[1]), edge(at[1] >> 16));
		GSState::s_n++;
		if (area.rempty())
			return true;
		PC pc = {};
		for (u32 i = 0; i < 4; i++)
			pc.value[i] = static_cast<float>((op.value >> (8 * i)) & 0xFF) / (i < 3 ? 255.0f : 128.0f);
		pc.picture[0] = static_cast<float>(at[2]) * 0x1p-32f;
		Draw((op.pad & 1u) ? P_FILL_ADD : P_FILL, picture->m_texture, picture->m_texture->GetWidth(), picture->m_texture->GetHeight(), nullptr, nullptr,
			nullptr, pc, nullptr, &area, 0, depth->m_texture);
		Targets::Drawn(picture);
		Targets::Drawn(depth);
		return true;
	}
	if (op.kind == PCSX2GS_SCREEN_CLEAR)
	{
		GSTextureCache::Target* const depth = Targets::Whole(GSTextureCache::DepthStencil, 0xF8);
		const u32 alpha = op.value >> 24;
		if (!depth || alpha > 0x80)
			return false;
		// as GSRendererHW::TryTargetClear
		g_gs_device->ClearRenderTarget(picture->m_texture, (op.value & 0xFFFFFFu) | std::min(alpha * 2u, 255u) << 24);
		picture->m_rt_alpha_scale = true;
		picture->m_alpha_min = picture->m_alpha_max = static_cast<int>(alpha);
		picture->m_alpha_range = false;
		g_gs_device->ClearDepth(depth->m_texture, 0.0f);
		depth->m_alpha_min = depth->m_alpha_max = 0;
		GSState::s_n++;
		Targets::Drawn(picture);
		Targets::Drawn(depth);
		return true;
	}
	GSTextureCache::Target* const shown = Targets::Whole(GSTextureCache::RenderTarget, 0);
	if (!shown || shown->m_scale != picture->m_scale || shown->m_texture->GetFormat() != picture->m_texture->GetFormat())
		return false;
	const int w = static_cast<int>(512.0f * picture->m_scale), h = static_cast<int>(448.0f * picture->m_scale);
	if (std::min(shown->m_texture->GetWidth(), picture->m_texture->GetWidth()) < w || std::min(shown->m_texture->GetHeight(), picture->m_texture->GetHeight()) < h)
		return false;
	if (op.value == 0x80)
		g_gs_device->CopyRect(picture->m_texture, shown->m_texture, GSVector4i(0, 0, w, h), 0, 0);
	else
	{
		PC pc = {};
		pc.picture[0] = static_cast<float>(w);
		pc.picture[1] = static_cast<float>(h);
		pc.value[0] = static_cast<float>(op.value) / 128.0f;
		pc.value[1] = static_cast<float>((128 - op.value) / 2) / 128.0f;
		pc.value[2] = picture->m_scale;
		const GSVector4i all(0, 0, w, h);
		Draw(P_SHOW, shown->m_texture, w, h, picture->m_texture, nullptr, nullptr, pc, nullptr, &all);
	}
	shown->m_rt_alpha_scale = picture->m_rt_alpha_scale;
	shown->m_alpha_min = picture->m_alpha_min;
	shown->m_alpha_max = picture->m_alpha_max;
	shown->m_alpha_range = picture->m_alpha_range;
	shown->m_valid_rgb = shown->m_valid_alpha_low = shown->m_valid_alpha_high = true;
	picture->m_age = 0;
	GSState::s_n++; // (a vsync with no draw before it isn't shown)
	Targets::Drawn(shown);
	return true;
}

static void Effect(const Pcsx2GsScreenOp& op)
{
	const u32 kind = op.kind & 15u;
	const bool last_picture = op.kind == PCSX2GS_SCREEN_LAST_PICTURE || (op.kind == PCSX2GS_SCREEN_FAN && (op.value & 1u)) || (op.kind == PCSX2GS_SCREEN_ZOOM && (op.count & 1u));
	if (op.kind == PCSX2GS_SCREEN_DEPTH_BLUR && !pcsx2gs::g_drawDof.load(std::memory_order_relaxed))
		return;
	GSTextureCache::Target* const picture = pcsx2gs::screen::Targets::At(GSTextureCache::RenderTarget, 0x70);
	GSTextureCache::Target* const other = op.kind == PCSX2GS_SCREEN_DEPTH_BLUR    ? pcsx2gs::screen::Targets::At(GSTextureCache::DepthStencil, 0xF8) :
										  last_picture                          ? pcsx2gs::screen::Targets::At(GSTextureCache::RenderTarget, 0) :
																					 nullptr;
	const bool pair = op.kind == PCSX2GS_SCREEN_DEPTH_BLUR || last_picture;
	if (!picture || (pair && (!other || other->m_scale != picture->m_scale)) || !EnsureDevice(static_cast<GSDeviceVK*>(g_gs_device.get())))
	{
		s.skipped[kind]++;
		return;
	}
	GSTexture* const rt = picture->m_texture;
	const int w = std::min(static_cast<int>(512.0f * picture->m_scale), rt->GetWidth());
	const int h = std::min(static_cast<int>(448.0f * picture->m_scale), rt->GetHeight());
	PC pc = {};
	pc.picture[0] = static_cast<float>(w);
	pc.picture[1] = static_cast<float>(h);
	bool drawn = true; // on the picture
	switch (op.kind)
	{
		case PCSX2GS_SCREEN_DEPTH_BLUR:
		{
			GSTexture* const a = Scratch(s.small[0], 256, 256, GSTexture::Format::ColorHDR);
			GSTexture* const b = Scratch(s.small[1], 256, 256, GSTexture::Format::ColorHDR);
			GSTexture* const table = Table(s.depth_table, op.table);
			// the last step with a share: 223, or a cutscene's focus distance (what is nearer is blurred)
			int last = 223;
			while (last >= 0 && op.table[last] == 0)
				last--;
			GSTexture* const front = last < 223 ? Scratch(s.small[2], 256, 256, GSTexture::Format::ColorHDR) : b;
			if (last < 0 || !a || !b || !table || !front)
				return;
			pc.value[0] = static_cast<float>(last);
			Draw(P_DEPTH_SMALL, a, 256, 256, rt, other->m_texture, table, pc);
			Draw(P_DEPTH_BLUR, b, 256, 256, a, nullptr, nullptr, pc);
			if (last == 223)
			{
				Draw(P_DEPTH_OVER, rt, w, h, b, nullptr, nullptr, pc);
				break;
			}
			pc.value[1] = 1.0f;
			Draw(P_DEPTH_SMALL, a, 256, 256, rt, other->m_texture, table, pc);
			Draw(P_DEPTH_BLUR, front, 256, 256, a, nullptr, nullptr, pc);
			Draw(P_FOCUS_OVER, rt, w, h, front, other->m_texture, table, pc, b);
			break;
		}
		case PCSX2GS_SCREEN_LAST_PICTURE:
			pc.picture[2] = 1.0f / static_cast<float>(other->m_texture->GetWidth());
			pc.picture[3] = 1.0f / static_cast<float>(other->m_texture->GetHeight());
			pc.value[0] = static_cast<float>(op.value) / 128.0f;
			Draw(P_LAST, rt, w, h, other->m_texture, nullptr, nullptr, pc);
			break;
		case PCSX2GS_SCREEN_TONE:
		{
			GSTexture* const table = Table(s.tone_table, op.table);
			GSTexture* const copy = g_gs_device->CreateRenderTarget(rt->GetWidth(), rt->GetHeight(), rt->GetFormat(), false);
			if (!table || !copy)
				return;
			g_gs_device->CopyRect(rt, copy, GSVector4i(0, 0, w, h), 0, 0);
			Draw(P_TONE, rt, w, h, copy, nullptr, table, pc);
			g_gs_device->Recycle(copy);
			break;
		}
		case PCSX2GS_SCREEN_GLOW_PICK:
			if (GSTexture* const to = Scratch(s.glow[0], 128, 112, GSTexture::Format::Color))
			{
				pc.value[0] = picture->m_rt_alpha_scale ? 128.0f : 255.0f;
				pc.value[1] = static_cast<float>(op.value);
				Draw(P_GLOW_PICK, to, 128, 112, rt, nullptr, nullptr, pc);
			}
			drawn = false;
			break;
		case PCSX2GS_SCREEN_GLOW_BLUR_X:
		case PCSX2GS_SCREEN_GLOW_BLUR_Y:
			if (GSTexture* const to = Scratch(s.glow[1], 128, 112, GSTexture::Format::Color); to && s.glow[0].tex)
			{
				const u32 count = std::min(op.count, 32u);
				pc.value[op.kind == PCSX2GS_SCREEN_GLOW_BLUR_X ? 0 : 1] = 1.0f;
				pc.value[2] = static_cast<float>(count);
				for (u32 i = 0; i < count; i++)
					pc.taps[i >> 1] |= (op.table[i] & 0xFFFFu) << ((i & 1) * 16);
				Draw(P_GLOW_BLUR, to, 128, 112, s.glow[0].tex, nullptr, nullptr, pc);
				std::swap(s.glow[0].tex, s.glow[1].tex);
			}
			drawn = false;
			break;
		case PCSX2GS_SCREEN_GLOW_ADD:
			if (!s.glow[0].tex)
				return;
			for (u32 i = 0; i < 3; i++)
				pc.value[i] = static_cast<float>((op.value >> (8 * i)) & 0xFF) / 128.0f;
			Draw(P_GLOW_ADD, rt, w, h, s.glow[0].tex, nullptr, nullptr, pc);
			break;
		case PCSX2GS_SCREEN_HAZE:
		{
			for (u32 i = 0; i < std::min(op.count, 42u); i++)
			{
				const auto at = [&](u32 word, u32 half) { return static_cast<float>(static_cast<s16>(op.table[i * 6 + word] >> (half * 16))) / 16.0f; };
				PC& puff = s.puffs.emplace_back();
				puff = {};
				puff.value[0] = at(0, 0);
				puff.value[1] = at(0, 1);
				puff.value[2] = static_cast<float>(op.table[i * 6 + 5]) / 128.0f;
				for (u32 v = 0; v < 8; v++)
				{
					const float c = at(1 + v / 2, v & 1);
					std::memcpy(&puff.taps[v], &c, 4);
				}
			}
			if (op.value)
				return;
			const std::vector<PC> puffs = std::move(s.puffs);
			s.puffs.clear();
			float left = 512.0f, top = 448.0f, right = 0.0f, bottom = 0.0f;
			for (const PC& puff : puffs)
				for (u32 v = 0; v < 8; v += 2)
				{
					float x, y;
					std::memcpy(&x, &puff.taps[v], 4);
					std::memcpy(&y, &puff.taps[v + 1], 4);
					left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
				}
			const float scale = picture->m_scale, reach = 9.0f; // how far a pixel may come from
			const GSVector4i all(0, 0, w, h);
			const GSVector4i area = GSVector4i(static_cast<int>(left * scale), static_cast<int>(top * scale), static_cast<int>(right * scale) + 1,
				static_cast<int>(bottom * scale) + 1).rintersect(all);
			const GSVector4i source = GSVector4i(area.x - static_cast<int>(reach * scale), area.y - static_cast<int>(reach * scale),
				area.z + static_cast<int>(reach * scale), area.w + static_cast<int>(reach * scale)).rintersect(all);
			GSTexture* const strength = Scratch(s.haze, 256, 224, GSTexture::Format::Color);
			if (puffs.empty() || area.rempty() || !strength)
				return;
			GSTexture* const copy = g_gs_device->CreateRenderTarget(rt->GetWidth(), rt->GetHeight(), rt->GetFormat(), false);
			if (!copy)
				return;
			g_gs_device->ClearRenderTarget(strength, 0);
			Draw(P_HAZE_PUFF, strength, 256, 224, rt, nullptr, nullptr, puffs[0], nullptr, nullptr, puffs.size());
			g_gs_device->CopyRect(rt, copy, source, source.x, source.y);
			pc.picture[2] = 1.0f / static_cast<float>(copy->GetWidth());
			pc.picture[3] = 1.0f / static_cast<float>(copy->GetHeight());
			// San Andreas' 180 squares (gta-reversed, CPostEffects::HeatHazeFX): each rises 300 to 450 pixels a second, then starts again
			// below at another place; here each with a turn of its own, as God Hand's puffs have
			const float time = static_cast<float>(g_perfmon.GetFrame() % 60000) / 59.94f, bend = static_cast<float>(op.pad) / 65536.0f;
			std::vector<PC> squares;
			for (u32 i = 0; i < 180; i++)
			{
				const auto random = [i](u32 round, u32 what) {
					u32 v = (i * 4u + what) * 0x9E3779B1u ^ round * 0x85EBCA77u;
					v = (v ^ v >> 15) * 0x2C1B3C6Du;
					v = (v ^ v >> 12) * 0x297A2D39u;
					return static_cast<float>((v ^ v >> 15) >> 8) / 16777216.0f;
				};
				const float way = time * (300.0f + 150.0f * random(0, 0)) / 498.0f + random(0, 1), round = std::floor(way);
				const float x = 512.0f * random(static_cast<u32>(round), 2), y = 473.0f - 498.0f * (way - round);
				const float turn = 6.2831853f * random(static_cast<u32>(round), 3);
				if (x < left - 20.0f || x > right + 20.0f || y < top - 25.0f || y > bottom + 25.0f)
					continue;
				PC& square = squares.emplace_back(pc);
				square.value[0] = x;
				square.value[1] = y;
				square.value[2] = bend * std::cos(turn);
				square.value[3] = bend * std::sin(turn);
			}
			if (!squares.empty())
				Draw(P_HAZE, rt, w, h, copy, strength, nullptr, squares[0], nullptr, &area, squares.size());
			g_gs_device->Recycle(copy);
			break;
		}
		case PCSX2GS_SCREEN_FAN:
		{
			GSTextureCache::Target* const depth = pcsx2gs::screen::Targets::At(GSTextureCache::DepthStencil, 0xF8);
			if (!depth || depth->m_scale != picture->m_scale || depth->m_texture->GetSize() != rt->GetSize() || op.count == 0)
			{
				s.skipped[kind]++;
				return;
			}
			GSTexture* const from = last_picture ? other->m_texture : SmallCopy(rt, pc);
			if (!from)
				return;
			pc.picture[2] = last_picture ? static_cast<float>(w) / static_cast<float>(from->GetWidth()) : 1.0f;
			pc.picture[3] = last_picture ? static_cast<float>(h) / static_cast<float>(from->GetHeight()) : 1.0f;
			std::vector<PC> fans(std::min(op.count, 256u / PCSX2GS_SCREEN_FAN_WORDS), pc);
			for (size_t f = 0; f < fans.size(); f++)
				std::memcpy(fans[f].taps, op.table + f * PCSX2GS_SCREEN_FAN_WORDS, PCSX2GS_SCREEN_FAN_WORDS * 4);
			Draw((op.value & 2u) ? P_FAN_ADD : P_FAN, rt, w, h, from, nullptr, nullptr, fans[0], nullptr, nullptr, fans.size(), depth->m_texture);
			break;
		}
		case PCSX2GS_SCREEN_ZOOM:
		{
			GSTexture* const from = last_picture ? other->m_texture : SmallCopy(rt, pc);
			if (!from)
				return;
			// the source's share of its texture
			pc.picture[2] = last_picture ? static_cast<float>(w) / static_cast<float>(from->GetWidth()) : 1.0f;
			pc.picture[3] = last_picture ? static_cast<float>(h) / static_cast<float>(from->GetHeight()) : 1.0f;
			for (u32 i = 0; i < 4; i++)
				pc.value[i] = static_cast<float>((op.value >> (8 * i)) & 0xFF) / 128.0f;
			const float point[2] = {static_cast<float>(op.table[0] & 0xFFFFu) / 16.0f, static_cast<float>(op.table[0] >> 16) / 16.0f};
			std::memcpy(pc.taps, point, 8);
			pc.taps[2] = op.table[1];
			Draw((op.count & 2u) ? P_ZOOM_ADD : P_ZOOM, rt, w, h, from, nullptr, nullptr, pc, nullptr, nullptr, 1);
			break;
		}
		default:
			return;
	}
	s.ran[kind]++;
	if (drawn) // textures the cache made of the picture
		g_texture_cache->InvalidateVideoMem(g_gs_renderer->m_mem.GetOffset(0xE00, 8, PSMCT32), GSVector4i(0, 0, 512, 448), false);
}

bool pcsx2gs::screen::Run(const Pcsx2GsScreenOp& op)
{
	if (op.kind == PCSX2GS_SCREEN_SHOW || op.kind == PCSX2GS_SCREEN_CLEAR || op.kind == PCSX2GS_SCREEN_FILL)
	{
		const bool ran = BetweenFrames(op);
		(ran ? s.ran : s.skipped)[op.kind]++;
		return ran;
	}
	Effect(op);
	return true;
}

// A movie's frame (cMovie: 512 or 640 x 448), over the whole picture.
void pcsx2gs::screen::Movie(const Pcsx2GsScreenOp& op, const uint8_t* pixels, size_t size)
{
	const u32 w = op.value & 0xFFFFu, h = op.value >> 16, first = op.count & 0xFFFFu, columns = op.count >> 16;
	if (w == 0 || h == 0 || (w & 15) != 0 || w > 1024 || h > 1024 || (first + columns) * 16 > w || size < static_cast<size_t>(columns) * h * 64)
		return;
	s.movie.content.resize(static_cast<size_t>(w) * h);
	for (u32 c = 0; c < columns; c++)
		for (u32 y = 0; y < h; y++, pixels += 64)
			std::memcpy(&s.movie.content[static_cast<size_t>(y) * w + (first + c) * 16], pixels, 64);
	if (!(op.pad >> 31))
		return;
	g_gs_renderer->Flush(GSState::GSFlushReason::UNKNOWN); // after everything the GS has pending
	GSTextureCache::Target* const picture = Targets::At(GSTextureCache::RenderTarget, 0x70);
	GSTextureCache::Target* const depth = Targets::At(GSTextureCache::DepthStencil, 0xF8);
	if (!picture || !depth || depth->m_texture->GetSize() != picture->m_texture->GetSize() || !EnsureDevice(static_cast<GSDeviceVK*>(g_gs_device.get())))
	{
		s.skipped[op.kind]++;
		return;
	}
	if (s.movie.tex && s.movie.tex->GetSize() != GSVector2i(static_cast<int>(w), static_cast<int>(h)))
	{
		g_gs_device->Recycle(s.movie.tex);
		s.movie.tex = nullptr;
	}
	if (!s.movie.tex)
		s.movie.tex = g_gs_device->CreateTexture(static_cast<int>(w), static_cast<int>(h), 1, GSTexture::Format::Color);
	if (!s.movie.tex || !s.movie.tex->Update(GSVector4i(0, 0, static_cast<int>(w), static_cast<int>(h)), s.movie.content.data(), static_cast<int>(w * 4)))
		return;
	GSTexture* const rt = picture->m_texture;
	PC pc = {};
	pc.picture[0] = static_cast<float>(op.pad & 0xFFFFu) * 0x1p-32f;
	// its shape (ps2_native_screen.h kScreenMovie): the share of its rows shown, of the picture's width used
	const float shape = static_cast<float>((op.pad >> 16) & 0x7FFFu) / 0x7FFF, rows = std::max(shape, 0.75f), across = std::min(shape / 0.75f, 1.0f);
	pc.value[0] = static_cast<float>(w) / (512.0f * picture->m_scale * across);
	pc.value[1] = static_cast<float>(h) * rows / (448.0f * picture->m_scale);
	pc.value[2] = 1.0f / static_cast<float>(w);
	pc.value[3] = 1.0f / static_cast<float>(h);
	pc.picture[2] = static_cast<float>(w) * 0.5f * (1.0f - 1.0f / across);
	pc.picture[3] = static_cast<float>(h) * 0.5f * (1.0f - rows);
	Draw(P_MOVIE, rt, rt->GetWidth(), rt->GetHeight(), s.movie.tex, nullptr, nullptr, pc, nullptr, nullptr, 0, depth->m_texture);
	picture->m_rt_alpha_scale = true; // its alpha: 0x80 all over
	picture->m_alpha_min = picture->m_alpha_max = 0x80;
	picture->m_alpha_range = false;
	GSState::s_n++;
	Targets::Drawn(picture);
	Targets::Drawn(depth);
	s.ran[op.kind]++;
}

std::string pcsx2gs::screen::Report()
{
	static constexpr const char* names[] = {"", "depth blur", "last picture", "tone", "glow pick", "glow blur x", "glow blur y", "glow add", "haze", "zoom", "shown", "clear", "fans", "rectangles", "movie frames"};
	std::string text = "screen effects (passes of our own; skipped: no target, shown, clear and rectangles by the GS then):";
	for (u32 i = 1; i < std::size(names); i++)
		text += std::string(i > 1 ? ", " : " ") + names[i] + " " + std::to_string(s.ran[i]) + (s.skipped[i] ? " (skipped " + std::to_string(s.skipped[i]) + ")" : "");
	return text + "\n";
}

void pcsx2gs::screen::ReleaseDevice(GSDeviceVK* dev, bool gpu_idle)
{
	if (dev != s.dev || !dev)
		return;
	if (!gpu_idle)
	{
		for (Image* image : {&s.small[0], &s.small[1], &s.small[2], &s.haze, &s.zoom, &s.movie, &s.glow[0], &s.glow[1], &s.depth_table, &s.tone_table})
		{
			if (image->tex)
				dev->Recycle(image->tex);
			*image = Image{};
		}
		return;
	}
	const VkDevice vd = dev->GetDevice();
	for (VkPipeline& p : s.pipes)
	{
		if (p != VK_NULL_HANDLE)
			vkDestroyPipeline(vd, p, nullptr);
		p = VK_NULL_HANDLE;
	}
	if (s.layout != VK_NULL_HANDLE)
		vkDestroyPipelineLayout(vd, s.layout, nullptr);
	if (s.dsl != VK_NULL_HANDLE)
		vkDestroyDescriptorSetLayout(vd, s.dsl, nullptr);
	s.layout = VK_NULL_HANDLE;
	s.dsl = VK_NULL_HANDLE;
	s.dev = nullptr;
	s.failed = false;
}

void pcsx2gs::screen::NoteTargets()
{
	if (g_texture_cache && g_gs_device)
		Targets::Note();
}

std::string pcsx2gs::screen::TargetsReport()
{
	std::string s;
	char line[256];
	for (const Targets::Seen& x : Targets::Seens())
	{
		if (x.type == 9)
			std::snprintf(line, sizeof(line), "probe (step 3): the output %dx%d at %llu vsyncs\n", x.tw, x.th, static_cast<unsigned long long>(x.vsyncs));
		else
			std::snprintf(line, sizeof(line), "probe (step 3): %s TBP0 0x%x TBW %u PSM 0x%x: unscaled up to %dx%d, texture up to %dx%d, scale %.2f, at %llu vsyncs\n",
				x.type ? "depth" : "colour", x.tbp0, x.tbw, x.psm, x.uw, x.uh, x.tw, x.th, x.scale, static_cast<unsigned long long>(x.vsyncs));
		s += line;
	}
	return s;
}
