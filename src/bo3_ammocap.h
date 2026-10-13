// ammo_cap (opt-in: [features] ammo_cap = on, or ammo_cap=1): lifts the 1023 cap on reserve (stock) ammo.
//
// The cap isn't in the playerState (ammoNotInClip[15] is an int array) or in the GDT: it is the snapshot encoding.
// MSG_WriteDeltaPlayerstate sends each changed ammoNotInClip slot as a 4-bit index and the value clamped to 1023 in 10
// bits, and MSG_ReadDeltaPlayerstate reads 10 bits back. The server keeps the real number (GetWeaponAmmoStock sees it),
// but the client's playerState, so the HUD and the client's prediction, stops at 1023.
//
// This widens that one field to 16 bits (0..65535) on both ends: the writer's clamp register, its compare and its bit
// count, and the reader's bit count. Clip ammo (ammoInClip, the next loop) is left at 10 bits.
//
// The writer and the reader must agree, so it is all four patches or none (every site is checked first). That also holds
// between machines: in a co-op game every player, host included, must have it on (the cfg baked into the map gives
// everyone the same switch), or the other side misreads the snapshot and drops with a parse error. Demos recorded
// with it on only play back with it on.
//
//                      Enhanced (IDA, RVA)                         retail 24784313 (decrypted dump, RVA)
//  writer clamp reg    0x2250067  mov r13d, 3FFh  (41 BD FF 03 00 00)  0x2128EF0  mov r12d, 3FFh  (41 BC FF 03 00 00)
//  writer compare      0x22500F5  cmp edx, 400h   (81 FA 00 04 00 00)  0x2128F2C  cmp eax, 400h   (3D 00 04 00 00)
//  writer bit count    0x22500EA  mov r8d, 0Ah    (41 B8 0A 00 00 00)  0x2128F31  mov r8d, 0Ah    (41 B8 0A 00 00 00)
//  reader bit count    0x2240564  mov edx, 0Ah    (BA 0A 00 00 00)     0x2106974  mov edx, 0Ah    (BA 0A 00 00 00)
// Writer: MSG_WriteDeltaPlayerstate (Enhanced 0x14224E930), the loop over ps+0x648 (ammoNotInClip). Reader:
// MSG_ReadDeltaPlayerstate (Enhanced 0x14223F450), the store to [ps+idx*4+648h] right after. The clamp register is only
// used by that loop on both exes (it is reloaded right after it).
#pragma once
#include "bo3_build.h"

namespace
{
	bool g_ammoCapEnable;  // ammo_cap=1 / [features] ammo_cap = on
	bool g_ammoCapIn;      // the four patches are in

	// ammo_cap=<0|1> (also [features] ammo_cap = on|off, applied by ApplyFeatureGates).
	bool ParseAmmoCapLine(const char *line, bool &known)
	{
		known = strncmp(line, "ammo_cap=", 9) == 0;
		if (!known)
			return true;
		const char *v = line + 9;
		if ((v[0] != '0' && v[0] != '1') || (v[1] && v[1] != ' ' && v[1] != '\t' && v[1] != '#'))
			return false;
		g_ammoCapEnable = v[0] == '1';
		return true;
	}

	struct AmmoCapSite
	{
		uintptr_t rva;
		uint8_t len;
		uint8_t from[6], to[6];
		const char *what;
	};

	void InstallAmmoCap()
	{
		if (!g_ammoCapEnable || g_ammoCapIn)
			return;
		if (!WtExeSupported())
			return;
		static const AmmoCapSite kEnhanced[] = {
			{0x2250067, 6, {0x41, 0xBD, 0xFF, 0x03, 0x00, 0x00}, {0x41, 0xBD, 0xFF, 0xFF, 0x00, 0x00}, "writer clamp 1023 -> 65535"},
			{0x22500F5, 6, {0x81, 0xFA, 0x00, 0x04, 0x00, 0x00}, {0x81, 0xFA, 0x00, 0x00, 0x01, 0x00}, "writer compare 1024 -> 65536"},
			{0x22500EA, 6, {0x41, 0xB8, 0x0A, 0x00, 0x00, 0x00}, {0x41, 0xB8, 0x10, 0x00, 0x00, 0x00}, "writer 10 -> 16 bits"},
			{0x2240564, 5, {0xBA, 0x0A, 0x00, 0x00, 0x00}, {0xBA, 0x10, 0x00, 0x00, 0x00}, "reader 10 -> 16 bits"},
		};
		static const AmmoCapSite kRetail[] = {
			{0x2128EF0, 6, {0x41, 0xBC, 0xFF, 0x03, 0x00, 0x00}, {0x41, 0xBC, 0xFF, 0xFF, 0x00, 0x00}, "writer clamp 1023 -> 65535"},
			{0x2128F2C, 5, {0x3D, 0x00, 0x04, 0x00, 0x00}, {0x3D, 0x00, 0x00, 0x01, 0x00}, "writer compare 1024 -> 65536"},
			{0x2128F31, 6, {0x41, 0xB8, 0x0A, 0x00, 0x00, 0x00}, {0x41, 0xB8, 0x10, 0x00, 0x00, 0x00}, "writer 10 -> 16 bits"},
			{0x2106974, 5, {0xBA, 0x0A, 0x00, 0x00, 0x00}, {0xBA, 0x10, 0x00, 0x00, 0x00}, "reader 10 -> 16 bits"},
		};
		// The context that pins each short pattern to the stock loop: the reader's store to [ps+idx*4+648h] a few bytes on
		// (Enhanced 89 84 9E 48 06 00 00 at +0x12, retail 89 84 8F 48 06 00 00 at +0x10), the writer's loop base
		// (Enhanced lea rsi, [r15+648h] at 0x225004A; retail add r14, 648h at 0x2128EE9).
		const bool retail = IsRetailExe();
		const AmmoCapSite *sites = retail ? kRetail : kEnhanced;
		struct Ctx
		{
			uintptr_t rva;
			uint8_t bytes[7];
		};
		static const Ctx kCtxEnhanced[] = {{0x2240576, {0x89, 0x84, 0x9E, 0x48, 0x06, 0x00, 0x00}},
		                                   {0x225004A, {0x49, 0x8D, 0xB7, 0x48, 0x06, 0x00, 0x00}}};
		static const Ctx kCtxRetail[] = {{0x2106984, {0x89, 0x84, 0x8F, 0x48, 0x06, 0x00, 0x00}},
		                                 {0x2128EE9, {0x49, 0x81, 0xC6, 0x48, 0x06, 0x00, 0x00}}};
		for (const Ctx &c : retail ? kCtxRetail : kCtxEnhanced)
			if (!CodeMatches(c.rva, c.bytes, sizeof(c.bytes)))
			{
				Log("ammo_cap: the ammoNotInClip loop isn't where it should be (+%zx): stock stays capped at 1023", c.rva);
				return;
			}
		int applied = 0;
		for (int i = 0; i < 4; i++)
		{
			const AmmoCapSite &s = sites[i];
			if (CodeMatches(s.rva, s.to, s.len))
				applied++;
			else if (!CodeMatches(s.rva, s.from, s.len))
			{
				Log("ammo_cap: %s: unexpected bytes at +%zx; nothing patched, stock stays capped at 1023", s.what, s.rva);
				return;
			}
		}
		if (applied == 4)
		{
			g_ammoCapIn = true;
			Log("ammo_cap: already patched in this process (stock sent in 16 bits)");
			return;
		}
		if (applied)
		{
			// Half a format would misread every snapshot that carries a stock change: finish it.
			Log("ammo_cap: %d of 4 sites already patched by someone else; completing the set", applied);
		}
		for (int i = 0; i < 4; i++)
		{
			const AmmoCapSite &s = sites[i];
			uint8_t *p = At<uint8_t>(s.rva);
			if (memcmp(p, s.to, s.len) == 0)
				continue;
			DWORD old;
			VirtualProtect(p, s.len, PAGE_EXECUTE_READWRITE, &old);
			memcpy(p, s.to, s.len);
			VirtualProtect(p, s.len, old, &old);
			FlushInstructionCache(GetCurrentProcess(), p, s.len);
		}
		g_ammoCapIn = true;
		Log("ammo_cap: stock ammo is sent in 16 bits (0..65535) instead of 10 (0..1023) on the %s exe; every player in a "
		    "game needs ammo_cap on", WtExeName());
	}
}
