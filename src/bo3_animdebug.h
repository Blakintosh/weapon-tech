// A live view of the viewmodel anim tree, for debugging the layers (anim_debug=1): every node with an info, its clip
// (or "blend" / "add" for a blend node and its child count), its weight and normalised time. A line goes to the log when
// the set of nodes above weight 0.001 changes (with their weights) and at 4 Hz while anything other than the idle plays.
// Runs at the end of the viewmodel hook, after every layer has written (bo3_additive.h AfterViewWeaponAnim), so it shows
// what the next tree advance blends. Included by weapon_tech.h after bo3_vmnodes.h (it reads past 196 on a grown tree).
//
// Config: anim_debug=0|1 (live), anim_debug_all=1 (also nodes at weight 0 that still have an info).
#pragma once

namespace
{
	bool g_adbg, g_adbgAll;

	bool ParseAnimDebugLine(const char *line, bool &known)
	{
		known = strncmp(line, "anim_debug", 10) == 0 && (line[10] == '=' || line[10] == '_');
		if (!known)
			return true;
		int v;
		if (sscanf_s(line, "anim_debug=%d", &v) == 1)
			return (g_adbg = v != 0), true;
		if (sscanf_s(line, "anim_debug_all=%d", &v) == 1)
			return (g_adbgAll = v != 0), true;
		return false;
	}

	void AnimDebugFrame(uint8_t *ps, uint8_t *vm, double now)
	{
		if (!g_adbg)
			return;
		void *dobj = *reinterpret_cast<void **>(vm + kVmDObj);
		void *tree = dobj ? *reinterpret_cast<void **>(dobj) : nullptr;
		uint8_t *xa = tree && FastReadable(tree, 16) ? *reinterpret_cast<uint8_t **>(tree) : nullptr;
		if (!xa || !FastReadable(xa, 8))
			return;
		const int count = VnCount(xa) > 0 && VnCount(xa) <= 1024 ? VnCount(xa) : 197;
		if (!FastReadable(xa, kXaEntries + kXaStride * static_cast<size_t>(count)))
			return;
		static uint8_t s_active[1024];
		static double s_next;
		uint8_t active[1024] = {};
		char line[3072];
		int len = 0, shown = 0;
		bool changed = false, onlyIdle = true;
		for (int n = 0; n < count; n++)
		{
			const uint32_t i = Engine().getInfo(tree, static_cast<uint32_t>(n));
			if (!i)
				continue;
			const uint8_t *info = At<uint8_t>(kXAnimInfo + 0x58 * i);
			const float w = *reinterpret_cast<const float *>(info + 0x20), t = *reinterpret_cast<const float *>(info + 0x10);
			active[n] = w > 0.001f;
			changed |= active[n] != s_active[n];
			if (!active[n] && !g_adbgAll)
				continue;
			// the steady set (idle, the ADS up / down pose, the walk / juke groups) isn't worth a periodic line
			if (active[n] && n > 1 && !(n >= 173 && n <= 196))
				onlyIdle = false;
			const uint16_t kids = VnU16(xa, static_cast<uint32_t>(n), 0x02);
			char what[80];
			if (kids)
				snprintf(what, sizeof(what), "%s %u", (VnU16(xa, static_cast<uint32_t>(n), 0x10) & 0x10) ? "add" : "blend", kids);
			else
			{
				const char *name = VnPartsName(reinterpret_cast<const uint8_t *>(VnU64(xa, static_cast<uint32_t>(n), 0x10)));
				snprintf(what, sizeof(what), "%s", name ? name : "?");
			}
			if (len < static_cast<int>(sizeof(line)) - 160)
				len += snprintf(line + len, sizeof(line) - len, " | %d %s w%.2f t%.2f", n, what, w, t);
			shown++;
		}
		memcpy(s_active, active, sizeof(active));
		if (!changed && (onlyIdle || now < s_next))
			return;
		s_next = now + 0.25;
		Log("anim: state %d anim %d node %d sprint %d ads %.2f clip %d%s%s", *reinterpret_cast<int32_t *>(ps + kPsWeaponState),
		    *reinterpret_cast<uint16_t *>(ps + 0x64) & 0x1FFF, *reinterpret_cast<int32_t *>(vm + kVmRightAnim),
		    *reinterpret_cast<int32_t *>(ps + 0x8C), *reinterpret_cast<float *>(ps + kPsAdsFraction),
		    ClipAmmo(ps, *reinterpret_cast<uint64_t *>(ps + kPsWeapon)), changed ? " (changed)" : "", len ? line : " | -");
	}
}
