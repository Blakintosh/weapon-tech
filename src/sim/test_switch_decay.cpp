// Standalone unit tests for Wave 21 Item 9 (WopSwitchDecay, stowed-weapon zeroing, gun-offset snapshot, and
// ApplyWeaponOffsets kickAngles continuity/idle-write contract). Zero engine dependencies.
//
// Build (x64 MSVC):
//   cl /nologo /O2 /MT /EHsc /std:c++17 /W4 /WX /Isrc src\sim\test_switch_decay.cpp /Fe:build\sim\test_switch_decay.exe
#define _CRT_SECURE_NO_WARNINGS
#include "engine_stub.h"
#include "bo3_wop.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{
	int g_pass = 0;
	int g_fail = 0;

	void Check(bool ok, const char *what)
	{
		if (ok)
			g_pass++;
		else
		{
			g_fail++;
			printf("FAIL: %s\n", what);
		}
	}

	bool Near(float a, float b, float eps = 1e-5f) { return fabsf(a - b) <= eps; }

	// Minimal harness mirroring ApplyWeaponOffsets's switch-decay + cg->kickAngles write contract.
	struct SwitchHarness
	{
		WopSwitchDecay decay;
		WopWeapon *prevWop = nullptr;
		float va[3] = {}, vo[3] = {}, wa[3] = {}, wo[3] = {}, ka[3] = {};
		float cgKickAngles[3] = {};
		int kickWrites = 0;
		bool wasLive = false;
		float camShake[3] = {1.0f, 1.0f, 1.0f};
		bool camPitchUp = false;
		int decayMs = 200;

		void Tick(WopWeapon *curW, float dt, double now)
		{
			if (prevWop != nullptr && prevWop != curW)
			{
				const WopWeapon &prev = *prevWop;
				float snapVA[3], snapVO[3], snapWA[3], snapWO[3], snapKA[3];
				snapVA[0] = prev.viewAngles[0] * camShake[0];
				if (camPitchUp)
					snapVA[0] = -fabsf(snapVA[0]);
				snapVA[1] = prev.viewAngles[1] * camShake[0];
				snapVA[2] = prev.viewAngles[2] * camShake[1];
				for (int i = 0; i < 3; i++)
					snapVO[i] = prev.viewOrigin[i] * camShake[2];
				WopComputeGunOffsets(prev, snapWA, snapWO);
				if (prev.hasSpring[0])
				{
					snapKA[0] = prev.viewKickOut[0];
					snapKA[1] = prev.viewKickOut[1];
					snapKA[2] = prev.viewKickOut[2];
				}
				else
					snapKA[0] = snapKA[1] = snapKA[2] = 0.0f;

				BeginWopSwitchDecay(decay, snapVA, snapVO, snapWA, snapWO, snapKA, static_cast<float>(decayMs) * 0.001f);
				ZeroWopWeaponState(*prevWop, now);
			}
			prevWop = curW;

			StepWopSwitchDecay(decay, dt, va, vo, wa, wo, ka);

			const bool curLive = curW && curW->live;
			if (curLive || decay.active || wasLive)
			{
				cgKickAngles[0] = (curLive ? curW->viewKickOut[0] : 0.0f) + ka[0];
				cgKickAngles[1] = (curLive ? curW->viewKickOut[1] : 0.0f) + ka[1];
				cgKickAngles[2] = (curLive ? curW->viewKickOut[2] : 0.0f) + ka[2];
				kickWrites++;
			}
			wasLive = curLive || decay.active;
		}
	};

	WopWeapon MakeTestWeapon(const char *name)
	{
		WopWeapon w{};
		strcpy_s(w.weapon, name);
		w.fireTime = 0.08f;
		w.hasSpring[0] = true;
		w.hasSpring[1] = true;
		w.springs[0][0] = {15.0f, 10.0f, 1800.0f, 0.08f, 1.0f, 1.0f, 1.0f, 3.0f, 0.2f};
		w.springs[0][1] = {12.0f, 8.0f, 2000.0f, 0.08f, 1.0f, 1.0f, 1.0f, 3.0f, 0.2f};
		w.springs[1][0] = {10.0f, 6.0f, 700.0f, 0.25f, 1.0f, 1.0f, 1.0f, 2.0f, 0.1f};
		w.springs[1][1] = {8.0f, 5.0f, 1000.0f, 0.25f, 1.0f, 1.0f, 1.0f, 2.0f, 0.1f};
		w.gunKickScale[0] = 1.0f;
		w.gunKickScale[1] = 1.0f;
		return w;
	}

	// Case 1: Peak A -> S (stock weapon) continuity at 60 fps.
	void TestCase1_PeakAToStock()
	{
		WopWeapon a = MakeTestWeapon("ar_test_a");
		a.viewKickOut[0] = -8.0f;
		a.viewKickOut[1] = 2.0f;
		a.viewKickOut[2] = 0.4f;
		a.weaponAngles[0] = -5.0f;
		a.weaponAngles[1] = 0.0f;
		a.weaponAngles[2] = 3.0f;
		a.weaponOrigin[0] = -2.0f;
		a.weaponOrigin[1] = 0.0f;
		a.weaponOrigin[2] = 0.5f;
		a.viewAngles[0] = -1.5f;
		a.viewAngles[1] = 0.6f;
		a.viewAngles[2] = -0.8f;
		a.viewOrigin[0] = -0.4f;
		a.viewOrigin[1] = 0.1f;
		a.viewOrigin[2] = 0.2f;
		a.live = true;

		SwitchHarness h;
		h.camShake[0] = 0.8f;
		h.camShake[1] = 0.5f;
		h.camShake[2] = 0.6f;

		const float dt60 = 1.0f / 60.0f;
		double t = 10.0;
		h.Tick(&a, dt60, t);
		Check(Near(h.cgKickAngles[0], -8.0f) && Near(h.cgKickAngles[1], 2.0f), "Case1: frame 0 holds A kickAngles");

		// Switch A -> S (nullptr) on next tick
		t += dt60;
		h.Tick(nullptr, dt60, t);
		const float dKickP = fabsf(h.cgKickAngles[0] - (-8.0f));
		const float dKickY = fabsf(h.cgKickAngles[1] - 2.0f);
		const float dWpnP = fabsf(h.wa[0] - (-5.0f));
		const float dWpnR = fabsf(h.wa[2] - 3.0f);
		const float dWpnX = fabsf(h.wo[0] - (-2.0f));
		const float dViewP = fabsf(h.va[0] - (-1.5f * 0.8f));
		const float dViewR = fabsf(h.va[2] - (-0.8f * 0.5f));
		const float dViewX = fabsf(h.vo[0] - (-0.4f * 0.6f));
		Check(h.decay.active, "Case1: decay active on A -> S tick 1");
		Check(dKickP < 0.2f && dKickY < 0.2f, "Case1: |delta kickAngle| < 0.2 deg on A -> S tick 1 at 60 fps");
		Check(dWpnP < 0.2f && dWpnR < 0.2f && dWpnX < 0.1f, "Case1: weaponAngles/Origin continuous on A -> S tick 1");
		Check(dViewP < 0.05f && dViewR < 0.05f && dViewX < 0.02f, "Case1: cam_shake-baked viewAngles/Origin continuous");

		// Step past 200 ms -> settles to exact 0.0
		for (int i = 0; i < 15; i++)
		{
			t += dt60;
			h.Tick(nullptr, dt60, t);
		}
		Check(!h.decay.active, "Case1: decay inactive after 200 ms");
		Check(h.cgKickAngles[0] == 0.0f && h.cgKickAngles[1] == 0.0f && h.cgKickAngles[2] == 0.0f,
		      "Case1: cg->kickAngles lands on exact 0.0");
	}

	// Case 2: Peak A -> B (_wt -> _wt) continuity; never writes {0, 0, 0} on tick 1 (s_wasLive bug).
	void TestCase2_PeakAToB()
	{
		WopWeapon a = MakeTestWeapon("ar_test_a");
		WopWeapon b = MakeTestWeapon("smg_test_b");
		a.viewKickOut[0] = -8.0f;
		a.viewKickOut[1] = 2.0f;
		a.viewKickOut[2] = -0.3f;
		a.weaponAngles[0] = -5.0f;
		a.weaponAngles[2] = 3.0f;
		a.weaponOrigin[0] = -2.0f;
		a.live = true;
		b.live = false;

		SwitchHarness h;
		const float dt60 = 1.0f / 60.0f;
		double t = 20.0;
		h.Tick(&a, dt60, t);

		// Swap A -> B at peak recoil
		t += dt60;
		h.Tick(&b, dt60, t);
		Check(h.decay.active, "Case2: decay active on A -> B tick 1");
		Check(fabsf(h.cgKickAngles[0]) > 7.5f, "Case2: cg->kickAngles NOT slammed to 0 on A -> B tick 1");
		Check(fabsf(h.cgKickAngles[0] - (-8.0f)) < 0.2f && fabsf(h.cgKickAngles[1] - 2.0f) < 0.2f,
		      "Case2: |delta kickAngle| < 0.2 deg on A -> B tick 1");

		// Fire B mid-decay: combined output = B.viewKickOut + decayed residual from A
		b.viewKickOut[0] = -1.25f;
		b.viewKickOut[1] = 0.5f;
		b.live = true;
		t += dt60;
		h.Tick(&b, dt60, t);
		Check(Near(h.cgKickAngles[0], b.viewKickOut[0] + h.ka[0]) && Near(h.cgKickAngles[1], b.viewKickOut[1] + h.ka[1]),
		      "Case2: B firing mid-decay sums live B + remaining A decay cleanly");
	}

	// Case 3: Rapid double swap A -> B -> C accumulates remaining decayed residual with zero jump.
	void TestCase3_RapidDoubleSwap()
	{
		WopWeapon a = MakeTestWeapon("ar_a");
		WopWeapon b = MakeTestWeapon("smg_b");
		WopWeapon c = MakeTestWeapon("pi_c");
		a.viewKickOut[0] = -8.0f;
		a.viewKickOut[1] = 2.0f;
		a.weaponAngles[0] = -5.0f;
		a.live = true;

		SwitchHarness h;
		const float dt60 = 1.0f / 60.0f;
		double t = 30.0;
		h.Tick(&a, dt60, t);

		// Swap A -> B, advance 3 frames (~50 ms)
		for (int i = 0; i < 3; i++)
		{
			t += dt60;
			h.Tick(&b, dt60, t);
		}
		Check(h.decay.active, "Case3: decay still active after 50 ms on B");

		// Fire B on frame 4 so B also has live recoil on top of A's residual
		b.viewKickOut[0] = -3.0f;
		b.viewKickOut[1] = -1.0f;
		b.weaponAngles[0] = -2.0f;
		b.live = true;
		t += dt60;
		h.Tick(&b, dt60, t);
		const float displayedKickPBeforeSwap = h.cgKickAngles[0];
		const float displayedKickYBeforeSwap = h.cgKickAngles[1];
		const float displayedWpnPBeforeSwap = b.weaponAngles[0] + h.wa[0];

		// Immediately swap B -> C while A's residual is still active!
		t += dt60;
		h.Tick(&c, dt60, t);
		Check(h.decay.active, "Case3: decay active after B -> C");
		Check(fabsf(h.cgKickAngles[0] - displayedKickPBeforeSwap) < 0.25f,
		      "Case3: kick pitch continuous across A -> B -> C double-swap");
		Check(fabsf(h.cgKickAngles[1] - displayedKickYBeforeSwap) < 0.1f,
		      "Case3: kick yaw continuous across A -> B -> C double-swap");
		Check(fabsf(h.wa[0] - displayedWpnPBeforeSwap) < 0.2f,
		      "Case3: weaponAngles continuous across A -> B -> C double-swap");

		// Also verify A -> B (unfired, 0 live offsets) -> C preserves A's residual instead of wiping it!
		WopSwitchDecay d{};
		const float zero[3] = {};
		const float kaA[3] = {-8.0f, 0.0f, 0.0f};
		BeginWopSwitchDecay(d, zero, zero, zero, zero, kaA, 0.20f);
		float ova[3], ovo[3], owa[3], owo[3], oka[3];
		StepWopSwitchDecay(d, 0.05f, ova, ovo, owa, owo, oka);
		const float residualBefore = oka[0];
		BeginWopSwitchDecay(d, zero, zero, zero, zero, zero, 0.20f);  // outgoing B had zero offsets
		Check(d.active && Near(d.kickAngles[0], residualBefore, 1e-4f) && Near(d.timeLeft, 0.20f),
		      "Case3: swapping away from idle B preserves existing A residual and restarts timeLeft");
	}

	// Case 4: Strict monotonicity, C1 smoothness at t=0 and t=duration, exact settle to 0.0.
	void TestCase4_MonotonicityAndC1()
	{
		WopSwitchDecay d{};
		const float va[3] = {-4.0f, 2.0f, -1.5f};
		const float vo[3] = {-1.0f, 0.5f, 0.25f};
		const float wa[3] = {-6.0f, 1.5f, 3.0f};
		const float wo[3] = {-2.5f, 0.3f, 0.8f};
		const float ka[3] = {-9.0f, 2.5f, -0.6f};
		const float dur = 0.20f;
		BeginWopSwitchDecay(d, va, vo, wa, wo, ka, dur);

		// C1 check: derivative near t=0 and t=dur approaches 0 (cubic u^2*(3-2u) has ds/du = 6*u*(1-u))
		const float epsDt = 0.001f;
		WopSwitchDecay dStart = d;
		float ova[3], ovo[3], owa[3], owo[3], oka[3];
		const float sStart = StepWopSwitchDecay(dStart, epsDt, ova, ovo, owa, owo, oka);
		const float slopeStart = (1.0f - sStart) / epsDt;  // should be ~ 3*(eps/dur)^2 / eps = 0.075 / s << 7.5 / s
		Check(slopeStart < 0.2f, "Case4: C1 zero-velocity start (|ds/dt| near 0 at t=0+)");

		WopSwitchDecay dEnd = d;
		StepWopSwitchDecay(dEnd, dur - epsDt, ova, ovo, owa, owo, oka);
		const float sNearEnd = WopSwitchDecayScale(dEnd);
		const float slopeEnd = sNearEnd / epsDt;  // should be ~ 0.075 / s << 7.5 / s
		Check(slopeEnd < 0.2f, "Case4: C1 zero-velocity end (|ds/dt| near 0 at t=dur-)");

		// Midpoint check: at t = dur/2, u = 0.5 -> s = 0.5 exactly
		WopSwitchDecay dMid = d;
		const float sMid = StepWopSwitchDecay(dMid, dur * 0.5f, ova, ovo, owa, owo, oka);
		Check(Near(sMid, 0.5f, 1e-5f), "Case4: exact midpoint s(dur/2) == 0.5");

		// Step at 240 Hz through entire duration and verify strict monotonicity + zero overshoot
		const float dt = 1.0f / 240.0f;
		float prevScale = 1.0f;
		float prevAbsKa0 = fabsf(ka[0]);
		bool mono = true;
		bool noOvershoot = true;
		for (int step = 1; step <= 60; step++)
		{
			const float s = StepWopSwitchDecay(d, dt, ova, ovo, owa, owo, oka);
			if (s < 0.0f || s > 1.0f)
				noOvershoot = false;
			if (d.active)
			{
				if (!(s < prevScale))
					mono = false;
				if (!(fabsf(oka[0]) < prevAbsKa0))
					mono = false;
			}
			else
			{
				if (s != 0.0f || ova[0] != 0.0f || ovo[0] != 0.0f || owa[0] != 0.0f || owo[0] != 0.0f || oka[0] != 0.0f)
					noOvershoot = false;
			}
			prevScale = s;
			prevAbsKa0 = fabsf(oka[0]);
		}
		Check(mono, "Case4: strictly monotonic decay toward 0");
		Check(noOvershoot, "Case4: zero overshoot and exact 0.0 after duration");
		Check(!d.active && d.timeLeft == 0.0f, "Case4: inactive and zeroed after t >= duration");
	}

	// Case 5: Stowed weapon zeroing & re-equip cleanliness (A -> B, wait 1s -> A starts at exact 0,0,0).
	void TestCase5_ReEquipCleanliness()
	{
		WopWeapon a = MakeTestWeapon("ar_reequip");
		WopWeapon b = MakeTestWeapon("smg_reequip");
		// Add a hold pattern and kick pattern on A
		a.curves[WOBC_HOLD_SLOW] = {0.2f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0};
		a.curves[WOBC_SNAP_DECAY] = {0.3f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0, 0};
		a.count = 2;
		a.patterns[0] = WopPattern{};
		a.patterns[0].curve = WOBC_HOLD_SLOW;
		a.patterns[0].pattern = WOP_KEYFRAME;
		a.patterns[0].target = WOTT_WEAPON_ANGLES;
		a.patterns[0].mag[0] = -4.0f;
		a.patterns[0].hipScale = 1.0f;
		a.patterns[0].fullAutoScale = 1.5f;
		a.patterns[0].fullAutoBullets = 5;
		a.patterns[0].fullAutoDecay = 1.0f;
		a.patterns[0].kickIndex = 0;

		a.patterns[1] = WopPattern{};
		a.patterns[1].curve = WOBC_SNAP_DECAY;
		a.patterns[1].pattern = WOP_KEYFRAME;
		a.patterns[1].target = WOTT_VIEW_ANGLES;
		a.patterns[1].blendTime = 0.25f;
		a.patterns[1].mag[0] = -2.0f;
		a.patterns[1].hipScale = 1.0f;
		a.patterns[1].fullAutoScale = 1.0f;
		a.patterns[1].fullAutoBullets = 1;
		a.patterns[1].kickIndex = -1;

		// Populate heavy live state on A (mid-burst recoil, springs, harmonics, viewReturn, hold, ads)
		double t = 50.0;
		UpdateWop(a, 30, 0.0f, t);
		t += 0.016;
		UpdateWop(a, 29, 0.5f, t);  // shot fired!
		Iw8KickFire(a.viewKick, -80.0f, 20.0f);
		Iw8KickFire(a.gunKick, -50.0f, 15.0f);
		Iw8KickAdvance(a.viewKick, a.springs[0][0], 16.67f);
		Iw8KickAdvanceGun(a.gunKick, a.springs[1][0], 0.01667f);
		a.viewKickOut[0] = a.viewKick.angles[0];
		a.viewKickOut[1] = a.viewKick.angles[1];
		a.gunKickOut[0] = a.gunKick.angles[0];
		a.gunKickOut[1] = a.gunKick.angles[1];
		a.kickHarmonicState[0].pos[0] = -3.0f;
		a.kickHarmonicState[0].vel[0] = -10.0f;
		a.kickHarmonicState[1].pos[0] = -2.0f;
		a.kickHarmonicState[1].vel[0] = -8.0f;
		a.viewReturn.state = 2;
		a.viewReturn.counterMag = 1.5f;
		a.viewReturn.correction[0] = -2.0f;
		a.holdShotDecay[0] = 0.7f;
		a.ads = {t, 0.5f, true};
		a.adsLatched = true;
		a.kickShot = 12;
		a.fullAuto[0] = 0.9f;
		a.live = true;

		SwitchHarness h;
		h.Tick(&a, 1.0f / 60.0f, t);

		// Swap A -> B
		t += 1.0 / 60.0;
		h.Tick(&b, 1.0f / 60.0f, t);

		// Verify stowed A is completely zeroed immediately
		Check(a.viewKick.angles[0] == 0.0f && a.viewKick.vel[0] == 0.0f, "Case5: stowed A viewKick zeroed");
		Check(a.gunKick.angles[0] == 0.0f && a.gunKick.vel[0] == 0.0f, "Case5: stowed A gunKick zeroed");
		Check(a.kickHarmonicState[0].pos[0] == 0.0f && a.kickHarmonicState[1].vel[0] == 0.0f,
		      "Case5: stowed A harmonic states zeroed");
		Check(a.viewReturn.state == 0 && a.viewReturn.counterMag == 0.0f && a.viewReturn.correction[0] == 0.0f,
		      "Case5: stowed A viewReturn cleanly reset");
		Check(a.viewKickOut[0] == 0.0f && a.gunKickOut[0] == 0.0f, "Case5: stowed A kickOut zeroed");
		Check(a.viewAngles[0] == 0.0f && a.viewOrigin[0] == 0.0f && a.weaponAngles[0] == 0.0f && a.weaponOrigin[0] == 0.0f,
		      "Case5: stowed A WOP outputs zeroed");
		Check(!a.sustained && !a.adsLatched && a.kickShot == 0 && !a.live,
		      "Case5: stowed A sustained/adsLatched/kickShot/live zeroed");
		Check(a.hold[0].start == 0.0f && !a.hold[0].in && a.holdShotDecay[0] == 0.0f && a.fullAuto[0] == 0.0f,
		      "Case5: stowed A hold/holdShotDecay/fullAuto zeroed");

		// Wait 1.0 s while holding B, then re-equip A (without firing)
		for (int i = 0; i < 60; i++)
		{
			t += 1.0 / 60.0;
			h.Tick(&b, 1.0f / 60.0f, t);
		}
		t += 1.0 / 60.0;
		UpdateWop(a, 29, 0.0f, t);  // same clip as stowed (or even lower: lastClip was -1 so no phantom shot)
		h.Tick(&a, 1.0f / 60.0f, t);
		float ga[3], go[3];
		WopComputeGunOffsets(a, ga, go);
		Check(a.viewAngles[0] == 0.0f && a.viewOrigin[0] == 0.0f && ga[0] == 0.0f && go[0] == 0.0f &&
		          a.viewKickOut[0] == 0.0f && h.cgKickAngles[0] == 0.0f,
		      "Case5: re-equipping A after 1 s starts at exact (0, 0, 0) with zero stale recoil pop");
	}

	// Case 6: Zero overhead / zero writes to cg->kickAngles when idle (preserves BO3 damage flinch).
	void TestCase6_ZeroIdleWritesAndGunOffsets()
	{
		WopWeapon a = MakeTestWeapon("ar_idle");
		a.viewKickOut[0] = -4.0f;
		a.live = true;

		SwitchHarness h;
		const float dt60 = 1.0f / 60.0f;
		double t = 100.0;
		h.Tick(&a, dt60, t);

		// Swap A -> S and let decay finish completely
		for (int i = 0; i < 20; i++)
		{
			t += dt60;
			h.Tick(nullptr, dt60, t);
		}
		Check(!h.decay.active && !h.wasLive, "Case6: settled to idle");

		// Simulate BO3 damage flinch writing into cg->kickAngles while idle
		h.cgKickAngles[0] = 3.5f;
		h.cgKickAngles[1] = -1.25f;
		h.cgKickAngles[2] = 0.5f;
		const int writesBefore = h.kickWrites;

		// Run 60 frames on stock S and 60 frames on idle WOP weapon B
		WopWeapon b = MakeTestWeapon("smg_idle");
		b.live = false;
		for (int i = 0; i < 60; i++)
		{
			t += dt60;
			h.Tick(nullptr, dt60, t);
		}
		for (int i = 0; i < 60; i++)
		{
			t += dt60;
			h.Tick(&b, dt60, t);
		}
		Check(h.kickWrites == writesBefore, "Case6: ZERO writes to cg->kickAngles when idle");
		Check(Near(h.cgKickAngles[0], 3.5f) && Near(h.cgKickAngles[1], -1.25f) && Near(h.cgKickAngles[2], 0.5f),
		      "Case6: BO3 damage flinch in cg->kickAngles preserved untouched");

		// Verify durationSec == 0 disables decay cleanly (wop_switch_decay_ms=0)
		WopSwitchDecay d0{};
		const float k[3] = {-5.0f, 1.0f, 0.0f};
		const float z[3] = {};
		BeginWopSwitchDecay(d0, z, z, z, z, k, 0.0f);
		Check(!d0.active, "Case6: durationSec == 0 cleanly disables switch decay");

		// Verify WopComputeGunOffsets includes gunKickOut * gks, 3D gunKick pivot, and tilt
		WopWeapon gp = MakeTestWeapon("lmg_pivot");
		gp.weaponAngles[0] = -1.0f;
		gp.weaponOrigin[0] = -0.5f;
		gp.gunKickOut[0] = -4.0f;
		gp.gunKickOut[1] = 2.0f;
		gp.gunKickOut[2] = 0.2f;
		gp.gunKickScale[0] = 1.5f;
		gp.gunKickScale[1] = 0.5f;
		gp.lastAds = 0.0f;
		gp.hasGunKickPivot = true;
		gp.gunKickHipPivot[0] = 6.0f;
		gp.gunKickPivotW[0] = 1.0f;
		gp.tilt[0][0] = 0.5f;
		gp.tilt[0][1] = 0.25f;
		gp.tilt[0][2] = 0.1f;
		gp.tilt[0][3] = 4.0f;
		float ga[3], go[3];
		WopComputeGunOffsets(gp, ga, go);
		// Expected ang[0] = -1.0 + (-4.0 * 1.5) + (0.5 * -4.0) = -9.0
		// Expected ang[1] = 0.0 + (2.0 * 1.5) + (0.25 * 2.0) = 3.5
		// Expected ang[2] = 0.0 + (0.2 * 1.5) + (0.1 * 2.0) = 0.5
		Check(Near(ga[0], -9.0f) && Near(ga[1], 3.5f) && Near(ga[2], 0.5f),
		      "Case6: WopComputeGunOffsets exact weaponAngles + gunKickOut*gks + tilt");
		Check(fabsf(go[0] - (-0.5f)) > 1e-3f && fabsf(go[2]) > 1e-2f,
		      "Case6: WopComputeGunOffsets includes 3D gunKick pivot + tilt origin offsets");
	}
}

int main()
{
	TestCase1_PeakAToStock();
	TestCase2_PeakAToB();
	TestCase3_RapidDoubleSwap();
	TestCase4_MonotonicityAndC1();
	TestCase5_ReEquipCleanliness();
	TestCase6_ZeroIdleWritesAndGunOffsets();
	printf("test_switch_decay: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail ? 1 : 0;
}
