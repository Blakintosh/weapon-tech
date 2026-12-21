// IW7 / IW8-style per-weapon ADS fire-time scalar (opt-in per weapon). Included by weapon_tech.h after bo3_screload.h.
//
// In IW7 / IW8, weapons can fire faster or slower while aiming down sights (e.g. X-Eon slower/more accurate in ADS,
// RPR Evo / variant fire-rate scalars). IW8 computes the multiplier smoothly from the ADS fraction:
//     m = 1 + (scalar - 1) * clamp(fWeaponPosFrac, 0, 1)
//     fireTime = max(1, (int)(baseFireTime * m))    (skipped when |1 - m| <= 1e-6)
// where scalar < 1.0 shortens fireTime (faster RPM in ADS) and scalar > 1.0 lengthens fireTime (slower RPM in ADS).
//
// BO3 Enhanced BG path (mapped from enh.i64):
//   PM_Weapon (0x27C1EA0) -> fire check (0x27B75F0) -> BeginFiring (0x27B6170).
//   Site A (0x27B6324) calls BG_GetFireTime(weapon) (0x27D1190) to set weaponTime (ps+0x54+0x1C*hand); sites B (0x27B6466)
//   and C (0x27B6480) call it for the reduced-kick window (ps+0xA4). At all three sites rcx = weapon, rdi = ps, and rdx is
//   dead immediately after the call. Server Pmove and client prediction both execute this BG path, so both stay in sync.
//
// Double Tap (specialty_rof / specialty_doubletap2):
//   BO3 applies Double Tap in BG_UpdateWeaponTimers (0x27B4AC0) by draining weaponTime faster (msec / 0.75) rather than
//   modifying fireTime. Scaling BG_GetFireTime's result therefore stacks multiplicatively with Double Tap automatically.
//
// Retail exe: addresses are not yet mapped (fails closed cleanly with a log line on retail).
//
// Config (read at start; a gun without a line takes its wop_alias source's):
//   ads_fire_scale=<weapon>,<scalar>   fire-time scalar at full ADS (< 1 faster, > 1 slower, 1 = off; range 0.05..10)
//   ads_fire_scale_enable=0|1          master switch (default 1 when any lines exist)
//   ads_fire_scale_debug=0|1           bind lines, WeaponDef edge-case warnings (+0xA20 / +0x14C8), and shot trace (hotlog)
#pragma once

namespace
{
	constexpr int kAfMaxGuns = 192;
	constexpr int kAfMaxAliases = 256;

	// Enhanced RVAs (retail not yet mapped)
	uintptr_t kAfGetFireTime = 0x27D1190;
	uintptr_t kAfSiteA = 0x27B6324;  // BeginFiring: weaponTime = BG_GetFireTime(weapon)
	uintptr_t kAfSiteB = 0x27B6466;  // BeginFiring: reduced-kick window (ADS >= 1)
	uintptr_t kAfSiteC = 0x27B6480;  // BeginFiring: reduced-kick window (hip)

	struct AfEntry
	{
		char weapon[64];
		float scale;  // fireTime multiplier at full ADS (< 1 faster, > 1 slower)
	};
	struct AfAlias
	{
		char weapon[64], source[64];
	};
	AfEntry g_afEntries[kAfMaxGuns];
	int g_afCount;
	AfAlias g_afAliases[kAfMaxAliases];
	int g_afAliasCount;
	bool g_afEnable = true;
	bool g_afDebug;
	bool g_afHooked;

	// Per-variant cache (512 variants, refreshed when g_perfGen changes).
	float g_afVarScale[512];
	uint32_t g_afVarGen[512];
	bool g_afVarWarned[512];

	bool ParseAdsFireLine(const char *line, bool &known)
	{
		if (strncmp(line, "wop_alias=", 10) == 0)
		{
			known = false;  // record and pass on to bo3_wop.h
			char w[64] = {}, s[64] = {};
			if (sscanf_s(line + 10, "%63[^,],%63[^, \t#]", w, static_cast<unsigned>(sizeof(w)), s, static_cast<unsigned>(sizeof(s))) == 2 &&
			    g_afAliasCount < kAfMaxAliases)
			{
				strcpy_s(g_afAliases[g_afAliasCount].weapon, w);
				strcpy_s(g_afAliases[g_afAliasCount++].source, s);
			}
			return true;
		}
		known = strncmp(line, "ads_fire_scale", 14) == 0 && (line[14] == '=' || line[14] == '_');
		if (!known)
			return true;
		int v;
		if (sscanf_s(line, "ads_fire_scale_enable=%d", &v) == 1)
			return (g_afEnable = v != 0), true;
		if (sscanf_s(line, "ads_fire_scale_debug=%d", &v) == 1)
			return (g_afDebug = v != 0), true;
		if (strncmp(line, "ads_fire_scale=", 15) != 0)
			return false;
		char w[64] = {};
		float sc = 0.0f;
		if (sscanf_s(line + 15, "%63[^,],%f", w, static_cast<unsigned>(sizeof(w)), &sc) != 2 || !w[0] || !(sc > 0.0f))
			return false;
		if (sc < 0.05f)
			sc = 0.05f;
		else if (sc > 10.0f)
			sc = 10.0f;
		for (int i = 0; i < g_afCount; i++)
			if (_stricmp(g_afEntries[i].weapon, w) == 0)
				return (g_afEntries[i].scale = sc), true;
		if (g_afCount >= kAfMaxGuns)
			return false;
		strcpy_s(g_afEntries[g_afCount].weapon, w);
		g_afEntries[g_afCount++].scale = sc;
		return true;
	}

	float AfLookupByName(const char *name)
	{
		if (!name || !name[0])
			return 1.0f;
		const char *look = name;
		for (int pass = 0; pass < 4 && look; pass++)
		{
			for (int i = 0; i < g_afCount; i++)
				if (_stricmp(g_afEntries[i].weapon, look) == 0)
					return g_afEntries[i].scale;
			const char *src = nullptr;
			for (int i = 0; i < g_afAliasCount; i++)
				if (_stricmp(g_afAliases[i].weapon, look) == 0)
					src = g_afAliases[i].source;
			look = src;
		}
		return 1.0f;
	}

	float AfVariantScale(int variant)
	{
		if (!g_afCount || !g_afEnable)
			return 1.0f;
		const int idx = variant & 0x1FF;
		const uint32_t gen = g_perfGen ? g_perfGen : 1;
		if (g_afVarGen[idx] == gen)
			return g_afVarScale[idx];
		const uint8_t *vdef = At<uint8_t *>(kWeaponVariants)[idx];
		const char *name = vdef && FastReadable(vdef, 0x20) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
		float sc = 1.0f;
		if (name && FastReadable(name, 8))
			sc = AfLookupByName(name);
		g_afVarScale[idx] = sc;
		g_afVarGen[idx] = gen;
		if (sc != 1.0f && !g_afVarWarned[idx])
		{
			g_afVarWarned[idx] = true;
			const uint8_t *wdef = vdef ? *reinterpret_cast<const uint8_t *const *>(vdef + 0x18) : nullptr;
			if (g_afDebug)
				Log("ads_fire_scale: %s (variant %d) -> %.4f", name ? name : "?", idx, sc);
			if (wdef && FastReadable(wdef, 0x14D0))
			{
				const int lastFt = *reinterpret_cast<const int32_t *>(wdef + 0xA20);
				const int initShots = *reinterpret_cast<const int32_t *>(wdef + 0x14C8);
				if (lastFt > 0 || initShots > 0)
					Log("ads_fire_scale: %s has WeaponDef lastFireTime=%d / initShots=%d (those bypass BG_GetFireTime)",
					    name ? name : "?", lastFt, initShots);
			}
		}
		return sc;
	}

	// IW8 BG_GetFireTimerLerpToADSScale: smooth lerp 1 -> s over fWeaponPosFrac (0..1).
	float AfMultiplier(int variant, const uint8_t *ps)
	{
		if (!ps)
			return 1.0f;
		const float s = AfVariantScale(variant);
		if (s == 1.0f)
			return 1.0f;
		float f = *reinterpret_cast<const float *>(ps + kPsAdsFraction);
		if (f < 0.0f)
			f = 0.0f;
		else if (f > 1.0f)
			f = 1.0f;
		const float m = 1.0f + (s - 1.0f) * f;
		return fabsf(1.0f - m) <= 1e-6f ? 1.0f : m;
	}

	// Double Tap check matching BG_UpdateWeaponTimers (0x27B4AC0): specialty_rof (bit 75 = perks[2] & 0x800) or
	// specialty_doubletap2 (bit 18 = perks[0] & 0x40000), after weapon perk modifiers (kSrlPerkMods).
	bool AfHasDoubleTap(uint64_t weapon, const uint8_t *ps)
	{
		if (!ps || !kSrlPerkMods)
			return false;
		uint32_t perks[4];
		memcpy(perks, ps + kSrlPsPerks, sizeof(perks));
		reinterpret_cast<void (*)(uint64_t, uint32_t *)>(g_base + kSrlPerkMods)(weapon, perks);
		return ((perks[2] & 0x800u) != 0) || ((perks[0] & 0x40000u) != 0);
	}

	// Effective fire-time multiplier for WOP / kick cadence (bo3_additive.h): ADS scalar (when hooked) x Double Tap (0.75).
	float AfWopFireScale(uint64_t weapon, const uint8_t *ps)
	{
		if (!ps)
			return 1.0f;
		float m = g_afHooked ? AfMultiplier(static_cast<int>(weapon & 0x1FF), ps) : 1.0f;
		if (AfHasDoubleTap(weapon, ps))
			m *= 0.75f;
		return m;
	}

	using AfGetFireTimeFn = int (*)(uint64_t weapon);
	AfGetFireTimeFn g_afOrigGetFireTime;

	int AdsFireTimeHook(uint64_t weapon, uint8_t *ps)
	{
		const int t = g_afOrigGetFireTime(weapon);
		if (t <= 0)
			return t;
		const float m = AfMultiplier(static_cast<int>(weapon & 0x1FF), ps);
		if (m == 1.0f)
			return t;
		const int r = static_cast<int>(static_cast<float>(t) * m);
		const int out = r < 1 ? 1 : r;
		if (g_afDebug && g_hotLog)
			Log("ads_fire_scale: variant %d ads %.2f scale %.3f: %d ms -> %d ms",
			    static_cast<int>(weapon & 0x1FF), *reinterpret_cast<const float *>(ps + kPsAdsFraction), m, t, out);
		return out;
	}

	void InstallAdsFireScale()
	{
		// Always provide Double Tap (+ ADS scale when hooked) to WOP so cadence checks stay accurate under Double Tap.
		g_wopFireScaleFn = &AfWopFireScale;
		if (!g_afCount || !g_afEnable || g_afHooked || WtDebugSkip("adsfire"))
			return;
		if (IsRetailExe())
		{
			Log("ads_fire_scale: %d weapon line(s) configured, but retail addresses are not yet mapped; not installed", g_afCount);
			return;
		}
		// Verify Site A (required) and its surrounding instructions in BeginFiring (0x27B6170).
		static const uint8_t kPreA[] = {0x8B, 0x86, 0xC4, 0x14, 0x00, 0x00, 0xEB, 0x08, 0x48, 0x8B, 0xCB};  // 0x27B6319..0x27B6323
		static const uint8_t kPostA[] = {0x4C, 0x8B, 0x74, 0x24, 0x50, 0x49, 0x8D, 0x56, 0x03, 0x48, 0x6B, 0xCA, 0x1C, 0x89, 0x04, 0x39};
		auto checkCall = [&](uintptr_t callRva, const char *label) -> bool {
			const uint8_t *p = At<uint8_t>(callRva);
			if (p[0] != 0xE8)
			{
				Log("ads_fire_scale: %s at +%zx is %02X, expected E8; not installed", label, callRva, p[0]);
				return false;
			}
			int32_t rel = 0;
			memcpy(&rel, p + 1, 4);
			const uintptr_t target = static_cast<uintptr_t>(callRva + 5 + rel);
			if (target != kAfGetFireTime)
			{
				Log("ads_fire_scale: %s at +%zx calls +%zx, expected +%zx; not installed", label, callRva, target, kAfGetFireTime);
				return false;
			}
			return true;
		};
		if (!CodeMatches(kAfSiteA - 11, kPreA, sizeof(kPreA)) || !checkCall(kAfSiteA, "site A") ||
		    !CodeMatches(kAfSiteA + 5, kPostA, sizeof(kPostA)))
		{
			Log("ads_fire_scale: BeginFiring site A shape mismatch; not installed");
			return;
		}
		// Verify Sites B and C (optional reduced-kick window in BeginFiring): patched only if the whole block matches.
		static const uint8_t kPreB[] = {0xF3, 0x0F, 0x10, 0x87, 0xFC, 0x02, 0x00, 0x00, 0x48, 0x8B, 0xCB, 0x0F, 0x2F, 0xC2, 0x72, 0x1A};
		static const uint8_t kMidBC[] = {0x0F, 0xAF, 0x86, 0x08, 0x12, 0x00, 0x00, 0x03, 0x86, 0xB8, 0x09, 0x00, 0x00, 0x89, 0x87, 0xA4, 0x00, 0x00, 0x00, 0xEB, 0x38};
		static const uint8_t kPostC[] = {0x0F, 0xAF, 0x86, 0x68, 0x12, 0x00, 0x00, 0x03, 0x86, 0xB8, 0x09, 0x00, 0x00, 0x89, 0x87, 0xA4, 0x00, 0x00, 0x00};
		const bool bcOk = CodeMatches(kAfSiteB - 16, kPreB, sizeof(kPreB)) && checkCall(kAfSiteB, "site B") &&
		                  CodeMatches(kAfSiteB + 5, kMidBC, sizeof(kMidBC)) && checkCall(kAfSiteC, "site C") &&
		                  CodeMatches(kAfSiteC + 5, kPostC, sizeof(kPostC));

		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(At<uint8_t>(kAfSiteA)), 0x1000));
		if (!stub)
		{
			Log("ads_fire_scale: no memory near the exe; not installed");
			return;
		}
		g_afOrigGetFireTime = reinterpret_cast<AfGetFireTimeFn>(At<uint8_t>(kAfGetFireTime));
		// mov rdx, rdi ; jmp [rip] ; <AdsFireTimeHook>
		stub[0] = 0x48;
		stub[1] = 0x8B;
		stub[2] = 0xD7;
		memcpy(stub + 3, "\xFF\x25\x00\x00\x00\x00", 6);
		void *fn = reinterpret_cast<void *>(&AdsFireTimeHook);
		memcpy(stub + 9, &fn, 8);
		FlushInstructionCache(GetCurrentProcess(), stub, 17);

		auto patchSite = [&](uintptr_t callRva) {
			uint8_t *site = At<uint8_t>(callRva);
			const int32_t newRel = static_cast<int32_t>(stub - (site + 5));
			DWORD old;
			VirtualProtect(site + 1, 4, PAGE_EXECUTE_READWRITE, &old);
			memcpy(site + 1, &newRel, 4);
			VirtualProtect(site + 1, 4, old, &old);
			FlushInstructionCache(GetCurrentProcess(), site, 5);
		};
		patchSite(kAfSiteA);
		int patched = 1;
		if (bcOk)
		{
			patchSite(kAfSiteB);
			patchSite(kAfSiteC);
			patched = 3;
		}
		g_afHooked = true;
		Log("ads_fire_scale: hooked %d BeginFiring call site(s); %d weapon line(s), %d alias(es)", patched, g_afCount, g_afAliasCount);
		for (int i = 0; i < g_afCount; i++)
			Log("ads_fire_scale:   %s -> %.4f", g_afEntries[i].weapon, g_afEntries[i].scale);
	}
}
