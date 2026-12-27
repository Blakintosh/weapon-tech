// The third exe: LibreOps3 (libreops3.exe), the rebuilt engine. Nothing is patched there and no address is known: the
// program offers functions and variables by name and calls us at named moments (LibreOps_GetModHost, its
// src/libreops/mod_host.h). A new build of it therefore needs no new weapon_tech.dll.
//
// The k... "RVAs" of the other headers are filled in as distances from g_base, so At<>() and the call helpers work as on
// the other two exes. What a feature patches into the code has no counterpart until LibreOps3 has an event for it, so only
// the features below run; each other one the cfg asks for is named in the log and stays off.
//   All features run there but scopeview_adsres (and gestures_debug names no notes).
#pragma once
#include <type_traits>

namespace
{
	struct LibreOpsModHost  // as in LibreOps3's mod_host.h, version 1
	{
		uint32_t version, size;
		const char *folder;  // of the DLL the map asked for: its weapon_tech.cfg lies there, not beside this DLL
		void *(*find)(const char *name);
		bool (*listen)(const char *event, void *function);
		void (*log)(const char *text);
		void *(*wrap)(const char *place, void *function);  // gives back the game's own
	};
	const LibreOpsModHost *g_loHost;

	const LibreOpsModHost *FindLibreOpsHost()
	{
		using GetFn = const LibreOpsModHost *(*)(uint32_t);
		const auto get = reinterpret_cast<GetFn>(GetProcAddress(GetModuleHandleA(nullptr), "LibreOps_GetModHost"));
		const LibreOpsModHost *host = get ? get(1) : nullptr;
		return host && host->size >= sizeof(LibreOpsModHost) ? host : nullptr;
	}

	void *(*g_loClientActive)(int localClient);

	// Kick return edits the client's own view angles: the other exes catch clientActive in a stub, here it is asked for.
	void LoAfterViewWeaponAnim(uint8_t *ps, uint8_t *vm, int lc)
	{
		if (ps && g_loClientActive)
			g_clCapture.cl = static_cast<uint8_t *>(g_loClientActive(lc)), g_clCapture.cg = ps - kCgPredictedPsOffset;
		AfterViewWeaponAnim(ps, vm);
	}

	bool ApplyLibreOpsAddresses()
	{
		g_base = reinterpret_cast<uint8_t *>(GetModuleHandleA(nullptr));
		static const struct
		{
			const char *name;
			uintptr_t *at;
		} kNeeds[] = {
			{"XAnimSetGoalWeight", &kSetGoalWeight},
			{"XAnimGetInfoIndex", &kGetInfoIndex},
			{"XAnimSyncTime", &kSyncTime},
			{"SL_GetString", &kSLGetString},
			{"DObjGetBoneIndex", &kDObjGetBoneIndex},
			{"BG_GetViewmodelWeapon", &kGetViewmodelWeapon},
			{"BG_IsDualWield", &kIsDualWield},
			{"BG_GetDualWieldWeapon", &kInsDualWieldWeapon},
			{"BG_GetWeaponForAmmoClip", &kClipSlotWeapon},
			{"g_xAnimInfo", &kXAnimInfo},
			{"bg_weaponVariantDefs", &kWeaponVariants},
			{"bg_lastParsedWeaponIndex", &kVariantCount},
			{"scrMemTreePub.mt_buffer", &kSLTable},
		};
		g_hostWrap = g_loHost->wrap;
		g_hostFind = g_loHost->find;
		g_hostListen = g_loHost->listen;
		if (const auto entries = reinterpret_cast<const uint32_t *>(g_loHost->find("offsetof(XAnim, entries)")))
			kXaEntries = *entries;
		g_hostSeconds = reinterpret_cast<double (*)()>(g_loHost->find("Seconds"));
		bool all = true;
		for (const auto &n : kNeeds)
		{
			const void *p = g_loHost->find(n.name);
			if (!p)
				Log("libreops: this build doesn't offer %s", n.name), all = false;
			*n.at = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(g_base);
		}
		return all;
	}

	// What the reload features need. An older LibreOps3 lacks some of it: then only they stay off.
	bool ApplyLoReloadAddresses()
	{
		static const struct
		{
			const char *name;
			uintptr_t *at;
		} kNeeds[] = {
			{"BG_GetReloadEmptyTime", &kSrReloadEmptyTime},
			{"BG_IsSegmentedReload", &kSrIsSegmented},
			{"BG_GetClipSize", &kSrlClipSize},
			{"BG_GetWeaponForAmmoPool", &kSrlAmmoWeapon},
			{"BG_GetPerks", &kSrlPerkMods},
			{"BG_PlayerWeaponNeedsRechambered", &kSrlNeedsRechamber},
			{"XAnimCreate", &kVnXAnimCreate},
			{"DB_FindXAssetHeader", &kVnFindAsset},
		};
		for (const auto &n : kNeeds)
		{
			const void *p = g_loHost->find(n.name);
			if (!p)
				return Log("libreops: this build doesn't offer %s: segmented and scripted reloads stay off", n.name), false;
			*n.at = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(g_base);
		}
		return true;
	}

	// The features without a counterpart yet: off, and said so.
	void DropUnhostedFeatures()
	{
		if (g_svCount && g_svAdsRes > 0 && g_svAdsRes < 100)
			Log("libreops: NOT HOSTED: scopeview_adsres (the world at a lower resolution while aimed); it stays at full resolution. Check it in BO3 (bo3h)");
	}

	// The three clip-empty answers (and the empty gun's melee) that InstallAdditives and InstallEmptyMeleeRaise patch out of
	// the other exes' code. Asked on the server's and the client's thread; only reads what the cfg set before.
	using ClipEmptyFn = int (*)(void *ps, int hand, int what);
	ClipEmptyFn g_loClipEmpty;
	enum { kLoEmptyRaise, kLoEmptyDrop, kLoEmptyMeleeEnd, kLoEmptyMelee };  // LibreOps3's mod_host.h
	int LoClipEmpty(void *ps, int hand, int what)
	{
		if (what == kLoEmptyMeleeEnd ? g_intEmptyMelee : g_emptyMeleeFix)
			return 0;
		return g_loClipEmpty ? g_loClipEmpty(ps, hand, what) : 0;
	}

	bool InstallLoEmptyMelee()
	{
		if (!g_emptyMeleeFix && !g_intEmptyMelee)
			return false;
		// Another thread may ask before wrap is back: until then the hook has no game function to pass on to, for one frame.
		g_loClipEmpty = reinterpret_cast<ClipEmptyFn>(g_loHost->wrap("ClipEmpty", reinterpret_cast<void *>(&LoClipEmpty)));
		Log("libreops: an empty gun's own melee and normal raise / drop %s, its raise after a melee kept %s", g_loClipEmpty && g_emptyMeleeFix ? "on" : "off",
		    g_loClipEmpty && g_intEmptyMelee ? "on" : "off");
		return g_loClipEmpty != nullptr;
	}

	bool InstallLoInspect()
	{
		if (!g_insEnable || !g_insCount)
			return false;
		g_hostKeyDown = reinterpret_cast<int (*)(int, int)>(g_loHost->find("IsKeyDown"));
		g_insAkimbo = g_insAkimboCfg;  // the offsets are checked where LibreOps3 is compiled
		g_insOn = g_hostKeyDown && InstallBeforeAnimHook("inspect");
		Log("libreops: inspect %s: %d weapon line(s), key 0x%02X", g_insOn ? "on" : "OFF (this build has no BeforeViewWeaponAnim or IsKeyDown)", g_insCount, g_insKey);
		return g_insOn;
	}

	// Scope relief: the values its lens shader reads. The other exes' code writes them through a patched store; here they go
	// into the scene's constants (b1) before the upload, where the shaders read them: PerSceneConsts c46 extraCamParam, c89
	// and c90 extraClipPlane0/1 (blak_scope_lens.hlsl; 0xC40 and 0xD20 are places in BO3's own list, not in the buffer).
	// extraCamParam.x is 1 in a scope's own second
	// view, which keeps what it has.
	alignas(16) float g_loScopeParams[12];
	void LoBeforeConstants(int buffer, void *data, unsigned int size)
	{
		constexpr int kExtraCam = 46 * 4, kClipPlanes = 89 * 4;
		if (buffer != 1 || size < (kClipPlanes + 8) * 4)
			return;
		auto *f = static_cast<float *>(data);
		if (f[kExtraCam] != 0.0f)
			return;
		memcpy(f + kExtraCam, g_loScopeParams, 16);
		memcpy(f + kClipPlanes, g_loScopeParams + 4, 32);
	}
	void InstallLoScopeParams()
	{
		if (g_scopeParamsInstalled)
			return;
		g_svXcParam = g_loScopeParams, g_srlfParam0 = g_loScopeParams + 4, g_srlfParam1 = g_loScopeParams + 8;
		g_scopeParamsInstalled = g_loHost->listen("BeforeConstants", reinterpret_cast<void *>(&LoBeforeConstants));
	}
	// The bones of the view model: IK, the round guard and scope relief work on them right after the game has.
	bool InstallLoSkeleton()
	{
		const bool ik = g_ikEnable && g_ikWeaponCount > 0;
		const bool relief = g_srlfEnable && g_srlfCount > 0;
		if (!ik && !relief && !RgWantsSkelHook())
			return false;
		g_ikConfiguredAtStart = g_ikWeaponCount > 0;
		g_ikCalcSkel = reinterpret_cast<DObjCalcSkelFn>(g_loHost->find("DObjCalcSkel"));
		if (!g_ikCalcSkel)
			return false;
		if (relief)
		{
			InstallLoScopeParams();
		}
		g_ikHooked = g_loHost->wrap("Skeleton", reinterpret_cast<void *>(&IkCalcSkelHook)) != nullptr;
		Log("ik: %s; ik_enable %d, %d weapon line(s), %d ik_notes line(s)", g_ikHooked ? "connected" : "OFF", g_ikEnable, g_ikWeaponCount, g_ikNotesCfgCount);
		InstallScopeRelief();
		return g_ikHooked;
	}

	bool LoAddress(const char *name, uintptr_t &at)
	{
		const void *p = g_loHost->find(name);
		if (!p)
			return Log("libreops: this build doesn't offer %s", name), false;
		at = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(g_base);
		return true;
	}

	// Interrupts: PM_Weapon through a place of the host, on the server's and the client's thread alike.
	bool InstallLoInterrupt()
	{
		if (g_intHooked || !g_intEnable || (!g_intCount && !g_intTrace))
			return g_intHooked;
		if (!LoAddress("BG_MapWeaponAnimStateToAnimIndex", kIntAnimToNode) || !LoAddress("g_animRateOffsets", kIntNodeTimes) ||
		    !LoAddress("BG_IsSegmentedReload", kIntIsSegmented))
			return false;
		// the game's own first: a hook that is called before wrap returns needs it
		g_intPmWeapon = reinterpret_cast<IntPmWeaponFn>(g_loHost->find("PM_Weapon"));
		g_intHooked = g_intPmWeapon && g_loHost->wrap("PlayerWeapon", reinterpret_cast<void *>(&IntPmWeaponHook));
		if (g_intHooked)
			g_intVmFrame = &IntVmFrame;
		Log("interrupt: %s; %d weapon line(s), %d alias(es)", g_intHooked ? "connected" : "OFF", g_intCount, g_intAliasCount);
		return g_intHooked;
	}

	bool InstallLoFireTime()
	{
		g_wopFireScaleFn = &AfWopFireScale;  // Double Tap counts for the cadence whether or not a gun has a scale
		if (!g_afCount || !g_afEnable || g_afHooked)
			return g_afHooked;
		g_afOrigGetFireTime = reinterpret_cast<AfGetFireTimeFn>(g_loHost->find("BG_GetFireTime"));
		g_afHooked = g_afOrigGetFireTime && g_loHost->wrap("FireTime", reinterpret_cast<void *>(&AdsFireTimeHook));
		Log("ads_fire_scale: %s; %d weapon line(s)", g_afHooked ? "connected" : "OFF", g_afCount);
		return g_afHooked;
	}

	void InstallLoAmmoCap()
	{
		if (!g_ammoCapEnable)
			return;
		auto *bits = static_cast<int *>(g_loHost->find("StockAmmoBits"));
		if (bits)
			*bits = 16, g_ammoCapIn = true;
		Log("ammo_cap: %s", bits ? "stock ammo is sent in 16 bits (0..65535)" : "OFF: this build doesn't offer it; stock stays capped at 1023");
	}

	// The slide: the same hooks as on the other exes, each at a place of the host.
	using LoWalkSpeedFn = float (*)(void *pm, int aimedProne);
	LoWalkSpeedFn g_loWalkSpeed;
	thread_local int t_loAimedProne;  // the host's function takes this, too; BO3's does not
	float LoWalkSpeed(void *pm, int aimedProne)
	{
		t_loAimedProne = aimedProne;
		return SlCmdScaleHook(static_cast<uint8_t *>(pm));
	}
	bool InstallLoSlide()
	{
		if (g_slHooked || !g_slEnable)
			return g_slHooked;
		g_slMoveScale = reinterpret_cast<SlMoveScaleFn>(g_loHost->find("BG_GetMoveSpeedScale"));
		if (!g_slMoveScale)
			return Log("slide: OFF, this build doesn't offer it"), false;
		SlPublish(g_slParse);
		// wrap gives back the game's own; between two of these lines no player moves: this is the main thread, before a frame
		const struct
		{
			const char *place;
			void *hook;
			void **game;
		} kPlaces[] = {
			{"SlideUpdate", reinterpret_cast<void *>(&SlUpdateHook), reinterpret_cast<void **>(&g_slUpdate)},
			{"SlideEndCheck", reinterpret_cast<void *>(&SlEndCheckHook), reinterpret_cast<void **>(&g_slEndCheck)},
			{"SlideCanStart", reinterpret_cast<void *>(&SlCanSlideHook), reinterpret_cast<void **>(&g_slCanSlide)},
			{"JumpCheck", reinterpret_cast<void *>(&SlJumpHook), reinterpret_cast<void **>(&g_slJump)},
			{"WalkFriction", reinterpret_cast<void *>(&SlFrictionHook), reinterpret_cast<void **>(&g_slFriction)},
			{"WalkAccelerate", reinterpret_cast<void *>(&SlAccelHook), reinterpret_cast<void **>(&g_slAccel)},
			{"WalkSpeed", reinterpret_cast<void *>(&LoWalkSpeed), reinterpret_cast<void **>(&g_loWalkSpeed)},
			{"SprintStart", reinterpret_cast<void *>(&SlSprintHook), reinterpret_cast<void **>(&g_slSprint)},
			{"WalkStep", reinterpret_cast<void *>(&SlStepHook), reinterpret_cast<void **>(&g_slStep)},
		};
		for (const auto &p : kPlaces)
			if (!(*p.game = g_loHost->find(p.place)))
				return Log("slide: OFF, this build has no place %s", p.place), false;
		g_slCmdScale = +[](uint8_t *pm) { return g_loWalkSpeed(pm, t_loAimedProne); };
		bool all = true;
		for (const auto &p : kPlaces)
			all &= g_loHost->wrap(p.place, p.hook) != nullptr;
		g_slHooked = all;
		if (!all)
			return Log("slide: OFF, a place is taken by another module"), false;
		g_slideVmFrame = &SlideViewmodelFrame;
		g_slideBeforeTreeBuild = &SlBeforeTreeBuild;
		Log("slide: connected at %zu places", std::size(kPlaces));
		return true;
	}

	void (*g_loEndLasers)(int);
	void LoAfterViewWeapon(int lc) { g_loEndLasers(lc); }
	void InstallLoLaser()
	{
		if (!g_lzEnable || g_lzInstalled)
			return;
		g_loEndLasers = reinterpret_cast<void (*)(int)>(g_loHost->find("EndUnusedLasers"));
		g_lzInstalled = g_loEndLasers && g_loHost->listen("AfterViewWeapon", reinterpret_cast<void *>(&LoAfterViewWeapon));
		Log("laser: end effects of lasers that are no longer drawn are %s", g_lzInstalled ? "ended" : "left alone (this build doesn't offer it)");
	}

	// Where the gun is drawn is ONE place of the host, and three features want it: the gun's own offsets, vmfov and the scope
	// view's pull-back. Each goes in front of the one before, as on the other exes; all of them only add offsets.
	using LoPlaceGunFn = void (*)(void *cg, float *placement, float *ang);
	std::atomic<LoPlaceGunFn> g_loPlaceGun;
	void LoPlaceGun(void *cg, float *placement, float *ang) { g_loPlaceGun.load(std::memory_order_acquire)(cg, placement, ang); }
	bool LoPutBeforeGun(void *hook, void **next)
	{
		if (!g_loPlaceGun)
		{
			void *game = g_loHost->find("PlaceViewWeapon");
			if (!game)
				return false;
			g_loPlaceGun = reinterpret_cast<LoPlaceGunFn>(game);
			if (!g_loHost->wrap("PlaceViewWeapon", reinterpret_cast<void *>(&LoPlaceGun)))
				return g_loPlaceGun = nullptr, false;
		}
		*next = reinterpret_cast<void *>(g_loPlaceGun.load());
		g_loPlaceGun = reinterpret_cast<LoPlaceGunFn>(hook);
		return true;
	}

	void InstallLoVmFov()
	{
		if (g_vmHooked || g_vm.mode == kVmOff)
			return;
		g_vmHooked = LoPutBeforeGun(reinterpret_cast<void *>(&VmFovHook), reinterpret_cast<void **>(&g_vmNext));
		char buf[96];
		Log("vmfov: %s; %s", g_vmHooked ? "connected" : "OFF", VmModeText(g_vm, buf, sizeof(buf)));
	}

	// The values that the scripts of the HUD see: inspect, the crosshair and a scope's own reticle publish them.
	bool InstallLoUi()
	{
		const bool ok = LoAddress("UI_CreateModel", kInsHudCreateModel) && LoAddress("UI_SetInt", kInsHudSetInt) && LoAddress("UI_SetReal", kRtSetReal) &&
		                LoAddress("UI_SetString", kRtSetString) && LoAddress("BG_GetSpreadForWeapon", kRtGetSpread);
		if (!ok)
			return Log("libreops: the HUD's values are OFF"), false;
		g_hostUiTrue = reinterpret_cast<int (*)(uint16_t)>(g_loHost->find("UI_IsTrue"));
		g_hostUiRoot = reinterpret_cast<uint16_t (*)(int)>(g_loHost->find("UI_GetRootModel"));
		return g_hostUiTrue && g_hostUiRoot;
	}

	// The crosshair: its pieces come through the host one by one.
	using LoPieceFn = void (*)(int part, void *, float, float, float, float, float, int, int, float, const float *, void *, void *);
	LoPieceFn g_loPiece;
	void LoCrosshairPiece(int part, void *place, float x, float y, float z, float w, float h, int horz, int vert, float angle, const float *color, void *material, void *image)
	{
		(part == kRtSides ? &RtQuadHook<kRtSides> : &RtQuadHook<kRtCookOff>)(place, x, y, z, w, h, horz, vert, angle, color, material, image);
	}
	using LoAimFn = void (*)(int, uint8_t *, float *, float, float, float);
	LoAimFn g_loAim;
	void LoCrosshairAim(int lc, uint8_t *def, float *color, float x, float y, float scale) { RtCenterAdsHook(lc, def, color, x, y, scale); }
	void LoBeforeCrosshair(uint8_t *cg, uint8_t *ps) { RtShouldDrawHook(cg, ps); }
	void InstallLoReticle()
	{
		if (!g_rtEnable || g_rtInstalled)
			return;
		g_loPiece = reinterpret_cast<LoPieceFn>(g_loHost->find("CrosshairPiece"));
		g_loAim = reinterpret_cast<LoAimFn>(g_loHost->find("CrosshairAim"));
		g_rtCentrePic = reinterpret_cast<RtCentrePicFn>(g_loHost->find("CrosshairCentre"));
		if (!g_hostUiRoot || !g_loPiece || !g_loAim || !g_rtCentrePic)
		{
			Log("reticle: OFF, this build doesn't offer it");
			return;
		}
		g_rtQuad = +[](void *place, float x, float y, float z, float w, float h, int horz, int vert, float angle, const float *color, void *material, void *image) {
			g_loPiece(kRtSides, place, x, y, z, w, h, horz, vert, angle, color, material, image);
		};
		g_rtCenterAds = +[](int lc, uint8_t *def, float *color, float x, float y, float scale) -> int64_t { return g_loAim(lc, def, color, x, y, scale), 0; };
		g_rtShouldDraw = +[](uint8_t *, uint8_t *) { return true; };  // the game asks itself
		g_rtInstalled = g_loHost->wrap("CrosshairPiece", reinterpret_cast<void *>(&LoCrosshairPiece)) &&
		                g_loHost->wrap("CrosshairCentre", reinterpret_cast<void *>(&RtCentrePicHook)) &&
		                g_loHost->wrap("CrosshairAim", reinterpret_cast<void *>(&LoCrosshairAim)) &&
		                g_loHost->listen("BeforeCrosshair", reinterpret_cast<void *>(&LoBeforeCrosshair));
		Log("reticle: %s: hudItems.reticle.* published every frame (default_weapons %d, %d weapon line(s)), the engine crosshair hidden while LUI sets "
		    "hudItems.reticle.useLUI", g_rtInstalled ? "connected" : "OFF", g_rtDefaultWeapons, g_rtWeaponCount);
	}

	// The scope as a second view: the engine's own extra camera, set up before the engine looks which ones it needs.
	void InstallLoScopeView()
	{
		if (!g_svCount || g_svInstalled || !LoAddress("R_CodeImage_Create", kSvCreateImage))
			return;
		InstallLoScopeParams();
		LoPutBeforeGun(reinterpret_cast<void *>(&ScopeViewCalcHook), reinterpret_cast<void **>(&g_svNextCalc));
		g_svInstalled = g_loHost->listen("BeforeExtraCams", reinterpret_cast<void *>(&ScopeViewFrame));
		Log("scopeview: %s for %d weapon(s) (hip FOV %s, idle FOV %.2f, entity %d)", g_svInstalled ? "connected" : "OFF", g_svCount, g_svHipFov ? "on" : "off",
		    g_svIdleFov, g_svEntity);
	}

	// Hot reload in LibreOps3's edition for modders: animations have new contents at their old addresses. Our muted copies
	// point into what is gone: made anew before anything reads them.
	void LoAssetsReplaced(int type, const char *const *, int)
	{
		if ((type == 4 || type == 6) && g_stencilEnable && g_hostDepthStencil)  // models or materials: their shaders may be new
			PatchStencil("materials exchanged");
		if (type != 3)
			return;
		for (int h = 0; h < 2; h++)
			for (int s = 0; s < 2; s++)
				if (const uint8_t *real = g_srlSilentSrc[h][s])
					g_srlSilentSrc[h][s] = nullptr, SrlEnsureSilent(h, s, real);
	}

	bool InstallLibreOps()
	{
		if (!ApplyLibreOpsAddresses())
			return false;
		g_wtExe = WtExe::LibreOps;
		g_vmWeaponCheck = 1;  // the function comes by name: no call site to check
		DropUnhostedFeatures();
		FinishLocomotionConfig();
		FinishSwayConfig();
		const bool ui = InstallLoUi();
		const bool sway = SwayConfigured(), loco = LocomotionConfigured();
		const bool melee = InstallLoEmptyMelee(), inspect = InstallLoInspect();
		const bool trees = ApplyLoReloadAddresses();
		const bool reloads = trees && ((g_srCount && g_srEnable) || (g_srlGunCount && g_srlEnable));
		if (trees)
			InstallVmNodes();  // before the first tree is made, and only if something asked for more nodes
		const bool interrupts = InstallLoInterrupt(), fireTime = InstallLoFireTime(), slide = InstallLoSlide(), skeleton = InstallLoSkeleton();
		InstallLoAmmoCap();
		InstallLoLaser();
		if (!g_additiveCount && !g_ammoHideCount && !g_wopCount && !sway && !loco && !melee && !inspect && !reloads && !interrupts &&
		    !slide && !fireTime && !skeleton && g_vm.mode == kVmOff && !GesturesWanted() && !(ui && (g_rtEnable || g_sluiEnable)) && !g_svCount && !g_slyCount && !g_rbCount && !g_mwlCount)
		{
			Log("libreops: the cfg asks for nothing that is hosted; nothing to do");
			return false;
		}
		FinishSlotConfig();
		g_treeHookLive = g_loHost->listen("BeforeViewWeaponTree", reinterpret_cast<void *>(&PerfBeforeTreeBuild));
		g_additiveHooked = g_loHost->listen("AfterViewWeaponAnim", reinterpret_cast<void *>(&LoAfterViewWeaponAnim));
		if (!g_additiveHooked)
			return false;
		if (reloads)
		{
			InstallSegReload();
			InstallToggleAdsKeep();
			InstallScriptedReload();  // after segreload, whose hook it goes on to
		}
		InstallSprintLayer();
		InstallRechamberBlend();
		InstallMwLayers();
		InstallGestures();
		if (g_wopCount || sway)
		{
			// The game's own functions first: a frame may come between two of these lines only on this same thread, but the
			// hooks call them unconditionally.
			auto wrap = [](const char *place, auto &orig, void *fn) {
				void *game = g_loHost->wrap(place, fn);
				orig = reinterpret_cast<std::remove_reference_t<decltype(orig)>>(game);
				if (!game)
					Log("libreops: place %s refused", place);
				return game != nullptr;
			};
			const bool gun = LoPutBeforeGun(reinterpret_cast<void *>(&CalcWeaponPosHook), reinterpret_cast<void **>(&g_calcWeaponPos));
			const bool view = wrap("ViewAxis", g_viewAnglesToAxis, reinterpret_cast<void *>(&ViewAxisHook));
			const bool fire = wrap("ViewFireRecoil", g_fireRecoil, reinterpret_cast<void *>(&FireRecoilHook));
			g_swayHooked = sway && gun;
			bool kicks = false;
			for (int i = 0; i < g_wopCount; i++)
				kicks |= g_wops[i].kickCount > 0;
			g_loClientActive = reinterpret_cast<void *(*)(int)>(g_loHost->find("CL_GetLocalClientGlobals"));
			g_kickReturnHooked = g_wopKickReturn && kicks && g_loClientActive;
			Log("libreops: gun placement %s, camera %s, per-shot kick %s, kick return %s", gun ? "on" : "OFF", view ? "on" : "OFF", fire ? "on" : "OFF",
			    g_kickReturnHooked ? "on" : "off");
		}
		InstallLoVmFov();
		InstallLoScopeView();
		InstallScopeAaBypass();
		InstallScopeLui();
		InstallLoReticle();
		g_loHost->listen("AssetsReplaced", reinterpret_cast<void *>(&LoAssetsReplaced));
		ResolveAllVariants();
		if (g_perfCfgWatch)
			StartCfgWatch();
		Log("libreops: connected, no code patched (%d layer(s), %d ammo hide(s), %d gun(s) with weapon offsets, sway %s, locomotion %s)", g_additiveCount, g_ammoHideCount,
		    g_wopCount, sway ? "on" : "off", loco ? "on" : "off");
		return true;
	}
}
