// MW-style viewmodel layers (MW2019 / MWII): the sprint as additives over the idle, and the per-hand attachment poses.
// Client only, visual. Included by weapon_tech.h after bo3_sprintlayer.h. Needs the grown viewmodel tree (bo3_vmnodes.h)
// and the viewmodel hook. Research: docs/research/MW_LAYERS.md.
//
// Sprint (mw_sprint=): MW plays walk_to_sprint / sprint_loop (+ sprint_offset_additive) / sprint_to_walk as additives
// on the idle; BO3 plays its sprint anims as whole poses. AutoPort exports the three as additive xanims (frame 0 = the
// reference pose, the idle for in and loop and sprint_to_walk's own end pose for out, so the out ends at no offset), and
// points the gun's sprintIn/Loop/OutAnim at the idle. Each frame the three leaves under our additive root take the
// engine's sprint nodes' weights (in 72 / 75, loop 73 / 76, out 74 / 77: ps anims 60-62 and their empty twins 64-66),
// so BO3's own crossfades and timings drive them; in and out also take their node's time, the loop runs its own phase
// (its node plays the idle). The layer fades with ADS as MW's movement root does (UpdateMovementAnimWeightRoot:
// 1 - clamp((ads - start) / (end - start)), start >= end a step at start; docs/research/IW8_SPRINT_RECHAMBER.md), per
// gun from adsMovementAnimLerpStart / End (default 0 -> 1, as sprint_layer=).
// Rechamber hold (opt-in per gun): BO3 stops writing its sprint anims over a rechamber, so by default the layer drops
// there as BO3's own sprint does; with mw_sprint_rechamber= the loop is held on over a rechamber mid-sprint (MW's base
// idle + the sprint additive). Not every gun wants it (MW's own split is down to ADS and timing, not a flag).
//
// Poses (mw_pose=): IW8 has two additive layers, fingers_left_root 117 -> 118 (pose_l_<attachment>) and
// fingers_right_root 119 -> 120 (pose_r_<stock>), weighted per frame by BG_CalcFingerPoseWeights: the anim-weighted
// average of every base clip's fingers_{in,out}_{start,end}_<side>_hand curve (no notes = 1), eased by a 0.1 s goal
// (PlayAdditiveFingerPoseAnims). Here: one additive root per hand over a leaf held at its last frame (the posed one;
// frame 0 is the reference), weight = that average (bo3_ik.h IkFingerWeights) eased the same way. The IK counts a pose as
// base and calibrates only while it is fully on (IkCur().poseW).
//
// Config (flat lines, read at start; a gun without a line takes its wop_alias source's):
//   mw_sprint=<weapon>,<in xanim>,<loop xanim>,<out xanim>[,<weight>][,rechamber]
//                              `rechamber`: the same as a bare mw_sprint_rechamber=<weapon>
//   mw_sprint_rechamber=<weapon>[,<0|1>][,<ads start>,<ads end>]
//                              hold the sprint over a rechamber mid-sprint (on with no 0 / 1; 0 turns off one a wop_alias
//                              source's line gives) and the layer's ADS fade (default 0, 1). A PaP without its own line
//                              takes its source's
//   mw_pose=<weapon>,<l|r>,<xanim>[,<weight>]
//   mw_pose_baked=<xanim>[,...] clips that already have the pose in them (a port's attachment clip with no base clip):
//                              the pose layers are off while one plays
//   mw_pose_blend=<s>          the pose weight's ease time (default 0.1, IW8's goal time)
//   mw_layers_debug=1|2        bind lines and a trace at 2 Hz (1, with the base leaves) or 20 Hz (2)
#pragma once

namespace
{
	constexpr int kMwlMaxGuns = 192;
	constexpr uint32_t kMwlSprintNodes[3][2] = {{72, 75}, {73, 76}, {74, 77}};  // in, loop, out (and the empty twins)

	struct MwlGun
	{
		char weapon[64];
		char sprint[3][96];  // in, loop, out ("" = none)
		float sprintWeight;
		char pose[2][96];    // left, right ("" = none)
		float poseWeight[2];
		int8_t rechamber;    // the sprint held over a rechamber: -1 not set here (the alias source's, else off), 0 / 1
		bool adsSet;         // adsStart / adsEnd given here (else the alias source's, else 0 -> 1)
		float adsStart, adsEnd;
	};
	MwlGun g_mwlGuns[kMwlMaxGuns];
	int g_mwlCount;
	int g_mwlDebug;  // 1: a 2 Hz trace, 2: 20 Hz
	bool g_mwlInstalled;
	float g_mwlPoseBlend = 0.1f;
	int g_mwlSprintRootIdx = -1, g_mwlPoseRootIdx[2] = {-1, -1};

	MwlGun *MwlGunNamed(const char *weapon, bool create)
	{
		for (int i = 0; i < g_mwlCount; i++)
			if (!_stricmp(g_mwlGuns[i].weapon, weapon))
				return &g_mwlGuns[i];
		if (!create || g_mwlCount >= kMwlMaxGuns || strlen(weapon) >= 64)
			return nullptr;
		MwlGun &g = g_mwlGuns[g_mwlCount++];
		memset(&g, 0, sizeof(g));
		strcpy_s(g.weapon, weapon);
		g.sprintWeight = g.poseWeight[0] = g.poseWeight[1] = 1.0f;
		g.rechamber = -1;
		g.adsStart = 0.0f, g.adsEnd = 1.0f;
		return &g;
	}

	bool ParseMwLayersLine(const char *line, bool &known)
	{
		known = strncmp(line, "mw_sprint=", 10) == 0 || strncmp(line, "mw_sprint_", 10) == 0 || strncmp(line, "mw_pose", 7) == 0 ||
		        strncmp(line, "mw_layers_", 10) == 0;
		if (!known)
			return true;
		int v;
		float fv;
		if (sscanf_s(line, "mw_layers_debug=%d", &v) == 1)
			return (g_mwlDebug = v < 0 ? 0 : v > 2 ? 2 : v), true;
		if (sscanf_s(line, "mw_pose_blend=%f", &fv) == 1)
			return (g_mwlPoseBlend = fv < 0 ? 0 : fv > 2 ? 2 : fv), true;
		if (strncmp(line, "mw_pose_baked=", 14) == 0)
		{
			// mw_pose_baked=<xanim>[,<xanim>...]: clips with the pose already in them
			char buf[1024];
			strcpy_s(buf, line + 14);
			for (char *ctx = nullptr, *t = strtok_s(buf, ", \t", &ctx); t; t = strtok_s(nullptr, ", \t", &ctx))
				IkAddPoseBaked(t);
			return true;
		}
		char f[7][96] = {};
		auto isNum = [](const char *t) {
			char *end;
			strtod(t, &end);
			return end != t && !*end;
		};
		if (strncmp(line, "mw_sprint_rechamber=", 20) == 0)
		{
			// <weapon>[,<0|1>][,<ads start>,<ads end>]
			const int n = SlotSplit(line + 20, f, 5);
			if (n < 1 || n > 4 || !f[0][0])
				return false;
			for (int k = 1; k < n; k++)
				if (!isNum(f[k]))
					return false;
			const bool sw = n == 2 || n == 4;  // the on / off field is there
			if (sw && strcmp(f[1], "0") && strcmp(f[1], "1"))
				return false;
			MwlGun *g = MwlGunNamed(f[0], true);
			if (!g)
				return false;
			g->rechamber = sw ? static_cast<int8_t>(f[1][0] == '1') : 1;
			if (n >= 3)
			{
				g->adsSet = true;
				g->adsStart = static_cast<float>(atof(f[n - 2]));
				g->adsEnd = static_cast<float>(atof(f[n - 1]));
			}
			return true;
		}
		if (strncmp(line, "mw_sprint=", 10) == 0)
		{
			int n = SlotSplit(line + 10, f, 7);
			// a trailing `rechamber` (the hold, as mw_sprint_rechamber=<weapon>)
			const bool rech = n >= 5 && !_stricmp(f[n - 1], "rechamber");
			n -= rech;
			if (n < 4 || n > 5 || !f[0][0] || !f[1][0] || !f[2][0] || !f[3][0] || (n == 5 && f[4][0] && !isNum(f[4])))
				return false;
			MwlGun *g = MwlGunNamed(f[0], true);
			if (!g)
				return false;
			for (int k = 0; k < 3; k++)
				strcpy_s(g->sprint[k], f[1 + k]);
			g->sprintWeight = n == 5 && f[4][0] ? static_cast<float>(atof(f[4])) : 1.0f;
			if (rech)
				g->rechamber = 1;
			if (g_mwlSprintRootIdx < 0)
				g_mwlSprintRootIdx = VnClaimRoot();
			VnRequire(kVnPoolMwSprint, 3);
			return true;
		}
		if (strncmp(line, "mw_pose=", 8) == 0)
		{
			const int n = SlotSplit(line + 8, f, 5);
			if (n < 3 || n > 4 || !f[0][0] || !f[2][0] || (_stricmp(f[1], "l") && _stricmp(f[1], "r")))
				return false;
			MwlGun *g = MwlGunNamed(f[0], true);
			if (!g)
				return false;
			const int h = (f[1][0] | 0x20) == 'r';
			strcpy_s(g->pose[h], f[2]);
			g->poseWeight[h] = n == 4 && f[3][0] ? static_cast<float>(atof(f[3])) : 1.0f;
			if (g_mwlPoseRootIdx[0] < 0)
				g_mwlPoseRootIdx[0] = VnClaimRoot(), g_mwlPoseRootIdx[1] = VnClaimRoot();
			VnRequire(kVnPoolMwPose, 2);
			return true;
		}
		return false;
	}

	uint32_t MwlSprintRoot() { return VnPoolBase(kVnPoolRoot) + static_cast<uint32_t>(g_mwlSprintRootIdx); }
	uint32_t MwlSprintLeaf(int k) { return VnPoolBase(kVnPoolMwSprint) + static_cast<uint32_t>(k); }
	uint32_t MwlPoseRoot(int h) { return VnPoolBase(kVnPoolRoot) + static_cast<uint32_t>(g_mwlPoseRootIdx[h]); }
	uint32_t MwlPoseLeaf(int h) { return VnPoolBase(kVnPoolMwPose) + static_cast<uint32_t>(h); }

	float MwlInfoF(void *tree, uint32_t node, size_t off)
	{
		const uint32_t i = node ? Engine().getInfo(tree, node) : 0;
		return i ? *reinterpret_cast<const float *>(At<uint8_t>(kXAnimInfo + 0x58 * i) + off) : -1.0f;
	}

	// Additive root R over `kids` consecutive leaves from L0 (leaf k = names[k]). True when it is (now) laid out so.
	bool MwlBindRoot(void *tree, uint8_t *xa, uint32_t R, uint32_t L0, int kids, const char *const *names, const char *what)
	{
		bool same = VnU16(xa, R, 0x02) == kids && (VnU16(xa, R, 0x10) & 0x10) && VnU16(xa, R, 0x12) == L0 && VnU16(xa, R, 0x08) == 0;
		for (int k = 0; k < kids && same; k++)
		{
			const uint32_t L = L0 + static_cast<uint32_t>(k);
			const char *have = VnU16(xa, L, 0x02) == 0 && VnU16(xa, L, 0x08) == R ? VnPartsName(reinterpret_cast<const uint8_t *>(VnU64(xa, L, 0x10))) : nullptr;
			same = have && !_stricmp(have, names[k]);
		}
		if (same)
			return true;
		if (Engine().getInfo(tree, R))
			return false;  // infos made for the old layout: they go when their weight does
		for (int k = 0; k < kids; k++)
			if (Engine().getInfo(tree, L0 + static_cast<uint32_t>(k)) || !VnMakeLeaf(xa, L0 + static_cast<uint32_t>(k), R, names[k]))
				return false;
		uint8_t *e = VnEntry(xa, R);
		*reinterpret_cast<uint32_t *>(e + 0x00) = static_cast<uint32_t>(kids) << 16;                    // +0x02 = children
		*reinterpret_cast<uint64_t *>(e + 0x08) = 0;                                                    // under node 0
		*reinterpret_cast<uint64_t *>(e + 0x10) = 0x10ull | static_cast<uint64_t>(L0) << 16;            // additive, first child
		if (g_mwlDebug || g_vnDebug)
			Log("mw_layers: %s: root %u (additive) -> leaves %u..%u ('%s'%s)", what, R, L0, L0 + kids - 1, names[0], kids > 1 ? ", ..." : "");
		return true;
	}

	// Frames and fps of a leaf's parts (0 when not readable).
	int MwlFrames(uint8_t *xa, uint32_t L, float *fps)
	{
		const uint8_t *parts = reinterpret_cast<const uint8_t *>(VnU64(xa, L, 0x10));
		if (!parts || !FastReadable(parts, 0x58))
			return 0;
		if (fps)
			*fps = *reinterpret_cast<const float *>(parts + kPartsFps);
		return *reinterpret_cast<const uint16_t *>(parts + kPartsFrames);
	}

	struct MwlView
	{
		uint8_t *xa = nullptr;
		int variant = -1;
		const MwlGun *gun = nullptr;
		bool sprintBound = false, poseBound[2] = {false, false};
		float poseW[2] = {0, 0};
		float fingE[2] = {0, 0};  // the fingers average of the clips without the pose baked in, eased
		float loopPhase = 0;
		bool hold = false;  // sprinting through a rechamber (and the engine's way back into the loop): the loop stays on
		float holdW = 0, adsW = 1;
		bool rechamber = false;           // the hold is on for this gun (mw_sprint_rechamber=, own line else the source's)
		float adsStart = 0, adsEnd = 1;   // the layer's ADS fade (the same chain)
		double last = -1, nextTrace = 0;
		bool waitLogged = false;
	} g_mwlView;
	VmPerClient g_vpcMwlView(g_mwlView);  // bo3_client.h

	void MwlVmFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		MwlView &f = g_mwlView;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		const uint64_t weapon = *reinterpret_cast<uint64_t *>(ps + kPsWeapon);
		const int variant = static_cast<int>(weapon & 0x1FF);
		uint8_t *xa = tree && FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		if (variant != f.variant || xa != f.xa)
		{
			f = MwlView();
			f.variant = variant, f.xa = xa;
			const uint8_t *vdef = variant ? At<uint8_t *>(kWeaponVariants)[variant] : nullptr;
			const char *name = vdef && FastReadable(vdef, 8) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
			// the layers: the first gun in the chain (own, then the wop_alias source) with a sprint or a pose; the rechamber
			// hold and the ADS fade: the first one that sets them (a gun can have just a mw_sprint_rechamber= line)
			bool rechSet = false, adsSet = false;
			for (int pass = 0; pass < 2 && name && FastReadable(name, 1); pass++, name = WtAliasSource(name))
			{
				const MwlGun *g = MwlGunNamed(name, false);
				if (!g)
					continue;
				if (!f.gun && (g->sprint[0][0] || g->pose[0][0] || g->pose[1][0]))
					f.gun = g;
				if (!rechSet && g->rechamber >= 0)
					rechSet = true, f.rechamber = g->rechamber > 0;
				if (!adsSet && g->adsSet)
					adsSet = true, f.adsStart = g->adsStart, f.adsEnd = g->adsEnd;
			}
			if (g_mwlDebug)
				Log("mw_layers: holding variant %d: %s (rechamber hold %s, ADS fade %.2f -> %.2f)", variant,
				    f.gun ? f.gun->weapon : "no mw_sprint / mw_pose line", f.rechamber ? "on" : "off", f.adsStart, f.adsEnd);
		}
		IkCur().poseW[0] = IkCur().poseW[1] = -1.0f;
		if (!f.gun && xa && tree && VnGrownXa(tree))
		{
			// a gun without lines in a tree our roots were on: they go off (the engine doesn't touch them)
			const int idx[3] = {g_mwlSprintRootIdx, g_mwlPoseRootIdx[0], g_mwlPoseRootIdx[1]};
			for (int k = 0; k < 3; k++)
				if (idx[k] >= 0)
				{
					const uint32_t R = VnPoolBase(kVnPoolRoot) + static_cast<uint32_t>(idx[k]);
					if (MwlInfoF(tree, R, 0x20) > 0)
						Engine().setGoal(dobj, R, 0.0f, 0.0f, 1.0f, 0, 0, 0);
				}
		}
		if (!f.gun || !xa)
			return;
		if (!VnGrownXa(tree))
		{
			if (!f.waitLogged)
				Log("mw_layers: %s: this viewmodel's XAnim_s isn't the grown one (allocated before the DLL loaded?); off here", f.gun->weapon);
			f.waitLogged = true;
			return;
		}
		float dt = f.last < 0 ? 0.0f : static_cast<float>(now - f.last);
		dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
		f.last = now;
		if (VnU16(xa, 0, 0x02) != VnRootKids() && !VnBindRootKids(xa))
			return;
		auto setGoal = Engine().setGoal;
		const MwlGun &g = *f.gun;

		// ---- sprint: mirror the engine's sprint nodes onto our additive leaves
		float sw[3] = {}, st[3] = {-1, -1, -1};
		if (g.sprint[0][0] && g_mwlSprintRootIdx >= 0)
		{
			const uint32_t R = MwlSprintRoot(), L0 = MwlSprintLeaf(0);
			if (!f.sprintBound || VnU16(xa, L0, 0x08) != R)
			{
				const char *names[3] = {g.sprint[0], g.sprint[1], g.sprint[2]};
				f.sprintBound = MwlBindRoot(tree, xa, R, L0, 3, names, g.weapon);
			}
			if (f.sprintBound)
			{
				float total = 0;
				for (int k = 0; k < 3; k++)
				{
					for (uint32_t n : kMwlSprintNodes[k])
					{
						const float w = MwlInfoF(tree, n, 0x20);
						if (w > sw[k])
							sw[k] = w, st[k] = MwlInfoF(tree, n, 0x10);
					}
					total += sw[k];
				}
				// MW keeps the sprint additive on over whatever the base plays; BO3 stops writing its sprint anims while the
				// weapon is busy. With the rechamber hold on (mw_sprint_rechamber=), over a rechamber mid-sprint (states
				// 8 / 9), and on the engine's way back (the idle, the sprint in, then the loop, which starts from time 0),
				// the loop is held on and the in's dip isn't replayed; our loop runs its own phase, so the cycle carries
				// through (sprint_layer= does this for baked sprints). Without it the layer follows BO3's own sprint nodes
				// down. Reload, melee, raise and the like drop the sprint there too, as in BO3.
				const int state = *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
				const int sprintState = *reinterpret_cast<int32_t *>(ps + 0x8C);
				const bool sprinting = (*reinterpret_cast<uint64_t *>(ps + 0x10) & 0x20) || (sprintState >= 11 && sprintState <= 13);
				const bool rech = state == 8 || state == 9;
				const int playing = *reinterpret_cast<int32_t *>(vm + kVmRightAnim);
				if (rech && sprinting && !f.hold && f.rechamber)
					f.hold = true, f.holdW = total > f.holdW ? total : f.holdW;
				if (f.hold)
				{
					// the way back: weapon states 58 (idle) and 59 (sprint in), or those nodes playing
					bool way = playing == 1 || state == 58 || state == 59;
					for (int k = 0; k < 2; k++)
						way = way || playing == static_cast<int>(kMwlSprintNodes[0][k]) || playing == static_cast<int>(kMwlSprintNodes[1][k]);
					if (!sprinting || (!rech && !way) || (!rech && sw[1] >= 0.999f))
						f.hold = false;
				}
				f.holdW = dt > 0 ? Approach(f.holdW, f.hold ? 1.0f : 0.0f, dt / 0.15f) : f.hold ? 1.0f : 0.0f;
				if (f.holdW > 0)
				{
					sw[0] *= 1.0f - f.holdW;
					const float lw = f.holdW * (1.0f - sw[2]);
					sw[1] = lw > sw[1] ? lw : sw[1];
					total = sw[0] + sw[1] + sw[2];
				}
				total = total > 1 ? 1 : total;
				// MW's ADS fade (UpdateMovementAnimWeightRoot): start >= end is a step at start, as there
				const float ads = Clamp01(*reinterpret_cast<float *>(ps + kPsAdsFraction));
				const float span = f.adsEnd - f.adsStart;
				f.adsW = span > 0 ? 1.0f - Clamp01((ads - f.adsStart) / span) : ads < f.adsStart ? 1.0f : 0.0f;
				const float rootW = total * g.sprintWeight * f.adsW;
				setGoal(dobj, R, rootW < 0.001f ? 0.0f : rootW, 0.0f, 1.0f, 0, 0, 0);
				for (int k = 0; k < 3; k++)
				{
					const uint32_t L = L0 + static_cast<uint32_t>(k);
					// below 0.001 the engine frees the info: an inactive leaf of a live layer is held just above it
					const float lw = rootW < 0.001f ? 0.0f : sw[k] > 0.0011f ? sw[k] : 0.0011f;
					setGoal(dobj, L, lw, 0.0f, 0.0f, 0, 0, 0);
					float fps = 0;
					const int frames = MwlFrames(xa, L, &fps);
					if (frames < 3 || fps <= 0 || lw <= 0)
						continue;
					float t;
					if (k == 1)  // the loop: its own phase while it plays
					{
						if (sw[1] < 0.001f)
							f.loopPhase = 0;
						else
							f.loopPhase = static_cast<float>(fmod(f.loopPhase + dt * fps / (frames - 2), 1.0));
						t = f.loopPhase;
					}
					else
						t = st[k] < 0 ? (k == 0 ? 0.0f : 1.0f) : st[k] > 1 ? 1.0f : st[k];
					// frame 0 is the reference: the clip plays frames 1..N-1
					LocoSetTime(dobj, L, (1.0f + t * (frames - 2)) / (frames - 1));
				}
			}
		}

		// ---- poses: one additive root per hand, the posed (last) frame, weighted by the fingers notes
		float fw[2] = {1, 1}, baked[2] = {0, 0};
		g_ikLeafDump = g_mwlDebug == 1 && now >= f.nextTrace;
		IkFingerWeights(tree, fw, baked);
		g_ikLeafDump = false;
		for (int h = 0; h < 2; h++)
		{
			if (!g.pose[h][0] || g_mwlPoseRootIdx[h] < 0)
				continue;
			const uint32_t R = MwlPoseRoot(h), L = MwlPoseLeaf(h);
			if (!f.poseBound[h] || VnU16(xa, L, 0x08) != R)
			{
				const char *names[1] = {g.pose[h]};
				f.poseBound[h] = MwlBindRoot(tree, xa, R, L, 1, names, h ? "right pose" : "left pose");
				if (!f.poseBound[h])
					continue;
			}
			// The fingers curves ease (IW8's 0.1 s goal); the share of mw_pose_baked clips (which have the pose in them) follows
			// the engine's own crossfade weights at once, or every baked fire / raise would double the pose for 0.1 s.
			f.fingE[h] = g_mwlPoseBlend > 0 && dt > 0 && f.last >= 0 ? Approach(f.fingE[h], fw[h], dt / g_mwlPoseBlend) : fw[h];
			f.poseW[h] = f.fingE[h] * (1.0f - baked[h]) * g.poseWeight[h];
			setGoal(dobj, R, f.poseW[h] < 0.001f ? 0.0f : f.poseW[h], 0.0f, 1.0f, 0, 0, 0);
			setGoal(dobj, L, f.poseW[h] < 0.001f ? 0.0f : 1.0f, 0.0f, 0.0f, 0, 0, 0);
			if (f.poseW[h] >= 0.001f)
				LocoSetTime(dobj, L, 0.999f);
			IkCur().poseW[h] = f.poseW[h] / (g.poseWeight[h] > 0 ? g.poseWeight[h] : 1.0f);
		}

		if (g_mwlDebug && now >= f.nextTrace)
		{
			f.nextTrace = now + (g_mwlDebug > 1 ? 0.05 : 0.5);
			Log("mw_layers: %s state %d sprint %d hold %.2f ads fade %.2f | sprint in %.2f@%.2f loop %.2f (phase %.2f) out %.2f@%.2f | fingers L %.2f R %.2f "
			    "baked %.2f pose L %.2f R %.2f | roots %.2f / %.2f %.2f",
			    g.weapon, *reinterpret_cast<int32_t *>(ps + kPsWeaponState), *reinterpret_cast<int32_t *>(ps + 0x8C), f.holdW, f.adsW, sw[0], st[0], sw[1],
			    f.loopPhase, sw[2], st[2], fw[0], fw[1], baked[0], f.poseW[0], f.poseW[1],
			    g_mwlSprintRootIdx >= 0 ? MwlInfoF(tree, MwlSprintRoot(), 0x20) : -1.0f,
			    g_mwlPoseRootIdx[0] >= 0 ? MwlInfoF(tree, MwlPoseRoot(0), 0x20) : -1.0f,
			    g_mwlPoseRootIdx[1] >= 0 ? MwlInfoF(tree, MwlPoseRoot(1), 0x20) : -1.0f);
		}
	}

	void InstallMwLayers()
	{
		if (!g_mwlCount || g_mwlInstalled || WtDebugSkip("mwlayers"))
			return;
		if (!g_vnGrown || !g_additiveHooked)
		{
			Log("mw_layers: needs the extra viewmodel nodes and the viewmodel hook (%s); not installed",
			    !g_vnGrown ? "vmnodes didn't install: see above" : "anim hook not in");
			return;
		}
		g_mwlVmFrame = &MwlVmFrame;
		g_mwlInstalled = true;
		if (g_mwlSprintRootIdx >= 0)
			IkAddAdditiveRoot(MwlSprintRoot());  // the sprint moves the arms: no IK calibration under it (poses count as base)
		int sprints = 0, poses = 0, holds = 0;
		for (int i = 0; i < g_mwlCount; i++)
			sprints += g_mwlGuns[i].sprint[0][0] != 0, poses += (g_mwlGuns[i].pose[0][0] != 0) + (g_mwlGuns[i].pose[1][0] != 0),
			    holds += g_mwlGuns[i].rechamber > 0;
		Log("mw_layers: on for %d gun(s): %d additive sprint(s) (%d with the rechamber hold), %d pose layer(s); sprint root %d, pose roots "
		    "%d / %d, pose blend %.2f",
		    g_mwlCount, sprints, holds, poses, g_mwlSprintRootIdx >= 0 ? static_cast<int>(MwlSprintRoot()) : -1,
		    g_mwlPoseRootIdx[0] >= 0 ? static_cast<int>(MwlPoseRoot(0)) : -1, g_mwlPoseRootIdx[1] >= 0 ? static_cast<int>(MwlPoseRoot(1)) : -1,
		    g_mwlPoseBlend);
		if (g_mwlDebug)
			for (int i = 0; i < g_mwlCount; i++)
				Log("mw_layers:   %s: sprint '%s' / '%s' / '%s' x %.2f, rechamber hold %s, ADS fade %s%.2f -> %.2f | pose l '%s' r '%s'",
				    g_mwlGuns[i].weapon, g_mwlGuns[i].sprint[0], g_mwlGuns[i].sprint[1], g_mwlGuns[i].sprint[2], g_mwlGuns[i].sprintWeight,
				    g_mwlGuns[i].rechamber < 0 ? "-" : g_mwlGuns[i].rechamber ? "on" : "off", g_mwlGuns[i].adsSet ? "" : "(default) ",
				    g_mwlGuns[i].adsStart, g_mwlGuns[i].adsEnd, g_mwlGuns[i].pose[0], g_mwlGuns[i].pose[1]);
	}
}
