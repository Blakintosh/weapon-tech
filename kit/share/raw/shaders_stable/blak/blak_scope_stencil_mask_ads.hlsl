#define PC

/*
    Scope Stencil Mask (ADS only) - like blak_scope_stencil_mask, but the disc discards itself until the scope is
    handing over into ADS. In hip there is then no stencil, so the lit hip lens and the gun parts draw as normal;
    in ADS the mask writes 128 and they are cut out of the lens, so the lens does not magnify them.

    Uses live extraCamParam.z (ADS fraction) when weapon-tech scope_relief / scopeview is active so handover matches
    blak_scope_lens.hlsl on the exact same frame without waiting for late adsZScale.x < 0.999; falls back gracefully
    to the disc's inverse on-screen radius and EngineInAds() when weapon-tech isn't running.
*/

#if TOOLSGFX
// The tools vertex shader, ADS state (Apex's "Aim down sights") and target size: blak/blak_scope_lens_toolsgfx.h
#include "blak/blak_scope_lens_toolsgfx.h"
static const float4 extraCamParam = float4(0.0, 0.0, 0.0, 0.0);
static const float4 extraClipPlane0 = float4(0.0, 0.0, 0.0, 0.0);
#else
cbuffer PerSceneConsts : register(b1)
{
	float4 adsZScale        : packoffset(c25);
	float4 renderTargetSize : packoffset(c44);
	float4 extraCamParam    : packoffset(c46); // .z = live adsFrac when weapon-tech active, .w = scopeview cover
	float4 extraClipPlane0  : packoffset(c89); // .w > 0.5 = weapon-tech scope_relief active
}
#endif

// The engine's own ADS state (fallback when weapon-tech isn't running): adsZScale = min(1, cg_adsZScaleMax - ads^2)
bool EngineInAds()
{
	return adsZScale.x < 0.999;
}

// Must match blak/blak_scope_vs.hlsl (and blak/blak_scope_lens_toolsgfx.h in TOOLSGFX) output signature exactly.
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

// Handover thresholds — keep equal in both blak_scope_lens.hlsl and blak_scope_stencil_mask_ads.hlsl
static const float HANDOVER_OFFSET = 0.8;
static const float MASK_FROM = 0.15;

float4 ps_main(const PixelInput input) : SV_TARGET0
{
	float2 uvDx = ddx(input.texCoord);
	float2 uvDy = ddy(input.texCoord);
	// Live extraCamParam.z from weapon_tech when active, else BO3's exact native weaponParam[0].w continuous 0..1 ADS fraction.
	float adsAmount = (extraCamParam.z > 0.0 || extraClipPlane0.w > 0.5 || extraCamParam.w > 0.0)
		? saturate(extraCamParam.z)
		: saturate(input.adsFrac);

	// Lens UV at the screen centre, minus the lens centre (as blak_scope_lens)
	float2 toCentre = renderTargetSize.xy * 0.5 - input.position.xy;
	float2 eyeOffset = input.texCoord + uvDx * toCentre.x + uvDy * toCentre.y - 0.5;

	bool inAds = (adsAmount > 0.05);
	bool handedOver = inAds && (length(eyeOffset) < HANDOVER_OFFSET || adsAmount > MASK_FROM);
	clip(handedOver ? 1.0 : -1.0);
	return 0.0;
}
