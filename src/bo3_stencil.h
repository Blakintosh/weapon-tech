// stencil (opt-in: [features] stencil = on, or stencil=1): lets a material's own stencil state survive the draw lists
// where BO3 forces the stencil, so a scope lens can stencil-cut the gun behind it. On the Enhanced and the retail exe.
// Port of stub_boot's stencil=1 (prt_extend's bo3_stencil.h), itself a port of T7Overcharged's
// components\stencil_override.cpp. Data-only: nothing in the exe's code is changed, so Arxan doesn't care.
//
// For every depth-writing technique the game builds a second, "forced" depth-stencil state that replaces the material's
// stencil with ALWAYS/REPLACE (the depth prepass and the gbuffer lists for dynamic entities and the viewmodel use it to
// tag moving pixels for motion blur). That means a gun part can't stencil-test. This rebuilds the forced variant from the
// material's own stencil through the game's cached R_GetDepthStencilState. A pass op of Keep becomes IncrSat, so a part
// that only tests the stencil still leaves a non-zero value and motion blur keeps treating it as dynamic.
//
// Camos (stencil_camo, on with stencil): a camo is drawn as its own decal pass over the gun and doesn't test the stencil,
// so it paints the gun body the lens hides into the scope view. Camo materials over stencil-tested gun materials get the
// gun's test, and depth Equal so a dynamic entity behind the lens can't let them through (see "camos" below).
//
// World decals (stencil_decals, on with stencil): bullet marks and blood draw where the stencil is 0, which keeps them off
// dynamic entities (255). The world seen through a lens holds the lens's 128, so they vanished there. They now draw
// anywhere but on 255 (see "world decals" below).
//
// When: technique sets are in memory once their zone has loaded. init() patches what is loaded (a map's Lua runs it after
// the level zone is in), and a watcher thread patches again after every later zone load (a mod's init runs at launch,
// before any level). The watcher only patches while no zone is loading or unloading: R_GetDepthStencilState's cache is
// also filled by the zone loader (Load_CreateStateMap), and an unloading zone's techsets are being freed. Patching is
// idempotent: a patched state map rebuilds to the same cached state.
//
// Both addresses are found at runtime:
//  - R_GetDepthStencilState(desc, mask): copies the 0x70-byte desc (movups [rcx+60h]), puts the 8-bit mask into bits
//    13-20 of both stencil words (Enhanced folds mask = 0xFF into an "or r, 1FE000h"; retail does "and r, 0FFE01FFFh"
//    then ors it in), and binary-searches a cache of 0x70-byte entries (imul r, r, 70h). Called with 0xFF, which
//    Enhanced hard-codes and the state-map builder passes on retail.
//  - DB_XAssetPool (bo3_assets.h).
#pragma once
#include "bo3_assets.h"
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
	constexpr size_t kTechsetTechniques = 0x10;
	constexpr size_t kTechniqueStateMap = 0x2C8;
	constexpr size_t kStateDescSize = 0x70;      // what R_GetDepthStencilState reads
	constexpr size_t kStateStencilFront = 0x24;  // bit 0 enable, 1-3 pass, 4-6 fail, 7-9 zfail, 10-12 func
	constexpr size_t kStateDss = 0x40;           // the material's own state
	constexpr size_t kStateDssForced = 0x50;     // what the forced draw lists use

	bool g_stencilEnable;  // stencil=1 / [features] stencil = on

	using GetDepthStencilState = uintptr_t (*)(const void *desc, uint8_t mask);

	bool g_stencilDebug;             // stencil_debug=1: a log line per camo material given the stencil test
	bool g_stencilCamo = true;       // stencil_camo=0: leave the camos alone (only the forced-stencil patch)
	bool g_stencilCamoDepth = true;  // stencil_camo_depth=0: camos keep their lessEqual depth test (see "camos" below)

	bool g_stencilDecals = true;     // stencil_decals=0: world decals stay out of the lens

	// stencil=<0|1> (also [features] stencil = on|off, applied by ApplyFeatureGates), stencil_camo=<0|1>,
	// stencil_camo_depth=<0|1>, stencil_decals=<0|1>, stencil_debug=<0|1>.
	bool ParseStencilLine(const char *line, bool &known)
	{
		bool *target = nullptr;
		size_t n = 0;
		if (strncmp(line, "stencil=", 8) == 0)
			target = &g_stencilEnable, n = 8;
		else if (strncmp(line, "stencil_debug=", 14) == 0)
			target = &g_stencilDebug, n = 14;
		else if (strncmp(line, "stencil_camo=", 13) == 0)
			target = &g_stencilCamo, n = 13;
		else if (strncmp(line, "stencil_camo_depth=", 19) == 0)
			target = &g_stencilCamoDepth, n = 19;
		else if (strncmp(line, "stencil_decals=", 15) == 0)
			target = &g_stencilDecals, n = 15;
		known = target != nullptr;
		if (!known)
			return true;
		const char *v = line + n;
		if ((v[0] != '0' && v[0] != '1') || (v[1] && v[1] != ' ' && v[1] != '\t' && v[1] != '#'))
			return false;
		*target = v[0] == '1';
		return true;
	}

	uintptr_t FindDepthStencilGetter()
	{
		static const uint8_t kOrMask[] = {0x00, 0xE0, 0x1F, 0x00};   // or r, 1FE000h
		static const uint8_t kAndMask[] = {0xFF, 0x1F, 0xE0, 0xFF};  // and r, 0FFE01FFFh
		Section secs[8];
		int texts;
		int n = ExecSections(secs, &texts);
		uintptr_t found = 0;
		int count = 0;
		for (const uint8_t *pat : {kOrMask, kAndMask})
			for (int i = 0; i < n; i++)
			{
				const uint8_t *end = secs[i].start + secs[i].size;
				for (const uint8_t *p = secs[i].start; (p = Find(p, end, pat, 4)) != nullptr; p++)
				{
					uintptr_t f = FuncStart(p - g_base);
					if (!f || f == found)
						continue;
					const uint8_t *fn = At<uint8_t>(f);
					bool copiesDesc = false, walksCache = false;
					for (const uint8_t *q = fn; q < fn + 0x100; q++)  // movups xmm, [rcx+60h]
						copiesDesc |= q[0] == 0x0F && q[1] == 0x10 && (q[2] & 0xC7) == 0x41 && q[3] == 0x60;
					for (const uint8_t *q = fn; q < fn + 0x300; q++)  // imul r, r, 70h
						walksCache |= q[0] == 0x6B && (q[1] & 0xC0) == 0xC0 && q[2] == 0x70;
					if (copiesDesc && walksCache)
					{
						found = f;
						count++;
					}
				}
			}
		if (count != 1)
		{
			Log("stencil: R_GetDepthStencilState found %d times, expected once", count);
			return 0;
		}
		return found;
	}

	bool PatchStateMap(uint8_t *stateMap, GetDepthStencilState getState)
	{
		uint32_t front;
		memcpy(&front, stateMap + kStateStencilFront, 4);
		if (!(front & 1))
			return false;
		uintptr_t own, forced;
		memcpy(&own, stateMap + kStateDss, 8);
		memcpy(&forced, stateMap + kStateDssForced, 8);
		// No separate forced variant: the technique writes no depth and was never overridden.
		if (own == forced)
			return false;
		alignas(16) uint8_t desc[kStateDescSize];
		memcpy(desc, stateMap, sizeof(desc));
		uint32_t forcedFront = front;
		if (((front >> 1) & 7) == 0)                     // pass op Keep
			forcedFront = (front & ~(7u << 1)) | (3u << 1);  // -> IncrSat
		memcpy(desc + kStateStencilFront, &forcedFront, 4);
		uintptr_t state = getState(desc, 0xFF);
		if (!state || state == forced)
			return false;
		// One aligned 8-byte store: the render thread reads either the old state or the new one.
		*reinterpret_cast<volatile uintptr_t *>(stateMap + kStateDssForced) = state;
		return true;
	}

	// ---- camos ----------------------------------------------------------------------------------------------------------
	// A camo isn't part of the gun's material: it's a second material (a decal pass in the gbuffer, or a forward emissive
	// decal) drawn over the gun surfaces its camo asset lists, and stock camo techsets don't test the stencil. Where a lens
	// hides the gun body, the camo then lands on the world behind it and shows through the scope. So every camo material
	// drawn over a stencil-tested gun material gets the gun's stencil test (same function, ref and masks; ops Keep, so the
	// camo never writes it): each of its techniques is pointed at a copy of its state map with the test in.
	//
	// Only the state maps are copied. The material, its techset and its techniques stay the engine's: a copy of the
	// material is never drawn (the camo pass is set up from the camo entry's material in sub_141200080 / sub_1411F70B0,
	// and a heap or spare-pool copy there drew nothing, 2026-10-10). Camo materials and their techsets are shared, so the
	// test applies to every camo drawn with those techniques, on every gun. That only matters where the stencil holds the
	// gun's ref (128 in Karelia's and the stock lens materials): lens pixels. A non-stencil gun keeps its camo (checked with
	// the ar_malima in zm_repl).
	//
	// The stencil alone isn't enough, because the 128 the lens wrote doesn't survive until the camo pass. The frame
	// (Enhanced sub_141D4E220, gbuffer part sub_141D5CA10) draws the lists in this order: VIEWMODEL PREPASS (the lens mask
	// writes 128), PREPASS, GBUFFER_DEPTH_HACK (list 0, the gun: its masked parts test 128 here), GBUFFER,
	// PREPASS_ENT (lists LIT_ENT / FWD_SSS_ENT), GBUFFER ENT (list 3), then GBUFFER_DEPTH_HACK_DECAL (list 1: the camos).
	// PREPASS_ENT and GBUFFER ENT draw with the forced state (list table dword_142ED1220, prepass table off_143141130),
	// so every dynamic entity, FX model, zombie or script model behind the lens replaces the 128 with its own ref: nothing
	// in front of it wrote depth there (the mask writes none, and the masked parts were stencil-culled). The gun was
	// already drawn and stays cut, but the camo then passes NotEqual 128 and paints the hidden parts over the entity.
	// No stencil test can tell those pixels apart from the gun's own unmasked parts (both hold the forced ref), so the
	// camo copies also get depth Equal instead of lessEqual (stencil_camo_depth, on by default): a camo is drawn on its
	// own gun surface with no polygon offset, so it only passes where that surface is the depth on screen, and where the
	// lens cut the surface the depth is whatever is behind. Techniques that write depth or have a polygon offset keep
	// their depth test.
	//
	// The state map holds three depth-stencil states (Load_CreateStateMap, Enhanced sub_141DC4F40): +0x40 the
	// material's own, +0x48 the same with less / lessEqual turned into greater (drawn for surfaces flagged so in their
	// drawsurf, sub_141D45D40 -> sub_141DE9BE0), +0x50 the forced one. The copy gets all three with the test in.
	//
	// In memory (bb-linker re/notes): weaponcamo (asset 33) = {name, sets*, u32 count}; a set = {u32 count, pad,
	// CamoMaterial*} (-1 = allocated but empty); CamoMaterial (312 bytes) = u16 numBaseMaterials, {material*, image*}* +8,
	// camo material* +32. Material 672 bytes, techset* +0x278. Technique 0x2D0 bytes, state map* +0x2C8.
	constexpr int kWeaponCamoType = 33;
	constexpr uint32_t kWeaponCamoSize = 24, kCamoMaterialSize = 312;
	constexpr size_t kMaterialSize = 672, kMaterialTechset = 0x278, kTechniqueSize = 0x2D0, kTechniques = 12;
	constexpr size_t kStateStencilBack = 0x28, kStateStencilRef = 0x30;
	constexpr uint32_t kStencilOps = 0x1FFu << 1;  // pass, fail, zfail
	constexpr int kSlotPrepass = 0, kSlotGbuffer = 3, kSlotLit = 6;
	// u8 +0x20: bit 0 depth write, bits 1-3 depth func (0 no test, 1 always, 2 less, 3 equal, 4 lessEqual, 5 greater;
	// reverse-Z, so R_GetDepthStencilState maps them through {8, 8, 5, 3, 7, 2, 0, 0}). u8 +0x2C: bits 3-4 polygon offset.
	constexpr size_t kStateDepth = 0x20, kStateRaster = 0x2C;
	constexpr size_t kStateDssInverted = 0x48;
	constexpr uint8_t kDepthFuncBits = 7u << 1, kDepthLess = 2u << 1, kDepthEqual = 3u << 1, kDepthLessEqual = 4u << 1,
	                  kDepthGreater = 5u << 1;

	std::unordered_set<const uint8_t *> *g_camoStateMaps;  // every state map copy handed out (never freed)

	// Never freed: a technique may point at it until its zone unloads, and nothing tells us when the draws stop.
	void *StencilAlloc(size_t n)
	{
		static uint8_t *s_cur, *s_end;
		n = (n + 15) & ~static_cast<size_t>(15);
		if (!s_cur || s_cur + n > s_end)
		{
			const size_t chunk = (std::max)(n, static_cast<size_t>(64 * 1024));
			s_cur = static_cast<uint8_t *>(VirtualAlloc(nullptr, chunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
			if (!s_cur)
				return s_end = nullptr, nullptr;
			s_end = s_cur + chunk;
		}
		void *p = s_cur;
		s_cur += n;
		return p;
	}

	uint8_t *TechniqueStateMap(const uint8_t *technique, ReadCache &rc)
	{
		if (!technique || !rc.Readable(technique, kTechniqueSize))
			return nullptr;
		uint8_t *s = *reinterpret_cast<uint8_t *const *>(technique + kTechniqueStateMap);
		return s && rc.Readable(s, kStateDescSize) ? s : nullptr;
	}

	const char *AssetName(const uint8_t *asset, ReadCache &rc)
	{
		const char *n = asset && rc.Readable(asset, 8) ? *reinterpret_cast<const char *const *>(asset) : nullptr;
		return n && rc.Readable(n, 1) ? n : "?";
	}

	// The stencil test a gun material does: its gbuffer (else prepass, else lit) technique's front/back words and ref,
	// when that test isn't Always. False for a material that doesn't test the stencil.
	bool MaterialStencilTest(const uint8_t *material, ReadCache &rc, uint32_t *front, uint32_t *back, uint8_t *ref)
	{
		if (!material || !rc.Readable(material, kMaterialSize))
			return false;
		const uint8_t *techset = *reinterpret_cast<const uint8_t *const *>(material + kMaterialTechset);
		if (!techset || !rc.Readable(techset, kTechsetSize))
			return false;
		for (int slot : {kSlotGbuffer, kSlotPrepass, kSlotLit})
		{
			const uint8_t *s = TechniqueStateMap(*reinterpret_cast<const uint8_t *const *>(techset + kTechsetTechniques + 8 * slot), rc);
			if (!s)
				continue;
			uint32_t f;
			memcpy(&f, s + kStateStencilFront, 4);
			if (!(f & 1) || ((f >> 10) & 7) == 7)
				continue;
			*front = f;
			memcpy(back, s + kStateStencilBack, 4);
			*ref = s[kStateStencilRef];
			return true;
		}
		return false;
	}

	// Gives every technique of the camo material that has no stencil of its own a copy of its state map with the gun's
	// test (ops Keep), and depth Equal where that is safe (stencil_camo_depth). Returns the techniques changed now
	// (*depthEqual of them with depth Equal); techniques already pointing at a copy are left as they are.
	int PatchCamoMaterial(const uint8_t *camo, uint32_t front, uint32_t back, uint8_t ref, GetDepthStencilState getState,
	                      ReadCache &rc, int *depthEqual)
	{
		const uint8_t *techset = *reinterpret_cast<const uint8_t *const *>(camo + kMaterialTechset);
		if (!techset || !rc.Readable(techset, kTechsetSize))
			return 0;
		const uint32_t testFront = front & ~kStencilOps, testBack = (back & 1) ? back & ~kStencilOps : testFront;
		int changed = 0, equal = 0;
		for (size_t i = 0; i < kTechniques; i++)
		{
			uint8_t *t = *reinterpret_cast<uint8_t *const *>(techset + kTechsetTechniques + 8 * i);
			const uint8_t *s = TechniqueStateMap(t, rc);
			if (!s || (g_camoStateMaps && g_camoStateMaps->count(s)))
				continue;
			uint32_t f;
			memcpy(&f, s + kStateStencilFront, 4);
			if (f & 1)
				continue;  // its own stencil: leave it
			alignas(16) uint8_t desc[kStateDescSize];
			memcpy(desc, s, sizeof(desc));
			memcpy(desc + kStateStencilFront, &testFront, 4);
			memcpy(desc + kStateStencilBack, &testBack, 4);
			desc[kStateStencilRef] = ref;
			// +0x48 as the engine derives it from the material's own depth test, now with the stencil test in.
			const uint8_t depth = desc[kStateDepth];
			alignas(16) uint8_t inverted[kStateDescSize];
			memcpy(inverted, desc, sizeof(inverted));
			if ((depth & kDepthFuncBits) == kDepthLess || (depth & kDepthFuncBits) == kDepthLessEqual)
				inverted[kStateDepth] = static_cast<uint8_t>((depth & ~kDepthFuncBits) | kDepthGreater);
			// Depth Equal: a decal pass over its own surface (no depth write, lessEqual, no polygon offset).
			const bool toEqual = g_stencilCamoDepth && !(depth & 1) && (depth & kDepthFuncBits) == kDepthLessEqual &&
			                     ((desc[kStateRaster] >> 3) & 3) == 0;
			if (toEqual)
				desc[kStateDepth] = static_cast<uint8_t>((depth & ~kDepthFuncBits) | kDepthEqual);
			const uintptr_t state = getState(desc, 0xFF);
			const uintptr_t invertedState = state ? getState(inverted, 0xFF) : 0;
			auto *sm = invertedState ? static_cast<uint8_t *>(StencilAlloc(kStateDescSize)) : nullptr;
			if (!sm)
				continue;
			memcpy(sm, desc, kStateDescSize);
			memcpy(sm + kStateDss, &state, 8);
			memcpy(sm + kStateDssInverted, &invertedState, 8);
			memcpy(sm + kStateDssForced, &state, 8);  // test only: the forced lists get the same (it writes nothing)
			if (!g_camoStateMaps)
				g_camoStateMaps = new std::unordered_set<const uint8_t *>;
			g_camoStateMaps->insert(sm);
			// One aligned 8-byte store: the render thread reads either the old state map or the new one.
			*reinterpret_cast<uint8_t *volatile *>(t + kTechniqueStateMap) = sm;
			changed++;
			equal += toEqual;
			if (g_stencilDebug)
				Log("stencil:   technique %zu '%s': depth %02x -> %02x, raster %02x", i, AssetName(t, rc), depth,
				    desc[kStateDepth], desc[kStateRaster]);
		}
		if (changed && g_stencilDebug)
			Log("stencil: camo material '%s' (techset '%s'): %d technique(s) now test stencil func %u ref %u, %d with depth "
			    "Equal",
			    AssetName(camo, rc), AssetName(techset, rc), changed, (front >> 10) & 7, ref, equal);
		*depthEqual += equal;
		return changed;
	}

	// ---- world decals ---------------------------------------------------------------------------------------------------
	// Seen in a capture (2026-12-28, Enhanced): the gbuffer decals (bullet marks) test stencil Equal 0 with no depth write.
	// By then the static world holds 0, dynamic entities the engine's 255, the gun's masked parts 1 (IncrSat) and the lens's
	// pixels 128. NotEqual 255 keeps them off dynamic entities and lets them into the lens; the depth test keeps them off
	// the gun, which is always nearer. Returns a copy of such a state map with that test, or null for any other: the
	// technique is pointed at the copy, so the state and its ref change together.
	constexpr uint32_t kStencilEqual = 2, kStencilNotEqual = 5;
	constexpr uint8_t kDynamicRef = 255;

	uint8_t *DecalStateMap(const uint8_t *s, GetDepthStencilState getState)
	{
		uint32_t front, back;
		memcpy(&front, s + kStateStencilFront, 4);
		memcpy(&back, s + kStateStencilBack, 4);
		if (!(front & 1) || (front & kStencilOps) || ((front >> 10) & 7) != kStencilEqual || s[kStateStencilRef] != 0 || (s[kStateDepth] & 1))
			return nullptr;
		alignas(16) uint8_t desc[kStateDescSize];
		memcpy(desc, s, sizeof(desc));
		front = (front & ~(7u << 10)) | (kStencilNotEqual << 10);
		if (back & 1)
			back = (back & ~(7u << 10)) | (kStencilNotEqual << 10);
		memcpy(desc + kStateStencilFront, &front, 4);
		memcpy(desc + kStateStencilBack, &back, 4);
		desc[kStateStencilRef] = kDynamicRef;
		const uint8_t depth = desc[kStateDepth];
		alignas(16) uint8_t inverted[kStateDescSize];
		memcpy(inverted, desc, sizeof(inverted));
		if ((depth & kDepthFuncBits) == kDepthLess || (depth & kDepthFuncBits) == kDepthLessEqual)
			inverted[kStateDepth] = static_cast<uint8_t>((depth & ~kDepthFuncBits) | kDepthGreater);
		const uintptr_t state = getState(desc, 0xFF);
		const uintptr_t invertedState = state ? getState(inverted, 0xFF) : 0;
		auto *sm = invertedState ? static_cast<uint8_t *>(StencilAlloc(kStateDescSize)) : nullptr;
		if (!sm)
			return nullptr;
		memcpy(sm, desc, kStateDescSize);
		memcpy(sm + kStateDss, &state, 8);
		memcpy(sm + kStateDssInverted, &invertedState, 8);
		memcpy(sm + kStateDssForced, &state, 8);
		return sm;
	}

	// Gives the gun's stencil test to every camo material drawn over a stencil-tested gun material. Returns the
	// techniques changed; *camoCount = the camo assets loaded, *materials = the camo materials changed now,
	// *depthEqual = the techniques changed now that also got depth Equal.
	int PatchCamos(GetDepthStencilState getState, XAssetPool *pools, ReadCache &rc, int *camoCount, int *materials,
	               int *depthEqual)
	{
		*camoCount = *materials = *depthEqual = 0;
		// ~40k camo entries point into a few zone blocks: the cached VirtualQuery regions answer them (rc.Readable asks the
		// working set first, a syscall each, and the pass took 50+ ms).
		// More regions than ReadCache's 16 (every zone's blocks), so one VirtualQuery per region for the whole pass.
		struct Range
		{
			const uint8_t *lo, *hi;
			bool ok;
		};
		std::vector<Range> ranges;
		auto InRegion = [&ranges](const void *p, size_t n) {
			auto *b = static_cast<const uint8_t *>(p);
			for (const Range &r : ranges)
				if (b >= r.lo && b < r.hi)
					return r.ok && b + n <= r.hi;
			MEMORY_BASIC_INFORMATION mbi;
			if (!VirtualQuery(p, &mbi, sizeof(mbi)))
				return false;
			const Range r = {static_cast<const uint8_t *>(mbi.BaseAddress), static_cast<const uint8_t *>(mbi.BaseAddress) + mbi.RegionSize,
			                 mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))};
			ranges.push_back(r);
			return r.ok && b + n <= r.hi;
		};
		const XAssetPool &pool = pools[kWeaponCamoType];
		if (pool.itemSize != kWeaponCamoSize || !PlausiblePool(pool))
		{
			static bool s_said;
			if (!s_said)
				Log("stencil: weaponcamo pool looks wrong (item size %u, expected %u); camos not patched", pool.itemSize,
				    kWeaponCamoSize);
			s_said = true;
			return 0;
		}
		uint8_t *items = pool.pool, *itemsEnd = items + static_cast<size_t>(pool.itemSize) * pool.itemCount;
		auto inPool = [&](const void *p) { return p >= items && p < itemsEnd; };
		std::unordered_set<const void *> freeItems;
		for (void *link = pool.freeHead; inPool(link); link = *static_cast<void **>(link))
			if (!freeItems.insert(link).second)
				break;
		std::unordered_set<const uint8_t *> done;  // camo materials looked at this pass (shared by many entries)
		struct GunTest
		{
			bool tested;
			uint32_t front, back;
			uint8_t ref;
		};
		std::unordered_map<const uint8_t *, GunTest> gunTests;  // per gun material, this pass (each camo set lists the same ones)
		int techniques = 0;
		for (uint8_t *camo = items; camo < itemsEnd; camo += pool.itemSize)
		{
			const char *name = *reinterpret_cast<const char **>(camo);
			if (freeItems.count(camo) || !name || inPool(name) || !InRegion(name, 1))
				continue;
			(*camoCount)++;
			const uint8_t *sets = *reinterpret_cast<uint8_t **>(camo + 8);
			const uint32_t setCount = *reinterpret_cast<const uint32_t *>(camo + 16);
			if (!sets || setCount > 0x200 || !InRegion(sets, 16 * static_cast<size_t>(setCount)))
				continue;
			for (uint32_t si = 0; si < setCount; si++)
			{
				const uint32_t n = *reinterpret_cast<const uint32_t *>(sets + 16 * si);
				const uint8_t *mats = *reinterpret_cast<uint8_t *const *>(sets + 16 * si + 8);
				if (!n || n > 2 || !mats || mats == reinterpret_cast<uint8_t *>(~uintptr_t(0)) ||
				    !InRegion(mats, kCamoMaterialSize * n))
					continue;
				for (uint32_t mi = 0; mi < n; mi++)
				{
					const uint8_t *cm = mats + kCamoMaterialSize * mi;
					const uint8_t *material = *reinterpret_cast<uint8_t *const *>(cm + 32);
					if (!material || done.count(material) || !InRegion(material, kMaterialSize))
						continue;
					const uint16_t baseCount = *reinterpret_cast<const uint16_t *>(cm);
					const uint8_t *bases = *reinterpret_cast<uint8_t *const *>(cm + 8);
					if (!baseCount || !bases || bases == reinterpret_cast<uint8_t *>(~uintptr_t(0)) ||
					    !InRegion(bases, 16 * static_cast<size_t>(baseCount)))
						continue;
					uint32_t front = 0, back = 0;
					uint8_t ref = 0;
					bool tested = false;
					for (uint16_t b = 0; b < baseCount && !tested; b++)
					{
						const uint8_t *base = *reinterpret_cast<const uint8_t *const *>(bases + 16 * b);
						auto it = gunTests.find(base);
						if (it == gunTests.end())
						{
							GunTest g = {};
							g.tested = MaterialStencilTest(base, rc, &g.front, &g.back, &g.ref);
							it = gunTests.emplace(base, g).first;
						}
						tested = it->second.tested;
						front = it->second.front, back = it->second.back, ref = it->second.ref;
					}
					if (!tested)
						continue;
					done.insert(material);
					if (const int c = PatchCamoMaterial(material, front, back, ref, getState, rc, depthEqual))
					{
						techniques += c;
						(*materials)++;
						if (g_stencilDebug)
							Log("stencil:   (first seen in camo '%s' set %u)", name, si);
					}
				}
			}
		}
		return techniques;
	}

	SRWLOCK g_stencilLock = SRWLOCK_INIT;  // init (Lua thread) and the watcher may both patch

	// Patches every loaded technique set, then the camos. Returns the number of state maps patched this time (0 when
	// they all were already), or -1 if the addresses weren't found.
	int PatchStencil(const char *why)
	{
		AcquireSRWLockExclusive(&g_stencilLock);
		struct Unlock
		{
			~Unlock() { ReleaseSRWLockExclusive(&g_stencilLock); }
		} unlock;
		if (!g_base)
			g_base = reinterpret_cast<uint8_t *>(GetModuleHandleA(nullptr));
		static uintptr_t s_getter = FindDepthStencilGetter();
		static XAssetPool *s_pools;
		if (!s_pools)
			s_pools = FindAssetPools();
		if (!s_getter || !s_pools)
		{
			static bool s_said;
			if (!s_said)
				Log("stencil: %s not found; nothing patched", !s_getter ? "R_GetDepthStencilState" : "DB_XAssetPool");
			s_said = true;
			return -1;
		}
		LARGE_INTEGER t0, t1, freq;
		QueryPerformanceCounter(&t0);
		auto getState = reinterpret_cast<GetDepthStencilState>(g_base + s_getter);
		const XAssetPool &pool = s_pools[kTechsetType];
		uint8_t *items = pool.pool, *itemsEnd = items + static_cast<size_t>(pool.itemSize) * pool.itemCount;
		auto inPool = [&](const void *p) { return p >= items && p < itemsEnd; };

		std::unordered_set<const void *> freeItems;
		for (void *link = pool.freeHead; inPool(link); link = *static_cast<void **>(link))
			if (!freeItems.insert(link).second)
				break;

		ReadCache rc;  // tens of thousands of pointers in a handful of regions: a VirtualQuery each cost seconds
		std::unordered_set<uint8_t *> seen;
		int techsets = 0, patched = 0, decals = 0;
		std::unordered_map<const uint8_t *, uint8_t *> decalMaps;  // this pass only: an unloaded zone's addresses are used again
		for (uint8_t *techset = items; techset < itemsEnd; techset += pool.itemSize)
		{
			const char *name = *reinterpret_cast<const char **>(techset);
			if (freeItems.count(techset) || !name || inPool(name) || !rc.Readable(name, 1))
				continue;
			techsets++;
			for (size_t i = 0; i < (pool.itemSize - kTechsetTechniques) / 8; i++)
			{
				uint8_t *technique = *reinterpret_cast<uint8_t **>(techset + kTechsetTechniques + i * 8);
				if (!technique || !rc.Readable(technique, kTechniqueStateMap + 8))
					continue;
				uint8_t *stateMap = *reinterpret_cast<uint8_t **>(technique + kTechniqueStateMap);
				if (!stateMap || !rc.Readable(stateMap, kStateDescSize))
					continue;
				if (g_stencilDecals)
				{
					auto it = decalMaps.find(stateMap);
					if (it == decalMaps.end())
						it = decalMaps.emplace(stateMap, DecalStateMap(stateMap, getState)).first;
					if (it->second)
					{
						// One aligned 8-byte store: the render thread reads either the old state map or the new one.
						*reinterpret_cast<uint8_t *volatile *>(technique + kTechniqueStateMap) = it->second;
						decals++;
						if (g_stencilDebug)
							Log("stencil: decal technique %zu of techset '%s' now draws in the lens", i, name);
						continue;
					}
				}
				if (!seen.insert(stateMap).second)
					continue;
				if (PatchStateMap(stateMap, getState))
					patched++;
			}
		}
		int camos = 0, camoMaterials = 0, camoDepthEqual = 0;
		LARGE_INTEGER tc;
		QueryPerformanceCounter(&tc);
		const int camoTechniques =
		    g_stencilCamo ? PatchCamos(getState, s_pools, rc, &camos, &camoMaterials, &camoDepthEqual) : 0;
		QueryPerformanceCounter(&t1);
		QueryPerformanceFrequency(&freq);
		Log("stencil (%s): %d techsets, %zu state maps, %d patched; %d camos, %d camo material(s) now stencil-tested (%d "
		    "technique(s), %d with depth Equal); %d decal technique(s) let into the lens; %.1f ms, camos %.1f ms (getter +%zx, pools +%zx)",
		    why, techsets, seen.size(), patched, camos, camoMaterials, camoTechniques, camoDepthEqual, decals,
		    1000.0 * static_cast<double>(t1.QuadPart - t0.QuadPart) / static_cast<double>(freq.QuadPart),
		    1000.0 * static_cast<double>(t1.QuadPart - tc.QuadPart) / static_cast<double>(freq.QuadPart), s_getter,
		    reinterpret_cast<uint8_t *>(s_pools) - g_base);
		return patched;
	}

	// The zone table (bo3_zone.h WatchZones: 96-byte records, state at +88): true once a zone has finished loading since
	// the last call (*settled = no zone is loading or unloading right now).
	bool StencilZonesChanged(bool *settled)
	{
		constexpr int kSlots = 64;
		static uint32_t s_last[kSlots];
		static bool s_tableOk;
		if (!s_tableOk && !(s_tableOk = Readable(At<char>(g_build->zoneTable), 96 * kSlots)))
			return *settled = false, false;
		bool loaded = false;
		*settled = true;
		for (int i = 0; i < kSlots; i++)
		{
			const uint32_t state = *At<uint32_t>(g_build->zoneTable + 96 * i + 88);
			loaded |= state == 3 && s_last[i] != 3;
			*settled &= state == 0 || state == 3;
			s_last[i] = state;
		}
		return loaded;
	}

	DWORD WINAPI StencilWatcher(void *)
	{
		bool pending = false;
		bool settled;
		StencilZonesChanged(&settled);  // the zones loaded now were patched by init
		for (;;)
		{
			Sleep(100);
			pending |= StencilZonesChanged(&settled);
			if (pending && settled)
			{
				pending = false;
				PatchStencil("a zone loaded");
			}
		}
	}

	// From init() on the Lua thread: patches what is loaded now; the first call starts the watcher (known builds only:
	// it needs the zone table).
	void StencilOnInit()
	{
		if (!g_stencilEnable)
			return;
		PatchStencil("init");
		static bool s_watching;
		if (s_watching || !KnownBuild() || !g_build->zoneTable)
			return;
		s_watching = true;
		if (HANDLE h = CreateThread(nullptr, 0, StencilWatcher, nullptr, 0, nullptr))
			CloseHandle(h);
		Log("stencil: watching zone loads (patches again after each, once no zone is loading)");
	}
}
