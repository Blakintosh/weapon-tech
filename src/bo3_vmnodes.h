// Viewmodel XAnim tree nodes past the engine's 197 (docs/research/SCRIPTED_RELOAD.md, Option B). Both supported exes.
// Nothing is patched unless a feature asks for nodes before the DLL installs (VnRequire; today: scripted_reload=), or
// vmnodes_extra=<K> is in the cfg.
//
// How the tree gets bigger: the viewmodel XAnim_s is allocated once, on the first tree build after the DLL loads
// (0x1404EC9D0: vm+0x330 is null -> alloc 0x12A0 = 0x28 + 0x18 * 197, memset, [+4] = 197). The three immediates are
// patched to 0x28 + 0x18 * (197 + K) and 197 + K. Retail has no size immediates: its tree build (0x140444C80) passes the
// count to XAnimCreateAnims (0x1422C7790, mov edx, 0C5h at 0x140444D2D), which computes the size, memsets and sets [+4]
// itself, so only that count is patched there (the helper's other 5 callers are untouched). The build itself (0x1404EC2D0) only writes entries 0..196 and sets
// the root's child count to 196; entries past 196 keep what we put there. The XAnimTree is a 28-byte pool record
// ({XAnim_s*, root info, owner}) with no per-node arrays, and infos come from the global pool. 197 stays an inert
// dummy: it is 0x1427CC980's "no node" value (0x1404EA153 cmp eax, 0C5h). The XAnim_s lives for the process (kept
// across map loads), so a DLL hot-loaded into a running game finds it already allocated at 197 and the users stay off.
//
// Hubs: a base leaf of ours can't be a child of node 0 (base children only blend as base before the first weighted
// additive child, 176+), so it hangs under a stock node below 176 that is turned into a NON-additive blend (a hub). The
// engine still weights and fades the hub as its own anim; a blend's own time stays 0, so the users drive the children.
// The node-rate function 0x1404DB320 (anim start) reads xa entry +0x10 as the node's XAnimParts (frames / fps); for a
// hub that is the flags word, so its three callers are redirected and return rate 1 for a hub.
//
// Spike result 2026-10-25 (harness zm_repl, Mosin): an additive root at 198 and a hub at node 40 both worked, through ADS
// swaps, fire / rechamber, weapon switches and a relink.
//
// Config: vmnodes_extra=<K> (at least K entries past 196 even when no feature asks), vmnodes_debug=1 (hub binds).
#pragma once

namespace
{
	uintptr_t kVnAllocImm = 0x4ECA7D;   // mov ecx, 12A0h (alloc size); 0 on retail (the count's callee computes it)
	uintptr_t kVnMemsetImm = 0x4ECA8A;  // mov r8d, 12A0h (memset size; insn at 0x4ECA88)
	uintptr_t kVnCountImm = 0x4ECAA5;   // mov dword [r12+4], 0C5h (XAnim_s count; insn at 0x4ECAA0)
	uintptr_t kVnXAnimCreate = 0x23FD840;  // (xa, node, name): entry +0x00 = 1, +0x10 = DB_FindXAssetHeader(xanim, name)
	uintptr_t kVnFindAsset = 0x14DC380;    // DB_FindXAssetHeader(type, name, 1, -1) as XAnimCreate calls it (3 = xanim)
	uintptr_t kVnRate = 0x4DB320;          // (lc?, ps, weapon, xa, node) -> float rate
	uintptr_t kVnRateCalls[3] = {0x4DCEC8, 0x4EA851, 0x4F3933};
	constexpr uint32_t kVnDummy = 197, kVnFirstFree = 198;  // 197 is the "no node" dummy
	// Pools, laid out in this order from 198: additive roots first (they are children of node 0, whose children must be a
	// contiguous range: 1..196, the dummy 197, then these), then each feature's own nodes. A pool's size is the most any
	// one gun needs (one tree is one gun).
	enum VnPool { kVnPoolRoot, kVnPoolSprint, kVnPoolReload, kVnPoolSegReload, kVnPoolGesture, kVnPoolGestureRh, kVnPoolMwSprint, kVnPoolMwPose, kVnPools };
	constexpr size_t kPartsFrames = 0x20, kPartsFps = 0x50, kPartsFreq = 0x54;

	int g_vnExtra, g_vnCfgExtra;
	int g_vnPoolNeed[kVnPools];
	bool g_vnDebug, g_vnGrown, g_vnRateHooked;
	bool g_vnHubNode[197];  // stock nodes a feature may turn into hubs (the rate hook checks only these)

	using VnRateFn = float (*)(int64_t a1, uint8_t *ps, uint64_t weapon, uint8_t *xa, int node);
	VnRateFn g_vnRate;

	// A feature that needs n nodes of a pool on some gun's tree (called while the cfg is parsed; the largest ask wins).
	void VnRequire(VnPool pool, int n)
	{
		g_vnPoolNeed[pool] = n > g_vnPoolNeed[pool] ? n : g_vnPoolNeed[pool];
		int total = 1;  // the dummy at 197
		for (int i = 0; i < kVnPools; i++)
			total += g_vnPoolNeed[i];
		g_vnExtra = total > g_vnExtra ? total : g_vnExtra;
	}
	// An additive root of our own for one feature (called once while the cfg is parsed): its index in the root pool.
	int g_vnRootClaims;
	int VnClaimRoot()
	{
		VnRequire(kVnPoolRoot, g_vnRootClaims + 1);
		return g_vnRootClaims++;
	}
	// The first node of a pool (valid once the cfg is parsed).
	uint32_t VnPoolBase(VnPool pool)
	{
		uint32_t n = kVnFirstFree;
		for (int i = 0; i < pool; i++)
			n += static_cast<uint32_t>(g_vnPoolNeed[i]);
		return n;
	}
	// The root's child count while our additive roots are in: 1..196, the dummy, then the root pool.
	uint16_t VnRootKids() { return static_cast<uint16_t>(196 + (g_vnPoolNeed[kVnPoolRoot] ? 1 + g_vnPoolNeed[kVnPoolRoot] : 0)); }
	void VnAllowHub(uint32_t node)
	{
		if (node && node < 176)
			g_vnHubNode[node] = true;
	}

	bool ParseVmNodesLine(const char *line, bool &known)
	{
		known = strncmp(line, "vmnodes_", 8) == 0;
		if (!known)
			return true;
		int v;
		if (sscanf_s(line, "vmnodes_extra=%d", &v) == 1)
			return v >= 0 && v <= 512 && ((g_vnCfgExtra = v), true);
		if (sscanf_s(line, "vmnodes_debug=%d", &v) == 1)
			return (g_vnDebug = v != 0), true;
		return false;
	}
	bool VmNodesConfigured() { return g_vnExtra > 0 || g_vnCfgExtra > 0; }

	uint8_t *VnEntry(uint8_t *xa, uint32_t n) { return xa + kXaEntries + kXaStride * n; }
	uint16_t &VnU16(uint8_t *xa, uint32_t n, size_t o) { return *reinterpret_cast<uint16_t *>(VnEntry(xa, n) + o); }
	uint64_t &VnU64(uint8_t *xa, uint32_t n, size_t o) { return *reinterpret_cast<uint64_t *>(VnEntry(xa, n) + o); }
	int32_t VnCount(uint8_t *xa) { return *reinterpret_cast<int32_t *>(xa + 4); }
	int VnTotal() { return 197 + g_vnExtra; }

	// The tree's XAnim_s when it has our size (and is readable that far), else null.
	uint8_t *VnGrownXa(void *tree)
	{
		uint8_t *xa = tree && FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		if (!g_vnGrown || !xa || !FastReadable(xa, 8) || VnCount(xa) != VnTotal() ||
		    !FastReadable(xa, kXaEntries + kXaStride * static_cast<size_t>(VnTotal())))
			return nullptr;
		return xa;
	}

	const char *VnPartsName(const uint8_t *parts)
	{
		const char *n = parts && FastReadable(parts, 0x58) ? *reinterpret_cast<const char *const *>(parts) : nullptr;
		return n && FastReadable(n, 1) ? n : nullptr;
	}
	// Length of an XAnimParts in ms (frames / fps), 0 when it isn't readable.
	int VnPartsMs(const uint8_t *parts)
	{
		if (!parts || !FastReadable(parts, 0x58))
			return 0;
		const float fps = *reinterpret_cast<const float *>(parts + kPartsFps);
		const uint16_t frames = *reinterpret_cast<const uint16_t *>(parts + kPartsFrames);
		return fps > 0 ? static_cast<int>(frames / fps * 1000.0f + 0.5f) : 0;
	}
	// The loaded XAnimParts named `name`, or null (a missing xanim comes back as another asset: the name is checked).
	const uint8_t *VnFindParts(const char *name)
	{
		const uint8_t *parts = reinterpret_cast<const uint8_t *(*)(int, const char *, int, int)>(g_base + kVnFindAsset)(3, name, 1, -1);
		const char *have = VnPartsName(parts);
		return have && !_stricmp(have, name) && *reinterpret_cast<const float *>(parts + kPartsFreq) > 0.0f ? parts : nullptr;
	}

	bool VnIsHub(uint8_t *xa, int node)
	{
		return g_vnGrown && xa && node > 0 && node < 197 && g_vnHubNode[node] && FastReadable(xa, 8) && VnCount(xa) == VnTotal() &&
		       VnU16(xa, static_cast<uint32_t>(node), 0x02) != 0;
	}
	float VnRateHook(int64_t a1, uint8_t *ps, uint64_t weapon, uint8_t *xa, int node)
	{
		if (VnIsHub(xa, node))
			return 1.0f;  // a hub's own time doesn't matter (its children are driven); its +0x10 isn't parts
		return g_vnRate(a1, ps, weapon, xa, node);
	}

	// Leaf n = `parts` (or the xanim `name`), child of `parent`. False when the xanim isn't loaded.
	bool VnMakeLeaf(uint8_t *xa, uint32_t n, uint32_t parent, const char *name, const uint8_t *parts = nullptr)
	{
		if (!parts)
		{
			const uint8_t *have = reinterpret_cast<const uint8_t *>(VnU64(xa, n, 0x10));
			const char *hn = VnU16(xa, n, 0x02) == 0 ? VnPartsName(have) : nullptr;
			if (hn && !_stricmp(hn, name))
				parts = have;
			else
			{
				reinterpret_cast<uint64_t (*)(uint8_t *, int, const char *)>(g_base + kVnXAnimCreate)(xa, static_cast<int>(n), name);
				parts = reinterpret_cast<const uint8_t *>(VnU64(xa, n, 0x10));
				const char *got = VnPartsName(parts);
				if (!got || _stricmp(got, name) || *reinterpret_cast<const float *>(parts + kPartsFreq) <= 0.0f)
				{
					Log("vmnodes: node %u <- '%s': not loaded (got '%s')", n, name, got ? got : "?");
					return false;
				}
			}
		}
		VnU64(xa, n, 0x00) = 1;  // a leaf: +0x00 = 1, no children (as XAnimCreate writes it)
		VnU64(xa, n, 0x10) = reinterpret_cast<uint64_t>(parts);
		VnU64(xa, n, 0x08) = parent;
		return true;
	}

	// Makes stock node `hub` a non-additive blend over children first .. first + kids - 1 (all set up by the caller).
	void VnMakeHub(uint8_t *xa, uint32_t hub, uint32_t first, uint32_t kids)
	{
		*reinterpret_cast<uint32_t *>(VnEntry(xa, hub) + 0x00) = kids << 16;  // +0x02 = child count
		VnU64(xa, hub, 0x10) = static_cast<uint64_t>(first) << 16;            // flags 0 (not additive), +0x12 = first child
	}
	bool VnHubIs(uint8_t *xa, uint32_t hub, uint32_t first, uint32_t kids)
	{
		if (VnU16(xa, hub, 0x02) != kids || VnU16(xa, hub, 0x12) != first || (VnU16(xa, hub, 0x10) & 0x10))
			return false;
		for (uint32_t c = first; c < first + kids; c++)
			if (VnU16(xa, c, 0x08) != hub || VnU16(xa, c, 0x02) != 0)
				return false;
		return true;
	}

	// Puts node 0's children over our additive roots (the build sets 196 again on every rebuild). False when the root isn't
	// as the build or we left it.
	bool VnBindRootKids(uint8_t *xa)
	{
		const uint16_t want = VnRootKids(), have = VnU16(xa, 0, 0x02);
		if (have == want)
			return true;
		if (have != 196)
			return false;
		VnU64(xa, kVnDummy, 0x00) = 0, VnU64(xa, kVnDummy, 0x08) = 0, VnU64(xa, kVnDummy, 0x10) = 0;  // inert: no parts, no children
		VnU16(xa, 0, 0x02) = want;
		return true;
	}

	// From WeaponTechInit, before the first viewmodel tree build.
	void InstallVmNodes()
	{
		if (g_vnCfgExtra > g_vnExtra)
			g_vnExtra = g_vnCfgExtra;
		if (!g_vnExtra || g_vnGrown || WtDebugSkip("vmnodes"))
			return;
		if (IsLibreOpsExe())
		{
			void *rate = g_hostWrap("ViewAnimRate", reinterpret_cast<void *>(&VnRateHook));
			g_vnRate = reinterpret_cast<VnRateFn>(rate);
			g_vnGrown = g_vnRateHooked = rate && g_hostWrap("ViewTreeSize", reinterpret_cast<void *>(+[](int) { return VnTotal(); }));
			Log("vmnodes: %s", g_vnGrown ? "LibreOps3 makes the viewmodel tree larger" : "this LibreOps3 has no ViewAnimRate / ViewTreeSize; features that need extra nodes stay off");
			return;
		}
		if (!WtExeSupported())
		{
			Log("vmnodes: unknown exe; not installed (features that need extra viewmodel nodes stay off)");
			return;
		}
		const bool sizes = kVnAllocImm != 0;  // retail: the count alone (its callee sizes the allocation)
		static const uint8_t kAlloc[] = {0xB9, 0xA0, 0x12, 0x00, 0x00}, kMemset[] = {0x41, 0xB8, 0xA0, 0x12, 0x00, 0x00},
		                     kCount[] = {0x41, 0xC7, 0x44, 0x24, 0x04, 0xC5, 0x00, 0x00, 0x00}, kCountEdx[] = {0xBA, 0xC5, 0x00, 0x00, 0x00};
		if (sizes ? !CodeMatches(kVnAllocImm - 1, kAlloc, sizeof(kAlloc)) || !CodeMatches(kVnMemsetImm - 2, kMemset, sizeof(kMemset)) ||
		                !CodeMatches(kVnCountImm - 5, kCount, sizeof(kCount))
		          : !CodeMatches(kVnCountImm - 1, kCountEdx, sizeof(kCountEdx)))
		{
			Log("vmnodes: the XAnim_s allocation in the tree build isn't the expected code; not installed");
			return;
		}
		// The rate hook first: without it a hub would hand the rate read its flags word as parts.
		void *orig[3] = {};
		int hooked = 0;
		for (int i = 0; i < 3; i++)
			hooked += RedirectCall(kVnRateCalls[i], kVnRate, reinterpret_cast<void *>(&VnRateHook), &orig[i], "vmnodes: node rate");
		g_vnRate = reinterpret_cast<VnRateFn>(At<uint8_t>(kVnRate));
		g_vnRateHooked = hooked == 3;
		if (!g_vnRateHooked)
		{
			Log("vmnodes: only %d of 3 node-rate calls hooked; not grown (a hub would crash the rate read)", hooked);
			return;
		}
		const uint32_t count = static_cast<uint32_t>(VnTotal()), bytes = 0x28 + 0x18 * count;
		const uint8_t *b = reinterpret_cast<const uint8_t *>(&bytes), *c = reinterpret_cast<const uint8_t *>(&count);
		const bool ok = (!sizes || (PatchBytes(kVnAllocImm, {0xA0, 0x12, 0x00, 0x00}, {b[0], b[1], b[2], b[3]}, "vmnodes: XAnim_s alloc size") &&
		                             PatchBytes(kVnMemsetImm, {0xA0, 0x12, 0x00, 0x00}, {b[0], b[1], b[2], b[3]}, "vmnodes: XAnim_s memset size"))) &&
		                PatchBytes(kVnCountImm, {0xC5, 0x00, 0x00, 0x00}, {c[0], c[1], c[2], c[3]}, "vmnodes: XAnim_s count");
		if (!ok)
		{
			Log("vmnodes: patch failed part-way (see above); features that need extra nodes stay off");
			return;
		}
		g_vnGrown = true;
		Log("vmnodes: viewmodel XAnim_s grown to %u entries (%u bytes) for trees built from now on", count, bytes);
	}
}
