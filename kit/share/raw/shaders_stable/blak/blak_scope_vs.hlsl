#define PC

// Custom vertex shader for blak_scope_lens* and blak_scope_stencil_mask_ads.
// Replaces the borrowed stock specialty/thermal_scope VS so every scope lens and ADS stencil mask gets:
//   1. BO3's exact native continuous 0..1 ADS fraction from shaderConstantSetBuffer[...].weaponParam[0].w
//      (works even without weapon-tech, eliminating the late 0.5 adsZScale cutoff and derivative size fallback).
//   2. GPU-skinned infinity-focus aim point (aimCentre in screen pixels) and live screen roll (aimRoll = cos, sin)
//      by transforming the skinned optical axis (+X) with w = 0 through viewProjectionMatrix (credit: akumu).
#include "blak/blak_common.h"

struct VertexShaderInput
{
	float3 Position : POSITION;
	float4 Colour   : COLOR;
	float2 TexCoord : TEXCOORD;
	float3 Normal   : NORMAL;
	float4 Tangent  : TANGENT;
	float4 Weights  : BLENDWEIGHT;
	uint4  Indices  : BLENDINDICES;
};

struct ScopeVertexOutput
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

#if !TOOLSGFX
struct ShaderConstantSet
{
	float4 scriptVector[8];
	float4 weaponParam[8];
	float4 characterParam[8];
};
StructuredBuffer<ShaderConstantSet> shaderConstantSetBuffer : register(t0);
#endif

ScopeVertexOutput vs_main(in VertexShaderInput IN, in uint instance : INSTANCE_SEMANTIC)
{
	ScopeVertexOutput OUT = (ScopeVertexOutput)0;

	float3 pos = IN.Position;
	float3 nor = Utility_DecodeNormal(IN.Normal);
	float3 tan = Utility_DecodeNormal(IN.Tangent.xyz);
#if USE_GPU_SKIN
	Utility_SkinVertex(pos, nor, tan, IN.Indices, IN.Weights, instance);
#endif

	float3 off = Transform_ObjectToCamera(Transform_ObjectPositionToWorldSpace(pos, instance), instance);
	OUT.position    = Transform_ObjectToClip(off, instance);
	OUT.colour      = IN.Colour.w;
	OUT.texCoord    = IN.TexCoord;
	OUT.normal      = Transform_ObjectNormalToWorldSpace(nor, instance).xyz;
	OUT.tangent     = Transform_ObjectNormalToWorldSpace(tan, instance).xyz;
	OUT.bitangent   = cross(OUT.normal, OUT.tangent) * Utility_DecodeBiTangentSign(IN.Tangent.w);
	OUT.offPosition = off;

#if TOOLSGFX
	float2 targetSize = float2(gScene.renderTargetSize);
	row_major float4x4 vp = gScene.transforms.offToClpMatrix;
	OUT.adsFrac = 1.0;
#else
	float2 targetSize = renderTargetSize.xy;
	row_major float4x4 vp = viewProjectionMatrix;
	OUT.adsFrac = saturate(shaderConstantSetBuffer[modelInstanceBuffer[instance].shaderConstantSet].weaponParam[0].w);
#endif

	// GPU-skinned infinity-focus aim point (+X optical axis, w = 0) and live screen roll (+Y side axis).
	float3 aimPos = IN.Position;
	float3 side = float3(0.0, 1.0, 0.0);
	float3 forward = float3(1.0, 0.0, 0.0);
#if USE_GPU_SKIN
	Utility_SkinVertex(aimPos, side, forward, IN.Indices, IN.Weights, instance);
#endif
	float3 worldFwd = Transform_ObjectNormalToWorldSpace(forward, instance);
	float4 aim = mul(float4(worldFwd, 0.0), vp);
	// Some optic tags face back toward the eye (-X); flip so optical axis points downrange (+w).
	if (aim.w < 0.0)
		aim = -aim;
	float2 aimNdc = aim.w > 1e-4 ? (aim.xy / aim.w) : float2(0.0, 0.0);
	// Guard against non-standard optic bone orientations pointing wildly off-axis: fall back to screen centre.
	if (dot(aimNdc, aimNdc) > 2.25)
		aimNdc = float2(0.0, 0.0);
	OUT.aimCentre = (aimNdc * float2(0.5, -0.5) + 0.5) * targetSize;

	float2 clipDir = mul(float4(Transform_ObjectNormalToWorldSpace(side, instance), 0.0), vp).xy;
	float2 screenDir = float2(clipDir.x * targetSize.x, -clipDir.y * targetSize.y);
	float angle = (dot(screenDir, screenDir) > 1e-8) ? atan2(screenDir.y, screenDir.x) : 0.0;
	angle -= round(angle / 1.5707963) * 1.5707963;
	OUT.aimRoll = float2(cos(angle), sin(angle));

	return OUT;
}
