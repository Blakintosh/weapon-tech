// Hip / ADS rechamber blend (MW2019): BO3 picks the hip rechamber (node 11, rechamberAnim) or the ADS one (node 108,
// adsRechamberAnim) once, at the shot, and plays it to the end, so aiming in during a hip bolt (or out during an ADS one)
// shows the wrong clip at full weight. MW plays the two as one anim group, reweighted every frame from the ADS fraction:
// hip 1 - ads, ADS ads, the clips kept in step (CG_WeaponAnimGroup_Update / _CalcWeights / _CalcHipAdsAnimWeights;
// only on guns whose sight has rechamberWhileAds). Client only, visual. Research: docs/research/IW8_SPRINT_RECHAMBER.md
// section 5. Included by weapon_tech.h after bo3_sprintlayer.h.
//
// The engine keeps its node (the one it picked: its rate, notes and end): its goal weight is scaled to its share, and the
// other node plays at rate 0 at the engine node's time with the rest. BO3 switches these nodes with no blend (weight 1
// at the start, 0 at the end, seen in the harness); a goal the engine writes over ours is taken as its new weight, so a
// blended start or end still carries through. The pair's total is what the sprint layer gates on (bo3_sprintlayer.h).
//
// Config (flat lines, read at start):
//   rechamber_blend=<weapon>          blend this gun's hip and ADS rechambers (both clips set in its weapon; a gun
//                                     without a line takes its wop_alias source's)
//   rechamber_blend_debug=1           bind lines and a trace each frame of a rechamber
#pragma once

namespace
{
	constexpr int kRbMaxGuns = 64;
	// The least we write on the engine's node: XAnim frees an info that falls to ~0 (1e-4 did), and that node carries the
	// clip's time and notes. Also makes a 0 from the engine stand out.
	constexpr float kRbFloor = 0.005f;

	struct RbGun
	{
		char weapon[64];
	};
	RbGun g_rbGuns[kRbMaxGuns];
	int g_rbCount;
	bool g_rbDebug;

	bool ParseRechamberBlendLine(const char *line, bool &known)
	{
		known = strncmp(line, "rechamber_blend", 15) == 0 && (line[15] == '=' || line[15] == '_');
		if (!known)
			return true;
		int v;
		if (sscanf_s(line, "rechamber_blend_debug=%d", &v) == 1)
			return (g_rbDebug = v != 0), true;
		if (strncmp(line, "rechamber_blend=", 16) != 0)
			return false;
		char f[2][96] = {};
		const int n = SlotSplit(line + 16, f, 2);
		if (n != 1 || !f[0][0])
			return false;
		for (int i = 0; i < g_rbCount; i++)
			if (!_stricmp(g_rbGuns[i].weapon, f[0]))
				return true;
		if (g_rbCount >= kRbMaxGuns)
			return false;
		strcpy_s(g_rbGuns[g_rbCount++].weapon, f[0]);
		g_rbWanted = true;
		return true;
	}

	struct RbView
	{
		int variant = -1;
		const RbGun *gun = nullptr;
		bool ok = false;      // the variant has both clips
		uint32_t active = 0;  // the engine's node while we split, else 0
		float g = 0;          // the engine's weight for it
		float written = -1;   // the goal we last wrote on it
		double lostAt = -1;   // when the engine moved on with its node still weighted
		void *tree = nullptr; // the tree we split on
	} g_rbView;
	VmPerClient g_vpcRbView(g_rbView);  // bo3_client.h

	float *RbInfo(void *tree, uint32_t node)
	{
		const uint32_t i = Engine().getInfo(tree, node);
		return i ? reinterpret_cast<float *>(At<uint8_t>(kXAnimInfo + 0x58 * i)) : nullptr;
	}

	// Gives the engine its node back at its own weight and takes the other one out.
	void RbRelease(RbView &f, void *dobj, void *tree)
	{
		const uint32_t other = f.active == kRbHip ? kRbAds : kRbHip;
		if (const float *a = RbInfo(tree, f.active))
			Engine().setGoal(dobj, f.active, f.g, 0.0f, a[9], 0, 0, 0);
		if (RbInfo(tree, other))
			Engine().setGoal(dobj, other, 0.0f, 0.0f, 0.0f, 0, 0, 0);
		if (g_rbDebug)
			Log("rechamber_blend: %s: release node %u (weight %.2f)", f.gun->weapon, f.active, f.g);
		f.active = 0, f.written = -1, f.lostAt = -1;
	}

	void RbVmFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		RbView &f = g_rbView;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		const int variant = static_cast<int>(*reinterpret_cast<uint64_t *>(ps + kPsWeapon) & 0x1FF);
		if (variant != f.variant)
		{
			if (f.active && f.tree == tree && tree)
				RbRelease(f, dobj, tree);  // switched away mid-bolt on the same tree: don't leave our node weighted
			f = RbView();
			f.variant = variant;
			const uint8_t *vdef = variant ? At<uint8_t *>(kWeaponVariants)[variant] : nullptr;
			const char *name = vdef && FastReadable(vdef, kVariantAnims + 8) ? *reinterpret_cast<const char *const *>(vdef) : nullptr;
			for (int pass = 0; pass < 2 && name && FastReadable(name, 1) && !f.gun; pass++, name = WtAliasSource(name))
				for (int i = 0; i < g_rbCount && !f.gun; i++)
					if (!_stricmp(g_rbGuns[i].weapon, name))
						f.gun = &g_rbGuns[i];
			if (f.gun)
			{
				const char *const *anims = *reinterpret_cast<const char *const *const *>(vdef + kVariantAnims);
				const char *hip = anims && FastReadable(anims, 8 * 197) ? anims[kRbHip] : nullptr;
				const char *ads = anims && FastReadable(anims, 8 * 197) ? anims[kRbAds] : nullptr;
				hip = hip && FastReadable(hip, 1) && hip[0] ? hip : nullptr;
				ads = ads && FastReadable(ads, 1) && ads[0] ? ads : nullptr;
				f.ok = hip && ads && _stricmp(hip, ads) != 0;
				if (!f.ok || g_rbDebug)
					Log("rechamber_blend: %s: %s (hip '%s', ADS '%s')", f.gun->weapon, f.ok ? "on" : "off: needs two different rechamber clips",
					    hip ? hip : "", ads ? ads : "");
			}
		}
		if (!f.gun || !f.ok || !tree)
			return;

		const int state = *reinterpret_cast<int32_t *>(ps + kPsWeaponState);
		const uint32_t playing = static_cast<uint32_t>(*reinterpret_cast<int32_t *>(vm + kVmRightAnim));
		const bool rech = (state == 8 || state == 9) && (playing == kRbHip || playing == kRbAds);
		if (f.active && rech && playing != f.active)
			RbRelease(f, dobj, tree);  // the engine switched clips itself (a new shot): start over on its pick
		if (!f.active)
		{
			if (!rech)
				return;
			f.active = playing, f.written = -1, f.lostAt = -1, f.tree = tree;
		}
		if (f.tree != tree)
			return void(f.active = 0);  // a rebuilt tree: its infos (and our weights) are gone
		float *a = RbInfo(tree, f.active);
		if (!a)
			return RbRelease(f, dobj, tree);
		if (a[7] != f.written)
			f.g = a[7];  // the engine wrote its goal since our last write
		if (rech)
			f.lostAt = -1;
		else if (f.lostAt < 0)
			f.lostAt = now;
		// Done when the engine took its node out, or moved on and left it weighted for a while (another feature's).
		if (f.g < 0.001f || (f.lostAt >= 0 && now - f.lostAt > 0.5))
			return RbRelease(f, dobj, tree);

		const uint32_t other = f.active == kRbHip ? kRbAds : kRbHip;
		const float ads = Clamp01(*reinterpret_cast<float *>(ps + kPsAdsFraction));
		const float otherShare = other == kRbAds ? ads : 1.0f - ads;
		float mine = f.g * (1.0f - otherShare);
		mine = mine < kRbFloor ? kRbFloor : mine;
		const float theirs = f.g * otherShare;
		Engine().setGoal(dobj, f.active, mine, 0.0f, a[9], 0, 0, 0);
		f.written = a[7];  // as stored (the engine may round)
		Engine().setGoal(dobj, other, theirs < 0.001f ? 0.0f : theirs, 0.0f, 0.0f, 0, 0, 0);
		if (theirs >= 0.001f)
			LocoSetTime(dobj, other, a[4]);
		if (g_rbDebug)
		{
			const float *o = RbInfo(tree, other);
			Log("rechamber_blend: trace state %d playing %u ads %.3f | engine node %u t %.3f rate %.3f g %.2f -> %.3f | other %u t %.3f w %.3f -> %.3f",
			    state, playing, ads, f.active, a[4], a[9], f.g, mine, other, o ? o[4] : -1.0f, o ? o[8] : -1.0f, theirs);
		}
	}

	void InstallRechamberBlend()
	{
		if (!g_rbCount || g_rbVmFrame || WtDebugSkip("rechblend"))
			return;
		if (!g_additiveHooked)
		{
			Log("rechamber_blend: needs the viewmodel hook (anim hook not in); not installed");
			return;
		}
		g_rbVmFrame = &RbVmFrame;
		Log("rechamber_blend: on for %d gun(s): hip (node %u) and ADS (node %u) rechambers split by the ADS fraction", g_rbCount, kRbHip, kRbAds);
		for (int i = 0; i < g_rbCount; i++)
			Log("rechamber_blend:   %s", g_rbGuns[i].weapon);
	}
}
