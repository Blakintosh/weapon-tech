#define PC

/*
    Scope Stencil Mask (ADS only) - like blak_scope_stencil_mask, but the disc discards itself until the scope is
    most of the way into ADS. In hip there is then no stencil, so the lit hip lens and the gun parts draw as normal;
    in ADS the mask writes 128 and they are cut out of the lens, so the lens does not magnify them.

    How far into ADS comes from the disc's on-screen radius, worked out the same way as blak_scope_lens
    (the disc must be the same size as the lens, with a 0-1 planar UV).
*/

cbuffer PerSceneConsts : register(b1)
{
	float4 adsZScale : packoffset(c25);
	float4 renderTargetSize : packoffset(c44);
}

// The engine's own ADS state (see blak_scope_lens): adsZScale = min(1, cg_adsZScaleMax - ADS fraction^2), 1 in hip
bool EngineInAds()
{
	return adsZScale.x < 0.999;
}

// Must match the specialty/thermal_scope vertex shader's output signature exactly (see blak_scope_lens.hlsl)
struct PixelInput
{
	float4 position		: SV_POSITION0;
	float colour		: COLOR1;
	float2 texCoord		: TEXCOORD0;
	float3 normal		: TEXCOORD1;
	float3 tangent		: TEXCOORD2;
	float3 bitangent	: TEXCOORD3;
	float3 offPosition	: OFFPOSITION0;
};

// Same defaults as blak_scope_lens: lens radius as a fraction of screen height, in hip and at full ADS
static const float HIP_SIZE = 0.095;
static const float ADS_SIZE = 0.5;
// The mask switches on once the lens is centred on screen (eye offset below HANDOVER_OFFSET lens widths), early in
// the raise, or failing that by size, so the lens magnifies the scene rather than the hip lens while it opens.
// blak_scope_lens takes over from the hip lens at the same point: keep both values equal in the two shaders.
static const float HANDOVER_OFFSET = 0.8;
static const float MASK_FROM = 0.15;

float4 ps_main(const PixelInput input) : SV_TARGET0
{
	float2 uvDx = ddx(input.texCoord);
	float2 uvDy = ddy(input.texCoord);
	float lensSize = 0.5 / sqrt(max(abs(uvDx.x * uvDy.y - uvDx.y * uvDy.x), 1e-12)) / renderTargetSize.y;
	float adsAmount = saturate((1.0 / HIP_SIZE - 1.0 / lensSize) / (1.0 / HIP_SIZE - 1.0 / ADS_SIZE));

	// Lens UV at the screen centre, minus the lens centre (as blak_scope_lens)
	float2 toCentre = renderTargetSize.xy * 0.5 - input.position.xy;
	float2 eyeOffset = input.texCoord + uvDx * toCentre.x + uvDy * toCentre.y - 0.5;

	clip(EngineInAds() && (length(eyeOffset) < HANDOVER_OFFSET || adsAmount > MASK_FROM) ? 1.0 : -1.0);
	return 0.0;
}
