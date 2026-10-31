// On-demand viewmodel gestures (opt-in, gesture_enable=1): CSC plays any loaded xanim on the left arm, IW-style (the hand
// comes off the gun, does something, and comes back), while the gun and the right arm keep the weapon's own anims.
// Included by weapon_tech.h after bo3_slots.h. Research: IDA on the Enhanced exe, 2026-10-12 (VAs below).
//
// ---- Script side (no new builtin: CSC links before the DLL can load) ----------------------------------------------------
// The CSC SetDvar (0x1404C4C30, found by its builtin table entry 0x1431193B0: {u32 name hash 0x6C1294B8, min 2, max 2,
// fn, type}) is detoured at its entry (the script linker copies builtin pointers into the linked script, and the map's CSC
// links before the UI Lua can load the DLL, so the table entry alone only reaches scripts linked later). SetDvar("wt_gesture", "<commands>") is taken by the DLL (no dvar is made); every other call goes
// to the engine's SetDvar unchanged. Without the DLL the call just sets a harmless dvar, so a map's scripts link and run
// either way:
//   SetDvar( "wt_gesture", "play vm_lh_wave" );
//   SetDvar( "wt_gesture", "play vm_lh_off end=hold; then vm_lh_phone end=loop" );
//   SetDvar( "wt_gesture", "stop blend=0.25" );
// Commands (';' separates several; options are key=value, any order):
//   play <xanim> [opts]   start now, crossfading from whatever gesture is playing
//   then <xanim> [opts]   start when the current one reaches its end (end=hold/out: its last frame; a loop never ends)
//   stop [blend=<s>]      fade the gesture out (the arm goes back to the gun's own anim) and drop the queue
//   list [<text>]         log the loaded xanims whose name contains the text (to find names to play)
//   opts: blend=<s> (fade in, default gesture_blend), rate=<r> (1), end=out|hold|loop (out: fade out over out=<s> at the
//         end; hold: keep the last frame until the next command; loop), out=<s> (default gesture_blend),
//         mask=left|right|none|<bone> (which bones the anim drives, default gesture_mask)
// The DLL reads the wrapper's arguments the way the engine's SetDvar does: Scr_GetConstString(inst 1, i) 0x141391970,
// param count 0x143F6F5C8, stack top 0x143F6F5B0 (type -8 == 3: a localized string, not taken).
//
// ---- Viewmodel side --------------------------------------------------------------------------------------------------
// Two base leaves of the viewmodel tree, 168 and 170 by default (szXAnims dual-wield left idle / empty idle). The anim
// map 0x1427CC980 never returns them and the only code that weights them (0x1404EA2A0, 0x1404EA72D) runs behind
// BG_IsDualWield, so on a single gun nothing else plays them (dual-wield guns refuse gestures). Being base children of
// node 0 below the additive groups (176+), XAnimCalc 0x142405350 blends them into the base pose NORMALISED PER BONE:
// a bone takes sum(w_i * pose_i) / sum(w_i) over the leaves that animate it. So a leaf that animates only the left arm
// takes the arm over as its weight grows against the gun's base weights (sum S) and leaves every other bone alone:
// coverage F = W / (S + W), W = S F / (1 - F) (F capped at 0.999).
// Any xanim, not just the weapon's slots: a leaf's XAnimParts is the XAnim_s entry's +0x10, which an info copies when it
// is made (EnsureInfo 0x142401370 -> 0x142400F70: info+0x08 = entry+0x10). So the entry is written only while the node
// has no info (weight 0 frees it on the tree's advance), then the first weight makes an info from the new parts.
// Left-arm only, for any anim (a full viewmodel export included): the info's anim->model bone map (info+0x30, a scr
// string made by 0x1423FDE90: u32 mask[12] of model bones, u16 count, u16 model bone per anim bone, 383 = none) is
// replaced by a copy where every bone outside the mask (by default the bones under j_clavicle_le, else j_shoulder_le)
// maps to 383, made with SL_GetStringOfSize 0x14137DAF0 (data, 0, len, 19) like the engine's; the old one is released
// the way the info free 0x1423FE440 does (decrement, free 0x14137E030 at 0).
// Leaves run at rate 0; the DLL sets their time every frame from its own clock (pauses with the game).
// Stands down (fades out, queue dropped) on reload; a weapon switch / other tree drops it at once.
//
// ---- Config (weapon_tech.cfg; [gesture] in format v2) --------------------------------------------------------------------
//   gesture_enable=0|1        master switch, read at start (default 0: nothing installed)
//   gesture_nodes=168,170     the two base leaves (must be leaves under node 0 below 173, unused by the guns)
//   gesture_mask=left         default mask: left | right | none | <bone> (the bone and everything under it)
//   gesture_blend=0.2         default fade in / out (s)
//   gesture_reload_stop=1     a reload fades the gesture out
//   gesture_debug=0|1         command / start / end / mask lines
//   gesture_item_joints=1     0: an item model's joints below its root keep the model's bind instead of the gesture's (a
//                             fallback for clips that write absolute joint offsets: BO3 adds the bind to an xanim's translation)
//   gesture_rhand=1           play <xanim>_rhand (when loaded) as an additive on the gun, synced to the gesture
//   gesture_rhand_nodes=186,171,172   its additive root and two contiguous leaves
//   gesture_rhand_weight=1    its scale
//   gesture_test=<commands>   run these commands once, 1 s after the first frame with a gun (testing without script)
#pragma once
#include <mutex>

namespace
{
	// ---- Engine addresses (RVAs; Enhanced; bo3_retail.h sets retail's or zeroes kGsSetDvarEntry to keep it off) ---------
	uintptr_t kGsSetDvarEntry = 0x31193B0;   // CSC builtin table entry for SetDvar (32 bytes)
	uintptr_t kGsSetDvarFn = 0x4C4C30;       // its function
	uintptr_t kGsScrGetConstString = 0x1391970;  // (inst, index) -> scr string id
	uintptr_t kGsNumParams = 0x3F6F5C8;      // u32, client VM (inst 1)
	uintptr_t kGsStackTop = 0x3F6F5B0;       // VariableValue*, client VM
	uintptr_t kGsCallGetConst = 0x4C4C59, kGsCmpNumParams = 0x4C4CB1, kGsLoadTop = 0x4C4CBE;  // in SetDvar: checked
	uintptr_t kGsSLGetStringOfSize = 0x137DAF0;
	uintptr_t kGsSLFree = 0x137E030;
	uintptr_t kGsCallGetOfSize = 0x23FDF51;  // the anim->model map builder's call to SL_GetStringOfSize: checked
	uintptr_t kGsCallFree = 0x23FE577;       // the info free's call to the SL free: checked
	// SetDvar's first instruction(s), displaced by the detour (Enhanced: mov [rsp+10h], rbx)
	uint8_t kGsSetDvarFirst[16] = {0x48, 0x89, 0x5C, 0x24, 0x10};
	size_t kGsSetDvarFirstLen = 5;
	// Retail (ApplyRetailGesture): SetDvar reads its arguments with Scr_GetString (inst, i) -> char* and Scr_GetType; there
	// is no table check (retail keeps builtin pointers encoded) but the function is identified by its error string's lea;
	// the SL release is one call (id, len).
	bool g_gsRetailApi;
	uintptr_t kGsScrGetString, kGsScrGetType, kGsCallGetString, kGsCallGetType, kGsNameErrLea, kGsNameErrString;
	uintptr_t kGsSLRemoveRef, kGsCallRemoveRef;
	constexpr uint32_t kGsSetDvarHash = 0x6C1294B8;  // "setdvar" (FNV-1a, basis 0x4B9ACE2F, lowercase + NUL)
	constexpr int kGsSLMapType = 19;
	constexpr uint16_t kGsNoBone = 383;
	constexpr size_t kGsInfoParts = 0x08, kGsInfoWeight = 0x20, kGsInfoMap = 0x30, kGsInfoNext = 0x44, kGsInfoChild = 0x48,
	                 kGsInfoNode = 0x50;
	constexpr size_t kGsTreeRootInfo = 0x08;
	constexpr int kGsMaxBones = 384;

	struct GestureConfig
	{
		bool enable = false, reloadStop = true;
		int debug = 0;  // 1: lines, 2: also the weapon-state trace
		uint32_t nodes[2] = {168, 169};
		char mask[64] = "left";
		float blend = 0.2f;
		char test[256] = {};
		bool testDone = false;
		bool itemJoints = true;  // gesture_item_joints=0: an item model's joints below its root keep their bind
		bool rhand = true;       // gesture_rhand=0: no <xanim>_rhand additive on the gun
		uint32_t rhNodes[4] = {186, 170, 171, 172};  // additive root, then three contiguous leaves
		float rhWeight = 1;
	} g_gs;
	bool g_gsInstalled;
	bool g_gsDumpItem;  // 'dumpitem': log the item models' posed bones next frame
	const uint8_t *g_gsRhTest;  // 'rhtest <xanim>': play that additive on the rhand layer (leaf 0, weight 1, time 0.3)

	bool GestureConfigured() { return g_gs.enable; }

	// gesture_grenade=<offhand weapon>,<in>,<loop>,<throw>[,<release 0..1>][,<out>]: that grenade is thrown with the gun kept
	// in the right hand and these xanims on the left arm ('-' = none for in / loop / out). release = the throw anim's
	// fraction where the grenade leaves the hand (default: its notetrack, else 0.35).
	struct GsGrenadeCfg
	{
		char weapon[64];
		char in[96], loop[96], thr[96], out[96];
		float release;  // < 0: from the notetracks
		char model[96];  // gesture_grenade_model=: the item shown in the left hand (Enhanced)
		char tag[64];
		float offset[3], angles[3];  // the item's placement on the tag (units; pitch yaw roll, degrees)
	};
	GsGrenadeCfg g_gsGrenades[32];
	int g_gsGrenadeCount;

	bool GsParseGrenade(const char *v)
	{
		char f[6][96] = {};
		int n = 0;
		char buf[512];
		strncpy_s(buf, v, _TRUNCATE);
		if (char *hash = strchr(buf, '#'))
			*hash = 0;
		char *ctx = nullptr;
		for (char *t = strtok_s(buf, ",", &ctx); t && n < 6; t = strtok_s(nullptr, ",", &ctx))
		{
			while (*t == ' ' || *t == '\t')
				t++;
			char *e = t + strlen(t);
			while (e > t && (e[-1] == ' ' || e[-1] == '\t'))
				*--e = 0;
			strncpy_s(f[n++], t, _TRUNCATE);
		}
		if (n < 4 || !f[0][0] || !f[3][0] || !strcmp(f[3], "-"))
			return false;
		GsGrenadeCfg *g = nullptr;
		for (int i = 0; i < g_gsGrenadeCount && !g; i++)
			if (!_stricmp(g_gsGrenades[i].weapon, f[0]))
				g = &g_gsGrenades[i];  // a later line for the same grenade replaces it
		if (!g)
		{
			if (g_gsGrenadeCount >= 32)
				return false;
			g = &g_gsGrenades[g_gsGrenadeCount++];
		}
		const GsGrenadeCfg keep = *g;  // a model line may have come first
		*g = GsGrenadeCfg{};
		strcpy_s(g->model, keep.model), strcpy_s(g->tag, keep.tag);
		memcpy(g->offset, keep.offset, sizeof(g->offset)), memcpy(g->angles, keep.angles, sizeof(g->angles));
		strcpy_s(g->weapon, f[0]);
		strcpy_s(g->in, strcmp(f[1], "-") ? f[1] : "");
		strcpy_s(g->loop, strcmp(f[2], "-") ? f[2] : "");
		strcpy_s(g->thr, f[3]);
		g->release = -1;
		int next = 4;
		float r;
		if (n > next && sscanf_s(f[next], "%f", &r) == 1 && r >= 0 && r <= 1 && strspn(f[next], "0123456789.") == strlen(f[next]))
			g->release = r, next++;
		if (n > next)
			strcpy_s(g->out, strcmp(f[next], "-") ? f[next] : "");
		return true;
	}

	// gesture_grenade_model=<offhand weapon>,<xmodel>[,<tag>[,<x y z>[,<pitch yaw roll>]]]: the item model added to every
	// single-gun viewmodel, attached to <tag> (default tag_accessory_left, else tag_weapon_left, else j_wrist_le: the first
	// the arms have; '-' = that default) at the offset / angles in the tag's space, and hidden except from the pull until
	// the throw's release. Its root bone sits on the tag (MW items: tag_accessory).
	bool GsParseGrenadeModel(const char *v)
	{
		char buf[256];
		strncpy_s(buf, v, _TRUNCATE);
		if (char *hash = strchr(buf, '#'))
			*hash = 0;
		char *ctx = nullptr;
		char *f[5] = {};
		int n = 0;
		for (char *tok = strtok_s(buf, ",", &ctx); tok && n < 5; tok = strtok_s(nullptr, ",", &ctx))
		{
			while (*tok == ' ' || *tok == '\t')
				tok++;
			f[n++] = tok;
		}
		if (n < 2)
			return false;
		for (int i = 0; i < 3 && i < n; i++)
			f[i][strcspn(f[i], " \t")] = 0;  // names: no spaces
		const char *w = f[0], *m = f[1], *t = n > 2 && strcmp(f[2], "-") ? f[2] : nullptr;
		float off[3] = {}, ang[3] = {};
		if (n > 3 && sscanf_s(f[3], "%f %f %f", &off[0], &off[1], &off[2]) != 3)
			return false;
		if (n > 4 && sscanf_s(f[4], "%f %f %f", &ang[0], &ang[1], &ang[2]) != 3)
			return false;
		GsGrenadeCfg *g = nullptr;
		for (int i = 0; i < g_gsGrenadeCount && !g; i++)
			if (!_stricmp(g_gsGrenades[i].weapon, w))
				g = &g_gsGrenades[i];
		if (!g)
		{
			if (g_gsGrenadeCount >= 32)
				return false;
			g = &g_gsGrenades[g_gsGrenadeCount++];
			*g = GsGrenadeCfg{};
			strcpy_s(g->weapon, w);
			g->release = -1;
		}
		strncpy_s(g->model, m, _TRUNCATE);
		strncpy_s(g->tag, t ? t : "", _TRUNCATE);
		memcpy(g->offset, off, sizeof(off));
		memcpy(g->angles, ang, sizeof(ang));
		return true;
	}

	bool ParseGestureLine(const char *line, bool &known)
	{
		known = strncmp(line, "gesture_", 8) == 0;
		if (!known)
			return true;
		const char *v = strchr(line, '=');
		if (!v)
			return false;
		v++;
		auto is = [&](const char *k) { return strncmp(line, k, strlen(k)) == 0 && line[strlen(k)] == '='; };
		if (is("gesture_enable"))
			return (g_gs.enable = g_gestureWanted = atoi(v) != 0), true;
		if (is("gesture_debug"))
			return (g_gs.debug = atoi(v)), true;
		if (is("gesture_grenade"))
			return GsParseGrenade(v);
		if (is("gesture_grenade_model"))
			return GsParseGrenadeModel(v);
		if (is("gesture_reload_stop"))
			return (g_gs.reloadStop = atoi(v) != 0), true;
		if (is("gesture_blend"))
			return sscanf_s(v, "%f", &g_gs.blend) == 1 && g_gs.blend >= 0;
		if (is("gesture_mask"))
			return strncpy_s(g_gs.mask, v, _TRUNCATE), g_gs.mask[strcspn(g_gs.mask, " #\t")] = 0, g_gs.mask[0] != 0;
		if (is("gesture_rhand"))
			return (g_gs.rhand = atoi(v) != 0), true;
		if (is("gesture_rhand_weight"))
			return sscanf_s(v, "%f", &g_gs.rhWeight) == 1 && g_gs.rhWeight >= 0;
		if (is("gesture_rhand_nodes"))
		{
			unsigned r, a;
			if (sscanf_s(v, "%u,%u", &r, &a) != 2 || r < 176 || r > 196 || a < 1 || a + 2 > 172)
				return false;
			g_gs.rhNodes[0] = r, g_gs.rhNodes[1] = a, g_gs.rhNodes[2] = a + 1, g_gs.rhNodes[3] = a + 2;
			return true;
		}
		if (is("gesture_item_joints"))
			return (g_gs.itemJoints = atoi(v) != 0), true;
		if (is("gesture_test"))
			return strncpy_s(g_gs.test, v, _TRUNCATE), true;
		if (is("gesture_nodes"))
		{
			unsigned a, b;
			if (sscanf_s(v, "%u,%u", &a, &b) != 2 || a == b || a < 1 || b < 1 || a > 172 || b > 172)
				return false;
			g_gs.nodes[0] = a, g_gs.nodes[1] = b;
			return true;
		}
		known = false;
		return true;
	}

	// ---- commands from script ----------------------------------------------------------------------------------------------
	std::mutex g_gsLock;
	char g_gsInbox[16][256];
	int g_gsInHead, g_gsInCount;

	void GestureEnqueue(const char *text)
	{
		std::lock_guard<std::mutex> lock(g_gsLock);
		if (g_gsInCount == 16)
		{
			Log("gesture: command dropped (16 waiting): '%s'", text);
			return;
		}
		strncpy_s(g_gsInbox[(g_gsInHead + g_gsInCount++) % 16], text, _TRUNCATE);
	}
	bool GestureDequeue(char *out, size_t n)
	{
		std::lock_guard<std::mutex> lock(g_gsLock);
		if (!g_gsInCount)
			return false;
		strncpy_s(out, n, g_gsInbox[g_gsInHead], _TRUNCATE);
		g_gsInHead = (g_gsInHead + 1) % 16, g_gsInCount--;
		return true;
	}

	const char *GsSlText(uint32_t id)
	{
		const uint8_t *sl = *At<uint8_t *>(kSLTable);
		return id && sl ? reinterpret_cast<const char *>(sl + 28 * static_cast<size_t>(id) + 4) : nullptr;
	}

	using GsBuiltin = void (*)(uint64_t, uint64_t);
	GsBuiltin g_gsOrigSetDvar;
	std::atomic<int> g_gsCalls;

	// The CSC SetDvar, wrapped. Arguments are read exactly as the engine's SetDvar reads them (it starts with the same call).
	void GestureSetDvarHook(uint64_t a, uint64_t b)
	{
		if (g_gsRetailApi)
		{
			// as retail's SetDvar: Scr_GetString(1, 0) first (it raises the script error itself when there is no argument)
			auto getString = reinterpret_cast<const char *(*)(int, int)>(g_base + kGsScrGetString);
			const char *name = getString(1, 0);
			if (name && _stricmp(name, "wt_gesture") == 0)
			{
				if (reinterpret_cast<int (*)(int, int)>(g_base + kGsScrGetType)(1, 1) == 3)
				{
					Log("gesture: SetDvar(\"wt_gesture\", <localized string>) ignored: pass a plain string");
					return;
				}
				const char *value = getString(1, 1);
				g_gsCalls++;
				GestureEnqueue(value ? value : "");
				return;
			}
			g_gsOrigSetDvar(a, b);
			return;
		}
		if (*At<uint32_t>(kGsNumParams) >= 2)
		{
			auto getConst = reinterpret_cast<uint32_t (*)(int, int)>(g_base + kGsScrGetConstString);
			const char *name = GsSlText(getConst(1, 0));
			if (name && _stricmp(name, "wt_gesture") == 0)
			{
				const uint8_t *top = *At<uint8_t *>(kGsStackTop);
				if (top && *reinterpret_cast<const int32_t *>(top - 8) == 3)
				{
					Log("gesture: SetDvar(\"wt_gesture\", <localized string>) ignored: pass a plain string");
					return;
				}
				const char *value = GsSlText(getConst(1, 1));
				g_gsCalls++;
				GestureEnqueue(value ? value : "");
				return;
			}
		}
		g_gsOrigSetDvar(a, b);
	}

	// ---- per-frame state ---------------------------------------------------------------------------------------------------
	enum GsEnd { kGsEndOut, kGsEndHold, kGsEndLoop };
	struct GsAnim
	{
		char name[96] = {};
		const uint8_t *parts = nullptr;
		const uint8_t *rhParts = nullptr;  // <name>_rhand when loaded: the gun's additive while this plays
		float blend = 0.2f, rate = 1, out = 0.2f;
		int end = kGsEndOut;
		char mask[64] = {};
	};
	enum GsPhase { kGsIdle, kGsFreeing, kGsLive, kGsReleasing };
	struct GsSlot
	{
		int phase = kGsIdle;
		GsAnim a;
		float t = 0, w = 0, target = 0, speed = 0;  // time 0..1, coverage share 0..1 and where it is going (per second)
		bool ended = false;
		uint32_t maskId = 0;    // the bone map we made (info+0x30 holds it while the info lives)
		const uint8_t *origParts = nullptr;
		bool swapped = false;   // the entry holds our parts, origParts holds the build's
		bool masked = false;
	};
	struct GsState
	{
		int variant = -1;
		void *dobj = nullptr;
		uint8_t *tree = nullptr, *xa = nullptr;
		GsSlot s[2];
		int cur = -1;           // the slot the newest command plays on
		GsAnim queue[8];
		int queued = 0;
		double last = -1;
		// bone masks by (DObj, name): the hip and ADS DObjs (BO3 swaps them) can order their bones apart
		void *maskDobj[8] = {};
		char maskName[8][64] = {};
		uint32_t maskBits[8][12] = {};
		int maskNext = 0;
		double testAt = -1;
		bool testDone = false;
		// the rhand additive: root R (a spare juke leaf made an additive blend under node 0) over leaves L0, L0+1
		struct RhLeaf
		{
			const uint8_t *entryParts = nullptr;  // what we wrote into the leaf's entry (nullptr: the build's)
			const uint8_t *origParts = nullptr;
			bool swapped = false;
		} rh[3];
		int rhBound = 0;  // 0 not yet, 1 bound, -1 refused for this tree
	} g_gsState;

	uint8_t *GsXaEntry(uint8_t *xa, uint32_t n) { return xa + kXaEntries + kXaStride * n; }

	void GsMaskItemJoints(uint8_t *dobj, uint32_t bits[12]);  // below, with the item models
	void GsMaskOnlyArmsAndItems(uint8_t *dobj, uint32_t bits[12]);  // below

	// Model bones under (and including) a root bone, as a bit set like the map's mask (MSB first in each u32).
	bool GsBuildMask(void *dobj, const char *spec, uint32_t bits[12])
	{
		memset(bits, 0, 12 * sizeof(uint32_t));
		static const char *const kLeft[] = {"j_clavicle_le", "j_shoulder_le"};
		static const char *const kRight[] = {"j_clavicle_ri", "j_shoulder_ri"};
		const char *const *roots = nullptr;
		const char *one[1] = {spec};
		int count = 1;
		if (!_stricmp(spec, "left"))
			roots = kLeft, count = 2;
		else if (!_stricmp(spec, "right"))
			roots = kRight, count = 2;
		else
			roots = one;
		auto *d = static_cast<uint8_t *>(dobj);
		const int16_t numBones = *reinterpret_cast<int16_t *>(d + kDObjNumBones);
		if (numBones <= 0 || numBones > kGsMaxBones)
			return false;
		// scr string ids, made once per name (SL_GetString adds a reference each call)
		static char s_names[16][64];
		static uint32_t s_ids[16];
		static int s_named;
		auto nameId = [](const char *n) -> uint32_t {
			for (int i = 0; i < s_named; i++)
				if (!_stricmp(s_names[i], n))
					return s_ids[i];
			const uint32_t id = SlString(n, 0);
			if (s_named < 16)
				strcpy_s(s_names[s_named], n), s_ids[s_named++] = id;
			return id;
		};
		int16_t root = -1;
		for (int i = 0; i < count && root < 0; i++)  // the first that exists (clavicle, else shoulder)
			root = IkBone(dobj, nameId(roots[i]));
		if (root < 0)
		{
			Log("gesture: mask '%s': %s not in the viewmodel", spec, roots[0]);
			return false;
		}
		static int16_t parent[kGsMaxBones];
		if (!IkBuildParents(d, numBones, parent))
			return false;
		int n = 0;
		for (int b = 0; b < numBones; b++)
			for (int p = b, depth = 0; p >= 0 && depth < 64; p = parent[p], depth++)
				if (p == root)
				{
					bits[b >> 5] |= 0x80000000u >> (b & 31);
					n++;
					break;
				}
		GsMaskOnlyArmsAndItems(d, bits);
		if (!g_gs.itemJoints)
			GsMaskItemJoints(d, bits);
		if (g_gs.debug)
		{
			Log("gesture: mask '%s' = bone %d (%s) and %d bone(s) under it, of %d", spec, root, count == 2 ? roots[0] : spec, n - 1,
			    numBones);
			// the rig the gestures land on: the DObj's models and the chain above the mask's root (for porting tools)
			const int numModels = d[kDObjNumModels];
			auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(d + kDObjModels);
			auto boneName = [&](int b) -> const char * {
				for (int m = 0, start = 0; ms && m < numModels; m++)
				{
					const uint8_t *xm = ms[m];
					if (!xm || !FastReadable(xm, 0x18))
						return "?";
					const int nb = xm[0x08];
					if (b < start + nb)
					{
						const uint32_t *names = *reinterpret_cast<const uint32_t *const *>(xm + 0x10);
						const char *t = names && FastReadable(names + (b - start), 4) ? GsSlText(names[b - start]) : nullptr;
						return t && FastReadable(t, 1) ? t : "?";
					}
					start += nb;
				}
				return "?";
			};
			for (int m = 0; ms && m < numModels && FastReadable(ms, numModels * 8); m++)
			{
				const char *mn = ms[m] && FastReadable(ms[m], 8) ? *reinterpret_cast<const char *const *>(ms[m]) : nullptr;
				Log("gesture: viewmodel model %d: %s (%d bones)", m, mn && FastReadable(mn, 1) ? mn : "?", ms[m] ? ms[m][0x08] : 0);
			}
			char chain[512] = {};
			for (int p = root, depth = 0; p >= 0 && depth < 16; p = parent[p], depth++)
			{
				strncat_s(chain, boneName(p), _TRUNCATE);
				strncat_s(chain, parent[p] >= 0 ? " <- " : "", _TRUNCATE);
			}
			Log("gesture: mask root chain: %s", chain);
			char under[1024] = {};
			for (int b = 0; b < numBones; b++)
				if (bits[b >> 5] & (0x80000000u >> (b & 31)))
				{
					strncat_s(under, boneName(b), _TRUNCATE);
					strncat_s(under, " ", _TRUNCATE);
				}
			Log("gesture: mask bones: %s", under);
		}
		return n > 0;
	}

	const uint32_t *GsMask(GsState &st, void *dobj, const char *spec)
	{
		for (int i = 0; i < 8; i++)
			if (st.maskDobj[i] == dobj && !_stricmp(st.maskName[i], spec))
				return st.maskBits[i];
		const int i = st.maskNext;
		st.maskDobj[i] = nullptr;
		if (!GsBuildMask(dobj, spec, st.maskBits[i]))
			return nullptr;  // not cached: tried again next time
		st.maskDobj[i] = dobj;
		strcpy_s(st.maskName[i], spec);
		st.maskNext = (i + 1) % 8;
		return st.maskBits[i];
	}

	// Replaces the info's anim->model bone map with one where only the mask's bones are driven. Returns the new map id.
	uint32_t GsMaskInfo(uint8_t *info, const uint32_t mask[12], const char *anim)
	{
		const uint32_t old = *reinterpret_cast<uint32_t *>(info + kGsInfoMap);
		uint8_t *sl = *At<uint8_t *>(kSLTable);
		if (!old || !sl)
			return 0;
		uint8_t *entry = sl + 28 * static_cast<size_t>(old);
		const uint8_t *text = entry + 4;
		const uint16_t count = *reinterpret_cast<const uint16_t *>(text + 48);
		const size_t len = 2 * static_cast<size_t>(count) + 52;
		if (!FastReadable(text, len) || count == 0 || count > 1024)
			return 0;
		uint8_t buf[2 * 1024 + 52];
		memcpy(buf, text, len);
		auto *bits = reinterpret_cast<uint32_t *>(buf);
		auto *map = reinterpret_cast<uint16_t *>(buf + 50);
		int kept = 0, dropped = 0;
		for (int i = 0; i < count; i++)
		{
			const uint16_t m = map[i];
			if (m == kGsNoBone)
				continue;
			const bool keep = !(m & 0x8000) && m < kGsMaxBones && (mask[m >> 5] & (0x80000000u >> (m & 31)));
			if (keep)
			{
				kept++;
				continue;
			}
			if (!(m & 0x8000) && m < kGsMaxBones)
				bits[m >> 5] &= ~(0x80000000u >> (m & 31));
			map[i] = kGsNoBone;
			dropped++;
		}
		if (!kept)
		{
			Log("gesture: '%s' animates none of the mask's bones: nothing to play", anim);
			return 0;
		}
		const uint32_t id = reinterpret_cast<uint32_t (*)(const void *, uint32_t, uint32_t, uint32_t)>(g_base + kGsSLGetStringOfSize)(
		    buf, 0, static_cast<uint32_t>(len), kGsSLMapType);
		if (!id)
			return 0;
		*reinterpret_cast<uint32_t *>(info + kGsInfoMap) = id;
		// release the old one as the info free does
		if (g_gsRetailApi)
			reinterpret_cast<void (*)(uint64_t, uint32_t)>(g_base + kGsSLRemoveRef)(old, static_cast<uint32_t>(len));
		else if (!(_InterlockedDecrement(reinterpret_cast<volatile long *>(entry)) << 16))
			reinterpret_cast<void (*)(uint32_t, void *, uint64_t)>(g_base + kGsSLFree)(old, entry, len);
		if (g_gs.debug)
			Log("gesture: '%s': bone map %u -> %u: %d anim bone(s) kept, %d dropped", anim, old, id, kept, dropped);
		return id;
	}

	// The slot's info drives only its mask's bones (its map is ours). False when that can't be done.
	bool GsRemaskSlot(GsState &st, GsSlot &s, uint8_t *info, void *dobj)
	{
		if (!_stricmp(s.a.mask, "none") || *reinterpret_cast<uint32_t *>(info + kGsInfoMap) == s.maskId)
			return true;
		const uint32_t *mask = GsMask(st, dobj, s.a.mask);
		const uint32_t id = mask ? GsMaskInfo(info, mask, s.a.name) : 0;
		if (id)
			s.maskId = id;
		return id != 0;
	}

	uint8_t *GsInfo(uint8_t *tree, uint32_t node)
	{
		const uint32_t i = Engine().getInfo(tree, node);
		return i ? At<uint8_t>(kXAnimInfo + 0x58 * i) : nullptr;
	}

	// The gun's base weight: the weighted base children of node 0 (nodes 1..175), ours left out.
	float GsBaseWeight(uint8_t *tree)
	{
		uint32_t root = *reinterpret_cast<uint32_t *>(tree + kGsTreeRootInfo);
		if (!root)
			return 0;
		float s = 0;
		uint32_t i = *reinterpret_cast<uint32_t *>(At<uint8_t>(kXAnimInfo + 0x58 * root) + kGsInfoChild);
		for (int guard = 0; i && guard < 256; guard++)
		{
			const uint8_t *info = At<uint8_t>(kXAnimInfo + 0x58 * i);
			const uint32_t node = *reinterpret_cast<const uint32_t *>(info + kGsInfoNode);
			if (node >= 1 && node <= 175 && node != g_gs.nodes[0] && node != g_gs.nodes[1])
				s += *reinterpret_cast<const float *>(info + kGsInfoWeight);
			i = *reinterpret_cast<const uint32_t *>(info + kGsInfoNext);
		}
		return s;
	}

	// ---- command parsing ---------------------------------------------------------------------------------------------------
	// <name>_rhand, the gun's additive for this gesture (MW's per-gesture right-hand layer), when it is loaded.
	void GsFindRhand(GsAnim &a)
	{
		a.rhParts = nullptr;
		if (!g_gs.rhand)
			return;
		char rh[112];
		snprintf(rh, sizeof(rh), "%s_rhand", a.name);
		const uint8_t *p = IntFindParts(rh);
		if (p && FastReadable(p, 0x58) && *reinterpret_cast<const float *>(p + 0x54) > 0)
			a.rhParts = p;
	}

	bool GsParseAnim(char *rest, GsAnim &a)
	{
		char *ctx = nullptr;
		char *name = strtok_s(rest, " \t", &ctx);
		if (!name)
			return false;
		strncpy_s(a.name, name, _TRUNCATE);
		a.blend = a.out = g_gs.blend;
		strcpy_s(a.mask, g_gs.mask);
		for (char *t = strtok_s(nullptr, " \t", &ctx); t; t = strtok_s(nullptr, " \t", &ctx))
		{
			char *eq = strchr(t, '=');
			if (!eq)
			{
				Log("gesture: '%s': option '%s' isn't key=value", a.name, t);
				continue;
			}
			*eq++ = 0;
			if (!_stricmp(t, "blend"))
				a.blend = static_cast<float>(atof(eq));
			else if (!_stricmp(t, "out"))
				a.out = static_cast<float>(atof(eq));
			else if (!_stricmp(t, "rate"))
				a.rate = static_cast<float>(atof(eq));
			else if (!_stricmp(t, "mask"))
				strncpy_s(a.mask, eq, _TRUNCATE);
			else if (!_stricmp(t, "end"))
				a.end = !_stricmp(eq, "hold") ? kGsEndHold : !_stricmp(eq, "loop") ? kGsEndLoop : kGsEndOut;
			else
				Log("gesture: '%s': unknown option '%s'", a.name, t);
		}
		a.parts = IntFindParts(a.name);
		if (!a.parts || !FastReadable(a.parts, 0x58) || *reinterpret_cast<const float *>(a.parts + 0x54) <= 0)
		{
			Log("gesture: xanim '%s' isn't loaded (it must be in the map's zone)", a.name);
			return false;
		}
		GsFindRhand(a);
		return true;
	}

	void GsStartSlot(GsState &st, int k, const GsAnim &a, double now);

	// list [<text>]: logs the loaded xanims whose name contains the text (up to 300), to find names to play.
	void GsList(const char *filter, bool models = false)
	{
		XAssetPool *pools = FindAssetPools();
		if (!pools)
			return;
		const XAssetPool &p = pools[models ? 4 : kIntXAnimPartsType];  // 4: xmodel
		if (!p.pool || p.itemSize < (models ? 0x20u : 0x58u) || p.itemSize > 0x1000 || p.itemCount <= 0)
			return;
		char want[96];
		strncpy_s(want, filter, _TRUNCATE);
		want[strcspn(want, " \t")] = 0;
		_strlwr_s(want);
		ReadCache rc;
		int shown = 0, total = 0;
		for (int i = 0; i < p.itemCount; i++)
		{
			const uint8_t *item = p.pool + static_cast<size_t>(p.itemSize) * i;
			const char *n = *reinterpret_cast<const char *const *>(item);
			if (!n || (reinterpret_cast<const uint8_t *>(n) >= p.pool &&
			           reinterpret_cast<const uint8_t *>(n) < p.pool + static_cast<size_t>(p.itemSize) * p.itemCount) ||
			    !rc.Readable(n, 96))
				continue;
			char low[96];
			strncpy_s(low, n, _TRUNCATE);
			_strlwr_s(low);
			if (want[0] && !strstr(low, want))
				continue;
			total++;
			if (shown < 300)
			{
				shown++;
				if (models)
					Log("gesture: models: %s (%d bones)", n, item[0x08]);
				else
					Log("gesture: list: %s (%.2f s)", n, *reinterpret_cast<const float *>(item + 0x54) > 0 ? 1.0f / *reinterpret_cast<const float *>(item + 0x54) : 0.0f);
			}
		}
		Log("gesture: %s '%s': %d %s%s", models ? "models" : "list", want, total, models ? "xmodel(s)" : "xanim(s)",
		    total > shown ? " (first 300 shown)" : "");
	}

	void GsStop(GsState &st, float blend)
	{
		st.queued = 0;
		for (GsSlot &s : st.s)
			if (s.phase == kGsLive || s.phase == kGsFreeing)
			{
				s.target = 0;
				s.speed = blend > 0 ? 1.0f / blend : 1e6f;
			}
	}

	void GsPlay(GsState &st, const GsAnim &a, double now)
	{
		// the slot that isn't the current one (or the one with less weight)
		int k = st.cur < 0 ? 0 : 1 - st.cur;
		if (st.s[k].phase != kGsIdle && st.cur >= 0 && st.s[st.cur].w < st.s[k].w)
			k = st.cur;
		GsStartSlot(st, k, a, now);
	}

	void GsCommand(GsState &st, const char *text, double now)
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
			if (g_gs.debug)
				Log("gesture: command '%s %s'", cmd, rest);
			if (!_stricmp(cmd, "stop"))
			{
				float blend = g_gs.blend;
				if (const char *b = strstr(rest, "blend="))
					blend = static_cast<float>(atof(b + 6));
				GsStop(st, blend);
			}
			else if (!_stricmp(cmd, "play") || !_stricmp(cmd, "then"))
			{
				GsAnim a;
				if (!GsParseAnim(rest, a))
					continue;
				// still running: a gesture that hasn't reached its end (a held one that has is waiting for exactly this)
				const bool playing = st.cur >= 0 && st.s[st.cur].phase != kGsIdle && st.s[st.cur].target > 0 && !st.s[st.cur].ended;
				if (!_stricmp(cmd, "then") && (playing || st.queued))
				{
					if (st.queued < 8)
						st.queue[st.queued++] = a;
					else
						Log("gesture: queue full, '%s' dropped", a.name);
				}
				else
				{
					st.queued = 0;
					GsPlay(st, a, now);
				}
			}
			else if (!_stricmp(cmd, "list"))
				GsList(rest);
			else if (!_stricmp(cmd, "models"))
				GsList(rest, true);
			else if (!_stricmp(cmd, "rhtest"))
			{
				char nm[96] = {};
				sscanf_s(rest, "%95s", nm, (unsigned)sizeof(nm));
				g_gsRhTest = nm[0] && strcmp(nm, "off") ? IntFindParts(nm) : nullptr;
				Log("gesture: rhtest '%s' -> %p", nm, g_gsRhTest);
			}
			else if (!_stricmp(cmd, "dumpitem"))
				g_gsDumpItem = true;  // next frame, from the skeleton the engine last built
			else
				Log("gesture: unknown command '%s' (play, then, stop, list)", cmd);
		}
	}

	// ---- slots -------------------------------------------------------------------------------------------------------------
	void GsStartSlot(GsState &st, int k, const GsAnim &a, double)
	{
		GsSlot &s = st.s[k];
		const uint32_t node = g_gs.nodes[k];
		if (st.cur >= 0 && st.cur != k)
		{
			GsSlot &o = st.s[st.cur];
			o.target = 0;
			o.speed = a.blend > 0 ? 1.0f / a.blend : 1e6f;
		}
		st.cur = k;
		s.a = a;
		s.t = 0;
		s.ended = false;
		s.masked = false;
		s.target = 1;
		s.speed = a.blend > 0 ? 1.0f / a.blend : 1e6f;
		// The entry can only take new parts while the node has no info.
		if (GsInfo(st.tree, node))
		{
			Engine().setGoal(st.dobj, node, 0.0f, 0.0f, 0.0f, 0, 0, 0);
			s.w = 0;
			s.phase = kGsFreeing;
		}
		else
			s.phase = kGsFreeing;  // written on this frame's slot pass
		if (g_gs.debug)
			Log("gesture: '%s' on node %u (blend %.2f, rate %.2f, end %s, mask %s)", a.name, node, a.blend, a.rate,
			    a.end == kGsEndHold ? "hold" : a.end == kGsEndLoop ? "loop" : "out", a.mask);
	}

	void GsResetState(GsState &st)
	{
		for (GsSlot &s : st.s)
			s = GsSlot{};
		st.cur = -1;
		st.queued = 0;
	}

	void GsDropAll(GsState &st)
	{
		if (st.tree && st.dobj)
			for (int k = 0; k < 2; k++)
				if (st.s[k].phase != kGsIdle)
					Engine().setGoal(st.dobj, g_gs.nodes[k], 0.0f, 0.0f, 0.0f, 0, 0, 0);
		// The entries are put back when the nodes are free (GsSlotFrame); a tree change rebuilds them anyway.
		for (int k = 0; k < 2; k++)
			if (st.s[k].phase != kGsIdle)
			{
				st.s[k].phase = kGsReleasing;
				st.s[k].w = st.s[k].target = 0;
			}
		st.cur = -1;
		st.queued = 0;
	}

	constexpr int kGsStReady = 0, kGsStRaise = 1, kGsStQuickDrop = 4, kGsStPrepare = 38, kGsStThrow = 39, kGsStHold = 42,
	              kGsStEnd = 43;
	constexpr size_t kGsPsFlags18 = 0x18, kGsPsWeapTime = 0x54, kGsPsFireDelay = 0x58, kGsPsWeapAnim = 0x64, kGsPsOffhand = 0x298;

	struct GsGrenadeRun
	{
		const GsGrenadeCfg *cfg = nullptr;  // non-null: a gesture grenade is on
		int lastState = -1;
		uint16_t idleAnim = 0;              // the ps anim the gun last idled on (fed to the viewmodel while on)
		uint64_t gun = 0;                   // the held weapon then (ps+0x2C0 is none from prepare until the raise)
		bool haveIdle = false;
		bool thrown = false;
		// what the ps held before we wrote it (put back at the end of the after-hook)
		bool swapped = false;
		int32_t realState = 0;
		uint16_t realAnim = 0;
		uint64_t realWeapon = 0;
		uint8_t *ps = nullptr;              // the predicted ps the viewmodel is built from (the before-hook's)
		bool item = false;                  // the grenade's item model shows (pull .. release)
		double releaseAt = 0;
	} g_gsGr;

	// BG_GetViewmodelWeapon (0x1427A79C0; retail 0x142657E30, same bytes) is detoured: while a gesture grenade is on it
	// returns the gun for the predicted ps, except to callers in the BG / pmove code (kGsBgLo..kGsBgHi: client prediction
	// must see what the server sees). The viewmodel's models / DObj are set up from it outside CG_UpdateViewWeaponAnim, so
	// showing the ps READY around that call alone left no viewmodel at all during the offhand.
	uintptr_t kGsBgViewmodelWeapon = 0x27A79C0;
	uintptr_t kGsBgLo = 0x2740000, kGsBgHi = 0x2800000;  // PM_* / BG_* (PM_CheckJump 0x274C280 .. BG_MoveScale 0x27D2640)
	using GsVmWeaponFn = uint64_t (*)(uint8_t *);
	GsVmWeaponFn g_gsOrigVmWeapon;

	uint64_t GsViewmodelWeaponHook(uint8_t *ps)
	{
		const GsGrenadeRun &g = g_gsGr;
		if (g.cfg && ps && ps == g.ps)
		{
			const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress()) - reinterpret_cast<uintptr_t>(g_base);
			if (from < kGsBgLo || from >= kGsBgHi)
				return g.gun;
		}
		return g_gsOrigVmWeapon(ps);
	}

	bool GsHookViewmodelWeapon()
	{
		static const uint8_t kHead[6] = {0xF6, 0x41, 0x18, 0x02, 0x74, 0x1B};  // test byte [rcx+18h], 2; je +1Bh
		uint8_t *fn = At<uint8_t>(kGsBgViewmodelWeapon);
		if (!CodeMatches(kGsBgViewmodelWeapon, kHead, 6))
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
		memcpy(p + 6, &back, 8), p += 14;
		uint8_t *jump = stub + 48;                                       // the hook's jump
		jump[0] = 0xFF, jump[1] = 0x25, memset(jump + 2, 0, 4);
		void *hook = reinterpret_cast<void *>(&GsViewmodelWeaponHook);
		memcpy(jump + 6, &hook, 8);
		g_gsOrigVmWeapon = reinterpret_cast<GsVmWeaponFn>(stub);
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

	void GsItemsFrame(uint8_t *dobj, double now);  // the grenade item models' visibility (below)

	// ---- the rhand additive ------------------------------------------------------------------------------------------------
	// MW gestures come with a <name>_rhand clip: an additive for the gun (tag_weapon, j_clavicle_ri, tag_camera dip / sway while
	// the left hand is away). It plays here as an additive layer, the way bo3_slots.h makes its layers: a spare juke leaf R
	// (186 by default, unused unless a gun's slot / jog lines take it) becomes an additive blend under node 0 with two
	// contiguous leaves L0 / L0+1 (171 / 172: the dual-wield left gun's reload slots, which no single gun plays), one per
	// gesture slot. A leaf takes its clip's parts while it has no info, plays at the gesture's time (rate 0, time set), and its
	// weight is that gesture's share of the crossfade; R's weight is the gestures' coverage x gesture_rhand_weight.
	bool GsRhandBind(GsState &st, uint8_t *tree, uint8_t *xa, void *dobj)
	{
		const uint32_t R = g_gs.rhNodes[0];
		bool ours = XaKids(xa, R) == 3 && XaFlags(xa, R) == 0x10 && XaFirst(xa, R) == g_gs.rhNodes[1] && XaParent(xa, R) == 0;
		bool orig = XaKids(xa, R) == 0 && XaParent(xa, R) == kJukeRootNode;
		for (int i = 1; i <= 3; i++)
		{
			const uint32_t L = g_gs.rhNodes[i];
			ours &= XaKids(xa, L) == 0 && XaParent(xa, L) == R;
			orig &= XaKids(xa, L) == 0 && XaParent(xa, L) == 0;
		}
		if (ours)
			return true;
		if (!orig)
		{
			st.rhBound = -1;
			Log("gesture: rhand nodes %u / %u..%u aren't as the build leaves them on this gun (a slot / jog / slide line uses "
			    "them?): no rhand additive here", R, g_gs.rhNodes[1], g_gs.rhNodes[3]);
			return false;
		}
		bool busy = GsInfo(tree, R) != nullptr;
		for (int i = 1; i <= 3; i++)
			busy |= GsInfo(tree, g_gs.rhNodes[i]) != nullptr;
		if (busy)
		{
			// infos made under the old parents: let them go (weight 0 frees them on the advance) and try next frame
			Engine().setGoal(dobj, R, 0.0f, 0.0f, 1.0f, 0, 0, 0);
			for (int i = 1; i <= 3; i++)
				Engine().setGoal(dobj, g_gs.rhNodes[i], 0.0f, 0.0f, 0.0f, 0, 0, 0);
			return false;
		}
		uint8_t *e = XaEntry(xa, R);
		*reinterpret_cast<uint16_t *>(e + 0x02) = 3;                                                // three children (a blend)
		*reinterpret_cast<uint64_t *>(e + 0x10) = 0x10ull | static_cast<uint64_t>(g_gs.rhNodes[1]) << 16;  // additive, first child
		*reinterpret_cast<uint16_t *>(e + 0x08) = 0;                                                // under node 0, after 1..175
		for (int i = 1; i <= 3; i++)
			*reinterpret_cast<uint16_t *>(XaEntry(xa, g_gs.rhNodes[i]) + 0x08) = static_cast<uint16_t>(R);
		if (g_gs.debug)
			Log("gesture: rhand additive bound: root %u -> leaves %u..%u", R, g_gs.rhNodes[1], g_gs.rhNodes[3]);
		return true;
	}

	// One frame of the rhand layer: per leaf the clip to hold (nullptr = none), its weight in the layer and its time (0..1),
	// and the layer's weight. A leaf takes another clip only while it has no info (it is zeroed for a frame first).
	void GsRhandDrive(GsState &st, uint8_t *tree, uint8_t *xa, void *dobj, const uint8_t *const parts[3], const float w[3],
	                  const float t[3], float rootW)
	{
		bool any = false;
		for (int k = 0; k < 3; k++)
			any |= parts[k] || st.rh[k].entryParts;
		if (!any)
			return;
		if (st.rhBound == 0)
		{
			if (!GsRhandBind(st, tree, xa, dobj))
				return;
			st.rhBound = 1;
		}
		for (int k = 0; k < 3; k++)
		{
			GsState::RhLeaf &leaf = st.rh[k];
			const uint32_t L = g_gs.rhNodes[1 + k];
			uint8_t *entry = XaEntry(xa, L);
			if (leaf.entryParts != parts[k])
			{
				if (GsInfo(tree, L))
				{
					Engine().setGoal(dobj, L, 0.0f, 0.0f, 0.0f, 0, 0, 0);  // freed on the advance; the clip goes in next frame
					continue;
				}
				if (!leaf.swapped)
					leaf.origParts = *reinterpret_cast<const uint8_t **>(entry + 0x10), leaf.swapped = true;
				*reinterpret_cast<const uint8_t **>(entry + 0x10) = parts[k] ? parts[k] : leaf.origParts;
				leaf.entryParts = parts[k];
				if (!parts[k])
					leaf.swapped = false;
			}
			if (!parts[k] || w[k] < 0.001f)
			{
				Engine().setGoal(dobj, L, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				continue;
			}
			Engine().setGoal(dobj, L, w[k], 0.0f, 0.0f, 0, 0, 0);
			uint8_t *info = GsInfo(tree, L);
			if (info && *reinterpret_cast<const uint8_t *const *>(info + kGsInfoParts) == parts[k])
				LocoSetTime(dobj, L, t[k] < 0.9999f ? (t[k] > 0 ? t[k] : 0.0f) : 0.9999f);
		}
		const float rw = rootW * g_gs.rhWeight;
		Engine().setGoal(dobj, g_gs.rhNodes[0], rw < 0.001f ? 0.0f : rw, 0.0f, 1.0f, 0, 0, 0);
	}

	// The slide's _rhand clips (names from bo3_slide.h), by name once.
	const uint8_t *GsSlideRhandParts(int i)
	{
		static const uint8_t *s_parts[3];
		static char s_names[3][96];
		if (strcmp(s_names[i], g_slRhandNames[i]) != 0)
		{
			strcpy_s(s_names[i], g_slRhandNames[i]);
			s_parts[i] = IntFindParts(g_slRhandNames[i]);
			if (s_parts[i] && !(FastReadable(s_parts[i], 0x58) && *reinterpret_cast<const float *>(s_parts[i] + 0x54) > 0))
				s_parts[i] = nullptr;
			if (!s_parts[i])
				Log("gesture: slide rhand '%s' isn't loaded (no gun / right-hand motion for that part of the slide)", g_slRhandNames[i]);
		}
		return s_parts[i];
	}

	// Who drives the layer this frame: a playing gesture (its two slots on leaves 0 / 1), else the slide (in / loop / out).
	void GsRhandFrame(GsState &st, uint8_t *tree, uint8_t *xa, void *dobj, float share)
	{
		if (!g_gs.rhand || st.rhBound < 0)
			return;
		const uint8_t *parts[3] = {};
		float w[3] = {}, t[3] = {};
		float rootW = 0;
		bool gesture = false;
		for (int k = 0; k < 2; k++)
			gesture |= st.s[k].phase != kGsIdle;
		if (gesture || g_gsRhTest)
		{
			float cover = 0;
			for (int k = 0; k < 2; k++)
			{
				const GsSlot &s = st.s[k];
				const bool test = k == 0 && g_gsRhTest;
				if (test)
					parts[k] = g_gsRhTest, w[k] = 1, t[k] = 0.3f, cover += 1;
				else if (s.phase == kGsLive && s.a.rhParts && s.w > 0)
				{
					parts[k] = s.a.rhParts;
					w[k] = share > 0 ? s.w / share : 0.0f;
					if (w[k] < 0.0011f)
						w[k] = 0.0011f;
					t[k] = s.t;
					cover += s.w;
				}
			}
			rootW = cover > 1 ? 1.0f : cover;
		}
		else if (g_slRhand.active)
		{
			for (int i = 0; i < 3; i++)
			{
				const uint8_t *p = g_slRhand.leafW[i] > 0.001f ? GsSlideRhandParts(i) : nullptr;
				if (!p)
					continue;
				const float freq = *reinterpret_cast<const float *>(p + 0x54);
				double f = g_slRhand.elapsed[i] * freq;
				f = i == 1 ? f - floor(f) : (f > 1 ? 1.0 : f);  // the loop loops; in / out hold their last frame
				parts[i] = p, w[i] = g_slRhand.leafW[i], t[i] = static_cast<float>(f);
			}
			rootW = g_slRhand.rootW;
		}
		GsRhandDrive(st, tree, xa, dobj, parts, w, t, rootW);
	}
	void GsDumpItem(uint8_t *dobj);                 // the 'dumpitem' command (below)

	void GestureVmFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		GsState &st = g_gsState;
		const int state = g_gsGr.swapped ? g_gsGr.realState : *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
		if (g_gs.debug >= 2)  // the weapon-state trace (the real values: GestureBeforeAnim may show the viewmodel another)
		{
			static int s_state = -1, s_anim = -1;
			static uint8_t s_flag = 0xFF;
			const int anim = g_gsGr.swapped ? g_gsGr.realAnim : *reinterpret_cast<uint16_t *>(ps + 0x64);
			const uint8_t flag = ps[0x18];
			if (state != s_state || anim != s_anim || flag != s_flag)
			{
				const uint64_t off = *reinterpret_cast<uint64_t *>(ps + 0x298);
				const uint8_t *ov = At<uint8_t *>(kWeaponVariants)[off & 0x1FF];
				const char *on = ov && FastReadable(ov, 8) ? *reinterpret_cast<const char *const *>(ov) : nullptr;
				Log("gesture: trace t %.3f%s state %d -> %d anim 0x%x -> 0x%x flag18 0x%x time54 %d time58 %d offhand %d '%s' vmlast 0x%x node %d",
				    now, g_gsGr.swapped ? " (viewmodel shown READY)" : "", s_state, state, s_anim, anim, flag, *reinterpret_cast<int32_t *>(ps + 0x54), *reinterpret_cast<int32_t *>(ps + 0x58),
				    static_cast<int>(off & 0x1FF), on && FastReadable(on, 1) ? on : "?", *reinterpret_cast<uint16_t *>(vm + 0x36C),
				    *reinterpret_cast<int32_t *>(vm + 0x368));
				s_state = state, s_anim = anim, s_flag = flag;
			}
		}
		if (ViewmodelIsOtherWeapon(ps, vm))
			return;  // a knife melee / an offhand shows another weapon's tree: not ours
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		GsItemsFrame(static_cast<uint8_t *>(dobj), now);
		if (g_gsDumpItem)
		{
			g_gsDumpItem = false;
			GsDumpItem(static_cast<uint8_t *>(dobj));
		}
		uint8_t *tree = dobj ? *reinterpret_cast<uint8_t **>(dobj) : nullptr;
		if (!tree || !FastReadable(tree, 16))
			return;
		uint8_t *xa = *reinterpret_cast<uint8_t **>(tree);
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		float dt = st.last < 0 ? 0.0f : static_cast<float>(now - st.last);
		dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
		st.last = now;

		if (variant != st.variant || tree != st.tree || xa != st.xa)
		{
			// Another gun or tree: whatever played is gone (a new tree is built from the slot names; the old one isn't ours).
			if (st.cur >= 0 && g_gs.debug)
				Log("gesture: weapon / tree changed (variant %d -> %d): gesture dropped", st.variant, variant);
			GsResetState(st);
			st.variant = variant, st.tree = tree, st.xa = xa;
			st.rh[0] = st.rh[1] = st.rh[2] = {};
			st.rhBound = 0;
		}
		st.dobj = dobj;  // the ADS DObj swap keeps the tree: the gesture carries on
		if (!xa || !FastReadable(xa, kXaBytes))
			return;

		if (!g_gs.testDone && g_gs.test[0])
		{
			if (st.testAt < 0)
				st.testAt = now + 1.0;
			else if (now >= st.testAt)
			{
				g_gs.testDone = true;
				Log("gesture: gesture_test: '%s'", g_gs.test);
				GestureEnqueue(g_gs.test);
			}
		}
		char cmd[256];
		while (GestureDequeue(cmd, sizeof(cmd)))
		{
			if (Engine().isDualWield(weapon))
			{
				Log("gesture: '%s' ignored: dual-wield guns use the gesture nodes for the left gun", cmd);
				continue;
			}
			GsCommand(st, cmd, now);
		}

		if (g_gs.reloadStop && state >= 12 && state <= 20 && (st.queued || (st.cur >= 0 && st.s[st.cur].target > 0)))
		{
			if (g_gs.debug)
				Log("gesture: reload (state %d): fading out", state);
			GsStop(st, 0.15f);
		}

		bool any = false;
		for (const GsSlot &s : st.s)
			any |= s.phase != kGsIdle;
		if (!any)
		{
			GsRhandFrame(st, tree, xa, dobj, 0);  // the slide's _rhand, when it is sliding
			return;
		}

		// advance shares and times
		for (int k = 0; k < 2; k++)
		{
			GsSlot &s = st.s[k];
			if (s.phase == kGsIdle || (s.phase == kGsFreeing && s.target > 0))
				continue;  // a share grows only once the leaf plays
			const float step = s.speed * dt;
			s.w = s.w < s.target ? (s.w + step > s.target ? s.target : s.w + step) : (s.w - step < s.target ? s.target : s.w - step);
			if (s.phase != kGsLive)
				continue;
			const float freq = *reinterpret_cast<const float *>(s.a.parts + 0x54);
			s.t += dt * s.a.rate * freq;
			if (s.t >= 1.0f)
			{
				if (s.a.end == kGsEndLoop)
					s.t -= floorf(s.t);
				else
				{
					s.t = 1.0f;
					if (!s.ended)
					{
						s.ended = true;
						if (g_gs.debug)
							Log("gesture: '%s' reached its end (%s)%s", s.a.name, s.a.end == kGsEndHold ? "hold" : "out",
							    k == st.cur && st.queued ? "; next from the queue" : "");
						if (k == st.cur && st.queued)
						{
							GsAnim next = st.queue[0];
							memmove(st.queue, st.queue + 1, sizeof(GsAnim) * --st.queued);
							GsPlay(st, next, now);
						}
						else if (s.a.end == kGsEndOut)
						{
							s.target = 0;
							s.speed = s.a.out > 0 ? 1.0f / s.a.out : 1e6f;
						}
					}
				}
			}
		}

		// weights: coverage F of the masked bones against the gun's base weight
		const float base = GsBaseWeight(tree);
		float share = st.s[0].w + st.s[1].w;
		float F = share > 0.999f ? 0.999f : share;
		const float total = F <= 0 ? 0.0f : (base > 0.001f ? base : 1.0f) * F / (1.0f - F);
		for (int k = 0; k < 2; k++)
		{
			GsSlot &s = st.s[k];
			const uint32_t node = g_gs.nodes[k];
			uint8_t *entry = GsXaEntry(xa, node);
			if (s.phase == kGsFreeing || s.phase == kGsReleasing)
			{
				if (GsInfo(tree, node))
				{
					Engine().setGoal(dobj, node, 0.0f, 0.0f, 0.0f, 0, 0, 0);  // freed on the advance
					continue;
				}
				if (*reinterpret_cast<uint16_t *>(entry + 2) != 0 || *reinterpret_cast<uint16_t *>(entry + 8) != 0)
				{
					Log("gesture: node %u isn't a leaf under node 0 in this tree; gesture '%s' dropped", node, s.a.name);
					s = GsSlot{};
					continue;
				}
				if (s.phase == kGsReleasing || (s.target <= 0 && s.w <= 0))
				{
					if (s.swapped)
						*reinterpret_cast<const uint8_t **>(entry + 0x10) = s.origParts;
					if (g_gs.debug && s.a.name[0])
						Log("gesture: node %u free again ('%s' done)", node, s.a.name);
					s = GsSlot{};
					if (st.cur == k)
						st.cur = -1;
					continue;
				}
				if (!s.swapped)
				{
					s.origParts = *reinterpret_cast<const uint8_t **>(entry + 0x10);
					s.swapped = true;
				}
				*reinterpret_cast<const uint8_t **>(entry + 0x10) = s.a.parts;
				s.phase = kGsLive;
			}
			if (s.phase != kGsLive)
				continue;
			if (s.target <= 0 && s.w <= 0)
			{
				Engine().setGoal(dobj, node, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				s.phase = kGsReleasing;
				continue;
			}
			float wk = share > 0 ? total * s.w / share : 0.0f;
			if (wk < 0.0011f)
				wk = 0.0011f;  // under 0.001 the engine zeroes it and frees the info (and our bone map)
			Engine().setGoal(dobj, node, wk, 0.0f, 0.0f, 0, 0, 0);
			uint8_t *info = GsInfo(tree, node);
			if (!info)
				continue;
			if (*reinterpret_cast<const uint8_t *const *>(info + kGsInfoParts) != s.a.parts)
			{
				Log("gesture: node %u's info holds other parts; '%s' dropped", node, s.a.name);
				Engine().setGoal(dobj, node, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				s.phase = kGsReleasing;
				continue;
			}
			if (!GsRemaskSlot(st, s, info, dobj))
			{
				Engine().setGoal(dobj, node, 0.0f, 0.0f, 0.0f, 0, 0, 0);
				s.phase = kGsReleasing;
				continue;
			}
			LocoSetTime(dobj, node, s.t < 0.9999f ? s.t : 0.9999f);
		}
		GsRhandFrame(st, tree, xa, dobj, share);
		if (g_gs.debug)
		{
			static double s_next;
			if (now >= s_next)
			{
				s_next = now + 0.5;
				Log("gesture: base %.3f, F %.3f, total %.2f; node %u: phase %d w %.2f t %.3f; node %u: phase %d w %.2f t %.3f; queue %d",
				    base, F, total, g_gs.nodes[0], st.s[0].phase, st.s[0].w, st.s[0].t, g_gs.nodes[1], st.s[1].phase, st.s[1].w,
				    st.s[1].t, st.queued);
			}
		}
	}

	// ---- gesture grenades ---------------------------------------------------------------------------------------------------
	// The offhand throw (Enhanced, traced 2026-10-12 on frag_grenade_zm; ps+0x5C weaponState, ps+0x54 its timer in ms, ps+0x58
	// the fire delay, ps+0x298 the offhand weapon, ps+0x18 & 2 = offhand on):
	//   4 quick drop of the gun (150 ms, the gun's tree) -> 38 prepare / pull (400) -> 42 hold (cook: as long as the button
	//   is held) -> 39 throw (370, the grenade leaves at ps+0x58 = 190) -> 43 end (~200) -> 1 quick raise of the gun (600) -> 0.
	// Gameplay is untouched (BG and the server run the stock offhand). Only the client's viewmodel update is shown another
	// state: right before CG_UpdateViewWeaponAnim the predicted ps reads READY with the gun's last idle anim, so
	// BG_GetViewmodelWeapon (0x1427A79C0, which shows ps+0x298 in states 37-46 / 106-112) keeps the held gun's tree and the
	// gun just idles: no drop, no raise (ps+0x2C0, which is none from prepare until the raise, reads the gun too). The real values are put back at the end of the after-hook, so the HUD and the rest
	// of the frame see the real state. The left arm plays the grenade's in / loop / throw gesture, timed to the states.

	const GsGrenadeCfg *GsGrenadeFor(uint64_t offhand)
	{
		const uint8_t *v = At<uint8_t *>(kWeaponVariants)[offhand & 0x1FF];
		const char *name = v && FastReadable(v, 8) ? *reinterpret_cast<const char *const *>(v) : nullptr;
		if (!name || !FastReadable(name, 1))
			return nullptr;
		for (int i = 0; i < g_gsGrenadeCount; i++)
		{
			const char *w = g_gsGrenades[i].weapon;
			const size_t n = strlen(w);
			// the cfg name, with or without the map's _zm suffix
			if (g_gsGrenades[i].thr[0] && !_strnicmp(name, w, n) && (!name[n] || !_stricmp(name + n, "_zm")))
				return &g_gsGrenades[i];
		}
		return nullptr;
	}

	// The fraction of a throw anim where the grenade leaves the hand: its first notetrack named like a release.
	float GsReleaseNote(const uint8_t *parts)
	{
		if (!parts || !FastReadable(parts, kPartsNotifyCount + 1))
			return -1;
		const int count = parts[kPartsNotifyCount];
		const uint8_t *notes = *reinterpret_cast<const uint8_t *const *>(parts + kPartsNotify);
		if (!count || !notes || !FastReadable(notes, 16 * static_cast<size_t>(count)))
			return -1;
		static const char *const kNames[] = {"release", "grenade_throw", "throw", "fire", "detach"};
		for (const char *want : kNames)
			for (int i = 0; i < count; i++)
				for (size_t field : {size_t(0), size_t(8)})
				{
					const char *t = GsSlText(*reinterpret_cast<const uint32_t *>(notes + 16 * i + field));
					const float time = *reinterpret_cast<const float *>(notes + 16 * i + 4);
					if (t && FastReadable(t, 1) && strstr(t, want) && time > 0 && time < 1)
						return time;
				}
		return -1;
	}

	// Plays one of the grenade's gesture anims now (crossfading), with a rate that fits `seconds` of anim from its start
	// into `fit` seconds (0: its own rate).
	void GsGrenadePlay(const char *xanim, int end, float blend, float fitAnimSeconds, float fit, double now)
	{
		if (!xanim[0])
			return;
		GsAnim a;
		strncpy_s(a.name, xanim, _TRUNCATE);
		a.parts = IntFindParts(a.name);
		if (!a.parts || !FastReadable(a.parts, 0x58) || *reinterpret_cast<const float *>(a.parts + 0x54) <= 0)
		{
			Log("gesture: grenade xanim '%s' isn't loaded (it must be in the map's zone)", xanim);
			return;
		}
		a.blend = blend;
		a.out = g_gs.blend;
		a.end = end;
		strcpy_s(a.mask, g_gs.mask);
		GsFindRhand(a);
		const float len = 1.0f / *reinterpret_cast<const float *>(a.parts + 0x54);
		const float span = fitAnimSeconds > 0 ? fitAnimSeconds : len;
		a.rate = fit > 0.01f ? span / fit : 1.0f;
		if (a.rate < 0.25f)
			a.rate = 0.25f;
		if (a.rate > 4.0f)
			a.rate = 4.0f;
		g_gsState.queued = 0;
		GsPlay(g_gsState, a, now);
		if (g_gs.debug)
			Log("gesture: grenade: '%s' (%.2f s, rate %.2f)", xanim, len, a.rate);
	}

	// Right before CG_UpdateViewWeaponAnim (after inspect): follows the real offhand state, then shows the viewmodel READY.
	void GestureBeforeAnim(uint8_t *ps, uint8_t *vm, int)
	{
		GsGrenadeRun &g = g_gsGr;
		g.swapped = false;
		if (!g_gsGrenadeCount || !ps || !vm)
			return;
		g.ps = ps;
		const int state = *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
		uint16_t &anim = *reinterpret_cast<uint16_t *>(ps + kGsPsWeapAnim);
		const uint64_t held = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const double now = GameNow();
		if (!g.cfg)
		{
			if (state == kGsStReady)
				g.idleAnim = anim, g.gun = held, g.haveIdle = true;
			// a gesture grenade starts with the gun's quick drop (or straight into prepare)
			if ((state == kGsStQuickDrop || state == kGsStPrepare) && g.haveIdle && (g.gun & 0x1FF) && g_gsState.tree &&
			    !Engine().isDualWield(g.gun))
				if (const GsGrenadeCfg *c = GsGrenadeFor(*reinterpret_cast<uint64_t *>(ps + kGsPsOffhand)))
				{
					g.cfg = c;
					g.lastState = -1;
					g.thrown = false;
					g.item = true;
					g.releaseAt = 0;
					if (g_gs.debug)
						Log("gesture: grenade '%s' (state %d): the gun stays", c->weapon, state);
				}
			if (!g.cfg)
				return;
		}
		const GsGrenadeCfg &c = *g.cfg;
		const int timer = *reinterpret_cast<int32_t *>(ps + kGsPsWeapTime);
		// done once the gun is back and ready (the ps passes READY with no weapon for a frame before the quick raise);
		// anything that isn't the offhand, its quick drop or the raise after it (a switch, death, ...) ends it too
		const bool offhand = (state >= 37 && state <= 46) || (state >= 106 && state <= 112);
		const bool gunBack = (held & 0x1FF) == (g.gun & 0x1FF);
		if ((state == kGsStReady && gunBack) ||
		    (!offhand && state != kGsStQuickDrop && state != kGsStRaise && state != kGsStReady))
		{
			// back to ready, or the offhand left for something else (a switch, death, ...): the gun takes over again
			if (g_gs.debug)
				Log("gesture: grenade '%s' done (state %d)", c.weapon, state);
			if (!g.thrown || state != kGsStReady)
				GsStop(g_gsState, 0.15f);
			g.cfg = nullptr;
			g.item = false;
			g.lastState = state;
			return;
		}
		if (state != g.lastState)
		{
			if (state == kGsStQuickDrop)
				GsGrenadePlay(c.in, kGsEndHold, 0.12f, 0, 0, now);  // retimed at prepare
			else if (state == kGsStPrepare)
			{
				if (g.lastState != kGsStQuickDrop)
					GsGrenadePlay(c.in, kGsEndHold, 0.12f, 0, timer / 1000.0f, now);
				else if (g_gsState.cur >= 0)
				{
					// the rest of `in` ends with prepare
					GsSlot &s = g_gsState.s[g_gsState.cur];
					const float freq = s.a.parts ? *reinterpret_cast<const float *>(s.a.parts + 0x54) : 0.0f;
					const float left = freq > 0 ? (1.0f - s.t) / freq : 0.0f;
					if (left > 0 && timer > 10)
						s.a.rate = left / (timer / 1000.0f);
				}
			}
			else if (state == kGsStHold)
				GsGrenadePlay(c.loop, kGsEndLoop, 0.15f, 0, 0, now);
			else if (state == kGsStThrow && !g.thrown)
			{
				g.thrown = true;
				// the release note lands on the server's release (ps+0x58 ms from now)
				const uint8_t *parts = IntFindParts(c.thr);
				const float freq = parts && FastReadable(parts, 0x58) ? *reinterpret_cast<const float *>(parts + 0x54) : 0.0f;
				float rel = c.release >= 0 ? c.release : GsReleaseNote(parts);
				if (rel < 0)
					rel = 0.35f;
				const int delay = *reinterpret_cast<int32_t *>(ps + kGsPsFireDelay);
				g.releaseAt = now + delay / 1000.0;  // the item leaves the hand then
				const bool fit = freq > 0 && delay > 10;
				GsGrenadePlay(c.thr, c.out[0] ? kGsEndHold : kGsEndOut, 0.08f, fit ? rel / freq : 0, fit ? delay / 1000.0f : 0, now);
				if (g_gs.debug)
					Log("gesture: grenade: release at %.2f of the throw, %d ms from now", rel, delay);
			}
			else if (state == kGsStRaise && g.thrown && c.out[0])
				GsGrenadePlay(c.out, kGsEndOut, 0.12f, 0, timer / 1000.0f, now);
			g.lastState = state;
		}
		// the viewmodel sees the gun idle (and held: the ps holds no weapon from prepare until the raise)
		g.realState = state, g.realAnim = anim, g.realWeapon = held, g.swapped = true;
		*reinterpret_cast<int32_t *>(ps + kPsWeaponState) = kGsStReady;
		*reinterpret_cast<uint64_t *>(ps + kPsWeapon) = g.gun;
		anim = g.idleAnim;
	}

	// The end of the after-hook: the real state back for the rest of the frame.
	void GestureAfterAnim(uint8_t *ps)
	{
		GsGrenadeRun &g = g_gsGr;
		if (!g.swapped)
			return;
		*reinterpret_cast<int32_t *>(ps + kPsWeaponState) = g.realState;
		*reinterpret_cast<uint16_t *>(ps + kGsPsWeapAnim) = g.realAnim;
		*reinterpret_cast<uint64_t *>(ps + kPsWeapon) = g.realWeapon;
		g.swapped = false;
	}

	// ---- grenade item models (Enhanced) ------------------------------------------------------------------------------------
	// The viewmodel DObj is made in 0x1412119F0 (the weapon change) by DObjCreate 0x14221A5F0(models, count, ..), models
	// being 40-byte entries {+0 XModel*, +8 u32 attach bone (scr string), +14 u8 0, +16 vec3 offset, +28 vec3 angles} in a
	// 16-entry stack array (rbp-80h). DObjCreate is obfuscated (like CG_UpdateViewWeaponAnim, nothing may sit between it and
	// its caller), so the 15 plain bytes that load its arguments (0x1412138A5) jump to a stub that appends the configured
	// items, then runs them with the new count. Their bones are hidden (DObj hide bits) except while their grenade is out.
	uintptr_t kGsDObjSite = 0x12138A5, kGsDObjCall = 0x12138B4, kGsDObjCreate = 0x221A5F0;
	constexpr int kGsXModelType = 4;
	uint32_t g_gsNewCount;
	struct GsItem
	{
		const GsGrenadeCfg *cfg;
		const uint8_t *model;
	};
	GsItem g_gsItems[8];
	int g_gsItemCount;
	bool g_gsItemsHooked;

	const uint8_t *GsFindXModel(const char *name)
	{
		XAssetPool *pools = FindAssetPools();
		if (!pools)
			return nullptr;
		const XAssetPool &p = pools[kGsXModelType];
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

	// Does XModel `xm` have a bone called `id` (scr string)? XModel +0x08 u8 bone count, +0x10 u32 bone names.
	bool GsModelHasBone(const uint8_t *xm, uint32_t id)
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

	// Called from the stub with the model array and its count; leaves the new count in g_gsNewCount.
	void GsInjectModels(uint8_t *models, uint32_t count)
	{
		g_gsNewCount = count;
		static uint32_t s_tags[3];
		static const char *const kTags[3] = {"tag_accessory_left", "tag_weapon_left", "j_wrist_le"};
		if (!s_tags[0])
			for (int i = 0; i < 3; i++)
				s_tags[i] = SlString(kTags[i], 0);
		g_gsItemCount = 0;
		for (int i = 0; i < g_gsGrenadeCount && count < 16 && g_gsItemCount < 8; i++)
		{
			const GsGrenadeCfg &c = g_gsGrenades[i];
			if (!c.model[0])
				continue;
			const uint8_t *xm = GsFindXModel(c.model);
			if (!xm)
			{
				static int s_missing;
				if (s_missing++ < 8)
					Log("gesture: item model '%s' isn't loaded (it must be in the map's zone)", c.model);
				continue;
			}
			// the attach tag: the cfg's, else the first of the defaults the arms (any model already listed) have
			uint32_t tag = 0;
			const char *tagName = "";
			if (c.tag[0])
				tag = SlString(c.tag, 0), tagName = c.tag;
			else
				for (int t = 0; t < 3 && !tag; t++)
					for (uint32_t m = 0; m < count && !tag; m++)
						if (GsModelHasBone(*reinterpret_cast<const uint8_t *const *>(models + 40 * m), s_tags[t]))
							tag = s_tags[t], tagName = kTags[t];
			if (!tag)
			{
				Log("gesture: item '%s': the viewmodel has none of tag_accessory_left / tag_weapon_left / j_wrist_le; not added", c.model);
				continue;
			}
			uint8_t *e = models + 40 * count;
			memset(e, 0, 40);
			*reinterpret_cast<const uint8_t **>(e) = xm;
			*reinterpret_cast<uint32_t *>(e + 8) = tag;
			memcpy(e + 16, c.offset, 12);  // vec3 offset, then vec3 angles (as the engine's attachment entries)
			memcpy(e + 28, c.angles, 12);
			g_gsItems[g_gsItemCount++] = {&c, xm};
			count++;
			if (g_gs.debug)
				Log("gesture: item '%s' added to the viewmodel on %s (model %u of %u)", c.model, tagName, count, count);
		}
		g_gsNewCount = count;
	}

	bool GsHookItems()
	{
		static const uint8_t kArgs[15] = {0x45, 0x8B, 0xCC,                     // mov r9d, r12d
		                                  0x89, 0x44, 0x24, 0x20,               // mov [rsp+20h], eax
		                                  0x41, 0x0F, 0xB7, 0xD5,               // movzx edx, r13w
		                                  0x48, 0x8D, 0x4D, 0x80};              // lea rcx, [rbp-80h]
		uint8_t *site = At<uint8_t>(kGsDObjSite);
		const uint8_t *call = At<uint8_t>(kGsDObjCall);
		int32_t rel = 0;
		if (FastReadable(call, 5))
			memcpy(&rel, call + 1, 4);
		if (!CodeMatches(kGsDObjSite, kArgs, 15) || site + 15 != call || call[0] != 0xE8 || call + 5 + rel != At<uint8_t>(kGsDObjCreate))
			return false;
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return false;
		uint8_t *p = stub;
		auto emit = [&](std::initializer_list<uint8_t> bytes) { for (uint8_t b : bytes) *p++ = b; };
		// save the volatile registers the call's set-up still needs (rax = the 5th argument, r8 = the 3rd)
		emit({0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});  // push rax rcx rdx r8 r9 r10 r11
		emit({0x48, 0x83, 0xEC, 0x28});                                            // sub rsp, 28h (aligned + shadow)
		emit({0x48, 0x8D, 0x4D, 0x80});                                            // lea rcx, [rbp-80h]   models
		emit({0x41, 0x0F, 0xB7, 0xD5});                                            // movzx edx, r13w      count
		emit({0x48, 0xB8});                                                        // mov rax, GsInjectModels
		void *fn = reinterpret_cast<void *>(&GsInjectModels);
		memcpy(p, &fn, 8), p += 8;
		emit({0xFF, 0xD0});                                                        // call rax
		emit({0x48, 0x83, 0xC4, 0x28});                                            // add rsp, 28h
		emit({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58});  // pop r11 r10 r9 r8 rdx rcx rax
		memcpy(p, kArgs, 15), p += 15;                                             // the displaced argument set-up
		emit({0x48, 0xB8});                                                        // mov rax, &g_gsNewCount
		void *cnt = &g_gsNewCount;
		memcpy(p, &cnt, 8), p += 8;
		emit({0x8B, 0x10});                                                        // mov edx, [rax]
		emit({0xFF, 0x25, 0, 0, 0, 0});                                            // jmp [rip] -> the call
		memcpy(p, &call, 8);
		uint8_t jump[15];
		memset(jump, 0x90, sizeof(jump));
		jump[0] = 0xFF, jump[1] = 0x25, memset(jump + 2, 0, 4);
		memcpy(jump + 6, &stub, 8);
		DWORD old;
		VirtualProtect(site, 15, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site, jump, 15);
		VirtualProtect(site, 15, old, &old);
		FlushInstructionCache(GetCurrentProcess(), site, 15);
		return true;
	}

	// The mask keeps only the arms' bones (model 0) and the injected items': never the gun's. A gun tag can share a name with
	// an item joint (the MW grenades have tag_ik_loc_le / _ri, as the gun does): the DObj's shared-name table then hangs the
	// gun's tag under the item (IkBuildParents follows it), so it fell inside the left-arm mask, and the gesture clip's item
	// track, mapped by name to the gun's bone, dragged the right hand's IK locator along with the grenade (2026-10-12).
	void GsMaskOnlyArmsAndItems(uint8_t *dobj, uint32_t bits[12])
	{
		const int numModels = dobj[kDObjNumModels];
		auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(dobj + kDObjModels);
		if (!ms || numModels <= 0 || numModels > 32 || !FastReadable(ms, numModels * 8))
			return;
		for (int m = 0, start = 0; m < numModels; m++)
		{
			const uint8_t *xm = ms[m];
			if (!xm || !FastReadable(xm, 0x10))
				return;
			const int nb = xm[0x08];
			bool keep = m == 0;
			for (int i = 0; i < g_gsItemCount && !keep; i++)
				keep = g_gsItems[i].model == xm;
			if (!keep)
				for (int b = start; b < start + nb && b < 384; b++)
					bits[b >> 5] &= ~(0x80000000u >> (b & 31));
			start += nb;
		}
	}

	// gesture_item_joints=0: the item models' bones after their root leave the gesture mask (they keep the model's bind).
	void GsMaskItemJoints(uint8_t *dobj, uint32_t bits[12])
	{
		const int numModels = dobj[kDObjNumModels];
		auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(dobj + kDObjModels);
		if (!ms || numModels <= 0 || numModels > 32 || !FastReadable(ms, numModels * 8))
			return;
		for (int m = 0, start = 0; m < numModels; m++)
		{
			const uint8_t *xm = ms[m];
			if (!xm || !FastReadable(xm, 0x10))
				return;
			const int nb = xm[0x08];
			for (int i = 0; i < g_gsItemCount; i++)
				if (g_gsItems[i].model == xm)
					for (int b = start + 1; b < start + nb && b < 384; b++)
						bits[b >> 5] &= ~(0x80000000u >> (b & 31));
			start += nb;
		}
	}

	// dumpitem: each item model's bones as the engine last posed them (DObj+0x58: quat xyzw, trans xyz, weight; model space),
	// and each relative to the item's root: what the gesture actually produced, to compare with the clip.
	void GsDumpItem(uint8_t *dobj)
	{
		const int numModels = dobj[kDObjNumModels];
		auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(dobj + kDObjModels);
		const float *mats = *reinterpret_cast<float *const *>(dobj + 0x58);
		if (!ms || !mats || numModels <= 0 || numModels > 32)
			return;
		auto qmul = [](const float *a, const float *b, float *o) {
			o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
			o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
			o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
			o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
		};
		for (int m = 0, start = 0; m < numModels; m++)
		{
			const uint8_t *xm = ms[m];
			if (!xm || !FastReadable(xm, 0x18))
				return;
			const int nb = xm[0x08];
			bool item = false;
			for (int i = 0; i < g_gsItemCount; i++)
				item |= g_gsItems[i].model == xm;
			if (item && FastReadable(mats + 8 * start, 32 * static_cast<size_t>(nb)))
			{
				const uint32_t *names = *reinterpret_cast<const uint32_t *const *>(xm + 0x10);
				const float *r = mats + 8 * start;
				// the root's quaternion is not necessarily unit in DObjAnimMat; normalise it
				float rq[4] = {-r[0], -r[1], -r[2], r[3]};
				const float n2 = r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3];
				for (float &c : rq)
					c /= n2 > 0 ? n2 : 1;
				for (int b = 0; b < nb; b++)
				{
					const float *a = mats + 8 * (start + b);
					float q[4];
					qmul(rq, a, q);
					// position relative to the root, in the root's axes: conj(r) * (t - tr) * r
					const float d[4] = {a[4] - r[4], a[5] - r[5], a[6] - r[6], 0};
					float t1[4], t2[4];
					qmul(rq, d, t1);
					const float rr[4] = {r[0], r[1], r[2], r[3]};
					qmul(t1, rr, t2);
					const char *nm = names && FastReadable(names + b, 4) ? GsSlText(names[b]) : nullptr;
					Log("gesture: dumpitem %-16s model q(%.3f %.3f %.3f %.3f) t(%.2f %.2f %.2f) | rel root q(%.3f %.3f %.3f %.3f) t(%.3f %.3f %.3f)",
					    nm && FastReadable(nm, 1) ? nm : "?", a[0], a[1], a[2], a[3], a[4], a[5], a[6], q[0], q[1], q[2], q[3], t2[0],
					    t2[1], t2[2]);
				}
			}
			start += nb;
		}
	}

	// Every frame (after the anim hook's other layers): each item's bones hidden unless its grenade is in the hand.
	void GsItemsFrame(uint8_t *dobj, double now)
	{
		if (!g_gsItemsHooked || !g_gsItemCount || !dobj || !FastReadable(dobj, 0x124))
			return;
		const int numModels = dobj[kDObjNumModels];
		auto *const *ms = *reinterpret_cast<uint8_t *const *const *>(dobj + kDObjModels);
		if (!ms || numModels <= 0 || numModels > 32 || !FastReadable(ms, numModels * 8))
			return;
		auto *bits = reinterpret_cast<uint32_t *>(dobj + kDObjHideBits);
		const GsGrenadeRun &g = g_gsGr;
		for (int m = 0, start = 0; m < numModels; m++)
		{
			const uint8_t *xm = ms[m];
			if (!xm || !FastReadable(xm, 0x10))
				return;
			const int nb = xm[0x08];
			for (int i = 0; i < g_gsItemCount; i++)
				if (g_gsItems[i].model == xm)
				{
					const bool show = g.item && g.cfg == g_gsItems[i].cfg && (g.releaseAt <= 0 || now < g.releaseAt);
					for (int b = start; b < start + nb && b < 384; b++)
					{
						const uint32_t bit = 0x80000000u >> (b & 31);
						if (show)
							bits[b >> 5] &= ~bit;
						else
							bits[b >> 5] |= bit;
					}
				}
			start += nb;
		}
	}

	// ---- the bone-map rebind ------------------------------------------------------------------------------------------------
	// 0x1423FFB20(DObj*, info) rebuilds the anim->model map of every info under `info` for that DObj's models (the ADS
	// DObj swap goes through it, 0x1423F5860), which would put a gesture back on every bone until the next frame's check.
	// Its four call sites go through this wrapper, which masks the gesture leaves again right after.
	uintptr_t kGsRebind = 0x23FFB20;
	uintptr_t kGsRebindSites[4] = {0x23F586D, 0x23F5D2A, 0x2423648, 0x242AAFB};  // jne rel32 (tail call), then calls
	int kGsRebindSiteCount = 4;
	using GsRebindFn = uint64_t (*)(void *, uint32_t);
	GsRebindFn g_gsOrigRebind;
	std::atomic<int> g_gsRebinds;

	uint64_t GsRebindHook(void *dobj, uint32_t info)
	{
		const uint64_t r = g_gsOrigRebind(dobj, info);
		GsState &st = g_gsState;
		if (dobj && st.tree && *reinterpret_cast<uint8_t **>(dobj) == st.tree)
			for (int k = 0; k < 2; k++)
			{
				GsSlot &s = st.s[k];
				if (s.phase != kGsLive || !s.maskId)
					continue;
				if (uint8_t *i = GsInfo(st.tree, g_gs.nodes[k]))
				{
					g_gsRebinds++;
					if (g_gs.debug)
						Log("gesture: bone maps rebuilt for DObj %p: node %u masked again", dobj, g_gs.nodes[k]);
					GsRemaskSlot(st, s, i, dobj);
				}
			}
		return r;
	}

	// A call (E8) or jcc (0F 8x) rel32 at rva to `expect`, sent through a jump stub to fn.
	bool GsRedirect(uintptr_t rva, uintptr_t expect, void *fn)
	{
		uint8_t *site = At<uint8_t>(rva);
		const size_t op = site[0] == 0xE8 ? 1 : site[0] == 0x0F && (site[1] & 0xF0) == 0x80 ? 2 : 0;
		if (!op || !FastReadable(site, op + 4))
			return false;
		int32_t rel;
		memcpy(&rel, site + op, 4);
		if (site + op + 4 + rel != At<uint8_t>(expect))
			return false;
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(site), 0x1000));
		if (!stub)
			return false;
		stub[0] = 0xFF, stub[1] = 0x25;  // jmp [rip]
		memset(stub + 2, 0, 4);
		memcpy(stub + 6, &fn, 8);
		const int32_t newRel = static_cast<int32_t>(stub - (site + op + 4));
		DWORD old;
		VirtualProtect(site + op, 4, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site + op, &newRel, 4);
		VirtualProtect(site + op, 4, old, &old);
		return true;
	}

	// ---- retail ------------------------------------------------------------------------------------------------------------
	// Found 2026-10-12 in the decrypted retail dump (retail.i64): SetDvar 0x140435EC0 by its "Dvar %s has an invalid dvar
	// name" lea (0x140435EF4 -> 0x142F1FD08); the map builder 0x1422C8EB0 (call 0x1412D8830 at +0xD6); the rebind
	// 0x1422CC260 (call sites 0x1422BD52A and the tail jne 0x1422BE92D; it releases the old map with 0x1412D7EF0 (id, len)).
	void ApplyRetailGesture()
	{
		g_gsRetailApi = true;
		kGsSetDvarEntry = 0;
		kGsSetDvarFn = 0x435EC0;
		static const uint8_t first[] = {0x40, 0x57, 0x48, 0x81, 0xEC, 0x40, 0x08, 0x00, 0x00};  // push rdi; sub rsp, 840h
		memcpy(kGsSetDvarFirst, first, sizeof(first));
		kGsSetDvarFirstLen = sizeof(first);
		kGsScrGetString = 0x12EBAC0, kGsCallGetString = 0x435EE0;
		kGsScrGetType = 0x12EBD50, kGsCallGetType = 0x435F26;
		kGsNameErrLea = 0x435EF4, kGsNameErrString = 0x2F1FD08;
		kGsSLGetStringOfSize = 0x12D8830, kGsCallGetOfSize = 0x22C8F86;
		kGsSLRemoveRef = 0x12D7EF0, kGsCallRemoveRef = 0x22CC2E0;
		kGsRebind = 0x22CC260;
		kGsRebindSites[0] = 0x22BD52A, kGsRebindSites[1] = 0x22BE92D;
		kGsRebindSiteCount = 2;
		kGsBgViewmodelWeapon = 0x2657E30;  // same bytes as Enhanced's
		kGsBgLo = 0x25F0000, kGsBgHi = 0x26A0000;  // PM_CheckJump 0x25FCE10 .. BG_GetMeleeWeapon 0x2677720
	}

	// ---- install -----------------------------------------------------------------------------------------------------------
	void InstallGesture()
	{
		if (!g_gs.enable || g_gsInstalled)
			return;
		bool entryOk, codeOk;
		if (g_gsRetailApi)
		{
			// retail: the function by its "invalid dvar name" lea and its Scr_GetString(1, ..) / Scr_GetType calls
			static const uint8_t kInst1[] = {0x33, 0xD2, 0x8D, 0x4A, 0x01};  // xor edx, edx; lea ecx, [rdx+1]
			entryOk = CodeRefers(kGsNameErrLea, 7, kGsNameErrString) && CodeMatches(kGsCallGetString - 5, kInst1, 5);
			codeOk = CodeRefers(kGsCallGetString, 5, kGsScrGetString) && CodeRefers(kGsCallGetType, 5, kGsScrGetType) &&
			         CodeRefers(kGsCallGetOfSize, 5, kGsSLGetStringOfSize) && CodeRefers(kGsCallRemoveRef, 5, kGsSLRemoveRef);
		}
		else
		{
			uint8_t *entry = At<uint8_t>(kGsSetDvarEntry);
			entryOk = FastReadable(entry, 0x20) && *reinterpret_cast<uint32_t *>(entry) == kGsSetDvarHash &&
			          *reinterpret_cast<uint32_t *>(entry + 4) == 2 && *reinterpret_cast<uint32_t *>(entry + 8) == 2 &&
			          *reinterpret_cast<uint8_t **>(entry + 0x10) == g_base + kGsSetDvarFn;
			codeOk = CodeRefers(kGsCallGetConst, 5, kGsScrGetConstString) && CodeRefers(kGsCmpNumParams, 7, kGsNumParams) &&
			         CodeRefers(kGsLoadTop, 7, kGsStackTop) && CodeRefers(kGsCallGetOfSize, 5, kGsSLGetStringOfSize) &&
			         CodeRefers(kGsCallFree, 5, kGsSLFree);
		}
		if (!entryOk || !codeOk)
		{
			Log("gesture: the CSC SetDvar entry or the script / string calls aren't the expected ones (entry %d, code %d); gestures off",
			    entryOk, codeOk);
			return;
		}
		if (!g_additiveHooked)
		{
			Log("gesture: the viewmodel hook isn't in; gestures off");
			return;
		}
		// the rebind wrapper first: without it an ADS swap could show one frame of the gesture on every bone
		bool sitesOk = true;
		for (int i = 0; i < kGsRebindSiteCount; i++)
		{
			const uint8_t *p = At<uint8_t>(kGsRebindSites[i]);
			const size_t op = p[0] == 0xE8 ? 1 : p[0] == 0x0F && (p[1] & 0xF0) == 0x80 ? 2 : 0;
			int32_t rel = 0;
			if (op)
				memcpy(&rel, p + op, 4);
			sitesOk &= op && p + op + 4 + rel == At<uint8_t>(kGsRebind);
		}
		if (!sitesOk)
		{
			Log("gesture: the bone-map rebind call sites aren't the expected ones; gestures off");
			return;
		}
		g_gsOrigRebind = reinterpret_cast<GsRebindFn>(At<uint8_t>(kGsRebind));
		for (int i = 0; i < kGsRebindSiteCount; i++)
			if (!GsRedirect(kGsRebindSites[i], kGsRebind, reinterpret_cast<void *>(&GsRebindHook)))
				Log("gesture: rebind site +%zx not redirected (the frame check still masks, a frame late)", kGsRebindSites[i]);
		// The function's entry, not the table: the script linker copies builtin pointers into the linked CSC, and the map's
		// CSC is linked before the UI Lua loads this DLL. First instruction: mov [rsp+10h], rbx (5 bytes, no rip use) ->
		// jmp to a stub; the trampoline runs it and jumps back to +5.
		const size_t n = kGsSetDvarFirstLen;  // whole instructions, >= 5 bytes, none rip-relative
		uint8_t *fn = At<uint8_t>(kGsSetDvarFn);
		auto *stub = n >= 5 && n <= 16 && CodeMatches(kGsSetDvarFn, kGsSetDvarFirst, n)
		                 ? static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(fn), 0x1000))
		                 : nullptr;
		if (!stub)
		{
			Log("gesture: SetDvar's entry isn't the expected code (or no memory near it); gestures off");
			return;
		}
		memcpy(stub, kGsSetDvarFirst, n);                                  // trampoline: the displaced instruction(s),
		stub[n] = 0xFF, stub[n + 1] = 0x25, memset(stub + n + 2, 0, 4);    // jmp [rip] -> fn + n
		const uint8_t *back = fn + n;
		memcpy(stub + n + 6, &back, 8);
		uint8_t *jump = stub + 32;                                 // the hook's jump: jmp [rip] -> GestureSetDvarHook
		jump[0] = 0xFF, jump[1] = 0x25, memset(jump + 2, 0, 4);
		void *hook = reinterpret_cast<void *>(&GestureSetDvarHook);
		memcpy(jump + 6, &hook, 8);
		g_gsOrigSetDvar = reinterpret_cast<GsBuiltin>(stub);
		uint8_t patch[5] = {0xE9};
		const int32_t rel = static_cast<int32_t>(jump - (fn + 5));
		memcpy(patch + 1, &rel, 4);
		DWORD old;
		VirtualProtect(fn, n, PAGE_EXECUTE_READWRITE, &old);
		memcpy(fn, patch, 5);
		for (size_t i = 5; i < n; i++)
			fn[i] = 0xCC;  // never reached: the jmp skips them, the trampoline runs the originals
		VirtualProtect(fn, n, old, &old);
		FlushInstructionCache(GetCurrentProcess(), fn, n);
		g_gestureVmFrame = &GestureVmFrame;
		if (g_gs.rhand)
			IkAddAdditiveRoot(g_gs.rhNodes[0]);  // hand IK (ik=..,r) holds the right hand on the gun under the rhand dip
		if (g_gsGrenadeCount)
		{
			if (InstallBeforeAnimHook("gesture") && GsHookViewmodelWeapon())
			{
				g_beforeAnimExtra = &GestureBeforeAnim;
				g_afterAnimLast = &GestureAfterAnim;
				bool anyModel = false;
				for (int i = 0; i < g_gsGrenadeCount; i++)
					anyModel |= g_gsGrenades[i].model[0] != 0;
				if (anyModel)
				{
					if (g_gsRetailApi)
						Log("gesture: gesture_grenade_model lines are Enhanced only for now; no item models");
					else if (!(g_gsItemsHooked = GsHookItems()))
						Log("gesture: the viewmodel DObj's model list isn't the expected code; no item models");
					else
						Log("gesture: item models go into the viewmodel DObj (weapon change +0x%zx)", kGsDObjSite);
				}
				for (int i = 0; i < g_gsGrenadeCount; i++)
					Log("gesture: grenade '%s': in '%s', loop '%s', throw '%s'%s%s, release %s", g_gsGrenades[i].weapon,
					    g_gsGrenades[i].in, g_gsGrenades[i].loop, g_gsGrenades[i].thr, g_gsGrenades[i].out[0] ? ", out " : "",
					    g_gsGrenades[i].out, g_gsGrenades[i].release >= 0 ? "(cfg)" : "(notetrack, else 0.35)");
			}
			else
				Log("gesture: %d gesture_grenade line(s) off: no hook before CG_UpdateViewWeaponAnim, or BG_GetViewmodelWeapon isn't "
				    "the expected code", g_gsGrenadeCount);
		}
		g_gsInstalled = true;
		Log("gesture: installed: CSC SetDvar(\"wt_gesture\", ...) -> gestures on nodes %u / %u, mask %s, blend %.2f, reload stop %d",
		    g_gs.nodes[0], g_gs.nodes[1], g_gs.mask, g_gs.blend, g_gs.reloadStop);
	}
}
