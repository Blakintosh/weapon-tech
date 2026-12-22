#define PC

/*
    Scope Lens Lite - blak_scope_lens pared back for weapons that don't need weapon_tech or stencil-masked gun parts.
    Put it where a cut-out scope (attachViewModel2) has reticle_dynamic_post_blur: the flat disc across the eyepiece,
    mesh UV 0-1 across it. It reads the same channel-packed reticle image and the same fields, so a material only
    changes its type.

    What it keeps:
    - The scope shadow: the two-aperture exit pupil and its soft edge, which opens as the gun comes up and slides
      when the eye leaves the bore (turning, recoil, idle sway). The same maths as blak_scope_lens without the DLL.
    - The reticle, one of two ways (lensParams2.x). The shadow covers it at the rim.
      0: collimated, as the stock shader draws it (see blak_reticle_mw.hlsl for where its maths comes from):
          uv = 0.5 + Color_Map_Scale * float2(dot(T, V), dot(B, V)), with T and B the way U and V grow
         from reticle_dynamic_post_blur's channel-packed image, at the size the material gives it.
      1: blak_scope_lens's two one-channel masks, sized to the lens, so it is the picture a weapon_tech twin draws.

    What it drops, and why:
    - Stencil: it neither writes nor tests it. A cut-out scope has no gun in front of the lens to mask.
    - Zoom, distortion, extracam, thermal and UI3D: the weapon's own ADS field of view zooms the whole view.
      Without them it doesn't need the resolved scene, so it only darkens what is already there and smoke, tracers
      and muzzle flashes show through the lens as they should.

    Blend is premultiplied: rgb is the lit reticle, alpha how much of the scene is covered.
*/

#include "blak/blak_common.h"

SamplerState reticleSampler : register(s1);
SamplerState lensSampler : register(s2);
Texture2D<float4> reticleMap : register(t6);
Texture2D<float> vignetteMap : register(t7);
Texture2D<float> reticleDarkMap : register(t8);
Texture2D<float> reticleGlowMap : register(t9);

// Packed into float4s, declared in the same order as the techset
float4 reticleTint;
float4 glowTint;
float4 reticleParams;	// Color_Map_Scale, reticle strength, glow strength, glow falloff
float4 lensParams;		// background (how black a dark reticle is), eye relief slide, eye relief scale, debug view
float4 lensParams2;		// reticle from the masks, their scale, how far they follow the aim

#define reticleSize			reticleParams.x
#define reticleStrength		reticleParams.y
#define glowStrength		reticleParams.z
#define glowFalloff			reticleParams.w
#define background			lensParams.x
#define eyeReliefStrength	lensParams.y
#define eyeReliefScale		lensParams.z
#define debugView			lensParams.w
#define fromMasks			lensParams2.x
#define maskScale			lensParams2.y
#define maskParallax		lensParams2.z

// Must match blak/blak_scope_vs.hlsl's output signature exactly
struct PixelInput
{
	float4 position                  : SV_POSITION0;
	float  colour                    : COLOR1;
	float2 texCoord                  : TEXCOORD0;
	float3 normal                    : TEXCOORD1;
	float3 tangent                   : TEXCOORD2;
	float3 bitangent                 : TEXCOORD3;
	float3 offPosition               : OFFPOSITION0;
	nointerpolation float  adsFrac   : TEXCOORD4;
	nointerpolation float2 aimCentre : TEXCOORD5;
	nointerpolation float2 aimRoll   : TEXCOORD6;
};

// How much of the scene a dark mask leaves: an sRGB multiply with a 3/255 floor against compression noise
float Keep(float mask)
{
	float keep = saturate((1.0 - mask - 3.0 / 255.0) / (1.0 - 3.0 / 255.0));
	return keep <= 0.04045 ? keep / 12.92 : pow((keep + 0.055) / 1.055, 2.4);
}

float4 ps_main(const PixelInput input) : SV_TARGET0
{
	const float2 uv = input.texCoord;
	const float ads = saturate(input.adsFrac);

	// Derivatives before any branch
	float2 uvDx = ddx(uv), uvDy = ddy(uv);
	float3 dp1 = ddx(input.offPosition), dp2 = ddy(input.offPosition);

	// Debug 1: ADS fraction (red), lens UV stripes (green, blue)
	if (debugView > 0.5)
		return float4(ads, step(0.5, frac(uv * 10.0)), 1.0);

	// The lens plane in camera space, from the mesh's own UVs: T and B span one lens diameter
	float det = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
	float inv = 1.0 / (abs(det) > 1e-12 ? det : (det < 0.0 ? -1e-12 : 1e-12));
	float3 T = (dp1 * uvDy.y - dp2 * uvDx.y) * inv;
	float3 B = (dp2 * uvDx.x - dp1 * uvDy.x) * inv;
	float3 N = normalize(cross(T, B));

	// Exit pupil: the tube's far end, seen from the eye through the lens centre
	const float TUBE_LENGTH = 3.0, EYEPIECE = 0.92, PENUMBRA = 0.22;
	float3 toLens = normalize(input.offPosition + T * (0.5 - uv.x) + B * (0.5 - uv.y));
	float3 tubeEnd = toLens * (TUBE_LENGTH * length(T) / max(abs(dot(toLens, N)), 0.05));
	float2 shift = -float2(dot(tubeEnd, T) / max(dot(T, T), 1e-12), dot(tubeEnd, B) / max(dot(B, B), 1e-12)) * eyeReliefStrength;
	float pupil = EYEPIECE * (eyeReliefScale > 0.0 ? eyeReliefScale : 1.0) * lerp(0.3, 1.0, ads * ads);
	float2 p = (uv - 0.5) * 2.0;
	float light = 1.0 - smoothstep(EYEPIECE - PENUMBRA * 0.55, EYEPIECE + PENUMBRA * 0.15, length(p));
	light *= 1.0 - smoothstep(pupil - PENUMBRA, pupil + PENUMBRA * 0.35, length(p - shift));
	light *= vignetteMap.Sample(lensSampler, uv);
	light *= smoothstep(0.0, 0.12, light);

	float dark;
	float3 lit;
	if (fromMasks > 0.5)
	{
		// As blak_scope_lens: in lens space, following the bore's aim point a little
		float2 toAim = input.aimCentre - input.position.xy;
		float2 aim = clamp(uv + uvDx * toAim.x + uvDy * toAim.y - 0.5, -0.45, 0.45);
		float2 maskUv = (uv - 0.5 - aim * saturate(maskParallax)) / (maskScale > 0.0 ? maskScale : 1.0) + 0.5;
		float inside = all(maskUv >= 0.0) && all(maskUv <= 1.0) ? 1.0 : 0.0;
		float keep = Keep(reticleDarkMap.Sample(reticleSampler, maskUv));
		float glow = reticleGlowMap.Sample(reticleSampler, maskUv) * inside;
		float3 tint = reticleTint.rgb <= 0.04045 ? reticleTint.rgb / 12.92 : pow(max(reticleTint.rgb + 0.055, 0.0) / 1.055, 2.4);
		dark = 1.0 - lerp(1.0, keep, inside) * (1.0 - glow);
		lit = tint * glow * (1.0 + reticleStrength);
	}
	else
	{
		// At infinity, as stock
		float3 view = normalize(input.offPosition);
		// T and B from the UVs, so the picture is the way up it is painted (the vertex bitangent points the other way)
		float2 reticleUv = 0.5 + reticleSize * float2(dot(normalize(T), view), dot(normalize(B), view));
		float3 shape = reticleMap.Sample(reticleSampler, reticleUv).rgb;
		// Darkened as the masks are, not by the image's own value as stock does: that loses a scope's thin marks.
		dark = 1.0 - Keep(saturate(shape.b * background));
		lit = shape.r * reticleTint.rgb * reticleStrength + pow(saturate(shape.g), max(glowFalloff, 0.01)) * glowTint.rgb * glowStrength;
	}
	float fade = saturate(ads + ads);
	dark *= fade;

	float4 result = float4(lit * fade * light, 1.0 - light * (1.0 - dark));

	// As stock: in the pass where relHDRExposure.w is set, emissive is pushed to the top of the HDR range
#if !TOOLSGFX
	if (relHDRExposure.w > 0.0)
		result.rgb = saturate(result.rgb) * 32768.0;
#endif
	return result;
}
