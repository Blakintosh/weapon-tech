#define PC

/*
    Scope Lens - fork of distorted_scope that draws the whole ADS lens in one pass, so the reticle no longer
    needs its own stencil-equal layer. Put it on the lens disc; the gun parts are kept off it by
    blak_scope_stencil_mask + blak_lit_weapon_stencil_masked as before.

    Layers, in order:
    - Zoom + chromatic aberration from the distortion map (as distorted_scope)
    - Vignette map, multiplied (MW ads_scope_lens_c)
    - Eye relief map, multiplied and slid by the eye offset (MW ads_scope_lens_r), gives the edge crescent in ADS transitions
    - Dirt map, RGBA blended over (WWII generic_optic_ads_lens colour + alpha)
    - Reticle: a one-channel darkening mask plus a one-channel glow mask in the reticle colour (reticle_gen.py makes both)

    Eye offset: the lens is a flat disc with a planar UV, so the UV derivatives give where the screen centre
    lands in lens UV space. Its distance from the lens centre (0.5, 0.5) is how far the eye is off axis.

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
*/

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

// Packed into float4s, declared first and in the same order as the techset
float4 lensParams;		// zoom amount, clear view, eye relief slide, dirt strength
float4 reticleParams;	// glow, scale, follows aim, debug view
float4 scopeTint;
float4 reticleTint;
float4 lensParams2;		// eye relief scale, hip lens size, ADS lens size, thermal
#ifdef USE_EXTRACAM
float4 lensParams3;		// scope view size (fraction of the screen height; = weapon_tech scopeview_cover; 0 = one texel per pixel)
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

cbuffer PerSceneConsts : register(b1)
{
	float4 adsZScale : packoffset(c25);
#ifdef USE_EXTRACAM
	// Bound by name to the extraCamParam code constant. weapon_tech scopeview writes the main view's as
	// (0, 0, ADS fraction, scope view size as a fraction of the screen height); w = 0 without it
	float4 extraCamParam : packoffset(c46);
#endif
}

// The engine's own ADS state. CG_CalcViewValues sets adsZScale = min(1, cg_adsZScaleMax - fWeaponPosFrac^2), with
// fWeaponPosFrac the real ADS fraction and cg_adsZScaleMax 1.25 by default, so it leaves 1 once the ADS fraction
// passes sqrt(cg_adsZScaleMax - 1): 0.5 at the default, 0.1 with the 1.01 zm_wz_hud.csc sets. It is 1 in hip whatever
// the viewmodel animation does to the lens (the MW ADS anims swing the scope to the centre before the fraction moves).
bool EngineInAds()
{
	return adsZScale.x < 0.999;
}

bool InsideUnit(float2 uv)
{
	return all(uv >= 0.0) && all(uv <= 1.0);
}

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

// A soft sample: SampleSmooth over a disc of 3 texels. The eye relief masks are block compressed, and their smooth radial
// gradients came out as diamond facets in the scope's edge falloff (worst on a bright sky); averaging over a little
// more than a 4x4 block hides them.
float SampleSoft(Texture2D<float> map, float2 uv)
{
	float2 size;
	map.GetDimensions(size.x, size.y);
	float2 r = 3.0 / size;
	float v = SampleSmooth(map, uv) * 2.0;
	[unroll] for (int i = 0; i < 8; i++)
	{
		float a = i * 0.785398 + 0.3927;
		float2 d = float2(cos(a), sin(a));
		v += SampleSmooth(map, uv + d * r) + SampleSmooth(map, uv + d * r * 0.5);
	}
	return v / 18.0;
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
	int3 p = int3(clamp(uv * screenSize, 0.0, screenSize - 1.0), 0);
	float2 sonar = sonarTexture.Load(p).xy;
	float hot = sonar.y;
	if (hot > 0.0 && sonarDepthTexture.Load(p).x < sceneDepthTexture.Load(p).x)
		hot = 0.0;
	float3 heat = hot > 0.0 ? Lookup(heatLookup, sonar.x) : 0.0;
	float3 cold = hot < 1.0 ? Lookup(sceneLookup, dot(scene, float3(0.299, 0.587, 0.114))) : 0.0;
	return lerp(cold, heat, saturate(hot));
}

// Must match the specialty/thermal_scope vertex shader's output signature exactly: it packs COLOR1 into v1.x and
// TEXCOORD0 into v1.yz. Declaring TEXCOORD0 alone puts it in v1.xy, which reads the vertex colour and U instead.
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

// The lens writes depth (techset depthWrite, no depth test) at the far plane: BO3 uses reversed Z, so 0.
// The ADS camera depth of field then treats the whole scope view as distant and in focus. Without it the
// lens kept the depth of the world behind it (or its own, if written) and got blurred by it.
float4 ps_main(const PixelInput input, out float depth : SV_Depth) : SV_TARGET0
{
	const float4 position = input.position;
	const float2 texCoord = input.texCoord;
	depth = 0.0;

#ifdef HOTRELOAD_TEST
	// shader_reload.ps1 -Defines HOTRELOAD_TEST: solid magenta, to check a live swap took. NO_SCENE / NO_ZOOM / NO_RELIEF / NO_RETICLE drop those layers, LENS_SIZE_DEBUG bands the lens's screen size
	return float4(1.0, 0.0, 1.0, 1.0);
#endif

	// Screen size from the resolved scene itself, rather than relying on a PerSceneConsts packoffset
	float2 screenSize;
	sceneTexture.GetDimensions(screenSize.x, screenSize.y);
	float2 screenUv = position.xy / screenSize;

	// Lens UV at the screen centre, minus the lens centre
	float2 toCentre = screenSize * 0.5 - position.xy;
	float2 eyeOffset = texCoord + ddx(texCoord) * toCentre.x + ddy(texCoord) * toCentre.y - 0.5;

	// Debug 1: eye offset, thresholded because the lens is emissive and tone mapping stretches mid values:
	//          red where |x| > 0.02, green where |y| > 0.02, blue always. Pure blue = centred
	// Debug 2: screen UV as colour (tone mapping brightens it, so it saturates well before the edges)
#ifdef ADSZ_DEBUG
	// Bands on adsZScale.x: red below 0.999, green below 0.9, blue below 0.5 (with cg_adsZScaleMax 1.01: ADS fraction
	// past 0.1, 0.33, 0.72)
	return float4(step(adsZScale.x, 0.999), step(adsZScale.x, 0.9), step(adsZScale.x, 0.5), 1.0);
#endif
	// Debug 5: adsZScale, red where x < 0.999 (EngineInAds), green where y < 0.999, blue where z < 0.999
	//          (to confirm the component; expect red to come in halfway through ADS and green/blue unused)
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

	// How far into ADS: the lens's on-screen radius (from the UV derivatives, as a fraction of screen height)
	// between its hip and full-ADS sizes. Drives the hip glass and the tunnel.
	float2 uvDx = ddx(texCoord);
	float2 uvDy = ddy(texCoord);
	float lensSize = 0.5 / sqrt(max(abs(uvDx.x * uvDy.y - uvDx.y * uvDy.x), 1e-12)) / screenSize.y;
	float hipSize = hipLensSize > 0.0 ? hipLensSize : 0.095;
	float adsSize = adsLensSize > 0.0 ? adsLensSize : 0.5;
	// On inverse size (which tracks the eye's distance to the eyepiece): the lens's size grows like 1/distance, so a
	// linear size range left almost all of it to the last moment of the raise
	float adsAmount = saturate((1.0 / hipSize - 1.0 / lensSize) / max(1.0 / hipSize - 1.0 / adsSize, 1e-3));
#ifdef USE_EXTRACAM
	// From weapon_tech: the engine's ADS fraction itself, whatever the lens's size on screen
	if (extraCamParam.w > 0.0)
		adsAmount = saturate(extraCamParam.z);
	// Debug 8: extraCamParam, red = ADS fraction, green = scope view size
	if (debugView > 7.5 && debugView < 8.5)
		return float4(saturate(extraCamParam.z), saturate(extraCamParam.w), 0.0, 1.0);
#endif
#ifdef ADS_DEBUG
	// Bands: red past 0.15 (the hand-over), green past 0.5, blue past 0.9
	return float4(step(0.15, adsAmount), step(0.5, adsAmount), step(0.9, adsAmount), 1.0);
#endif
	// Debug 6: the same bands from the material (no recompile); 7: lens size bands, red past 0.1, green past 0.15,
	// blue past 0.2 of screen height (to set the full-ADS lens size, cg03_w)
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
	float amount = pow(1 - distortion, 3.0) * 0.1;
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
	if (debugView > 8.5)
		return float4(1.0 - edge, edge, 0.0, 1.0);
	uv = saturate(uv);
	view.r = extracamTexture1.SampleLevel(extracamSampler, float2(uv.x + amount, uv.y), 0).r;
	view.g = extracamTexture1.SampleLevel(extracamSampler, uv, 0).g;
	view.b = extracamTexture1.SampleLevel(extracamSampler, float2(uv.x - amount, uv.y), 0).b;
	view *= edge;
#else
	float2 uv = saturate(((screenUv * 2 - 1) * zoom * distortion) * 0.5 + 0.5);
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

	// Reticle, drawn into the view so it only shows through the exit pupil. The reticle map darkens (MW's
	// multiply-blended black lines, always black); the glow map adds the reticle colour (illuminated parts, e.g. a red dot).
	float scale = reticleScale > 0.0 ? reticleScale : 1.0;
	float2 reticleUv = (texCoord - 0.5 - eyeOffset * reticleParallax) / scale + 0.5;
#ifndef NO_RETICLE
	if (InsideUnit(reticleUv))
	{
		float dark = reticleMap.Sample(normalSampler, reticleUv);
		view *= 1.0 - dark;
		float lit = reticleGlowMap.Sample(normalSampler, reticleUv);
		view = lerp(view, reticleTint.rgb, lit) + reticleTint.rgb * lit * reticleGlow;
	}
#endif

	// Exit pupil: vignette times the eye relief mask, slid by the eye offset. The tunnel: far from the eyepiece
	// (small lens on screen) the pupil is small, and it opens to the full relief scale at full ADS.
	float vignette = SampleSmooth(vignetteMap, texCoord);
	// Eye relief scale grows the mask so its clear area can match a larger reticle opening (0 means 1)
	// Squared so the view stays a peephole for most of the raise and opens up at the end
	float reliefScale = (eyeReliefScale > 0.0 ? eyeReliefScale : 1.0) * lerp(0.3, 1.0, adsAmount * adsAmount);
	// Cylinder: where the eye's line of sight to the lens centre ends up at the far end of a virtual tube, so the
	// pupil follows the scope's own tilt and roll and only centres once you look straight down it. The lens plane's
	// axes come from the camera-relative position (OFFPOSITION) and UV derivatives; T and B are the lens's U and V
	// in world units (a UV span of 1 is the lens's diameter). TUBE_LENGTH is in lens diameters.
	const float TUBE_LENGTH = 3.0;
	float3 P = input.offPosition;
	float3 dp1 = ddx(P);
	float3 dp2 = ddy(P);
	float uvDet = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
	float3 T = (dp1 * uvDy.y - dp2 * uvDx.y) / uvDet;
	float3 B = (dp2 * uvDx.x - dp1 * uvDy.x) / uvDet;
	float3 N = normalize(cross(T, B));
	float3 toLensCentre = normalize(P + T * (0.5 - texCoord.x) + B * (0.5 - texCoord.y));
	float3 tubeEnd = toLensCentre * (TUBE_LENGTH * length(T) / max(abs(dot(toLensCentre, N)), 0.05));
	// Negated: the far opening shows on the side the tube points towards
	float2 tubeOffset = -float2(dot(tubeEnd, T) / dot(T, T), dot(tubeEnd, B) / dot(B, B));
#ifdef USE_EXTRACAM
	// The frame above comes from derivatives, constant over each triangle; the lens meshes aren't flat, so the offset
	// jumped from triangle to triangle and the relief mask's falloff showed the triangulation (diamond facets, worst
	// over a bright sky). At full ADS the eye is centred and the offset should be ~0 anyway, so with the engine's ADS
	// fraction from weapon_tech it fades out over the end of the raise (the crescent still comes in while raising).
	// The stock thermal_scope vertex shader's normal / tangent outputs don't line up with the lens (no smooth frame).
	if (extraCamParam.w > 0.0)
		tubeOffset *= 1.0 - smoothstep(0.75, 1.0, saturate(extraCamParam.z));
#endif
#ifdef SCREEN_OFFSET
	// The old way: the screen centre (aim point) on the lens, which ignores the scope's own angle
	tubeOffset = eyeOffset;
#endif
	float2 reliefUv = (texCoord - 0.5 - tubeOffset * eyeReliefStrength) / reliefScale + 0.5;
	float relief = InsideUnit(reliefUv) ? SampleSoft(eyeReliefMap, reliefUv) : eyeReliefMap.Sample(normalSampler, float2(0.0, 0.0));
#ifdef NO_RELIEF
	relief = 1.0;
#endif
	float pupil = lerp(1.0, vignette * relief, lens);
	// Steeper tail: the scene is HDR, so a bright light at a few percent pupil still showed through the dark tube
	pupil *= smoothstep(0.0, 0.1, pupil);

	// Hand-over with the lit hip lens underneath. Before it the stencil masks are off (blak_scope_stencil_mask_ads),
	// the hip lens is in the scene, and the lens draws nothing, so only the real hip lens shows. After it the masks
	// cut the hip lens and gun parts out, the lens is opaque, and it draws its own dark glass around the exit pupil,
	// fading to the black of the tube by full ADS.
	// It triggers on centring (the eye offset), which happens early in the raise; the lens's size only jumps at
	// the very end. Centring alone also fired in hip (first raise, scopes that sit near the centre), so the engine
	// has to be in ADS too (EngineInAds). Keep this logic equal in both shaders.
	const float HANDOVER_OFFSET = 0.8;
	const float MASK_FROM = 0.15;
	bool handedOver = EngineInAds() && (length(eyeOffset) < HANDOVER_OFFSET || adsAmount > MASK_FROM);
	float handOver = adsAmount;
	float3 reflection = sceneTexture.Sample(normalSampler, screenUv).rgb;
	float highlight = exp(-dot(texCoord - float2(0.34, 0.3), texCoord - float2(0.34, 0.3)) * 30.0);
	// Small values: the lens is emissive, so exposure brightens these a lot
	float3 glass = reflection * 0.005 + float3(0.0006, 0.0009, 0.0012) + highlight * 0.008;
	float3 col = lerp(glass * (1.0 - handOver) * lens, view, pupil);
	float alpha = (lens > 0.0 && !handedOver) ? 0.0 : 1.0;

	// Dirt
	float4 dirt = dirtMap.Sample(normalSampler, texCoord);
	col = lerp(col, dirt.rgb, saturate(dirt.a * dirtStrength) * lens);

	return float4(col, alpha);
}
