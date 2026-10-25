#pragma once
// Scope as a second view (Enhanced only, proof of concept): the scope's magnified view renders through BO3's own
// extracam (a second scene view in the same frame, into a fixed-size target that materials sample as
// extracamTexture1), and the lens material (blak_scope_lens_extracam) shows it. The main view keeps the hip FOV
// while aimed. Research and addresses: docs/research/EXTRACAM_SCOPE.md.
//
//   scopeview=<weapon>[,<size>[,<zoom>]]   the weapon's scope renders as a second view into a <size> x <size> target
//                                          that the lens shows one texel per scene pixel around the screen centre
//                                          (native resolution); 0 (default) = scopeview_cover x the scene height.
//                                          <zoom> = its lens material's Zoom (cg01_z, default 1.8): the lens shows the
//                                          engine's ADS view / zoom
//   scopeview_cover=<f>                    the target's size as a fraction of the scene height (default 0.6); past
//                                          its edge the lens is black, so it must cover the lens at full ADS (set the
//                                          lens material's full-ADS lens size, cg03_w, to its size on screen)
//   scopeview_hipfov=0|1                   1 (default): the main view doesn't zoom while aimed: the weapon variant's
//                                          ADS focal lengths are set to the hip one, and the lens gets the weapon's
//                                          own magnification (x zoom) instead
//   scopeview_adszoom=<x>                  with hipfov: the main view still zooms this much while aimed (default 1 =
//                                          not at all; 1.2 = 20%)
//   scopeview_mainfov=<deg>                with hipfov: at full ADS the main view (and so the gun) is at this absolute FOV, whatever
//                                          the hip FOV is, in cg_fov's convention (4:3 horizontal). MW2019 authors it per
//                                          optic as scene.adsZoomFov0 (ACOG 25..32, sniper scopes 15..23; docs/research/
//                                          IW8_ADS_ALIGN.md section 7). 0 (default) = off: scopeview_adszoom applies.
//                                          Per weapon: mainfov=
//   scopeview_zoomin=<f>, scopeview_zoomout=<f>   the ADS zoom window: the FOV zoom runs over the last <f> of the ADS fraction
//                                          (BO3 weapons carry adsZoomInFrac / adsZoomOutFrac, 0.5 / 0.4 by default). MW2019
//                                          only applies its window to weapons with a scope overlay: every other weapon zooms
//                                          over the whole ADS (1 / 1). 0 (default) = leave the weapon's own. Per weapon:
//                                          zoomin=, zoomout=
//   scopeview_back=<units>                 with hipfov: at full ADS the gun is this much farther from the eye
//                                          (default 0; negative = nearer), for the scope's size on screen
//   scopeview_adsres=<percent>             the world renders at this scene resolution at full ADS (default 0 = off),
//                                          the scope view still native (bo3_scopeview_res.h); the lens material's
//                                          scope view size (cg04_z) must equal scopeview_cover
//   scopeview_idlefov=<deg>                extracam FOV out of ADS (default 0.5): it keeps rendering, so its render
//                                          targets stay allocated (no hitch on the next ADS), but culls everything
//   scopeview_entity=<n>                   the entity the extracam is anchored to (default 0, the local player); the
//                                          engine only runs an extracam whose entity is valid. -1 = leave it alone
//                                          (a script's SetExtraCam already anchored it)
//   scopeview_viewmodel=0|1                1: the scope view draws the gun too (default 0: it doesn't, which at
//                                          high zoom put magnified gun parts in the lens)
//   scopeview_forward=<units>              the scope view starts this far ahead of the eye (on the view axis, so the
//                                          aim point is unchanged), so the gun is behind it: in the scope view the
//                                          gun is drawn as world geometry. Default 40: at 24 the india's bolt cycle
//                                          swung the gun into view. Anything nearer than this is not in the scope
//   scopeview_debug=0|1                    log the extracam state once a second while the weapon is held
//
// How: CG_DrawActiveFrame copies each extracam's entity pose into its entry (0x140605D70), then decides whether an
// extra pass runs (0x14060A870), builds the image list and submits the main view. The call to 0x14060A870 is
// redirected to a thunk that runs ScopeViewFrame and tail-jumps on, so the game's caller check (it decrypts cg
// differently depending on its return address) still sees the game's own call site. ScopeViewFrame then:
//   - points extracam 0 at the main view (origin cg+0x131D78, angles cg+0x2D88E0), creates its image if none
//   - keeps the main view unzoomed: the weapon variant's ADS focal lengths (variant+0x22C) at the hip focal length
//     (refdef cg+0x131CF0 +0x3C), so CG_CalcFov itself gives the hip FOV. Writing the refdef's tangents this late
//     doesn't work: the frame's projection is already built (only the crosshair spread followed them)
//   - gives the extracam the weapon's own ADS view (tangent ~ 1 / focal length) / zoom over size / scene height half
//     screen heights (square target, square frustum at the default aspect dvar 0x00D31D5F = 1)
#include <cmath>
#include "bo3_scopeview_res.h"

namespace
{
	struct ScopeViewWeapon
	{
		char weapon[64];
		int size;
		float zoom;
		// per weapon (back=, cover=, adszoom=, forward= on the line); NaN = the scopeview_* default
		float back, cover, adsZoom, forward, mainFov, zoomIn, zoomOut;
	};
	float SvOr(float v, float def) { return v == v ? v : def; }
	ScopeViewWeapon g_svWeapons[64];
	int g_svCount;
	bool g_svEnable = true, g_svHipFov = true, g_svDebug, g_svViewmodel;
	float g_svMainFov = 0.0f, g_svZoomIn = 0.0f, g_svZoomOut = 0.0f;
	float g_svAdsZoom = 1.0f, g_svIdleFov = 0.5f, g_svForward = 40.0f, g_svBack = 0.0f, g_svCover = 0.6f;
	int g_svEntity = 0;
	bool g_svInstalled;

	bool ParseScopeViewLine(const char *line, bool &known)
	{
		known = strncmp(line, "scopeview", 9) == 0;
		if (!known)
			return true;
		const char *v = strchr(line, '=');
		if (!v)
			return false;
		v++;
		if (strncmp(line, "scopeview=", 10) == 0)
		{
			// <weapon>[,<size>[,<zoom>]] then any of back=, cover=, adszoom=, forward=, mainfov=
			ScopeViewWeapon w = {};
			w.size = 0;
			w.zoom = 1.8f;
			w.back = w.cover = w.adsZoom = w.forward = w.mainFov = w.zoomIn = w.zoomOut = NAN;
			char buf[256];
			strncpy_s(buf, v, _TRUNCATE);
			char *ctx = nullptr;
			int field = 0;
			for (char *t = strtok_s(buf, ",", &ctx); t; t = strtok_s(nullptr, ",", &ctx), field++)
			{
				while (*t == ' ')
					t++;
				if (field == 0)
				{
					strncpy_s(w.weapon, t, _TRUNCATE);
					w.weapon[strcspn(w.weapon, " ")] = 0;
					continue;
				}
				float f;
				const char *eq = strchr(t, '=');
				if (!eq)
				{
					if (field == 1 && sscanf_s(t, "%d", &w.size) == 1)
						continue;
					if (field == 2 && sscanf_s(t, "%f", &w.zoom) == 1)
						continue;
					return false;
				}
				if (sscanf_s(eq + 1, "%f", &f) != 1)
					return false;
				if (!strncmp(t, "back=", 5))
					w.back = f;
				else if (!strncmp(t, "cover=", 6) && f > 0.05f && f <= 2.0f)
					w.cover = f;
				else if (!strncmp(t, "adszoom=", 8) && f >= 1.0f)
					w.adsZoom = f;
				else if (!strncmp(t, "forward=", 8))
					w.forward = f;
				else if (!strncmp(t, "zoomin=", 7) && f >= 0.0f && f <= 1.0f)
					w.zoomIn = f;
				else if (!strncmp(t, "zoomout=", 8) && f >= 0.0f && f <= 1.0f)
					w.zoomOut = f;
				else if (!strncmp(t, "mainfov=", 8) && (f == 0.0f || (f >= 20.0f && f <= 150.0f)))
					w.mainFov = f;
				else
					return false;
			}
			if (!w.weapon[0] || (w.size != 0 && (w.size < 64 || w.size > 4096)) || w.zoom <= 0.0f)
				return false;
			for (int i = 0; i < g_svCount; i++)
				if (strcmp(g_svWeapons[i].weapon, w.weapon) == 0)
					return g_svWeapons[i] = w, true;
			if (g_svCount >= 64)
				return false;
			g_svWeapons[g_svCount++] = w;
			return true;
		}
		if (strncmp(line, "scopeview_hipfov=", 17) == 0)
			return g_svHipFov = atoi(v) != 0, true;
		if (strncmp(line, "scopeview_idlefov=", 18) == 0)
			return sscanf_s(v, "%f", &g_svIdleFov) == 1 && g_svIdleFov > 0.0f;
		if (strncmp(line, "scopeview_entity=", 17) == 0)
			return sscanf_s(v, "%d", &g_svEntity) == 1;
		if (strncmp(line, "scopeview_forward=", 18) == 0)
			return sscanf_s(v, "%f", &g_svForward) == 1;
		if (strncmp(line, "scopeview_adszoom=", 18) == 0)
			return sscanf_s(v, "%f", &g_svAdsZoom) == 1 && g_svAdsZoom >= 1.0f;
		if (strncmp(line, "scopeview_mainfov=", 18) == 0)
			return sscanf_s(v, "%f", &g_svMainFov) == 1 && (g_svMainFov == 0.0f || (g_svMainFov >= 20.0f && g_svMainFov <= 150.0f));
		if (strncmp(line, "scopeview_zoomin=", 17) == 0)
			return sscanf_s(v, "%f", &g_svZoomIn) == 1 && g_svZoomIn >= 0.0f && g_svZoomIn <= 1.0f;
		if (strncmp(line, "scopeview_zoomout=", 18) == 0)
			return sscanf_s(v, "%f", &g_svZoomOut) == 1 && g_svZoomOut >= 0.0f && g_svZoomOut <= 1.0f;
		if (strncmp(line, "scopeview_back=", 15) == 0)
			return sscanf_s(v, "%f", &g_svBack) == 1;
		if (strncmp(line, "scopeview_adsdetail=", 20) == 0)
			return sscanf_s(v, "%f", &g_svAdsDetail) == 1 && g_svAdsDetail >= 0.0f && g_svAdsDetail <= 2.0f;
		if (strncmp(line, "scopeview_adsres=", 17) == 0)
			return sscanf_s(v, "%d", &g_svAdsRes) == 1 && g_svAdsRes >= 0 && g_svAdsRes <= 100;
		if (strncmp(line, "scopeview_cover=", 16) == 0)
			return sscanf_s(v, "%f", &g_svCover) == 1 && g_svCover > 0.05f && g_svCover <= 2.0f;
		if (strncmp(line, "scopeview_viewmodel=", 20) == 0)
			return g_svViewmodel = atoi(v) != 0, true;
		if (strncmp(line, "scopeview_debug=", 16) == 0)
			return g_svDebug = atoi(v) != 0, true;
		known = false;
		return true;
	}

	void SvRestoreOptics();

	// Live reload (bo3_additive.h ApplyTuningText): every scopeview line again from the whole text, from the defaults
	// (scopeview_viewmodel only applies at load). A weapon only gets the scope view if the hooks went in at load.
	void ScopeViewReloadText(const char *text)
	{
		if (FeatOff(kFtScopeView))
			return;
		const bool viewmodel = g_svViewmodel;
		SvRestoreOptics();  // re-patched from the new lines on the next frame
		g_svCount = 0;
		g_svHipFov = true, g_svDebug = false;
		g_svAdsZoom = 1.0f, g_svIdleFov = 0.5f, g_svForward = 40.0f, g_svBack = 0.0f, g_svCover = 0.6f;
		g_svMainFov = g_svZoomIn = g_svZoomOut = 0.0f;
		g_svEntity = 0;
		const int adsRes = g_svAdsRes;
		g_svAdsRes = 0;
		g_svAdsDetail = 1.0f;
		char line[256];
		for (const char *p = text; (p = NextCfgLine(p, line, sizeof(line))) != nullptr;)
		{
			line[strcspn(line, "\r\n")] = 0;
			bool known;
			if (!ParseScopeViewLine(line, known))
				Log("scopeview: live reload: bad line '%s'", line);
		}
		g_svViewmodel = viewmodel;
		if (g_svAdsRes != adsRes && !g_svResInstalled && g_svAdsRes > 0 && g_svAdsRes < 100)
			Log("scopeview: live: scopeview_adsres needs a restart (it wasn't on at load)");
		Log("scopeview: live: %d weapon(s), cover %.2f, back %.1f, forward %.1f, hip FOV %d", g_svCount, g_svCover, g_svBack,
		    g_svForward, g_svHipFov);
	}

	// Enhanced addresses (EXTRACAM_SCOPE.md)
	constexpr uintptr_t kSvCallDecide = 0x11C96B8;  // CG_DrawActiveFrame: call 0x14060A870 (extra pass needed?)
	constexpr uintptr_t kSvDecide = 0x60A870;
	constexpr uintptr_t kSvCreateImage = 0x1D7F6A0;  // (w, h, format, flags, name): render-target image from the pool
	constexpr size_t kSvCgExtraCams = 0x2D8AE0, kSvXcEntity = 0x18, kSvXcFov = 0x1C, kSvXcWidth = 0x20, kSvXcHeight = 0x24,
	                 kSvXcImage = 0x160;
	constexpr size_t kSvCgActive = 0x2D9084;  // byte: an extracam renders this frame (set by 0x140605D70)
	constexpr size_t kSvCgRefdef = 0x131CF0, kSvRdFocal = 0x3C, kSvRdFStop = 0x44, kSvRdTanY = 0x7C, kSvRdOrigin = 0x88,
	                 kSvRdAxis = 0xA4;
	constexpr size_t kSvCgViewAngles = 0x2D88E0;
	constexpr int kSvNoEntity = 1023;
	// The extracam maps one texel to one scene pixel, centred on the screen (blak_scope_lens.hlsl USE_EXTRACAM reads the
	// target's size), so its frustum spans size / scene height screen heights of the lens's view.
	constexpr size_t kSvRdHeight = 0x10;  // refdef +0x0C width, +0x10 height (scene pixels)

	const ScopeViewWeapon *ScopeViewFor(const uint8_t *ps)
	{
		const uint64_t weapon = *reinterpret_cast<const uint64_t *>(ps + kPsWeapon);
		if (!(weapon & 0x1FF))
			return nullptr;
		const uint8_t *variant = At<uint8_t *>(kWeaponVariants)[weapon & 0x1FF];
		const char *name = variant ? *reinterpret_cast<const char *const *>(variant) : nullptr;
		if (!name)
			return nullptr;
		for (int i = 0; i < g_svCount; i++)
			if (strcmp(g_svWeapons[i].weapon, name) == 0)
				return &g_svWeapons[i];
		return nullptr;
	}

	// The weapon variant's ADS optics, {focal length mm, f-stop} for zoom levels 1..3 (adsZoom1_focalLength ..):
	// CG_CalcFov turns the focal length into the ADS FOV. The originals are kept for the lens and put back on reload.
	constexpr size_t kSvVariantOptics = 0x22C, kSvVariantZoomIn = 0x250;
	struct SvOptics
	{
		uint8_t *variant;
		const char *name;
		float focal[3], fstop[3];
		float zoomIn, zoomOut;  // variant +0x250 / +0x254: adsZoomInFrac / adsZoomOutFrac
	};
	SvOptics g_svOptics[64];
	int g_svOpticsCount;

	SvOptics *SvOpticsFor(const uint8_t *ps)
	{
		const uint64_t weapon = *reinterpret_cast<const uint64_t *>(ps + kPsWeapon);
		uint8_t *variant = At<uint8_t *>(kWeaponVariants)[weapon & 0x1FF];
		if (!variant)
			return nullptr;
		for (int i = 0; i < g_svOpticsCount; i++)
			if (g_svOptics[i].variant == variant)
				return &g_svOptics[i];
		if (g_svOpticsCount >= 64 || !FastReadable(variant + kSvVariantOptics, 24))
			return nullptr;
		SvOptics &o = g_svOptics[g_svOpticsCount++];
		o.variant = variant;
		o.name = *reinterpret_cast<const char *const *>(variant);
		const float *f = reinterpret_cast<const float *>(variant + kSvVariantOptics);
		for (int i = 0; i < 3; i++)
			o.focal[i] = f[i * 2], o.fstop[i] = f[i * 2 + 1];
		o.zoomIn = *reinterpret_cast<const float *>(variant + kSvVariantZoomIn);
		o.zoomOut = *reinterpret_cast<const float *>(variant + kSvVariantZoomIn + 4);
		if (g_svDebug && FastReadable(variant + kSvVariantOptics, 0x60))
		{
			const float *x = reinterpret_cast<const float *>(variant + kSvVariantOptics + 0x18);
			Log("scopeview: %s: variant floats after the optics (+%zx): %g %g %g %g %g %g %g %g %g %g", *reinterpret_cast<const char *const *>(variant),
			    kSvVariantOptics + 0x18, x[0], x[1], x[2], x[3], x[4], x[5], x[6], x[7], x[8], x[9]);
		}
		Log("scopeview: %s: ADS focal lengths %.1f %.1f %.1f mm, f-stops %.1f %.1f %.1f", *reinterpret_cast<const char *const *>(variant),
		    o.focal[0], o.focal[1], o.focal[2], o.fstop[0], o.fstop[1], o.fstop[2]);
		return &o;
	}

	void SvPatchOptics(const SvOptics &o, float focal)
	{
		float *f = reinterpret_cast<float *>(o.variant + kSvVariantOptics);
		for (int i = 0; i < 3; i++)
			if (o.focal[i] > 0.0f)
				f[i * 2] = focal < o.focal[i] ? focal : o.focal[i];  // never zooms in more than the weapon does
	}

	void SvRestoreOptics()
	{
		for (int i = 0; i < g_svOpticsCount; i++)
		{
			// a map change frees the variants: only one still holding its name gets its values back
			uint8_t *v = g_svOptics[i].variant;
			if (!FastReadable(v, kSvVariantOptics + 24) || *reinterpret_cast<const char *const *>(v) != g_svOptics[i].name)
				continue;
			float *f = reinterpret_cast<float *>(v + kSvVariantOptics);
			for (int k = 0; k < 3; k++)
				f[k * 2] = g_svOptics[i].focal[k];
			*reinterpret_cast<float *>(v + kSvVariantZoomIn) = g_svOptics[i].zoomIn;
			*reinterpret_cast<float *>(v + kSvVariantZoomIn + 4) = g_svOptics[i].zoomOut;
		}
		g_svOpticsCount = 0;
	}

	using SvCreateImageFn = void *(*)(int w, int h, int format, int flags, const char *name);

	// The client thread, once per frame, right before the engine decides whether the extracam pass runs.
	void ScopeViewFrame(uint8_t *cg, int localClient)
	{
		if (!g_svEnable || localClient != 0)
			return;
		const uint8_t *ps = cg + kCgPredictedPs;
		uint8_t *cam = cg + kSvCgExtraCams;
		uint8_t *rd = cg + kSvCgRefdef;
		const float tanY = *reinterpret_cast<const float *>(rd + kSvRdTanY);
		const float focal = *reinterpret_cast<const float *>(rd + kSvRdFocal);
		static float s_hipTanY, s_hipFocal;
		static bool s_haveHip, s_owned;
		static double s_lastLog;
		const float ads = *reinterpret_cast<const float *>(ps + kPsAdsFraction);
		if (ads <= 0.0f)
		{
			s_hipTanY = tanY, s_hipFocal = focal;
			s_haveHip = true;
		}
		const ScopeViewWeapon *w = ScopeViewFor(ps);
		int32_t &entity = *reinterpret_cast<int32_t *>(cam + kSvXcEntity);
		if (!w)
		{
			ScopeViewResFrame(rd, false, 0, g_svDebug);
			SvSetShaderParams(0.0f, 0.0f);
			if (s_owned)
			{
				entity = kSvNoEntity;  // released: the engine stops rendering it (the image stays in the pool)
				s_owned = false;
			}
			return;
		}
		// One texel per scene pixel: the target is the scope view's size on screen (size= in pixels, or 0 = cover
		// times the scene height)
		int sceneH = *reinterpret_cast<const int32_t *>(rd + kSvRdHeight);
		if (sceneH < 120 || sceneH > 8640)
			sceneH = 1080;
		const float cover = SvOr(w->cover, g_svCover);
		int size = w->size ? w->size : static_cast<int>(cover * sceneH + 0.5f);
		if (size < 64)
			size = 64;
		void *&image = *reinterpret_cast<void **>(cam + kSvXcImage);
		int32_t &camW = *reinterpret_cast<int32_t *>(cam + kSvXcWidth);
		int32_t &camH = *reinterpret_cast<int32_t *>(cam + kSvXcHeight);
		if (!image || camW != size || camH != size)
		{
			// A size change (resolution or cover) needs another target: one per size, kept (the pool has no free), so
			// going back to a size reuses its image
			static struct { int size; void *image; } s_images[8];
			static int s_imageCount;
			void *found = nullptr;
			for (int i = 0; i < s_imageCount; i++)
				if (s_images[i].size == size)
					found = s_images[i].image;
			if (!found && s_imageCount < 8)
			{
				char name[32];
				sprintf_s(name, "cg%d:extracam0", localClient);
				found = reinterpret_cast<SvCreateImageFn>(At<uint8_t>(kSvCreateImage))(size, size, 24, 3, name);
				if (found)
					s_images[s_imageCount++] = {size, found};
				Log("scopeview: %s: extracam 0 image %p (%dx%d, scene height %d)", w->weapon, found, size, size, sceneH);
			}
			if (found)
			{
				image = found;
				camW = camH = size;
			}
			else if (image)
				size = camW;  // eight sizes already: keep the current one (the FOV follows its size)
			else
				return;
		}
		if (g_svEntity >= 0 && entity == kSvNoEntity)
			entity = g_svEntity;
		s_owned = true;
		memcpy(cam, rd + kSvRdOrigin, 12);
		const float *axis = reinterpret_cast<const float *>(rd + kSvRdAxis);  // forward first
		for (int i = 0; i < 3; i++)
			reinterpret_cast<float *>(cam)[i] += axis[i] * SvOr(w->forward, g_svForward);
		memcpy(cam + 12, cg + kSvCgViewAngles, 12);
		float &camFov = *reinterpret_cast<float *>(cam + kSvXcFov);
		// The main view: the weapon's ADS focal lengths at the hip one (times scopeview_adszoom), so the engine zooms
		// the world (and the gun) by that much only
		SvOptics *o = SvOpticsFor(ps);
		float origFocal = 0.0f;
		if (o)
		{
			const float zin = SvOr(w->zoomIn, g_svZoomIn), zout = SvOr(w->zoomOut, g_svZoomOut);
			*reinterpret_cast<float *>(o->variant + kSvVariantZoomIn) = zin > 0.0f ? zin : o->zoomIn;
			*reinterpret_cast<float *>(o->variant + kSvVariantZoomIn + 4) = zout > 0.0f ? zout : o->zoomOut;
			origFocal = o->focal[0];
			for (int i = 0; i < 3; i++)  // the zoom level in use: the one whose f-stop the refdef has
				if (o->fstop[i] == *reinterpret_cast<const float *>(rd + kSvRdFStop))
					origFocal = o->focal[i];
			if (g_svHipFov && s_haveHip && s_hipFocal > 0.0f)
			{
				// MW2019 dual FOV: the main view at full ADS is a fixed FOV (tangent ~ 1 / focal length), not the hip one
				float zoom = SvOr(w->adsZoom, g_svAdsZoom);
				const float mainFov = SvOr(w->mainFov, g_svMainFov);
				if (mainFov > 0.0f && s_hipTanY > 0.0f)
				{
					zoom = s_hipTanY / (0.75f * tanf(mainFov * 0.00872664626f));
					zoom = zoom < 0.25f ? 0.25f : zoom > 8.0f ? 8.0f : zoom;
				}
				SvPatchOptics(*o, s_hipFocal * zoom);
			}
		}
		if (ads > 0.0f && s_haveHip)
		{
			// The lens: the weapon's own ADS view (tangent ~ 1 / focal length, from the hip view) / zoom; the target
			// spans size / sceneH half screen heights of it
			const float adsTan = origFocal > 0.0f && s_hipFocal > 0.0f ? s_hipTanY * s_hipFocal / origFocal : tanY;
			const float a = ads > 1.0f ? 1.0f : ads;
			const float t = s_hipTanY + (adsTan - s_hipTanY) * a;
			camFov = 2.0f * atanf(t / w->zoom * size / sceneH) * 57.29578f;
		}
		else
			camFov = g_svIdleFov;
		ScopeViewResFrame(rd, ads >= 1.0f, size, g_svDebug);
		SvSetShaderParams(ads, static_cast<float>(size) / sceneH);
		if (g_svDebug && ads > 0.0f && ads < 1.0f)  // the ADS transition, every frame: the engine's FOV against the ADS fraction
			Log("scopeview: trace ads %.4f tanY %.5f focal %.3f fstop %.2f", ads, tanY, focal, *reinterpret_cast<const float *>(rd + kSvRdFStop));
		if (g_svDebug)
		{
			const double now = GameNow();
			if (now - s_lastLog > 1.0)
			{
				s_lastLog = now;
				Log("scopeview: %s ads %.2f entity %d active %d fov %.2f size %d/%d image %p main tan %.3f focal %.2f (hip %.3f %.2f, weapon %.2f)",
				    w->weapon, ads, entity, cg[kSvCgActive], camFov, size, sceneH, image, tanY, focal, s_hipTanY, s_hipFocal,
				    origFocal);
			}
		}
	}

	// The gun is drawn with the main view's projection, so with the main view kept at the hip FOV the eyepiece filled
	// the screen at full ADS. CG_CalculateWeaponPosition's view-space offset moves it back along the view axis by
	// scopeview_back x the ADS fraction (the sights stay on the crosshair), so the world shows around the scope.
	using SvCalcWeaponPosFn = void (*)(void *cg, float *placement, float *ang);
	SvCalcWeaponPosFn g_svNextCalc;
	void ScopeViewCalcHook(void *cg, float *placement, float *ang)
	{
		if (g_svEnable && g_svHipFov && cg)
		{
			const uint8_t *ps = static_cast<const uint8_t *>(cg) + kCgPredictedPs;
			const ScopeViewWeapon *w = ScopeViewFor(ps);
			const float back = w ? SvOr(w->back, g_svBack) : 0.0f;
			if (back != 0.0f)
			{
				float ads = *reinterpret_cast<const float *>(ps + kPsAdsFraction);
				ads = ads < 0.0f ? 0.0f : ads > 1.0f ? 1.0f : ads;
				placement[4] += back * ads;  // +0x10: view-space forward (positive = away from the eye)
			}
		}
		g_svNextCalc(cg, placement, ang);
	}

	// Chains in front of whatever the CG_CalculateWeaponPosition call goes to now (the function itself, the gun hook's
	// stub or vmfov's): they all only add view-space offsets and none of them checks its caller.
	void InstallScopeViewPullBack()
	{
		uint8_t *site = At<uint8_t>(kCallCalcWeaponPos);
		if (!FastReadable(site, 5) || site[0] != 0xE8)
		{
			Log("scopeview: +%zx isn't a call; the gun isn't pulled back", kCallCalcWeaponPos);
			return;
		}
		int32_t rel;
		memcpy(&rel, site + 1, 4);
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return;
		void *fn = reinterpret_cast<void *>(&ScopeViewCalcHook);
		stub[0] = 0xFF;  // jmp [rip]
		stub[1] = 0x25;
		memset(stub + 2, 0, 4);
		memcpy(stub + 6, &fn, 8);
		FlushInstructionCache(GetCurrentProcess(), stub, 14);
		g_svNextCalc = reinterpret_cast<SvCalcWeaponPosFn>(site + 5 + rel);
		const int32_t newRel = static_cast<int32_t>(stub - (site + 5));
		DWORD old;
		VirtualProtect(site + 1, 4, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site + 1, &newRel, 4);
		VirtualProtect(site + 1, 4, old, &old);
		FlushInstructionCache(GetCurrentProcess(), site, 5);
		Log("scopeview: gun placement hooked (scopeview_back %.1f, per weapon back= overrides)", g_svBack);
	}

	// push rax..r11 (volatile GPRs) and xmm0-3, call ScopeViewFrame(r15 = cg, ecx = local client), restore, then
	// jmp [rip] to the original callee with the game's return address still on the stack.
	bool BuildScopeViewThunk(uint8_t *t, void *fn, void *target)
	{
		static const uint8_t kHead[] = {
		    0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,  // push rax rcx rdx r8 r9 r10 r11
		    0x48, 0x83, 0xEC, 0x60,                                            // sub rsp, 60h (aligned: 8 + 56 + 0x60)
		    0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20,                                // movdqu [rsp+20h], xmm0
		    0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30,                                // movdqu [rsp+30h], xmm1
		    0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x40,                                // movdqu [rsp+40h], xmm2
		    0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50,                                // movdqu [rsp+50h], xmm3
		    0x8B, 0x94, 0x24, 0x88, 0x00, 0x00, 0x00,                          // mov edx, [rsp+88h] (the saved ecx)
		    0x4C, 0x89, 0xF9,                                                  // mov rcx, r15 (cg)
		    0x48, 0xB8};                                                       // mov rax, imm64
		static const uint8_t kTail[] = {
		    0xFF, 0xD0,                                                        // call rax
		    0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20,                                // movdqu xmm0, [rsp+20h]
		    0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x30,                                // movdqu xmm1, [rsp+30h]
		    0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40,                                // movdqu xmm2, [rsp+40h]
		    0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x50,                                // movdqu xmm3, [rsp+50h]
		    0x48, 0x83, 0xC4, 0x60,                                            // add rsp, 60h
		    0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58,  // pop r11 r10 r9 r8 rdx rcx rax
		    0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};                               // jmp [rip]
		uint8_t *p = t;
		memcpy(p, kHead, sizeof(kHead)), p += sizeof(kHead);
		memcpy(p, &fn, 8), p += 8;
		memcpy(p, kTail, sizeof(kTail)), p += sizeof(kTail);
		memcpy(p, &target, 8);
		return true;
	}

	// R_RenderScene merges the viewmodel lists (0, then 14) into the viewmodel shadow list with 0x141DDBC30
	// (rcx = viewInfo, r8d = list id, no caller check). For the extracam (viewInfo+0xB24C8) the stub first zeroes
	// the counts of its viewmodel lists in this view's draw lists (*(viewInfo+0x1428), 40-byte entries, count at +16):
	// 0 GBUFFER_DEPTH_HACK, 1 GBUFFER_DEPTH_HACK_DECAL, 14 DEPTH_HACK, 15 DEPTH_HACK_SSS, 21 VIEWMODEL_FX,
	// 22 VIEWMODEL_TRANS, 23 VIEWMODEL_POST_BLUR. Every consumer skips an empty list, and the shadow merge gets
	// nothing. The main view's flag is 0, so it goes straight on.
	// This doesn't keep the gun out of the scope view: there the viewmodel isn't depth-hacked, it is drawn with the
	// world (seen during the india's bolt cycle), and hiding its bones would hide it in both views (they are applied
	// at skinning, once a frame). scopeview_forward (the camera ahead of the gun) is what keeps it out.
	constexpr uintptr_t kSvCallVmShadow = 0x1DE18EB, kSvVmShadowMerge = 0x1DDBC30;
	void BuildNoViewmodelStub(uint8_t *t, void *target)
	{
		static const uint8_t kCode[] = {
		    0x80, 0xB9, 0xC8, 0x24, 0x0B, 0x00, 0x00,  // cmp byte [rcx+0B24C8h], 0
		    0x74, 0x35,                                // je go
		    0x48, 0x8B, 0x81, 0x28, 0x14, 0x00, 0x00,  // mov rax, [rcx+1428h]
		    0x45, 0x31, 0xD2,                          // xor r10d, r10d
		    0x44, 0x89, 0x50, 0x10,                    // mov [rax+10h], r10d
		    0x44, 0x89, 0x50, 0x38,                    // mov [rax+38h], r10d
		    0x44, 0x89, 0x90, 0x40, 0x02, 0x00, 0x00,  // mov [rax+240h], r10d
		    0x44, 0x89, 0x90, 0x68, 0x02, 0x00, 0x00,  // mov [rax+268h], r10d
		    0x44, 0x89, 0x90, 0x58, 0x03, 0x00, 0x00,  // mov [rax+358h], r10d
		    0x44, 0x89, 0x90, 0x80, 0x03, 0x00, 0x00,  // mov [rax+380h], r10d
		    0x44, 0x89, 0x90, 0xA8, 0x03, 0x00, 0x00,  // mov [rax+3A8h], r10d
		    0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};       // go: jmp [rip]
		memcpy(t, kCode, sizeof(kCode));
		memcpy(t + sizeof(kCode), &target, 8);
	}

	void InstallScopeView()
	{
		if (!g_svCount || g_svInstalled)
			return;
		if (!IsEnhancedExe())
		{
			Log("scopeview: Enhanced only for now; %d scopeview line(s) ignored", g_svCount);
			return;
		}
		uint8_t *site = At<uint8_t>(kSvCallDecide);
		int32_t rel;
		memcpy(&rel, site + 1, 4);
		if (site[0] != 0xE8 || site + 5 + rel != At<uint8_t>(kSvDecide))
		{
			Log("scopeview: no call to the extracam decision at +%zx; not installed", kSvCallDecide);
			return;
		}
		auto *thunk = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
		if (!thunk)
			return;
		BuildScopeViewThunk(thunk, reinterpret_cast<void *>(&ScopeViewFrame), site + 5 + rel);
		FlushInstructionCache(GetCurrentProcess(), thunk, 0x100);
		void *orig = nullptr;
		if (!RedirectCall(kSvCallDecide, kSvDecide, thunk, &orig, "scopeview: extracam decision"))
			return;
		g_svInstalled = true;
		InstallScopeViewPullBack();
		InstallScopeViewRes();
		InstallScopeViewParams();
		if (!g_svViewmodel)
		{
			uint8_t *vm = At<uint8_t>(kSvCallVmShadow);
			memcpy(&rel, vm + 1, 4);
			if (vm[0] == 0xE8 && vm + 5 + rel == At<uint8_t>(kSvVmShadowMerge))
			{
				BuildNoViewmodelStub(thunk + 0x200, vm + 5 + rel);
				FlushInstructionCache(GetCurrentProcess(), thunk + 0x200, 0x80);
				RedirectCall(kSvCallVmShadow, kSvVmShadowMerge, thunk + 0x200, &orig, "scopeview: no viewmodel in the scope view");
			}
			else
				Log("scopeview: no viewmodel shadow merge call at +%zx; the gun stays in the scope view", kSvCallVmShadow);
		}
		Log("scopeview: installed for %d weapon(s) (hip FOV %s, idle FOV %.2f, entity %d)", g_svCount,
		    g_svHipFov ? "on" : "off", g_svIdleFov, g_svEntity);
	}
}
