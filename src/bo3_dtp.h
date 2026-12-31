// Dive to prone (opt-in, [features] dtp = on or dtp_enable=1): BO2's dive, apart from BO3's slide. Included by
// weapon_tech.h after bo3_slide.h, bo3_slots.h and bo3_sprintlayer.h; works with or without the MW slide (it chains onto the slide's call sites).
//
// All state the movement reads is in the playerState, as the engine's own (stripped) Dtp_* functions kept it, so server
// and client prediction agree:
//   - Airborne: pm_flags bit 48 (kPmfDive), ps->jumpTime = the launch time. On the ground after it: jumpTime = -(the landing
//     time) and bit 48 clear, as PM_Weapon would start the dive-in over once the dive-out has played.
//   - Trigger: a trigger button went down this frame, sprinting, standing, on the ground, prone allowed.
//   - Launch: the player's own velocity plus dtp_up, like a jump (ground entity 1023); the rise is held at dtp_jump_height
//     until dtp_apex_ms after the launch, then it falls.
//   - Landing: BO3's friction scaled in over dtp_slide_ms, prone forced, then the dive ends.
//
// First person: PM_Weapon still has the dive states 103 / 104 / 105 (WEAP_DIVE_IN / LOOP / OUT), keyed off bit 48, timed by
// the WeaponDef's diveInTime / diveLoopTime / diveOutTime and playing weapAnims 150 / 151 / 152: viewmodel slots 149 / 150 /
// 151 (swimDiveIn / swimDiveLoop / swimDiveOut), which nothing in zombies or multiplayer plays otherwise. So the dive has
// slots of its own; before a gun's viewmodel tree is built each blank one is filled (DtpBindSlots):
//   dtp_anims=<weapon|*>,<in>,<loop>,<out>   else the gun's own GDT names, else its leap_in / leap_loop / leap_out (what the
//   standalone header played), else its slide_in / slide_loop / slide_out.
// Third person: the launch and landing raise the anim script events the engine kept for it (0x34 / 0x35). Stock player
// animscripts have no dive in them, so other players see the default fall / prone unless the map adds one.
//
// Sounds (fly_dtp_launch_plr / fly_dtp_collide_plr, aliases the map supplies) are queued by the predicted move and played
// from the viewmodel hook, on the client's own thread and for the right splitscreen player. Script notifies are not sent:
// both the server's and the client's crash the script VM when raised inside Pmove; dtp_notify= is accepted and ignored.
// GSC: self AllowProne(false) turns the dive off for a player.
//
// Button numbers (dtp_trigger_bits): button n is 0x80000000 >> (n & 31) in dword n / 32 of the usercmd's buttons.
// 39 slide, 8 prone, 9 crouch.
#pragma once

namespace
{
	// ---- Engine addresses (RVAs; Enhanced, bo3_retail.h sets retail's) ---------------------------------------------------
	uintptr_t kDtpAnimEvent = 0x27264E0;    // BG_AnimScriptEvent(pm, event, a, force, &holdrand)
	uintptr_t kDtpPlaySound = 0x10CDA80;    // (lc, entity, origin, 0, 0, attenuation, alias name)
	uintptr_t kDtpFallCall = 0x2763BE1;     // PM_CrashLand: call 0x142763900(ps, fall height); esi = damage. Retail: 0 (a stub call)
	uintptr_t kDtpFallTarget = 0x2763900;
	uintptr_t kDtpNoFallDamage = 0x27B9800;  // (ps): the weapon state that takes no fall damage
	uintptr_t kDtpCrashLand = 0;            // retail: PM_CrashLand still calls the emptied Dtp_AdjustDamage(ps, height, int *damage)
	constexpr size_t kDtpWeaponDefBlocksProne = 0xF7C;
	constexpr size_t kDtpPsJumpStartZ = 0x114, kDtpPsOrigin = 0x30, kDtpPsViewHeight = 0x324, kDtpPsEventSeq = 0x228, kDtpPsEvents = 0x22C,
	                 kDtpPsEventParms = 0x240;
	constexpr size_t kDtpPmButtons = 0xC, kDtpPmOldButtons = 0x5C, kDtpPmlAlmostGround = 0x34, kDtpPmlHoldrand = 0xB8;
	constexpr uint64_t kPmfDive = 1ull << 48, kPmfDtpAnim = 1ull << 34, kPmfWalk = 0x100, kPmfProneOff = 0x2000000000ull,
	                   kPmfProneBlocked = 0x20000000ull,  // the "Prone Blocked" message
	                   kDtpForcedStances = 0x3E0000000000ull, kDtpForcedProne = 0x80000000000ull;
	constexpr int kDtpEvTakeoff = 0x34, kDtpEvLand = 0x35;      // anim script events
	constexpr int kDtpEventLaunch = 196, kDtpEventLand = 197;  // entity events (landing sound, rumble)
	constexpr uint32_t kDtpNodes[3] = {149, 150, 151};
	constexpr uint32_t kDtpFallback[2][3] = {{113, 114, 116}, {109, 111, 112}};  // leap_in / _loop / _out, slide_in / _loop / _out
	constexpr size_t kDtpPsWeaponTime = 0x54, kDtpPsWeapAnim = 0x64;
	constexpr int kDtpWeapIn = 103, kDtpWeapLoop = 104, kDtpWeapAnimIn = 150;  // WEAP_DIVE_IN / _LOOP (/ _OUT 105); weapAnims 150..152
	constexpr int kDtpMinAirMs = 100, kDtpMaxAirMs = 3000;

	// ---- settings (immutable snapshots, swapped whole on a live reload) ------------------------------------------------
	struct DtpSettings
	{
		int debug = 0;
		bool needStand = true, needSprint = true, noSlide = true, freezeInput = true, endStop = false, fallDamage = true, sounds = true;
		int triggerBits[4] = {39, -1, -1, -1};
		float minSpeed = 3.16f, speed = 0, up = 500, jumpHeight = 39, fallMin = 65, fallMax = 200;
		int apexMs = 400, slideMs = 300, cooldownMs = 1500, noJumpMs = 100, noSprintMs = 100, noFireMs = 0, proneFirstMs = 150, proneMs = 500,
		    camMs = 750;
	};
	bool g_dtpEnable, g_dtpHooked;
	DtpSettings g_dtpParse;  // filled while the cfg is read (start), then published
	std::atomic<const DtpSettings *> g_dtp{nullptr};
	const DtpSettings &Dtp()
	{
		static const DtpSettings s_default;
		const DtpSettings *s = g_dtp.load(std::memory_order_acquire);
		return s ? *s : s_default;
	}
	bool DtpWantsAnimHook() { return g_dtpEnable; }  // the slot names, the sounds

	struct DtpAnimLine
	{
		char weapon[64];
		char anim[3][96];  // in, loop, out ("" = leave that slot)
	};
	constexpr int kDtpMaxAnimLines = 256;
	DtpAnimLine g_dtpAnims[kDtpMaxAnimLines];
	int g_dtpAnimCount;

	// Every dtp_ key except dtp_enable / dtp_anims, into s. known = false: not ours. Returns false on a bad value.
	bool DtpParseSetting(DtpSettings &s, const char *line, bool &known)
	{
		known = true;
		const char *eq = strchr(line, '=');
		const size_t len = eq ? static_cast<size_t>(eq - line) : 0;
		auto is = [&](const char *k) { return strlen(k) == len && !strncmp(line, k, len); };
		struct B { const char *key; bool *v; };
		struct I { const char *key; int *v; int lo, hi; };
		struct R { const char *key; float *v; float lo, hi; };
		const B bools[] = {{"dtp_need_stand", &s.needStand}, {"dtp_need_sprint", &s.needSprint}, {"dtp_no_slide", &s.noSlide},
		                   {"dtp_freeze_input", &s.freezeInput}, {"dtp_end_stop", &s.endStop}, {"dtp_fall_damage", &s.fallDamage},
		                   {"dtp_sounds", &s.sounds}};
		const I ints[] = {{"dtp_debug", &s.debug, 0, 2}, {"dtp_apex_ms", &s.apexMs, -1, 3000}, {"dtp_slide_ms", &s.slideMs, 1, 5000},
		                  {"dtp_cooldown_ms", &s.cooldownMs, 0, 60000}, {"dtp_no_jump_ms", &s.noJumpMs, 0, 10000},
		                  {"dtp_no_sprint_ms", &s.noSprintMs, 0, 10000}, {"dtp_no_fire_ms", &s.noFireMs, 0, 10000},
		                  {"dtp_prone_first_ms", &s.proneFirstMs, 0, 500}, {"dtp_prone_ms", &s.proneMs, 0, 10000}, {"dtp_cam_ms", &s.camMs, 1, 10000}};
		const R reals[] = {{"dtp_min_speed", &s.minSpeed, 0, 2000}, {"dtp_speed", &s.speed, 0, 3000}, {"dtp_up", &s.up, 0, 3000},
		                   {"dtp_jump_height", &s.jumpHeight, 1, 1000}, {"dtp_fall_min", &s.fallMin, 1, 10000}, {"dtp_fall_max", &s.fallMax, 1, 10000}};
		if (eq)
		{
			const char *v = eq + 1;
			for (const B &b : bools)
				if (is(b.key))
					return SlParseBool(v, *b.v);
			for (const I &k : ints)
				if (is(k.key))
				{
					int n;
					return sscanf_s(v, "%d", &n) == 1 && n >= k.lo && n <= k.hi && (*k.v = n, true);
				}
			for (const R &k : reals)
				if (is(k.key))
				{
					float n;
					return sscanf_s(v, "%f", &n) == 1 && n >= k.lo && n <= k.hi && (*k.v = n, true);
				}
			if (is("dtp_trigger_bits"))
			{
				int bits[4] = {-1, -1, -1, -1};
				const int n = sscanf_s(v, "%d ,%d ,%d ,%d", &bits[0], &bits[1], &bits[2], &bits[3]);
				for (int i = 0; i < n; i++)
					if (bits[i] < 0 || bits[i] >= 96)
						return false;
				if (n < 1)
					return false;
				memcpy(s.triggerBits, bits, sizeof(bits));
				return true;
			}
			if (is("dtp_notify"))
				return true;  // the standalone header's script notifies: not sent (top of the file)
		}
		return known = false, true;
	}

	bool DtpParseAnims(const char *value)
	{
		char f[4][96] = {};
		if (SlotSplit(value, f, 4) != 4 || !f[0][0] || !(f[1][0] || f[2][0] || f[3][0]) || strlen(f[0]) >= 64)
			return false;
		DtpAnimLine *l = nullptr;
		for (int i = 0; i < g_dtpAnimCount && !l; i++)
			if (!_stricmp(g_dtpAnims[i].weapon, f[0]))
				l = &g_dtpAnims[i];
		if (!l && g_dtpAnimCount >= kDtpMaxAnimLines)
			return false;
		if (!l)
			l = &g_dtpAnims[g_dtpAnimCount++];
		strcpy_s(l->weapon, f[0]);
		for (int i = 0; i < 3; i++)
			strcpy_s(l->anim[i], f[i + 1]);
		return true;
	}

	// Called with every cfg line (weapon_tech.h). known = true for dtp_ keys.
	bool ParseDtpLine(const char *line, bool &known)
	{
		if (strncmp(line, "dtp_", 4) != 0)
			return known = false, true;
		known = true;
		if (!strncmp(line, "dtp_enable=", 11))
			return SlParseBool(line + 11, g_dtpEnable);
		if (!strncmp(line, "dtp_anims=", 10))
			return DtpParseAnims(line + 10);
		bool k;
		const bool ok = DtpParseSetting(g_dtpParse, line, k);
		return ok && k;  // a dtp_ key we don't know is a bad line
	}

	// ---- per player times ------------------------------------------------------------------------------------------------
	// Ours, by side (server / client prediction) and client number: the cooldown, the locks after a dive, prone first and
	// the camera. A prediction replay runs the same commands again and writes the same values.
	struct DtpPlayer
	{
		int start = 0, end = 0;
		int pend = 0;        // prone first: when the trigger was accepted. Never cleared, so a replay launches again
		float startZ = 0, eye = 0;
		bool stood = false;  // standing on the last frame without a press
		uint16_t anim = 0;   // the dive state's own weapAnim, with its restart toggle
	};
	DtpPlayer g_dtpPlayers[2][64];
	struct DtpSoundQueue
	{
		std::atomic<int> want[2];  // launch, landing: the dive's time (0 none)
		int played[2];
	};
	DtpSoundQueue g_dtpSounds[64];

	int DtpSide(const uint8_t *pm) { return pm[kSlPmSide] == 1 ? 1 : 0; }
	DtpPlayer &DtpOf(const uint8_t *pm, uint8_t *ps) { return g_dtpPlayers[DtpSide(pm)][SlAt<int32_t>(ps, kSlPsClient) & 63]; }
	bool DtpDiving(uint8_t *ps) { return (SlAt<uint64_t>(ps, kSlPsFlags) & kPmfDive) || SlAt<int32_t>(ps, kSlPsJumpTime) < 0; }
	bool DtpAfter(const DtpPlayer &p, uint8_t *ps, int now, int ms)
	{
		return ms > 0 && !DtpDiving(ps) && p.end > 0 && now >= p.end && now - p.end <= ms;
	}
	bool DtpButton(const uint8_t *buttons, int n)
	{
		return (reinterpret_cast<const uint32_t *>(buttons)[n >> 5] & (0x80000000u >> (n & 31))) != 0;
	}
	void DtpClearFire(uint8_t *pm)
	{
		for (int n : {0, 24})  // attack, and the left gun's
			reinterpret_cast<uint32_t *>(pm + kDtpPmButtons)[n >> 5] &= ~(0x80000000u >> (n & 31));
	}

	using DtpAnimEventFn = int (*)(uint8_t *pm, int event, int a, int force, int32_t *holdrand);
	using DtpPlaySoundFn = int64_t (*)(int lc, int ent, const float *origin, int, int, float attenuation, const char *alias);

	// As the debug build's Dtp_Start / Dtp_Update call it, with the dtp flag (34) set around the call.
	void DtpAnimEvent(uint8_t *pm, uint8_t *pml, uint8_t *ps, int event, int a)
	{
		uint64_t &pf = SlAt<uint64_t>(ps, kSlPsFlags);
		const uint64_t had = pf & kPmfDtpAnim;
		pf |= kPmfDtpAnim;
		reinterpret_cast<DtpAnimEventFn>(g_base + kDtpAnimEvent)(pm, event, a, 1, reinterpret_cast<int32_t *>(pml + kDtpPmlHoldrand));
		pf = (pf & ~kPmfDtpAnim) | had;
	}

	// BG_AddPredictableEventToPlayerstate: a ring of 4 keyed by a sequence number, so a replay doesn't double an event.
	void DtpAddEvent(uint8_t *ps, int event)
	{
		uint16_t &seq = SlAt<uint16_t>(ps, kDtpPsEventSeq);
		SlAt<int32_t>(ps, kDtpPsEvents + 4 * (seq & 3)) = event;
		SlAt<uint64_t>(ps, kDtpPsEventParms + 8 * (seq & 3)) = 0;
		seq = static_cast<uint16_t>((seq + 1) & 0xFF);
	}

	void DtpQueueSound(const uint8_t *pm, uint8_t *ps, int kind, int now)
	{
		if (Dtp().sounds && DtpSide(pm) == 1)
			g_dtpSounds[SlAt<int32_t>(ps, kSlPsClient) & 63].want[kind].store(now, std::memory_order_release);
	}

	void DtpForceProne(uint8_t *ps)  // BG_SetForcedStance(ps, prone, 0)
	{
		uint64_t &pf = SlAt<uint64_t>(ps, kSlPsFlags);
		if (!(pf & kPmfProneOff))
			pf = (pf & ~kDtpForcedStances) | kDtpForcedProne;
	}

	bool DtpWeaponBlocksProne(uint8_t *ps)  // BG_WeaponBlocksProne: a minigun, a riot shield
	{
		const int v = static_cast<int>(SlAt<uint64_t>(ps, kSlPsWeapon) & 0x1FF);
		const uint8_t *variant = v ? At<uint8_t *>(kWeaponVariants)[v] : nullptr;
		if (!variant)
			return false;
		const uint8_t *def = kGetWeaponDef ? reinterpret_cast<const uint8_t *(*)(uint64_t)>(g_base + kGetWeaponDef)(SlAt<uint64_t>(ps, kSlPsWeapon))
		                                   : *reinterpret_cast<const uint8_t *const *>(variant + 0x18);
		return def && def[kDtpWeaponDefBlocksProne] != 0;
	}

	void DtpEnd(uint8_t *pm, uint8_t *ps, DtpPlayer &p, const DtpSettings &s, int now)
	{
		SlAt<uint64_t>(ps, kSlPsFlags) &= ~kPmfDive;
		SlAt<int32_t>(ps, kSlPsJumpTime) = 0;
		if (s.endStop)
			memset(&SlAt<float>(ps, kSlPsVel), 0, 12);
		p.end = now;
		if (s.debug)
			Log("dtp: end %s c%d t=%d", SlSide(pm), SlAt<int32_t>(ps, kSlPsClient), now);
	}

	// The trigger, from the usercmds and the playerState only. True: accepted.
	bool DtpTriggered(uint8_t *pm, uint8_t *ps, DtpPlayer &p, const DtpSettings &s, int now)
	{
		const uint64_t pf = SlAt<uint64_t>(ps, kSlPsFlags);
		const uint8_t *cur = pm + kDtpPmButtons, *old = pm + kDtpPmOldButtons;
		int pressed = -1;
		for (int b : s.triggerBits)
			if (b >= 0 && DtpButton(cur, b) && !DtpButton(old, b))
				pressed = b;
		if (pressed < 0)
		{
			// The stance of the frame BEFORE a press counts: PM_CheckDuck may have acted on the press already. The real stance
			// (prone / crouched), not the forced ones: those can outlast it, and refused a dive at a full sprint.
			p.stood = !(pf & 3);
			return false;
		}
		const int ground = SlAt<int32_t>(ps, kSlPsGroundEnt), type = SlAt<int32_t>(ps, kSlPsPmType);
		const bool sprint = DtpButton(old, 1) || DtpButton(cur, 1) || (pf & 0x20);
		const float speed = SlLen2(&SlAt<float>(ps, kSlPsVel));
		const char *why = type != 0                       ? "pm_type"
		                  : (pf & kPmfSliding)            ? "sliding"
		                  : (pf & kPmfProneOff)           ? "prone is disabled"
		                  : ground == 1023                ? "in the air"
		                  : s.needSprint && !sprint       ? "not sprinting"
		                  : speed < s.minSpeed            ? "too slow"
		                  : DtpAfter(p, ps, now, s.cooldownMs - 1) ? "cooldown"
		                  : s.needStand && !p.stood       ? "not standing"
		                  : DtpWeaponBlocksProne(ps)      ? "the weapon blocks prone"
		                                                  : nullptr;
		if (s.debug)
			Log("dtp: press %s c%d t=%d button %d speed %.0f stance %d forced %llx: %s", SlSide(pm), SlAt<int32_t>(ps, kSlPsClient), now, pressed, speed,
			    static_cast<int>(pf & 3), static_cast<unsigned long long>((pf & kDtpForcedStances) >> 41), why ? why : "dive");
		return !why;
	}

	void DtpLaunch(uint8_t *pm, uint8_t *pml, uint8_t *ps, DtpPlayer &p, const DtpSettings &s, int now)
	{
		uint64_t &pf = SlAt<uint64_t>(ps, kSlPsFlags);
		float *vel = &SlAt<float>(ps, kSlPsVel);
		if (s.speed > 0)  // else the player's own velocity stays (BO2)
		{
			const float *dir = &SlAt<float>(pml, kSlPmlForward);
			float len = SlLen2(dir);
			if (len < 1e-3f)
				dir = vel, len = SlLen2(vel);
			if (len < 1e-3f)
				return;
			const float x = dir[0] / len, y = dir[1] / len;
			vel[0] = x * s.speed, vel[1] = y * s.speed;
		}
		vel[2] = s.up;
		const float z = SlAt<float>(ps, kDtpPsOrigin + 8);
		SlAt<int32_t>(ps, kSlPsGroundEnt) = 1023;
		SlAt<int32_t>(ps, kSlPsJumpTime) = now;
		SlAt<float>(ps, kDtpPsJumpStartZ) = z;
		SlAt<int32_t>(pml, kSlPmlWalking) = 0;
		SlAt<int32_t>(pml, kSlPmlGroundPlane) = 0;
		SlAt<int32_t>(pml, kDtpPmlAlmostGround) = 0;
		SlAt<int32_t>(ps, kSlyPsSprintState) = 0;  // a sprint-out still running would put the idle over the dive-in as it ends
		pf = (pf & ~(kPmfWalk | kDtpForcedStances)) | kPmfDive;  // the walk flag would run PM_WalkMove, which flattens the launch
		if (s.proneFirstMs > 0)
			DtpForceProne(ps);
		p.start = now, p.startZ = z;
		const float h = SlAt<float>(ps, kDtpPsViewHeight);
		p.eye = h >= 8.0f && h <= 80.0f ? h : 0.0f;
		DtpAnimEvent(pm, pml, ps, kDtpEvTakeoff, 0);
		DtpAddEvent(ps, kDtpEventLaunch);
		DtpQueueSound(pm, ps, 0, now);
		if (s.debug)
			Log("dtp: start %s c%d t=%d xy %.0f up %.0f z %.1f", SlSide(pm), SlAt<int32_t>(ps, kSlPsClient), now, SlLen2(vel), s.up, z);
	}

	// Once per PmoveSingle, after BO3's slide update and before the move.
	void DtpMove(uint8_t *pm, uint8_t *pml, uint8_t *ps, const DtpSettings &s)
	{
		DtpPlayer &p = DtpOf(pm, ps);
		uint64_t &pf = SlAt<uint64_t>(ps, kSlPsFlags);
		int32_t &jt = SlAt<int32_t>(ps, kSlPsJumpTime);
		float *vel = &SlAt<float>(ps, kSlPsVel);
		const int now = SlAt<int32_t>(pm, kSlPmTime);
		// The ground trace clears bit 48 as it lands. Our own times say the dive isn't over: its landing is still to run.
		if (!(pf & kPmfDive) && jt > 0 && p.start > 0 && now >= p.start && (p.end < p.start || now < p.end) && now - p.start < kDtpMaxAirMs + s.slideMs)
			pf |= kPmfDive;
		if (!DtpDiving(ps))
		{
			if (DtpAfter(p, ps, now, s.noFireMs))
				DtpClearFire(pm);
			if (DtpAfter(p, ps, now, s.proneMs > 0 ? s.proneMs : 200))
				DtpForceProne(ps);
			if (s.proneFirstMs > 0 && p.pend > 0 && now > p.pend && now - p.pend <= s.proneFirstMs + 50)
			{
				if (!(pf & 1) && now - p.pend < s.proneFirstMs)
					return DtpForceProne(ps);  // going down
				if (SlAt<int32_t>(ps, kSlPsGroundEnt) != 1023 && SlAt<int32_t>(ps, kSlPsPmType) == 0)
					DtpLaunch(pm, pml, ps, p, s, now);
				return;
			}
			if (!DtpTriggered(pm, ps, p, s, now))
				return;
			if (s.proneFirstMs <= 0)
				return DtpLaunch(pm, pml, ps, p, s, now);
			p.pend = now;
			return DtpForceProne(ps);
		}
		if (jt == 0)
			return;  // the flag was set by something else
		if (SlAt<int32_t>(ps, kSlPsPmType) != 0)
			return DtpEnd(pm, ps, p, s, now);  // downed, dead, linked
		if (s.debug >= 2)
			Log("dtp: frame %s t=%d %s ground %d vel %.1f %.1f %.1f z %.1f", SlSide(pm), now, jt > 0 ? "air" : "slide",
			    SlAt<int32_t>(ps, kSlPsGroundEnt), vel[0], vel[1], vel[2], SlAt<float>(ps, kDtpPsOrigin + 8));
		if (s.freezeInput)
			pm[kSlPmForward] = pm[kSlPmRight] = 0;
		DtpClearFire(pm);
		if (s.proneFirstMs > 0)
			DtpForceProne(ps);
		else if (p.eye > 0)  // with prone first the engine lowers the eye itself
			SlAt<float>(ps, kDtpPsViewHeight) = p.eye - 20.0f * sinf(SlClamp01(static_cast<float>(now - p.start) / s.camMs) * 3.1415927f);
		if (jt < 0)
		{
			DtpForceProne(ps);
			if (now + jt >= s.slideMs || SlLen2(vel) < 3.16f)
				DtpEnd(pm, ps, p, s, now);
			return;
		}
		const int air = now - jt;
		if (air < kDtpMinAirMs)
			SlAt<int32_t>(ps, kSlPsGroundEnt) = 1023;  // leaving the ground, whatever the last trace said
		if (SlAt<int32_t>(ps, kSlPsGroundEnt) == 1023)
		{
			if (air >= kDtpMaxAirMs)
				return DtpEnd(pm, ps, p, s, now);
			pf &= ~kPmfWalk;
			SlAt<int32_t>(pml, kSlPmlWalking) = 0;
			// The loop state runs on weaponTime 0, where PM_Weapon's idle check puts the idle over its anim a frame later.
			if (SlAt<int32_t>(ps, kPsWeaponState) == kDtpWeapLoop)
				SlAt<int32_t>(ps, kDtpPsWeaponTime) = 100;
			// BO2's Dtp_AirMove: at one jump height the rise is held until apexMs after the launch. Each held frame still sinks
			// by its own gravity, so the hold carries on a little below that height: else it ended early or not by the frame rate.
			const float over = SlAt<float>(ps, kDtpPsOrigin + 8) - (p.startZ + s.jumpHeight - 1.0f);
			if (s.apexMs >= 0 && (air < s.apexMs ? over >= 0 || (vel[2] <= 0 && over > -8.0f) : over >= 0 && vel[2] > 0))
				vel[2] = 0;
			return;
		}
		DtpAnimEvent(pm, pml, ps, kDtpEvLand, 1);
		DtpAddEvent(ps, kDtpEventLand);
		DtpQueueSound(pm, ps, 1, now);
		jt = -now;
		pf &= ~kPmfDive;
		DtpForceProne(ps);
		if (s.debug)
			Log("dtp: land %s c%d t=%d after %d ms, xy %.0f", SlSide(pm), SlAt<int32_t>(ps, kSlPsClient), now, air, SlLen2(vel));
	}

	// ---- hooks -------------------------------------------------------------------------------------------------------------
	SlUpdateFn g_dtpUpdate, g_dtpCanSlide, g_dtpJump;
	SlFrictionFn g_dtpFriction;
	SlSprintFn g_dtpSprint;

	uint64_t DtpUpdateHook(uint8_t *pm, uint8_t *pml)
	{
		const uint64_t r = g_dtpUpdate(pm, pml);
		if (uint8_t *ps = SlAt<uint8_t *>(pm, kSlPmPs))
		{
			const DtpSettings &s = Dtp();
			DtpMove(pm, pml, ps, s);
			// PM_CheckDuck ran before this: no "Prone Blocked" message for the stance the dive forces
			const DtpPlayer &p = DtpOf(pm, ps);
			const int now = SlAt<int32_t>(pm, kSlPmTime);
			uint64_t &pf = SlAt<uint64_t>(ps, kSlPsFlags);
			if ((pf & kPmfProneBlocked) && (DtpDiving(ps) || DtpAfter(p, ps, now, 500) ||
			                                (p.pend > 0 && now >= p.pend && now - p.pend <= s.proneFirstMs + 50)))
				pf &= ~kPmfProneBlocked;
		}
		return r;
	}

	// PM_Weapon starts the dive states' anims, then its crawl code (the player is prone in the dive) puts 99..104 over them,
	// for the dive-in within the same call. Put back as the start left them, toggle included, so the viewmodel sees no restart.
	IntPmWeaponFn g_dtpPmWeapon;
	void DtpPmWeaponHook(void *pmove, void *pml, int hand)
	{
		uint8_t *pm = static_cast<uint8_t *>(pmove), *ps = SlAt<uint8_t *>(pm, kSlPmPs);
		if (hand != 0 || !ps)
			return g_dtpPmWeapon(pmove, pml, hand);
		const int state0 = SlAt<int32_t>(ps, kPsWeaponState);
		const uint16_t anim0 = SlAt<uint16_t>(ps, kDtpPsWeapAnim);
		g_dtpPmWeapon(pmove, pml, hand);
		const int phase = SlAt<int32_t>(ps, kPsWeaponState) - kDtpWeapIn;
		if (phase < 0 || phase > 2)
			return;
		DtpPlayer &p = DtpOf(pm, ps);
		uint16_t &anim = SlAt<uint16_t>(ps, kDtpPsWeapAnim);
		const int own = kDtpWeapAnimIn + phase;
		if ((anim & 0x1FFF) == own)
			p.anim = anim;
		else if (state0 != kDtpWeapIn + phase)  // started and overwritten in this call: the engine's start flips the toggle
			p.anim = anim = static_cast<uint16_t>(((anim0 & 0xE000) ^ 0x2000) | own);
		else if ((p.anim & 0x1FFF) == own)
			anim = p.anim;
	}

	uint64_t DtpCanSlideHook(uint8_t *pm, uint8_t *pml)
	{
		const uint64_t r = g_dtpCanSlide(pm, pml);
		uint8_t *ps = SlAt<uint8_t *>(pm, kSlPmPs);
		if (!static_cast<uint32_t>(r) || !ps || !Dtp().noSlide)
			return r;
		uint64_t &pf = SlAt<uint64_t>(ps, kSlPsFlags);
		pf = (pf & ~kDtpForcedStances) | 0x240000000000ull;  // as the slide's own "no start" does
		return 0;
	}

	uint64_t DtpJumpHook(uint8_t *pm, uint8_t *pml)
	{
		uint8_t *ps = SlAt<uint8_t *>(pm, kSlPmPs);
		if (ps && (DtpDiving(ps) || DtpAfter(DtpOf(pm, ps), ps, SlAt<int32_t>(pm, kSlPmTime), Dtp().noJumpMs)))
			return 0;
		return g_dtpJump(pm, pml);
	}

	// The ground slide (Dtp_ReduceFriction): BO3's friction scaled by the time since the landing / slideMs.
	void DtpFrictionHook(uint8_t *pml, uint8_t *pm)
	{
		uint8_t *ps = SlAt<uint8_t *>(pm, kSlPmPs);
		float *vel = &SlAt<float>(ps, kSlPsVel);
		const float v0[3] = {vel[0], vel[1], vel[2]};
		g_dtpFriction(pml, pm);
		const int jt = SlAt<int32_t>(ps, kSlPsJumpTime);
		if (!DtpDiving(ps) || jt >= 0)
			return;
		const float f = SlClamp01(static_cast<float>(SlAt<int32_t>(pm, kSlPmTime) + jt) / Dtp().slideMs);
		for (int i = 0; i < 3; i++)
			vel[i] = v0[i] + (vel[i] - v0[i]) * f;
	}

	uint64_t DtpSprintHook(uint8_t *pm, uint8_t *a2, uint8_t *ps)
	{
		if (ps && (DtpDiving(ps) || DtpAfter(DtpOf(pm, ps), ps, SlAt<int32_t>(pm, kSlPmTime), Dtp().noSprintMs)))
			return 0;
		return g_dtpSprint(pm, a2, ps);
	}

	// ---- fall damage: BO2's Dtp_AdjustDamage (none below fallMin, a kill from fallMax, linear between) -------------------
	int DtpFallDamage(const DtpSettings &s, float height)
	{
		if (!(height > s.fallMin))
			return 0;
		if (!(height < s.fallMax) || s.fallMax <= s.fallMin)
			return 100;
		return static_cast<int>((height - s.fallMin) / (s.fallMax - s.fallMin) * 100.0f);
	}
	bool DtpOwnsFall(uint8_t *ps, float height) { return Dtp().fallDamage && ps && DtpDiving(ps) && height >= 0.0f && height < 100000.0f; }

	// Retail, at the call to the emptied Dtp_AdjustDamage: before the engine's perk, water and stun rules.
	void DtpFallDamageHookRetail(uint8_t *ps, float height, int *damage)
	{
		if (damage && DtpOwnsFall(ps, height))
			*damage = DtpFallDamage(Dtp(), height);
	}

	// Enhanced has no such call left. The hook sits after those rules, so they are applied to ours here, as 0x142763B5D..
	// 0x142763BDB does: the no-fall-damage perk, the 1-damage perk, no-damage ground, pm_type, the weapon state, water.
	int DtpFallDamageHook(uint8_t *ps, float height, int damage, const uint8_t *pml)
	{
		if (!DtpOwnsFall(ps, height))
			return damage;
		int d = DtpFallDamage(Dtp(), height);
		if (SlAt<uint32_t>(ps, 0xB04) >> 22 & 1)
			d = 0;
		if ((SlAt<uint32_t>(ps, 0xB0C) >> 4 & 1) && d > 1)
			d = 1;
		if ((pml[kSlPmlSurface] & 1) || SlAt<int32_t>(ps, kSlPsPmType) >= 10 || reinterpret_cast<int (*)(uint8_t *)>(g_base + kDtpNoFallDamage)(ps))
			d = 0;
		if (SlAt<int32_t>(ps, kSlPsWater) >= 2)
			d /= 2;
		if (Dtp().debug)
			Log("dtp: fall damage: height %.1f -> %d (the engine's rule gave %d)", height, d, damage);
		return d;
	}

	// The current target of the call at `rva` when it goes to `expect` or through a jmp [rip] stub (the slide's, the interrupts').
	bool DtpCallTarget(uintptr_t rva, uintptr_t expect, uint8_t *&target)
	{
		uint8_t *site = At<uint8_t>(rva);
		if (rva + 5 > kSlImageSize || !FastReadable(site, 5) || site[0] != 0xE8)
			return false;
		int32_t rel;
		memcpy(&rel, site + 1, 4);
		target = site + 5 + rel;
		return target == At<uint8_t>(expect) || (FastReadable(target, 6) && target[0] == 0xFF && target[1] == 0x25);
	}
	void DtpPatchCall(uint8_t *site, const uint8_t *to)
	{
		const int32_t rel = static_cast<int32_t>(to - (site + 5));
		DWORD old;
		VirtualProtect(site + 1, 4, PAGE_EXECUTE_READWRITE, &old);
		memcpy(site + 1, &rel, 4);
		VirtualProtect(site + 1, 4, old, &old);
		FlushInstructionCache(GetCurrentProcess(), site, 5);
	}

	void InstallDtpFallDamage(uint8_t *stub)
	{
		if (kDtpCrashLand)  // retail: the one call in PM_CrashLand to a function that is only a ret
		{
			uint8_t *fn = At<uint8_t>(kDtpCrashLand), *hit = nullptr;
			constexpr size_t kScan = 0x300;
			int n = 0;
			for (size_t i = 0; FastReadable(fn, kScan) && i + 5 <= kScan; i++)
			{
				int32_t rel;
				memcpy(&rel, fn + i + 1, 4);
				const uint8_t *t = fn + i + 5 + rel;
				if (fn[i] == 0xE8 && t > g_base && t < g_base + kSlImageSize && FastReadable(t, 3) && (t[0] == 0xC3 || (t[0] == 0xC2 && !t[1] && !t[2])))
					hit = fn + i, n++;
			}
			if (n != 1)
			{
				Log("dtp: PM_CrashLand: %d calls to an empty function (expected 1); the engine's fall damage stays", n);
				return;
			}
			void *fnp = reinterpret_cast<void *>(&DtpFallDamageHookRetail);
			memcpy(stub, "\xFF\x25\0\0\0\0", 6);
			memcpy(stub + 6, &fnp, 8);
			FlushInstructionCache(GetCurrentProcess(), stub, 64);
			DtpPatchCall(hit, stub);
			return;
		}
		// Enhanced: ... mulss / cvttss2si esi (the damage) | movaps xmm1, xmm7 | mov rcx, rbx | call 0x142763900 | mov rcx, [rbx+10h]
		static const uint8_t kBefore[] = {0x0F, 0x28, 0xCF, 0x48, 0x8B, 0xCB}, kAfter[] = {0x48, 0x8B, 0x4B, 0x10};
		uint8_t *site = At<uint8_t>(kDtpFallCall);
		uint8_t *target;
		if (!FastReadable(site - 6, 16) || memcmp(site - 6, kBefore, sizeof(kBefore)) || memcmp(site + 5, kAfter, sizeof(kAfter)) ||
		    !DtpCallTarget(kDtpFallCall, kDtpFallTarget, target) || target != At<uint8_t>(kDtpFallTarget))
		{
			Log("dtp: PM_CrashLand's code at +%zx doesn't match; the engine's fall damage stays", kDtpFallCall);
			return;
		}
		// rcx = ps, xmm1 = height, esi = damage, rbp = pml. The caller tests r10d after the call (the callee leaves it alone).
		uint8_t *p = stub;
		auto emit = [&](std::initializer_list<uint8_t> bytes) { for (uint8_t b : bytes) *p++ = b; };
		emit({0x41, 0x52, 0x41, 0x53});              // push r10; push r11
		emit({0x48, 0x83, 0xEC, 0x38});              // sub rsp, 38h      (8 + 16 + 38h: aligned)
		emit({0x48, 0x89, 0x4C, 0x24, 0x20});        // mov [rsp+20h], rcx
		emit({0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x28});  // movss [rsp+28h], xmm1
		emit({0x41, 0x89, 0xF0});                    // mov r8d, esi
		emit({0x49, 0x89, 0xE9});                    // mov r9, rbp
		emit({0x48, 0xB8});                          // mov rax, DtpFallDamageHook
		void *fnp = reinterpret_cast<void *>(&DtpFallDamageHook);
		memcpy(p, &fnp, 8), p += 8;
		emit({0xFF, 0xD0});                          // call rax
		emit({0x89, 0xC6});                          // mov esi, eax
		emit({0x48, 0x8B, 0x4C, 0x24, 0x20});        // mov rcx, [rsp+20h]
		emit({0xF3, 0x0F, 0x10, 0x4C, 0x24, 0x28});  // movss xmm1, [rsp+28h]
		emit({0x48, 0x83, 0xC4, 0x38});              // add rsp, 38h
		emit({0x41, 0x5B, 0x41, 0x5A});              // pop r11; pop r10
		emit({0xFF, 0x25, 0, 0, 0, 0});              // jmp [rip] -> the original
		memcpy(p, &target, 8), p += 8;
		FlushInstructionCache(GetCurrentProcess(), stub, static_cast<size_t>(p - stub));
		DtpPatchCall(site, stub);
	}

	// ---- the viewmodel side --------------------------------------------------------------------------------------------------
	const DtpAnimLine *DtpAnimsFor(const char *weapon)
	{
		const DtpAnimLine *any = nullptr;
		for (int i = 0; i < g_dtpAnimCount; i++)
		{
			if (!_stricmp(g_dtpAnims[i].weapon, weapon))
				return &g_dtpAnims[i];
			if (!strcmp(g_dtpAnims[i].weapon, "*"))
				any = &g_dtpAnims[i];
		}
		return any;
	}

	// Before the gun's viewmodel tree is built, and before the MW slide swaps the native slide anims for the idle
	// (bo3_slide.h SlPatchVariant calls this first): the three dive slots' names. A repeat writes nothing.
	void DtpBindSlots(int v, uint8_t *variant, ReadCache &rc)
	{
		if (!g_dtpEnable || !variant || !rc.Readable(variant, kVariantAnims + 8))  // not g_dtpHooked: InstallSlide's pass comes first
			return;
		const char *name = *reinterpret_cast<const char *const *>(variant);
		const char **anims = *reinterpret_cast<const char ***>(variant + kVariantAnims);
		if (!name || !anims || rc.Span(name) < 2 || !rc.Readable(anims, sizeof(char *) * kNumWeapAnims))
			return;
		const char *idle = anims[1];
		auto real = [&](const char *a) { return a && rc.Span(a) >= 2 && a[0] && a != idle && !(idle && rc.Span(idle) >= 2 && !strcmp(a, idle)); };
		const DtpAnimLine *line = DtpAnimsFor(name);
		const uint32_t *from = nullptr;  // one set for the whole dive, not a slot from each
		for (const auto &set : kDtpFallback)
			if (!from && real(anims[set[0]]))
				from = set;
		bool wrote = false;
		for (int i = 0; i < 3; i++)
		{
			const char *&slot = anims[kDtpNodes[i]];
			const char *want = line && line->anim[i][0] ? line->anim[i] : nullptr;
			if (!want && !real(slot) && from && real(anims[from[i]]))
				want = anims[from[i]];
			if (!want || slot == want || (slot && rc.Span(slot) > strlen(want) && !strcmp(slot, want)))
				continue;
			slot = want;
			wrote = true;
		}
		if (wrote && g_dtpParse.debug)
			Log("dtp: %s (variant %d): dive slots %u-%u '%s' / '%s' / '%s'", name, v, kDtpNodes[0], kDtpNodes[2], real(anims[kDtpNodes[0]]) ? anims[kDtpNodes[0]] : "",
			    real(anims[kDtpNodes[1]]) ? anims[kDtpNodes[1]] : "", real(anims[kDtpNodes[2]]) ? anims[kDtpNodes[2]] : "");
	}

	// From AfterViewWeaponAnim, per local client: the sounds the predicted move asked for.
	void DtpVmFrame(uint8_t *ps)
	{
		static const char *const kAlias[2] = {"fly_dtp_launch_plr", "fly_dtp_collide_plr"};
		const int client = SlAt<int32_t>(ps, kSlPsClient) & 63;
		DtpSoundQueue &q = g_dtpSounds[client];
		for (int k = 0; k < 2; k++)
		{
			const int t = q.want[k].load(std::memory_order_acquire);
			if (!t || t == q.played[k])  // a prediction replay asks again with the same time
				continue;
			q.played[k] = t;
			reinterpret_cast<DtpPlaySoundFn>(g_base + kDtpPlaySound)(g_vmClient, client, nullptr, 0, 0, 1.0f, kAlias[k]);
			if (Dtp().debug)
				Log("dtp: sound '%s' (local client %d, c%d)", kAlias[k], g_vmClient, client);
		}
	}

	// ---- live tuning, install --------------------------------------------------------------------------------------------------
	void DtpPublish(const DtpSettings &s) { g_dtp.store(new DtpSettings(s), std::memory_order_release); }  // old ones leak on purpose

	void DtpReload(const char *text)
	{
		if (!g_dtpHooked)
			return;
		DtpSettings s;
		char line[4096];
		for (const char *p = text; (p = NextCfgLine(p, line, sizeof(line))) != nullptr;)
		{
			line[strcspn(line, "\r\n")] = 0;
			if (strncmp(line, "dtp_", 4) || !strncmp(line, "dtp_enable=", 11) || !strncmp(line, "dtp_anims=", 10))
				continue;  // start-only keys
			bool known;
			if (!DtpParseSetting(s, line, known) || !known)
				Log("dtp: live reload: bad line '%s' (ignored)", line);
		}
		DtpPublish(s);
		Log("dtp: live reload: trigger %d, up %.0f, slide %d ms, cooldown %d ms, prone first %d ms, debug %d", s.triggerBits[0], s.up, s.slideMs,
		    s.cooldownMs, s.proneFirstMs, s.debug);
	}

	// After InstallSlide: this chains onto whatever the slide put at the same call sites.
	void InstallDtp()
	{
		if (WtDebugSkip("dtp") || !g_dtpEnable || g_dtpHooked)
			return;
		if (!WtExeSupported())
		{
			Log("dtp: unknown exe; not installed");
			return;
		}
		struct Hook { SlHook kind; void *fn; uint8_t *target; };
		Hook hooks[] = {{kShUpdate, reinterpret_cast<void *>(&DtpUpdateHook), nullptr}, {kShCanSlide, reinterpret_cast<void *>(&DtpCanSlideHook), nullptr},
		                {kShJump, reinterpret_cast<void *>(&DtpJumpHook), nullptr}, {kShFriction, reinterpret_cast<void *>(&DtpFrictionHook), nullptr},
		                {kShSprint, reinterpret_cast<void *>(&DtpSprintHook), nullptr}};
		for (Hook &h : hooks)
			for (size_t i = 0; i < _countof(kSlSites); i++)
			{
				if (kSlSiteHook[i] != h.kind)
					continue;
				uint8_t *t = nullptr;
				if (!DtpCallTarget(kSlSites[i].call, kSlSites[i].target, t) || (h.target && h.target != t))
				{
					Log("dtp: +%zx (%s) isn't the call expected (another build, or hooked by something else); not installed", kSlSites[i].call, kSlSites[i].what);
					return;
				}
				h.target = t;
			}
		uint8_t *weapon = nullptr;
		for (uintptr_t site : kIntPmWeaponSites)
		{
			uint8_t *t = nullptr;
			if (!DtpCallTarget(site, kIntPmWeapon, t) || (weapon && weapon != t))
			{
				Log("dtp: +%zx isn't the PM_Weapon call expected; not installed", site);
				return;
			}
			weapon = t;
		}
		auto *stub = static_cast<uint8_t *>(AllocNear(reinterpret_cast<uintptr_t>(At<uint8_t>(kSlUpdate)), 0x1000));
		if (!stub)
		{
			Log("dtp: no memory near the exe; not installed");
			return;
		}
		DtpPublish(g_dtpParse);
		g_dtpUpdate = reinterpret_cast<SlUpdateFn>(hooks[0].target);
		g_dtpCanSlide = reinterpret_cast<SlUpdateFn>(hooks[1].target);
		g_dtpJump = reinterpret_cast<SlUpdateFn>(hooks[2].target);
		g_dtpFriction = reinterpret_cast<SlFrictionFn>(hooks[3].target);
		g_dtpSprint = reinterpret_cast<SlSprintFn>(hooks[4].target);
		for (size_t k = 0; k < std::size(hooks); k++)
		{
			memcpy(stub + 16 * k, "\xFF\x25\0\0\0\0", 6);
			memcpy(stub + 16 * k + 6, &hooks[k].fn, 8);
		}
		g_dtpPmWeapon = reinterpret_cast<IntPmWeaponFn>(weapon);
		void *weaponHook = reinterpret_cast<void *>(&DtpPmWeaponHook);
		uint8_t *weaponStub = stub + 16 * std::size(hooks);
		memcpy(weaponStub, "\xFF\x25\0\0\0\0", 6);
		memcpy(weaponStub + 6, &weaponHook, 8);
		FlushInstructionCache(GetCurrentProcess(), stub, 16 * std::size(hooks) + 16);
		for (uintptr_t site : kIntPmWeaponSites)
			DtpPatchCall(At<uint8_t>(site), weaponStub);
		for (size_t k = 0; k < std::size(hooks); k++)
			for (size_t i = 0; i < _countof(kSlSites); i++)
				if (kSlSiteHook[i] == hooks[k].kind)
					DtpPatchCall(At<uint8_t>(kSlSites[i].call), stub + 16 * k);
		g_dtpHooked = true;
		InstallDtpFallDamage(stub + 0x100);
		const DtpSettings &s = Dtp();
		Log("dtp: dive to prone installed%s: trigger %d, up %.0f, slide %d ms, cooldown %d ms, prone first %d ms, %d dtp_anims line(s), debug %d",
		    g_slHooked ? " over the MW slide" : "", s.triggerBits[0], s.up, s.slideMs, s.cooldownMs, s.proneFirstMs, g_dtpAnimCount, s.debug);
	}
}
