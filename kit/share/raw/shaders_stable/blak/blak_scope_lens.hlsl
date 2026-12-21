#define PC

/*
    Scope Lens - fork of distorted_scope that draws the whole ADS lens in one pass, so the reticle no longer
    needs its own stencil-equal layer. Put it on the lens disc; the gun parts are kept off it by
    blak_scope_stencil_mask + blak_lit_weapon_stencil_masked as before.

    Layers, in order:
    - Zoom + chromatic aberration from the distortion map (as distorted_scope)
    - Vignette map, multiplied (MW ads_scope_lens_c)
    - Analytical two-aperture exit pupil + optical penumbra + lateral chromatic dispersion (cool cyan lit shoulder ->
      warm amber dark shoulder), driven by weapon_tech scope_relief (extraClipPlane0/1) when active or smooth
      derivative fallback when standalone
    - Reticle: a one-channel darkening mask plus a one-channel glow mask in the reticle colour (reticle_gen.py makes both),
      applied BEFORE the exit-pupil shadow so etched black lines dissolve naturally into the black crescent
    - Dirt map, RGBA blended over (WWII generic_optic_ads_lens colour + alpha)

    Clear View turns off everything but the reticle, for mini reflexes.

    Thermal (lensParams2.w = cg04_y, 0 = off): the zoomed view goes through the stock thermal_scope palette, the
    same maths as its compiled pixel shader: the engine's sonar pass (weapon infraRed = 1) gives heat and coverage
    for hot things, occluded where the scene depth is nearer; hot pixels use the heat lookup (colorMap06) by heat,
    the rest the scene lookup (colorMap07) by luminance.

    Hip: the techset blends, and outside the exit pupil the lens is see-through so the lit hip lens mesh shows.

    USE_EXTRACAM (blak_scope_lens_extracam): the scope view comes from extracam 0 instead of the zoomed main view.
    weapon_tech's scopeview renders it as a second scene view with a square frustum of the ADS view / Zoom, one texel
    per scene pixel around the screen centre, and keeps the main view at the hip FOV, so the zoom is in the
    extracam's FOV, not here.

    Tools (TOOLSGFX, Apex's preview): ToolsGfx has no thermal_scope vertex shader, resolvedPostSun or adsZScale, so
    the tools build brings its own vertex shader (vs_main below) and draws through the "oit" technique, appending
    a premultiplied fragment to the per-pixel OIT list like blak_frosted_glass. Apex binds the opaque lit scene to
    iResolveScene and its "Aim down sights" preview option to ApexPreviewConstBuffer (x = ADS fraction, 0 or 1),
    which stands in for adsZScale; APE binds neither, so there the lens stays in hip and draws nothing. No thermal
    heat (no sonar pass): thermal shows the scene lookup alone. No extracam: the zoom is the material's.
*/

#if TOOLSGFX
#include "blak/blak_scope_lens_toolsgfx.h"
#undef USE_UI3D_RETICLE
static const float4 extraCamParam = float4(0.0, 0.0, 0.0, 0.0);
static const float4 extraClipPlane0 = float4(0.0, 0.0, 0.0, 0.0);
static const float4 extraClipPlane1 = float4(0.0, 0.0, 0.0, 0.0);
#else
SamplerState normalSampler : register(s3);
Texture2D<float4> sceneTexture : register(t0);
Texture2D<float> distortionMap : register(t1);
Texture2D<float> vignetteMap : register(t2);
Texture2D<float> eyeReliefMap : register(t3);
Texture2D<float4> dirtMap : register(t4);
Texture2D<float> reticleMap : register(t5);
Texture2D<float> reticleGlowMap : register(t6);
// Thermal only
Texture2D<float4> heatLookup : register(t7);
Texture2D<float4> sceneLookup : register(t8);
Texture2D<float4> sonarTexture : register(t9);
Texture2D<float4> sonarDepthTexture : register(t10);
Texture2D<float4> sceneDepthTexture : register(t11);
#ifdef USE_EXTRACAM
Texture2D<float4> extracamTexture1 : register(t12);
SamplerState extracamSampler : register(s4);
#endif
#ifdef USE_UI3D_RETICLE
Texture2D<float4> ui3dTexture : register(t13);
SamplerState ui3dSampler : register(s5);
#endif
#endif

// Packed into float4s, declared first and in the same order as the techset
float4 lensParams;		// zoom amount, clear view, eye relief slide, dirt strength
float4 reticleParams;	// glow, scale, follows aim, debug view
float4 scopeTint;
float4 reticleTint;
float4 lensParams2;		// eye relief scale, hip lens size, ADS lens size, thermal
#ifdef USE_EXTRACAM
float4 lensParams3;		// scope view size (fraction of the screen height; = weapon_tech scopeview_cover; 0 = one texel per pixel)
#endif
#ifdef USE_UI3D_RETICLE
float4 ui3dParams;		// x = UI3D window index + 1 (cg04_w: 1..6 -> slot 0..5; 0 = default slot 5)
#endif

#define zoomAmount			lensParams.x
#define clearView			lensParams.y
#define eyeReliefStrength	lensParams.z
#define dirtStrength		lensParams.w
#define reticleGlow			reticleParams.x
#define reticleScale		reticleParams.y
#define reticleParallax		reticleParams.z
#define debugView			reticleParams.w
#define eyeReliefScale		lensParams2.x
#define hipLensSize			lensParams2.y
#define adsLensSize			lensParams2.z
#define thermalMode			lensParams2.w

#if !TOOLSGFX
cbuffer PerSceneConsts : register(b1)
{
	float4 adsZScale       : packoffset(c25);
	// Bound by name to the extraCamParam code constant. weapon_tech writes the main view's as
	// (0, 0, ADS fraction, scope view cover fraction; w = 0 when scopeview is off).
	float4 extraCamParam   : packoffset(c46);
#ifdef USE_UI3D_RETICLE
	// BO3 UI3D atlas UV setup rects (CodeConst 0xB1..0xB6): .xy = (scaleU, scaleV), .zw = (offsetU, offsetV)
	float4 ui3dUVSetup0    : packoffset(c74);
	float4 ui3dUVSetup1    : packoffset(c75);
	float4 ui3dUVSetup2    : packoffset(c76);
	float4 ui3dUVSetup3    : packoffset(c77);
	float4 ui3dUVSetup4    : packoffset(c78);
	float4 ui3dUVSetup5    : packoffset(c79);
#endif
	// weapon_tech scope_relief eye-relief constants (0/22671 stock shader reads):
	//   c89: .xy = reliefOffset (lens-radius units), .z = reliefScale, .w = 1.0 when valid (0.0 = standalone fallback)
	//   c90: .x = pupilRadius, .y = penumbraWidth, .z = chromaStrength, .w = parallaxScale
	float4 extraClipPlane0 : packoffset(c89);
	float4 extraClipPlane1 : packoffset(c90);
}
#endif

// The engine's own ADS state. CG_CalcViewValues sets adsZScale = min(1, cg_adsZScaleMax - fWeaponPosFrac^2), with
// fWeaponPosFrac the real ADS fraction and cg_adsZScaleMax 1.25 by default, so it leaves 1 once the ADS fraction
// passes sqrt(cg_adsZScaleMax - 1): 0.5 at the default, 0.1 with the 1.01 zm_wz_hud.csc sets. Used only as fallback
// when weapon-tech isn't supplying live extraCamParam.z.
bool EngineInAds()
{
	return adsZScale.x < 0.999;
}

bool InsideUnit(float2 uv)
{
	return all(uv >= 0.0) && all(uv <= 1.0);
}

#ifdef USE_UI3D_RETICLE
float4 GetUi3dRect(uint windowIdx)
{
	uint idx = min(windowIdx, 5u);
	if (idx == 0u) return ui3dUVSetup0;
	if (idx == 1u) return ui3dUVSetup1;
	if (idx == 2u) return ui3dUVSetup2;
	if (idx == 3u) return ui3dUVSetup3;
	if (idx == 4u) return ui3dUVSetup4;
	return ui3dUVSetup5;
}
#endif

// Cubic B-spline sample from four bilinear taps. The distortion map is small: bilinear made the zoom's warp piecewise
// linear, which showed as diamond facets on smooth gradients (sky) in the scope view; the B-spline is smooth.
float SampleSmooth(Texture2D<float> map, float2 uv)
{
	float2 size;
	map.GetDimensions(size.x, size.y);
	float2 st = uv * size - 0.5;
	float2 i = floor(st);
	float2 f = st - i;
	float2 f2 = f * f, f3 = f2 * f;
	float2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	float2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	float2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	float2 w3 = f3 / 6.0;
	float2 g0 = w0 + w1, g1 = w2 + w3;
	float2 h0 = (i - 0.5 + w1 / g0) / size, h1 = (i + 1.5 + w3 / g1) / size;
	return g0.y * (g0.x * map.SampleLevel(normalSampler, float2(h0.x, h0.y), 0) + g1.x * map.SampleLevel(normalSampler, float2(h1.x, h0.y), 0)) +
	       g1.y * (g0.x * map.SampleLevel(normalSampler, float2(h0.x, h1.y), 0) + g1.x * map.SampleLevel(normalSampler, float2(h1.x, h1.y), 0));
}

// A 1D lookup across the texture's width (the tile-both sampler would wrap at the ends, so stay a texel inside)
float3 Lookup(Texture2D<float4> map, float u)
{
	float width, height;
	map.GetDimensions(width, height);
	float edge = 0.5 / max(width, 1.0);
	return map.SampleLevel(normalSampler, float2(clamp(u, edge, 1.0 - edge), 0.5), 0).rgb;
}

// specialty/thermal_scope's pixel shader (from its compiled bytecode), at the zoomed screen position and with the
// already sampled scene colour. Sonar r = heat, g = coverage; the sonar depth hides it behind nearer scene geometry
// (reversed Z: larger is nearer).
float3 ThermalView(float3 scene, float2 uv, float2 screenSize)
{
#if TOOLSGFX
	// No sonar pass in the tools: nothing is hot
	return Lookup(sceneLookup, dot(scene, float3(0.299, 0.587, 0.114)));
#else
	int3 p = int3(clamp(uv * screenSize, 0.0, screenSize - 1.0), 0);
	float2 sonar = sonarTexture.Load(p).xy;
	float hot = sonar.y;
	if (hot > 0.0 && sonarDepthTexture.Load(p).x < sceneDepthTexture.Load(p).x)
		hot = 0.0;
	float3 heat = hot > 0.0 ? Lookup(heatLookup, sonar.x) : 0.0;
	float3 cold = hot < 1.0 ? Lookup(sceneLookup, dot(scene, float3(0.299, 0.587, 0.114))) : 0.0;
	return lerp(cold, heat, saturate(hot));
#endif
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

#if USE_OIT
// Tools: the lens colour and alpha, appended to the OIT list by ps_main below
float4 LensColour(const PixelInput input)
#else
// The lens writes depth (techset depthWrite, no depth test) at the far plane: BO3 uses reversed Z, so 0.
// The ADS camera depth of field then treats the whole scope view as distant and in focus. Without it the
// lens kept the depth of the world behind it (or its own, if written) and got blurred by it.
float4 ps_main(const PixelInput input, out float depth : SV_Depth) : SV_TARGET0
#endif
{
	const float4 position = input.position;
	const float2 texCoord = input.texCoord;
#if !USE_OIT
	depth = 0.0;
#endif

#ifdef HOTRELOAD_TEST
	// shader_reload.ps1 -Defines HOTRELOAD_TEST: solid magenta, to check a live swap took. NO_SCENE / NO_ZOOM / NO_RELIEF / NO_RETICLE drop those layers, LENS_SIZE_DEBUG bands the lens's screen size
	return float4(1.0, 0.0, 1.0, 1.0);
#endif

	// Screen size from the resolved scene itself, rather than relying on a PerSceneConsts packoffset
	float2 screenSize;
	sceneTexture.GetDimensions(screenSize.x, screenSize.y);
	float2 screenUv = position.xy / screenSize;

	// Derivatives computed up front (before any branch) for clean quad gradients
	float2 uvDx = ddx(texCoord);
	float2 uvDy = ddy(texCoord);
	float3 dp1 = ddx(input.offPosition);
	float3 dp2 = ddy(input.offPosition);

	// Lens UV at the screen centre, minus the lens centre
	float2 toCentre = screenSize * 0.5 - position.xy;
	float2 eyeOffset = texCoord + uvDx * toCentre.x + uvDy * toCentre.y - 0.5;

#ifdef ADSZ_DEBUG
	// Bands on adsZScale.x: red below 0.999, green below 0.9, blue below 0.5
	return float4(step(adsZScale.x, 0.999), step(adsZScale.x, 0.9), step(adsZScale.x, 0.5), 1.0);
#endif
	// Debug 10: eye-relief constant delivery check: rg = reliefOffset * 0.5 + 0.5, b = active flag (1.0 when live)
	if (debugView > 9.5 && debugView < 10.5)
		return float4(extraClipPlane0.xy * 0.5 + 0.5, extraClipPlane0.w, 1.0);
	// Debug 8: extraCamParam, red = ADS fraction, green = scope view cover size
	if (debugView > 7.5 && debugView < 8.5)
		return float4(saturate(extraCamParam.z), saturate(extraCamParam.w), 0.0, 1.0);
	// Debug 5: adsZScale, red where x < 0.999 (EngineInAds), green where y < 0.999, blue where z < 0.999
	if (debugView > 4.5 && debugView < 5.5)
		return float4(step(adsZScale.xyz, 0.999), 1.0);
	// Debug 4: stripes, red every tenth of texCoord.x, green every tenth of texCoord.y (mesh UV 0-1 gives 10 of each)
	if (debugView > 3.5 && debugView < 4.5)
		return float4(step(0.5, frac(texCoord * 10.0)), 0.0, 1.0);
	// Debug 3: stripes, red every 100 pixels of SV_POSITION.x, green every tenth of the scene texture width
	if (debugView > 2.5 && debugView < 3.5)
		return float4(step(0.5, frac(position.x / 100.0)), step(0.5, frac(screenUv.x * 10.0)), 0.0, 1.0);
	if (debugView > 1.5 && debugView < 2.5)
		return float4(saturate(screenUv), 0.0, 1.0);
	if (debugView > 0.5 && debugView < 1.5)
		return float4(step(0.02, abs(eyeOffset)), 1.0, 1.0);

	// How far into ADS: live extraCamParam.z from weapon_tech when active, else BO3's exact native weaponParam[0].w
	// continuous 0..1 ADS fraction passed from blak_scope_vs.hlsl (zero late 0.5 EngineInAds cutoff!).
	float lensSize = 0.5 / sqrt(max(abs(uvDx.x * uvDy.y - uvDx.y * uvDy.x), 1e-12)) / screenSize.y;
	bool haveWtRelief = (extraClipPlane0.w > 0.5);
	bool haveWtAds = (extraCamParam.z > 0.0 || haveWtRelief || extraCamParam.w > 0.0);
	float adsAmount = haveWtAds
		? saturate(extraCamParam.z)
		: saturate(input.adsFrac);
#ifdef ADS_DEBUG
	// Bands: red past 0.15 (the hand-over), green past 0.5, blue past 0.9
	return float4(step(0.15, adsAmount), step(0.5, adsAmount), step(0.9, adsAmount), 1.0);
#endif
	// Debug 6: ADS bands from live/material adsAmount; 7: lens size bands (0.1 / 0.15 / 0.2 of screen height)
	if (debugView > 6.5 && debugView < 7.5)
		return float4(step(0.1, lensSize), step(0.15, lensSize), step(0.2, lensSize), 1.0);
	if (debugView > 5.5 && debugView < 6.5)
		return float4(step(0.15, adsAmount), step(0.5, adsAmount), step(0.9, adsAmount), 1.0);
#ifdef LENS_SIZE_DEBUG
	// Bands (fraction of screen height): red past 0.08, green past 0.11, blue past 0.14
	return float4(step(0.08, lensSize), step(0.11, lensSize), step(0.14, lensSize), 1.0);
#endif

	float lens = 1.0 - saturate(clearView);

	// Zoom and distort, as distorted_scope
	float distortion = lerp(1.0, SampleSmooth(distortionMap, texCoord), lens);
	float zoom = lerp(1.0, zoomAmount, lens);
#ifdef NO_ZOOM
	distortion = 1.0;
	zoom = 1.0;
#endif
	float amount = pow(max(1.0 - distortion, 0.0), 3.0) * 0.1;
	float3 view;
#ifdef USE_EXTRACAM
	// One texel per screen pixel, centred on the screen: native resolution (weapon_tech sizes the target and its FOV
	// to match). Past its edge is the black of the tube.
	float2 xcSize;
	extracamTexture1.GetDimensions(xcSize.x, xcSize.y);
	// With its size set (cg04_z = scopeview_cover) the target spans that much of the screen's height at any scene
	// resolution (scopeview_adsres renders the scene smaller while aimed and puts the detail back at the display's)
	float2 span = extraCamParam.w > 0.0 ? extraCamParam.w * screenSize.y : lensParams3.x > 0.0 ? lensParams3.x * screenSize.y : xcSize;
	float2 uv = ((position.xy - screenSize * 0.5) * distortion) / span + 0.5;
	float edge = InsideUnit(uv) ? 1.0 : 0.0;
	// Debug 9: where the lens samples past the scope view's edge (red; raise the weapon's cover=), green inside
	if (debugView > 8.5 && debugView < 9.5)
		return float4(1.0 - edge, edge, 0.0, 1.0);
	uv = saturate(uv);
	view.r = extracamTexture1.SampleLevel(extracamSampler, float2(uv.x + amount, uv.y), 0).r;
	view.g = extracamTexture1.SampleLevel(extracamSampler, uv, 0).g;
	view.b = extracamTexture1.SampleLevel(extracamSampler, float2(uv.x - amount, uv.y), 0).b;
	view *= edge;
#else
	float2 uv = saturate(((screenUv * 2.0 - 1.0) * zoom * distortion) * 0.5 + 0.5);
	view.r = sceneTexture.Sample(normalSampler, float2(uv.x + amount, uv.y)).r;
	view.g = sceneTexture.Sample(normalSampler, uv).g;
	view.b = sceneTexture.Sample(normalSampler, float2(uv.x - amount, uv.y)).b;
#endif
	view *= (1.0 - amount * 0.5);
	if (thermalMode > 0.5)
		view = lerp(view, ThermalView(view, uv, screenSize), lens);
#ifdef NO_SCENE
	view = 0.25;
#endif
	view *= lerp(1.0, scopeTint.rgb, lens);

	// Reticle, drawn into the view BEFORE the exit-pupil shadow so etched black lines dissolve cleanly into the
	// black crescent and illuminated parts attenuate naturally through the penumbra.
	float scale = reticleScale > 0.0 ? reticleScale : 1.0;
#ifdef USE_UI3D_RETICLE
	// Digital CLU / UI3D display: lock HUD icons cleanly to the rectangular screen frame.
	float2 reticleUv = (texCoord - 0.5) / scale + 0.5;
#else
	// GPU-skinned infinity-focus parallax: project the optical axis's screen-space infinity aim point (input.aimCentre)
	// into lens UV space via the UV Jacobian, so turning/recoiling tracks the true optical axis while lateral eye shift
	// doesn't falsely drag the reticle. Clamped safely to [-0.45, 0.45] in case of exotic bone orientations.
	float2 toAim = input.aimCentre - position.xy;
	float2 aimUvOff = clamp(texCoord + uvDx * toAim.x + uvDy * toAim.y - 0.5, -0.45, 0.45);
	float retParallax = (haveWtRelief && extraClipPlane1.w > 0.0) ? extraClipPlane1.w : reticleParallax;
	float2 retOff = aimUvOff * saturate(retParallax);
	float2 reticleUv = (texCoord - 0.5 - retOff) / scale + 0.5;
#endif
#ifndef NO_RETICLE
#ifdef USE_UI3D_RETICLE
	{
		uint ui3dWinIdx = ui3dParams.x > 0.5 ? (uint)round(ui3dParams.x - 1.0) : 5u;
		float4 ui3dRect = GetUi3dRect(ui3dWinIdx);
		float uiActive = step(1e-6, ui3dRect.x * ui3dRect.y);
		float inBounds = step(0.0, reticleUv.x) * step(reticleUv.x, 1.0) *
		                 step(0.0, reticleUv.y) * step(reticleUv.y, 1.0) * uiActive;
		float2 uiUv = ui3dRect.zw + saturate(reticleUv) * ui3dRect.xy;
		float4 uiSample = ui3dTexture.Sample(ui3dSampler, uiUv);
		// BO3 UI3D RTT is R8G8B8A8_UNORM (sRGB encoded) cleared to (0,0,0,0) with BlendState("blend"),
		// so stored alpha = cov^2 and stored rgb = cov * srgb. Recover true coverage cov = sqrt(a),
		// un-premultiply rgb / cov BEFORE linearising (eliminates dark fringes on anti-aliased thin lines).
		float cov = saturate(sqrt(max(uiSample.a, 0.0)));
		float3 uiSrgb = cov > 1e-4 ? saturate(uiSample.rgb / cov) : 0.0;
		float3 uiLin = pow(uiSrgb, 2.2) * cov * inBounds;
		float uiCov = cov * inBounds;
		float uiEmissiveGain = 1.65 + max(reticleGlow, 0.0);
		view = view * (1.0 - uiCov) + uiLin * reticleTint.rgb * uiEmissiveGain;
	}
#else
	if (InsideUnit(reticleUv))
	{
		float dark = reticleMap.Sample(normalSampler, reticleUv);
		// HDR-safe sRGB multiply with 3/255 near-black floor (credit: akumu): prevents bright HDR skies bleeding
		// through 2/255 BC compression noise while preserving crisp thin anti-aliased reticle lines.
		float maskSrgb = saturate((1.0 - dark - 3.0 / 255.0) / (1.0 - 3.0 / 255.0));
		float maskLin = maskSrgb <= 0.04045 ? (maskSrgb / 12.92) : pow((maskSrgb + 0.055) / 1.055, 2.4);
		view *= maskLin;
		float lit = reticleGlowMap.Sample(normalSampler, reticleUv);
		view = lerp(view, reticleTint.rgb, lit) + reticleTint.rgb * lit * reticleGlow;
	}
#endif
#endif

	// Exit pupil: analytical two-aperture intersection (zero triangulation facets, zero BC compression diamonds)
	// with smooth optical penumbra and lateral chromatic dispersion (cool cyan lit shoulder -> warm amber dark shoulder).
#if defined(NO_RELIEF) || defined(USE_UI3D_RETICLE)
	float3 pupilRGB = 1.0;
#else
	float vignette = SampleSmooth(vignetteMap, texCoord);
	float2 p = (texCoord - 0.5) * 2.0;

	// Derivative-based fallback tube offset (used only when weapon_tech scope_relief isn't active)
	const float TUBE_LENGTH = 3.0;
	float3 P = input.offPosition;
	float uvDet = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
	float invDet = 1.0 / (abs(uvDet) > 1e-12 ? uvDet : (uvDet < 0.0 ? -1e-12 : 1e-12));
	float3 T = (dp1 * uvDy.y - dp2 * uvDx.y) * invDet;
	float3 B = (dp2 * uvDx.x - dp1 * uvDy.x) * invDet;
	float3 N = normalize(cross(T, B));
	float3 toLensCentre = normalize(P + T * (0.5 - texCoord.x) + B * (0.5 - texCoord.y));
	float3 tubeEnd = toLensCentre * (TUBE_LENGTH * length(T) / max(abs(dot(toLensCentre, N)), 0.05));
	float2 tubeOffset = -float2(dot(tubeEnd, T) / max(dot(T, T), 1e-12), dot(tubeEnd, B) / max(dot(B, B), 1e-12));
#ifdef USE_EXTRACAM
	if (extraCamParam.w > 0.0)
		tubeOffset *= 1.0 - smoothstep(0.75, 1.0, saturate(extraCamParam.z));
#endif
#ifdef SCREEN_OFFSET
	tubeOffset = eyeOffset;
#endif

	float2 pupilShift;
	float  reliefScale;
	float  pupilRadius;
	float  penumbra;
	float  chromaStr;
	if (haveWtRelief)
	{
		pupilShift  = extraClipPlane0.xy * eyeReliefStrength;
		// extraClipPlane0.z is already the IW8 focus->out-of-focus uvScale (1.0 focused -> 2.0 out of focus);
		// cg03_y (eyeReliefScale) is only for the standalone eyeReliefMap fallback below.
		reliefScale = max(extraClipPlane0.z, 0.05);
		pupilRadius = extraClipPlane1.x > 0.0 ? extraClipPlane1.x : 0.92;
		penumbra    = extraClipPlane1.y > 0.0 ? extraClipPlane1.y : 0.24;
		chromaStr   = max(extraClipPlane1.z, 0.0);
	}
	else
	{
		pupilShift  = tubeOffset * eyeReliefStrength;
		reliefScale = (eyeReliefScale > 0.0 ? eyeReliefScale : 1.0) * lerp(0.3, 1.0, adsAmount * adsAmount);
		pupilRadius = 0.92;
		penumbra    = 0.22;
		chromaStr   = 0.035;
	}

	float rEye = pupilRadius;
	// In IW8 R_SetupScopeEffect, reliefScale (uvScale) multiplies sampling UV, so the exit pupil SHRINKS when
	// out of focus (pupilRadius / reliefScale). Standalone fallback keeps its hip->ADS growth convention.
	float rPup = haveWtRelief ? (pupilRadius / reliefScale) : (pupilRadius * reliefScale);
	float dEye = length(p);
	float shiftMag = length(pupilShift);

	// Chromatic dispersion grows organically with off-axis misalignment (zero when centered or chromaStr == 0)
	float dispAmt = chromaStr * saturate(shiftMag * 2.5);
	float dPupR = length(p - pupilShift * (1.0 - dispAmt));
	float dPupG = length(p - pupilShift);
	float dPupB = length(p - pupilShift * (1.0 + dispAmt));

	// Two-smoothstep optical penumbra
	float eyeMask = 1.0 - smoothstep(rEye - penumbra * 0.55, rEye + penumbra * 0.15, dEye);
	float3 pupMask = 1.0 - float3(
		smoothstep(rPup - penumbra, rPup + penumbra * 0.35, dPupR),
		smoothstep(rPup - penumbra, rPup + penumbra * 0.35, dPupG),
		smoothstep(rPup - penumbra, rPup + penumbra * 0.35, dPupB));

	float3 pupilRGB = lerp(1.0, eyeMask * pupMask * vignette, lens);
	// HDR-safe steep tail so bright skies do not bleed through the dark scope tube
	pupilRGB *= smoothstep(0.0, 0.12, pupilRGB);

	// Subtle physical edge tint at the crescent boundary: warm amber toward dark side, cool cyan toward lit side
	float penBand = saturate(1.0 - abs(pupMask.g * 2.0 - 1.0));
	float edgeActive = saturate(shiftMag * 3.0) * lens * penBand;
	float3 fringeTint = lerp(float3(1.18, 0.96, 0.68), float3(0.84, 1.02, 1.12), smoothstep(0.35, 0.80, pupMask.g));
	pupilRGB *= lerp(1.0, fringeTint, edgeActive * saturate(chromaStr * 6.0));
#endif

	// Hand-over synced identically with blak_scope_stencil_mask_ads.hlsl (continuous native adsAmount)
	const float HANDOVER_OFFSET = 0.8;
	const float MASK_FROM = 0.15;
	bool inAds = (adsAmount > 0.05);
	bool handedOver = inAds && (length(eyeOffset) < HANDOVER_OFFSET || adsAmount > MASK_FROM);
	float handOver = adsAmount;
	float3 reflection = sceneTexture.Sample(normalSampler, screenUv).rgb;
	float highlight = exp(-dot(texCoord - float2(0.34, 0.3), texCoord - float2(0.34, 0.3)) * 30.0);
	// Small values: the lens is emissive, so exposure brightens these a lot
	float3 glass = reflection * 0.005 + float3(0.0006, 0.0009, 0.0012) + highlight * 0.008;
	float3 col = lerp(glass * (1.0 - handOver) * lens, view, pupilRGB);
	float alpha = (lens > 0.0 && !handedOver) ? 0.0 : 1.0;

	// Dirt
	float4 dirt = dirtMap.Sample(normalSampler, texCoord);
	col = lerp(col, dirt.rgb, saturate(dirt.a * dirtStrength) * lens);

	return float4(col, alpha);
}

#if USE_OIT
// Tools: into the OIT list, depth tested before the shader so a hidden fragment is never appended
[earlydepthstencil]
float4 ps_main(const PixelInput input) : SV_TARGET0
{
	return OIT_Append(LensColour(input), input.position);
}
#endif
