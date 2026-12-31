// The sprint pose layered over a rechamber (MW2019+): BO3 doesn't write its sprint anims while the weapon state is busy
// (0x1427C1A60 / 0x1427BF2C0 skip weaponState 1-5, 8-9, 12-20, 21-33, ...), so a bolt cycled mid-sprint plays the bare
// rechamber with no sprint pose. MW plays its idle as the sprint's base with the sprint pose additive on top, so the
// rechamber keeps the pose; this does the same for the rechamber only (reload, melee, raise ... drop the pose there too).
// Client only, visual. Research: docs/research/SCRIPTED_RELOAD.md section 6. Included by weapon_tech.h after
// bo3_screload.h.
//
// The layer: an additive root of ours (bo3_vmnodes.h root pool: a child of node 0 after the dummy 197) over one leaf, the
// gun's sprint loop as a delta from its idle (tools/gen_sprint_additive.py: frame 0 = the idle, frames 1..N = the baked
// sprint loop, GDT type additive: it plays back as sprint - idle = MW's offset + cycle).
//   weight = the rechamber node's own weight (the hip + ADS pair's with rechamber_blend=) x the sprint factor x the ADS
//            fade. The engine crossfades sprint loop -> rechamber -> sprint loop, so base (1 - a) S + a R plus a (S - I)
//            is S + a (R - I): no pop either way. The ADS fade is MW's UpdateMovementAnimWeightRoot:
//            1 - clamp((ads - start) / (end - start)), from adsMovementAnimLerpStart/End, so a bolt cycled (partly) in ADS
//            gets no sprint pose (docs/research/IW8_SPRINT_RECHAMBER.md).
//   phase  = the sprint loop node's (73, or 76 for the empty one) time while it plays, run on at the loop's own rate while
//            the rechamber plays, and handed back to that node when it starts again, so the cycle carries through.
//
// Config (flat lines, read at start):
//   sprint_layer=<weapon>,<additive xanim>[,<weight>[,<ads start>,<ads end>]]
//                                                      the gun's sprint-pose additive (weight default 1; the layer fades
//                                                      out as the ADS fraction goes start -> end, default 0 -> 1); a gun
//                                                      without a line takes its wop_alias source's
//   sprint_layer_debug=1                               bind lines and a 2 Hz trace while sprinting
#pragma once

namespace
{
	constexpr int kSlyMaxGuns = 64;
	constexpr size_t kSlyPsSprintState = 0x8C;  // 11 sprint in, 12 loop, 13 out (bo3_interrupt.h)
	constexpr uint64_t kSlyPmfSprinting = 0x20;  // pm_flags (ps+0x10)
	constexpr uint32_t kSlyLoopNodes[2] = {73, 76};  // sprintLoopAnim, its empty twin (ps anims 61 / 65 via 0x1427CC980)
	constexpr uint32_t kSlyInNodes[2] = {72, 75};    // sprintInAnim, its empty twin (ps anims 60 / 64)

	struct SlyGun
	{
		char weapon[64], xanim[96];
		float weight, adsStart, adsEnd;
	};
	SlyGun g_slyGuns[kSlyMaxGuns];
	int g_slyCount;
	bool g_slyDebug;
	int g_slyRootIdx = -1;  // our additive root's index in the vmnodes root pool

	bool ParseSprintLayerLine(const char *line, bool &known)
	{
		known = strncmp(line, "sprint_layer", 12) == 0 && (line[12] == '=' || line[12] == '_');
		if (!known)
			return true;
		int v;
		if (sscanf_s(line, "sprint_layer_debug=%d", &v) == 1)
			return (g_slyDebug = v != 0), true;
		if (strncmp(line, "sprint_layer=", 13) != 0)
			return false;
		char f[5][96] = {};
		const int n = SlotSplit(line + 13, f, 5);
		if (n < 2 || !f[0][0] || !f[1][0])
			return false;
		SlyGun *g = nullptr;
		for (int i = 0; i < g_slyCount && !g; i++)
			if (!_stricmp(g_slyGuns[i].weapon, f[0]))
				g = &g_slyGuns[i];
		if (!g)
		{
			if (g_slyCount >= kSlyMaxGuns)
				return false;
			g = &g_slyGuns[g_slyCount++];
		}
		strcpy_s(g->weapon, f[0]);
		strcpy_s(g->xanim, f[1]);
		g->weight = n >= 3 && f[2][0] ? static_cast<float>(atof(f[2])) : 1.0f;
		g->adsStart = n >= 4 && f[3][0] ? static_cast<float>(atof(f[3])) : 0.0f;
		g->adsEnd = n >= 5 && f[4][0] ? static_cast<float>(atof(f[4])) : 1.0f;
		if (g_slyRootIdx < 0)
			g_slyRootIdx = VnClaimRoot();
		VnRequire(kVnPoolSprint, 1);
		return true;
	}

	struct SlyView
	{
		uint8_t *xa = nullptr;
		int variant = -1;
		const SlyGun *gun = nullptr;
		bool bound = false, smallLogged = false, waitLogged = false;
		bool handoff = false, inSnapped = false, loopSet = false;  // the way back into the sprint after a rechamber
		uint32_t rechNode = 0;
		float sprint = 0, w = 0, phase = 0, lastLoopW = 0;
		double last = -1, nextTrace = 0;
		int lastState = -1;
	} g_slyView;
	VmPerClient g_vpcSlyView(g_slyView);  // bo3_client.h

	uint32_t SlyRoot() { return VnPoolBase(kVnPoolRoot) + static_cast<uint32_t>(g_slyRootIdx); }
	uint32_t SlyLeaf() { return VnPoolBase(kVnPoolSprint); }

	float SlyInfoF(void *tree, uint32_t node, size_t off)
	{
		const uint32_t i = node ? Engine().getInfo(tree, node) : 0;
		return i ? *reinterpret_cast<const float *>(At<uint8_t>(kXAnimInfo + 0x58 * i) + off) : -1.0f;
	}

	bool SlyBind(const SlyGun &g, void *tree, uint8_t *xa)
	{
		const uint32_t R = SlyRoot(), L = SlyLeaf();
		if (!VnBindRootKids(xa))
			return false;
		const bool rootOk = VnU16(xa, R, 0x02) == 1 && (VnU16(xa, R, 0x10) & 0x10) && VnU16(xa, R, 0x12) == L && VnU16(xa, R, 0x08) == 0;
		const bool leafOk = VnU16(xa, L, 0x02) == 0 && VnU16(xa, L, 0x08) == R;
		const char *have = leafOk ? VnPartsName(reinterpret_cast<const uint8_t *>(VnU64(xa, L, 0x10))) : nullptr;
		if (rootOk && have && !_stricmp(have, g.xanim))
			return true;
		if (Engine().getInfo(tree, R) || Engine().getInfo(tree, L))
			return false;  // infos made for the old layout: they go when their weight does
		if (!VnMakeLeaf(xa, L, R, g.xanim))
			return false;
		uint8_t *e = VnEntry(xa, R);
		*reinterpret_cast<uint32_t *>(e + 0x00) = 1u << 16;                          // +0x02 = 1 child
		*reinterpret_cast<uint64_t *>(e + 0x08) = 0;                                  // under node 0
		*reinterpret_cast<uint64_t *>(e + 0x10) = 0x10ull | static_cast<uint64_t>(L) << 16;  // additive, first child L
		if (g_slyDebug || g_vnDebug)
			Log("sprint_layer: %s: root %u (additive, child of 0; root children 1..%u) -> leaf %u '%s'", g.weapon, R, VnRootKids(), L, g.xanim);
		return true;
	}

	void SlyVmFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		SlyView &f = g_slyView;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		uint8_t *xa = tree && FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		if (variant != f.variant || xa != f.xa)
		{
			f = SlyView();
			f.variant = variant, f.xa = xa;
			const uint8_t *vdef = variant ? At<uint8_t *>(kWeaponVariants)[variant] : nullptr;
			const char *name = vdef && FastReadable(vdef, 8) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
			// the gun's own line, else its wop_alias source's
			for (int pass = 0; pass < 2 && name && FastReadable(name, 1) && !f.gun; pass++, name = WtAliasSource(name))
				for (int i = 0; i < g_slyCount && !f.gun; i++)
					if (!_stricmp(g_slyGuns[i].weapon, name))
						f.gun = &g_slyGuns[i];
		}
		if (!f.gun || !xa)
			return;
		if (!VnGrownXa(tree))
		{
			if (!f.smallLogged)
				Log("sprint_layer: %s: this viewmodel's XAnim_s isn't the grown one (allocated before the DLL loaded?); off here", f.gun->weapon);
			f.smallLogged = true;
			return;
		}
		float dt = f.last < 0 ? 0.0f : static_cast<float>(now - f.last);
		dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
		f.last = now;
		if (!f.bound || VnU16(xa, 0, 0x02) != VnRootKids() || VnU16(xa, SlyLeaf(), 0x08) != SlyRoot())
		{
			const bool was = f.bound;
			f.bound = SlyBind(*f.gun, tree, xa);
			if (!f.bound)
			{
				if (!f.waitLogged && g_slyDebug)
					Log("sprint_layer: %s: waiting to bind (root %u children, old infos alive, or '%s' not loaded)", f.gun->weapon,
					    VnU16(xa, 0, 0x02), f.gun->xanim);
				f.waitLogged = true;
				f.w = 0;
				return;
			}
			if (!was)
				f.waitLogged = false;
		}
		const uint32_t R = SlyRoot(), L = SlyLeaf();
		const uint8_t *parts = reinterpret_cast<const uint8_t *>(VnU64(xa, L, 0x10));
		const int frames = parts && FastReadable(parts, 0x58) ? *reinterpret_cast<const uint16_t *>(parts + kPartsFrames) : 0;
		const float fps = parts && FastReadable(parts, 0x58) ? *reinterpret_cast<const float *>(parts + kPartsFps) : 0.0f;
		const int loopFrames = frames - 1;  // the sprint loop's own frames (frame 0 is the idle reference)
		if (loopFrames < 2 || fps <= 0)
			return;

		const int state = *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
		const int sprintState = *reinterpret_cast<int32_t *>(ps + kSlyPsSprintState);
		const bool sprinting = (*reinterpret_cast<uint64_t *>(ps + 0x10) & kSlyPmfSprinting) || (sprintState >= 11 && sprintState <= 13);
		const bool rech = state == 8 || state == 9;
		if (rech)
			f.rechNode = static_cast<uint32_t>(*reinterpret_cast<int32_t *>(vm + kVmRightAnim));
		float rechW = f.rechNode ? SlyInfoF(tree, f.rechNode, 0x20) : 0.0f;
		if (rechW < 0)
			rechW = 0;
		if (f.rechNode == kRbHip || f.rechNode == kRbAds)  // rechamber_blend splits the weight between the two (bo3_rechblend.h)
		{
			const float ow = SlyInfoF(tree, f.rechNode == kRbHip ? kRbAds : kRbHip, 0x20);
			rechW += ow > 0 ? ow : 0;
		}
		if (!rech && rechW < 0.001f)
			f.rechNode = 0;
		f.sprint = Approach(f.sprint, sprinting ? 1.0f : 0.0f, dt / 0.15f);

		// Phase: the engine's sprint loop while it plays (and we're off), else run on at the loop's own rate.
		float loopW = 0, loopT = -1;
		uint32_t loopNode = 0;
		for (uint32_t n : kSlyLoopNodes)
		{
			const float lw = SlyInfoF(tree, n, 0x20);
			if (lw > loopW)
				loopW = lw, loopT = SlyInfoF(tree, n, 0x10), loopNode = n;
		}
		// (not while a handoff waits to give the loop our phase: the loop's own time is the fresh 0 it starts at)
		if (f.w < 0.001f && loopW > 0.01f && loopT >= 0 && !(f.handoff && !f.loopSet))
			f.phase = loopT;
		else
			f.phase = static_cast<float>(fmod(f.phase + dt * fps / (loopFrames - 1), 1.0));
		// The way back: a rechamber that ends mid-sprint goes idle (weapon state 58, node 1), then sprint in (59, node 72),
		// then the loop (node 73, from time 0). The layer stays on over the idle (idle + (S - I) = the sprint pose), the
		// sprint in is put at its last frame (the sprint pose) and the layer fades as it comes in, and the loop is given
		// the layer's phase when it starts, so the gun stays in its sprint pose and the cycle carries on.
		const int playing = *reinterpret_cast<int32_t *>(vm + kVmRightAnim);
		if (!rech && f.rechNode == 0 && f.w >= 0.001f && sprinting && !f.handoff)
			f.handoff = true, f.inSnapped = false, f.loopSet = false;
		float inW = 0;
		if (f.handoff)
		{
			for (uint32_t n : kSlyInNodes)
			{
				if (static_cast<uint32_t>(playing) == n && !f.inSnapped)
				{
					SetNodeTime(dobj, n, 0.999f);
					f.inSnapped = true;
				}
				const float iw = SlyInfoF(tree, n, 0x20);
				inW = iw > inW ? iw : inW;
			}
			inW = loopW > inW ? loopW : inW;
			if (loopNode && !f.loopSet && loopW >= 0.001f)
			{
				SetNodeTime(dobj, loopNode, f.phase);
				f.loopSet = true;
			}
			const bool way = playing == 1 || playing == static_cast<int>(kSlyInNodes[0]) || playing == static_cast<int>(kSlyInNodes[1]) ||
			                 playing == static_cast<int>(kSlyLoopNodes[0]) || playing == static_cast<int>(kSlyLoopNodes[1]);
			if (!sprinting || rech || !way || (f.loopSet && inW >= 0.999f))
				f.handoff = false;
		}
		f.lastLoopW = loopW < 0 ? 0 : loopW;

		// MW's ADS fade (UpdateMovementAnimWeightRoot): start >= end is a step at start, as there
		const float ads = Clamp01(*reinterpret_cast<float *>(ps + kPsAdsFraction));
		const float span = f.gun->adsEnd - f.gun->adsStart;
		const float adsW = span > 0 ? 1.0f - Clamp01((ads - f.gun->adsStart) / span) : ads < f.gun->adsStart ? 1.0f : 0.0f;
		const float target = f.gun->weight * f.sprint * adsW * (f.handoff ? 1.0f - (inW > 1 ? 1 : inW) : rechW);
		f.w = target;
		auto setGoal = Engine().setGoal;
		setGoal(dobj, R, f.w < 0.001f ? 0.0f : f.w, 0.0f, 1.0f, 0, 0, 0);
		setGoal(dobj, L, f.w < 0.001f ? 0.0f : 1.0f, 0.0f, 0.0f, 0, 0, 0);
		if (f.w >= 0.001f)
			LocoSetTime(dobj, L, (1.0f + f.phase * (loopFrames - 1)) / (frames - 1));
		if (g_slyDebug && (state != f.lastState || f.handoff || (sprinting && now >= f.nextTrace)))
		{
			f.nextTrace = now + 0.5;
			Log("sprint_layer: trace state %d playing %d sprint %d pmf %llx | rech node %u w %.2f | loop node %u w %.2f t %.3f | ads %.2f | layer w %.2f phase %.3f "
			    "(root %.2f leaf %.2f)%s",
			    state, *reinterpret_cast<int32_t *>(vm + kVmRightAnim), sprintState, static_cast<unsigned long long>(*reinterpret_cast<uint64_t *>(ps + 0x10)), f.rechNode, rechW, loopNode,
			    loopW, loopT, ads, f.w, f.phase, SlyInfoF(tree, R, 0x20), SlyInfoF(tree, L, 0x20), f.handoff ? " handoff" : "");
		}
		f.lastState = state;
	}

	void InstallSprintLayer()
	{
		if (!g_slyCount || g_slyVmFrame || WtDebugSkip("sprintlayer"))
			return;
		if (!g_vnGrown || !g_additiveHooked)
		{
			Log("sprint_layer: needs the extra viewmodel nodes and the viewmodel hook (%s); not installed",
			    !g_vnGrown ? "vmnodes didn't install: see above" : "anim hook not in");
			return;
		}
		g_slyVmFrame = &SlyVmFrame;
		IkAddAdditiveRoot(SlyRoot());  // the sprint pose moves the arms: no IK calibration under it
		Log("sprint_layer: on for %d gun(s); additive root %u, leaf %u", g_slyCount, SlyRoot(), SlyLeaf());
		for (int i = 0; i < g_slyCount; i++)
			Log("sprint_layer:   %s: %s x %.2f, ADS fade %.2f -> %.2f", g_slyGuns[i].weapon, g_slyGuns[i].xanim, g_slyGuns[i].weight,
			    g_slyGuns[i].adsStart, g_slyGuns[i].adsEnd);
	}
}
