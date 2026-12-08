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
		Image haze, noise;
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
		bool good = vs != VK_NULL_HANDLE && fan != VK_NULL_HANDLE;
		for (u32 i = 0; i < P_COUNT && good; i++)
		{
			const PassInfo& p = kPasses[i];
			const VkShaderModule fs =
				g_vulkan_shader_cache->GetFragmentShader(std::string("#version 460 core\n#define ") + p.macro + " 1\n" + *source);
			if (fs != VK_NULL_HANDLE)
			{
				Vulkan::GraphicsPipelineBuilder gpb;
				gpb.SetPipelineLayout(s.layout);
				gpb.SetRenderPass(dev->GetRenderPass(FormatOf(p.format), VK_FORMAT_UNDEFINED), 0);
				gpb.SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
				gpb.SetRasterizationState(VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, VK_FRONT_FACE_CLOCKWISE);
				gpb.SetDynamicViewportAndScissorState();
				gpb.SetNoDepthTestState();
				gpb.SetVertexShader(i == P_HAZE_PUFF ? fan : vs);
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
		for (const VkShaderModule m : {vs, fan})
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

	// The haze's noise: a 64 x 64 tile of soft blobs (about 4 across), two directions, made of random whole waves so it repeats;
	// its first row and column again behind the last.
	GSTexture* Noise()
	{
		if (!s.noise.tex && (s.noise.tex = g_gs_device->CreateTexture(65, 65, 1, GSTexture::Format::Color)))
		{
			u32 seed = 12345;
			const auto random = [&] { return static_cast<float>((seed = seed * 1103515245u + 12345u) >> 16 & 0x7FFF) / 32768.0f; };
			std::vector<float> sum[2] = {std::vector<float>(64 * 64), std::vector<float>(64 * 64)};
			float most = 0.0f;
			for (std::vector<float>& field : sum)
				for (int fy = -5; fy <= 5; fy++)
					for (int fx = 0; fx <= 5; fx++)
					{
						const float length = std::sqrt(static_cast<float>(fx * fx + fy * fy));
						const float weight = (0.5f + random()) * std::exp(-(length - 2.4f) * (length - 2.4f)), phase = random() * 6.2831853f;
						if (length > 0.5f)
							for (int i = 0; i < 64 * 64; i++)
								field[i] += weight * std::cos(static_cast<float>(fx * (i & 63) + fy * (i >> 6)) * (6.2831853f / 64.0f) + phase);
					}
			for (const std::vector<float>& field : sum)
				for (const float f : field)
					most = std::max(most, std::abs(f));
			std::vector<u32> texels(65 * 65);
			for (int i = 0; i < 65 * 65; i++)
			{
				const int from = (i / 65 & 63) * 64 + (i % 65 & 63);
				texels[i] = static_cast<u32>(127.5f + 127.0f * sum[0][from] / most) | static_cast<u32>(127.5f + 127.0f * sum[1][from] / most) << 8;
			}
			s.noise.tex->Update(GSVector4i(0, 0, 65, 65), texels.data(), 65 * 4);
		}
		return s.noise.tex;
	}

	// Fills 0, 0 - w, h of dst, or area of it; or draws count fans over it.
	void Draw(Pass pass, GSTexture* dst, int w, int h, GSTexture* a, GSTexture* b, GSTexture* table, const PC& pc, GSTexture* c = nullptr,
		const GSVector4i* part = nullptr, size_t count = 0)
	{
		GSDeviceVK* const dev = s.dev;
		GSTextureVK* const to = static_cast<GSTextureVK*>(dst);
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
		dev->OMSetRenderTargets(to, nullptr, area);
		to->SetState(GSTexture::State::Dirty);
		dev->BeginRenderPass(dev->GetRenderPass(to->GetVkFormat(), VK_FORMAT_UNDEFINED,
								 keeps ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE),
			GSVector4i::loadh(to->GetSize()));
		const VkCommandBuffer cmd = dev->GetCurrentCommandBuffer();
		const VkViewport vp = {0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f};
		const VkRect2D sc = {{area.x, area.y}, {static_cast<u32>(area.width()), static_cast<u32>(area.height())}};
		vkCmdSetViewport(cmd, 0, 1, &vp);
		vkCmdSetScissor(cmd, 0, 1, &sc);
		Vulkan::DescriptorSetUpdateBuilder dsub;
		for (u32 i = 0; i < 4; i++)
			dsub.AddCombinedImageSamplerDescriptorWrite(VK_NULL_HANDLE, i, in[i]->GetView(), dev->GetLinearSampler());
		dsub.PushUpdate(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0);
		vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipes[pass]);
		for (const PC* p = &pc; p == &pc || p < &pc + count; p++)
		{
			vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(*p), p);
			vkCmdDraw(cmd, count ? 12 : 3, 1, 0, 0);
		}
		dev->EndRenderPass();
		const u64 fence = dev->GetCurrentFenceCounter();
		for (GSTextureVK* t : in)
			t->SetUseFenceCounter(fence);
		to->SetUseFenceCounter(fence);
		dev->InvalidateCachedState();
	}
}

void pcsx2gs::screen::Prepare(GSDeviceVK* dev)
{
	EnsureDevice(dev);
}

bool pcsx2gs::screen::Ready()
{
	return s.dev && !s.failed;
}

void pcsx2gs::screen::Run(const Pcsx2GsScreenOp& op)
{
	const u32 kind = op.kind & 15u;
	if (op.kind == PCSX2GS_SCREEN_DEPTH_BLUR && !pcsx2gs::g_drawDof.load(std::memory_order_relaxed))
		return;
	GSTextureCache::Target* const picture = Targets::At(GSTextureCache::RenderTarget, 0x70);
	GSTextureCache::Target* const other = op.kind == PCSX2GS_SCREEN_DEPTH_BLUR    ? Targets::At(GSTextureCache::DepthStencil, 0xF8) :
										  op.kind == PCSX2GS_SCREEN_LAST_PICTURE ? Targets::At(GSTextureCache::RenderTarget, 0) :
																					 nullptr;
	const bool pair = op.kind == PCSX2GS_SCREEN_DEPTH_BLUR || op.kind == PCSX2GS_SCREEN_LAST_PICTURE;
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
			pc.value[0] = static_cast<float>(g_perfmon.GetFrame() % 60000) / 59.94f;
			pc.picture[2] = 1.0f / static_cast<float>(copy->GetWidth());
			pc.picture[3] = 1.0f / static_cast<float>(copy->GetHeight());
			// a blob's size, its rise and drift a second, how far it shifts at most; after Wind Waker (San Andreas', a faster shimmer:
			// 46 190 12 2.6, 70 110 -20 2.4, 26 240 0 1)
			constexpr float layers[12] = {60.0f, 85.0f, 9.0f, 5.5f, 34.0f, 60.0f, -14.0f, 2.2f, 34.0f, 0.0f, 0.0f, 0.0f};
			std::memcpy(pc.taps, layers, sizeof(layers));
			Draw(P_HAZE, rt, w, h, copy, strength, Noise(), pc, nullptr, &area);
			g_gs_device->Recycle(copy);
			break;
		}
		default:
			return;
	}
	s.ran[kind]++;
	if (drawn) // textures the cache made of the picture
		g_texture_cache->InvalidateVideoMem(g_gs_renderer->m_mem.GetOffset(0xE00, 8, PSMCT32), GSVector4i(0, 0, 512, 448), false);
}

std::string pcsx2gs::screen::Report()
{
	static constexpr const char* names[9] = {"", "depth blur", "last picture", "tone", "glow pick", "glow blur x", "glow blur y", "glow add", "haze"};
	std::string text = "screen effects (passes of our own; skipped: no target):";
	for (u32 i = 1; i < 9; i++)
		text += std::string(i > 1 ? ", " : " ") + names[i] + " " + std::to_string(s.ran[i]) + (s.skipped[i] ? " (skipped " + std::to_string(s.skipped[i]) + ")" : "");
	return text + "\n";
}

void pcsx2gs::screen::ReleaseDevice(GSDeviceVK* dev, bool gpu_idle)
{
	if (dev != s.dev || !dev)
		return;
	if (!gpu_idle)
	{
		for (Image* image : {&s.small[0], &s.small[1], &s.small[2], &s.haze, &s.noise, &s.glow[0], &s.glow[1], &s.depth_table, &s.tone_table})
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
