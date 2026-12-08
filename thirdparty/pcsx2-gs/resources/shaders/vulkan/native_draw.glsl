// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team (the parts ported from tfx.glsl), God Hand: Rearmed (K)
// SPDX-License-Identifier: GPL-3.0+
//
// Rung 5's native rasterizer (compat/NativeRenderVK.cpp; the tech deck's claude/rung5-map.md "1c design"): the
// scenery strip's draws, for exactly the GS paths census 2 found, written to the SDL_GPU rule (no dual-source blending,
// no framebuffer or depth reads). The arithmetic is tfx.glsl's for those paths, so a native draw matches the GS's:
//   vertex: tfx.glsl VS_EXPAND_NONE (VertexScale / Offset, MaxDepth, DepthScale for Precise Depth, colour x Q for
//           Perspective Shading)
//   pixel:  sample_color with the PS_LTF 0 / FMT_32 / no palette path, sample_c_af (software anisotropic filtering),
//           tfx MODULATE / HIGHLIGHT2, fog, the alpha test, the blend's shader part (BLEND_MIX 1 for 0101, trunc for 0201,
//           BLEND_HW 1 for 1201), zfloor / zclamp, the RT alpha correction.
// The blend's fixed-function part (NativeRenderVK.cpp): 0101 ONE / ONE_MINUS_SRC_ALPHA with the shader's alpha = As /
// 128 (the factor PCSX2 sends as the second colour), the stored alpha by a blend constant (As / 255 = As / 128 x 128 /
// 255) or, with the RT alpha correction, as is; 0201 ONE / ONE; 1201 DST_COLOR / ONE with the shader's colour = As / 128;
// 2101 (the effects' darkening particles, the stored alpha masked) ZERO / ONE_MINUS_SRC_ALPHA with the alpha = As / 128.
// 0101 with As over 128 and 1001 have no such part: the shader blends with the GS's integers, Cd from a copy made before the draw.
//
// Macros (NativeRenderVK.cpp): N_IIP (0: every vertex has the same colour, passed flat as tfx.glsl's PS_IIP 0), N_PERSP_COLOR, N_ZFLOOR, N_ZCLAMP, N_ATST (0 none, 1 pass: discard what fails, 2 the
// failing pixels: discard what passes), N_BLEND (0 none, 1 0101, 2 0201, 3 1201, 4 2101, 5 0101 with As over 128, 6 1001, 7 2001), N_RTA, N_FOG, N_AF (anisotropy, 0 /
// 1 = none), N_LOD (0 none, 1 automatic), N_TFX (0 MODULATE, 3 HIGHLIGHT2; TCC 1; 4 no texture: the vertex colour).

layout(push_constant) uniform NativePC
{
	vec2 VertexScale;
	vec2 VertexOffset;
	vec2 STScale;
	uint MaxDepth;
	float DepthScale;
	vec4 FogColor_AREF; // rgb 0..255, a: the alpha test's reference
	float MaxDepthPS;
};

#if defined(VERTEX_SHADER)

layout(location = 0) in vec2 a_st;
layout(location = 1) in uvec4 a_c;
layout(location = 2) in float a_q;
layout(location = 3) in uvec2 a_p;
layout(location = 4) in uint a_z;
layout(location = 6) in vec4 a_f;

layout(location = 0) out vec4 v_t; // s, t, fog, q
#if N_IIP
layout(location = 1) out vec4 v_c;
#else
layout(location = 1) flat out vec4 v_c;
#endif

void main()
{
	uint z = min(a_z, MaxDepth);
	gl_Position = vec4(a_p, float(z), 1.0f) - vec4(0.05f, 0.05f, 0, 0);
	gl_Position.xy = gl_Position.xy * vec2(VertexScale.x, -VertexScale.y) - vec2(VertexOffset.x, -VertexOffset.y);
	gl_Position.z *= exp2(-32.0f) * DepthScale;
	gl_Position.y = -gl_Position.y;

	v_t.xy = a_st;
	v_t.w = a_q;
	v_c = vec4(a_c);
#if N_PERSP_COLOR
	v_c *= a_q;
#endif
	v_t.z = a_f.r;
}

#endif // VERTEX_SHADER

#if defined(FRAGMENT_SHADER)

layout(location = 0) in vec4 v_t;
#if N_IIP
layout(location = 1) in vec4 v_c;
#else
layout(location = 1) flat in vec4 v_c;
#endif

layout(location = 0) out vec4 o_col0;

layout(set = 0, binding = 0) uniform sampler2D Texture;
#if N_BLEND == 5 || N_BLEND == 6
layout(set = 0, binding = 1) uniform sampler2D Under; // the picture before the draw
#endif

#if N_ZFLOOR || N_ZCLAMP
layout(depth_less) out float gl_FragDepth;
#endif

#if N_PERSP_COLOR
#define N_VERTEX_COLOR (v_c / v_t.w + (1.0f / 1024.0f))
#else
#define N_VERTEX_COLOR v_c
#endif

#if N_AF > 1
vec4 sample_c_af(vec2 uv)
{
	uv = (any(isnan(uv)) || any(isinf(uv))) ? vec2(0.0f, 0.0f) : uv;
	uv = clamp(uv, -8388608.0f, 8388608.0f);

	vec2 sz = textureSize(Texture, 0);
	vec2 dX = dFdx(uv) * sz;
	vec2 dY = dFdy(uv) * sz;

	float length_x = length(dX);
	float length_y = length(dY);

	bool d_zero = length_x < 0.001f || length_y < 0.001f;
	float f = (dX.x * dY.y - dX.y * dY.x);
	bool d_par = f < 0.001f;
	bool d_per = dot(dX, dY) < 0.001f;
	bool d_inf_nan = any(isinf(dX)) || any(isinf(dY)) || any(isnan(dX)) || any(isnan(dY));

	if (!(d_zero || d_par || d_per || d_inf_nan))
	{
		float A = dX.y * dX.y + dY.y * dY.y;
		float B = -2 * (dX.x * dX.y + dY.x * dY.y);
		float C = dX.x * dX.x + dY.x * dY.x;
		float f = (dX.x * dY.y - dY.x * dX.y);
		float F = f * f;

		float p = A - C;
		float q = A + C;
		float t = sqrt(p * p + B * B);

		float signB = sign(B);
		float denom_plus  = t * (q + t);
		float denom_minus = t * (q - t);

		float sqrtA = sqrt(F * (t + p));
		float sqrtB = sqrt(F * (t - p));

		float inv_sqrt_denom_plus  = inversesqrt(denom_plus);
		float inv_sqrt_denom_minus = inversesqrt(denom_minus);

		vec2 new_dX = vec2(sqrtA * inv_sqrt_denom_plus, sqrtB * inv_sqrt_denom_plus * signB);
		vec2 new_dY = vec2(sqrtB * inv_sqrt_denom_minus * -signB, sqrtA * inv_sqrt_denom_minus);

		d_inf_nan = any(isinf(new_dX)) || any(isinf(new_dY)) || any(isnan(new_dX)) || any(isnan(new_dY));
		if (!d_inf_nan)
		{
			dX = new_dX;
			dY = new_dY;
			length_x = length(dX);
			length_y = length(dY);
		}
	}

	bool is_major_x = length_x > length_y;
	float length_major = is_major_x ? length_x : length_y;
	float length_minor = is_major_x ? length_y : length_x;

	float aniso_ratio;
	float length_lod;
	vec2 aniso_line;
	if (length_major <= 1.0f)
	{
		aniso_ratio = 1.0f;
		length_lod = length_major;
		aniso_line = vec2(0.0f, 0.0f);
	}
	else
	{
		vec2 aniso_line_dir = is_major_x ? dX : dY;

		aniso_ratio = min(length_major / length_minor, N_AF);
		length_lod = length_major / aniso_ratio;

		if (length_lod < 1.0f)
			aniso_ratio = max(1.0f, aniso_ratio * length_lod);

		aniso_ratio = round(aniso_ratio);

		aniso_line = aniso_line_dir * 0.5f * (1.0f / sz);
	}

#if N_LOD == 1
	float lod = log2(length_lod);
#else
	float lod = 0.0f;
#endif

	vec4 colour;
	if (aniso_ratio == 1.0f)
		colour = textureLod(Texture, uv, lod);
	else
	{
		vec4 num = vec4(0.0f, 0.0f, 0.0f, 0.0f);
		vec2 segment = (2.0f * aniso_line) / aniso_ratio;
		for (int i = 0; i < aniso_ratio; i++)
		{
			vec2 d = -aniso_line + (0.5f + i) * segment;
			vec2 uv_sample = uv + d;
			vec4 sample_colour = textureLod(Texture, uv_sample, lod);
			num += sample_colour;
		}

		colour = num / aniso_ratio;
	}
	return colour;
}
#endif

vec4 sample_color(vec2 st)
{
	vec2 uv = st * STScale;
#if N_AF > 1
	vec4 t = sample_c_af(uv);
#elif N_LOD == 1
	vec4 t = texture(Texture, uv);
#else
	vec4 t = textureLod(Texture, uv, 0);
#endif
	return trunc(t * 255.0f + 0.05f);
}

vec4 ps_color()
{
	vec4 C = N_VERTEX_COLOR;
#if N_TFX == 4
	// no texture (tfx.glsl's TFX 4): the vertex colour, unclamped
	vec4 C_out = C;
#else
	vec2 st = v_t.xy / v_t.w;
	vec4 T = sample_color(st);

	// tfx (tfx.glsl's, TCC 1): MODULATE, or HIGHLIGHT2 (the vertex alpha added to the colour, the texture's alpha)
	vec4 C_out = trunc((C * T) / 128.0f);
#if N_TFX == 3
	C_out.rgb = C_out.rgb + C.a;
	C_out.a = T.a;
#endif
	C_out = min(C_out, 255.0f);
#endif

#if N_FOG
	C_out.rgb = trunc(mix(FogColor_AREF.rgb, C_out.rgb, (v_t.z * 255.0f) / 256.0f));
#endif
	return C_out;
}

void main()
{
	float input_z = gl_FragCoord.z;
#if N_ZFLOOR
	input_z = floor(input_z * exp2(32.0f)) * exp2(-32.0f);
#endif

	vec4 C = ps_color();

#if N_ATST == 1
	if (!(C.a >= FogColor_AREF.a))
		discard;
#elif N_ATST == 2
	if (C.a >= FogColor_AREF.a)
		discard;
#endif

	float As = C.a / 128.0f;

#if N_BLEND == 1
	// (Cs - Cd) As + Cd: tfx.glsl's BLEND_MIX 1 (C clamped to 1), its fixed-function rest here as ONE / 1 - As
	C.rgb = ((C.rgb * min(As, 1.0f)) - (124.0f / 256.0f));
	C.rgb = clamp(C.rgb, vec3(0.0f), vec3(255.0f));
#elif N_BLEND == 2 || N_BLEND == 7
	// Cs As + Cd, Cd - Cs As: the shader's trunc(Cs As), then ONE / ONE
	C.rgb = trunc(C.rgb * As);
	C.rgb = clamp(C.rgb, vec3(0.0f), vec3(255.0f));
#elif N_BLEND == 3
	// Cd As + Cd: DST_COLOR / ONE with the colour = As (PCSX2: 1 x Cd + As x Cd by the second colour)
	C.rgb = vec3(As * 255.0f);
#elif N_BLEND == 5 || N_BLEND == 6
	const vec3 Cd = floor(texelFetch(Under, ivec2(gl_FragCoord.xy), 0).rgb * 255.0f + 0.5f);
	C.rgb = clamp(floor((N_BLEND == 5 ? C.rgb - Cd : Cd - C.rgb) * trunc(C.a) / 128.0f) + Cd, vec3(0.0f), vec3(255.0f));
#endif

	o_col0.rgb = C.rgb / 255.0f;
#if N_BLEND == 1 || N_BLEND == 4
	o_col0.a = As; // the factor; the stored alpha comes from the blend's alpha channel
#elif N_RTA
	o_col0.a = C.a / 128.0f;
#else
	o_col0.a = C.a / 255.0f;
#endif

#if N_ZCLAMP
	input_z = min(input_z, MaxDepthPS);
#endif
#if N_ZFLOOR || N_ZCLAMP
	gl_FragDepth = input_z;
#endif
}

#endif // FRAGMENT_SHADER
