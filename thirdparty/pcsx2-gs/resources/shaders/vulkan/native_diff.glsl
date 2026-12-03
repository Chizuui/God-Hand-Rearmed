// SPDX-FileCopyrightText: God Hand: Rearmed (K)
// SPDX-License-Identifier: GPL-3.0+
//
// Rung 5 build 1d's diff (compat/NativeRenderVK.cpp; dev builds, KAMITE_NATIVE_RENDER=shadow): a native draw rendered
// into scratch copies of the targets against the GS's own draw of the same packet, over the draw's rectangle.
//   DIFF_COMPARE (8x8 over the rectangle): pixels with a channel more than Tol / 255 apart, the worst; depth that
//                differs at all, the worst (in 1/256 of a GS depth step).
//   DIFF_CLAIM (one invocation): the draw's totals; an evidence slot for one of the first draws that differ.
//   DIFF_EVIDENCE (8x8): the GS's and the native colour of a draw that got a slot (its top-left SlotW x SlotH).

#define SLOTS 6u
#define SLOT_W 1024
#define SLOT_H 1024
#define SLOT_PIXELS (SLOT_W * SLOT_H)
#define META 12u

layout(push_constant) uniform DiffPC
{
	ivec4 Rect; // x, y, w, h (render-target pixels)
	uint Serial;
	uint Tol;
};

layout(set = 0, binding = 0) uniform sampler2D GsRt;
layout(set = 0, binding = 1) uniform sampler2D NatRt;
layout(set = 0, binding = 2) uniform sampler2D GsDs;
layout(set = 0, binding = 3) uniform sampler2D NatDs;

layout(std430, set = 0, binding = 4) buffer Results
{
	uint compared;
	uint draws_over;
	uint pixels_over;
	uint worst;
	uint draws_depth;
	uint depth_pixels;
	uint depth_worst;
	uint evidence;
	uint cur_over;
	uint cur_depth;
	uint cur_slot;
	uint cur_worst;
	uint cur_dflag, cur_gz, cur_nz, cur_dpos; // the draw's first differing depth: GS / native float bits, x | y << 16
	uint meta[SLOTS * META]; // serial, x, y, w, h, pixels over, worst, depth pixels, GS z, native z, z at, 0
	uint pixels[];         // per slot: SLOT_PIXELS of the GS's, then SLOT_PIXELS of the native draw's (RGBA8)
};

#if DIFF_CLAIM
layout(local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
#else
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
#endif

void main()
{
#if DIFF_COMPARE
	if (any(greaterThanEqual(gl_GlobalInvocationID.xy, uvec2(Rect.zw))))
		return;
	const ivec2 p = Rect.xy + ivec2(gl_GlobalInvocationID.xy);
	const uvec4 g = uvec4(round(texelFetch(GsRt, p, 0) * 255.0f));
	const uvec4 n = uvec4(round(texelFetch(NatRt, p, 0) * 255.0f));
	const uvec4 d = uvec4(abs(ivec4(g) - ivec4(n)));
	const uint m = max(max(d.r, d.g), max(d.b, d.a));
	if (m > Tol)
	{
		atomicAdd(cur_over, 1u);
		atomicAdd(pixels_over, 1u);
		atomicMax(worst, m);
		atomicMax(cur_worst, m);
	}
	const float gz = texelFetch(GsDs, p, 0).r;
	const float nz = texelFetch(NatDs, p, 0).r;
	if (gz != nz)
	{
		atomicAdd(cur_depth, 1u);
		atomicAdd(depth_pixels, 1u);
		atomicMax(depth_worst, uint(min(abs(gz - nz) * exp2(40.0f), 4.0e9f)));
		if (atomicCompSwap(cur_dflag, 0u, 1u) == 0u)
		{
			cur_gz = floatBitsToUint(gz);
			cur_nz = floatBitsToUint(nz);
			cur_dpos = uint(p.x) | (uint(p.y) << 16);
		}
	}
#elif DIFF_CLAIM
	compared += 1u;
	if (cur_over != 0u)
		draws_over += 1u;
	if (cur_depth != 0u)
		draws_depth += 1u;
	cur_slot = 0u;
	if ((cur_over != 0u || cur_depth != 0u) && evidence < SLOTS)
	{
		const uint s = evidence;
		evidence = s + 1u;
		meta[s * META + 0u] = Serial;
		meta[s * META + 1u] = uint(Rect.x);
		meta[s * META + 2u] = uint(Rect.y);
		meta[s * META + 3u] = uint(Rect.z);
		meta[s * META + 4u] = uint(Rect.w);
		meta[s * META + 5u] = cur_over;
		meta[s * META + 6u] = cur_worst;
		meta[s * META + 7u] = cur_depth;
		meta[s * META + 8u] = cur_gz;
		meta[s * META + 9u] = cur_nz;
		meta[s * META + 10u] = cur_dpos;
		meta[s * META + 11u] = 0u;
		cur_slot = s + 1u;
	}
#elif DIFF_EVIDENCE
	if (cur_slot == 0u)
		return;
	const uint w = uint(min(Rect.z, SLOT_W)), h = uint(min(Rect.w, SLOT_H));
	if (gl_GlobalInvocationID.x >= w || gl_GlobalInvocationID.y >= h)
		return;
	const ivec2 p = Rect.xy + ivec2(gl_GlobalInvocationID.xy);
	const uint base = (cur_slot - 1u) * 2u * SLOT_PIXELS + gl_GlobalInvocationID.y * w + gl_GlobalInvocationID.x;
	pixels[base] = packUnorm4x8(texelFetch(GsRt, p, 0));
	pixels[base + SLOT_PIXELS] = packUnorm4x8(texelFetch(NatRt, p, 0));
#endif
}
