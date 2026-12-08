// SPDX-FileCopyrightText: 2026 God Hand: Rearmed (K)
// SPDX-License-Identifier: GPL-3.0+
//
// The game's screen effects (compat/NativeScreen.cpp; the tech deck's claude/copies-map.md), one SCR_ macro a pass. A pass
// fills its viewport, from 0, 0; "PS2 pixels" are the game's 512 x 448, whatever the resolution.

layout(push_constant) uniform PC
{
	vec4 Picture;  // the picture's size in pixels (512 x 448 scaled), 1 / its texture's size
	vec4 Value;
	uvec4 Taps[4]; // the glow's blur: 16 bits each, weight | (offset + 128) << 8
};

#if defined(FAN_VERTEX_SHADER) // a haze puff: its middle Value.xy, strength Value.z, its corners in Taps, in PS2 pixels

layout(location = 0) out float strength;

void main()
{
	const int corner = gl_VertexIndex % 3, i = (gl_VertexIndex / 3 + corner - 1) & 3;
	const vec2 p = corner == 0 ? Value.xy : uintBitsToFloat((i & 1) == 0 ? Taps[i >> 1].xy : Taps[i >> 1].zw);
	strength = corner == 0 ? Value.z : 0.0f;
	gl_Position = vec4(p / vec2(256.0f, 224.0f) - 1.0f, 0.0f, 1.0f);
}

#elif defined(VERTEX_SHADER)

void main()
{
	gl_Position = vec4(gl_VertexIndex == 1 ? 3.0f : -1.0f, gl_VertexIndex == 2 ? 3.0f : -1.0f, 0.0f, 1.0f);
}

#else

layout(set = 0, binding = 0) uniform sampler2D A;
layout(set = 0, binding = 1) uniform sampler2D B;
layout(set = 0, binding = 2) uniform sampler2D Table; // 256 x 1
layout(set = 0, binding = 3) uniform sampler2D C;
layout(location = 0) out vec4 o;
#if defined(SCR_HAZE_PUFF)
layout(location = 0) in float strength;
#endif

// The depth of field. The game's table gives the blurred picture's share by distance, a step every 32 of the PS2's 16-bit
// depth (6553 / metres); between steps it is interpolated. A step: 223 - z / 32; nearer than z 0x1C00 (0.9 m) the table's end.
// A cutscene's focus blurs what is nearer than a distance instead: its table ends at step Value.x, sharp from there on.
float Step(sampler2D depth, ivec2 at)
{
	return 223.5f - texelFetch(depth, at, 0).r * (4294967296.0f / 32.0f); // a step's middle: the table's texel centre + 0.5
}
float Share(float s)
{
	if (s > Value.x + 0.5f)
		return 0.0f;
	return texture(Table, vec2((s < -0.5f ? 224.5f : clamp(s, 0.0f, Value.x) + 0.5f) / 256.0f, 0.5f)).r * (255.0f / 128.0f);
}

// The pixel at p, one of n x n samples i: on a pixel's edge, the one away from the samples' middle (their mean stays there).
ivec2 Pixel(vec2 p, ivec2 i, int n)
{
	return ivec2(mix(floor(p), ceil(p) - 1.0f, lessThan(i, ivec2(n / 2))));
}

void main()
{
	const ivec2 at = ivec2(gl_FragCoord.xy);

#if defined(SCR_DEPTH_SMALL) // A the picture, B its depth -> 256 x 256: the colour, its share
	// the PS2's blur takes in the whole picture: what stands sharp before a blurred background leaves a soft edge on it (its look,
	// kept: K). Value.y: only what is to be blurred
	const vec2 size = Picture.xy / 256.0f, first = vec2(at) * size;
	const int n = clamp(int(ceil(size.x * 0.5f)), 4, 8);
	vec4 sum = vec4(0.0f);
	for (int y = 0; y < n; y++)
		for (int x = 0; x < n; x++)
		{
			const ivec2 p = Pixel(first + size * (vec2(x, y) + 0.5f) / float(n), ivec2(x, y), n);
			const float share = Share(Step(B, p));
			sum += vec4(texelFetch(A, p, 0).rgb * (Value.y > 0.0f ? share : 1.0f), share);
		}
	o = sum / float(n * n);

#elif defined(SCR_DEPTH_BLUR) // 256 x 256 -> the same: as wide as the PS2's two half-texel copies, centred
	const vec2 p = gl_FragCoord.xy / 256.0f, d = vec2(0.42f, 0.57f) / 256.0f;
	o = 0.25f * (texture(A, p + d) + texture(A, p - d) + texture(A, p + vec2(d.x, -d.y)) + texture(A, p + vec2(-d.x, d.y)));

#elif defined(SCR_DEPTH_OVER) // A the blurred copy -> over the picture by its share
	o = texture(A, gl_FragCoord.xy / Picture.xy);

#elif defined(SCR_FOCUS_OVER) // A the blurred copy of the foreground alone (Value.y), B the depth, C the blurred copy -> over the picture
	// the PS2 cuts the blurred foreground out sharply; here its edge is soft: over what is behind it, and that through its own rim
	const vec2 p = gl_FragCoord.xy / Picture.xy;
	const vec4 blurred = texture(A, p);
	const float s = Step(B, at);
	float share = Share(s);
	vec3 colour = blurred.rgb / max(blurred.a, 1.0e-4f);
	if (s > Value.x + 0.5f)
		share = blurred.a;
	else if (blurred.a < share)
		colour = (blurred.rgb + (texture(C, p).rgb - blurred.rgb) * ((share - blurred.a) / max(1.0f - blurred.a, 1.0e-4f))) / share;
	o = vec4(colour, share);

#elif defined(SCR_LAST) // A the last shown picture -> over this one, its share Value.x; soft over 2 PS2 pixels, as the PS2's copy
	const vec2 d = 0.5f * Picture.xy / vec2(512.0f, 448.0f);
	o = vec4(0.25f * (texture(A, (gl_FragCoord.xy + d) * Picture.zw) + texture(A, (gl_FragCoord.xy - d) * Picture.zw) +
						 texture(A, (gl_FragCoord.xy + vec2(d.x, -d.y)) * Picture.zw) +
						 texture(A, (gl_FragCoord.xy + vec2(-d.x, d.y)) * Picture.zw)).rgb, Value.x);

#elif defined(SCR_TONE) // A a copy of the picture -> over it: the table's colour for its green
	o = texelFetch(Table, ivec2(int(texelFetch(A, at, 0).g * 255.0f + 0.5f), 0), 0) * vec4(1.0f, 1.0f, 1.0f, 255.0f / 128.0f);

#elif defined(SCR_HAZE_PUFF) // the haze's strength, 256 x 224: the puffs one over the other, as the PS2 blends them
	o = vec4(1.0f, 1.0f, 1.0f, strength);

#elif defined(SCR_HAZE) // A a copy of the picture, B the haze's strength -> the picture, rippling: every pixel another one's, none mixed
	// hot air rises: waves running up the screen, bent and broken by slower ones across it. Value.x seconds, Value.y PS2 pixels
	const vec2 scale = Picture.xy / vec2(512.0f, 448.0f), p = gl_FragCoord.xy / scale;
	const float haze = texture(B, gl_FragCoord.xy / Picture.xy).r, t = Value.x;
	if (haze < 1.0f / 255.0f)
		discard;
	const float a = p.y * 0.70f + t * 28.0f + 1.9f * sin(p.x * 0.071f + t * 1.7f) + 1.1f * sin(p.x * 0.19f - t * 2.3f + p.y * 0.03f);
	const float b = p.y * 0.43f + t * 15.0f + p.x * 0.12f + 1.4f * sin(p.x * 0.047f - t * 1.1f + 1.3f);
	const float c = p.y * 0.24f + t * 7.0f - p.x * 0.09f + 1.7f * sin(p.x * 0.031f + t * 0.6f);
	const vec2 wave = vec2(0.45f * sin(a) + 0.35f * sin(b) + 0.3f * sin(c), 0.4f * sin(b * 1.1f + 2.0f) + 0.3f * sin(a * 0.8f - p.x * 0.15f) + 0.25f * sin(c + 1.0f));
	const vec2 from = gl_FragCoord.xy + wave * scale * (Value.y * smoothstep(0.0f, 1.0f, haze));
	o = vec4(texelFetch(A, clamp(ivec2(from), ivec2(0), ivec2(Picture.xy) - 1), 0).rgb, 1.0f);

#elif defined(SCR_GLOW_PICK) // A the picture -> 128 x 112: where its alpha (times Value.x: 0..255) is over Value.y, times alpha / 128
	const vec2 scale = Picture.xy / vec2(512.0f, 448.0f);
	const vec2 middle = vec2(at) * vec2(512.0f / 127.0f, 4.0f) + 0.5f;
	vec3 sum = vec3(0.0f);
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 8; x++)
		{
			const ivec2 p = clamp(Pixel((middle + (vec2(x, y) - 3.5f) * 0.5f) * scale, ivec2(x, y), 8), ivec2(0), ivec2(Picture.xy) - 1);
			const vec4 c = texelFetch(A, p, 0);
			const float a = c.a * Value.x;
			if (a > Value.y + 0.5f)
				sum += min(c.rgb * (a / 128.0f), vec3(1.0f));
		}
	o = vec4(sum / 64.0f, 0.0f);

#elif defined(SCR_GLOW_BLUR) // 128 x 112 -> the same, along Value.xy, Value.z taps, each rounded down as the PS2's
	vec3 sum = vec3(0.0f);
	for (uint i = 0; i < uint(Value.z); i++)
	{
		const uint t = Taps[i >> 3][(i >> 1) & 3u] >> ((i & 1u) * 16u);
		const ivec2 p = at + ivec2(Value.xy) * (int((t >> 8) & 255u) - 128);
		if (all(greaterThanEqual(p, ivec2(0))) && all(lessThan(p, ivec2(128, 112))))
			sum += floor(floor(texelFetch(A, p, 0).rgb * 255.0f + 0.5f) * float(t & 255u) / 128.0f);
	}
	o = vec4(sum / 255.0f, 0.0f);

#elif defined(SCR_GLOW_ADD) // A the blurred glow -> added to the picture, times Value
	const vec2 p = (gl_FragCoord.xy * vec2(512.0f, 448.0f) / Picture.xy - 0.5f) * vec2(127.0f / 512.0f, 0.25f) + 0.5f;
	o = vec4(texture(A, p / vec2(128.0f, 112.0f)).rgb * Value.rgb, 0.0f);
#endif
}

#endif
