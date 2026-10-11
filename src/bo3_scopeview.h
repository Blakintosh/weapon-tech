#pragma once
// Scope as a second view (Enhanced only, proof of concept): the scope's magnified view renders through BO3's own
// extracam (a second scene view in the same frame, into a fixed-size target that materials sample as
// extracamTexture1), and the lens material (blak_scope_lens_extracam) shows it. The main view keeps the hip FOV
// while aimed. Research and addresses: docs/research/EXTRACAM_SCOPE.md.
//
//   scopeview=<weapon>[,<size>[,<zoom>]]   the weapon's scope renders as a second view: <size> x <size> target
//                                          (default 512), <zoom> = its lens material's Zoom (cg01_z, default 1.8),
//                                          so the extracam's frustum covers exactly what the lens shows
//   scopeview_hipfov=0|1                   1 (default): the main view stays at the hip FOV while aimed
//   scopeview_idlefov=<deg>                extracam FOV out of ADS (default 0.5): it keeps rendering, so its render
//                                          targets stay allocated (no hitch on the next ADS), but culls everything
//   scopeview_entity=<n>                   the entity the extracam is anchored to (default 0, the local player); the
//                                          engine only runs an extracam whose entity is valid. -1 = leave it alone
//                                          (a script's SetExtraCam already anchored it)
//   scopeview_viewmodel=0|1                1: the scope view draws the gun too (default 0: it doesn't, which at
//                                          high zoom put magnified gun parts in the lens)
//   scopeview_forward=<units>              the scope view starts this far ahead of the eye, at the objective lens
//                                          (default 24), so the gun's own scope and barrel are behind it
//   scopeview_debug=0|1                    log the extracam state once a second while the weapon is held
//
// How: CG_DrawActiveFrame copies each extracam's entity pose into its entry (0x140605D70), then decides whether an
// extra pass runs (0x14060A870), builds the image list and submits the main view. The call to 0x14060A870 is
// redirected to a thunk that runs ScopeViewFrame and tail-jumps on, so the game's caller check (it decrypts cg
// differently depending on its return address) still sees the game's own call site. ScopeViewFrame then:
//   - points extracam 0 at the main view (origin cg+0x131D78, angles cg+0x2D88E0), creates its image if none
//   - reads the main refdef's ADS tangents (refdef cg+0x131CF0: tanX +0x78, tanY +0x7C, FOV +0x84), gives the
//     extracam tanY / zoom (square target, square frustum at the default aspect dvar 0x00D31D5F = 1), and puts the
//     hip tangents back into the main refdef before it is submitted
#include <cmath>

namespace
{
	struct ScopeViewWeapon
	{
		char weapon[64];
		int size;
		float zoom;
	};
	ScopeViewWeapon g_svWeapons[64];
	int g_svCount;
	bool g_svEnable = true, g_svHipFov = true, g_svDebug, g_svViewmodel;
	float g_svIdleFov = 0.5f, g_svForward = 24.0f;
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
			ScopeViewWeapon w = {};
			w.size = 512;
			w.zoom = 1.8f;
			int n = sscanf_s(v, "%63[^,],%d,%f", w.weapon, static_cast<unsigned>(sizeof(w.weapon)), &w.size, &w.zoom);
			if (n < 1 || w.size < 64 || w.size > 4096 || w.zoom <= 0.0f)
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
		if (strncmp(line, "scopeview_viewmodel=", 20) == 0)
			return g_svViewmodel = atoi(v) != 0, true;
		if (strncmp(line, "scopeview_debug=", 16) == 0)
			return g_svDebug = atoi(v) != 0, true;
		known = false;
		return true;
	}

	// Enhanced addresses (EXTRACAM_SCOPE.md)
	constexpr uintptr_t kSvCallDecide = 0x11C96B8;  // CG_DrawActiveFrame: call 0x14060A870 (extra pass needed?)
	constexpr uintptr_t kSvDecide = 0x60A870;
	constexpr uintptr_t kSvCreateImage = 0x1D7F6A0;  // (w, h, format, flags, name): render-target image from the pool
	constexpr size_t kSvCgExtraCams = 0x2D8AE0, kSvXcEntity = 0x18, kSvXcFov = 0x1C, kSvXcWidth = 0x20, kSvXcHeight = 0x24,
	                 kSvXcImage = 0x160;
	constexpr size_t kSvCgActive = 0x2D9084;  // byte: an extracam renders this frame (set by 0x140605D70)
	constexpr size_t kSvCgRefdef = 0x131CF0, kSvRdTanX = 0x78, kSvRdTanY = 0x7C, kSvRdFov = 0x84, kSvRdOrigin = 0x88,
	                 kSvRdAxis = 0xA4;
	constexpr size_t kSvCgViewAngles = 0x2D88E0;
	constexpr int kSvNoEntity = 1023;
	// The extracam covers this many screen heights of the lens's view (its frustum is the ADS view / zoom times this):
	// the lens is wider than the screen is tall, so 1.0 clamped its sides. Must match SCOPEVIEW_COVER in
	// blak_scope_lens.hlsl.
	constexpr float kSvCover = 1.6f;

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

	using SvCreateImageFn = void *(*)(int w, int h, int format, int flags, const char *name);

	// The client thread, once per frame, right before the engine decides whether the extracam pass runs.
	void ScopeViewFrame(uint8_t *cg, int localClient)
	{
		if (!g_svEnable || localClient != 0)
			return;
		const uint8_t *ps = cg + kCgPredictedPs;
		uint8_t *cam = cg + kSvCgExtraCams;
		float *rd = reinterpret_cast<float *>(cg + kSvCgRefdef);
		float &tanX = *reinterpret_cast<float *>(cg + kSvCgRefdef + kSvRdTanX);
		float &tanY = *reinterpret_cast<float *>(cg + kSvCgRefdef + kSvRdTanY);
		float &fov = *reinterpret_cast<float *>(cg + kSvCgRefdef + kSvRdFov);
		(void)rd;
		static float s_hipTanX, s_hipTanY, s_hipFov;
		static bool s_haveHip, s_owned;
		static double s_lastLog;
		const float ads = *reinterpret_cast<const float *>(ps + kPsAdsFraction);
		if (ads <= 0.0f)
		{
			s_hipTanX = tanX, s_hipTanY = tanY, s_hipFov = fov;
			s_haveHip = true;
		}
		const ScopeViewWeapon *w = ScopeViewFor(ps);
		int32_t &entity = *reinterpret_cast<int32_t *>(cam + kSvXcEntity);
		if (!w)
		{
			if (s_owned)
			{
				entity = kSvNoEntity;  // released: the engine stops rendering it (the image stays in the pool)
				s_owned = false;
			}
			return;
		}
		void *&image = *reinterpret_cast<void **>(cam + kSvXcImage);
		if (!image)
		{
			char name[32];
			sprintf_s(name, "cg%d:extracam0", localClient);
			image = reinterpret_cast<SvCreateImageFn>(At<uint8_t>(kSvCreateImage))(w->size, w->size, 24, 3, name);
			*reinterpret_cast<int32_t *>(cam + kSvXcWidth) = w->size;
			*reinterpret_cast<int32_t *>(cam + kSvXcHeight) = w->size;
			Log("scopeview: %s: extracam 0 image %p (%dx%d)", w->weapon, image, w->size, w->size);
		}
		if (g_svEntity >= 0 && entity == kSvNoEntity)
			entity = g_svEntity;
		s_owned = true;
		memcpy(cam, cg + kSvCgRefdef + kSvRdOrigin, 12);
		const float *axis = reinterpret_cast<const float *>(cg + kSvCgRefdef + kSvRdAxis);  // forward first
		for (int i = 0; i < 3; i++)
			reinterpret_cast<float *>(cam)[i] += axis[i] * g_svForward;
		memcpy(cam + 12, cg + kSvCgViewAngles, 12);
		float &camFov = *reinterpret_cast<float *>(cam + kSvXcFov);
		const bool aimed = ads > 0.0f;
		if (aimed)
		{
			// The lens's view is the ADS view / zoom; the extracam covers kSvCover screen heights of it
			camFov = 2.0f * atanf(tanY / w->zoom * kSvCover) * 57.29578f;
			if (g_svHipFov && s_haveHip)
				tanX = s_hipTanX, tanY = s_hipTanY, fov = s_hipFov;
		}
		else
			camFov = g_svIdleFov;
		if (g_svDebug)
		{
			const double now = GameNow();
			if (now - s_lastLog > 1.0)
			{
				s_lastLog = now;
				Log("scopeview: %s ads %.2f entity %d active %d fov %.2f image %p main tan %.3f %.3f (hip %.3f %.3f)",
				    w->weapon, ads, entity, cg[kSvCgActive], camFov, image, tanX, tanY, s_hipTanX, s_hipTanY);
			}
		}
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
