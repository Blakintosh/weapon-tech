// The engine crosshair as UI models, so the map's LUI can draw its own (Karelia's WeaponReticle), and a switch LUI flips
// to stop the engine drawing it. Moved here from T7Overcharged's reticle_models component (2026-10-26), which was
// Enhanced only; this one runs on both supported exes. OPT-IN: nothing is hooked without reticle_lui=1.
//
// Models, all under hudItems.reticle on controller 0 (the same names as reticle_models.cpp, so the map's widgets read
// them unchanged). Sizes and positions are LUI units (1280x720) relative to the screen centre:
//
//   useLUI         written by LUI. Non-zero stops the engine drawing the crosshair. Everything below is published either
//                  way: publishing alone never hides the stock crosshair, a widget has to set this.
//   visible        the engine would draw some part of the crosshair this frame
//   x, y           crosshair centre (moves with cg_crosshairDynamic and the ADS pitch offset)
//   scale          the engine's ADS shrink: 1 in hip, down to 0.5 as adsCrosshairInFrac runs
//   centreImage / centreSize / centreVisible     the weapon's reticleCenter, scale applied, drawn this frame
//   sideImage / sideSize / sideOffset / sideAlpha / sideVisible
//                  reticleSide: the engine draws it four times (as-is on top, then turned 90 / 180 / 270 clockwise),
//                  sideOffset is the centre-to-inner-edge distance, sideAlpha fades with the spread
//   spread         0 (settled) .. 1 (max spread), the engine's aimSpreadScale; spreadDegrees the cone before the ADS scale
//   adsFraction    0 hip .. 1 aimed;  cooking: a cookable grenade is held (the engine drew its cook-off reticle)
//   weapon, fireType, weaponClass, weaponState, aspect (the real viewport's width / height)
//   isReloading / isFiring / isRechambering / isSwitching / isMelee
//
// CG_DrawCrosshair and the functions that draw the centre, sides and cook-off reticle can't be wrapped: each decrypts
// the cg pointer with a key that includes its own return address and checks for a direct call. So the plain helpers
// they call are redirected at the call sites inside them, and the site says which part is drawing:
//
//   CG_ShouldDrawCrosshair   CG_DrawCrosshair's first call: the frame boundary, and cg / ps
//   ScrPlace_ApplyRect       every reticle quad: positions and sizes (centre, cook-off, sides)
//   CG_DrawRotatedPic        the side and cook-off pieces: alpha, and dropped when LUI draws
//   CG_DrawReticleCenterAds  the centre while it shrinks into ADS: dropped when LUI draws
//
// The centre dot writes its render command itself, so when LUI draws, its rect is collapsed to zero size instead.
//
// Config: reticle_lui=0|1 (start only), reticle_debug=1 (a short trace in weapon_tech.log), reticle_test_hide=1 (tests:
// hide the engine crosshair as if LUI had set useLUI).
#pragma once

namespace
{
	// Enhanced values; bo3_retail.h sets retail's.
	uintptr_t kRtShouldDraw = 0x77AD90, kRtCenterAds = 0x774FA0, kRtApplyRect = 0x1493770, kRtRotatedPic = 0x787B90;
	uintptr_t kRtGetSpread = 0x27A8630;   // BG_GetSpreadForWeapon(ps, weapon, float *min, float *max)
	uintptr_t kRtModelNodes = 0x186CD220;  // UI model nodes: 40 bytes, value type at +8 (1 bool, 3 int, 4 real), value at +16
	uintptr_t kRtSetReal = 0x21353F0, kRtSetString = 0x2135440;  // (u16 model, value)
	// the call sites, per part of the crosshair
	enum RtPart { kRtCentre, kRtCookOff, kRtSides, kRtParts };
	constexpr int kRtMaxSites = 12;
	uintptr_t kRtApplySites[kRtParts][kRtMaxSites] = {
	    {0x776A78},
	    {0x7787D0, 0x778878, 0x77893B, 0x7789EE, 0x778A9B, 0x778B58, 0x778C05, 0x778CCF},
	    {0x77AA58, 0x77AB19, 0x77ABCA, 0x77AC7E}};
	int kRtApplyCount[kRtParts] = {1, 8, 4};
	uintptr_t kRtRotatedSites[kRtParts][kRtMaxSites] = {
	    {},
	    {0x77882C, 0x7788C4, 0x778993, 0x778A42, 0x778AF5, 0x778BA5, 0x778C5C, 0x778D1A},
	    {0x77AAB6, 0x77AB71, 0x77AC22, 0x77ACD6}};
	int kRtRotatedCount[kRtParts] = {0, 8, 4};
	uintptr_t kRtCenterAdsSite = 0x781C51, kRtShouldDrawSite = 0x77C899;  // both in CG_DrawCrosshair
	// Retail draws each cook-off / side piece through one wrapper (ApplyRect, then the rotated draw) and the centre dot
	// through a stretch-pic (ApplyRect, then its render command; nothing at alpha 0), so there the hooks sit on those
	// calls instead (0 on Enhanced, which calls the helpers directly).
	uintptr_t kRtQuad = 0, kRtCentrePic = 0, kRtCentrePicSite = 0;
	uintptr_t kRtQuadSites[kRtParts][kRtMaxSites] = {};
	int kRtQuadCount[kRtParts] = {};

	// cg_t / playerState_t / WeaponVariantDef / WeaponDef / GfxImage / ScreenPlacement
	constexpr size_t kRtCgAdsIn = 1206060, kRtCgTanHalfFovX = 1252716, kRtCgTanHalfFovY = 1252720;
	constexpr size_t kRtPsWeaponState = 92, kRtPsAdsFraction = 764, kRtPsAimSpreadScale = 2936;
	constexpr size_t kRtVariantDef = 24;
	constexpr size_t kRtDefWeapClass = 112, kRtDefFireType = 128, kRtDefReticleCenter = 1752, kRtDefReticleSide = 1760,
	                 kRtDefCenterSize = 1768, kRtDefSideSize = 1772, kRtDefMinOfs = 1776, kRtDefHipSidePos = 3596,
	                 kRtDefAdsAimPitch = 4604, kRtDefAdsInFrac = 4608, kRtDefAdsOutFrac = 4612;
	constexpr size_t kRtImageName = 0xF8, kRtPlacementViewport = 0x40;
	// The engine lays the crosshair out on a 640x480 virtual screen, LUI on 1280x720; both scale by height.
	constexpr float kRtVirtualToLui = 720.0f / 480.0f;

	bool g_rtEnable, g_rtDebug, g_rtTestHide, g_rtInstalled;

	bool ParseReticleLine(const char *line, bool &known)
	{
		known = false;
		if (strncmp(line, "reticle_", 8) != 0)
			return true;
		known = true;
		const char *eq = strchr(line, '=');
		if (!eq)
			return false;
		const char *v = eq + 1;
		auto is = [&](const char *k) { return static_cast<size_t>(eq - line) == strlen(k) && !strncmp(line, k, eq - line); };
		if (is("reticle_lui"))
			return (g_rtEnable = atoi(v) != 0), true;
		if (is("reticle_debug"))
			return (g_rtDebug = atoi(v) != 0), true;
		if (is("reticle_test_hide"))
			return (g_rtTestHide = atoi(v) != 0), true;
		return false;
	}

	template <typename T> T RtRead(const uint8_t *base, size_t off)
	{
		T v;
		memcpy(&v, base + off, sizeof(T));
		return v;
	}

	int g_rtLogBudget = 200;
	void RtLog(const char *fmt, ...)
	{
		if (!g_rtDebug || g_rtLogBudget <= 0)
			return;
		g_rtLogBudget--;
		char line[1024];
		va_list a;
		va_start(a, fmt);
		vsnprintf(line, sizeof(line), fmt, a);
		va_end(a);
		Log("reticle: %s", line);
	}

	// What the engine's crosshair did during one CG_DrawCrosshair call.
	struct RtFrame
	{
		uint8_t *cg, *ps;
		bool centerDrawn;
		float centerX, centerY, centerW;
		bool centerAdsDrawn;
		float centerAdsSize;
		bool cooking;
		int sideRects;
		float sideX[4], sideY[4], sideW[4];
		bool sidesDrawn;
		float sideAlpha;
	} g_rtFrame;
	bool g_rtSuppress;
	const uint8_t *g_rtPlacement;

	// Model indices, rebuilt whenever the controller's root model changes (new map, UI reset).
	struct RtModels
	{
		uint16_t root;
		uint16_t useLui, visible, x, y, scale;
		uint16_t centerImage, centerSize, centerVisible;
		uint16_t sideImage, sideSize, sideOffset, sideAlpha, sideVisible;
		uint16_t spread, spreadDegrees, adsFraction, cooking;
		uint16_t weapon, fireType, weaponClass, weaponState, aspect;
		uint16_t isReloading, isFiring, isRechambering, isSwitching, isMelee;
	} g_rtModel;

	using RtCreateFn = uint16_t(__fastcall *)(uint16_t, const char *, bool, int);
	using RtSetIntFn = bool(__fastcall *)(uint16_t, int);
	using RtSetRealFn = bool(__fastcall *)(uint16_t, float);
	using RtSetStringFn = bool(__fastcall *)(uint16_t, const char *);

	bool RtEnsureModels()
	{
		if (!InspectHudRootsOk())
			return false;
		const uint16_t root = At<uint16_t>(kInsHudRoots)[0];
		if (!root)
			return false;
		const auto create = reinterpret_cast<RtCreateFn>(At<uint8_t>(kInsHudCreateModel));
		auto make = [&](const char *name) {
			char path[64];
			snprintf(path, sizeof(path), "hudItems.reticle.%s", name);
			return create(root, path, true, 0);
		};
		// The root keeps its index across a map change, but the tree under it can be rebuilt, which leaves cached indices
		// pointing at other nodes: two lookups a frame keep them honest.
		RtModels &m = g_rtModel;
		if (root == m.root && make("useLUI") == m.useLui && make("isMelee") == m.isMelee)
			return true;
		if (m.root)
			RtLog("models stale (root %u -> %u, useLUI %u), recreating", m.root, root, m.useLui);
		m.root = root;
		m.useLui = make("useLUI"), m.visible = make("visible"), m.x = make("x"), m.y = make("y"), m.scale = make("scale");
		m.centerImage = make("centreImage"), m.centerSize = make("centreSize"), m.centerVisible = make("centreVisible");
		m.sideImage = make("sideImage"), m.sideSize = make("sideSize"), m.sideOffset = make("sideOffset");
		m.sideAlpha = make("sideAlpha"), m.sideVisible = make("sideVisible");
		m.spread = make("spread"), m.spreadDegrees = make("spreadDegrees"), m.adsFraction = make("adsFraction");
		m.cooking = make("cooking"), m.weapon = make("weapon"), m.fireType = make("fireType");
		m.weaponClass = make("weaponClass"), m.aspect = make("aspect"), m.weaponState = make("weaponState");
		m.isReloading = make("isReloading"), m.isFiring = make("isFiring"), m.isRechambering = make("isRechambering");
		m.isSwitching = make("isSwitching"), m.isMelee = make("isMelee");
		Log("reticle: models created under root %u", root);
		return true;
	}

	// Whatever LUI stored in useLUI: a bool, an int or a real.
	bool RtModelTruthy(uint16_t index)
	{
		if (!index)
			return false;
		const uint8_t *node = At<uint8_t>(kRtModelNodes) + 40 * static_cast<size_t>(index);
		switch (RtRead<int>(node, 8))
		{
		case 1:
			return node[16] != 0;
		case 3:
			return RtRead<int>(node, 16) != 0;
		case 4:
			return RtRead<float>(node, 16) != 0.0f;
		default:
			return false;
		}
	}

	// Image names touch memory we don't own: each image is checked once and cached (one cache per reticle).
	struct RtImageName
	{
		const uint8_t *image = nullptr;
		const char *name = "";
		const char *Get(const uint8_t *next)
		{
			if (!next)
				return "";
			if (next != image)
			{
				image = next, name = "";
				if (FastReadable(next + kRtImageName, sizeof(char *)))
				{
					const char *c = RtRead<const char *>(next, kRtImageName);
					if (FastReadable(c, 1))
						name = c;
				}
			}
			return name;
		}
	} g_rtCenterName, g_rtSideName;

	float g_rtLastInnerEdge;

	void RtPublish()
	{
		if (!RtEnsureModels())
			return;
		const auto setInt = reinterpret_cast<RtSetIntFn>(At<uint8_t>(kInsHudSetInt));
		const auto setReal = reinterpret_cast<RtSetRealFn>(At<uint8_t>(kRtSetReal));
		const auto setString = reinterpret_cast<RtSetStringFn>(At<uint8_t>(kRtSetString));
		const RtFrame &f = g_rtFrame;
		const RtModels &m = g_rtModel;

		uint8_t *ps = f.ps;
		const uint64_t weapon = ps ? reinterpret_cast<uint64_t (*)(uint8_t *)>(At<uint8_t>(kGetViewmodelWeapon))(ps) : 0;
		const uint8_t *variant = (weapon & 0x1FF) ? At<uint8_t *>(kWeaponVariants)[weapon & 0x1FF] : nullptr;
		const uint8_t *def = variant ? RtRead<const uint8_t *>(variant, kRtVariantDef) : nullptr;
		const float centerBase = def ? static_cast<float>(RtRead<int>(def, kRtDefCenterSize)) : 0.0f;
		const float sideBase = def ? static_cast<float>(RtRead<int>(def, kRtDefSideSize)) : 0.0f;

		// The ADS shrink as CG_DrawCrosshair works it out: nothing until the last adsCrosshairInFrac (OutFrac on the way
		// out) of the ADS lerp, then down to half size; the same stretch lifts the crosshair by adsAimPitch.
		const float adsFraction = ps ? RtRead<float>(ps, kRtPsAdsFraction) : 0.0f;
		float scale = 1.0f, adsY = 0.0f;
		if (def && f.cg)
		{
			const float frac = RtRead<float>(def, RtRead<int>(f.cg, kRtCgAdsIn) ? kRtDefAdsInFrac : kRtDefAdsOutFrac);
			const float into = adsFraction - (1.0f - frac);
			const float tanX = RtRead<float>(f.cg, kRtCgTanHalfFovX);
			if (into > 0.0f && frac > 0.0f)
			{
				const float t = into / frac;
				scale = 1.0f - t * 0.5f;
				if (tanX > 0.0f)
					adsY = tanf(RtRead<float>(def, kRtDefAdsAimPitch) * 0.017453292f) * (t * 240.0f / tanX);
			}
		}
		// Where the engine put it, when it drew one: the top piece is centred on it horizontally, the right one
		// vertically, the centre dot both ways.
		float x = 0.0f, y = adsY;
		if (f.sidesDrawn && f.sideRects >= 2)
			x = f.sideX[0] + f.sideW[0] * 0.5f, y = f.sideY[1] + f.sideW[1] * 0.5f;
		else if (f.centerDrawn)
			x = f.centerX + f.centerW * 0.5f, y = f.centerY + f.centerW * 0.5f;

		static float s_aspect;
		if (g_rtPlacement)
		{
			const float w = RtRead<float>(g_rtPlacement, kRtPlacementViewport), h = RtRead<float>(g_rtPlacement, kRtPlacementViewport + 4);
			if (w > 0.0f && h > 0.0f)
			{
				setReal(m.aspect, w / h);
				if (w / h != s_aspect)
					s_aspect = w / h, RtLog("viewport %.0fx%.0f, aspect %.4f", w, h, s_aspect);
			}
		}
		const bool visible = f.centerDrawn || f.centerAdsDrawn || f.sidesDrawn || f.cooking;
		setInt(m.visible, visible ? 1 : 0);
		setInt(m.centerVisible, f.centerDrawn || f.centerAdsDrawn ? 1 : 0);
		setInt(m.sideVisible, f.sidesDrawn ? 1 : 0);
		setInt(m.cooking, f.cooking ? 1 : 0);
		setReal(m.x, x * kRtVirtualToLui);
		setReal(m.y, y * kRtVirtualToLui);
		setReal(m.scale, scale);
		if (f.sidesDrawn)
			setReal(m.sideAlpha, f.sideAlpha);
		if (!ps)
			return;

		const int state = RtRead<int>(ps, kRtPsWeaponState);
		setInt(m.weaponState, state);
		setInt(m.isSwitching, state >= 1 && state <= 5 ? 1 : 0);
		setInt(m.isFiring, state == 6 || state == 7 ? 1 : 0);
		setInt(m.isRechambering, state == 8 || state == 9 ? 1 : 0);
		setInt(m.isReloading, state >= 10 && state <= 20 ? 1 : 0);
		setInt(m.isMelee, state >= 21 && state <= 36 ? 1 : 0);
		const float spread = RtRead<float>(ps, kRtPsAimSpreadScale) / 255.0f;
		setReal(m.adsFraction, adsFraction);
		setReal(m.spread, spread);
		const char *weaponName = variant ? RtRead<const char *>(variant, 0) : nullptr;
		setString(m.weapon, weaponName ? weaponName : "");
		if (!def)
		{
			setString(m.centerImage, "");
			setString(m.sideImage, "");
			return;
		}
		setInt(m.fireType, RtRead<int>(def, kRtDefFireType));
		setInt(m.weaponClass, RtRead<int>(def, kRtDefWeapClass));
		const uint8_t *centerImage = RtRead<const uint8_t *>(def, kRtDefReticleCenter);
		const uint8_t *sideImage = RtRead<const uint8_t *>(def, kRtDefReticleSide);
		setString(m.centerImage, g_rtCenterName.Get(centerImage));
		setString(m.sideImage, g_rtSideName.Get(sideImage));
		setReal(m.centerSize, (f.centerAdsDrawn && !f.centerDrawn ? f.centerAdsSize : centerBase * scale) * kRtVirtualToLui);

		// The side layout as CG_DrawReticleSides works it out.
		float spreadMin = 0.0f, spreadMax = 0.0f;
		reinterpret_cast<void (*)(uint8_t *, uint64_t, float *, float *)>(At<uint8_t>(kRtGetSpread))(ps, weapon, &spreadMin, &spreadMax);
		const float spreadDegrees = spreadMin + (spreadMax - spreadMin) * spread;
		setReal(m.spreadDegrees, spreadDegrees);
		const float sideSize = sideBase * scale;
		const float minOffset = static_cast<float>(RtRead<int>(def, kRtDefMinOfs));
		const float hipSidePos = RtRead<float>(def, kRtDefHipSidePos);
		const float tanY = f.cg ? RtRead<float>(f.cg, kRtCgTanHalfFovY) : 0.0f;
		float spreadOffset = minOffset;
		if (tanY > 0.0f)
		{
			const float o = tanf(spreadDegrees * scale * 0.017453292f) * 240.0f / tanY;
			spreadOffset = o > minOffset ? o : minOffset;
		}
		const float innerEdge = spreadOffset - sideSize * hipSidePos + sideSize * 0.125f;
		setReal(m.sideSize, sideSize * kRtVirtualToLui);
		setReal(m.sideOffset, innerEdge * kRtVirtualToLui);

		// The right piece starts at the inner edge; the frame holds the previous frame's draw, so check it against the
		// previous frame's layout.
		static int s_mismatch;
		if (f.sidesDrawn && f.sideRects >= 2 && s_mismatch < 10)
		{
			const float engineEdge = f.sideX[1] - x;
			if (fabsf(engineEdge - g_rtLastInnerEdge) > 0.05f)
			{
				s_mismatch++;
				Log("reticle: side offset mismatch: engine %.3f, ours %.3f (spread %.3f, scale %.3f, engine scale %.3f)", engineEdge,
				    g_rtLastInnerEdge, spread, scale, sideBase > 0.0f ? f.sideW[0] / sideBase : 0.0f);
			}
		}
		g_rtLastInnerEdge = innerEdge;

		static int s_frames;
		if (++s_frames % 120 == 1)
			RtLog("vis %d centre %d/%d sides %d cook %d | x %.2f y %.2f scale %.3f | %s fireType %d state %d ads %.3f spread %.3f "
			      "(%.3f deg) | centre '%s' side '%s' size %.1f inner %.2f alpha %.3f engineEdge %.2f useLUI %d",
			      visible, f.centerDrawn, f.centerAdsDrawn, f.sidesDrawn, f.cooking, x, y, scale, weaponName ? weaponName : "?",
			      RtRead<int>(def, kRtDefFireType), state, adsFraction, spread, spreadDegrees, g_rtCenterName.Get(centerImage),
			      g_rtSideName.Get(sideImage), sideSize, innerEdge, f.sideAlpha, f.sideRects >= 2 ? f.sideX[1] - x : 0.0f, g_rtSuppress);
	}

	// ---- the redirected calls ----------------------------------------------------------------------------------------
	using RtShouldDrawFn = bool(__fastcall *)(uint8_t *, uint8_t *);
	using RtCenterAdsFn = int64_t(__fastcall *)(int, uint8_t *, float *, float, float, float);
	using RtApplyRectFn = void(__fastcall *)(void *, float *, float *, float *, float *, int, int);
	using RtRotatedPicFn = void(__fastcall *)(void *, float, float, float, float, float, float, const float *, void *, void *);
	// Every hook does something after calling the original, so the call is never a tail jump: a tail jump would leave the
	// engine's return address on the original's entry, and anything else hooked there (an older T7Overcharged with
	// reticle_models) would take the call for the crosshair's own and publish its empty capture over ours.
	volatile uint32_t g_rtCalls;
	RtShouldDrawFn g_rtShouldDraw;
	RtCenterAdsFn g_rtCenterAds;
	RtApplyRectFn g_rtApplyRect;
	RtRotatedPicFn g_rtRotatedPic;

	bool __fastcall RtShouldDrawHook(uint8_t *cg, uint8_t *ps)
	{
		RtPublish();  // the previous frame is complete: every part of it drew after this call
		g_rtFrame = {};
		g_rtFrame.cg = cg, g_rtFrame.ps = ps;
		g_rtSuppress = g_rtTestHide || RtModelTruthy(g_rtModel.useLui);
		const bool r = g_rtShouldDraw(cg, ps);
		g_rtCalls = g_rtCalls + 1;
		return r;
	}

	int64_t __fastcall RtCenterAdsHook(int lc, uint8_t *def, float *color, float x, float y, float scale)
	{
		if (def && RtRead<const uint8_t *>(def, kRtDefReticleCenter) && scale < 1.0f)
		{
			g_rtFrame.centerAdsDrawn = true;
			g_rtFrame.centerAdsSize = static_cast<float>(RtRead<int>(def, kRtDefCenterSize)) * (1.5f - scale);
		}
		if (g_rtSuppress)
			return 0;
		const int64_t r = g_rtCenterAds(lc, def, color, x, y, scale);
		g_rtCalls = g_rtCalls + 1;
		return r;
	}

	template <int Part> void __fastcall RtApplyRectHook(void *placement, float *x, float *y, float *w, float *h, int horz, int vert)
	{
		RtFrame &f = g_rtFrame;
		g_rtPlacement = static_cast<const uint8_t *>(placement);
		if (Part == kRtSides && f.sideRects < 4 && x && y && w)
		{
			f.sideX[f.sideRects] = *x, f.sideY[f.sideRects] = *y, f.sideW[f.sideRects] = *w;
			f.sideRects++;
		}
		else if (Part == kRtCentre && x && y && w)
			f.centerDrawn = true, f.centerX = *x, f.centerY = *y, f.centerW = *w;
		else if (Part == kRtCookOff)
			f.cooking = true;
		g_rtApplyRect(placement, x, y, w, h, horz, vert);
		if (Part == kRtCentre && g_rtSuppress && w && h)  // the centre dot builds its render command from this rect
			*w = 0.0f, *h = 0.0f;
	}

	template <int Part>
	void __fastcall RtRotatedPicHook(void *placement, float x, float y, float z, float w, float h, float angle, const float *color,
	                                 void *material, void *image)
	{
		if (Part == kRtSides)
			g_rtFrame.sidesDrawn = true, g_rtFrame.sideAlpha = color ? color[3] : 0.0f;
		if (g_rtSuppress)
			return;
		g_rtRotatedPic(placement, x, y, z, w, h, angle, color, material, image);
		g_rtCalls = g_rtCalls + 1;
	}

	// Retail's quad wrapper: (placement, x, y, z, w, h, horz, vert, angle, color, material, image), the rect and the
	// rotated draw in one; x, y, w are what ApplyRect gets on Enhanced.
	using RtQuadFn = void(__fastcall *)(void *, float, float, float, float, float, int, int, float, const float *, void *, void *);
	using RtCentrePicFn = void(__fastcall *)(void *, float, float, float, float, float, int, int, float, float, float, float,
	                                         const float *, void *, void *);
	RtQuadFn g_rtQuad;
	RtCentrePicFn g_rtCentrePic;

	template <int Part>
	void __fastcall RtQuadHook(void *placement, float x, float y, float z, float w, float h, int horz, int vert, float angle,
	                           const float *color, void *material, void *image)
	{
		RtFrame &f = g_rtFrame;
		g_rtPlacement = static_cast<const uint8_t *>(placement);
		if (Part == kRtSides)
		{
			if (f.sideRects < 4)
				f.sideX[f.sideRects] = x, f.sideY[f.sideRects] = y, f.sideW[f.sideRects] = w, f.sideRects++;
			f.sidesDrawn = true, f.sideAlpha = color ? color[3] : 0.0f;
		}
		else if (Part == kRtCookOff)
			f.cooking = true;
		if (g_rtSuppress)
			return;
		g_rtQuad(placement, x, y, z, w, h, horz, vert, angle, color, material, image);
		g_rtCalls = g_rtCalls + 1;
	}

	void __fastcall RtCentrePicHook(void *placement, float x, float y, float z, float w, float h, int horz, int vert, float s0,
	                                float t0, float s1, float t1, const float *color, void *material, void *image)
	{
		g_rtPlacement = static_cast<const uint8_t *>(placement);
		if (color && color[3] != 0.0f)  // as on Enhanced, where its rect isn't made at alpha 0
			g_rtFrame.centerDrawn = true, g_rtFrame.centerX = x, g_rtFrame.centerY = y, g_rtFrame.centerW = w;
		if (g_rtSuppress)
			return;
		g_rtCentrePic(placement, x, y, z, w, h, horz, vert, s0, t0, s1, t1, color, material, image);
		g_rtCalls = g_rtCalls + 1;
	}

	// Every site must be a call to its helper before anything is patched: a half-hooked crosshair would publish garbage.
	bool RtSiteOk(uintptr_t site, uintptr_t target)
	{
		const uint8_t *p = At<uint8_t>(site);
		int32_t rel = 0;
		if (!FastReadable(p, 5) || p[0] != 0xE8)
			return false;
		memcpy(&rel, p + 1, 4);
		return p + 5 + rel == At<uint8_t>(target);
	}

	void InstallReticle()
	{
		if (!g_rtEnable || g_rtInstalled || WtDebugSkip("reticle"))
			return;
		if (!WtExeSupported())
		{
			Log("reticle: unknown exe; not installed");
			return;
		}
		bool ok = RtSiteOk(kRtShouldDrawSite, kRtShouldDraw) && RtSiteOk(kRtCenterAdsSite, kRtCenterAds);
		for (int p = 0; p < kRtParts; p++)
		{
			for (int i = 0; i < kRtApplyCount[p]; i++)
				ok &= RtSiteOk(kRtApplySites[p][i], kRtApplyRect);
			for (int i = 0; i < kRtRotatedCount[p]; i++)
				ok &= RtSiteOk(kRtRotatedSites[p][i], kRtRotatedPic);
			for (int i = 0; i < kRtQuadCount[p]; i++)
				ok &= RtSiteOk(kRtQuadSites[p][i], kRtQuad);
		}
		if (kRtCentrePicSite)
			ok &= RtSiteOk(kRtCentrePicSite, kRtCentrePic);
		if (!ok || !InspectHudRootsOk() || !FastReadable(At<uint8_t>(kRtModelNodes), 64))
		{
			Log("reticle: the crosshair's call sites or the UI model tables aren't the expected ones; not installed");
			return;
		}
		g_rtApplyRect = reinterpret_cast<RtApplyRectFn>(At<uint8_t>(kRtApplyRect));
		g_rtRotatedPic = reinterpret_cast<RtRotatedPicFn>(At<uint8_t>(kRtRotatedPic));
		g_rtQuad = reinterpret_cast<RtQuadFn>(At<uint8_t>(kRtQuad));
		g_rtCentrePic = reinterpret_cast<RtCentrePicFn>(At<uint8_t>(kRtCentrePic));
		void *scratch;
		int n = 0;
		void *applyFns[kRtParts] = {reinterpret_cast<void *>(&RtApplyRectHook<kRtCentre>), reinterpret_cast<void *>(&RtApplyRectHook<kRtCookOff>),
		                            reinterpret_cast<void *>(&RtApplyRectHook<kRtSides>)};
		void *rotFns[kRtParts] = {reinterpret_cast<void *>(&RtRotatedPicHook<kRtCentre>), reinterpret_cast<void *>(&RtRotatedPicHook<kRtCookOff>),
		                          reinterpret_cast<void *>(&RtRotatedPicHook<kRtSides>)};
		void *quadFns[kRtParts] = {reinterpret_cast<void *>(&RtQuadHook<kRtCentre>), reinterpret_cast<void *>(&RtQuadHook<kRtCookOff>),
		                           reinterpret_cast<void *>(&RtQuadHook<kRtSides>)};
		if (kRtCentrePicSite)
			n += RedirectCall(kRtCentrePicSite, kRtCentrePic, reinterpret_cast<void *>(&RtCentrePicHook), &scratch, "reticle: centre dot");
		for (int p = 0; p < kRtParts; p++)
		{
			for (int i = 0; i < kRtQuadCount[p]; i++)
				n += RedirectCall(kRtQuadSites[p][i], kRtQuad, quadFns[p], &scratch, "reticle: crosshair piece");
			for (int i = 0; i < kRtApplyCount[p]; i++)
				n += RedirectCall(kRtApplySites[p][i], kRtApplyRect, applyFns[p], &scratch, "reticle: crosshair rect");
			for (int i = 0; i < kRtRotatedCount[p]; i++)
				n += RedirectCall(kRtRotatedSites[p][i], kRtRotatedPic, rotFns[p], &scratch, "reticle: crosshair piece");
		}
		n += RedirectCall(kRtCenterAdsSite, kRtCenterAds, reinterpret_cast<void *>(&RtCenterAdsHook), reinterpret_cast<void **>(&g_rtCenterAds),
		                  "reticle: ADS centre");
		// the frame boundary last: nothing publishes until every part is in
		n += RedirectCall(kRtShouldDrawSite, kRtShouldDraw, reinterpret_cast<void *>(&RtShouldDrawHook), reinterpret_cast<void **>(&g_rtShouldDraw),
		                  "reticle: crosshair frame");
		g_rtInstalled = true;
		Log("reticle: on: %d call sites redirected; hudItems.reticle.* published every frame, the engine crosshair hidden while "
		    "LUI sets hudItems.reticle.useLUI", n);
	}
}
