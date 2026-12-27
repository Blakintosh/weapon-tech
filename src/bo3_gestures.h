// Viewmodel gestures (MW2019-style): the left arm plays an arbitrary xanim as an override (it comes off the gun, does
// something, comes back) while the gun and the right arm keep the weapon's own anims, with an optional right-hand
// additive on the gun (MW's <clip>_rhand: the dip / sway while the left hand is away). Both supported exes (the extra
// viewmodel nodes, bo3_vmnodes.h). Included by weapon_tech.h after bo3_sprintlayer.h. Supersedes the prototype
// (bo3_gesture.h in the interesting-swanson worktree): same blend model and bone mask, on nodes of our own.
//
// ---- Layering ----------------------------------------------------------------------------------------------------------
// Left arm (override): node 168 (the dual-wield left idle, never weighted on a single gun; gestures_hub=) is made a
// blend hub over K leaves of the gesture pool, one per slot. A slot's leaf takes the gesture's XAnimParts while it has
// no info (each slot has its own leaf, so a crossfade never waits for a leaf to free). XAnimCalc blends the base children
// of node 0 normalised per bone over the children that animate the bone, so the hub at weight W against the gun's base
// weights S gives the bones it animates coverage F = W / (S + W): W = S F / (1 - F), F = the gestures' summed share
// (capped 0.999). Every leaf's anim->model bone map (info+0x30) is replaced by one that drives only the mask's bones
// (default: the left arm, j_clavicle_le and below), so the gun and the right arm stay the gun's whatever the clip holds.
// The map is redone after the engine rebuilds maps (0x1423FFB20, the ADS DObj swap: 4 call sites wrapped).
// Right hand (additive): an additive root of our own (the vmnodes root pool) over K leaves (the gesture rh pool), leaf k
// mirroring slot k (same time; weight = its share), root weight = min(1, summed share) x gestures_rhand_weight.
// Leaves run at rate 0; times are set every frame from our own clock (pauses with the game).
//
// ---- Commands ----------------------------------------------------------------------------------------------------------
// From CSC: SetDvar("wt_gesture", "<commands>") (the CSC SetDvar's entry is detoured: new builtins can't be added, the
// map's CSC links before the DLL loads). From the cfg: gestures_test=<commands> (once, 1 s after the first gun frame).
//   play <gesture|xanim> [opts]  start now, crossfading from what plays
//   then <gesture|xanim> [opts]  start when the current one reaches its end (or now when nothing plays)
//   stop [blend=<s>]             fade out, drop the queue
// opts: blend=<s> out=<s> rate=<r> end=out|hold|loop mask=left|right|none|<bone> rhand=<xanim>|none
//
// ---- Config ------------------------------------------------------------------------------------------------------------
//   gesture=<name>,<xanim>[,<opt>=<v>...]   a named gesture (opts as above, plus stop=<list>)
//   gestures_blend=0.2  gestures_mask=left  gestures_rhand=1  gestures_rhand_weight=1  gestures_rhand_ads=0  gestures_slots=3
//   gestures_stop=<list|all|none>   the states that block a start and interrupt a gesture (default all, MW's script rule):
//                       reload, melee, offhand, fire, ads, sprint, switch (raise / drop), rechamber
// gesture= opts also: stop=<list> blend_to=<list> (fade out into these with the gesture's out time, else MW's cut)
//                     priority=<n> (lower wins; script 4, offhand 1) ignore_state=1
//   gestures_hub=168  gestures_debug=1  gestures_test=<commands>  gestures_enable=1 (implied by any gesture= line)
#pragma once
#include <mutex>

namespace
{
	constexpr int kGesMaxSlots = 4, kGesMaxDefs = 64, kGesQueue = 8;
	enum GesEnd { kGesEndOut, kGesEndHold, kGesEndLoop };
	enum GesStop : uint32_t
	{
		kGesStopReload = 1, kGesStopMelee = 2, kGesStopOffhand = 4, kGesStopFire = 8, kGesStopAds = 16, kGesStopSprint = 32,
		kGesStopSwitch = 64, kGesStopRechamber = 128,
		// MW2019's rule for script gestures (BG_GesturePriority_GetGestureInterruptingState): every one of these blocks
		// the start and interrupts a playing gesture
		kGesStopDefault = 0xFF
	};
	constexpr uint16_t kGesNoBone = 383;
	constexpr int kGesMaxBones = 384, kGesSLMapType = 19;
	constexpr size_t kGesInfoParts = 0x08, kGesInfoMap = 0x30;
	uintptr_t kGesSLGetStringOfSize = 0x137DAF0;  // (data, user, len, type) -> scr string id
	uintptr_t kGesSLFree = 0x137E030;
	uintptr_t kGesRebind = 0x23FFB20;  // (DObj*, info): rebuilds the anim->model maps under info
	uintptr_t kGesRebindSites[4] = {0x23F586D, 0x23F5D2A, 0x2423648, 0x242AAFB};  // call / jne rel32 sites
	int kGesRebindSiteCount = 4;  // retail: 2 (its other two paths call DObjSetTree, which holds one of them)
	// CSC SetDvar (builtin table entry 0x1431193B0) and the script argument calls it makes
	uintptr_t kGesSetDvarFn = 0x4C4C30, kGesScrGetConstString = 0x1391970, kGesNumParams = 0x3F6F5C8, kGesStackTop = 0x3F6F5B0;
	// its first whole instructions (at least 5 bytes, position independent), displaced into the trampoline
	uint8_t kGesSetDvarFirst[16] = {0x48, 0x89, 0x5C, 0x24, 0x10};  // mov [rsp+10h], rbx
	int kGesSetDvarLen = 5;

	struct GesDef
	{
		char name[64] = {};
		char left[96] = {};
		char rhand[96] = {};  // "" = <left>_rhand when loaded; "none" = no right-hand additive
		float blend = -1, out = -1, rate = 1;
		float blendFallback = -1;  // the blend without a blend= and without a gesture_blend_in note (< 0: gestures_blend)
		int end = kGesEndOut;
		char mask[64] = {};
		uint32_t stop = 0xFFFFFFFF;  // what blocks / interrupts it (0xFFFFFFFF = gestures_stop)
		uint32_t blendTo = 0;        // of those, the states it fades out into with its own out time (MW blendToStates)
		int priority = 4;            // MW GesturePriority: a lower number wins (1 thrown offhand, 4 script, 5 slide)
		bool ignoreState = false;    // no state rules at all (MW's ignoreGamePlayState: offhand gestures)
	};
	struct GesConfig
	{
		bool enable = false, debug = false, rhand = true, rhAds = false;
		uint32_t hub = 168;
		int slots = 3;
		float blend = 0.2f, rhWeight = 1;
		char mask[64] = "left";
		uint32_t stop = kGesStopDefault;
		char test[256] = {};
		char hubTest[96] = {};  // the layering test (gestures_hubtest=): kept for comparisons
		float hubTestCoverage = 0.99f;
	} g_ges;
	GesDef g_gesDefs[kGesMaxDefs];
	int g_gesDefCount, g_gesRootIdx = -1;
	bool g_gesInstalled;

	uint32_t GesParseStop(const char *v)
	{
		uint32_t m = 0;
		char buf[128];
		strncpy_s(buf, v, _TRUNCATE);
		char *ctx = nullptr;
		for (char *t = strtok_s(buf, ",+| ", &ctx); t; t = strtok_s(nullptr, ",+| ", &ctx))
			m |= !_stricmp(t, "reload") ? kGesStopReload : !_stricmp(t, "melee") ? kGesStopMelee : !_stricmp(t, "offhand") ? kGesStopOffhand
			   : !_stricmp(t, "fire") ? kGesStopFire : !_stricmp(t, "ads") ? kGesStopAds : !_stricmp(t, "sprint") ? kGesStopSprint
			   : !_stricmp(t, "switch") ? kGesStopSwitch : !_stricmp(t, "rechamber") ? kGesStopRechamber : !_stricmp(t, "all") ? 0xFFu : 0u;
		return m;
	}

	// key=value options onto a def (cfg lines and commands share them). False on an unknown key.
	bool GesOption(GesDef &d, const char *key, const char *v)
	{
		if (!_stricmp(key, "blend"))
			d.blend = static_cast<float>(atof(v));
		else if (!_stricmp(key, "out"))
			d.out = static_cast<float>(atof(v));
		else if (!_stricmp(key, "rate"))
			d.rate = static_cast<float>(atof(v));
		else if (!_stricmp(key, "end"))
			d.end = !_stricmp(v, "hold") ? kGesEndHold : !_stricmp(v, "loop") ? kGesEndLoop : kGesEndOut;
		else if (!_stricmp(key, "mask"))
			strncpy_s(d.mask, v, _TRUNCATE);
		else if (!_stricmp(key, "rhand"))
			strncpy_s(d.rhand, v, _TRUNCATE);
		else if (!_stricmp(key, "stop"))
			d.stop = !_stricmp(v, "none") ? 0u : GesParseStop(v);
		else if (!_stricmp(key, "blend_to"))
			d.blendTo = !_stricmp(v, "none") ? 0u : GesParseStop(v);
		else if (!_stricmp(key, "priority"))
			d.priority = atoi(v);
		else if (!_stricmp(key, "ignore_state"))
			d.ignoreState = atoi(v) != 0;
		else
			return false;
		return true;
	}

	void GesNeedNodes()
	{
		VnRequire(kVnPoolGesture, g_ges.slots);
		VnRequire(kVnPoolGestureRh, g_ges.slots);
		VnAllowHub(g_ges.hub);
		if (g_gesRootIdx < 0)
			g_gesRootIdx = VnClaimRoot();
	}

	bool GesParseOffhand(const char *v);  // the offhand part, below
	bool GesParseSlide(const char *v);    // the slide part, below
	bool GesIsItemModel(const uint8_t *xm);

	bool ParseGesturesLine(const char *line, bool &known)
	{
		known = (strncmp(line, "gestures_", 9) == 0) || strncmp(line, "gesture=", 8) == 0 || strncmp(line, "gesture_offhand=", 16) == 0 ||
		        strncmp(line, "gesture_slide=", 14) == 0;
		if (!known)
			return true;
		const char *eq = strchr(line, '=');
		const char *v = eq + 1;
		auto is = [&](const char *k) { return static_cast<size_t>(eq - line) == strlen(k) && !strncmp(line, k, strlen(k)); };
		if (is("gesture"))
		{
			char f[10][96] = {};
			const int n = SlotSplit(v, f, 10);
			if (n < 2 || !f[0][0] || !f[1][0] || g_gesDefCount >= kGesMaxDefs)
				return false;
			GesDef d;
			strcpy_s(d.name, f[0]);
			strcpy_s(d.left, f[1]);
			for (int i = 2; i < n; i++)
			{
				char *e = strchr(f[i], '=');
				if (!e)
					return false;
				*e = 0;
				if (!GesOption(d, f[i], e + 1))
					return false;
			}
			g_gesDefs[g_gesDefCount++] = d;
			g_ges.enable = true;
			GesNeedNodes();
			return true;
		}
		if (is("gesture_offhand"))
			return GesParseOffhand(v);
		if (is("gesture_slide"))
			return GesParseSlide(v);
		if (is("gestures_enable"))
		{
			g_ges.enable = atoi(v) != 0;
			if (g_ges.enable)
				GesNeedNodes();
			return true;
		}
		if (is("gestures_debug"))
			return (g_ges.debug = atoi(v) != 0), true;
		if (is("gestures_rhand"))
			return (g_ges.rhand = atoi(v) != 0), true;
		if (is("gestures_rhand_ads"))
			return (g_ges.rhAds = atoi(v) != 0), true;
		if (is("gestures_rhand_weight"))
			return sscanf_s(v, "%f", &g_ges.rhWeight) == 1;
		if (is("gestures_blend"))
			return sscanf_s(v, "%f", &g_ges.blend) == 1 && g_ges.blend >= 0;
		if (is("gestures_mask"))
			return strncpy_s(g_ges.mask, v, _TRUNCATE), g_ges.mask[strcspn(g_ges.mask, " \t#")] = 0, g_ges.mask[0] != 0;
		if (is("gestures_stop"))
			return (g_ges.stop = !_strnicmp(v, "none", 4) ? 0u : GesParseStop(v)), true;
		if (is("gestures_slots"))
			return sscanf_s(v, "%d", &g_ges.slots) == 1 && g_ges.slots >= 2 && g_ges.slots <= kGesMaxSlots;
		if (is("gestures_hub"))
		{
			unsigned h;
			return sscanf_s(v, "%u", &h) == 1 && h >= 1 && h < 173 && ((g_ges.hub = h), true);
		}
		if (is("gestures_test"))
			return strncpy_s(g_ges.test, v, _TRUNCATE), true;
		if (is("gestures_hubtest"))
		{
			char f[2][96] = {};
			const int n = SlotSplit(v, f, 2);
			if (n < 1 || !f[0][0])
				return false;
			strcpy_s(g_ges.hubTest, f[0]);
			if (n >= 2 && f[1][0])
				g_ges.hubTestCoverage = static_cast<float>(atof(f[1]));
			GesNeedNodes();
			return true;
		}
		return false;
	}
	bool GesturesWanted() { return g_ges.enable || g_ges.hubTest[0]; }

	// ---- the command inbox (the script VM's thread fills it, the viewmodel hook drains it) --------------------------------
	std::mutex g_gesLock;
	char g_gesInbox[16][256];
	int g_gesInHead, g_gesInCount;
	void GesturesEnqueue(const char *text)
	{
		std::lock_guard<std::mutex> lock(g_gesLock);
		if (g_gesInCount == 16)
		{
			Log("gestures: command dropped (16 waiting): '%s'", text);
			return;
		}
		strncpy_s(g_gesInbox[(g_gesInHead + g_gesInCount++) % 16], text, _TRUNCATE);
	}
	bool GesDequeue(char *out, size_t n)
	{
		std::lock_guard<std::mutex> lock(g_gesLock);
		if (!g_gesInCount)
			return false;
		strncpy_s(out, n, g_gesInbox[g_gesInHead], _TRUNCATE);
		g_gesInHead = (g_gesInHead + 1) % 16, g_gesInCount--;
		return true;
	}

	// ---- runtime state ---------------------------------------------------------------------------------------------------
	enum GesPhase { kGesFree, kGesPending, kGesLive };
	struct GesSlot
	{
		int phase = kGesFree;
		GesDef d;
		const uint8_t *parts = nullptr, *rhParts = nullptr;
		float t = 0, w = 0, target = 0, speed = 0;
		bool ended = false;
		// MW's gesture notes, as fractions of the clip (< 0: the clip has none): gesture_blend_out_start / _end, interruptible
		float outStart = -1, outEnd = -1, interrupt = -1;
		bool outBegun = false;
		float written = -1;  // the leaf time this slot wrote last frame (< 0: none yet), for the note ranges
		uint32_t maskId = 0;  // the bone map we made for this slot's info
		void *maskDobj = nullptr;
		uint32_t serial = 0;  // per start, for the logs
	};
	struct GesRun
	{
		int variant = -1;
		uint8_t *tree = nullptr, *xa = nullptr;
		void *dobj = nullptr;
		GesSlot s[kGesMaxSlots];
		int cur = -1;
		GesDef queue[kGesQueue];
		int queued = 0;
		double last = -1, testAt = -1, nextTrace = 0;
		bool testDone = false, hubBound = false, rhBound = false, refused = false;
		uint32_t serial = 0;
		// bone masks by (DObj, name): the hip and ADS DObjs can order their bones apart
		void *maskDobj[8] = {};
		char maskName[8][64] = {};
		uint32_t maskBits[8][12] = {};
		int maskNext = 0;
	} g_gesRun;

	uint32_t GesLeaf(int k) { return VnPoolBase(kVnPoolGesture) + static_cast<uint32_t>(k); }
	uint32_t GesRhLeaf(int k) { return VnPoolBase(kVnPoolGestureRh) + static_cast<uint32_t>(k); }
	uint32_t GesRhRoot() { return VnPoolBase(kVnPoolRoot) + static_cast<uint32_t>(g_gesRootIdx); }
	uint8_t *GesInfo(void *tree, uint32_t node)
	{
		const uint32_t i = node ? Engine().getInfo(tree, node) : 0;
		return i ? At<uint8_t>(kXAnimInfo + 0x58 * i) : nullptr;
	}
	float GesFreq(const uint8_t *parts) { return parts && FastReadable(parts, 0x58) ? *reinterpret_cast<const float *>(parts + kPartsFreq) : 0.0f; }
	const char *GesSlText(uint32_t id)
	{
		const uint8_t *sl = *At<uint8_t *>(kSLTable);
		return id && sl ? reinterpret_cast<const char *>(sl + 28 * static_cast<size_t>(id) + 4) : nullptr;
	}

	// ---- bone masks ------------------------------------------------------------------------------------------------------
	// Model bones under (and including) the mask's root, as a bit set like a bone map's (MSB first per u32). Only the first
	// model's (the arms') bones: an attached gun model is never the gesture's.
	bool GesBuildMask(void *dobj, const char *spec, uint32_t bits[12])
	{
		memset(bits, 0, 12 * sizeof(uint32_t));
		static const char *const kLeft[] = {"j_clavicle_le", "j_shoulder_le"};
		static const char *const kRight[] = {"j_clavicle_ri", "j_shoulder_ri"};
		const char *one[1] = {spec};
		const char *const *roots = !_stricmp(spec, "left") ? kLeft : !_stricmp(spec, "right") ? kRight : one;
		const int count = roots == one ? 1 : 2;
		auto *d = static_cast<uint8_t *>(dobj);
		const int16_t numBones = *reinterpret_cast<int16_t *>(d + kDObjNumBones);
		if (numBones <= 0 || numBones > kGesMaxBones)
			return false;
		int16_t root = -1;
		for (int i = 0; i < count && root < 0; i++)
			root = IkBone(dobj, SlString(roots[i], 0));
		if (root < 0)
		{
			Log("gestures: mask '%s': %s is not in the viewmodel", spec, roots[0]);
			return false;
		}
		static int16_t parent[kGesMaxBones];
		if (!IkBuildParents(d, numBones, parent))
			return false;
		// Only the arms' own bones (model 0) and the grenade items' (an attached gun is never the gesture's: a gun tag can share
		// a name with an item joint, tag_ik_loc_le / _ri, and the shared-name table would hang it under the item)
		const int numModels = d[kDObjNumModels];
		auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(d + kDObjModels);
		static uint8_t ours[kGesMaxBones];
		memset(ours, 0, sizeof(ours));
		if (ms && numModels > 0 && numModels <= 32 && FastReadable(ms, numModels * 8))
			for (int m = 0, start = 0; m < numModels; m++)
			{
				const uint8_t *xm = ms[m];
				if (!xm || !FastReadable(xm, 0x10))
					break;
				const int nb = xm[0x08];
				if (m == 0 || GesIsItemModel(xm))
					for (int b = start; b < start + nb && b < kGesMaxBones; b++)
						ours[b] = 1;
				start += nb;
			}
		int n = 0;
		for (int b = 0; b < numBones; b++)
			if (ours[b])
				for (int p = b, depth = 0; p >= 0 && depth < 64; p = parent[p], depth++)
					if (p == root)
					{
						bits[b >> 5] |= 0x80000000u >> (b & 31);
						n++;
						break;
					}
		if (g_ges.debug)
			Log("gestures: mask '%s' on DObj %p: bone %d and %d under it (of %d, %d model(s))", spec, dobj, root, n - 1, numBones, numModels);
		return n > 0;
	}
	const uint32_t *GesMask(void *dobj, const char *spec)
	{
		GesRun &r = g_gesRun;
		for (int i = 0; i < 8; i++)
			if (r.maskDobj[i] == dobj && !_stricmp(r.maskName[i], spec))
				return r.maskBits[i];
		const int i = r.maskNext;
		r.maskDobj[i] = nullptr;
		if (!GesBuildMask(dobj, spec, r.maskBits[i]))
			return nullptr;
		r.maskDobj[i] = dobj;
		strcpy_s(r.maskName[i], spec);
		r.maskNext = (i + 1) % 8;
		return r.maskBits[i];
	}

	void (*g_hostReleaseMap)(uint32_t id, uint32_t len);  // LibreOps3: gives a reference back
	// Replaces the info's anim->model bone map with one where only the mask's bones are driven. Returns the new map id.
	uint32_t GesMaskInfo(uint8_t *info, const uint32_t mask[12], const char *anim)
	{
		const uint32_t old = *reinterpret_cast<uint32_t *>(info + kGesInfoMap);
		uint8_t *sl = *At<uint8_t *>(kSLTable);
		if (!old || !sl)
			return 0;
		uint8_t *entry = sl + 28 * static_cast<size_t>(old);
		const uint8_t *text = entry + 4;
		const uint16_t count = FastReadable(text, 52) ? *reinterpret_cast<const uint16_t *>(text + 48) : 0;
		const size_t len = 2 * static_cast<size_t>(count) + 52;
		if (!count || count > 1024 || !FastReadable(text, len))
			return 0;
		uint8_t buf[2 * 1024 + 52];
		memcpy(buf, text, len);
		auto *bits = reinterpret_cast<uint32_t *>(buf);
		auto *map = reinterpret_cast<uint16_t *>(buf + 50);
		int kept = 0, dropped = 0;
		for (int i = 0; i < count; i++)
		{
			const uint16_t m = map[i];
			if (m == kGesNoBone)
				continue;
			if (!(m & 0x8000) && m < kGesMaxBones && (mask[m >> 5] & (0x80000000u >> (m & 31))))
			{
				kept++;
				continue;
			}
			if (!(m & 0x8000) && m < kGesMaxBones)
				bits[m >> 5] &= ~(0x80000000u >> (m & 31));
			map[i] = kGesNoBone;
			dropped++;
		}
		if (!kept)
		{
			Log("gestures: '%s' animates none of the mask's bones", anim);
			return 0;
		}
		const uint32_t id = reinterpret_cast<uint32_t (*)(const void *, uint32_t, uint32_t, uint32_t)>(g_base + kGesSLGetStringOfSize)(
		    buf, 0, static_cast<uint32_t>(len), kGesSLMapType);
		if (!id)
			return 0;
		*reinterpret_cast<uint32_t *>(info + kGesInfoMap) = id;
		if (g_hostReleaseMap)
			g_hostReleaseMap(old, static_cast<uint32_t>(len));
		else if (!(_InterlockedDecrement(reinterpret_cast<volatile long *>(entry)) << 16))  // release the old one as the info free does
			reinterpret_cast<void (*)(uint32_t, void *, uint64_t)>(g_base + kGesSLFree)(old, entry, len);
		if (g_ges.debug)
			Log("gestures: '%s': bone map %u -> %u (%d anim bone(s) kept, %d dropped)", anim, old, id, kept, dropped);
		return id;
	}

	bool GesRemask(GesSlot &s, uint8_t *info, void *dobj)
	{
		const char *spec = s.d.mask[0] ? s.d.mask : g_ges.mask;
		if (!_stricmp(spec, "none") || (*reinterpret_cast<uint32_t *>(info + kGesInfoMap) == s.maskId && s.maskDobj == dobj))
			return true;
		const uint32_t *mask = GesMask(dobj, spec);
		const uint32_t id = mask ? GesMaskInfo(info, mask, s.d.left) : 0;
		if (id)
			s.maskId = id, s.maskDobj = dobj;
		return id != 0;
	}

	// The engine's map rebuild (the ADS DObj swap): our leaves are masked again right after.
	using GesRebindFn = uint64_t (*)(void *, uint32_t);
	GesRebindFn g_gesOrigRebind;
	uint64_t GesRebindHook(void *dobj, uint32_t info)
	{
		const uint64_t r = g_gesOrigRebind(dobj, info);
		GesRun &run = g_gesRun;
		if (dobj && run.tree && *reinterpret_cast<uint8_t **>(dobj) == run.tree)
			for (int k = 0; k < g_ges.slots; k++)
				if (run.s[k].phase == kGesLive)
					if (uint8_t *i = GesInfo(run.tree, GesLeaf(k)))
					{
						run.s[k].maskId = 0;
						GesRemask(run.s[k], i, dobj);
					}
		return r;
	}

	// ---- the command side --------------------------------------------------------------------------------------------------
	const GesDef *GesFindDef(const char *name)
	{
		for (int i = 0; i < g_gesDefCount; i++)
			if (!_stricmp(g_gesDefs[i].name, name))
				return &g_gesDefs[i];
		return nullptr;
	}
	// A def from "<gesture|xanim> [k=v ...]". False when its xanim isn't loaded.
	bool GesParsePlay(char *rest, GesDef &d)
	{
		char *ctx = nullptr;
		char *name = strtok_s(rest, " \t", &ctx);
		if (!name)
			return false;
		if (const GesDef *def = GesFindDef(name))
			d = *def;
		else
		{
			d = GesDef();
			strncpy_s(d.name, name, _TRUNCATE);
			strncpy_s(d.left, name, _TRUNCATE);
		}
		for (char *t = strtok_s(nullptr, " \t", &ctx); t; t = strtok_s(nullptr, " \t", &ctx))
		{
			char *eq = strchr(t, '=');
			if (!eq)
				continue;
			*eq++ = 0;
			if (!GesOption(d, t, eq))
				Log("gestures: '%s': unknown option '%s'", d.name, t);
		}
		return true;
	}

	// The first of `mask`'s interrupting states the ps is in (0: none). BO3 weapon states: 1-5 raise / drop, 6-7 fire,
	// 8-9 rechamber, 12-20 reload, 21-33 melee, 37-46 / 106-112 offhand; pm_flags 0x20 sprinting; the ADS fraction.
	uint32_t GesStopHit(uint8_t *ps, uint32_t mask)
	{
		const int state = *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
		const uint32_t hit = (state >= 12 && state <= 20) ? kGesStopReload : (state >= 21 && state <= 33) ? kGesStopMelee
		                     : ((state >= 37 && state <= 46) || (state >= 106 && state <= 112)) ? kGesStopOffhand
		                     : (state == 6 || state == 7) ? kGesStopFire : (state == 8 || state == 9) ? kGesStopRechamber
		                     : (state >= 1 && state <= 5) ? kGesStopSwitch : 0u;
		if (hit & mask)
			return hit;
		if ((mask & kGesStopAds) && *reinterpret_cast<float *>(ps + kPsAdsFraction) > 0.01f)
			return kGesStopAds;
		if ((mask & kGesStopSprint) && (*reinterpret_cast<uint64_t *>(ps + 0x10) & 0x20))
			return kGesStopSprint;
		return 0;
	}
	const char *GesStopName(uint32_t f)
	{
		return f == kGesStopReload ? "reload" : f == kGesStopMelee ? "melee" : f == kGesStopOffhand ? "offhand" : f == kGesStopFire ? "fire"
		       : f == kGesStopAds ? "ads" : f == kGesStopSprint ? "sprint" : f == kGesStopSwitch ? "switch" : f == kGesStopRechamber ? "rechamber" : "?";
	}
	// How a gesture leaves for an interrupting state (MW GetGameplayStateBlendOutInfo): MW's per-state times (rechamber 35 ms,
	// melee 85 ms); a state in its blendTo: its own out; ADS: about an ADS-in time; anything else is cut.
	float GesStopBlend(const GesDef &d, uint32_t f)
	{
		if (d.blendTo & f)
			return d.out >= 0 ? d.out : g_ges.blend;
		if (d.priority == 5)  // MW GAMEPLAY_STATE_BLEND_OUT_LIST: slide + melee 0 ms, + reload 100 ms, + switch cut
			return f == kGesStopReload ? 0.1f : f == kGesStopRechamber ? 0.035f : f == kGesStopAds ? 0.2f : 0.0f;
		return f == kGesStopRechamber ? 0.035f : f == kGesStopMelee ? 0.085f : f == kGesStopAds ? 0.2f : 0.0f;
	}

	bool GesPlay(GesRun &r, const GesDef &d, uint8_t *ps);
	void GesStopAll(GesRun &r, float blend, const char *why)
	{
		r.queued = 0;
		bool any = false;
		for (int k = 0; k < g_ges.slots; k++)
		{
			GesSlot &s = r.s[k];
			if (s.phase == kGesFree || s.target <= 0)
				continue;
			s.target = 0;
			s.speed = blend > 0 ? 1.0f / blend : 1e6f;
			any = true;
		}
		if (any && g_ges.debug)
			Log("gestures: stop (%s, blend %.2f)", why, blend);
	}

	void GesCommand(GesRun &r, const char *text, uint8_t *ps)
	{
		char buf[256];
		strncpy_s(buf, text, _TRUNCATE);
		char *ctx = nullptr;
		for (char *cmd = strtok_s(buf, ";", &ctx); cmd; cmd = strtok_s(nullptr, ";", &ctx))
		{
			while (*cmd == ' ' || *cmd == '\t')
				cmd++;
			if (!*cmd)
				continue;
			char *rest = cmd + strcspn(cmd, " \t");
			if (*rest)
				*rest++ = 0;
			if (g_ges.debug)
				Log("gestures: command '%s %s'", cmd, rest);
			if (!_stricmp(cmd, "stop"))
			{
				const char *b = strstr(rest, "blend=");
				GesStopAll(r, b ? static_cast<float>(atof(b + 6)) : g_ges.blend, "stop command");
			}
			else if (!_stricmp(cmd, "play") || !_stricmp(cmd, "then"))
			{
				GesDef d;
				if (!GesParsePlay(rest, d))
					continue;
				const bool playing = r.cur >= 0 && r.s[r.cur].phase != kGesFree && r.s[r.cur].target > 0 && !r.s[r.cur].ended;
				if (!_stricmp(cmd, "then") && (playing || r.queued))
				{
					if (r.queued < kGesQueue)
						r.queue[r.queued++] = d;
					else
						Log("gestures: queue full, '%s' dropped", d.name);
				}
				else
				{
					r.queued = 0;
					GesPlay(r, d, ps);
				}
			}
			else
				Log("gestures: unknown command '%s' (play, then, stop)", cmd);
		}
	}

	// Starts d on a free slot (one whose leaf has no info), else on the weakest one (it is let go first: pending).
	// Starts d (false when it may not: MW's PlayGestureViewmodel rules). Not while a state of its stop list holds (unless
	// ignore_state), and not over a gesture of a lower priority number that is still playing (MW CheckPriority).
	// The fraction of the clip at the first note named `name` (each entry's name scr strings, by text), or -1.
	float GesNoteTime(const uint8_t *parts, const char *name)
	{
		if (!parts || !FastReadable(parts, 0xD0))
			return -1;
		const int count = parts[0xC8];
		const uint8_t *notes = *reinterpret_cast<const uint8_t *const *>(parts + 0xC0);
		if (!count || !notes || !FastReadable(notes, 16 * static_cast<size_t>(count)))
			return -1;
		for (int i = 0; i < count; i++)
			for (size_t field : {size_t(8), size_t(0), size_t(12)})
			{
				const char *t = GesSlText(*reinterpret_cast<const uint32_t *>(notes + 16 * i + field));
				if (t && FastReadable(t, 1) && !_stricmp(t, name))
				{
					const float time = *reinterpret_cast<const float *>(notes + 16 * i + 4);
					return time < 0 ? 0.0f : time > 1 ? 1.0f : time;
				}
			}
		return -1;
	}

	// The clip's notetracks (debug): {+0 scr, +4 time, +8 scr name, +0xC scr} at parts+0xC0, count at +0xC8.
	void GesLogNotes(const char *what, const uint8_t *parts)
	{
		if (!parts || !FastReadable(parts, 0xD0))
			return;
		const int count = parts[0xC8];
		const uint8_t *notes = *reinterpret_cast<const uint8_t *const *>(parts + 0xC0);
		char line[1024];
		int n = snprintf(line, sizeof(line), "gestures:   '%s' notes (%d):", what, count);
		if (count && notes && FastReadable(notes, 16 * static_cast<size_t>(count)))
			for (int i = 0; i < count && n < static_cast<int>(sizeof(line)) - 80; i++)
			{
				const char *a = GesSlText(*reinterpret_cast<const uint32_t *>(notes + 16 * i + 8));
				const char *b = GesSlText(*reinterpret_cast<const uint32_t *>(notes + 16 * i));
				n += snprintf(line + n, sizeof(line) - n, " %.3f %s%s%s", *reinterpret_cast<const float *>(notes + 16 * i + 4),
				              a && FastReadable(a, 1) ? a : "?", b && FastReadable(b, 1) && (!a || strcmp(a, b)) ? "/" : "",
				              b && FastReadable(b, 1) && (!a || strcmp(a, b)) ? b : "");
			}
		Log("%s", line);
	}

	bool GesPlay(GesRun &r, const GesDef &d, uint8_t *ps)
	{
		if (!d.ignoreState)
			if (const uint32_t f = GesStopHit(ps, d.stop == 0xFFFFFFFF ? g_ges.stop : d.stop))
			{
				if (g_ges.debug)
					Log("gestures: '%s' refused: %s", d.name, GesStopName(f));
				return false;
			}
		if (r.cur >= 0)
		{
			const GesSlot &c = r.s[r.cur];
			const bool interruptible = c.interrupt >= 0 && c.t >= c.interrupt;  // MW: past its interruptible note
			if (c.phase != kGesFree && c.target > 0 && !c.ended && !interruptible && d.priority > c.d.priority)
			{
				if (g_ges.debug)
					Log("gestures: '%s' (priority %d) refused: '%s' (priority %d) plays", d.name, d.priority, c.d.name, c.d.priority);
				return false;
			}
		}
		const uint8_t *parts = IntFindParts(d.left);
		if (!parts || GesFreq(parts) <= 0)
		{
			Log("gestures: '%s': xanim '%s' isn't loaded (it must be in the map's zone)", d.name, d.left);
			return false;
		}
		const uint8_t *rh = nullptr;
		if (g_ges.rhand && _stricmp(d.rhand, "none"))
		{
			char name[112];
			snprintf(name, sizeof(name), "%s", d.rhand[0] ? d.rhand : d.left);
			if (!d.rhand[0])
				strncat_s(name, "_rhand", _TRUNCATE);
			rh = IntFindParts(name);
			if (rh && GesFreq(rh) <= 0)
				rh = nullptr;
			if (!rh && d.rhand[0])
				Log("gestures: '%s': rhand '%s' isn't loaded; no right-hand additive", d.name, name);
		}
		int k = -1;
		for (int i = 0; i < g_ges.slots && k < 0; i++)
			if (r.s[i].phase == kGesFree && !GesInfo(r.tree, GesLeaf(i)) && !GesInfo(r.tree, GesRhLeaf(i)))
				k = i;
		if (k < 0)
		{
			float least = 1e9f;
			for (int i = 0; i < g_ges.slots; i++)
				if (r.s[i].w < least)
					least = r.s[i].w, k = i;
		}
		// MW's gesture notes: the blend in ends at gesture_blend_in (when the gesture gives no blend of its own), the fade out
		// runs gesture_blend_out_start .. _end (when it gives no out), and past interruptible anything may replace it
		const float len = 1.0f / GesFreq(parts) / (d.rate > 0 ? d.rate : 1.0f);
		const float noteIn = GesNoteTime(parts, "gesture_blend_in");
		// whatever played fades out over the new one's blend in
		const float blend = d.blend >= 0 ? d.blend : noteIn >= 0 ? noteIn * len : d.blendFallback >= 0 ? d.blendFallback : g_ges.blend;
		for (int i = 0; i < g_ges.slots; i++)
			if (i != k && r.s[i].phase != kGesFree)
			{
				r.s[i].target = 0;
				r.s[i].speed = blend > 0 ? 1.0f / blend : 1e6f;
			}
		GesSlot &s = r.s[k];
		const bool pending = s.phase != kGesFree || GesInfo(r.tree, GesLeaf(k)) || GesInfo(r.tree, GesRhLeaf(k));
		s = GesSlot();
		s.d = d;
		s.parts = parts, s.rhParts = rh;
		s.outStart = d.end == kGesEndOut && d.out < 0 ? GesNoteTime(parts, "gesture_blend_out_start") : -1.0f;
		s.outEnd = s.outStart >= 0 ? GesNoteTime(parts, "gesture_blend_out_end") : -1.0f;
		s.interrupt = GesNoteTime(parts, "interruptible");
		s.target = 1;
		s.speed = blend > 0 ? 1.0f / blend : 1e6f;
		s.serial = ++r.serial;
		s.phase = kGesPending;  // its parts go in on this frame's slot pass, once the leaf has no info
		r.cur = k;
		if (g_ges.debug)
			Log("gestures: #%u '%s' (%s, %.2f s) on slot %d%s: blend %.2f rate %.2f end %s mask %s rhand %s", s.serial, d.name, d.left,
			    1.0f / GesFreq(parts), k, pending ? " (its leaf is let go first)" : "", blend, d.rate,
			    d.end == kGesEndHold ? "hold" : d.end == kGesEndLoop ? "loop" : "out", d.mask[0] ? d.mask : g_ges.mask,
			    rh ? VnPartsName(rh) : "-");
		if (g_ges.debug)
		{
			GesLogNotes(d.left, parts);
			if (noteIn >= 0 || s.outStart >= 0 || s.interrupt >= 0)
				Log("gestures:   #%u from its notes: blend in %s, fade out %.2f..%.2f, interruptible %.2f", s.serial,
				    d.blend >= 0 ? "(its own)" : noteIn >= 0 ? "gesture_blend_in" : "(default)", s.outStart,
				    s.outEnd >= 0 ? s.outEnd : s.outStart >= 0 ? 1.0f : -1.0f, s.interrupt);
		}
		return true;
	}

	// ---- the tree side ---------------------------------------------------------------------------------------------------
	// Hub (node 168 over our leaves) and the rhand root (over our rh leaves). Leaves start out holding the gun's idle (any
	// valid parts: they are at weight 0 until a gesture puts its own in).
	bool GesBind(GesRun &r, void *tree, uint8_t *xa)
	{
		const uint32_t H = g_ges.hub, L0 = GesLeaf(0), K = static_cast<uint32_t>(g_ges.slots);
		const uint8_t *idle = reinterpret_cast<const uint8_t *>(VnU64(xa, 1, 0x10));
		if (!VnPartsName(idle))
			return false;
		if (!VnHubIs(xa, H, L0, K))
		{
			if (VnU16(xa, H, 0x02) != 0 || GesInfo(tree, H))
				return false;
			for (uint32_t k = 0; k < K; k++)
				if (GesInfo(tree, L0 + k))
					return false;
			for (uint32_t k = 0; k < K; k++)
				VnMakeLeaf(xa, L0 + k, H, nullptr, idle);
			VnMakeHub(xa, H, L0, K);
			for (int k = 0; k < g_ges.slots; k++)
				if (r.s[k].phase == kGesLive)
					r.s[k].phase = kGesPending;  // a rebuilt tree: the parts go back in
			if (g_ges.debug)
				Log("gestures: node %u is a hub over %u..%u", H, L0, L0 + K - 1);
		}
		const uint32_t R = GesRhRoot(), RL0 = GesRhLeaf(0);
		const bool rootOk = VnU16(xa, R, 0x02) == K && (VnU16(xa, R, 0x10) & 0x10) && VnU16(xa, R, 0x12) == RL0 && VnU16(xa, R, 0x08) == 0;
		if (!rootOk || VnU16(xa, 0, 0x02) != VnRootKids())
		{
			if (!VnBindRootKids(xa) || GesInfo(tree, R))
				return true;  // the left arm works without it
			for (uint32_t k = 0; k < K; k++)
				if (GesInfo(tree, RL0 + k))
					return true;
			for (uint32_t k = 0; k < K; k++)
				VnMakeLeaf(xa, RL0 + k, R, nullptr, idle);
			uint8_t *e = VnEntry(xa, R);
			*reinterpret_cast<uint32_t *>(e + 0x00) = K << 16;
			*reinterpret_cast<uint64_t *>(e + 0x08) = 0;
			*reinterpret_cast<uint64_t *>(e + 0x10) = 0x10ull | static_cast<uint64_t>(RL0) << 16;
			if (g_ges.debug)
				Log("gestures: rhand additive root %u (child of 0) over %u..%u", R, RL0, RL0 + K - 1);
		}
		return true;
	}

	float GesBaseWeight(void *tree)
	{
		float s = 0;
		for (uint32_t n = 1; n < 176; n++)
		{
			if (n == g_ges.hub)
				continue;
			if (const uint8_t *i = GesInfo(tree, n))
				s += *reinterpret_cast<const float *>(i + 0x20);
		}
		return s;
	}

	void GesturesVmFrame(uint8_t *ps, uint8_t *vm, double now);
	struct GesRun;
	void GesSlideFrame(GesRun &r, uint8_t *ps, int variant);
	void GesHubTestFrame(void *dobj, void *tree, uint8_t *xa, double now);

	void GesturesVmFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		if (!g_gesInstalled)
			return;
		GesRun &r = g_gesRun;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		uint8_t *xa = VnGrownXa(tree);
		if (!xa)
			return;
		if (g_ges.hubTest[0])
		{
			GesHubTestFrame(dobj, tree, xa, now);
			return;
		}
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		float dt = r.last < 0 ? 0.0f : static_cast<float>(now - r.last);
		dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
		r.last = now;
		if (variant != r.variant || reinterpret_cast<uint8_t *>(tree) != r.tree || xa != r.xa)
		{
			// another gun or tree: whatever played is gone with the old tree
			bool any = false;
			for (int k = 0; k < g_ges.slots; k++)
				any |= r.s[k].phase != kGesFree;
			if (any && g_ges.debug)
				Log("gestures: weapon / tree changed (variant %d -> %d): gestures dropped", r.variant, variant);
			for (GesSlot &s : r.s)
				s = GesSlot();
			r.cur = -1, r.queued = 0;
			r.variant = variant, r.tree = reinterpret_cast<uint8_t *>(tree), r.xa = xa;
			r.refused = variant && Engine().isDualWield(weapon);
		}
		r.dobj = dobj;
		if (g_ges.test[0] && !r.testDone && r.testAt < 0)
			r.testAt = now + 1.0;
		else if (g_ges.test[0] && !r.testDone && now >= r.testAt)
		{
			r.testDone = true;
			Log("gestures: gestures_test: '%s'", g_ges.test);
			GesturesEnqueue(g_ges.test);
		}
		GesSlideFrame(r, ps, variant);
		char cmd[256];
		while (GesDequeue(cmd, sizeof(cmd)))
		{
			if (!variant || r.refused)
			{
				Log("gestures: '%s' ignored: %s", cmd, !variant ? "no weapon" : "a dual-wield gun plays its left gun on the gesture hub");
				continue;
			}
			GesCommand(r, cmd, ps);
		}
		bool any = false;
		for (int k = 0; k < g_ges.slots; k++)
			any |= r.s[k].phase != kGesFree;
		if (!any)
		{
			if (GesInfo(tree, g_ges.hub))
				Engine().setGoal(dobj, g_ges.hub, 0.0f, 0.0f, 1.0f, 0, 0, 0);
			if (GesInfo(tree, GesRhRoot()))
				Engine().setGoal(dobj, GesRhRoot(), 0.0f, 0.0f, 1.0f, 0, 0, 0);
			return;
		}
		if (!GesBind(r, tree, xa))
			return;
		// stand-down rules: the current gesture's stop flags
		if (r.cur >= 0 && r.s[r.cur].target > 0)
		{
			const GesSlot &c = r.s[r.cur];
			const uint32_t stop = c.d.ignoreState ? 0u : c.d.stop == 0xFFFFFFFF ? g_ges.stop : c.d.stop;
			if (const uint32_t f = GesStopHit(ps, stop))
				GesStopAll(r, GesStopBlend(c.d, f), GesStopName(f));
		}
		// advance
		for (int k = 0; k < g_ges.slots; k++)
		{
			GesSlot &s = r.s[k];
			if (s.phase != kGesLive)
				continue;
			const float step = s.speed * dt;
			s.w = s.w < s.target ? (s.w + step > s.target ? s.target : s.w + step) : (s.w - step < s.target ? s.target : s.w - step);
			s.t += dt * s.d.rate * GesFreq(s.parts);
			if (s.outStart >= 0 && !s.outBegun && s.t >= s.outStart && s.target > 0)
			{
				// MW: the fade out runs from gesture_blend_out_start to _end (the clip's end without one); a gesture queued
				// behind this one starts now, as the arm leaves
				s.outBegun = true;
				const float span = ((s.outEnd > s.outStart ? s.outEnd : 1.0f) - s.outStart) / (GesFreq(s.parts) * (s.d.rate > 0 ? s.d.rate : 1.0f));
				if (g_ges.debug)
					Log("gestures: #%u '%s' fades out from its notes over %.2f s", s.serial, s.d.name, span);
				if (k == r.cur && r.queued)
				{
					const GesDef next = r.queue[0];
					memmove(r.queue, r.queue + 1, sizeof(GesDef) * --r.queued);
					GesPlay(r, next, ps);
				}
				else
				{
					s.target = 0;
					s.speed = span > 0 ? 1.0f / span : 1e6f;
				}
			}
			if (s.t >= 1.0f)
			{
				if (s.d.end == kGesEndLoop)
					s.t -= floorf(s.t);
				else
				{
					s.t = 1.0f;
					if (!s.ended)
					{
						s.ended = true;
						if (g_ges.debug)
							Log("gestures: #%u '%s' reached its end (%s)%s", s.serial, s.d.name, s.d.end == kGesEndHold ? "hold" : "out",
							    k == r.cur && r.queued ? "; the next from the queue" : "");
						if (k == r.cur && r.queued)
						{
							const GesDef next = r.queue[0];
							memmove(r.queue, r.queue + 1, sizeof(GesDef) * --r.queued);
							GesPlay(r, next, ps);
						}
						else if (s.d.end == kGesEndOut)
						{
							const float out = s.d.out >= 0 ? s.d.out : g_ges.blend;
							s.target = 0;
							s.speed = out > 0 ? 1.0f / out : 1e6f;
						}
					}
				}
			}
			if (s.target <= 0 && s.w <= 0)
			{
				if (g_ges.debug)
					Log("gestures: #%u '%s' out", s.serial, s.d.name);
				s = GesSlot();  // free: its leaf goes to weight 0 below and the info is let go
				if (r.cur == k)
					r.cur = -1;
			}
		}
		// weights
		float share = 0;
		for (int k = 0; k < g_ges.slots; k++)
			if (r.s[k].phase == kGesLive)
				share += r.s[k].w;
		const float F = share > 0.999f ? 0.999f : share;
		const float S = GesBaseWeight(tree);
		const float hubW = F <= 0 ? 0.0f : (S > 0.001f ? S : 1.0f) * F / (1.0f - F);
		auto setGoal = Engine().setGoal;
		setGoal(dobj, g_ges.hub, hubW < 0.001f ? 0.0f : hubW, 0.0f, 1.0f, 0, 0, 0);
		float rhCover = 0;
		for (int k = 0; k < g_ges.slots; k++)
		{
			GesSlot &s = r.s[k];
			const uint32_t L = GesLeaf(k), RL = GesRhLeaf(k);
			if (s.phase == kGesPending)
			{
				if (GesInfo(tree, L) || GesInfo(tree, RL))
				{
					setGoal(dobj, L, 0.0f, 0.0f, 0.0f, 0, 0, 0);  // let the old info go; the parts go in next frame
					setGoal(dobj, RL, 0.0f, 0.0f, 0.0f, 0, 0, 0);
					continue;
				}
				VnMakeLeaf(xa, L, g_ges.hub, nullptr, s.parts);
				if (s.rhParts)
					VnMakeLeaf(xa, RL, GesRhRoot(), nullptr, s.rhParts);
				s.phase = kGesLive;
			}
			if (s.phase != kGesLive)
			{
				if (GesInfo(tree, L))
					setGoal(dobj, L, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				if (GesInfo(tree, RL))
					setGoal(dobj, RL, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				continue;
			}
			float lw = share > 0 ? s.w / share : 0.0f;
			lw = lw < 0.0011f ? 0.0011f : lw;  // under 0.001 the engine frees the info (and our bone map)
			// The leaf runs at the gesture's own rate, so XAnim's own time update moves it on and fires the clip's notes it
			// passes (sound notes play as on the gun's anims). Each frame it starts from where XAnim stopped (its +0x10)
			// rather than from our time, so the ranges never overlap and a note fires once even when the two clocks differ
			// (a paused game clock, a timescale): when XAnim is ahead of our timeline the leaf waits at rate 0, and a start,
			// a loop wrap or a big gap puts it back on our time. Held or ended: rate 0, nothing more fires.
			float start = s.t < 0.9999f ? s.t : 0.9999f;
			bool running = !s.ended && s.t < 0.9999f;
			if (const uint8_t *pre = GesInfo(tree, L); pre && running && s.written >= 0 && s.t >= s.written)
			{
				const float reached = *reinterpret_cast<const float *>(pre + 0x10);
				if (reached >= s.written && reached <= s.t + 0.25f)
				{
					start = reached < 0.9999f ? reached : 0.9999f;
					running = reached < s.t;  // XAnim ahead of us (or level): wait
				}
			}
			s.written = start;
			setGoal(dobj, L, lw, 0.0f, running ? s.d.rate : 0.0f, 0, 0, 0);
			uint8_t *info = GesInfo(tree, L);
			if (!info || *reinterpret_cast<const uint8_t *const *>(info + kGesInfoParts) != s.parts)
			{
				Log("gestures: #%u '%s': its leaf %u holds other parts; dropped", s.serial, s.d.name, L);
				setGoal(dobj, L, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				s = GesSlot();
				continue;
			}
			if (!GesRemask(s, info, dobj))
			{
				setGoal(dobj, L, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				s = GesSlot();
				continue;
			}
			LocoSetTime(dobj, L, start);
			if (s.rhParts)
			{
				setGoal(dobj, RL, lw, 0.0f, 0.0f, 0, 0, 0);
				const uint8_t *ri = GesInfo(tree, RL);
				if (ri && *reinterpret_cast<const uint8_t *const *>(ri + kGesInfoParts) == s.rhParts)
				{
					LocoSetTime(dobj, RL, s.t < 0.9999f ? s.t : 0.9999f);
					rhCover += s.w;
				}
			}
			else if (GesInfo(tree, RL))
				setGoal(dobj, RL, 0.0f, 0.0f, 0.0f, 0, 0, 0);
		}
		// The rhand dip is a hip motion: it goes with the ADS fraction (gestures_rhand_ads=1 keeps it at ADS too).
		const float ads = Clamp01(*reinterpret_cast<float *>(ps + kPsAdsFraction));
		const float rootW = (rhCover > 1 ? 1.0f : rhCover) * g_ges.rhWeight * (g_ges.rhAds ? 1.0f : 1.0f - ads);
		setGoal(dobj, GesRhRoot(), rootW < 0.001f ? 0.0f : rootW, 0.0f, 1.0f, 0, 0, 0);
		if (g_ges.debug && now >= r.nextTrace)
		{
			r.nextTrace = now + 0.5;
			char line[512];
			int len = 0;
			for (int k = 0; k < g_ges.slots; k++)
				len += snprintf(line + len, sizeof(line) - len, " | %d %s #%u w%.2f->%.0f t%.3f", k,
				                r.s[k].phase == kGesFree ? "-" : r.s[k].phase == kGesPending ? "pending" : r.s[k].d.name, r.s[k].serial,
				                r.s[k].w, r.s[k].target, r.s[k].t);
			Log("gestures: trace S %.2f F %.3f hub %.2f rh %.2f queue %d%s", S, F, hubW, rootW, r.queued, line);
		}
	}

	// gestures_hubtest=<xanim>[,<coverage>]: the layering check (one clip held on slot 0's leaf, unmasked).
	void GesHubTestFrame(void *dobj, void *tree, uint8_t *xa, double now)
	{
		const uint32_t H = g_ges.hub, L = GesLeaf(0);
		static bool s_logged;
		if (!VnHubIs(xa, H, L, 1) && !VnHubIs(xa, H, L, static_cast<uint32_t>(g_ges.slots)))
		{
			if (GesInfo(tree, H) || GesInfo(tree, L) || VnU16(xa, H, 0x02) != 0 || !VnMakeLeaf(xa, L, H, g_ges.hubTest))
				return;
			VnMakeHub(xa, H, L, 1);
			if (!s_logged)
				Log("gestures: hubtest: node %u is a blend hub over leaf %u '%s' (coverage %.3f)", H, L, g_ges.hubTest, g_ges.hubTestCoverage);
			s_logged = true;
		}
		const float F = g_ges.hubTestCoverage > 0.999f ? 0.999f : g_ges.hubTestCoverage;
		const float S = GesBaseWeight(tree);
		Engine().setGoal(dobj, H, S * F / (1.0f - F), 0.0f, 1.0f, 0, 0, 0);
		Engine().setGoal(dobj, L, 1.0f, 0.0f, 0.0f, 0, 0, 0);
		const float freq = NodeFrequency(dobj, L);
		if (freq > 0)
			LocoSetTime(dobj, L, static_cast<float>(fmod(now * freq * 0.5, 1.0)) * 0.999f);
	}

	// ---- offhand gestures (grenades) -------------------------------------------------------------------------------------
	// MW2019 throws a grenade with the gun kept in the right hand (PM_OffhandThrow_HandleNonAnimated: the gun stays READY and
	// idles, the left hand plays pull -> cook -> throw gestures, the grenade model rides on tag_accessory_left). BO3's
	// offhand puts the gun away instead: 4 quick drop (150 ms) -> 37 / 38 prepare (400) -> 42 hold (the button) -> 39 throw
	// (370; the grenade leaves at ps+0x58 = 190) -> 43 end -> 46 -> 0 (the held weapon none from prepare) -> 1 quick raise
	// (500) -> 0. The gameplay stays BO3's (the server and the client prediction run the stock offhand); only the viewmodel
	// is shown MW's: right before CG_UpdateViewWeaponAnim the predicted ps reads READY with the gun and its last idle anim
	// (put back at the very end of the viewmodel hook), BG_GetViewmodelWeapon returns the gun to non-BG callers of that ps
	// (the viewmodel's models are set up from it outside that call), and the left arm plays the clips, fitted to the
	// states' timers (the throw's release note on the server's release). The session runs from the drop through the quick
	// raise, so the gun never dips; any other state (a switch, death, last stand ...) ends it at once.
	// gesture_offhand=<offhand weapon>,pull=<xanim>,cook=<xanim>,throw=<xanim>[,cancel=<xanim>][,model=<xmodel>]
	//                 [,tag=<tag>][,release=<0..1>]   (the weapon name matches with or without _zm)
	struct GesOffhand
	{
		char weapon[64] = {}, pull[96] = {}, cook[96] = {}, thr[96] = {}, cancel[96] = {}, model[96] = {}, tag[64] = {};
		float release = -1;  // the throw clip's release fraction (< 0: its release-like notetrack, else 0.35)
	};
	GesOffhand g_gesOff[16];
	int g_gesOffCount;

	bool GesParseOffhand(const char *v)
	{
		char f[10][96] = {};
		const int n = SlotSplit(v, f, 10);
		if (n < 2 || !f[0][0] || g_gesOffCount >= 16)
			return false;
		GesOffhand o;
		strcpy_s(o.weapon, f[0]);
		for (int i = 1; i < n; i++)
		{
			char *e = strchr(f[i], '=');
			if (!e)
				return false;
			*e++ = 0;
			if (!_stricmp(f[i], "pull"))
				strcpy_s(o.pull, e);
			else if (!_stricmp(f[i], "cook"))
				strcpy_s(o.cook, e);
			else if (!_stricmp(f[i], "throw"))
				strcpy_s(o.thr, e);
			else if (!_stricmp(f[i], "cancel"))
				strcpy_s(o.cancel, e);
			else if (!_stricmp(f[i], "model"))
				strcpy_s(o.model, e);
			else if (!_stricmp(f[i], "tag"))
				strcpy_s(o.tag, e);
			else if (!_stricmp(f[i], "release"))
				o.release = static_cast<float>(atof(e));
			else
				return false;
		}
		if (!o.thr[0])
			return false;
		g_gesOff[g_gesOffCount++] = o;
		g_ges.enable = true;
		GesNeedNodes();
		return true;
	}

	const GesOffhand *GesOffhandFor(uint64_t offhand)
	{
		const uint8_t *v = (offhand & 0x1FF) ? At<uint8_t *>(kWeaponVariants)[offhand & 0x1FF] : nullptr;
		const char *name = v && FastReadable(v, 8) ? *reinterpret_cast<const char *const *>(v) : nullptr;
		if (!name || !FastReadable(name, 1))
			return nullptr;
		for (int i = 0; i < g_gesOffCount; i++)
		{
			const size_t n = strlen(g_gesOff[i].weapon);
			if (!_strnicmp(name, g_gesOff[i].weapon, n) && (!name[n] || !_stricmp(name + n, "_zm")))
				return &g_gesOff[i];
		}
		return nullptr;
	}

	constexpr size_t kGesPsWeapTime = 0x54, kGesPsDelay = 0x58, kGesPsWeapAnim = 0x64, kGesPsOffhand = 0x298, kGesPsFlags = 0x18;
	constexpr uint32_t kGesPsfOffhandDrop = 0x20000;
	struct GesOffRun
	{
		const GesOffhand *cfg = nullptr;   // non-null: a session is on
		uint64_t gun = 0;                  // the held weapon at the start (ps+0x2C0 is none from prepare until the raise)
		uint16_t idleAnim = 0;             // the ps anim the gun last idled on (shown while the session is on)
		bool haveIdle = false, thrown = false, sawRaise = false;
		int lastState = -1;
		double startedAt = 0, releaseAt = 0;
		// what the ps held before we wrote it (put back at the end of the viewmodel hook)
		bool swapped = false;
		int32_t realState = 0;
		uint16_t realAnim = 0;
		uint64_t realWeapon = 0;
		uint8_t *ps = nullptr, *vm = nullptr;
	} g_gesOffRun;

	bool GesOffAllowed(int state) { return state == 0 || state == 1 || state == 4 || (state >= 37 && state <= 46) || (state >= 106 && state <= 112); }

	// The release fraction of a throw clip: its first release-like notetrack.
	float GesReleaseNote(const uint8_t *parts)
	{
		if (!parts || !FastReadable(parts, 0xD0))
			return -1;
		const int count = parts[0xC8];
		const uint8_t *notes = *reinterpret_cast<const uint8_t *const *>(parts + 0xC0);
		if (!count || !notes || !FastReadable(notes, 16 * static_cast<size_t>(count)))
			return -1;
		static const char *const kNames[] = {"release", "grenade_throw", "fire", "throw", "detach"};
		for (const char *want : kNames)
			for (int i = 0; i < count; i++)
				for (size_t field : {size_t(8), size_t(0), size_t(12)})
				{
					const char *t = GesSlText(*reinterpret_cast<const uint32_t *>(notes + 16 * i + field));
					const float time = *reinterpret_cast<const float *>(notes + 16 * i + 4);
					if (t && FastReadable(t, 1) && strstr(t, want) && time > 0 && time < 1)
						return time;
				}
		return -1;
	}

	// Plays one of the session's clips at offhand priority (no state rules), at a rate that puts `fitAt` (a fraction of the
	// clip; 1 = its end) `fitMs` from now (0: its own rate).
	void GesOffPlay(const char *xanim, int end, float blend, float fitAt, int fitMs)
	{
		if (!xanim[0])
			return;
		GesDef d;
		strncpy_s(d.name, xanim, _TRUNCATE);
		strncpy_s(d.left, xanim, _TRUNCATE);
		d.end = end, d.blend = blend, d.priority = 1, d.ignoreState = true, d.stop = 0;
		const uint8_t *parts = IntFindParts(xanim);
		const float len = GesFreq(parts) > 0 ? 1.0f / GesFreq(parts) : 0.0f;
		if (len > 0 && fitMs > 10 && fitAt > 0)
		{
			d.rate = fitAt * len / (fitMs / 1000.0f);
			d.rate = d.rate < 0.25f ? 0.25f : d.rate > 4.0f ? 4.0f : d.rate;
		}
		GesRun &r = g_gesRun;
		// MW's PRIORITY_BLEND_OUT_LIST: a slide gesture (priority 5) gives way to a thrown offhand over 100 ms
		if (r.cur >= 0 && r.s[r.cur].phase != kGesFree && r.s[r.cur].target > 0 && r.s[r.cur].d.priority == 5)
			d.blend = 0.1f;
		r.queued = 0;
		GesPlay(r, d, g_gesOffRun.ps);
	}

	void GesOffEnd(GesOffRun &g, const char *why, bool abort)
	{
		if (g_ges.debug)
			Log("gestures: offhand '%s' %s (%s)", g.cfg ? g.cfg->weapon : "?", abort ? "aborted" : "done", why);
		if (abort)
		{
			if (!g.thrown && g.cfg && g.cfg->cancel[0])
				GesOffPlay(g.cfg->cancel, kGesEndOut, 0.1f, 0, 0);
			else
				GesStopAll(g_gesRun, 0.1f, "offhand aborted");
		}
		g.cfg = nullptr;
		g.thrown = g.sawRaise = false;
		g.releaseAt = 0;
	}

	// Right before CG_UpdateViewWeaponAnim (after inspect), local client 0.
	void GesOffBefore(uint8_t *ps, uint8_t *vm, int lc)
	{
		GesOffRun &g = g_gesOffRun;
		g.swapped = false;
		if (lc != 0 || !ps || !vm || !g_gesOffCount)
			return;
		g.ps = ps, g.vm = vm;
		const int state = *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
		uint16_t &anim = *reinterpret_cast<uint16_t *>(ps + kGesPsWeapAnim);
		const uint64_t held = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const double now = GameNow();
		if (!g.cfg)
		{
			if (state == 0 && (held & 0x1FF))
				g.idleAnim = anim, g.gun = held, g.haveIdle = true;
			// State 4 is also a weapon switch's drop: an offhand's quick drop sets bit 0x20000 of the dword at ps+0x18 (traced over
			// quick and held throws and switches; it is clear on every switch)
			const bool quickDrop = state == 4 && (*reinterpret_cast<uint32_t *>(ps + kGesPsFlags) & kGesPsfOffhandDrop);
			const bool begins = quickDrop || state == 37 || state == 38;
			void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
			void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
			if (!begins || !g.haveIdle || !(g.gun & 0x1FF) || Engine().isDualWield(g.gun) || !VnGrownXa(tree))
				return;
			const GesOffhand *c = GesOffhandFor(*reinterpret_cast<uint64_t *>(ps + kGesPsOffhand));
			if (!c)
				return;
			g.cfg = c, g.lastState = -1, g.thrown = g.sawRaise = false, g.startedAt = now, g.releaseAt = 0;
			// MW's PM_Weapon_ReturnMainWeaponToIdleForGesture: the gun goes to idle. BO3's offhand cancels a reload /
			// rechamber in progress, but shown READY the engine's idle path waits for the current anim to finish (it checks
			// that node's time), so a reload would play on under the throw: its node is marked finished, as inspect does.
			const int playing = *reinterpret_cast<int32_t *>(vm + kVmRightAnim);
			if (playing > 1 && playing != 3 && playing < 197 && GesInfo(tree, static_cast<uint32_t>(playing)))
				SetNodeTime(dobj, static_cast<uint32_t>(playing), 1.0f);
			if (g_ges.debug)
				Log("gestures: offhand '%s' (state %d): the gun stays in the right hand%s", c->weapon, state,
				    playing > 1 && playing != 3 ? " (its anim in progress finished: back to idle)" : "");
		}
		const GesOffhand &c = *g.cfg;
		if (g_ges.debug && state != g.lastState)
			Log("gestures: offhand state %d -> %d (timer %d, delay %d, held %d, offhand flag %d)", g.lastState, state,
			    *reinterpret_cast<int32_t *>(ps + kGesPsWeapTime), *reinterpret_cast<int32_t *>(ps + kGesPsDelay), static_cast<int>(held & 0x1FF),
			    ps[0x18] & 2);
		// Ends: the gun is back and ready after the raise (or after the throw if the engine skipped it); any state outside
		// the offhand's own, or another weapon in hand, aborts.
		const bool gunBack = (held & 0x1FF) == (g.gun & 0x1FF);
		if (!GesOffAllowed(state) || ((held & 0x1FF) && !gunBack))
		{
			GesOffEnd(g, !GesOffAllowed(state) ? "another state" : "another weapon", true);
			g.lastState = state;
			return;
		}
		if (state == 1 && g.thrown)
			g.sawRaise = true;
		if (state == 0 && gunBack && g.lastState != 46 && (g.sawRaise || (g.thrown && g.lastState == 0)))
		{
			GesOffEnd(g, "back to ready", false);
			g.lastState = state;
			return;
		}
		if (state == 0 && gunBack && !g.thrown && g.lastState != -1 && g.lastState != 4 && now - g.startedAt > 0.2)
		{
			GesOffEnd(g, "ready without a throw", true);
			g.lastState = state;
			return;
		}
		if (state != g.lastState)
		{
			const int timer = *reinterpret_cast<int32_t *>(ps + kGesPsWeapTime);
			if (state == 4)
				GesOffPlay(c.pull, kGesEndHold, 0.12f, 0, 0);
			else if (state == 37 || state == 38)
			{
				GesRun &r = g_gesRun;
				if (g.lastState == 4 && r.cur >= 0 && r.s[r.cur].phase != kGesFree && !_stricmp(r.s[r.cur].d.left, c.pull))
				{
					// the rest of the pull ends with prepare
					GesSlot &s = r.s[r.cur];
					const float left = GesFreq(s.parts) > 0 ? (1.0f - s.t) / GesFreq(s.parts) : 0.0f;
					if (left > 0 && timer > 10)
						s.d.rate = left / (timer / 1000.0f);
				}
				else
					GesOffPlay(c.pull, kGesEndHold, 0.12f, 1.0f, timer);
			}
			else if (state == 42)
				GesOffPlay(c.cook[0] ? c.cook : c.pull, c.cook[0] ? kGesEndLoop : kGesEndHold, 0.15f, 0, 0);
			else if (state == 39 && !g.thrown)
			{
				g.thrown = true;
				const uint8_t *parts = IntFindParts(c.thr);
				float rel = c.release >= 0 ? c.release : GesReleaseNote(parts);
				if (rel < 0)
					rel = 0.35f;
				const int delay = *reinterpret_cast<int32_t *>(ps + kGesPsDelay);
				g.releaseAt = now + delay / 1000.0;
				GesOffPlay(c.thr, kGesEndOut, 0.08f, rel, delay);
				if (g_ges.debug)
					Log("gestures: offhand throw: release at %.2f of '%s', %d ms from now", rel, c.thr, delay);
			}
			g.lastState = state;
		}
		// the viewmodel sees the gun idle and held
		g.realState = state, g.realAnim = anim, g.realWeapon = held, g.swapped = true;
		*reinterpret_cast<int32_t *>(ps + kPsWeaponState) = 0;
		*reinterpret_cast<uint64_t *>(ps + kPsWeapon) = g.gun;
		anim = g.idleAnim;
	}

	void GesItemsFrame(uint8_t *vm, double now);  // below

	// The very end of the viewmodel hook: the items' visibility (after every layer that writes hide bits), then the real
	// state back for the rest of the frame.
	void GesOffAfter(uint8_t *ps)
	{
		GesOffRun &g = g_gesOffRun;
		if (g.vm)
			GesItemsFrame(g.vm, GameNow());
		if (!g.swapped || ps != g.ps)
			return;
		*reinterpret_cast<int32_t *>(ps + kPsWeaponState) = g.realState;
		*reinterpret_cast<uint16_t *>(ps + kGesPsWeapAnim) = g.realAnim;
		*reinterpret_cast<uint64_t *>(ps + kPsWeapon) = g.realWeapon;
		g.swapped = false;
	}

	// BG_GetViewmodelWeapon (0x1427A79C0), detoured at its entry: while a session is on, the gun for the predicted ps,
	// except to callers in the BG / pmove code (client prediction must see what the server sees).
	uintptr_t kGesVmWeapon = 0x27A79C0;
	// BG's code: callers in here get the real weapon (prediction must match the server). Retail has a second block of BG
	// callers (0x1400160702 / 0x1400167CF6, a pmove helper and PmoveSingle's callee); 0 / 0 on Enhanced.
	uintptr_t kGesBgLo = 0x2740000, kGesBgHi = 0x2800000, kGesBgLo2 = 0, kGesBgHi2 = 0;
	using GesVmWeaponFn = uint64_t (*)(uint8_t *);
	GesVmWeaponFn g_gesOrigVmWeapon;
	uint64_t GesVmWeaponHook(uint8_t *ps)
	{
		const GesOffRun &g = g_gesOffRun;
		if (g.cfg && ps && ps == g.ps)
		{
			const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress()) - reinterpret_cast<uintptr_t>(g_base);
			if ((from < kGesBgLo || from >= kGesBgHi) && (from < kGesBgLo2 || from >= kGesBgHi2))
				return g.gun;
		}
		return g_gesOrigVmWeapon(ps);
	}
	// LibreOps3: only what draws asks here, never the rules.
	uint64_t GesViewWeaponLo(uint8_t *ps)
	{
		const GesOffRun &g = g_gesOffRun;
		return g.cfg && ps && ps == g.ps ? g.gun : g_gesOrigVmWeapon(ps);
	}
	bool GesHookVmWeapon()
	{
		if (IsLibreOpsExe())
		{
			g_gesOrigVmWeapon = reinterpret_cast<GesVmWeaponFn>(g_hostFind("ViewWeapon"));  // before the hook can be called
			return g_gesOrigVmWeapon && g_hostWrap("ViewWeapon", reinterpret_cast<void *>(&GesViewWeaponLo));
		}
		static const uint8_t kHead[6] = {0xF6, 0x41, 0x18, 0x02, 0x74, 0x1B};  // test byte [rcx+18h], 2; je +1Bh
		uint8_t *fn = At<uint8_t>(kGesVmWeapon);
		if (!CodeMatches(kGesVmWeapon, kHead, 6))
			return false;
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(fn), 0x1000));
		if (!stub)
			return false;
		uint8_t *p = stub;
		memcpy(p, kHead, 4), p += 4;                                     // test byte [rcx+18h], 2
		p[0] = 0x0F, p[1] = 0x84;                                        // jz rel32 -> fn + 6 + 0x1B
		const int32_t jz = static_cast<int32_t>((fn + 6 + 0x1B) - (p + 6));
		memcpy(p + 2, &jz, 4), p += 6;
		p[0] = 0xFF, p[1] = 0x25, memset(p + 2, 0, 4);                   // jmp [rip] -> fn + 6
		const uint8_t *back = fn + 6;
		memcpy(p + 6, &back, 8);
		uint8_t *jump = stub + 48;
		jump[0] = 0xFF, jump[1] = 0x25, memset(jump + 2, 0, 4);
		void *hook = reinterpret_cast<void *>(&GesVmWeaponHook);
		memcpy(jump + 6, &hook, 8);
		g_gesOrigVmWeapon = reinterpret_cast<GesVmWeaponFn>(stub);
		uint8_t patch[6] = {0xE9, 0, 0, 0, 0, 0xCC};
		const int32_t rel = static_cast<int32_t>(jump - (fn + 5));
		memcpy(patch + 1, &rel, 4);
		DWORD old;
		VirtualProtect(fn, 6, PAGE_EXECUTE_READWRITE, &old);
		memcpy(fn, patch, 6);
		VirtualProtect(fn, 6, old, &old);
		FlushInstructionCache(GetCurrentProcess(), fn, 6);
		return true;
	}

	// ---- the grenade item models -------------------------------------------------------------------------------------
	// The viewmodel DObj is made in 0x1412119F0 (the weapon change) by DObjCreate 0x14221A5F0(models, count, ..): 40-byte
	// entries {+0 XModel*, +8 u32 attach bone, +16 vec3 offset, +28 vec3 angles} in a 16-entry stack array. DObjCreate is
	// obfuscated (nothing may sit between it and its caller), so the 15 plain bytes that load its arguments jump to a stub
	// that appends every configured item model, on its tag (MW: tag_accessory_left), and runs them with the new count.
	// Their bones are hidden (the DObj's hide bits, the last write of the frame) except while their offhand is out.
	uintptr_t kGesDObjSite = 0x12138A5, kGesDObjCall = 0x12138B4, kGesDObjCreate = 0x221A5F0;
	// the plain argument set-up right before the call (displaced into the stub), and how the stub loads the models array
	// and the count from the same registers / frame
	uint8_t kGesDObjArgs[16] = {0x45, 0x8B, 0xCC, 0x89, 0x44, 0x24, 0x20, 0x41, 0x0F, 0xB7, 0xD5, 0x48, 0x8D, 0x4D, 0x80};
	size_t kGesDObjArgsLen = 15;
	uint8_t kGesDObjModelsLea[4] = {0x48, 0x8D, 0x4D, 0x80};  // lea rcx, [rbp-80h]
	uint8_t kGesDObjCountLoad[4] = {0x41, 0x0F, 0xB7, 0xD5};  // movzx edx, r13w
	uint32_t g_gesNewCount;
	uint32_t g_gesMaxModels = 16;  // LibreOps3 says how many fit
	struct GesItem
	{
		const GesOffhand *cfg;
		const uint8_t *model;
	};
	GesItem g_gesItems[8];
	int g_gesItemCount;
	bool g_gesItemsHooked;

	const uint8_t *GesFindXModel(const char *name)
	{
		XAssetPool *pools = FindAssetPools();
		if (!pools)
			return nullptr;
		const XAssetPool &p = pools[4];  // xmodel
		if (!p.pool || p.itemSize < 0x20 || p.itemSize > 0x1000 || p.itemCount <= 0)
			return nullptr;
		ReadCache rc;
		const size_t want = strlen(name) + 1;
		for (int i = 0; i < p.itemCount; i++)
		{
			const uint8_t *item = p.pool + static_cast<size_t>(p.itemSize) * i;
			const char *n = *reinterpret_cast<const char *const *>(item);
			if (!n || (reinterpret_cast<const uint8_t *>(n) >= p.pool &&
			           reinterpret_cast<const uint8_t *>(n) < p.pool + static_cast<size_t>(p.itemSize) * p.itemCount))
				continue;
			if (rc.Readable(n, want) && _stricmp(n, name) == 0)
				return item;
		}
		return nullptr;
	}
	bool GesModelHasBone(const uint8_t *xm, uint32_t id)
	{
		if (!xm || !FastReadable(xm, 0x18))
			return false;
		const int nb = xm[0x08];
		const uint32_t *names = *reinterpret_cast<const uint32_t *const *>(xm + 0x10);
		if (!names || !FastReadable(names, 4 * static_cast<size_t>(nb)))
			return false;
		for (int i = 0; i < nb; i++)
			if (names[i] == id)
				return true;
		return false;
	}
	void GesInjectModels(uint8_t *models, uint32_t count)
	{
		g_gesNewCount = count;
		static uint32_t s_tags[3];
		static const char *const kTags[3] = {"tag_accessory_left", "tag_weapon_left", "j_wrist_le"};
		if (!s_tags[0])
			for (int i = 0; i < 3; i++)
				s_tags[i] = SlString(kTags[i], 0);
		g_gesItemCount = 0;
		for (int i = 0; i < g_gesOffCount && count < g_gesMaxModels && g_gesItemCount < 8; i++)
		{
			const GesOffhand &c = g_gesOff[i];
			if (!c.model[0])
				continue;
			const uint8_t *xm = GesFindXModel(c.model);
			if (!xm)
			{
				static int s_missing;
				if (s_missing++ < 8)
					Log("gestures: item model '%s' isn't loaded (it must be in the map's zone)", c.model);
				continue;
			}
			uint32_t tag = 0;
			const char *tagName = "";
			if (c.tag[0])
				tag = SlString(c.tag, 0), tagName = c.tag;
			else
				for (int t = 0; t < 3 && !tag; t++)
					for (uint32_t m = 0; m < count && !tag; m++)
						if (GesModelHasBone(*reinterpret_cast<const uint8_t *const *>(models + 40 * m), s_tags[t]))
							tag = s_tags[t], tagName = kTags[t];
			if (!tag)
				continue;
			uint8_t *e = models + 40 * count;
			memset(e, 0, 40);
			*reinterpret_cast<const uint8_t **>(e) = xm;
			*reinterpret_cast<uint32_t *>(e + 8) = tag;
			g_gesItems[g_gesItemCount++] = {&c, xm};
			count++;
			if (g_ges.debug)
				Log("gestures: item '%s' added to the viewmodel on %s (model %u)", c.model, tagName, count);
		}
		g_gesNewCount = count;
	}
	int GesViewModelsLo(void *models, int count, int max)
	{
		g_gesMaxModels = static_cast<uint32_t>(max);
		GesInjectModels(static_cast<uint8_t *>(models), static_cast<uint32_t>(count));
		return static_cast<int>(g_gesNewCount);
	}
	bool GesHookItems()
	{
		if (IsLibreOpsExe())
			return g_hostListen("ViewWeaponModels", reinterpret_cast<void *>(&GesViewModelsLo));
		const uint8_t *kArgs = kGesDObjArgs;
		const size_t n = kGesDObjArgsLen;
		uint8_t *site = At<uint8_t>(kGesDObjSite);
		const uint8_t *call = At<uint8_t>(kGesDObjCall);
		int32_t rel = 0;
		if (FastReadable(call, 5))
			memcpy(&rel, call + 1, 4);
		if (n < 14 || n > sizeof(kGesDObjArgs) || !CodeMatches(kGesDObjSite, kArgs, n) || site + n != call || call[0] != 0xE8 || call + 5 + rel != At<uint8_t>(kGesDObjCreate))
			return false;
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return false;
		uint8_t *p = stub;
		auto emit = [&](std::initializer_list<uint8_t> bytes) { for (uint8_t b : bytes) *p++ = b; };
		emit({0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});  // push rax rcx rdx r8 r9 r10 r11
		emit({0x48, 0x83, 0xEC, 0x28});                                            // sub rsp, 28h
		for (uint8_t b : kGesDObjModelsLea)                                         // lea rcx, [rbp-80h]   models
			*p++ = b;
		for (uint8_t b : kGesDObjCountLoad)                                         // movzx edx, r13w      count
			*p++ = b;
		emit({0x48, 0xB8});                                                        // mov rax, GesInjectModels
		void *fn = reinterpret_cast<void *>(&GesInjectModels);
		memcpy(p, &fn, 8), p += 8;
		emit({0xFF, 0xD0});                                                        // call rax
		emit({0x48, 0x83, 0xC4, 0x28});                                            // add rsp, 28h
		emit({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58});  // pop r11 r10 r9 r8 rdx rcx rax
		memcpy(p, kArgs, n), p += n;                                               // the displaced argument set-up
		emit({0x48, 0xB8});                                                        // mov rax, &g_gesNewCount
		void *cnt = &g_gesNewCount;
		memcpy(p, &cnt, 8), p += 8;
		emit({0x8B, 0x10});                                                        // mov edx, [rax]
		emit({0xFF, 0x25, 0, 0, 0, 0});                                            // jmp [rip] -> the call
		memcpy(p, &call, 8);
		uint8_t jump[sizeof(kGesDObjArgs)];
		memset(jump, 0x90, sizeof(jump));
		jump[0] = 0xFF, jump[1] = 0x25, memset(jump + 2, 0, 4);
		memcpy(jump + 6, &stub, 8);
		DWORD old;
		VirtualProtect(site, n, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site, jump, n);
		VirtualProtect(site, n, old, &old);
		FlushInstructionCache(GetCurrentProcess(), site, n);
		return true;
	}
	// Every frame, last: each item model's bones hidden unless its offhand session is on and the grenade hasn't left the
	// hand (shown from 100 ms after the start, as MW, to the release).
	void GesItemsFrame(uint8_t *vm, double now)
	{
		uint8_t *dobj = *reinterpret_cast<uint8_t **>(vm + kVmDObj);
		if (!g_gesItemsHooked || !g_gesItemCount || !dobj || !FastReadable(dobj, 0x124))
			return;
		const int numModels = dobj[kDObjNumModels];
		auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(dobj + kDObjModels);
		if (!ms || numModels <= 0 || numModels > 32 || !FastReadable(ms, numModels * 8))
			return;
		// Both the DObj's bits and the viewmodel's own (vm+0x338, which the engine copies into the DObj after this hook: the
		// DObj's alone were overwritten, and the grenade showed in the hand all the time)
		auto *bits = reinterpret_cast<uint32_t *>(dobj + kDObjHideBits);
		auto *vmBits = reinterpret_cast<uint32_t *>(vm + kVmHideBits);
		const GesOffRun &g = g_gesOffRun;
		static void *s_logged[4];
		if (g_ges.debug && s_logged[0] != dobj && s_logged[1] != dobj && s_logged[2] != dobj && s_logged[3] != dobj)
		{
			static int s_i;
			s_logged[s_i++ & 3] = dobj;
			int sum = 0;
			for (int m = 0; m < numModels; m++)
			{
				const uint8_t *xm = ms[m];
				const char *mn = xm && FastReadable(xm, 8) ? *reinterpret_cast<const char *const *>(xm) : nullptr;
				Log("gestures: items: DObj %p model %d '%s' %d bones (start %d)%s", dobj, m, mn && FastReadable(mn, 1) ? mn : "?", xm ? xm[0x08] : 0, sum,
				    GesIsItemModel(xm) ? " <- item" : "");
				sum += xm ? xm[0x08] : 0;
			}
			Log("gestures: items: DObj %p numBones %d, sum of model bones %d", dobj, *reinterpret_cast<int16_t *>(dobj + kDObjNumBones), sum);
		}
		for (int m = 0, start = 0; m < numModels; m++)
		{
			const uint8_t *xm = ms[m];
			if (!xm || !FastReadable(xm, 0x10))
				return;
			const int nb = xm[0x08];
			for (int i = 0; i < g_gesItemCount; i++)
				if (g_gesItems[i].model == xm)
				{
					const bool show = g.cfg == g_gesItems[i].cfg && now - g.startedAt > 0.1 && (g.releaseAt <= 0 || now < g.releaseAt);
					for (int b = start; b < start + nb && b < 384; b++)
					{
						const uint32_t bit = 0x80000000u >> (b & 31);
						if (show)
							bits[b >> 5] &= ~bit, vmBits[b >> 5] &= ~bit;
						else
							bits[b >> 5] |= bit, vmBits[b >> 5] |= bit;
					}
				}
			start += nb;
		}
	}
	bool GesIsItemModel(const uint8_t *xm)
	{
		for (int i = 0; i < g_gesItemCount; i++)
			if (g_gesItems[i].model == xm)
				return true;
		return false;
	}

	// ---- the slide as a gesture ---------------------------------------------------------------------------------------
	// MW2019's slide is a gesture (priority 5): the left arm plays slide_in, then slide_loop while sliding, then slide_out,
	// with their _rhand additives on the gun, over the idle (BO3's own slide anims are swapped to the idle by bo3_slide.h
	// with slide_enable=1). MW's rules for it: ADS, melee (cut), reload (100 ms), switch (cut) and rechamber stop it;
	// firing and sprint don't. A script gesture (4) playing keeps it from starting, a thrown offhand (1) replaces it.
	// gesture_slide=<weapon|*>,in=<xanim>,loop=<xanim>,out=<xanim>[,blend=<s>]   (a gun's own line beats '*'; a gun
	//                with none of its own takes its wop_alias source's)
	struct GesSlide
	{
		char weapon[64] = {}, in[96] = {}, loop[96] = {}, out[96] = {};
		float blend = -1;  // < 0: the clips' gesture_blend_in, else gestures_blend
	};
	GesSlide g_gesSlides[32];
	int g_gesSlideCount;

	bool GesParseSlide(const char *v)
	{
		char f[6][96] = {};
		const int n = SlotSplit(v, f, 6);
		if (n < 2 || !f[0][0] || g_gesSlideCount >= 32)
			return false;
		GesSlide g;
		strcpy_s(g.weapon, f[0]);
		for (int i = 1; i < n; i++)
		{
			char *e = strchr(f[i], '=');
			if (!e)
				return false;
			*e++ = 0;
			if (!_stricmp(f[i], "in"))
				strcpy_s(g.in, e);
			else if (!_stricmp(f[i], "loop"))
				strcpy_s(g.loop, e);
			else if (!_stricmp(f[i], "out"))
				strcpy_s(g.out, e);
			else if (!_stricmp(f[i], "blend"))
				g.blend = static_cast<float>(atof(e));
			else
				return false;
		}
		if (!g.in[0] && !g.loop[0])
			return false;
		g_gesSlides[g_gesSlideCount++] = g;
		g_ges.enable = true;
		GesNeedNodes();
		return true;
	}
	const GesSlide *GesSlideFor(const char *weapon, bool *own = nullptr)
	{
		if (own)
			*own = true;
		if (!weapon)
			return nullptr;
		for (const char *name = weapon; name; name = name == weapon ? WtAliasSource(weapon) : nullptr)
			for (int i = 0; i < g_gesSlideCount; i++)
				if (!_stricmp(g_gesSlides[i].weapon, name))
					return &g_gesSlides[i];
		if (own)
			*own = false;
		for (int i = 0; i < g_gesSlideCount; i++)
			if (!strcmp(g_gesSlides[i].weapon, "*"))
				return &g_gesSlides[i];
		return nullptr;
	}
	int GesOwnsSlide(const char *weapon)
	{
		bool own;
		return g_gesInstalled && GesSlideFor(weapon, &own) ? own ? 2 : 1 : 0;
	}

	// MW's slide gesture rules (the IW8 table's slide rows) as a def.
	GesDef GesSlideDef(const char *xanim, int end, float blend)
	{
		GesDef d;
		strncpy_s(d.name, xanim, _TRUNCATE);
		strncpy_s(d.left, xanim, _TRUNCATE);
		d.end = end, d.blend = blend, d.priority = 5;
		d.blendFallback = 0.1f;  // the slide's own crossfade, as before the notes (the loop has no gesture_blend_in)
		d.stop = kGesStopAds | kGesStopMelee | kGesStopReload | kGesStopSwitch | kGesStopRechamber;
		return d;
	}

	struct GesSlideRun
	{
		bool was = false;
		int phase = 0;  // 0 none, 1 in / loop, 2 out
		int variant = -1;
		const GesSlide *cfg = nullptr;
	} g_gesSlideRun;

	// Each frame (from GesturesVmFrame, before the commands): the sliding pm flag's edges start the in (and queue the loop)
	// and the out.
	void GesSlideFrame(GesRun &r, uint8_t *ps, int variant)
	{
		GesSlideRun &sr = g_gesSlideRun;
		if (variant != sr.variant)
		{
			sr.variant = variant, sr.phase = 0;
			const uint8_t *vdef = variant ? At<uint8_t *>(kWeaponVariants)[variant] : nullptr;
			const char *name = vdef && FastReadable(vdef, 8) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
			// bo3_slide.h decides who plays it (needs slide_enable=1): a gun's own slide set beats the '*' line
			sr.cfg = name && FastReadable(name, 1) && SlGestureTakes(variant) ? GesSlideFor(name) : nullptr;
			if (g_ges.debug && name && FastReadable(name, 1))
				Log("gestures: slide for %s (variant %d): %s", name, variant, sr.cfg ? "the gesture system's" : "not ours");
		}
		const bool sliding = (*reinterpret_cast<uint64_t *>(ps + 0x10) & 0x80) != 0;
		if (g_ges.debug && sliding != sr.was)
			Log("gestures: slide %s (variant %d, %s)", sliding ? "starts" : "ends", variant, sr.cfg ? "ours" : "not ours");
		if (sr.cfg && !r.refused)
		{
			const GesSlide &c = *sr.cfg;
			if (sliding && !sr.was)
			{
				const GesDef in = GesSlideDef(c.in[0] ? c.in : c.loop, c.in[0] ? kGesEndHold : kGesEndLoop, c.blend);
				if (GesPlay(r, in, ps))
				{
					sr.phase = 1;
					if (c.in[0] && c.loop[0] && r.queued < kGesQueue)
						r.queue[r.queued++] = GesSlideDef(c.loop, kGesEndLoop, c.blend);
				}
				else
					sr.phase = 0;
			}
			else if (!sliding && sr.was && sr.phase == 1)
			{
				// only when the slide gesture is still the one playing (a grenade may have taken over)
				const bool ours = r.cur >= 0 && r.s[r.cur].phase != kGesFree && r.s[r.cur].d.priority == 5;
				if (ours && c.out[0])
				{
					r.queued = 0;
					GesPlay(r, GesSlideDef(c.out, kGesEndOut, c.blend), ps);
				}
				else if (ours)
					GesStopAll(r, c.blend >= 0 ? c.blend : 0.1f, "slide end");
				sr.phase = 2;
			}
		}
		sr.was = sliding;
	}

	// ---- debug: the notes XAnim fires for the gesture leaves -----------------------------------------------------------
	// The engine's notetrack handler (0x1402FE520) decrypts with its return address, so it can't be wrapped: its one call
	// (0x140307DF4, in the entity notetrack function 0x140304960; r8 = the note entry, r9 = the anim info) goes through a
	// stub that logs and then jumps on with the engine's return address still on the stack. Enhanced only (debug).
	uintptr_t kGesNoteCall = 0x307DF4, kGesNoteHandler = 0x2FE520;
	void __fastcall GesNoteSeen(const uint8_t *note, const uint8_t *info)
	{
		const GesRun &r = g_gesRun;
		if (!note || !info || !r.tree || !FastReadable(note, 16))
			return;
		for (int k = 0; k < g_ges.slots; k++)
			if (info == GesInfo(r.tree, GesLeaf(k)) && r.s[k].phase == kGesLive)
			{
				const char *n = GesSlText(*reinterpret_cast<const uint32_t *>(note + 8));
				Log("gestures: #%u '%s' note '%s' at %.3f (the engine fired it)", r.s[k].serial, r.s[k].d.name, n && FastReadable(n, 1) ? n : "?",
				    *reinterpret_cast<const float *>(note + 4));
				return;
			}
	}
	bool GesHookNoteLog()
	{
		uint8_t *site = At<uint8_t>(kGesNoteCall);
		int32_t rel = 0;
		if (!FastReadable(site, 5) || site[0] != 0xE8)
			return false;
		memcpy(&rel, site + 1, 4);
		if (site + 5 + rel != At<uint8_t>(kGesNoteHandler))
			return false;
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return false;
		uint8_t *p = stub;
		auto emit = [&](std::initializer_list<uint8_t> bytes) { for (uint8_t b : bytes) *p++ = b; };
		emit({0x51, 0x52, 0x41, 0x50, 0x41, 0x51});  // push rcx rdx r8 r9 (rsp 16-aligned after these and the sub below)
		emit({0x48, 0x83, 0xEC, 0x28});              // sub rsp, 28h
		emit({0x4C, 0x89, 0xC1});                    // mov rcx, r8   the note
		emit({0x4C, 0x89, 0xCA});                    // mov rdx, r9   the info
		emit({0x48, 0xB8});                          // mov rax, GesNoteSeen
		void *fn = reinterpret_cast<void *>(&GesNoteSeen);
		memcpy(p, &fn, 8), p += 8;
		emit({0xFF, 0xD0});                          // call rax
		emit({0x48, 0x83, 0xC4, 0x28});              // add rsp, 28h
		emit({0x41, 0x59, 0x41, 0x58, 0x5A, 0x59});  // pop r9 r8 rdx rcx
		emit({0xFF, 0x25, 0, 0, 0, 0});              // jmp [rip] -> the handler, the engine's return address untouched
		const uint8_t *handler = At<uint8_t>(kGesNoteHandler);
		memcpy(p, &handler, 8);
		const int32_t nrel = static_cast<int32_t>(stub - (site + 5));
		DWORD old;
		VirtualProtect(site + 1, 4, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site + 1, &nrel, 4);
		VirtualProtect(site + 1, 4, old, &old);
		FlushInstructionCache(GetCurrentProcess(), site, 5);
		return true;
	}

	// ---- install ---------------------------------------------------------------------------------------------------------
	using GesBuiltin = void (*)(uint64_t, uint64_t);
	GesBuiltin g_gesOrigSetDvar;

	// The CSC SetDvar, wrapped: SetDvar("wt_gesture", "<commands>") comes here; every other call goes on unchanged.
	void GesSetDvarHook(uint64_t a, uint64_t b)
	{
		if (*At<uint32_t>(kGesNumParams) >= 2)
		{
			auto getConst = reinterpret_cast<uint32_t (*)(int, int)>(g_base + kGesScrGetConstString);
			const char *name = GesSlText(getConst(1, 0));
			if (name && _stricmp(name, "wt_gesture") == 0)
			{
				const uint8_t *top = *At<uint8_t *>(kGesStackTop);
				if (top && *reinterpret_cast<const int32_t *>(top - 8) == 3)
				{
					Log("gestures: SetDvar(\"wt_gesture\", <localized string>) ignored: pass a plain string");
					return;
				}
				const char *value = GesSlText(getConst(1, 1));
				GesturesEnqueue(value ? value : "");
				return;
			}
		}
		g_gesOrigSetDvar(a, b);
	}

	// A call (E8) or jcc (0F 8x) rel32 at rva to `expect`, sent through a jump stub to fn.
	bool GesRedirect(uintptr_t rva, uintptr_t expect, void *fn)
	{
		uint8_t *site = At<uint8_t>(rva);
		const size_t op = site[0] == 0xE8 ? 1 : site[0] == 0x0F && (site[1] & 0xF0) == 0x80 ? 2 : 0;
		if (!op)
			return false;
		int32_t rel;
		memcpy(&rel, site + op, 4);
		if (site + op + 4 + rel != At<uint8_t>(expect))
			return false;
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return false;
		stub[0] = 0xFF, stub[1] = 0x25;
		memset(stub + 2, 0, 4);
		memcpy(stub + 6, &fn, 8);
		const int32_t newRel = static_cast<int32_t>(stub - (site + op + 4));
		DWORD old;
		VirtualProtect(site + op, 4, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site + op, &newRel, 4);
		VirtualProtect(site + op, 4, old, &old);
		FlushInstructionCache(GetCurrentProcess(), site, op + 4);
		return true;
	}

	// LibreOps3: the maps have been made again, and a client script's SetDvar.
	void GesRemappedLo(void *dobj, uint32_t info)
	{
		g_gesOrigRebind = +[](void *, uint32_t) -> uint64_t { return 0; };  // it has been done
		GesRebindHook(dobj, info);
	}
	bool GesSetDvarLo(const char *name, const char *value)
	{
		if (_stricmp(name, "wt_gesture") != 0)
			return false;
		GesturesEnqueue(value ? value : "");
		return true;
	}
	bool GesConnectLo()
	{
		const auto address = [](const char *name) { return reinterpret_cast<uintptr_t>(g_hostFind(name)) - reinterpret_cast<uintptr_t>(g_base); };
		if (!g_hostFind("SL_GetStringOfSize") || !(g_hostReleaseMap = reinterpret_cast<decltype(g_hostReleaseMap)>(g_hostFind("SL_ReleaseStringOfSize"))))
			return false;
		kGesSLGetStringOfSize = address("SL_GetStringOfSize");
		return g_hostListen("AnimsRemapped", reinterpret_cast<void *>(&GesRemappedLo));
	}
	const char *GesPatch();  // below: the other exes; what the script commands are, null: not installed

	void InstallGestures()
	{
		if (!GesturesWanted() || g_gesInstalled || WtDebugSkip("gestures"))
			return;
		if (!g_vnGrown || !g_additiveHooked)
		{
			Log("gestures: need the extra viewmodel nodes and the viewmodel hook (%s); not installed",
			    !g_vnGrown ? "vmnodes didn't install" : "anim hook not in");
			return;
		}
		const bool lo = IsLibreOpsExe();
		const char *script = lo ? GesConnectLo() ? g_hostListen("ClientSetDvar", reinterpret_cast<void *>(&GesSetDvarLo)) ? "SetDvar(\"wt_gesture\", ...)" : "off" : nullptr : GesPatch();
		if (!script)
		{
			if (lo)
				Log("gestures: OFF, this build doesn't offer what they need");
			return;
		}
		if (g_gesOffCount)
		{
			if (InstallBeforeAnimHook("gestures") && GesHookVmWeapon())
			{
				g_beforeAnimExtra = &GesOffBefore;
				g_afterAnimLast = &GesOffAfter;
				bool anyModel = false;
				for (int i = 0; i < g_gesOffCount; i++)
					anyModel |= g_gesOff[i].model[0] != 0;
				if (anyModel && !(g_gesItemsHooked = GesHookItems()))
					Log("gestures: the viewmodel DObj's model list isn't the expected code; no item models");
				for (int i = 0; i < g_gesOffCount; i++)
					Log("gestures:   offhand %s: pull '%s', cook '%s', throw '%s', cancel '%s', model '%s'", g_gesOff[i].weapon,
					    g_gesOff[i].pull, g_gesOff[i].cook, g_gesOff[i].thr, g_gesOff[i].cancel, g_gesOff[i].model);
			}
			else
				Log("gestures: %d gesture_offhand line(s) off: no hook before CG_UpdateViewWeaponAnim, or BG_GetViewmodelWeapon isn't the "
				    "expected code", g_gesOffCount);
		}
		g_gesInstalled = true;
		if (g_ges.debug && IsEnhancedExe())
			Log("gestures: debug: %s", GesHookNoteLog() ? "the notes fired for gesture leaves are logged" : "notetrack call not as expected; notes not logged");
		if (g_gesSlideCount)
		{
			g_slGestureOwns = &GesOwnsSlide;
			if (!g_slEnable)
				Log("gestures: %d gesture_slide= line(s) but slide_enable is not 1: no slide gestures (bo3_slide.h decides who "
				    "plays a gun's slide and swaps BO3's own slide anims; it needs slide_enable=1)", g_gesSlideCount);
		}
		Log("gestures: installed: hub %u over %u..%u, rhand root %u over %u..%u; %d gesture(s), mask %s, blend %.2f, script %s",
		    g_ges.hub, GesLeaf(0), GesLeaf(g_ges.slots - 1), GesRhRoot(), GesRhLeaf(0), GesRhLeaf(g_ges.slots - 1), g_gesDefCount, g_ges.mask,
		    g_ges.blend, script);
		IkAddAdditiveRoot(g_ges.hub);  // the left arm override and the rhand root move the arms: no IK calibration under them
		IkAddAdditiveRoot(GesRhRoot());
		for (int i = 0; i < g_gesDefCount; i++)
			Log("gestures:   %s: %s", g_gesDefs[i].name, g_gesDefs[i].left);
		for (int i = 0; i < g_gesSlideCount; i++)
			Log("gestures:   slide %s: in '%s', loop '%s', out '%s'", g_gesSlides[i].weapon, g_gesSlides[i].in, g_gesSlides[i].loop,
			    g_gesSlides[i].out);
	}

	const char *GesPatch()
	{
		// the rebind wrapper first: without it an ADS swap would show a frame of the gesture on every bone
		bool sitesOk = true;
		for (int i = 0; i < kGesRebindSiteCount; i++)
		{
			const uintptr_t site = kGesRebindSites[i];
			const uint8_t *p = At<uint8_t>(site);
			const size_t op = p[0] == 0xE8 ? 1 : p[0] == 0x0F && (p[1] & 0xF0) == 0x80 ? 2 : 0;
			int32_t rel = 0;
			if (op)
				memcpy(&rel, p + op, 4);
			sitesOk &= op && p + op + 4 + rel == At<uint8_t>(kGesRebind);
		}
		if (!sitesOk)
		{
			Log("gestures: the bone-map rebind call sites aren't the expected ones; not installed");
			return nullptr;
		}
		g_gesOrigRebind = reinterpret_cast<GesRebindFn>(At<uint8_t>(kGesRebind));
		for (int i = 0; i < kGesRebindSiteCount; i++)
			GesRedirect(kGesRebindSites[i], kGesRebind, reinterpret_cast<void *>(&GesRebindHook));
		// the CSC SetDvar's entry (the script linker copies builtin pointers into the linked CSC, so not the table)
		uint8_t *fn = At<uint8_t>(kGesSetDvarFn);
		const int dl = kGesSetDvarLen;
		auto *stub = dl >= 5 && dl <= 16 && CodeMatches(kGesSetDvarFn, kGesSetDvarFirst, dl)
		                 ? static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(fn), 0x1000))
		                 : nullptr;
		if (stub)
		{
			memcpy(stub, kGesSetDvarFirst, dl);  // trampoline: the displaced instructions, then back to fn + dl
			stub[dl] = 0xFF, stub[dl + 1] = 0x25, memset(stub + dl + 2, 0, 4);
			const uint8_t *back = fn + dl;
			memcpy(stub + dl + 6, &back, 8);
			uint8_t *jump = stub + 48;
			jump[0] = 0xFF, jump[1] = 0x25, memset(jump + 2, 0, 4);
			void *hook = reinterpret_cast<void *>(&GesSetDvarHook);
			memcpy(jump + 6, &hook, 8);
			g_gesOrigSetDvar = reinterpret_cast<GesBuiltin>(stub);
			uint8_t patch[16];
			memset(patch, 0xCC, sizeof(patch));  // past the jmp: never reached
			patch[0] = 0xE9;
			const int32_t rel = static_cast<int32_t>(jump - (fn + 5));
			memcpy(patch + 1, &rel, 4);
			DWORD old;
			VirtualProtect(fn, dl, PAGE_EXECUTE_READWRITE, &old);
			memcpy(fn, patch, dl);
			VirtualProtect(fn, dl, old, &old);
			FlushInstructionCache(GetCurrentProcess(), fn, dl);
		}
		else
			Log("gestures: the CSC SetDvar's entry isn't the expected code: no script commands (gestures_test still works)");
		return stub ? "SetDvar(\"wt_gesture\", ...)" : "off";
	}
}
