#pragma once
// LUI-in-Scope Reticle telemetry bridge (opt-in: [features] scope_lui = on, or scope_lui_enable=1).
// Implements the Phase 2 CPU -> LUI UI-model publisher of patches/LUI_SCOPE_RETICLE_FEASIBILITY_RE.md:
//   - Zero overhead when disabled or when no weapon configures wtScopeLui / scope_lui_weapon=.
//   - When holding a non-wtScopeLui weapon, writes hudItems.scopeReticle.active = 0 ONCE on transition and does ZERO
//     work per frame thereafter.
//   - Every frame while holding a wtScopeLui weapon (wop_alias= inheritance supported), publishes controller-0 UI models
//     under hudItems.scopeReticle.* (reusing bo3_reticle.h / bo3_inspect_hud.h's verified Enhanced & Retail UI model
//     table and kInsHudCreateModel / kInsHudSetInt / kRtSetReal / kRtSetString):
//       active       (int 0/1)    1 when held weapon has wtScopeLui, 0 otherwise
//       widget       (string)     LUI widget name (e.g. JokrScopeReticle)
//       slot         (int)        UI3D window index 0..5 (default 5)
//       size         (int)        UI3D window pixel resolution 64..1680 (default 1024)
//       adsFraction  (real 0..1)  ps + kPsAdsFraction
//       weapon       (string)     held WeaponVariantDef->name
//       ammoInClip   (int)        ClipAmmo(ps, weapon), clamped >= 0
//       noAmmo       (int 0/1)    1 when ammoInClip == 0
//       isFiring     (int 0/1)    1 when weaponState is 6 or 7
//       isReloading  (int 0/1)    1 when weaponState is 10..20
//       pitchDeg     (real)       cg->refdefViewAngles[0]
//       swayX, swayY (real)       bo3_scoperelief.h extraClipPlane0.xy when active, else 0
//
// Config (weapon_tech.cfg; live-reloadable once enabled at startup):
//   [features] scope_lui = on|off                            (default off)
//   scope_lui_enable=0|1                                     global enable (default 0)
//   scope_lui_debug=0|1                                      2 Hz trace in weapon_tech.log
//   scope_lui_slot=<0..5>                                    default UI3D slot (default 5)
//   scope_lui_size=<64..1680>                                default UI3D pixel size (default 1024)
//   scope_lui_weapon=<weapon>,<widget>[,<slot>[,<size>]]     per-weapon registration (inherits via wop_alias=)
//   [weapon:<w>] wtScopeLui = <widget>[,<slot>[,<size>]]     format v2 per-weapon form
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
	// Deterministic zero-padded layout so wt_cfgdump's FNV-1a table hash is stable.
	struct ScopeLuiEntry
	{
		char weapon[64];
		char widget[96];
		int slot;  // 0..5 (default 5)
		int size;  // 64..1680 px (default 1024)
	};
	struct ScopeLuiAlias
	{
		char weapon[64];
		char source[64];
	};

	constexpr int kSluiMaxWeapons = 128, kSluiMaxAliases = 256;
	ScopeLuiEntry g_sluiEntries[kSluiMaxWeapons];
	int g_sluiCount;
	ScopeLuiAlias g_sluiAliases[kSluiMaxAliases];
	int g_sluiAliasCount;
	bool g_sluiEnable;  // default off unless [features] scope_lui = on or scope_lui_enable=1
	bool g_sluiDebug;
	bool g_sluiConfiguredAtStart;
	int g_sluiDefaultSlot = 5;
	int g_sluiDefaultSize = 1024;
	unsigned g_sluiCfgGen = 1;

	void ScopeLuiResetConfig()
	{
		g_sluiCount = 0;
		g_sluiAliasCount = 0;
		g_sluiEnable = false;
		g_sluiDebug = false;
		g_sluiDefaultSlot = 5;
		g_sluiDefaultSize = 1024;
		g_sluiCfgGen++;
	}

	bool SluiParseBool(const char *s, bool &out)
	{
		while (*s == ' ' || *s == '\t')
			s++;
		auto end = [](char c) { return !c || c == ' ' || c == '\t' || c == '#' || c == '\r' || c == '\n'; };
		if ((!_strnicmp(s, "on", 2) && end(s[2])) || (!_strnicmp(s, "true", 4) && end(s[4])) ||
		    (!_strnicmp(s, "yes", 3) && end(s[3])) || (s[0] == '1' && end(s[1])))
			return (out = true), true;
		if ((!_strnicmp(s, "off", 3) && end(s[3])) || (!_strnicmp(s, "false", 5) && end(s[5])) ||
		    (!_strnicmp(s, "no", 2) && end(s[2])) || (s[0] == '0' && end(s[1])))
			return (out = false), true;
		return false;
	}

	bool SluiParseInt(const char *s, int &out)
	{
		while (*s == ' ' || *s == '\t')
			s++;
		char *end = nullptr;
		const long v = strtol(s, &end, 10);
		if (end == s)
			return false;
		while (*end == ' ' || *end == '\t')
			end++;
		if (*end != 0 && *end != '#' && *end != '\r' && *end != '\n')
			return false;
		out = static_cast<int>(v);
		return true;
	}

	int SluiSplit(char *s, char **f, int max)
	{
		int n = 0;
		for (char *p = s; n < max;)
		{
			f[n++] = p;
			p = strchr(p, ',');
			if (!p)
				break;
			*p++ = 0;
		}
		for (int i = 0; i < n; i++)
		{
			while (*f[i] == ' ' || *f[i] == '\t')
				f[i]++;
			for (char *e = f[i] + strlen(f[i]); e > f[i] && (e[-1] == ' ' || e[-1] == '\t'); *--e = 0) {}
		}
		return n;
	}

	// Parses scope_lui_enable= / scope_lui_debug= / scope_lui_slot= / scope_lui_size= / scope_lui_weapon=
	// (and records wop_alias= while leaving known=false so downstream parsers see it too).
	bool ParseScopeLuiLine(const char *line, bool &known)
	{
		known = false;
		char buf[512];
		if (strncmp(line, "wop_alias=", 10) == 0)
		{
			strncpy_s(buf, line + 10, _TRUNCATE);
			buf[strcspn(buf, "#\r\n")] = 0;
			char *f[3];
			if (SluiSplit(buf, f, 3) >= 2 && f[0][0] && f[1][0] && strlen(f[0]) < 64 && strlen(f[1]) < 64 &&
			    g_sluiAliasCount < kSluiMaxAliases)
			{
				memset(&g_sluiAliases[g_sluiAliasCount], 0, sizeof(g_sluiAliases[g_sluiAliasCount]));
				strcpy_s(g_sluiAliases[g_sluiAliasCount].weapon, f[0]);
				strcpy_s(g_sluiAliases[g_sluiAliasCount++].source, f[1]);
			}
			return true;
		}
		if (strncmp(line, "scope_lui_", 10) != 0)
			return true;
		known = true;
		const char *eq = strchr(line, '=');
		if (!eq)
			return false;
		const char *v = eq + 1;
		auto is = [&](const char *k) { return static_cast<size_t>(eq - line) == strlen(k) && !strncmp(line, k, eq - line); };
		if (is("scope_lui_enable"))
			return SluiParseBool(v, g_sluiEnable);
		if (is("scope_lui_debug"))
			return SluiParseBool(v, g_sluiDebug);
		if (is("scope_lui_slot"))
		{
			int slot = 0;
			if (!SluiParseInt(v, slot) || slot < 0 || slot > 5)
				return false;
			g_sluiDefaultSlot = slot;
			return true;
		}
		if (is("scope_lui_size"))
		{
			int sz = 0;
			if (!SluiParseInt(v, sz) || sz < 64 || sz > 1680)
				return false;
			g_sluiDefaultSize = sz;
			return true;
		}
		if (is("scope_lui_weapon"))
		{
			strncpy_s(buf, v, _TRUNCATE);
			buf[strcspn(buf, "#\r\n")] = 0;
			char *f[6];
			const int n = SluiSplit(buf, f, 6);
			if (n < 2 || n > 4 || !f[0][0] || !f[1][0] || strlen(f[0]) >= 64 || strlen(f[1]) >= 96)
				return false;
			int slot = g_sluiDefaultSlot;
			int size = g_sluiDefaultSize;
			if (n >= 3 && f[2][0])
			{
				if (!SluiParseInt(f[2], slot) || slot < 0 || slot > 5)
					return false;
			}
			if (n >= 4 && f[3][0])
			{
				if (!SluiParseInt(f[3], size) || size < 64 || size > 1680)
					return false;
			}
			ScopeLuiEntry e;
			memset(&e, 0, sizeof(e));
			strcpy_s(e.weapon, f[0]);
			strcpy_s(e.widget, f[1]);
			e.slot = slot;
			e.size = size;
			for (int i = 0; i < g_sluiCount; i++)
			{
				if (_stricmp(g_sluiEntries[i].weapon, e.weapon) == 0)
				{
					g_sluiEntries[i] = e;
					g_sluiCfgGen++;
					return true;
				}
			}
			if (g_sluiCount >= kSluiMaxWeapons)
				return false;
			g_sluiEntries[g_sluiCount++] = e;
			g_sluiCfgGen++;
			return true;
		}
		return false;
	}

	bool ScopeLuiWantsAnimHook() { return g_sluiConfiguredAtStart || (g_sluiEnable && g_sluiCount > 0); }

	void ScopeLuiReloadText(const char *text)
	{
		ScopeLuiResetConfig();
		char line[4096];
		for (const char *p = text; (p = NextCfgLine(p, line, sizeof(line))) != nullptr;)
		{
			line[strcspn(line, "\r\n")] = 0;
			bool known = false;
			if (!ParseScopeLuiLine(line, known) && known)
				Log("scope_lui: live reload: bad line '%s'", line);
		}
		if (FeatOff(kFtScopeLui))
			ScopeLuiResetConfig();
		else if (FeatOn(kFtScopeLui))
			g_sluiEnable = true;
		Log("scope_lui: live: enable %d, %d weapon(s), %d alias(es), default slot %d size %d, debug %d",
		    g_sluiEnable, g_sluiCount, g_sluiAliasCount, g_sluiDefaultSlot, g_sluiDefaultSize, g_sluiDebug);
	}

	// ---- runtime UI model bridge (controller 0, hudItems.scopeReticle.*) -------------------------------------------
	struct ScopeLuiModels
	{
		uint16_t root;
		uint16_t active, widget, slot, size;
		uint16_t adsFraction, weapon, ammoInClip, noAmmo;
		uint16_t isFiring, isReloading, pitchDeg, swayX, swayY;
	} g_sluiModel;

	bool g_sluiActivePublished;  // true while hudItems.scopeReticle.active == 1 (drives one-shot 0 transition)

	bool ScopeLuiEnsureModels()
	{
		if (!InspectHudRootsOk())
			return false;
		const uint16_t root = InsHudRoot(0);
		if (!root)
			return false;
		const auto create = reinterpret_cast<RtCreateFn>(At<uint8_t>(kInsHudCreateModel));
		auto make = [&](const char *name) {
			char path[64];
			snprintf(path, sizeof(path), "hudItems.scopeReticle.%s", name);
			return create(root, path, true, 0);
		};
		// Re-check two leaf indices per active frame so a map load / UI tree reset never writes stale indices.
		ScopeLuiModels &m = g_sluiModel;
		if (root == m.root && make("active") == m.active && make("swayY") == m.swayY)
			return true;
		if (m.root && g_sluiDebug)
			Log("scope_lui: models stale (root %u -> %u, active %u), recreating", m.root, root, m.active);
		m.root = root;
		m.active = make("active");
		m.widget = make("widget");
		m.slot = make("slot");
		m.size = make("size");
		m.adsFraction = make("adsFraction");
		m.weapon = make("weapon");
		m.ammoInClip = make("ammoInClip");
		m.noAmmo = make("noAmmo");
		m.isFiring = make("isFiring");
		m.isReloading = make("isReloading");
		m.pitchDeg = make("pitchDeg");
		m.swayX = make("swayX");
		m.swayY = make("swayY");
		Log("scope_lui: models created under root %u", root);
		return true;
	}

	void ScopeLuiSetInactive()
	{
		if (!g_sluiActivePublished)
			return;
		g_sluiActivePublished = false;
		if (!ScopeLuiEnsureModels() || !g_sluiModel.active)
			return;
		const auto setInt = reinterpret_cast<RtSetIntFn>(At<uint8_t>(kInsHudSetInt));
		setInt(g_sluiModel.active, 0);
		if (g_sluiDebug)
			Log("scope_lui: active -> 0");
	}

	void ScopeLuiOff() { ScopeLuiSetInactive(); }

	// O(1) memoized weapon -> ScopeLuiEntry lookup (supports up to 4 wop_alias= hops with cycle guard).
	const ScopeLuiEntry *ScopeLuiLookup(int variant, const char *&outWeaponName)
	{
		static int s_variant = -1;
		static unsigned s_gen, s_perfGen;
		static const ScopeLuiEntry *s_entry;
		static const uint8_t *s_ptr;
		static const char *s_name;
		const uint8_t *p = variant ? At<uint8_t *>(kWeaponVariants)[variant & 0x1FF] : nullptr;
		if (variant == s_variant && p == s_ptr && s_gen == g_sluiCfgGen && s_perfGen == g_perfGen)
		{
			outWeaponName = s_name;
			return s_entry;
		}
		s_variant = variant;
		s_ptr = p;
		s_gen = g_sluiCfgGen;
		s_perfGen = g_perfGen;
		s_entry = nullptr;
		s_name = "";
		const char *name = p && FastReadable(p, 8) ? *reinterpret_cast<const char *const *>(p) : nullptr;
		ReadCache rc;
		const size_t span = name ? rc.Span(name) : 0;
		if (!span || strnlen(name, span) >= span)
		{
			outWeaponName = s_name;
			return nullptr;
		}
		s_name = name;
		const char *look = name;
		const char *seen[4] = {};
		for (int pass = 0; pass < 4 && look; pass++)
		{
			bool cycle = false;
			for (int k = 0; k < pass; k++)
				cycle |= _stricmp(seen[k], look) == 0;
			if (cycle)
				break;
			seen[pass] = look;
			for (int i = 0; i < g_sluiCount; i++)
				if (_stricmp(g_sluiEntries[i].weapon, look) == 0)
					s_entry = &g_sluiEntries[i];
			if (s_entry)
				break;
			const char *src = nullptr;
			for (int i = 0; i < g_sluiAliasCount; i++)
				if (_stricmp(g_sluiAliases[i].weapon, look) == 0)
					src = g_sluiAliases[i].source;
			look = src;
		}
		if (g_sluiDebug)
			Log("scope_lui: holding %s -> %s (widget '%s', slot %d, size %d)", name, s_entry ? s_entry->weapon : "none",
			    s_entry ? s_entry->widget : "-", s_entry ? s_entry->slot : -1, s_entry ? s_entry->size : 0);
		outWeaponName = s_name;
		return s_entry;
	}

	// Called from AfterViewWeaponAnim (game/LUI thread, once per frame).
	void ScopeLuiFrame(uint8_t *ps)
	{
		if (!g_sluiEnable || g_sluiCount <= 0 || !ps)
		{
			if (g_sluiActivePublished)
				ScopeLuiSetInactive();
			return;
		}
		const uint64_t weapon = *reinterpret_cast<const uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		const char *weaponName = "";
		const ScopeLuiEntry *entry = variant ? ScopeLuiLookup(variant, weaponName) : nullptr;
		if (!entry)
		{
			// Non-wtScopeLui weapon: flip active -> 0 once on transition, then ZERO work per frame.
			if (g_sluiActivePublished)
				ScopeLuiSetInactive();
			return;
		}
		if (!ScopeLuiEnsureModels())
			return;

		const auto setInt = reinterpret_cast<RtSetIntFn>(At<uint8_t>(kInsHudSetInt));
		const auto setReal = reinterpret_cast<RtSetRealFn>(At<uint8_t>(kRtSetReal));
		const auto setString = reinterpret_cast<RtSetStringFn>(At<uint8_t>(kRtSetString));
		const ScopeLuiModels &m = g_sluiModel;

		const float rawAds = *reinterpret_cast<const float *>(ps + kPsAdsFraction);
		const float adsFrac = rawAds < 0.0f ? 0.0f : rawAds > 1.0f ? 1.0f : rawAds;
		const int clipRaw = ClipAmmo(ps, weapon);
		const int ammoInClip = clipRaw >= 0 ? clipRaw : 0;
		const int noAmmo = ammoInClip == 0 ? 1 : 0;
		const int state = *reinterpret_cast<const int32_t *>(ps + kPsWeaponState);
		const int isFiring = (state == 6 || state == 7) ? 1 : 0;
		const int isReloading = (state >= 10 && state <= 20) ? 1 : 0;
		const uint8_t *cg = ps - kCgPredictedPs;
		const float pitchDeg = *reinterpret_cast<const float *>(cg + kCgRefdefViewAngles);
		float swayX = 0.0f, swayY = 0.0f;
		SrlfGetSway(swayX, swayY);

		setInt(m.active, 1);
		setString(m.widget, entry->widget);
		setInt(m.slot, entry->slot);
		setInt(m.size, entry->size);
		setReal(m.adsFraction, adsFrac);
		setString(m.weapon, weaponName ? weaponName : "");
		setInt(m.ammoInClip, ammoInClip);
		setInt(m.noAmmo, noAmmo);
		setInt(m.isFiring, isFiring);
		setInt(m.isReloading, isReloading);
		setReal(m.pitchDeg, pitchDeg);
		setReal(m.swayX, swayX);
		setReal(m.swayY, swayY);
		g_sluiActivePublished = true;

		static double s_lastLog;
		if (g_sluiDebug)
		{
			const double now = GameNow();
			if (now - s_lastLog > 0.5)
			{
				s_lastLog = now;
				Log("scope_lui: %s -> %s (slot %d, %dpx) ads %.2f clip %d noAmmo %d fire %d reload %d pitch %.1f sway (%.3f %.3f)",
				    weaponName, entry->widget, entry->slot, entry->size, adsFrac, ammoInClip, noAmmo, isFiring, isReloading,
				    pitchDeg, swayX, swayY);
			}
		}
	}

	void InstallScopeLui()
	{
		if (!g_sluiEnable || WtDebugSkip("scope_lui"))
			return;
		if (!WtExeSupported() && !IsLibreOpsExe())
		{
			Log("scope_lui: unknown exe; not installed");
			return;
		}
		g_sluiConfiguredAtStart = true;
		const bool hudOk = InspectHudRootsOk();
		Log("scope_lui: enabled (%d weapon(s), %d alias(es), default slot %d size %d, anim hook %s, hud roots %s, debug %d)",
		    g_sluiCount, g_sluiAliasCount, g_sluiDefaultSlot, g_sluiDefaultSize, g_additiveHooked ? "in" : "inactive",
		    hudOk ? "ok" : "MISSING", g_sluiDebug);
	}
}
