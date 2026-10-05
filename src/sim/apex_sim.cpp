// weapon_tech_sim.dll: weapon_tech.dll's IW8 recoil for Apex's viewmodel preview, through Apex's preview-simulator
// interface (include/apex_sim.h, ABI 1). docs/APEX_SIM.md: what it simulates, what it doesn't, how to build and ship it.
//
// The maths is the DLL's own source, included as it is: bo3_iw8kick.h (the springs), bo3_wop.h (kick sets, the IW8 LCG,
// kick percent, offset patterns, the wop_* parser) and wt_cfgv2.h (wt* keys -> the cfg lines the parser reads). Nothing
// of it is copied. What can't be included is the glue in bo3_additive.h that reads and writes the game (FireRecoilHook,
// ApplyWeaponOffsets, GunHookWork, ViewAxisHook, ParseCameraLine / CamShake): it is mirrored below, as little of it as
// the outputs need, each block citing the lines it mirrors. Line numbers are bo3_additive.h at dd8e73f; the function
// names are the stable reference when the file moves.
//
// Time: the game's clock is GameNow() (wall time held while paused). Here it is a double that starts at kSimEpoch on
// create / reset and adds each step's dt, so a script gives the same bits every run. The two patterns that seed from the
// clock (noisy sine: the burst's start; random spline: the ADS start) are therefore fixed by the script; in game they
// differ from burst to burst.
#include "engine_stub.h"
#include "bo3_wop.h"
#include "wt_cfgv2.h"
#include "wt_version.h"
#include "apex_sim.h"
#include "wt_sim_debug.h"
#include <cstddef>
#include <mutex>
#include <new>
#include <string>

namespace
{
	constexpr double kSimEpoch = 100.0;    // the clock at create / reset (s)
	constexpr int kSimClip = 1 << 30;      // the virtual clip; each shot takes one round, as ClipAmmo would see it
	constexpr uint32_t kMaxShotsPerStep = 1000;
	constexpr char kSimWeapon[] = "apex_preview";  // the [weapon:] name the keys are read under (only the parser sees it)

	struct WtSim
	{
		WopWeapon w;      // bo3_wop.h's weapon, state included, exactly as g_wops holds it in game
		WopWeapon fresh;  // w as parsed: reset copies it back
		float camShake[3] = {1, 1, 1};  // cam_shake= for this weapon over the global default (CamShake, below)
		int camPitchUp = 0;
		bool covered[2][2] = {};  // [0 view|1 gun][0 hip|1 ads]: a kick set the burst's first shot reaches (bullet <= 1)
		char badKey[48] = {};     // the first key the parser refused (skipped, as the game skips the line)
		int badCount = 0;
		bool noise = false;       // a noisy-sine or random-spline pattern (clock-seeded in game)
		bool maintain = false;    // kick return would keep part of the kick (wtKickMaintain > 0)
		double now = kSimEpoch;
		int clip = kSimClip;
		float firedView[2] = {}, firedGun[2] = {};
	};

	std::mutex g_parseLock;  // ParseWop writes the global g_wops table (bo3_wop.h)

	void CopyText(char *dst, size_t cap, const char *src)
	{
		if (!dst || !cap)
			return;
		size_t n = strlen(src);
		if (n >= cap)
			n = cap - 1;
		memcpy(dst, src, n);
		dst[n] = 0;
	}

	void Reset(WtSim &s)
	{
		s.w = s.fresh;
		s.now = kSimEpoch;
		s.clip = kSimClip;
		// The weapon has been held a while: the springs' first frame gets its dt (ApplyWeaponOffsets' first frame after a
		// weapon switch gets 0), and the clip it starts on isn't a shot (UpdateWop counts a drop from lastClip).
		s.w.lastSpringTime = s.now;
		s.w.lastClip = s.clip;
		s.firedView[0] = s.firedView[1] = s.firedGun[0] = s.firedGun[1] = 0.0f;
	}

	// cam_shake=<weapon>,<pitch/yaw>,<roll>,<origin>[,<pitchUp>] as wt_cfgv2.h writes it from wtCamShake*: mirrors the
	// per-weapon branch of ParseCameraLine (bo3_additive.h:229-253) and the fallback of CamShake / CamPitchUp (2504-2513).
	// A -1 (not set) falls back to the global cam_shake=, which Apex doesn't pass: its default 1,1,1,0 (g_camShake,
	// g_camPitchUp, 186-187) is used.
	bool ParseCamShake(WtSim &s, const char *v)
	{
		char weapon[64] = {};
		float f[3];
		int up = -1;
		int n = sscanf_s(v, "%63[^,],%f,%f,%f,%d", weapon, static_cast<unsigned>(sizeof(weapon)), &f[0], &f[1], &f[2], &up);
		if (n < 4)
			return false;
		for (int i = 0; i < 3; i++)
			s.camShake[i] = f[i] >= 0.0f ? f[i] : 1.0f;
		s.camPitchUp = up >= 0 ? up != 0 : 0;
		return true;
	}

	// The wt key a refused cfg line came from (for the note), else the line's own key.
	void NameBadLine(WtSim &s, const ApexSimKv *kv, uint32_t count, const char *line)
	{
		if (s.badCount++)
			return;
		for (uint32_t i = 0; i < count; i++)
		{
			if (!kv[i].key || !kv[i].value)
				continue;
			const WtcTail *t = wtc_tail(kv[i].key);
			if (!t)
				continue;
			char expect[512];
			snprintf(expect, sizeof(expect), "%s=%s,%s%s", t->cfgkey, kSimWeapon, t->pre, kv[i].value);
			if (strncmp(expect, line, strlen(line)) == 0)
			{
				CopyText(s.badKey, sizeof(s.badKey), kv[i].key);
				return;
			}
		}
		const size_t n = strcspn(line, "=");
		char key[48] = {};
		memcpy(key, line, n < sizeof(key) - 1 ? n : sizeof(key) - 1);
		CopyText(s.badKey, sizeof(s.badKey), strncmp(key, "wop_kickreturn", 14) == 0 ? "wtKickReturn/Maintain" : key);
	}

	// Reads the weapon's keys the way the game reads its [weapon:<name>] section: wt_cfgv2.h normalises them to flat lines
	// (ParseWeaponTechText splits them as NextCfgLine does, weapon_tech.h:87-90) and the wop_* lines go to bo3_wop.h's
	// ParseWop through the same key list as ParseWeaponLine (bo3_additive.h:946-951). Returns an error message or nullptr.
	const char *Load(WtSim &s, const ApexSimKv *kv, uint32_t count)
	{
		std::string text = "[weapon:";
		text += kSimWeapon;
		text += "]\n";
		int keys = 0;
		for (uint32_t i = 0; i < count; i++)
		{
			const char *k = kv[i].key, *v = kv[i].value;
			// Apex passes effective values: wtSource is already resolved (its wop_alias would look for a weapon that
			// isn't here). An empty value is an unset key.
			if (!k || !v || !*k || !*v || strcmp(k, "wtSource") == 0 || strpbrk(k, "\r\n=[") || strpbrk(v, "\r\n"))
				continue;
			if (strcmp(k, "wtRecoil") == 0 && wtc_mode(v) == 0)
				return "wtRecoil is off, so this weapon has no weapon-tech kick to preview";
			text += k;
			text += " = ";
			text += v;
			text += "\n";
			keys++;
		}
		if (!keys)
			return "this weapon has no weapon-tech keys";
		WtcInfo info;
		char *flat = wtc_normalise(text.c_str(), &info);
		if (!flat)
			return "the keys couldn't be read";

		std::lock_guard<std::mutex> lock(g_parseLock);
		// The game parses into a table that starts zeroed, once per load; FindWop reuses a slot as it finds it, so the slot
		// this weapon's lines go to is cleared first (only one weapon name is ever parsed here).
		g_wopCount = 0;
		g_wops[0] = WopWeapon{};
		char line[256];
		for (const char *p = flat; (p = wtc_next(p, line, sizeof(line))) != nullptr;)
		{
			line[strcspn(line, "\r\n")] = 0;
			if (strncmp(line, "cam_shake=", 10) == 0)
			{
				if (!ParseCamShake(s, line + 10))
					NameBadLine(s, kv, count, line);
				continue;
			}
			for (const char *key : {"wop_weapon", "wop_curve", "wop_kickpct", "wop_kickreturn", "wop_kick", "wop_spring", "wop_tilt", "wop_alias", "wop"})
			{
				size_t n = strlen(key);
				if (strncmp(line, key, n) != 0 || line[n] != '=')
					continue;
				if (strcmp(key, "wop_alias") != 0 && !ParseWop(key, line + n + 1))
					NameBadLine(s, kv, count, line);
				break;
			}
		}
		free(flat);
		const WopWeapon *w = FindWop(kSimWeapon, false);
		if (w)
			s.fresh = *w;
		g_wopCount = 0;
		if (!w || (!w->count && !w->kickCount && !w->hasSpring[0] && !w->hasSpring[1]))
			return s.badCount ? "none of this weapon's kick keys could be read" : "this weapon has no kick or offset-pattern keys (wtKick*, wtWop*) to preview";
		if (!w->count && !w->hasSpring[0] && !w->hasSpring[1])
			return "this weapon has kick sets but no wtSpring* or wtWop* keys: its kick is BO3's own, which isn't simulated";

		for (int i = 0; i < w->kickCount; i++)
		{
			const WopKick &k = w->kicks[i];
			if (k.bullet <= 1 && (k.gun == 0 || k.gun == 1) && (k.ads == 0 || k.ads == 1))
				s.covered[k.gun][k.ads] = true;
		}
		for (int i = 0; i < w->count; i++)
			s.noise |= (w->patterns[i].pattern == WOP_NOISY_SINE || w->patterns[i].pattern == WOP_RANDOM_SQUARE) &&
			           w->patterns[i].frequency > 0;
		s.maintain = w->kickReturn && w->kickMaintain > 0.0f && w->kickCount > 0;
		Reset(s);
		return nullptr;
	}

	// One shot: FireRecoilHook (bo3_additive.h:2666-2741) without the game. It runs in CG_FireWeapon, before the anim hook
	// (ApplyWeaponOffsets) of the same frame, so it sees that frame's clock.
	void Fire(WtSim &s, float ads)
	{
		WopWeapon &w = s.w;
		if (!w.kickCount)  // 2675-2680: only a weapon with kick sets is found; else BO3's own kick runs
			return;
		const double now = s.now;
		if (now - w.lastKick > w.fireTime * 1.5 + 0.05)  // 2682-2683: a new burst
			w.kickShot = 0;
		w.lastKick = now;           // 2698 (2684-2697 only measure the cadence for a log line)
		int shot = ++w.kickShot;    // 2699
		bool adsSet = ads >= g_iw8kc->adsKickFrac;  // 2700-2701
		float pitch, yaw;
		// 2709-2723 (2703-2708 is the wop_debug_yaw test switch). Without a view spring the velocity goes to BO3's
		// integrator (2717-2722), which isn't simulated: Step reports VIEW_ANGLES off then.
		if (WopShotKick(w, adsSet, false, shot, pitch, yaw))
		{
			s.firedView[0] = pitch;
			s.firedView[1] = yaw;
			if (w.hasSpring[0])
				Iw8KickFire(w.viewKick, pitch, yaw);
		}
		if (WopShotKick(w, adsSet, true, shot, pitch, yaw))  // 2724-2737, gun likewise
		{
			s.firedGun[0] = pitch;
			s.firedGun[1] = yaw;
			if (w.hasSpring[1])
				Iw8KickFire(w.gunKick, pitch, yaw);
		}
	}

	// The 4 outputs of one frame: ApplyWeaponOffsets (bo3_additive.h:1683-1737), then what the view and gun hooks add
	// (ViewAxisHook 2625-2656, GunHookWork 2575-2614).
	void Advance(WtSim &s, float ads, ApexSimOutput &o)
	{
		WopWeapon &w = s.w;
		const double now = s.now;
		const float a = ads < 0 ? 0 : ads > 1 ? 1 : ads;  // 1693-1695, 1707
		UpdateWop(w, s.clip, a, now);
		float frame = w.lastSpringTime < 0 ? 0.0f : static_cast<float>(now - w.lastSpringTime);  // 1703-1706
		w.lastSpringTime = now;
		if (frame > 0.2f)
			frame = 0.2f;
		// 1708-1710. KickReturn (1725-1726) moves the player's own aim from their input: not simulated (see the note).
		if (w.hasSpring[0])
			Iw8KickAdvance(w.viewKick, w.springs[0][a > 0.5f ? 1 : 0], frame * 1000.0f);
		if (w.hasSpring[1])  // 1728-1737
		{
			const Iw8KickParams &h = w.springs[1][0], &d = w.springs[1][1];
			Iw8KickParams g = h;
			auto lerp = [a](float x, float y) { return x + (y - x) * a; };
			g.accel = lerp(h.accel, d.accel);
			g.returnAccelScale = lerp(h.returnAccelScale, d.returnAccelScale);
			g.returnSpeedCurveScale = lerp(h.returnSpeedCurveScale, d.returnSpeedCurveScale);
			Iw8KickAdvanceGun(w.gunKick, g, frame);
		}

		// View: the spring's angles are cg kickAngles (1714-1722), which the engine adds to the view; ViewAxisHook adds the
		// VIEW_ANGLES / VIEW_ORIGIN patterns scaled by cam_shake (2633-2639, 2650-2653; the wop_debug terms are 0).
		const float py = s.camShake[0], roll = s.camShake[1], os = s.camShake[2];
		float pitch = w.viewAngles[0] * py;
		if (s.camPitchUp)
			pitch = -fabsf(pitch);
		o.viewAngles[0] = w.viewKick.angles[0] + pitch;
		o.viewAngles[1] = w.viewKick.angles[1] + w.viewAngles[1] * py;
		o.viewAngles[2] = w.viewAngles[2] * roll;
		for (int i = 0; i < 3; i++)
			o.viewOrigin[i] = w.viewOrigin[i] * os;  // view space (forward, left, up), before the axis turns it into world

		// Gun: GunHookWork 2580-2608: patterns, then the gun spring and its tilt about a pivot.
		for (int i = 0; i < 3; i++)
		{
			o.gunAngles[i] = w.weaponAngles[i];
			o.gunOrigin[i] = w.weaponOrigin[i];
		}
		if (w.hasSpring[1])
		{
			const float *k = w.gunKick.angles;
			o.gunAngles[0] += k[0];
			o.gunAngles[1] += k[1];
			float t[4];
			for (int i = 0; i < 4; i++)
				t[i] = w.tilt[0][i] + (w.tilt[1][i] - w.tilt[0][i]) * w.lastAds;
			float tilt[3] = {t[0] * k[0], t[1] * k[1], t[2] * k[1]};
			if (tilt[0] != 0 || tilt[1] != 0 || tilt[2] != 0)
			{
				float axis[3][3];
				WopAnglesToAxis(tilt, axis);
				for (int i = 0; i < 3; i++)
				{
					o.gunAngles[i] += tilt[i];
					o.gunOrigin[i] += t[3] * ((i == 0 ? 1.0f : 0.0f) - axis[0][i]);
				}
			}
		}
	}

	// Which outputs are the DLL's alone for the current ADS mode, and the note that says why the others aren't.
	void Supported(const WtSim &s, float ads, ApexSimOutput &o)
	{
		const WopWeapon &w = s.w;
		const int m = ads >= g_iw8kc->adsKickFrac;  // the kick sets this mode's shots pick (FireRecoilHook 2701)
		const char *mode = m ? "ADS" : "hip";
		const bool view = w.hasSpring[0] && s.covered[0][m], gun = w.hasSpring[1] && s.covered[1][m];
		o.supported = APEX_SIM_VIEW_ORIGIN | APEX_SIM_GUN_ORIGIN | (view ? APEX_SIM_VIEW_ANGLES : 0u) | (gun ? APEX_SIM_GUN_ANGLES : 0u);
		std::string note;
		auto add = [&note](const std::string &part) {
			if (!note.empty())
				note += "; ";
			note += part;
		};
		if (!w.hasSpring[0] && !w.hasSpring[1])
			add("no wtSpring* keys: BO3's own view and gun kick aren't simulated");
		else
		{
			if (!w.hasSpring[0])
				add("no wtSpringView*: BO3's own view kick isn't simulated");
			else if (!view)
				add(std::string("no ") + mode + " view kick set from shot 1: BO3's own view kick isn't simulated");
			if (!w.hasSpring[1])
				add("no wtSpringGun*: BO3's own gun kick isn't simulated");
			else if (!gun)
				add(std::string("no ") + mode + " gun kick set from shot 1: BO3's own gun kick isn't simulated");
		}
		if (s.badCount)
			add(std::string(s.badKey) + (s.badCount > 1 ? " and others can't be read" : " can't be read") + ", skipped as in game");
		if (s.noise)
			add("noise patterns use a fixed seed (in game they vary per burst)");
		if (s.maintain)
			add("kick return's kept part isn't shown");
		if (!note.empty() && note.compare(0, 2, "wt") != 0)  // a sentence, unless it starts with a key name
			note[0] = static_cast<char>(toupper(static_cast<unsigned char>(note[0])));
		CopyText(o.note, sizeof(o.note), note.c_str());
		// An output that isn't the DLL's alone is left at 0 rather than showing half of it.
		if (!view)
			o.viewAngles[0] = o.viewAngles[1] = o.viewAngles[2] = 0.0f;
		if (!gun)
			o.gunAngles[0] = o.gunAngles[1] = o.gunAngles[2] = 0.0f;
	}

	// Writes `full` into the caller's struct of out->size bytes: never `size` itself, nothing past it, and a note cut short
	// stays NUL-terminated. Returns false when the struct can't even hold `supported`.
	bool WriteOutput(ApexSimOutput *out, const ApexSimOutput &full)
	{
		const uint32_t n = out->size;
		if (n < offsetof(ApexSimOutput, supported) + sizeof(full.supported))
			return false;
		const size_t len = n < sizeof(full) ? n : sizeof(full);
		memcpy(reinterpret_cast<char *>(out) + sizeof(uint32_t), reinterpret_cast<const char *>(&full) + sizeof(uint32_t),
		       len - sizeof(uint32_t));
		if (len > offsetof(ApexSimOutput, note) && len < sizeof(full))
			reinterpret_cast<char *>(out)[len - 1] = 0;
		return true;
	}

	int Fail(ApexSimOutput *out, const char *why)
	{
		if (out)
		{
			ApexSimOutput full{};
			CopyText(full.note, sizeof(full.note), why);
			WriteOutput(out, full);
		}
		return 1;
	}
}

extern "C"
{
	APEX_SIM_API uint32_t apex_sim_abi_version(void) { return APEX_SIM_ABI_VERSION; }

	APEX_SIM_API int apex_sim_info(ApexSimInfo *out)
	{
		if (!out || out->size < offsetof(ApexSimInfo, abi) + sizeof(out->abi))
			return 1;
		ApexSimInfo full{};
		full.abi = APEX_SIM_ABI_VERSION;
		CopyText(full.id, sizeof(full.id), "weapon-tech");
		CopyText(full.version, sizeof(full.version), WT_VERSION_STRING "-sim");
		const size_t len = out->size < sizeof(full) ? out->size : sizeof(full);
		memcpy(reinterpret_cast<char *>(out) + sizeof(uint32_t), reinterpret_cast<const char *>(&full) + sizeof(uint32_t),
		       len - sizeof(uint32_t));
		if (len > offsetof(ApexSimInfo, id) && len < sizeof(full))  // a string cut short stays terminated
			reinterpret_cast<char *>(out)[len - 1] = 0;
		return 0;
	}

	APEX_SIM_API void *apex_sim_create(const ApexSimKv *kv, uint32_t count, char *err, uint32_t errCap)
	{
		if (err && errCap)
			err[0] = 0;
		if (!kv && count)
		{
			CopyText(err, errCap, "no keys were passed");
			return nullptr;
		}
		WtSim *s = nullptr;
		const char *why;
		try
		{
			s = new WtSim;
			why = Load(*s, kv, count);
		}
		catch (...)
		{
			why = "out of memory";
		}
		if (why)
		{
			CopyText(err, errCap, why);
			delete s;
			return nullptr;
		}
		return s;
	}

	APEX_SIM_API void apex_sim_reset(void *sim)
	{
		if (sim)
			Reset(*static_cast<WtSim *>(sim));
	}

	APEX_SIM_API int apex_sim_step(void *sim, const ApexSimInput *in, ApexSimOutput *out)
	{
		if (!out)
			return 1;
		if (!sim)
			return Fail(out, "no simulation (create failed or it was destroyed)");
		if (!in || in->size < offsetof(ApexSimInput, dt) + sizeof(in->dt))
			return Fail(out, "the step input is missing its dt");
		ApexSimInput step{};
		memcpy(&step, in, in->size < sizeof(step) ? in->size : sizeof(step));  // fields past the caller's size stay 0
		if (!(step.dt > 0.0f) || !std::isfinite(step.dt) || !std::isfinite(step.ads))
			return Fail(out, "the step's dt must be a number above 0 and ads a number");
		if (step.shots > kMaxShotsPerStep)
			return Fail(out, "more than 1000 shots in one step");
		WtSim &s = *static_cast<WtSim *>(sim);
		if (s.clip < kSimClip / 2)  // a long session: refill the virtual clip between frames (UpdateWop sees no change)
			s.clip = s.w.lastClip = kSimClip;
		s.now += step.dt;
		for (uint32_t i = 0; i < step.shots; i++)
			Fire(s, step.ads);
		s.clip -= static_cast<int>(step.shots);
		ApexSimOutput full{};
		Advance(s, step.ads, full);
		Supported(s, step.ads, full);
		return WriteOutput(out, full) ? 0 : 1;
	}

	APEX_SIM_API void apex_sim_destroy(void *sim) { delete static_cast<WtSim *>(sim); }

	// Not part of Apex's ABI: wt_sim_debug.h.
	__declspec(dllexport) int weapon_tech_sim_debug(void *sim, WtSimDebug *out)
	{
		if (!sim || !out || out->size < 8)
			return 1;
		const WtSim &s = *static_cast<const WtSim *>(sim);
		const WopWeapon &w = s.w;
		WtSimDebug full{};
		full.kickShot = w.kickShot;
		full.sustained = w.sustained;
		full.kickSeed = w.kickSeed;
		full.now = s.now;
		for (int i = 0; i < 2; i++)
		{
			full.firedView[i] = s.firedView[i];
			full.firedGun[i] = s.firedGun[i];
			full.viewVel[i] = w.viewKick.vel[i];
			full.viewKick[i] = w.viewKick.angles[i];
			full.gunVel[i] = w.gunKick.vel[i];
			full.gunKick[i] = w.gunKick.angles[i];
		}
		for (int i = 0; i < 3; i++)
		{
			full.wopViewOrigin[i] = w.viewOrigin[i];
			full.wopViewAngles[i] = w.viewAngles[i];
			full.wopWeaponOrigin[i] = w.weaponOrigin[i];
			full.wopWeaponAngles[i] = w.weaponAngles[i];
		}
		const size_t len = out->size < sizeof(full) ? out->size : sizeof(full);
		memcpy(reinterpret_cast<char *>(out) + sizeof(uint32_t), reinterpret_cast<const char *>(&full) + sizeof(uint32_t),
		       len - sizeof(uint32_t));
		return 0;
	}
}
