// Empty variants for segmented (shell-by-shell) reloads: MW2019 rechamber ends, MWII-style empty starts, and
// 2-stage chamber-first top-load reloads (1143 -> 1152 end or 1143 -> 1146 -> 1134 loop -> 1158 end).
// Both supported exes (addresses: bo3_build.h / bo3_retail.h). Recon: decompiles in the author's research notes (r1.txt, r2.txt; addresses there are absolute, RVAs here).
// Reload state machine (PM_Weapon 0x1427C1EA0, hand 0 at ps+0x54, hand 1 at ps+0x70):
//   begin 0x1427B0DC0: segmented && reloadStartTime -> state 15 (16), anim 41 RELOAD_START, time WeaponDef+0xAF0;
//                      else 0x1427B06B0.
//   0x1427B06B0 (segment): clip 0 (bullet weapons) -> anim 40 RELOAD_EMPTY, time reloadEmptyTime (variant+0x19C);
//                      else anim 39 RELOAD, reloadTime (variant+0x198); state 12 (14; 13 when coming from 17).
//   states 15-17 time out -> 0x1427B2D90, states 12-14 -> 0x1427B2F40: another segment (0x1427B06B0) while the clip
//                      isn't full and fire isn't held, else state 18, anim 42 RELOAD_END, time WeaponDef+0xAF8.
//   state 18 times out -> state 0 (idle anim). Ammo is added when weaponDelay (the add time) runs out.
// Viewmodel: ps anim N -> node N + 1 (0x1427CC980); node rate = anim length / that node's time (0x1404DB320, table
// 0x143119410: node 41 -> 0x1427D1340 reloadEmptyTime, node 43 -> WeaponDef+0xAF8).
//
// Config (weapon_tech.cfg; not live, a restart picks up changes):
//   segreload_empty=<weapon>,<end|start|off>   (aliases: mw / mw19 = end, mwii = start; off = disable a PaP that would inherit)
//   segreload_empty=<weapon>,chamber,<emptyTubeStartClip>,<emptyChamberEndClip>[,<tubeAddFrac>]
//                                              (default tubeAddFrac = 0.80)
//   segreload_enable=0                         global off switch (default 1)
//   A wop_alias=<pap>,<source> line also gives the PaP its source's mode unless the PaP has its own line.
//
// The empty variant lives in the GDT's reloadEmptyAnim slot, its length in reloadEmptyTime:
//   end     (MW2019): reloadEndAnim = the plain end (no pump), reloadEmptyAnim = the rechamber end. A reload that BEGAN with
//                     an empty clip plays reloadEmptyAnim for its end segment, timed by reloadEmptyTime.
//   start   (MWII):   reloadEmptyAnim = the empty start (shell through the ejection port), reloadEmptyTime its length,
//                     reloadEmptyAddTime = when that shell counts. A reload that begins empty skips the normal start and
//                     runs the empty start as its first segment; it adds reloadAmmoAdd (not reloadStartAdd).
//   chamber (2-stage): reloadEmptyAnim = 1143 (chamber top-load, adds 1 shell at reloadEmptyAddTime). When 1143 completes:
//                     if clip is full, stock is 0, or fire is held -> state 18 plays <emptyChamberEndClip> (1152) on hub 43;
//                     else -> stays in reload and plays <emptyTubeStartClip> (1146) on hub 40 (adds 1 shell at tubeAddFrac,
//                     default 0.80), then normal reloadAnim loop (1134) + normal reloadEndAnim (1158).
//                     Tactical reloads (clip >= 1) run stock reloadStartAnim -> reloadAnim -> reloadEndAnim unchanged.
//
// Why it is safe to reuse reloadEmptyAnim: BG picks RELOAD_EMPTY (ps anim 40 -> node 41) only in the loop-segment
// begin (0x1427B06B0) when the clip is still 0, i.e. never for these guns while reloadStartAdd >= 1 and the start
// runs to its end. For end-mode guns the loop-begin call is wrapped so it can't happen at all (the clip reads 1 for
// that one call), so node 41 only ever plays as the end. In chamber mode the post-1143 loop-begin call likewise reads
// clip >= 1 so 1143 cannot repeat back-to-back.
//
// Prediction: everything is done inside BG's own reload functions (call-site rel32 redirects), which both the server's
// Pmove and the client's prediction replays run, and it only writes the playerState they are working on (weapAnim,
// weaponTime, weaponDelay). Same input ps -> same output on both sides, so the snapshot matches the prediction and no
// WeaponDef (shared, global) is ever patched. The "began empty" bit and chamber stage are latched per clientNum at
// transitions; replays write the same value.
#pragma once
#include <atomic>

namespace
{
	// Forward-declared from bo3_screload.h (included right after this header): pure Speed Cola perk check (Retail + Enhanced).
	bool SrlFastPerk(uint8_t *ps, uint64_t weapon);

	// ---- Engine addresses (RVAs): Enhanced values; bo3_retail.h overwrites them on retail ---------------------------
	uintptr_t kSrBeginReload = 0x27B0DC0;    // PM reload begin (pm*, pml*, hand): START (state 15) or B06B0
	uintptr_t kSrLoopBegin = 0x27B06B0;      // segment begin (unused, ps, hand, char *emptyOut): states 12-14
	uintptr_t kSrLoopDone = 0x27B2F40;       // states 12-14 timed out (pm*, flag, hand): next loop or END (18)
	uintptr_t kSrStartDone = 0x27B2D90;      // states 15-17 timed out (pm*, flag, hand): loop or END (18)
	uintptr_t kSrReloadEmptyTime = 0x27D1340; // (unused, weapon) -> reloadEmptyTime (ms, attachment-scaled)
	uintptr_t &kSrClipSlotWeapon = kClipSlotWeapon;    // weapon -> the value heldWeapons[] stores
	uintptr_t &kSrVariants = kWeaponVariants;         // WeaponVariantDef* [512]
	uintptr_t kSrIsSegmented = 0x27CFB80;    // (weapon) -> segmentedReload (WeaponDef+0xF45, or variant+0x190
	                                                   // clear and an attachment's +0x3B0), as BG asks it
	struct SrSite
	{
		uintptr_t call, target;
	};
	SrSite kSrBeginSites[] = {{0x27B3D55, kSrBeginReload}, {0x27B6A38, kSrBeginReload}};
	SrSite kSrLoopSites[] = {{0x27B1347, kSrLoopBegin}, {0x27B2E6C, kSrLoopBegin}, {0x27B3223, kSrLoopBegin}};
	SrSite kSrLoopDoneSites[] = {{0x27C303F, kSrLoopDone}, {0x27C4619, kSrLoopDone}};
	SrSite kSrStartDoneSites[] = {{0x27C302C, kSrStartDone}};

	// playerState_t, hand 0 (handState[1] is +0x1C on)
	constexpr size_t kSrPsClientNum = 0x0, kSrPsWeaponTime = 0x54, kSrPsWeaponDelay = 0x58, kSrPsWeaponState = 0x5C,
	                 kSrPsWeapAnim = 0x64;
	constexpr size_t kSrPsWeapon = 0x2C0, kSrPsHeld = 0x378, kSrPsHeldStride = 0x30, kSrPsClip = 0x684;
	// WeaponVariantDef / WeaponDef
	constexpr size_t kSrVarDef = 0x18, kSrVarAnims = 0x48, kSrVarReloadTime = 0x198, kSrVarReloadEmptyTime = 0x19C;
	constexpr size_t kSrDefAddTime = 0xAD0, kSrDefEmptyAddTime = 0xAD4, kSrDefStartTime = 0xAF0, kSrDefStartAddTime = 0xAF4,
	                 kSrDefEndTime = 0xAF8;
	// ps weapAnim values (low 13 bits; 0x2000 is the restart toggle) and the viewmodel nodes they map to (+1)
	constexpr int kSrAnimReload = 39, kSrAnimReloadEmpty = 40, kSrAnimReloadStart = 41, kSrAnimReloadEnd = 42;
	constexpr int kSrNodeReload = 40, kSrNodeReloadEmpty = 41, kSrNodeReloadStart = 42, kSrNodeReloadEnd = 43;
	constexpr uint32_t kSrHubs[2] = {kSrNodeReload, kSrNodeReloadEnd};
	constexpr int kSrHubAnims[2] = {kSrAnimReload, kSrAnimReloadEnd};
	constexpr int kSrStateEnd = 18;
	constexpr float kSrDefaultTubeAddFrac = 0.80f;

	enum SrMode : int { kSrUnset = -1, kSrOff = 0, kSrStart = 1, kSrEnd = 2, kSrChamber = 3 };
	struct SrEntry
	{
		char weapon[64];
		int mode;
		char tubeStart[96];   // chamber mode: xanim for 1146 (reload_empty_start)
		char chamberEnd[96];  // chamber mode: xanim for 1152 (reload_empty_chamber_end)
		float tubeAddFrac;    // chamber mode: shell add fraction of tubeStart duration (default 0.80)
	};
	struct SrAlias
	{
		char weapon[64], source[64];
	};
	SrEntry g_srEntries[64];
	int g_srCount;
	SrAlias g_srAliases[128];
	int g_srAliasCount;
	bool g_srEnable = true, g_srHooked, g_srVmHooked;

	using SrBeginFn = uint64_t (*)(int64_t *pm, int64_t pml, int hand);
	using SrLoopBeginFn = uint64_t (*)(int64_t unused, uint8_t *ps, int hand, char *emptyOut);
	using SrDoneFn = void (*)(int *pm, int flag, int hand);
	using SrLoopDoneFn = char (*)(int *pm, int flag, int hand);  // 0x1427B2F40 returns char (both callers ignore it today)
	using SrTimeFn = int (*)(void *unused, uint64_t weapon);
	using SrWeaponFn = uint64_t (*)(uint64_t weapon);
	using SrBoolFn = bool (*)(uint64_t weapon);
	SrBeginFn g_srBegin;
	SrLoopBeginFn g_srLoopBegin;
	SrLoopDoneFn g_srLoopDone;
	SrDoneFn g_srStartDone;

	// Latch per clientNum:
	//   bit 31      = valid
	//   bits 10..11 = chamber stage (kSrStage*)
	//   bits 1..9   = variant index
	//   bit 0       = reload began with an empty clip
	constexpr uint32_t kSrLatchValid = 0x80000000u;
	constexpr uint32_t kSrLatchBaseMask = 0x800003FFu;
	constexpr uint32_t kSrLatchStageShift = 10;
	constexpr uint32_t kSrLatchStageMask = 0x3u << kSrLatchStageShift;
	enum SrStage : uint32_t { kSrStageNone = 0, kSrStageChamberStart = 1, kSrStageChamberTube = 2, kSrStageChamberEnd = 3 };
	std::atomic<uint32_t> g_srLatch[64];
	std::atomic<uint16_t> g_srStageAnim[64];  // exact weapAnim (incl. 0x2000 restart toggle) for the active chamber stage
	std::atomic<int32_t> g_srStageMs[64];     // XAnimParts duration in ms for active 1146 / 1152 (bo3_interrupt.h)
	std::atomic<int32_t> g_srStageClip[64];   // clip count at entry to 1146 so 4+ round clips can't re-match when 0x2000 wraps

	const char *SrModeName(int m)
	{
		return m == kSrStart ? "start" : m == kSrEnd ? "end" : m == kSrChamber ? "chamber" : m == kSrOff ? "off" : "unset";
	}

	bool SrHasChamber()
	{
		for (int i = 0; i < g_srCount; i++)
			if (g_srEntries[i].mode == kSrChamber)
				return true;
		return false;
	}

	int SrParseMode(const char *s)
	{
		if (!_stricmp(s, "end") || !_stricmp(s, "mw") || !_stricmp(s, "mw19") || !_stricmp(s, "mw2019"))
			return kSrEnd;
		if (!_stricmp(s, "start") || !_stricmp(s, "mwii") || !_stricmp(s, "mw2") || !_stricmp(s, "mw22"))
			return kSrStart;
		if (!_stricmp(s, "chamber"))
			return kSrChamber;
		if (!_stricmp(s, "off") || !strcmp(s, "0"))
			return kSrOff;
		return kSrUnset;
	}

	// Called with every cfg line before ParseWeaponLine. Consumes segreload_* (known = true); wop_alias= is only noted
	// (known = false) so the caller still hands it on.
	bool ParseSegReloadLine(const char *line, bool &known)
	{
		known = false;
		if (strncmp(line, "wop_alias=", 10) == 0)
		{
			char weapon[64] = {}, source[64] = {};
			if (g_srAliasCount < 128 &&
			    sscanf_s(line + 10, "%63[^,],%63[^, \t#]", weapon, static_cast<unsigned>(sizeof(weapon)), source,
			             static_cast<unsigned>(sizeof(source))) == 2)
			{
				SrAlias &a = g_srAliases[g_srAliasCount++];
				strcpy_s(a.weapon, weapon);
				strcpy_s(a.source, source);
			}
			return true;
		}
		if (strncmp(line, "segreload_enable=", 17) == 0)
		{
			known = true;
			int on;
			return sscanf_s(line + 17, "%d", &on) == 1 && ((g_srEnable = on != 0), true);
		}
		if (strncmp(line, "segreload_empty=", 16) != 0)
			return true;
		known = true;
		char f[6][96] = {};
		const int n = SlotSplit(line + 16, f, 6);
		if (n < 2 || !f[0][0] || strlen(f[0]) >= sizeof(SrEntry::weapon))
			return false;
		const int m = SrParseMode(f[1]);
		if (m == kSrUnset)
			return false;
		float tubeAddFrac = 0.0f;
		if (m == kSrChamber)
		{
			if ((n != 4 && n != 5) || !f[2][0] || !f[3][0])
				return false;
			tubeAddFrac = kSrDefaultTubeAddFrac;
			if (n == 5)
			{
				char *end = nullptr;
				const double v = strtod(f[4], &end);
				if (end == f[4] || !end || *end != 0 || !(v >= 0.0 && v <= 1.0))
					return false;
				tubeAddFrac = static_cast<float>(v);
			}
		}
		else if (n != 2)
			return false;
		SrEntry *e = nullptr;
		for (int i = 0; i < g_srCount && !e; i++)
			if (strcmp(g_srEntries[i].weapon, f[0]) == 0)
				e = &g_srEntries[i];
		if (!e)
		{
			if (g_srCount >= 64)
				return false;
			e = &g_srEntries[g_srCount++];
		}
		memset(e, 0, sizeof(*e));
		strcpy_s(e->weapon, f[0]);
		e->mode = m;
		if (m == kSrChamber)
		{
			strcpy_s(e->tubeStart, f[2]);
			strcpy_s(e->chamberEnd, f[3]);
			e->tubeAddFrac = tubeAddFrac;
			VnRequire(kVnPoolSegReload, 4);  // hub 40 [stock, 1146] + hub 43 [stock, 1152]
			VnAllowHub(kSrNodeReload);
			VnAllowHub(kSrNodeReloadEnd);
		}
		return true;
	}

	const SrEntry *SrExplicitEntry(const char *name)
	{
		for (int i = 0; i < g_srCount; i++)
			if (strcmp(g_srEntries[i].weapon, name) == 0)
				return &g_srEntries[i];
		return nullptr;
	}

	// The configured entry for a weapon name: its own line, else its wop_alias source's line.
	const SrEntry *SrEntryForName(const char *name)
	{
		if (const SrEntry *e = SrExplicitEntry(name))
			return e;
		for (int i = 0; i < g_srAliasCount; i++)
			if (strcmp(g_srAliases[i].weapon, name) == 0)
				if (const SrEntry *e = SrExplicitEntry(g_srAliases[i].source))
					return e;
		return nullptr;
	}

	int SrModeForName(const char *name)
	{
		const SrEntry *e = SrEntryForName(name);
		return e ? e->mode : kSrOff;
	}

	uint8_t *SrVariant(uint64_t weapon) { return At<uint8_t *>(kSrVariants)[weapon & 0x1FF]; }

	const char *SrSlot(const uint8_t *variant, int node)
	{
		const char *const *anims = *reinterpret_cast<const char *const *const *>(variant + kSrVarAnims);
		return anims ? anims[node] : nullptr;
	}

	// The entry the weapon in hand runs, or nullptr. Only called on reload transitions (a few times per reload), so no
	// cache: a name compare against the cfg list. The variant pointer and its name are the ones BG just used.
	// The empty slot must hold its own anim (not blank: a blank node plays idle; not the loop: the GDT isn't set up),
	// else the weapon runs as stock.
	const SrEntry *SrEntryFor(uint64_t weapon)
	{
		if (!weapon || !(weapon & 0x1FF))
			return nullptr;
		uint8_t *variant = SrVariant(weapon);
		const char *name = variant ? *reinterpret_cast<const char *const *>(variant) : nullptr;
		if (!name)
			return nullptr;
		const SrEntry *entry = SrEntryForName(name);
		if (!entry || entry->mode == kSrOff)
			return nullptr;
		const int mode = entry->mode;
		// Segmented guns only: a mag reload (e.g. a PaP that inherits the mode through wop_alias) has its own
		// reloadEmptyAnim and must stay stock. Start mode also needs a start to replace. Chamber mode needs vmnodes hubs.
		const uint8_t *def = *reinterpret_cast<uint8_t *const *>(variant + kSrVarDef);
		const bool segmented = reinterpret_cast<SrBoolFn>(g_base + kSrIsSegmented)(weapon);
		const bool hasStart = def && *reinterpret_cast<const int32_t *>(def + kSrDefStartTime) > 0;
		const bool chamberReady = mode != kSrChamber || (g_srVmHooked && entry->tubeStart[0] && entry->chamberEnd[0]);
		const char *empty = SrSlot(variant, kSrNodeReloadEmpty), *loop = SrSlot(variant, kSrNodeReload);
		bool usable = segmented && (mode != kSrStart || hasStart) && chamberReady && empty && empty[0] && !(loop && strcmp(empty, loop) == 0);
		// First sight of this variant (per pointer): the fields the feature relies on, so the offsets can be checked
		// against the GDT in the log.
		static std::atomic<uint8_t *> s_seen[512];
		if (s_seen[weapon & 0x1FF].exchange(variant) != variant)
		{
			auto i32 = [](const uint8_t *p, size_t o) { return p ? *reinterpret_cast<const int32_t *>(p + o) : -1; };
			const char *start = SrSlot(variant, kSrNodeReloadStart), *end = SrSlot(variant, kSrNodeReloadEnd);
			Log("segreload: %s (variant %d) mode %s%s | reloadAnim '%s' %d ms, reloadEmptyAnim '%s' %d ms (add %d), "
			    "reloadStartAnim '%s' %d ms (add at %d), reloadEndAnim '%s' %d ms, reloadAddTime %d%s%s%s%s",
			    name, static_cast<int>(weapon & 0x1FF), SrModeName(mode),
			    usable                          ? ""
			    : !segmented                    ? " -- NOT USED: not a segmented reload"
			    : mode == kSrStart && !hasStart ? " -- NOT USED: start mode needs a reloadStartTime"
			    : mode == kSrChamber && !chamberReady ? " -- NOT USED: chamber mode needs vmnodes hubs"
			                                    : " -- NOT USED: reloadEmptyAnim is blank or the same as reloadAnim",
			    loop ? loop : "",
			    i32(variant, kSrVarReloadTime), empty ? empty : "", i32(variant, kSrVarReloadEmptyTime), i32(def, kSrDefEmptyAddTime),
			    start ? start : "", i32(def, kSrDefStartTime), i32(def, kSrDefStartAddTime), end ? end : "", i32(def, kSrDefEndTime),
			    i32(def, kSrDefAddTime),
			    mode == kSrChamber ? " | tubeStart '" : "", mode == kSrChamber ? entry->tubeStart : "",
			    mode == kSrChamber ? "', chamberEnd '" : "", mode == kSrChamber ? entry->chamberEnd : "");
		}
		return usable ? entry : nullptr;
	}

	int SrModeFor(uint64_t weapon)
	{
		const SrEntry *e = SrEntryFor(weapon);
		return e ? e->mode : kSrOff;
	}

	int32_t &SrI32(uint8_t *ps, size_t off) { return *reinterpret_cast<int32_t *>(ps + off); }
	uint16_t &SrAnim(uint8_t *ps) { return *reinterpret_cast<uint16_t *>(ps + kSrPsWeapAnim); }
	bool SrReloadState(int s) { return s >= 12 && s <= 20; }

	// The clip of `weapon` in ps->ammoInClip, as BG finds it (heldWeapons[i] == its clip weapon); nullptr if not held.
	int32_t *SrClip(uint8_t *ps, uint64_t weapon)
	{
		uint64_t key = reinterpret_cast<SrWeaponFn>(g_base + kSrClipSlotWeapon)(weapon);
		for (int i = 0; i < 15; i++)
			if (*reinterpret_cast<uint64_t *>(ps + kSrPsHeld + i * kSrPsHeldStride) == key)
				return reinterpret_cast<int32_t *>(ps + kSrPsClip + i * 4);
		return nullptr;
	}

	std::atomic<uint32_t> &SrLatchOf(uint8_t *ps) { return g_srLatch[SrI32(ps, kSrPsClientNum) & 63]; }
	uint32_t SrLatchStage(uint32_t latch) { return (latch & kSrLatchStageMask) >> kSrLatchStageShift; }
	void SrClearStage(uint8_t *ps)
	{
		const int cn = SrI32(ps, kSrPsClientNum) & 63;
		const uint32_t prev = g_srLatch[cn].load(std::memory_order_relaxed);
		g_srLatch[cn].store(prev & ~kSrLatchStageMask, std::memory_order_relaxed);
		g_srStageAnim[cn].store(0, std::memory_order_relaxed);
		g_srStageMs[cn].store(0, std::memory_order_relaxed);
		g_srStageClip[cn].store(-1, std::memory_order_relaxed);
	}

	// ---- hooks (server Pmove and client prediction both come through here) ---------------------------------------------
	// Reload begin. Latches "began empty" when a reload state is entered; start / chamber mode then swaps the normal START
	// for the first segment (RELOAD_EMPTY = the empty start / 1143 chamber top-load), exactly what BG does on its own for
	// a gun with no start.
	uint64_t SrBeginHook(int64_t *pm, int64_t pml, int hand)
	{
		uint8_t *ps = *reinterpret_cast<uint8_t **>(pm);
		if (hand != 0)
			return g_srBegin(pm, pml, hand);
		const int cn = SrI32(ps, kSrPsClientNum) & 63;
		const int before = SrI32(ps, kSrPsWeaponState);
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon);
		const int32_t *clip = weapon ? SrClip(ps, weapon) : nullptr;
		const bool empty = clip && *clip == 0;
		// Clear any stale chamber stage before calling g_srBegin so a reloadStartTime == 0 gun can enter 1143 cleanly.
		if (!SrReloadState(before))
			SrClearStage(ps);
		uint64_t ret = g_srBegin(pm, pml, hand);
		const int after = SrI32(ps, kSrPsWeaponState);
		if (SrReloadState(before) || !SrReloadState(after))
			return ret;  // no reload began
		const uint32_t baseLatch = kSrLatchValid | static_cast<uint32_t>(weapon & 0x1FF) << 1 | (empty ? 1u : 0u);
		SrLatchOf(ps).store(baseLatch, std::memory_order_relaxed);
		g_srStageAnim[cn].store(0, std::memory_order_relaxed);
		g_srStageMs[cn].store(0, std::memory_order_relaxed);
		g_srStageClip[cn].store(-1, std::memory_order_relaxed);
		if (!empty)
			return ret;
		const int mode = SrModeFor(weapon);
		if (mode != kSrStart && mode != kSrChamber)
			return ret;
		if ((after == 15 || after == 16) && (SrAnim(ps) & 0x1FFF) == kSrAnimReloadStart)
		{
			char emptyOut = 0;
			g_srLoopBegin(reinterpret_cast<int64_t>(pm), ps, 0, &emptyOut);  // retail's reads pm (byte [pm+2ACh]); Enhanced's ignores it
			HotLog("segreload: client %d: began empty (%s), empty start instead of the start (state %d -> %d, anim %d, %d ms)",
			       cn, SrModeName(mode), after, SrI32(ps, kSrPsWeaponState), SrAnim(ps) & 0x1FFF, SrI32(ps, kSrPsWeaponTime));
		}
		if (mode == kSrChamber)
		{
			const int st = SrI32(ps, kSrPsWeaponState);
			const uint16_t wa = SrAnim(ps);
			if (st >= 12 && st <= 14 && (wa & 0x1FFF) == kSrAnimReloadEmpty)
			{
				SrLatchOf(ps).store(baseLatch | (kSrStageChamberStart << kSrLatchStageShift), std::memory_order_relaxed);
				g_srStageAnim[cn].store(wa, std::memory_order_relaxed);
			}
		}
		return ret;
	}

	// Segment begin. End mode: BG must never pick RELOAD_EMPTY for a loop segment (that node is the rechamber end now),
	// so an empty clip reads 1 for this one call. Chamber mode: after 1143 completes, never re-enter 1143 even if clip is
	// still 0. Only this ps is touched, and only for the call.
	uint64_t SrLoopBeginHook(int64_t unused, uint8_t *ps, int hand, char *emptyOut)
	{
		const uint64_t weapon = hand == 0 ? *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon) : 0;
		int32_t *clip = weapon ? SrClip(ps, weapon) : nullptr;
		if (!clip || *clip != 0)
			return g_srLoopBegin(unused, ps, hand, emptyOut);
		const int mode = SrModeFor(weapon);
		const uint32_t latch = SrLatchOf(ps).load(std::memory_order_relaxed);
		const uint32_t expectEmpty = kSrLatchValid | static_cast<uint32_t>(weapon & 0x1FF) << 1 | 1u;
		const bool keepLoop = mode == kSrEnd ||
		                      (mode == kSrChamber && (latch & kSrLatchBaseMask) == expectEmpty &&
		                       (SrAnim(ps) & 0x1FFF) == kSrAnimReloadEmpty);
		if (!keepLoop)
			return g_srLoopBegin(unused, ps, hand, emptyOut);
		*clip = 1;
		uint64_t ret = g_srLoopBegin(unused, ps, hand, emptyOut);
		*clip = 0;
		HotLog("segreload: client %d: empty loop segment kept on the loop anim (anim %d, %d ms)", SrI32(ps, kSrPsClientNum),
		       SrAnim(ps) & 0x1FFF, SrI32(ps, kSrPsWeaponTime));
		return ret;
	}

	// After a start / loop segment ends: when BG has just entered the END state (18, RELOAD_END) for an end-mode gun whose
	// reload began empty, play RELOAD_EMPTY (the rechamber end) for reloadEmptyTime instead. The toggle bit BG set is kept.
	void SrAfterSegment(uint8_t *ps, int before)
	{
		if (before == kSrStateEnd || SrI32(ps, kSrPsWeaponState) != kSrStateEnd || (SrAnim(ps) & 0x1FFF) != kSrAnimReloadEnd)
			return;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon);
		const uint32_t latch = SrLatchOf(ps).load(std::memory_order_relaxed);
		if (latch != (kSrLatchValid | static_cast<uint32_t>(weapon & 0x1FF) << 1 | 1u) || SrModeFor(weapon) != kSrEnd)
			return;
		const int endTime = SrI32(ps, kSrPsWeaponTime);
		const int emptyTime = reinterpret_cast<SrTimeFn>(g_base + kSrReloadEmptyTime)(ps, weapon);
		SrAnim(ps) = static_cast<uint16_t>((SrAnim(ps) & 0xE000) | kSrAnimReloadEmpty);
		if (emptyTime > 0)
			SrI32(ps, kSrPsWeaponTime) = emptyTime;
		HotLog("segreload: client %d: empty end (rechamber) %d ms instead of the end's %d ms", SrI32(ps, kSrPsClientNum),
		       SrI32(ps, kSrPsWeaponTime), endTime);
	}

	char SrLoopDoneHook(int *pm, int flag, int hand)
	{
		uint8_t *ps = *reinterpret_cast<uint8_t **>(pm);
		if (hand != 0)
			return g_srLoopDone(pm, flag, hand);
		const int cn = SrI32(ps, kSrPsClientNum) & 63;
		const int beforeState = SrI32(ps, kSrPsWeaponState);
		const uint16_t beforeAnimRaw = SrAnim(ps);
		const int beforeAnim = beforeAnimRaw & 0x1FFF;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kSrPsWeapon);
		const uint32_t latch = SrLatchOf(ps).load(std::memory_order_relaxed);
		const char r = g_srLoopDone(pm, flag, hand);
		SrAfterSegment(ps, beforeState);
		const uint32_t expectEmpty = kSrLatchValid | static_cast<uint32_t>(weapon & 0x1FF) << 1 | 1u;
		const int afterState = SrI32(ps, kSrPsWeaponState);
		const uint16_t afterAnimRaw = SrAnim(ps);
		const int afterAnim = afterAnimRaw & 0x1FFF;
		if ((latch & kSrLatchBaseMask) != expectEmpty)
		{
			if (SrLatchStage(latch) != kSrStageNone)
				SrClearStage(ps);
			return r;
		}
		// Replay-safe chamber transition: gate on stateless ps->weapAnim (beforeAnim == RELOAD_EMPTY = 1143) rather than
		// mutable latch stage, because client prediction replays the 1143 -> 1146 transition multiple frames before the
		// 20 Hz server Pmove reaches it. Every replay + the server tick now apply identical tubeMs / endMs deterministically.
		if (beforeAnim == kSrAnimReloadEmpty && beforeState >= 12 && beforeState <= 14)
		{
			// weaponDelay expiry (ammo add) leaves state and weapAnim unchanged; 1143 is still playing.
			if (afterState == beforeState && afterAnimRaw == beforeAnimRaw)
				return r;
			const SrEntry *e = SrEntryFor(weapon);
			if (!e || e->mode != kSrChamber || !SrReloadState(afterState))
			{
				SrClearStage(ps);
				return r;
			}
			if (afterState == kSrStateEnd && afterAnim == kSrAnimReloadEnd)
			{
				const int endMs = VnPartsMs(VnFindParts(e->chamberEnd));
				if (endMs > 0)
				{
					SrI32(ps, kSrPsWeaponTime) = endMs;
					SrLatchOf(ps).store(expectEmpty | (kSrStageChamberEnd << kSrLatchStageShift), std::memory_order_relaxed);
					g_srStageAnim[cn].store(afterAnimRaw, std::memory_order_relaxed);
					g_srStageMs[cn].store(endMs, std::memory_order_relaxed);
					g_srStageClip[cn].store(-1, std::memory_order_relaxed);
					HotLog("segreload: client %d: chamber end '%s' %d ms (1143 -> 1152)", cn, e->chamberEnd, endMs);
				}
				else
				{
					static int s_missingEnd;
					if (s_missingEnd++ < 8)
						Log("segreload: %s: chamber end clip '%s' isn't loaded (add it to the zone); stock reloadEndAnim",
						    e->weapon, e->chamberEnd);
					SrClearStage(ps);
				}
				return r;
			}
			if (afterState >= 12 && afterState <= 14 && afterAnim == kSrAnimReload && afterAnimRaw != beforeAnimRaw)
			{
				const int tubeMs = VnPartsMs(VnFindParts(e->tubeStart));
				if (tubeMs > 0)
				{
					int addMs = static_cast<int>(tubeMs * e->tubeAddFrac + 0.5f);
					addMs = addMs < 1 ? 1 : (addMs > tubeMs ? tubeMs : addMs);
					const int32_t *clip = SrClip(ps, weapon);
					SrI32(ps, kSrPsWeaponTime) = tubeMs;
					SrI32(ps, kSrPsWeaponDelay) = addMs;
					SrLatchOf(ps).store(expectEmpty | (kSrStageChamberTube << kSrLatchStageShift), std::memory_order_relaxed);
					g_srStageAnim[cn].store(afterAnimRaw, std::memory_order_relaxed);
					g_srStageMs[cn].store(tubeMs, std::memory_order_relaxed);
					g_srStageClip[cn].store(clip ? *clip : 1, std::memory_order_relaxed);
					HotLog("segreload: client %d: chamber tube start '%s' %d ms, delay %d ms (1143 -> 1146, wa 0x%x, clip %d)",
					       cn, e->tubeStart, tubeMs, addMs, static_cast<unsigned>(afterAnimRaw), clip ? *clip : -1);
				}
				else
				{
					static int s_missingTube;
					if (s_missingTube++ < 8)
						Log("segreload: %s: chamber tube-start clip '%s' isn't loaded (add it to the zone); stock reloadAnim",
						    e->weapon, e->tubeStart);
					SrClearStage(ps);
				}
				return r;
			}
			SrClearStage(ps);
			return r;
		}
		// Keep g_srStageAnim / g_srStageClip intact through reload loops (the 0x2000 toggle bit + clip count guard
		// prevent shell 3+ from matching 1146, while preserving idempotency if client prediction replays 1146 -> 1134).
		if (!SrReloadState(afterState))
			SrClearStage(ps);
		return r;  // forwarded as the original returns it
	}

	void SrStartDoneHook(int *pm, int flag, int hand)
	{
		uint8_t *ps = *reinterpret_cast<uint8_t **>(pm);
		const int before = SrI32(ps, kSrPsWeaponState);
		g_srStartDone(pm, flag, hand);
		if (hand == 0)
			SrAfterSegment(ps, before);
	}

	// bo3_interrupt.h's g_srReloadTiming: the chamber-mode 1146 / 1152 clip currently in hand.
	bool SrReloadTiming(const uint8_t *ps, uint64_t weapon, int &total, int &clipMs, const char *&xanim, int &id)
	{
		const int cn = *reinterpret_cast<const int32_t *>(ps + kSrPsClientNum) & 63;
		const uint32_t latch = g_srLatch[cn].load(std::memory_order_relaxed);
		const uint32_t stage = SrLatchStage(latch);
		if (stage != kSrStageChamberTube && stage != kSrStageChamberEnd)
			return false;
		const uint32_t expectEmpty = kSrLatchValid | static_cast<uint32_t>(weapon & 0x1FF) << 1 | 1u;
		if ((latch & kSrLatchBaseMask) != expectEmpty)
			return false;
		const uint16_t wa = *reinterpret_cast<const uint16_t *>(ps + kSrPsWeapAnim);
		if (wa != g_srStageAnim[cn].load(std::memory_order_relaxed))
			return false;
		const int state = *reinterpret_cast<const int32_t *>(ps + kSrPsWeaponState);
		if (stage == kSrStageChamberTube)
		{
			if (state < 12 || state > 14)
				return false;
			const int stageClip = g_srStageClip[cn].load(std::memory_order_relaxed);
			const int32_t *clip = SrClip(const_cast<uint8_t *>(ps), weapon);
			if (stageClip >= 0 && clip && *clip > stageClip + 1)
				return false;
		}
		if (stage == kSrStageChamberEnd && state != kSrStateEnd)
			return false;
		const int ms = g_srStageMs[cn].load(std::memory_order_relaxed);
		const uint8_t *variant = (weapon & 0x1FF) ? SrVariant(weapon) : nullptr;
		const char *name = variant && FastReadable(variant, 8) ? *reinterpret_cast<const char *const *>(variant) : nullptr;
		const SrEntry *e = name && FastReadable(name, 1) ? SrEntryForName(name) : nullptr;
		if (!e || e->mode != kSrChamber || ms <= 0)
			return false;
		total = clipMs = ms;
		xanim = stage == kSrStageChamberTube ? e->tubeStart : e->chamberEnd;
		id = stage == kSrStageChamberTube ? 100 : 101;
		return true;
	}

	// ---- viewmodel hubs for chamber mode (node 40: [stock reloadAnim, 1146], node 43: [stock reloadEndAnim, 1152]) -----
	struct SrView
	{
		uint8_t *xa = nullptr;
		int variant = -1;
		const SrEntry *entry = nullptr;
		bool bound[2] = {}, smallLogged = false;
		uint16_t lastAnim = 0xFFFF;
		uint32_t active[2] = {};
		float rate[2] = {1.0f, 1.0f};
	} g_srView;

	uint32_t SrFirstChild(int hubIdx) { return VnPoolBase(kVnPoolSegReload) + static_cast<uint32_t>(hubIdx) * 2u; }

	bool SrBindHub(const SrEntry &e, void *tree, uint8_t *xa, int h)
	{
		const uint32_t hub = kSrHubs[h], first = SrFirstChild(h);
		const char *clipName = h == 0 ? e.tubeStart : e.chamberEnd;
		if (VnHubIs(xa, hub, first, 2))
			return true;
		if (VnU16(xa, hub, 0x02) != 0 || Engine().getInfo(tree, hub))
			return false;
		if (Engine().getInfo(tree, first) || Engine().getInfo(tree, first + 1))
			return false;
		const uint8_t *stock = reinterpret_cast<const uint8_t *>(VnU64(xa, hub, 0x10));
		if (!VnPartsName(stock))
			return false;
		VnMakeLeaf(xa, first, hub, nullptr, stock);
		if (!VnMakeLeaf(xa, first + 1, hub, clipName))
			VnMakeLeaf(xa, first + 1, hub, nullptr, stock);
		VnMakeHub(xa, hub, first, 2);
		if (g_vnDebug)
			Log("segreload: %s: node %u is a hub over %u..%u (stock '%s' + '%s')", e.weapon, hub, first, first + 1,
			    VnPartsName(stock), clipName);
		return true;
	}

	void SrVmFrame(uint8_t *ps, uint8_t *vm, double)
	{
		SrView &f = g_srView;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		uint8_t *xa = tree && FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		if (variant != f.variant || xa != f.xa)
		{
			f = SrView();
			f.variant = variant, f.xa = xa;
			const uint8_t *vdef = variant ? SrVariant(weapon) : nullptr;
			const char *name = vdef && FastReadable(vdef, 8) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
			const SrEntry *e = name && FastReadable(name, 1) ? SrEntryForName(name) : nullptr;
			f.entry = (e && e->mode == kSrChamber) ? e : nullptr;
			f.lastAnim = *reinterpret_cast<uint16_t *>(ps + kSrPsWeapAnim);
		}
		if (!f.entry || !xa || !reinterpret_cast<SrBoolFn>(g_base + kSrIsSegmented)(weapon))
			return;
		if (!VnGrownXa(tree))
		{
			if (!f.smallLogged)
				Log("segreload: %s: this viewmodel's XAnim_s has %d entries, not %d (allocated before the DLL loaded?); chamber "
				    "clips can't play here, a fresh game start fixes it", f.entry->weapon, FastReadable(xa, 8) ? VnCount(xa) : -1,
				    VnTotal());
			f.smallLogged = true;
			return;
		}
		const uint16_t wa = *reinterpret_cast<uint16_t *>(ps + kSrPsWeapAnim);
		const int anim = wa & 0x1FFF;
		const int state = SrI32(ps, kSrPsWeaponState);
		const int cn = SrI32(ps, kSrPsClientNum) & 63;
		const uint32_t latch = g_srLatch[cn].load(std::memory_order_relaxed);
		const uint32_t stage = SrLatchStage(latch);
		const uint16_t stageAnim = g_srStageAnim[cn].load(std::memory_order_relaxed);
		const bool latchMatch = (latch & kSrLatchBaseMask) == (kSrLatchValid | static_cast<uint32_t>(variant) << 1 | 1u);
		auto setGoal = Engine().setGoal;
		auto partsOf = [&](uint32_t n) { return reinterpret_cast<const uint8_t *>(VnU64(xa, n, 0x10)); };
		bool deferLastAnim = false;
		for (int h = 0; h < 2; h++)
		{
			const uint32_t first = SrFirstChild(h);
			if (!f.bound[h] || !VnHubIs(xa, kSrHubs[h], first, 2))
			{
				f.bound[h] = SrBindHub(*f.entry, tree, xa, h);
				if (!f.bound[h])
				{
					if (anim == kSrHubAnims[h] && wa != f.lastAnim)
						deferLastAnim = true;
					continue;
				}
			}
			if (anim == kSrHubAnims[h] && wa != f.lastAnim)
			{
				const int stageClip = g_srStageClip[cn].load(std::memory_order_relaxed);
				const int32_t *clip = SrClip(ps, weapon);
				const bool tubeClipOk = (stageClip < 0 || !clip || *clip <= stageClip + 1);
				const bool useAlt = h == 0
				                        ? (latchMatch && stage == kSrStageChamberTube && stageAnim == wa && tubeClipOk &&
				                           state >= 12 && state <= 14)
				                        : (latchMatch && stage == kSrStageChamberEnd && stageAnim == wa && state == kSrStateEnd);
				const uint32_t child = first + (useAlt ? 1u : 0u);
				const uint32_t other = first + (useAlt ? 0u : 1u);
				const int wt = SrI32(ps, kSrPsWeaponTime);
				const float perk = SrlFastPerk(ps, weapon) ? 2.0f : 1.0f;
				const int clipMs = VnPartsMs(partsOf(child));
				float r = (wt > 0 && clipMs > 0) ? static_cast<float>(clipMs) / static_cast<float>(wt) : 1.0f;
				r = (r > 0.97f && r < 1.03f) ? 1.0f : (r < 0.1f ? 0.1f : (r > 10.0f ? 10.0f : r));
				if (Engine().getInfo(tree, other))
					setGoal(dobj, other, 0.0f, 0.0f, 1.0f, 0, 0, 0);
				f.active[h] = child;
				f.rate[h] = r * perk;
				setGoal(dobj, child, 1.0f, 0.0f, f.rate[h], 0, 0, 1);
			}
			if (f.active[h] && Engine().getInfo(tree, kSrHubs[h]))
				setGoal(dobj, f.active[h], 1.0f, 0.0f, f.rate[h], 0, 0, 0);
			else if (!SrReloadState(state))
				f.active[h] = 0;
		}
		if (!deferLastAnim)
			f.lastAnim = wa;
	}

	// ---- install --------------------------------------------------------------------------------------------------------
	// Call-site rel32 redirects (the BG callees sit in Arxan tables: no prologue detours), all through one stub page.
	// Every site is checked before any is patched: all or nothing.
	void InstallSegReload()
	{
		if (WtDebugSkip("segreload"))
			return;
		if (g_srHooked || !g_srCount)
			return;
		if (!g_srEnable)
		{
			Log("segreload: segreload_enable=0; not installed (%d weapon line(s))", g_srCount);
			return;
		}
		if (!WtExeSupported() && !IsLibreOpsExe())
		{
			Log("segreload: unknown exe; not installed");
			return;
		}
		struct Group
		{
			const SrSite *sites;
			int n;
			void *hook;
			void **orig;
		} groups[] = {
		    {kSrBeginSites, 2, reinterpret_cast<void *>(&SrBeginHook), reinterpret_cast<void **>(&g_srBegin)},
		    {kSrLoopSites, 3, reinterpret_cast<void *>(&SrLoopBeginHook), reinterpret_cast<void **>(&g_srLoopBegin)},
		    {kSrLoopDoneSites, 2, reinterpret_cast<void *>(&SrLoopDoneHook), reinterpret_cast<void **>(&g_srLoopDone)},
		    {kSrStartDoneSites, 1, reinterpret_cast<void *>(&SrStartDoneHook), reinterpret_cast<void **>(&g_srStartDone)},
		};
		int patched = 0;
		if (IsLibreOpsExe())
		{
			static const char *const kPlaces[] = {"ReloadBegin", "ReloadSegment", "ReloadSegmentDone", "ReloadStartDone"};
			for (int i = 0; i < 4; i++, patched++)
				if (!(*groups[i].orig = g_hostWrap(kPlaces[i], groups[i].hook)))
				{
					Log("segreload: this LibreOps3 has no place %s; not installed", kPlaces[i]);
					for (int k = 0; k < i; k++)
						g_hostWrap(kPlaces[k], nullptr);
					return;
				}
		}
		else
		{
		for (const Group &g : groups)
			for (int i = 0; i < g.n; i++)
			{
				uint8_t *site = At<uint8_t>(g.sites[i].call);
				int32_t rel;
				memcpy(&rel, site + 1, 4);
				if (site[0] != 0xE8 || site + 5 + rel != At<uint8_t>(g.sites[i].target))
				{
					Log("segreload: +%zx isn't a call to +%zx (another build, or already hooked); not installed", g.sites[i].call,
					    g.sites[i].target);
					return;
				}
			}
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(At<uint8_t>(kSrBeginReload)), 0x1000));
		if (!stub)
		{
			Log("segreload: no memory near the exe; not installed");
			return;
		}
		uint8_t *p = stub;
		for (const Group &g : groups)
		{
			*g.orig = At<uint8_t>(g.sites[0].target);
			memcpy(p, "\xFF\x25\x00\x00\x00\x00", 6);  // jmp [rip] -> hook
			memcpy(p + 6, &g.hook, 8);
			for (int i = 0; i < g.n; i++)
			{
				uint8_t *site = At<uint8_t>(g.sites[i].call);
				int32_t newRel = static_cast<int32_t>(p - (site + 5));
				DWORD old;
				VirtualProtect(site + 1, 4, PAGE_EXECUTE_READWRITE, &old);
				memcpy(site + 1, &newRel, 4);
				VirtualProtect(site + 1, 4, old, &old);
				FlushInstructionCache(GetCurrentProcess(), site, 5);
				patched++;
			}
			p += 16;
		}
		}
		g_srHooked = true;
		if (SrHasChamber())
		{
			if (g_vnGrown && g_additiveHooked)
			{
				g_srVmHooked = true;
				g_srVmFrame = &SrVmFrame;
				g_srReloadTiming = &SrReloadTiming;
				Log("segreload: chamber mode viewmodel hubs on nodes %u (tube start) and %u (chamber end), pool %u..%u",
				    kSrNodeReload, kSrNodeReloadEnd, VnPoolBase(kVnPoolSegReload), VnPoolBase(kVnPoolSegReload) + 3);
			}
			else
				Log("segreload: chamber mode needs vmnodes and the viewmodel hook (%s); chamber entries stay off",
				    !g_vnGrown ? "vmnodes didn't install" : "anim hook not in");
		}
		Log("segreload: hooked %d call sites (reload begin, segment begin, loop / start done); %d weapon line(s), %d alias(es) seen",
		    patched, g_srCount, g_srAliasCount);
		for (int i = 0; i < g_srCount; i++)
		{
			const SrEntry &e = g_srEntries[i];
			if (e.mode == kSrChamber)
				Log("segreload:   %s -> chamber (tubeStart '%s' @ %.2f, chamberEnd '%s')", e.weapon, e.tubeStart, e.tubeAddFrac,
				    e.chamberEnd);
			else
				Log("segreload:   %s -> %s", e.weapon, SrModeName(e.mode));
		}
	}
}
