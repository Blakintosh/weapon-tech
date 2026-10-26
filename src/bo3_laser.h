// Laser end cleanup (Enhanced): a weapon laser's impact effect (the "laser end", the LaserDef's impactEffect) kept drawing
// at its last spot after the gun was put away. On by default; laser_fix=0 turns it off.
//
// How BO3 runs it (Enhanced IDA, 2026-10-26; research notes docs/research/LASER.md):
//   CG_AddViewWeapon 0x14126DD20 calls 0x14126B900 at 0x14126FAAD, which goes on to the per-frame laser update
//   0x1408CA190 (view weapon, mode 1). The update keeps a static cache, 10 slots of 0x70 bytes at 0x149B255C0 keyed by
//   entity number: +0x08 the frame it was last updated (dword_148DEE2B4, incremented once per client frame, outside the
//   frame), +0x60 the impact effect's handle. The effect is looping and only moved each frame; the only kill is in the
//   update itself, when the beam's trace misses. Holding a gun without a laser, the update is never called again, so a
//   beam that last ended on something leaves its looping end effect alive for good.
//
// Fix: redirect that one call (the site is inside CG_AddViewWeapon, the function bo3_additive.h already redirects a call
// in), run it, then kill the end effect of every slot that wasn't updated this frame (FX kill 0x1415B1560(lc, handle,
// immediate): plain code, a no-op on a stale handle). Every laser update of the frame (entities, world and view weapons)
// runs before this call, so "not this frame" is exactly "no longer drawn". It also covers the slot eviction that
// zeroes a handle without a kill (0x1408CA498) unless more than ten lasers are on screen at once.
//
// Enhanced only (retail addresses unmapped; nothing installs there). Config: laser_fix=0|1 (start only, default 1),
// laser_debug=1 (log each kill).
#pragma once

namespace
{
	uintptr_t kLzCallSite = 0x126FAAD;  // in CG_AddViewWeapon: call 0x14126B900 (adds the view weapon, its laser too)
	uintptr_t kLzAddWeapon = 0x126B900;
	uintptr_t kLzSlots = 0x9B255C0;     // laser cache: 10 slots of 0x70 bytes
	uintptr_t kLzFrame = 0x8DEE2B4;     // client frame counter (the slots' stamp)
	uintptr_t kLzKillFx = 0x15B1560;    // void (int localClientNum, unsigned handle, bool immediate)
	constexpr int kLzSlotCount = 10;
	constexpr size_t kLzSlotSize = 0x70, kLzSlotFrame = 0x08, kLzSlotHandle = 0x60, kLzSlotEntity = 0x04;

	bool g_lzEnable = true, g_lzDebug, g_lzInstalled;
	// (localClientNum, out struct, playerState, cent, flags): five integer arguments, none in xmm, void (checked in IDA)
	using LzAddWeaponFn = void(__fastcall *)(int, void *, void *, void *, int);
	LzAddWeaponFn g_lzAddWeapon;
	using LzKillFxFn = void(__fastcall *)(int, unsigned, bool);

	// laser_fix=<0|1>, laser_debug=<0|1>
	bool ParseLaserLine(const char *line, bool &known)
	{
		bool *dst = !strncmp(line, "laser_fix=", 10) ? &g_lzEnable : !strncmp(line, "laser_debug=", 12) ? &g_lzDebug : nullptr;
		known = dst != nullptr;
		if (!known)
			return true;
		const char *v = strchr(line, '=') + 1;
		if ((v[0] != '0' && v[0] != '1') || (v[1] && v[1] != ' ' && v[1] != '\t' && v[1] != '#'))
			return false;
		*dst = v[0] == '1';
		return true;
	}

	void LaserSweep()
	{
		const int cur = *At<int>(kLzFrame);
		uint8_t *slots = At<uint8_t>(kLzSlots);
		auto kill = reinterpret_cast<LzKillFxFn>(At<uint8_t>(kLzKillFx));
		for (int i = 0; i < kLzSlotCount; i++)
		{
			uint8_t *s = slots + i * kLzSlotSize;
			unsigned &handle = *reinterpret_cast<unsigned *>(s + kLzSlotHandle);
			if (!handle || *reinterpret_cast<int *>(s + kLzSlotFrame) == cur)
				continue;
			if (g_lzDebug)
				Log("laser: slot %d (entity %d) not drawn since frame %d (now %d): end effect %08x killed", i,
				    *reinterpret_cast<int *>(s + kLzSlotEntity), *reinterpret_cast<int *>(s + kLzSlotFrame), cur, handle);
			kill(0, handle, true);
			handle = 0;
		}
	}

	void __fastcall LaserAddWeaponHook(int lc, void *out, void *ps, void *cent, int flags)
	{
		g_lzAddWeapon(lc, out, ps, cent, flags);
		LaserSweep();
	}

	void InstallLaserFix()
	{
		if (!g_lzEnable || g_lzInstalled)
			return;
		if (IsRetailExe() || !WtExeSupported())
		{
			Log("laser: end-effect cleanup is Enhanced only; not installed");
			return;
		}
		g_lzInstalled = RedirectCall(kLzCallSite, kLzAddWeapon, reinterpret_cast<void *>(&LaserAddWeaponHook),
		                             reinterpret_cast<void **>(&g_lzAddWeapon), "laser: end effect cleanup after the view weapon");
	}
}
