// Scripted reloads (MW2019+ count reloads): a magazine reload plays the clip chosen by its round count, e.g. a 5-round
// Mosin at 2 rounds plays reload_3. Both supported exes (the extra viewmodel nodes, bo3_vmnodes.h). Research and design:
// docs/research/SCRIPTED_RELOAD.md. Included by weapon_tech.h after bo3_vmnodes.h.
//
// Choosing the clip (BG and the viewmodel make the same choice from the same ps): missing = clipSize - clip,
// loaded = min(missing, stock) (the rounds BG will add). A `loaded` entry matches that count; an `old` entry matches the
// clip the reload would have begun with had the stock covered it, clipSize - loaded, which is the clip itself while the
// stock lasts (scripted_reload_account=0: the clip itself, always). An `any` entry matches every count: a plain
// magazine gun's own reload / reload_empty (or its fast / ADS versions) with no per-count clips.
// The set is `fast` while the fast-reload perk is on (scripted_reload_fast=perk / perk2x, and the gun has fast /
// fast_ads entries), else `hip`; a fast set with nothing for this reload falls back to the hip set (at BO3's 2x).
// In the set, best first: an exact count (an `empty` line, with an empty clip, over a plain one), the nearest count
// (scripted_reload_fallback=clamp), an `any` line (`empty` first, with an empty clip), else the stock reload.
// The twin set (`ads` for hip, `fast_ads` for fast): the twin of an entry has the same key, count and empty flag; with
// the stock reload as the base, the twin set is searched on its own (so a gun can have a stock hip reload and its own
// ADS reload), and that twin is fitted to the stock time.
//
// BG (server Pmove and client prediction both run it): the reload begin 0x1427B06B0 (its three call sites, the ones
// bo3_segreload.h redirects too; this hook chains onto whatever is there) picks anim 39 RELOAD / 40 RELOAD_EMPTY and
// writes weaponTime (ps+0x54) and the add time weaponDelay (ps+0x58). Afterwards, when an entry matches: weaponTime =
// the entry clip's length (XAnimParts frames / fps), weaponDelay = its add time (the cfg value, else the last reload_add
// notetrack, else the stock ratio reloadAddTime / reloadTime). Ammo is still added by BG when weaponDelay runs out
// (loaded rounds), so nothing else changes. The ps anim stays 39 / 40, so every engine rule keyed on it holds. Only the
// ps being processed is written, from that ps and the cfg (and the loaded assets, the same on both sides).
// A bolt gun reloaded with its bolt still to cycle (an empty Mosin: BG state 14) spends weaponDelay twice: first on the
// bolt (BG's own delay is kept), then BG re-arms it from the GDT add (0x1427B29E0); that re-arm is redirected to the
// entry's add - the bolt delay, so the rounds land at the entry's add there too.
//
// Viewmodel (client only): nodes 40 (reloadAnim) and 41 (reloadEmptyAnim) become hubs (bo3_vmnodes.h) over
// [the stock clip, entry 0, entry 1, ...] at 198.. (40) and 198 + n + 1.. (41). When the ps anim (with its restart bit)
// changes to 39 / 40, the chosen child (and its ADS twin) restart and the rest go to 0. The rate is the child's length /
// weaponTime (1 for an entry, whose time BG set to its length; a twin over the stock child is fitted to the stock time),
// x2 under the fast-reload perk as the engine does for its own reload anims (0x1404DB320), so the engine plays it and
// runs its notetracks itself. A twin pair is crossfaded by
// the ADS fraction each frame (both keep a 0.001 floor so neither loses its time). A count without an entry plays the
// stock child at the stock speed.
//
// ADS reloads: a gun with ads entries (or fast_ads ones, with scripted_reload_fast on) gets WeaponDef reloadWhileAds
// (+0xE6F, linker 0x116F) set, which keeps BG's ADS fraction from dropping in reload states (0x1427A9F30); a gun without
// them keeps BO3's hip-only reload.
// scripted_reload_ads_hold=0 leaves the flag to the GDT ("reloadWhileAds" "1").
//
// Config (weapon_tech.cfg, flat lines; read at start):
//   scripted_reload=<weapon>,<old|loaded>,<count>,<xanim>[,<add ms>|add:<ms>][,set:<hip|ads|fast|fast_ads>][,empty]
//                               one per count and set (up to 64 per gun, 192 guns); a later line for the same key, set and
//                               empty flag replaces the earlier one. `empty`: only when the clip is 0 (and then it beats
//                               the plain line for that count: MW's reload_empty_N)
//   scripted_reload=<weapon>,any,<xanim>[,<add ms>|add:<ms>][,set:<hip|ads|fast|fast_ads>][,empty]
//                               (`*` = `any`) every count: a magazine gun's own tactical / empty reload, fast reload or
//                               ADS reload. Exact counts (and clamp) win over it. A gun whose lines are all fast /
//                               fast_ads keeps the stock reload while scripted_reload_fast is off, so a gun pack can ship
//                               its fast clips and the map decides
//   scripted_reload_fallback=<weapon>,<clamp|stock>   a count with no line: the nearest line (clamp) or the stock reload
//                               (stock, the default); e.g. a 12-round PaP with clips up to 10
//   scripted_reload_account=0   old keys match the clip as it is, even when the stock can't fill the mag (default 1)
//   scripted_reload_ads_hold=0  don't set reloadWhileAds for guns with ADS entries (default 1)
//   scripted_reload_toggle_ads=0  let the reload key cancel toggle-ADS on every gun, as BO3 does (default 1: kept on guns
//                               with reloadWhileAds; installs with the viewmodel hook, even without scripted_reload= lines)
//   scripted_reload_fast=perk   the fast / fast_ads sets play while the fast-reload perk (Speed Cola) is on, at the
//                               clip's own speed (MW sleight of hand: BG's 2x perk drain is cancelled for them)
//   scripted_reload_fast=perk2x the same, with BO3's 2x on top (the fast clip at double speed)
//                               (default off: which perk picks which clips is the map's call, so a map's cfg turns it on)
//   scripted_reload_enable=0    off switch (default 1)
//   scripted_reload_debug=1     begin / bind lines and a 1 Hz trace while reloading (begin lines: perf_hotlog=1)
// A gun with no lines of its own takes its wop_alias source's (own lines win).
#pragma once

namespace
{
	constexpr int kSrlMaxEntries = 64, kSrlMaxGuns = 192;  // as kMwlMaxGuns: a whole map's / pack's guns
	constexpr uint32_t kSrlHubs[2] = {40, 41};  // reloadAnim, reloadEmptyAnim (ps anim 39 / 40)
	enum SrlSet { kSrlHip, kSrlAds, kSrlFast, kSrlFastAds, kSrlSets };
	const char *const kSrlSetNames[kSrlSets] = {"hip", "ads", "fast", "fast_ads"};
	enum SrlKey { kSrlOld, kSrlLoaded, kSrlAny };  // kSrlAny: every count (value 0)
	uintptr_t kSrlClipSize = 0x27C8260;    // BG_GetClipSize(weapon), attachment-scaled (the reload begin's half test uses it)
	uintptr_t kSrlAmmoWeapon = 0x27C6640;  // weapon -> the value heldWeapons[] stores for its stock (ammoNotInClip)
	uintptr_t kSrlPerkMods = 0x27D1DA0;    // (weapon, u32 perks[4] in/out): the perks as the weapon modifies them
	constexpr size_t kSrlPsStock = 0x648, kSrlPsPerks = 0xAF4, kSrlDefReloadWhileAds = 0xE6F;
	constexpr uint32_t kSrlFastReloadBit = 0x10000000;  // perks[0]: 0x1404DB320 doubles reload anim rates with it

	struct SrlEntry
	{
		int key, value, set;
		char xanim[96];
		int addMs;        // 0 = from the notes / the stock ratio
		bool emptyOnly;   // `empty`: only when the clip is 0 (MW's reload_empty_N: the bolt / brass first)
	};
	struct SrlGun
	{
		char weapon[64];
		SrlEntry e[kSrlMaxEntries];
		int n;
		bool hasSet[kSrlSets];
		bool clamp;  // scripted_reload_fallback=<weapon>,clamp: a count without a line takes the nearest one
	};
	SrlGun g_srlGuns[kSrlMaxGuns];
	int g_srlGunCount;
	bool g_srlToggleAds = true, g_srlToggleHooked;
	bool g_srlEnable = true, g_srlDebug, g_srlHooked, g_srlDelayHooked, g_srlAccount = true, g_srlAdsHold = true, g_srlFastPerk, g_srlFastDouble;

	using SrlLoopBeginFn = uint64_t (*)(int64_t unused, uint8_t *ps, int hand, char *emptyOut);
	SrlLoopBeginFn g_srlOrig[3];
	// The bolt reload's add (state 14, below): BG's delay-expiry handler 0x1427B29E0 (called from 0x1427B2D90 and
	// 0x1427B2F40 when weaponDelay runs out) re-arms weaponDelay = the GDT add - the bolt time while the bolt is still to
	// cycle; its two call sites are redirected so the re-arm becomes the entry's add - the delay already spent.
	uintptr_t kSrlDelayDone = 0x27B29E0;                    // (pm, ps, hand)
	uintptr_t kSrlDelayDoneSites[2] = {0x27B2DCE, 0x27B2FBD};
	uintptr_t kSrlNeedsRechamber = 0x27A7680;               // (ps, weapon): the held weapon's +0x2C bit 0x10
	using SrlDelayDoneFn = uint64_t (*)(int64_t pm, uint8_t *ps, int hand);
	SrlDelayDoneFn g_srlDelayOrig[2];
	// Per clientNum, set at the begin of a bolt reload with an entry (the server and every prediction replay of the begin
	// write the same values): bit 31 | variant, the entry's add (in BG's timer units) and the bolt delay BG armed.
	struct SrlBoltLatch
	{
		uint32_t tag;
		int add, first;
	};
	SrlBoltLatch g_srlBolt[64];
	// Per clientNum, the reload whose weaponTime an entry set (bit 31 | variant << 16 | the ps anim with its restart bit),
	// for bo3_interrupt.h, whose interrupt point is a fraction of that time (and resolved on the entry's clip).
	struct SrlTimingLatch
	{
		uint32_t tag;
		int total, clipMs, entry;
		const char *xanim;
	};
	SrlTimingLatch g_srlTiming[64];

	SrlGun *SrlGunNamed(const char *weapon, bool create)
	{
		for (int i = 0; i < g_srlGunCount; i++)
			if (!_stricmp(g_srlGuns[i].weapon, weapon))
				return &g_srlGuns[i];
		if (!create || g_srlGunCount >= kSrlMaxGuns)
			return nullptr;
		SrlGun *g = &g_srlGuns[g_srlGunCount++];
		strcpy_s(g->weapon, weapon);
		return g;
	}

	bool ParseScriptedReloadLine(const char *line, bool &known)
	{
		known = strncmp(line, "scripted_reload", 15) == 0 && (line[15] == '=' || line[15] == '_');
		if (!known)
			return true;
		int v;
		if (sscanf_s(line, "scripted_reload_enable=%d", &v) == 1)
			return (g_srlEnable = v != 0), true;
		if (sscanf_s(line, "scripted_reload_debug=%d", &v) == 1)
			return (g_srlDebug = v != 0), true;
		if (sscanf_s(line, "scripted_reload_account=%d", &v) == 1)
			return (g_srlAccount = v != 0), true;
		if (sscanf_s(line, "scripted_reload_toggle_ads=%d", &v) == 1)
			return (g_srlToggleAds = v != 0), true;
		if (sscanf_s(line, "scripted_reload_ads_hold=%d", &v) == 1)
			return (g_srlAdsHold = v != 0), true;
		if (strncmp(line, "scripted_reload_fast=", 21) == 0)
		{
			const char *m = line + 21;
			if (!_strnicmp(m, "perk2x", 6))
				return g_srlFastPerk = g_srlFastDouble = true;
			if (!_strnicmp(m, "perk", 4))
				return (g_srlFastPerk = true), (g_srlFastDouble = false), true;
			if (!_strnicmp(m, "off", 3) || m[0] == '0')
				return (g_srlFastPerk = false), true;
			return false;
		}
		if (strncmp(line, "scripted_reload_fallback=", 25) == 0)
		{
			char f[2][96] = {};
			if (SlotSplit(line + 25, f, 2) != 2 || !f[0][0])
				return false;
			const bool clamp = !_stricmp(f[1], "clamp");
			if (!clamp && _stricmp(f[1], "stock"))
				return false;
			SrlGun *g = SrlGunNamed(f[0], true);
			return g && ((g->clamp = clamp), true);
		}
		if (strncmp(line, "scripted_reload=", 16) != 0)
			return false;
		char f[7][96] = {};
		const int n = SlotSplit(line + 16, f, 7);
		if (n < 3 || !f[0][0])
			return false;
		const int key = !_stricmp(f[1], "old") ? kSrlOld : !_stricmp(f[1], "loaded") ? kSrlLoaded
		                : !_stricmp(f[1], "any") || !strcmp(f[1], "*") ? kSrlAny : -1;
		if (key < 0)
			return false;
		char *end;
		const long count = strtol(f[2], &end, 10);
		const bool isCount = end != f[2] && !*end;
		long value = 0;
		int xf = 3;  // the xanim's field
		if (key == kSrlAny)
			xf = isCount && n >= 4 ? 3 : 2;  // any,<xanim>,...; a count written anyway (any,0,<xanim>) is skipped
		else if (!isCount || count < 0 || count > 1023 || (key == kSrlLoaded && count == 0))
			return false;
		else
			value = count;
		if (n <= xf || !f[xf][0])
			return false;
		int add = 0, set = kSrlHip;
		bool emptyOnly = false;
		for (int i = xf + 1; i < n; i++)
		{
			if (!_stricmp(f[i], "empty"))
				emptyOnly = true;
			else if (!_strnicmp(f[i], "set:", 4))
			{
				set = -1;
				for (int s = 0; s < kSrlSets; s++)
					if (!_stricmp(f[i] + 4, kSrlSetNames[s]))
						set = s;
				if (set < 0)
					return false;
			}
			else if (!_strnicmp(f[i], "add:", 4))
			{
				const char *num = f[i] + 4;
				char *aend = nullptr;
				const long ms = strtol(num, &aend, 10);
				if (aend == num || *aend || ms < 0)
					return false;
				add = static_cast<int>(ms);
			}
			else if (f[i][0])
			{
				add = atoi(f[i]);
				if (!add && f[i][0] != '0')  // kept as before (an add of 0), but a misspelt option shouldn't pass silently
					Log("scripted_reload: '%s': '%s' isn't an add time, add:<ms>, set: or empty; ignored", line, f[i]);
			}
		}
		SrlGun *g = SrlGunNamed(f[0], true);
		if (!g)
			return false;
		SrlEntry *e = nullptr;
		for (int i = 0; i < g->n && !e; i++)
			if (g->e[i].key == key && g->e[i].value == value && g->e[i].set == set && g->e[i].emptyOnly == emptyOnly)
				e = &g->e[i];
		if (!e)
		{
			if (g->n >= kSrlMaxEntries)
				return false;
			e = &g->e[g->n++];
		}
		e->key = key, e->value = static_cast<int>(value), e->set = set;
		strcpy_s(e->xanim, f[xf]);
		e->addMs = add > 0 ? add : 0;
		e->emptyOnly = emptyOnly;
		g->hasSet[set] = true;
		VnRequire(kVnPoolReload, 2 * (g->n + 1));  // two hubs, each over the stock clip + every entry
		VnAllowHub(kSrlHubs[0]);
		VnAllowHub(kSrlHubs[1]);
		return true;
	}

	// The wop_alias source of a weapon name (the alias table bo3_segreload.h fills from every wop_alias= line), or null.
	const char *WtAliasSource(const char *name)
	{
		for (int i = 0; i < g_srAliasCount; i++)
			if (!_stricmp(g_srAliases[i].weapon, name))
				return g_srAliases[i].source;
		return nullptr;
	}

	// Whether any of the gun's lines can ever play: fast / fast_ads lines only with scripted_reload_fast on.
	bool SrlLive(const SrlGun &g)
	{
		return g.hasSet[kSrlHip] || g.hasSet[kSrlAds] || (g_srlFastPerk && (g.hasSet[kSrlFast] || g.hasSet[kSrlFastAds]));
	}
	// The gun's own lines, else its wop_alias source's (a PaP that plays the base gun's anims). A gun whose own lines can't
	// play (fast lines with scripted_reload_fast off) is the stock reload: own lines still win over the source's.
	const SrlGun *SrlGunForVariant(const uint8_t *vdef)
	{
		const char *name = vdef && FastReadable(vdef, 8) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
		if (!name || !FastReadable(name, 1))
			return nullptr;
		for (int pass = 0; pass < 2 && name; pass++, name = WtAliasSource(name))
			for (int i = 0; i < g_srlGunCount; i++)
				if (!_stricmp(g_srlGuns[i].weapon, name) && g_srlGuns[i].n)
					return SrlLive(g_srlGuns[i]) ? &g_srlGuns[i] : nullptr;
		return nullptr;
	}
	// ADS clips that can play (fast_ads only with scripted_reload_fast on): the gun holds ADS through its reloads.
	bool SrlHasAds(const SrlGun &g) { return g.hasSet[kSrlAds] || (g_srlFastPerk && g.hasSet[kSrlFastAds]); }
	uint32_t SrlFirstChild(const SrlGun &g, int hub) { return VnPoolBase(kVnPoolReload) + static_cast<uint32_t>(hub) * (g.n + 1); }

	// ---- the choice (BG and the viewmodel both call this with the same ps) ----------------------------------------------
	int SrlClipNow(uint8_t *ps, uint64_t weapon)
	{
		const int32_t *clip = weapon ? SrClip(ps, weapon) : nullptr;
		return clip ? *clip : -1;
	}
	int SrlStock(uint8_t *ps, uint64_t weapon)
	{
		const uint64_t key = reinterpret_cast<SrWeaponFn>(g_base + kSrlAmmoWeapon)(weapon);
		for (int i = 0; i < 15; i++)
			if (*reinterpret_cast<uint64_t *>(ps + kSrPsHeld + i * kSrPsHeldStride) == key)
				return *reinterpret_cast<int32_t *>(ps + kSrlPsStock + i * 4);
		return -1;
	}
	bool SrlFastPerk(uint8_t *ps, uint64_t weapon)
	{
		uint32_t perks[4];
		memcpy(perks, ps + kSrlPsPerks, sizeof(perks));
		reinterpret_cast<void (*)(uint64_t, uint32_t *)>(g_base + kSrlPerkMods)(weapon, perks);
		return (perks[0] & kSrlFastReloadBit) != 0;
	}
	struct SrlPick
	{
		int base = -1, twin = -1;  // entry indices (-1 = none: the stock clip / no twin)
		int clip = -1, stock = -1, clipSize = 0, loaded = 0;
		bool fast = false, clamped = false, any = false;
	};
	// The best entry of one set for this reload (-1: none): an exact count (an empty-only line, with an empty clip, over a
	// plain one; a loaded key over an old one), then the nearest count (scripted_reload_fallback=clamp), then an `any`
	// line (empty-only first, with an empty clip).
	int SrlFind(const SrlGun &g, int set, const SrlPick &p, int oldValue, bool empty, bool *clamped)
	{
		int best = -1, bestRank = -1;
		for (int i = 0; i < g.n; i++)
		{
			const SrlEntry &e = g.e[i];
			if (e.set != set || e.key == kSrlAny || (e.emptyOnly && !empty))
				continue;
			const bool hit = e.key == kSrlLoaded ? e.value == p.loaded : e.value == oldValue;
			const int rank = !hit ? -1 : (e.emptyOnly ? 2 : 0) + (e.key == kSrlLoaded ? 1 : 0);
			if (rank > bestRank)
				bestRank = rank, best = i;
		}
		if (best >= 0)
			return best;
		// the nearest count (in rounds loaded), the larger one on a tie; an empty-only line wins a tie with an empty clip
		if (g.clamp)
		{
			int bestDist = INT_MAX, bestLoads = -1;
			bool bestEmpty = false;
			for (int i = 0; i < g.n; i++)
			{
				const SrlEntry &e = g.e[i];
				if (e.set != set || e.key == kSrlAny || (e.emptyOnly && !empty))
					continue;
				const int loads = e.key == kSrlLoaded ? e.value : p.clipSize - e.value;
				const int dist = loads > p.loaded ? loads - p.loaded : p.loaded - loads;
				if (dist < bestDist || (dist == bestDist && (loads > bestLoads || (loads == bestLoads && e.emptyOnly && !bestEmpty))))
					bestDist = dist, bestLoads = loads, bestEmpty = e.emptyOnly, best = i;
			}
			if (best >= 0)
			{
				if (clamped)
					*clamped = true;
				return best;
			}
		}
		for (int i = 0; i < g.n; i++)
		{
			const SrlEntry &e = g.e[i];
			if (e.set == set && e.key == kSrlAny && (!e.emptyOnly || empty) && (best < 0 || e.emptyOnly))
				best = i;
		}
		return best;
	}
	SrlPick SrlChoose(const SrlGun &g, uint8_t *ps, uint64_t weapon)
	{
		SrlPick p;
		p.clip = SrlClipNow(ps, weapon);
		if (p.clip < 0)
			return p;
		p.clipSize = static_cast<int>(reinterpret_cast<SrWeaponFn>(g_base + kSrlClipSize)(weapon));
		p.stock = SrlStock(ps, weapon);
		const int missing = p.clipSize - p.clip;
		p.loaded = p.stock >= 0 && p.stock < missing ? p.stock : missing;
		const int oldValue = g_srlAccount ? p.clipSize - p.loaded : p.clip;
		const bool empty = p.clip == 0;
		// The fast set while the perk is on (scripted_reload_fast=perk / perk2x); when it has nothing for this reload, the
		// hip set (played under BO3's own 2x, as a stock reload would be).
		p.fast = g_srlFastPerk && (g.hasSet[kSrlFast] || g.hasSet[kSrlFastAds]) && SrlFastPerk(ps, weapon);
		for (int pass = 0; pass < 2; pass++)
		{
			const int base = p.fast ? kSrlFast : kSrlHip, twinSet = base + 1;
			p.clamped = false;
			p.base = SrlFind(g, base, p, oldValue, empty, &p.clamped);
			p.twin = -1;
			if (p.base >= 0)
			{
				// the twin of an entry: the same key, count and empty flag
				const SrlEntry &b = g.e[p.base];
				for (int i = 0; i < g.n; i++)
					if (g.e[i].set == twinSet && g.e[i].key == b.key && g.e[i].value == b.value && g.e[i].emptyOnly == b.emptyOnly)
						p.twin = i;
			}
			else
				p.twin = SrlFind(g, twinSet, p, oldValue, empty, nullptr);  // over the stock clip: the twin set's own best
			if (p.base >= 0 || p.twin >= 0 || !p.fast)
				break;
			p.fast = false;
		}
		p.any = p.base >= 0 && g.e[p.base].key == kSrlAny;
		return p;
	}

	// The last reload_add notetrack of a clip (fraction 0..1), or -1.
	float SrlLastReloadAdd(const uint8_t *parts)
	{
		if (!FastReadable(parts, 0xD0))
			return -1;
		const int count = parts[0xC8];
		const uint8_t *notes = *reinterpret_cast<const uint8_t *const *>(parts + 0xC0);
		if (!count || !notes || !FastReadable(notes, 16 * static_cast<size_t>(count)))
			return -1;
		float last = -1;
		for (int i = 0; i < count; i++)
			for (size_t field : {size_t(8), size_t(0), size_t(12)})
			{
				const char *txt = IkScrText(*reinterpret_cast<const uint32_t *>(notes + 16 * i + field));
				if (txt && !_stricmp(txt, "reload_add"))
				{
					const float t = *reinterpret_cast<const float *>(notes + 16 * i + 4);
					last = t > last ? t : last;
					break;
				}
			}
		return last;
	}

	// ---- BG: after the reload begin -------------------------------------------------------------------------------------
	void SrlAfterBegin(uint8_t *ps, int hand, const SrlPick &p, const SrlGun *g)
	{
		if (hand != 0 || !g || p.clip < 0)
			return;
		const int state = SrI32(ps, kSrPsWeaponState), anim = SrAnim(ps) & 0x1FFF;
		if (state < 12 || state > 14 || (anim != kSrAnimReload && anim != kSrAnimReloadEmpty))
			return;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon);
		if (reinterpret_cast<SrBoolFn>(g_base + kSrIsSegmented)(weapon))
			return;
		if (p.base < 0)
		{
			if (g_srlDebug)
				HotLog("scripted_reload: client %d %s: clip %d stock %d (loads %d of %d) has no %s entry; stock reload%s%s (anim %d, %d ms)",
				       SrI32(ps, kSrPsClientNum), g->weapon, p.clip, p.stock, p.loaded, p.clipSize, p.fast ? "fast" : "hip",
				       p.twin >= 0 ? " + ADS twin " : "", p.twin >= 0 ? g->e[p.twin].xanim : "", anim, SrI32(ps, kSrPsWeaponTime));
			return;
		}
		const SrlEntry &e = g->e[p.base];
		const uint8_t *parts = VnFindParts(e.xanim);
		int len = VnPartsMs(parts);
		if (!parts || len <= 0)
		{
			static int s_missing;
			if (s_missing++ < 8)
				Log("scripted_reload: %s clip %d: '%s' isn't loaded (add it to the zone); stock reload", g->weapon, p.clip, e.xanim);
			return;
		}
		const int stockTime = SrI32(ps, kSrPsWeaponTime), stockAdd = SrI32(ps, 0x58);
		int add = e.addMs;
		const char *from = "cfg";
		if (add <= 0)
		{
			const float note = SrlLastReloadAdd(parts);
			if (note >= 0)
				add = static_cast<int>(note * len + 0.5f), from = "reload_add note";
			else
				add = stockTime > 0 ? static_cast<int>(static_cast<int64_t>(len) * stockAdd / stockTime) : len, from = "stock ratio";
		}
		add = add < 1 ? 1 : add > len ? len : add;
		// Under the perk BG drains the reload timers at 2x (measured; the engine doubles its reload anim rates to match,
		// 0x1404DB320). scripted_reload_fast=perk plays a fast clip at its own speed, so its times are doubled back;
		// perk2x keeps BO3's 2x on top of it.
		const int scale = p.fast && !g_srlFastDouble ? 2 : 1;
		len *= scale, add *= scale;
		SrI32(ps, kSrPsWeaponTime) = len;
		// State 14 is a bolt gun's reload with the bolt still to cycle (boltAction and the held weapon's needs-rechamber
		// flag, 0x1427A7680): BG spends weaponDelay twice there, first on the bolt (min(the bolt time, the add time)), then
		// re-armed for the add from the GDT add time. Its first delay is kept, so the add comes from the GDT there.
		const int clientNum = SrI32(ps, kSrPsClientNum) & 63;
		g_srlTiming[clientNum] = {0x80000000u | static_cast<uint32_t>(weapon & 0x1FF) << 16 | SrAnim(ps), len, len / scale,
		                          p.base, e.xanim};
		if (state != 14)
		{
			SrI32(ps, 0x58) = add;
			g_srlBolt[clientNum].tag = 0;
		}
		else
		{
			// BG's own first delay (the bolt) stays; the re-arm after it is ours (SrlDelayDoneHook).
			g_srlBolt[clientNum] = {0x80000000u | static_cast<uint32_t>(weapon & 0x1FF), add, stockAdd};
			from = g_srlDelayHooked ? "bolt reload (state 14): BG's bolt delay first, the rest re-armed" : "bolt reload (state 14): "
			       "BG's bolt delay, then its GDT add (the re-arm hook isn't in)";
		}
		if (g_srlDebug)
			HotLog("scripted_reload: client %d %s: clip %d stock %d (loads %d of %d)%s%s -> '%s'%s %d ms, delay %d ms (%s); stock was %d / %d "
			       "(anim %d)",
			       SrI32(ps, kSrPsClientNum), g->weapon, p.clip, p.stock, p.loaded, p.clipSize, p.fast ? " fast" : "",
			       p.clamped ? " (clamped)" : p.any ? " (any)" : "", e.xanim,
			       p.twin >= 0 ? " + ADS twin" : "", len, add, from, stockTime, stockAdd, anim);
	}

	template <int I>
	uint64_t SrlDelayDoneHook(int64_t pm, uint8_t *ps, int hand)
	{
		const uint64_t weapon = hand == 0 ? *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon) : 0;
		const bool bolt = weapon && SrI32(ps, kSrPsWeaponState) == 14 &&
		                  reinterpret_cast<bool (*)(uint8_t *, uint64_t)>(g_base + kSrlNeedsRechamber)(ps, weapon);
		const uint64_t r = g_srlDelayOrig[I](pm, ps, hand);
		if (!bolt)
			return r;
		SrlBoltLatch &l = g_srlBolt[SrI32(ps, kSrPsClientNum) & 63];
		if (l.tag != (0x80000000u | static_cast<uint32_t>(weapon & 0x1FF)) || SrI32(ps, 0x58) <= 0)
			return r;  // not ours, or BG didn't re-arm (it added the rounds already)
		const int rest = l.add - l.first;
		if (g_srlDebug)
			HotLog("scripted_reload: client %d: bolt done; the add re-armed %d -> %d ms (entry add %d - bolt %d)", SrI32(ps, kSrPsClientNum),
			       SrI32(ps, 0x58), rest < 1 ? 1 : rest, l.add, l.first);
		SrI32(ps, 0x58) = rest < 1 ? 1 : rest;
		return r;
	}

	template <int I>
	uint64_t SrlLoopBeginHook(int64_t unused, uint8_t *ps, int hand, char *emptyOut)
	{
		// The choice is made from the ps as it is before the begin (the clip and stock BG reads, before any ammo moves).
		SrlPick p;
		const SrlGun *g = nullptr;
		if (hand == 0)
		{
			const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon);
			g = weapon && (weapon & 0x1FF) ? SrlGunForVariant(SrVariant(weapon)) : nullptr;
			if (g)
				p = SrlChoose(*g, ps, weapon);
		}
		const uint64_t r = g_srlOrig[I](unused, ps, hand, emptyOut);
		if (hand == 0)
			g_srlTiming[SrI32(ps, kSrPsClientNum) & 63].tag = 0;  // a stock reload, unless SrlAfterBegin sets it
		SrlAfterBegin(ps, hand, p, g);
		return r;
	}

	// bo3_interrupt.h's g_intReloadTiming: the scripted reload in hand (the same ps anim, restart bit and all, as its begin).
	bool SrlReloadTiming(const uint8_t *ps, uint64_t weapon, int &total, int &clipMs, const char *&xanim, int &id)
	{
		const SrlTimingLatch &l = g_srlTiming[*reinterpret_cast<const int32_t *>(ps + kSrPsClientNum) & 63];
		const uint32_t tag = 0x80000000u | static_cast<uint32_t>(weapon & 0x1FF) << 16 | *reinterpret_cast<const uint16_t *>(ps + kSrPsWeapAnim);
		if (l.tag != tag || l.total <= 0 || !l.xanim)
			return false;
		total = l.total, clipMs = l.clipMs, xanim = l.xanim, id = l.entry;
		return true;
	}

	// ---- viewmodel ------------------------------------------------------------------------------------------------------
	// Dominant-only notes/sounds during hip + ADS reload crossfade:
	//   ads > 0.5f  -> ADS twin emits notes/sounds (hip child muted)
	//   ads <= 0.5f -> hip child emits notes/sounds (ADS twin muted; tiebreak = hip)
	// Each active twin slot gets a shallow XAnimParts copy with notifyCount=0, startupNotifyCount=0, and notify pointing
	// at a sentinel entry with time=2.0f (XAnimProcessClientNotify reads notify[0].time before checking notifyCount).
	// Uses FindAssetPools()[3].itemSize at runtime and zero new RVAs (identical on Enhanced and Retail).
	constexpr size_t kSrlMaxPartsSize = 0x400;
	constexpr size_t kSrlPartsNotify = 0xC0, kSrlPartsNotifyCount = 0xC8, kSrlPartsStartupCount = 0xD8;
	alignas(16) uint8_t g_srlSilentBuf[2][2][kSrlMaxPartsSize];
	const uint8_t *g_srlSilentSrc[2][2];
	uint32_t g_srlSilentNotify[4] = {0, 0x40000000u, 0, 0};  // time = 2.0f (never crossed in 0..1 non-looping playback)
	size_t g_srlPartsSize;
	bool g_srlMuteWarned;

	bool SrlIsSilentParts(const uint8_t *parts)
	{
		const uintptr_t p = reinterpret_cast<uintptr_t>(parts);
		const uintptr_t base = reinterpret_cast<uintptr_t>(g_srlSilentBuf);
		return p >= base && p < base + sizeof(g_srlSilentBuf);
	}
	const uint8_t *SrlRealParts(const uint8_t *parts)
	{
		if (!SrlIsSilentParts(parts))
			return parts;
		for (int h = 0; h < 2; h++)
			for (int s = 0; s < 2; s++)
				if (parts == g_srlSilentBuf[h][s] && g_srlSilentSrc[h][s])
					return g_srlSilentSrc[h][s];
		return parts;
	}
	size_t SrlPartsSize()
	{
		if (g_srlPartsSize)
			return g_srlPartsSize;
		const XAssetPool *pools = FindAssetPools();
		const size_t sz = pools ? pools[3].itemSize : 0;
		if (sz >= 0xE0 && sz <= kSrlMaxPartsSize)
			return g_srlPartsSize = sz;
		if (!g_srlMuteWarned)
		{
			g_srlMuteWarned = true;
			Log("scripted_reload: XAnimParts itemSize %zu out of range [0xE0..0x%zx]; twin notetrack muting off", sz, kSrlMaxPartsSize);
		}
		return 0;
	}
	const uint8_t *SrlEnsureSilent(int h, int slot, const uint8_t *real)
	{
		const size_t sz = SrlPartsSize();
		if (!sz || !real || !FastReadable(real, sz))
			return nullptr;
		uint8_t *dst = g_srlSilentBuf[h][slot];
		if (g_srlSilentSrc[h][slot] != real)
		{
			memcpy(dst, real, sz);
			if (!g_srlSilentNotify[2] && g_base)
				g_srlSilentNotify[2] = SlString("__wt_srl_mute", 0);
			const void *np = g_srlSilentNotify;
			memcpy(dst + kSrlPartsNotify, &np, sizeof(np));
			dst[kSrlPartsNotifyCount] = 0;
			if (IsLibreOpsExe())  // its search for the next note expects one before 2.0: one at 1.5, which no clip comes to
			{
				g_srlSilentNotify[1] = 0x3FC00000u;
				dst[kSrlPartsNotifyCount] = 1;
			}
			dst[kSrlPartsStartupCount] = 0;
			g_srlSilentSrc[h][slot] = real;
		}
		return dst;
	}
	void SrlSetLeafParts(void *tree, uint8_t *xa, uint32_t node, const uint8_t *parts)
	{
		if (!parts)
			return;
		VnU64(xa, node, 0x10) = reinterpret_cast<uint64_t>(parts);
		if (const uint32_t idx = Engine().getInfo(tree, node))
		{
			uint8_t *info = At<uint8_t>(kXAnimInfo + 0x58 * static_cast<size_t>(idx));
			if (*reinterpret_cast<const uint32_t *>(info + 0x30))
				*reinterpret_cast<const uint8_t **>(info + 0x08) = parts;
		}
	}

	struct SrlView
	{
		uint8_t *xa = nullptr;
		int variant = -1;
		const SrlGun *gun = nullptr;
		bool bound[2] = {}, smallLogged = false;
		uint16_t lastAnim = 0xFFFF;
		uint32_t active[2] = {}, twin[2] = {};
		const uint8_t *realParts[2][2] = {};  // [hub][0=hip, 1=twin]
		int domAds[2] = {-1, -1};             // -1 unset, 0 hip dominant, 1 ADS twin dominant
		float rate[2] = {1, 1}, twinRate[2] = {1, 1};
		double nextTrace = 0;
	} g_srlView;

	void SrlRestoreHubParts(void *tree, uint8_t *xa, SrlView &f, int h)
	{
		if (f.active[h] && f.realParts[h][0])
			SrlSetLeafParts(tree, xa, f.active[h], f.realParts[h][0]);
		if (f.twin[h] && f.realParts[h][1])
			SrlSetLeafParts(tree, xa, f.twin[h], f.realParts[h][1]);
		f.realParts[h][0] = f.realParts[h][1] = nullptr;
		f.domAds[h] = -1;
	}
	void SrlApplyTwinMute(void *tree, uint8_t *xa, SrlView &f, int h, bool adsDom)
	{
		if (!f.active[h] || !f.twin[h] || !f.realParts[h][0] || !f.realParts[h][1])
			return;
		const int want = adsDom ? 1 : 0;
		const uint8_t *hipSilent = adsDom ? SrlEnsureSilent(h, 0, f.realParts[h][0]) : nullptr;
		const uint8_t *twinSilent = !adsDom ? SrlEnsureSilent(h, 1, f.realParts[h][1]) : nullptr;
		SrlSetLeafParts(tree, xa, f.active[h], hipSilent ? hipSilent : f.realParts[h][0]);
		SrlSetLeafParts(tree, xa, f.twin[h], twinSilent ? twinSilent : f.realParts[h][1]);
		if (f.domAds[h] != want)
		{
			f.domAds[h] = want;
			if (g_srlDebug)
				HotLog("scripted_reload: hub %u notes/sounds -> %s (node %u '%s'; muted node %u)", kSrlHubs[h],
				       adsDom ? "ADS twin" : "hip", adsDom ? f.twin[h] : f.active[h],
				       VnPartsName(f.realParts[h][want]), adsDom ? f.active[h] : f.twin[h]);
		}
	}

	bool SrlBindHub(const SrlGun &g, void *tree, uint8_t *xa, int h)
	{
		const uint32_t hub = kSrlHubs[h], first = SrlFirstChild(g, h), kids = static_cast<uint32_t>(g.n + 1);
		if (VnHubIs(xa, hub, first, kids))
		{
			// Never keep a stale silent buffer if the view reset while a hub stayed bound.
			for (int i = 0; i < g.n; i++)
				if (SrlIsSilentParts(reinterpret_cast<const uint8_t *>(VnU64(xa, first + 1 + i, 0x10))))
					if (const uint8_t *p = VnFindParts(g.e[i].xanim))
						SrlSetLeafParts(tree, xa, first + 1 + i, p);
			return true;
		}
		if (VnU16(xa, hub, 0x02) != 0 || Engine().getInfo(tree, hub))
			return false;  // not the build's leaf, or an info made for the leaf is still alive: next frame
		for (uint32_t c = first; c < first + kids; c++)
			if (Engine().getInfo(tree, c))
				return false;
		const uint8_t *stock = SrlRealParts(reinterpret_cast<const uint8_t *>(VnU64(xa, hub, 0x10)));
		if (!VnPartsName(stock))
			return false;
		VnMakeLeaf(xa, first, hub, nullptr, stock);
		for (int i = 0; i < g.n; i++)
		{
			if (SrlIsSilentParts(reinterpret_cast<const uint8_t *>(VnU64(xa, first + 1 + i, 0x10))))
				VnU64(xa, first + 1 + i, 0x10) = 0;  // force fresh lookup instead of reusing silent copy
			if (!VnMakeLeaf(xa, first + 1 + i, hub, g.e[i].xanim))
				VnMakeLeaf(xa, first + 1 + i, hub, nullptr, stock);  // not loaded: BG keeps the stock time for it too
		}
		VnMakeHub(xa, hub, first, kids);
		if (g_srlDebug || g_vnDebug)
			Log("scripted_reload: %s: node %u is a hub over %u..%u (stock '%s' + %d count clip(s))", g.weapon, hub, first,
			    first + kids - 1, VnPartsName(stock), g.n);
		return true;
	}

	// reloadWhileAds for a gun with ADS entries (once per WeaponDef; BG reads the same byte on every side of this process).
	void SrlAdsHold(const SrlGun &g, const uint8_t *vdef)
	{
		static const uint8_t *s_done[512];  // one per WeaponDef (at most one per variant)
		static int s_n;
		uint8_t *def = vdef && FastReadable(vdef, kSrVarDef + 8) ? *reinterpret_cast<uint8_t *const *>(vdef + kSrVarDef) : nullptr;
		if (!g_srlAdsHold || !SrlHasAds(g) || !def || !FastReadable(def + kSrlDefReloadWhileAds, 1))
			return;
		for (int i = 0; i < s_n; i++)
			if (s_done[i] == def)
				return;
		if (s_n < 512)
			s_done[s_n++] = def;
		const uint8_t was = def[kSrlDefReloadWhileAds];
		def[kSrlDefReloadWhileAds] = 1;
		Log("scripted_reload: %s: reloadWhileAds %u -> 1 (it has ADS reload clips; ADS stays up through its reloads)", g.weapon, was);
	}

	// Resolves a scripted-reload hub node (40/41) to its dominant active child leaf, unwrapping muted twin XAnimParts.
	bool SrlActiveReloadLeaf(uint8_t *ps, void *tree, int playing, const uint8_t *&parts, float &time, int &node)
	{
		const SrlView &f = g_srlView;
		if (!ps || !tree || !f.gun || !VnGrownXa(tree))
			return false;
		uint8_t *xa = FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		const uint64_t weapon = *reinterpret_cast<const uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		if (!xa || xa != f.xa || variant != f.variant)
			return false;
		int h = -1;
		if (playing == static_cast<int>(kSrlHubs[0]))
			h = 0;
		else if (playing == static_cast<int>(kSrlHubs[1]))
			h = 1;
		if (h < 0 || !f.bound[h])
			return false;
		const uint16_t wa = *reinterpret_cast<const uint16_t *>(ps + kSrPsWeapAnim);
		if ((wa & 0x1FFF) == static_cast<int>(kSrlHubs[h]) - 1 && wa != f.lastAnim)
			return false;  // SrlVmFrame has not switched the hub's child for this reload yet
		uint32_t child = f.twin[h] && f.domAds[h] == 1 ? f.twin[h] : f.active[h];
		uint32_t info = child ? Engine().getInfo(tree, child) : 0;
		if (!info && f.twin[h])
		{
			const uint32_t alt = child == f.active[h] ? f.twin[h] : f.active[h];
			if (alt)
			{
				child = alt;
				info = Engine().getInfo(tree, child);
			}
		}
		if (!info)
			return false;
		const uint8_t *in = At<uint8_t>(kXAnimInfo + 0x58 * static_cast<size_t>(info));
		if (!*reinterpret_cast<const uint32_t *>(in + 0x30))
			return false;
		const uint8_t *p = SrlRealParts(*reinterpret_cast<const uint8_t *const *>(in + 0x08));
		if (!p || !FastReadable(p, 0xD0))
			return false;
		parts = p;
		time = *reinterpret_cast<const float *>(in + 0x10);
		node = static_cast<int>(child);
		return true;
	}

	void SrlVmFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		SrlView &f = g_srlView;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		uint8_t *xa = tree && FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		if (variant != f.variant || xa != f.xa)
		{
			if (f.xa && f.xa == xa && tree && VnGrownXa(tree))
				for (int h = 0; h < 2; h++)
					SrlRestoreHubParts(tree, xa, f, h);
			f = SrlView();
			f.variant = variant, f.xa = xa;
			const uint8_t *vdef = variant ? At<uint8_t *>(kWeaponVariants)[variant] : nullptr;
			f.gun = SrlGunForVariant(vdef);
			f.lastAnim = *reinterpret_cast<uint16_t *>(ps + kSrPsWeapAnim);
			if (f.gun && !reinterpret_cast<SrBoolFn>(g_base + kSrIsSegmented)(weapon))
				SrlAdsHold(*f.gun, vdef);
		}
		if (!f.gun || !xa)
			return;
		if (reinterpret_cast<SrBoolFn>(g_base + kSrIsSegmented)(weapon))
			return;
		if (!VnGrownXa(tree))
		{
			if (!f.smallLogged)
				Log("scripted_reload: %s: this viewmodel's XAnim_s has %d entries, not %d (allocated before the DLL loaded?); the "
				    "count clips can't play here, a fresh game start fixes it", f.gun->weapon, FastReadable(xa, 8) ? VnCount(xa) : -1, VnTotal());
			f.smallLogged = true;
			return;
		}
		const uint16_t wa = *reinterpret_cast<uint16_t *>(ps + kSrPsWeapAnim);
		const int anim = wa & 0x1FFF;
		const float ads = Clamp01(*reinterpret_cast<float *>(ps + kPsAdsFraction));
		auto setGoal = Engine().setGoal;
		auto partsOf = [&](uint32_t n) { return reinterpret_cast<const uint8_t *>(VnU64(xa, n, 0x10)); };
		for (int h = 0; h < 2; h++)
		{
			if (!f.bound[h] || !VnHubIs(xa, kSrlHubs[h], SrlFirstChild(*f.gun, h), static_cast<uint32_t>(f.gun->n + 1)))
			{
				f.bound[h] = SrlBindHub(*f.gun, tree, xa, h);
				if (!f.bound[h])
					continue;
			}
			const uint32_t first = SrlFirstChild(*f.gun, h);
			// A new reload anim on this hub (the restart bit flips on every start): pick and restart its child (and twin).
			if (anim == static_cast<int>(kSrlHubs[h]) - 1 && wa != f.lastAnim)
			{
				const SrlPick p = SrlChoose(*f.gun, ps, weapon);
				const uint32_t child = p.base >= 0 ? first + 1 + p.base : first, twin = p.twin >= 0 ? first + 1 + p.twin : 0;
				const int wt = SrI32(ps, kSrPsWeaponTime);
				// The engine doubles its own reload anim rates under the fast-reload perk (0x1404DB320); BG drains the
				// reload timers that much faster too, so the child follows the same rule.
				const float perk = SrlFastPerk(ps, weapon) ? 2.0f : 1.0f;
				auto rateFor = [&](uint32_t n) {
					float r = wt > 0 ? static_cast<float>(VnPartsMs(partsOf(n))) / wt : 1.0f;
					r = r > 0.97f && r < 1.03f ? 1.0f : r < 0.1f ? 0.1f : r > 10.0f ? 10.0f : r;
					return r * perk;
				};
				for (uint32_t c = first; c <= first + f.gun->n; c++)
					if (c != child && c != twin && Engine().getInfo(tree, c))
						setGoal(dobj, c, 0.0f, 0.0f, 1.0f, 0, 0, 0);
				SrlRestoreHubParts(tree, xa, f, h);
				f.active[h] = child, f.rate[h] = rateFor(child);
				f.twin[h] = twin, f.twinRate[h] = twin ? rateFor(twin) : 1.0f;
				f.realParts[h][0] = SrlRealParts(partsOf(child));
				f.realParts[h][1] = twin ? SrlRealParts(partsOf(twin)) : nullptr;
				f.domAds[h] = -1;
				if (twin)
					SrlApplyTwinMute(tree, xa, f, h, ads > 0.5f);  // before restart so startup notes obey dominance too
				setGoal(dobj, child, twin ? (1.0f - ads > 0.001f ? 1.0f - ads : 0.001f) : 1.0f, 0.0f, f.rate[h], 0, 0, 1);
				if (twin)
					setGoal(dobj, twin, ads > 0.001f ? ads : 0.001f, 0.0f, f.twinRate[h], 0, 0, 1);
				if (g_srlDebug)
					HotLog("scripted_reload: view: anim %d clip %d stock %d (loads %d)%s -> node %u '%s' rate %.3f%s%s (weaponTime %d, ads %.2f)",
					       anim, p.clip, p.stock, p.loaded, p.fast ? " fast" : "", child, VnPartsName(f.realParts[h][0]), f.rate[h],
					       twin ? " + twin " : "", twin ? VnPartsName(f.realParts[h][1]) : "", wt, ads);
			}
			// Kept under the hub while the hub plays (the hub's own weight does the fading); a twin pair follows the ADS
			// fraction, each at a 0.001 floor so its info (and time) survives. Only the dominant child emits notes/sounds
			// (ads > 0.5f -> ADS twin; ads <= 0.5f -> hip, tiebreak = hip).
			if (f.active[h] && Engine().getInfo(tree, kSrlHubs[h]))
			{
				const float hipW = f.twin[h] ? (1.0f - ads > 0.001f ? 1.0f - ads : 0.001f) : 1.0f;
				setGoal(dobj, f.active[h], hipW, 0.0f, f.rate[h], 0, 0, 0);
				if (f.twin[h])
				{
					setGoal(dobj, f.twin[h], ads > 0.001f ? ads : 0.001f, 0.0f, f.twinRate[h], 0, 0, 0);
					SrlApplyTwinMute(tree, xa, f, h, ads > 0.5f);
				}
			}
		}
		f.lastAnim = wa;
		if (g_srlDebug && (anim == 39 || anim == 40) && now >= f.nextTrace)
		{
			f.nextTrace = now + 1.0;
			auto info = [&](uint32_t n, size_t o) {
				const uint32_t i = n ? Engine().getInfo(tree, n) : 0;
				return i ? *reinterpret_cast<const float *>(At<uint8_t>(kXAnimInfo + 0x58 * i) + o) : -1.0f;
			};
			const int h = anim == 39 ? 0 : 1;
			const uint32_t a = f.active[h], t = f.twin[h];
			Log("scripted_reload: trace pmf %llx/%llx state %d wt %d delay %d clip %d ads %.2f | hub %d w %.2f | child %u w %.2f t %.3f | twin %u w %.2f t %.3f",
			    *reinterpret_cast<unsigned long long *>(ps + 0x10), *reinterpret_cast<unsigned long long *>(ps + 0x18),
			    SrI32(ps, kSrPsWeaponState), SrI32(ps, kSrPsWeaponTime), SrI32(ps, 0x58), SrlClipNow(ps, weapon), ads, anim + 1,
			    info(anim + 1, 0x20), a, info(a, 0x20), info(a, 0x10), t, info(t, 0x20), info(t, 0x10));
		}
	}

	// From WeaponTechInit, after InstallSegReload (whose redirects of the same three sites this chains onto).
	// ---- toggle-ADS through a reload ---------------------------------------------------------------------------------------
	// BO3 clears the toggle-ADS flag (clientActive+0x7C, flipped by +toggleads_throw in 0x1413AA8D0) when the local
	// player's reload starts: in the cgame event handler (0x1408541D0, the reload event for the predicted client: found
	// with a hardware write watch on the flag), and also on the reload button itself, in the +usereload / -usereload
	// command handlers (0x141397B90 / 0x141397C00) and the button handler's case 14 (0x1413C0020, the controller path).
	// So a toggle-ADS player drops out of ADS on every reload, whatever the gun. On a gun with reloadWhileAds (WeaponDef+0xE6F) the toggle is kept: the clientActive getter
	// each clear goes through (it decrypts with its return address, so it can't be called from here) is redirected at
	// those three calls to a stub that hands back a scratch byte buffer for such a gun (the clear lands there; rax is used
	// for nothing else) and otherwise jumps on to the getter with the engine's return address.
	constexpr int kSrlToggleSites = 4;
	uintptr_t kSrlToggleClearCalls[kSrlToggleSites] = {0x859AA2, 0x1397BB6, 0x1397C26, 0x13C051C};
	uint32_t kSrlToggleClearAt[kSrlToggleSites] = {5, 5, 5, 0x1D};  // where the clear sits after each call (nothing between writes rax)
	uintptr_t kSrlClGetter = 0xBF110;
	// Retail's cgame reload event clears the flag through a small setter (0x141326F80: (lc, value) -> getter, store) called
	// at 0x14077CA07 (edx = 0); that call is wrapped as an ordinary call site (0 on Enhanced, whose event clears inline).
	uintptr_t kSrlToggleSetterCall = 0, kSrlToggleSetter = 0;
	alignas(16) uint8_t g_srlToggleScratch[256];
	bool __fastcall SrlKeepToggle(int lc)
	{
		const uint8_t *ps = g_vmPsLast;
		if (lc != 0 || !ps || !FastReadable(ps + kPsWeapon, 8))
		{
			if (g_srlDebug)
				Log("scripted_reload: reload key: toggle-ADS cleared (client %d, ps %p)", lc, ps);
			return false;
		}
		const uint64_t weapon = *reinterpret_cast<const uint64_t *>(ps + kPsWeapon);
		const uint8_t *variant = (weapon & 0x1FF) ? At<uint8_t *>(kWeaponVariants)[weapon & 0x1FF] : nullptr;
		const uint8_t *def = variant && FastReadable(variant + 24, 8) ? *reinterpret_cast<const uint8_t *const *>(variant + 24) : nullptr;
		const bool keep = def && FastReadable(def + kSrlDefReloadWhileAds, 1) && def[kSrlDefReloadWhileAds];
		if (g_srlDebug)
			Log("scripted_reload: reload key: toggle-ADS %s", keep ? "kept (the gun reloads in ADS)" : "cleared (no reloadWhileAds)");
		return keep;
	}
	using SrlToggleSetFn = void(__fastcall *)(int, uint8_t);
	SrlToggleSetFn g_srlToggleSet;
	void __fastcall SrlToggleSetHook(int lc, uint8_t value)
	{
		if (!value && SrlKeepToggle(lc))
			return;
		g_srlToggleSet(lc, value);
	}
	void InstallToggleAdsKeep()
	{
		if (!g_srlToggleAds || g_srlToggleHooked || !g_additiveHooked || WtDebugSkip("screload"))
			return;
		if (IsLibreOpsExe())  // one place there: the event a reload raises; its reload key itself clears nothing
		{
			g_srlToggleSet = reinterpret_cast<SrlToggleSetFn>(g_hostWrap("ResetAds", reinterpret_cast<void *>(&SrlToggleSetHook)));
			g_srlToggleHooked = g_srlToggleSet != nullptr;
			Log("scripted_reload: toggle-ADS %s", g_srlToggleHooked ? "survives a reload on guns with reloadWhileAds" : "is cancelled by a reload (this LibreOps3 has no place ResetAds)");
			return;
		}
		// every site must be the getter's call followed by the clear (mov byte [rax+7Ch], 0) before any is patched
		static const uint8_t kClear[4] = {0xC6, 0x40, 0x7C, 0x00};
		for (int i = 0; i < kSrlToggleSites; i++)
		{
			const uint8_t *s = At<uint8_t>(kSrlToggleClearCalls[i]);
			int32_t r = 0;
			if (!FastReadable(s, kSrlToggleClearAt[i] + 4) || s[0] != 0xE8)
				goto bad;
			memcpy(&r, s + 1, 4);
			if (s + 5 + r != At<uint8_t>(kSrlClGetter) || memcmp(s + kSrlToggleClearAt[i], kClear, 4) != 0)
				goto bad;
		}
		{
			uint8_t *site = At<uint8_t>(kSrlToggleClearCalls[0]);
			auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
			if (!stub)
				goto bad;
			uint8_t *p = stub;
			auto emit = [&](std::initializer_list<uint8_t> bytes) { for (uint8_t b : bytes) *p++ = b; };
			auto emit8 = [&](const void *v) { memcpy(p, &v, 8), p += 8; };
			emit({0x51, 0x52, 0x41, 0x50, 0x41, 0x51});  // push rcx rdx r8 r9 (16-aligned with the sub below)
			emit({0x48, 0x83, 0xEC, 0x28});              // sub rsp, 28h
			emit({0x48, 0xB8});                          // mov rax, SrlKeepToggle   (ecx = local client, as the getter's)
			emit8(reinterpret_cast<void *>(&SrlKeepToggle));
			emit({0xFF, 0xD0});                          // call rax
			emit({0x48, 0x83, 0xC4, 0x28});              // add rsp, 28h
			emit({0x41, 0x59, 0x41, 0x58, 0x5A, 0x59});  // pop r9 r8 rdx rcx
			emit({0x84, 0xC0});                          // test al, al
			emit({0x74, 0x0B});                          // jz +11 -> the getter
			emit({0x48, 0xB8});                          // mov rax, scratch
			emit8(g_srlToggleScratch);
			emit({0xC3});                                // ret (to the engine, right after its call)
			emit({0xFF, 0x25, 0, 0, 0, 0});              // jmp [rip] -> the getter, the engine's return address untouched
			emit8(At<uint8_t>(kSrlClGetter));
			for (uintptr_t rva : kSrlToggleClearCalls)
			{
				uint8_t *at = At<uint8_t>(rva);
				const int64_t d = stub - (at + 5);
				if (d < INT32_MIN || d > INT32_MAX)
					continue;  // AllocNear is near the first site; the four sit within 12 MB of each other
				const int32_t nrel = static_cast<int32_t>(d);
				DWORD old;
				VirtualProtect(at + 1, 4, PAGE_EXECUTE_READWRITE, &old);
				memcpy(at + 1, &nrel, 4);
				VirtualProtect(at + 1, 4, old, &old);
				FlushInstructionCache(GetCurrentProcess(), at, 5);
			}
		}
		if (kSrlToggleSetterCall)
		{
			void *orig = nullptr;
			if (RedirectCall(kSrlToggleSetterCall, kSrlToggleSetter, reinterpret_cast<void *>(&SrlToggleSetHook), &orig,
			                 "scripted_reload: the reload event's toggle-ADS clear"))
				g_srlToggleSet = reinterpret_cast<SrlToggleSetFn>(orig);
			else
				Log("scripted_reload: the reload event's toggle-ADS clear isn't the expected call; that one still cancels it");
		}
		g_srlToggleHooked = true;
		Log("scripted_reload: toggle-ADS survives the reload key on guns with reloadWhileAds");
		return;
	bad:
		Log("scripted_reload: the reload key's toggle-ADS clear isn't the expected code; BO3's cancel stays");
	}

	void InstallScriptedReload()
	{
		if (!g_srlGunCount || g_srlHooked || WtDebugSkip("screload"))
			return;
		if (!g_srlEnable)
		{
			Log("scripted_reload: scripted_reload_enable=0; not installed (%d gun(s))", g_srlGunCount);
			return;
		}
		if (!g_vnGrown || !g_additiveHooked)
		{
			Log("scripted_reload: needs the extra viewmodel nodes and the viewmodel hook (%s); not installed",
			    !g_vnGrown ? "vmnodes didn't install: see above" : "anim hook not in");
			return;
		}
		// A gun with only a scripted_reload_fallback= line (a PaP whose clips stop short of its bigger mag) takes its
		// wop_alias source's lines and keeps its own fallback (the alias table is complete once the cfg is read).
		for (int i = 0; i < g_srlGunCount; i++)
		{
			SrlGun &g = g_srlGuns[i];
			const char *src = g.n ? nullptr : WtAliasSource(g.weapon);
			const SrlGun *from = src ? SrlGunNamed(src, false) : nullptr;
			if (!from || !from->n)
				continue;
			memcpy(g.e, from->e, sizeof(g.e));
			memcpy(g.hasSet, from->hasSet, sizeof(g.hasSet));
			g.n = from->n;
			Log("scripted_reload: %s: no lines of its own; %s's %d line(s) with its own fallback (%s)", g.weapon, from->weapon, g.n,
			    g.clamp ? "clamp" : "stock");
		}
		static_assert(sizeof(kSrLoopSites) / sizeof(kSrLoopSites[0]) == 3, "three segment-begin sites");
		void *fns[3] = {reinterpret_cast<void *>(&SrlLoopBeginHook<0>), reinterpret_cast<void *>(&SrlLoopBeginHook<1>),
		                reinterpret_cast<void *>(&SrlLoopBeginHook<2>)};
		// With segreload in, the sites already point at its stub (which calls the real begin): chain onto it.
		if (IsLibreOpsExe())  // one place there, whoever calls it; segreload's hook has it already and comes after this one
		{
			void *game = g_hostWrap("ReloadSegment", nullptr);
			g_srlOrig[0] = g_srHooked ? &SrLoopBeginHook : reinterpret_cast<SrlLoopBeginFn>(game);
			if (!game || !g_hostWrap("ReloadSegment", fns[0]))
			{
				Log("scripted_reload: this LibreOps3 has no place ReloadSegment; the feature is off");
				return;
			}
		}
		else
		for (int i = 0; i < 3; i++)
		{
			const SrSite &s = kSrLoopSites[i];
			if (!RedirectCall(s.call, g_srHooked ? 0 : s.target, fns[i], reinterpret_cast<void **>(&g_srlOrig[i]), "scripted_reload: reload begin"))
			{
				Log("scripted_reload: reload begin site %d of 3 not hooked; the feature is off (sites hooked before it still pass through)", i + 1);
				return;
			}
		}
		g_srlHooked = true;
		g_vnVmFrame = &SrlVmFrame;
		g_srlActiveLeaf = &SrlActiveReloadLeaf; // ShownClip reads show_full_magazine / hide_full_magazine / watch_ammo on hub children
		g_intReloadTiming = &SrlReloadTiming;  // interrupts measure a scripted reload against its own clip
		g_ikRealParts = &SrlRealParts;         // IK keeps reading the real XAnimParts when a twin leaf is muted
		// The bolt reload's re-arm (state 14). Optional: without it those reloads add at the GDT time, as before.
		void *dfns[2] = {reinterpret_cast<void *>(&SrlDelayDoneHook<0>), reinterpret_cast<void *>(&SrlDelayDoneHook<1>)};
		int dh = 0;
		if (IsLibreOpsExe())
			dh = (g_srlDelayOrig[0] = reinterpret_cast<SrlDelayDoneFn>(g_hostWrap("ReloadDelayDone", dfns[0]))) ? 2 : 0;
		else
		for (int i = 0; i < 2; i++)
			dh += RedirectCall(kSrlDelayDoneSites[i], kSrlDelayDone, dfns[i], reinterpret_cast<void **>(&g_srlDelayOrig[i]),
			                   "scripted_reload: bolt reload delay");
		g_srlDelayHooked = dh == 2;
		if (!g_srlDelayHooked)
			Log("scripted_reload: %d of 2 bolt-delay sites hooked; a bolt reload with the bolt still to cycle adds at the GDT time", dh);
		Log("scripted_reload: on for %d gun(s); viewmodel nodes %u..%d; stock accounting %s; ADS hold %s; fast set %s", g_srlGunCount,
		    VnPoolBase(kVnPoolReload), VnTotal() - 1, g_srlAccount ? "on" : "off", g_srlAdsHold ? "on" : "off", g_srlFastPerk ? (g_srlFastDouble ? "with the fast-reload perk, at 2x" : "with the fast-reload perk, at its own speed") : "off");
		for (int i = 0; i < g_srlGunCount; i++)
		{
			const SrlGun &g = g_srlGuns[i];
			char list[4096];
			int len = 0;
			for (int k = 0; k < g.n && len < static_cast<int>(sizeof(list)) - 120; k++)
			{
				const SrlEntry &e = g.e[k];
				char key[24];
				if (e.key == kSrlAny)
					strcpy_s(key, "any");
				else
					sprintf_s(key, "%s %d", e.key == kSrlOld ? "old" : "loaded", e.value);
				char addTxt[24] = {};
				if (e.addMs > 0)
					sprintf_s(addTxt, " add:%d", e.addMs);
				len += snprintf(list + len, sizeof(list) - len, "%s%s %s%s=%s%s", k ? ", " : "", kSrlSetNames[e.set], key,
				                e.emptyOnly ? " (empty)" : "", e.xanim, addTxt);
			}
			Log("scripted_reload:   %s (fallback %s, %d line(s)): %s%s", g.weapon, g.clamp ? "clamp" : "stock", g.n, len ? list : "-",
			    g.n && !SrlLive(g) ? " -- only fast lines and scripted_reload_fast is off: the stock reload" : "");
		}
	}
}
