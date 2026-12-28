// weapon_tech_sim_test.exe: loads weapon_tech_sim.dll with LoadLibrary, as Apex does, and checks it against the
// interface (include/apex_sim.h) and against weapon_tech.dll's own headers called directly (bo3_wop.h, bo3_iw8kick.h).
// It also writes timeline CSVs to compare with the game's perf_hotlog=1 lines (docs/APEX_SIM.md).
//   weapon_tech_sim_test <dll> [--out <dir>]                          the checks, then <dir>\timeline_charlie9.csv
//   weapon_tech_sim_test <dll> --timeline <keys> <out.csv> [<steps>]  one weapon's run as CSV
// <keys>: one "key = value" per line, as in a [weapon:<name>] section. <steps>: one "dt,ads,shots" per line; without it
// the built-in script (hip burst, ADS in, ADS burst, settle) runs at 144 fps.
// Build: build_sim.ps1 (cl /O2 /MT /EHsc /std:c++17 /I<src> /I<include> sim_test.cpp).
#define _CRT_SECURE_NO_WARNINGS  // fopen in the test program
#include "engine_stub.h"
#include "bo3_wop.h"
#include "apex_sim.h"
#include "wt_sim_debug.h"
#include <windows.h>
#include <cstddef>
#include <string>
#include <vector>

namespace
{
	using AbiFn = uint32_t (*)(void);
	using InfoFn = int (*)(ApexSimInfo *);
	using CreateFn = void *(*)(const ApexSimKv *, uint32_t, char *, uint32_t);
	using ResetFn = void (*)(void *);
	using StepFn = int (*)(void *, const ApexSimInput *, ApexSimOutput *);
	using DestroyFn = void (*)(void *);
	AbiFn Abi;
	InfoFn Info;
	CreateFn Create;
	ResetFn ResetSim;
	StepFn Step;
	DestroyFn Destroy;
	WtSimDebugFn Debug;

	int g_pass, g_fail;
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
	bool Same(float a, float b) { return memcmp(&a, &b, sizeof(a)) == 0; }

	using Keys = std::vector<std::pair<std::string, std::string>>;
	struct Weapon
	{
		void *sim = nullptr;
		char err[160] = {};
		explicit Weapon(const Keys &keys, uint32_t errCap = 160)
		{
			std::vector<ApexSimKv> kv;
			for (const auto &k : keys)
				kv.push_back({k.first.c_str(), k.second.c_str()});
			sim = Create(kv.empty() ? nullptr : kv.data(), static_cast<uint32_t>(kv.size()), err, errCap);
		}
		~Weapon() { Destroy(sim); }
		ApexSimOutput Run(float dt, float ads, uint32_t shots, int *rc = nullptr)
		{
			ApexSimInput in{sizeof(ApexSimInput), dt, ads, shots, 0};
			ApexSimOutput out{};
			out.size = sizeof(out);
			int r = Step(sim, &in, &out);
			if (rc)
				*rc = r;
			return out;
		}
		WtSimDebug State()
		{
			WtSimDebug d{};
			d.size = sizeof(d);
			Debug(sim, &d);
			return d;
		}
	};

	// smg_charlie9_kar_zm from zm_karelia's weapon_tech.cfg, as wt keys (tools/iw8_wop_cfg.py data).
	const Keys kCharlie9 = {
	    {"wtFireTimeMs", "63"},
	    {"wtWopCurveHoldSlow", "1.2,0.9,1,0,0,0,6,6"},
	    {"wtWopCurveHoldFast", "0.6,0.7,1,0,0,0,6,6"},
	    {"wtWopCurveKick", "0.06,0.2,0,0,0,0,0,0"},
	    {"wtWopCurveSnapDecay", "0.28,0.2,0,0,0,0,0,0"},
	    {"wtWopCurveAds", "0,0.55,0,0,0.1,0.9,6,6"},
	    {"wtWopCurveAlwaysOn", "0,0,0,0,0,0,0,0"},
	    {"wtKickPct", "0,100,0.2,1.5,0.2,1.5,0.2,1.5,0.2,1.5"},
	    {"wtKick1", "0,0,0,0,40,20,30,1"},
	    {"wtKick2", "0,1,0,0,200,12,15,0.5"},
	    {"wtKick3", "1,0,0,-20,30,39,42,1"},
	    {"wtKick4", "1,0,2,-15,30,45,48,1"},
	    {"wtKick5", "1,0,3,-12,30,33,38,1"},
	    {"wtKick6", "1,0,5,-2,30,33,38,1"},
	    {"wtKick7", "1,0,8,8,30,33,38,1"},
	    {"wtKick8", "1,0,14,20,30,33,38,1"},
	    {"wtKick9", "1,1,0,180,30,29,29,1"},
	    {"wtSpringViewHip", "2200,0.06,1,10,10"},
	    {"wtSpringViewAds", "2000,0.06,6,10,10"},
	    {"wtSpringGunHip", "600,0.25,1,0.25,0.25"},
	    {"wtSpringGunAds", "1000,0.25,1,0.25,0.25"},
	    {"wtTilt", "2,2,0.1,3,-0.1,-0.1,0.1,35"},
	    {"wtWop1", "1,0,2,1,0,-0.6,-0.02,0.058,1,0,1,1,0,-1  # WEAPON PUSHBACK GUN"},
	    {"wtWop2", "0,0,0,1,0,-1,0,0,1,0,1,1,0,-1  # WEAPON PUSHBACK VIEW"},
	    {"wtWop3", "3,1,3,0.08,0.2,0.145,0.33,0.25,0.1,7,1.3,10,0.1,0  # WEAPON CONTROL GUN"},
	    {"wtWop4", "3,2,1,0.8,0.15,0.35,0.35,0.12,1,128,2,8,0,1  # WEAPON CONTROL VIEW"},
	    {"wtWop5", "1,0,3,0.015,0,-3.3,0,-1.1,0,3.3,1,1,0,-1  # WEAPON CONTROL GUN"},
	    {"wtWop6", "0,0,3,1,0,3.15,-0.5,0,0,3.3,1,1,0,-1  # WEAPON CONTROL GUN"},
	    {"wtWop7", "3,0,2,1,0.2,-0.4,0,-0.2,0.5,0,0.6,5,0,2  # WEAPON PUSHBACK GUN"},
	    {"wtWop8", "3,1,3,0.018,0.2,0.9,0.3,-1,0.4,4,0.7,4,0.5,3  # WEAPON VIOLENCE GUN"},
	    {"wtWop9", "3,1,0,0.013,0.15,0.6,0.6,0.6,0.75,8,0.5,2,1,4  # WEAPON VIOLENCE VIEW ORG"},
	    {"wtWop10", "3,1,1,0.013,0.3,0.2,0.26,0.9,0.75,0,0.4,4,1,5  # WEAPON VIOLENCE VIEW"},
	    {"wtWop11", "4,1,3,0.095,0,0.08,0.13,0.45,1,4,1,1,0,-1  # ADS SETTLE"},
	    {"wtWop12", "4,0,2,0.015,0,0.5,-0.05,-0.025,1,0,0,3,0,-1  # None"},
	};

	struct ScriptStep
	{
		float dt, ads;
		uint32_t shots;
	};
	// Hip burst of 10, settle, ADS in over 0.25 s, ADS burst of 20, settle, ADS out. Shots on the frame their time is
	// reached, one fire time apart.
	std::vector<ScriptStep> DefaultScript(float fps, float fireTime)
	{
		std::vector<ScriptStep> s;
		const float dt = 1.0f / fps;
		double t = 0;
		auto phase = [&](double len, float ads0, float ads1, int burst) {
			const double start = t;
			double next = start;
			int fired = 0;
			while (t - start < len - 1e-9)
			{
				t += dt;
				uint32_t shots = 0;
				while (fired < burst && next <= t + 1e-9)
				{
					shots++;
					fired++;
					next += fireTime;
				}
				const float u = static_cast<float>((t - start) / len);
				s.push_back({dt, ads0 + (ads1 - ads0) * (u > 1 ? 1 : u), shots});
			}
		};
		phase(0.5, 0, 0, 0);
		phase(10 * fireTime, 0, 0, 10);
		phase(1.0, 0, 0, 0);
		phase(0.25, 0, 1, 0);
		phase(0.3, 1, 1, 0);
		phase(20 * fireTime, 1, 1, 20);
		phase(1.5, 1, 1, 0);
		phase(0.2, 1, 0, 0);
		phase(0.5, 0, 0, 0);
		return s;
	}

	bool WriteTimeline(Weapon &w, const std::vector<ScriptStep> &script, const char *path)
	{
		FILE *f = fopen(path, "w");
		if (!f)
			return false;
		fprintf(f, "step,t,dt,ads,shots,kickShot,firedViewP,firedViewY,firedGunP,firedGunY,viewKickP,viewKickY,viewVelP,viewVelY,"
		           "gunKickP,gunKickY,gunVelP,gunVelY,wopViewOrgF,wopViewOrgL,wopViewOrgU,wopViewAngP,wopViewAngY,wopViewAngR,"
		           "wopGunOrgF,wopGunOrgL,wopGunOrgU,wopGunAngP,wopGunAngY,wopGunAngR,outViewAngP,outViewAngY,outViewAngR,"
		           "outViewOrgF,outViewOrgL,outViewOrgU,outGunAngP,outGunAngY,outGunAngR,outGunOrgF,outGunOrgL,outGunOrgU,"
		           "supported,note\n");
		double t = 0;
		for (size_t i = 0; i < script.size(); i++)
		{
			const ScriptStep &st = script[i];
			int rc;
			ApexSimOutput o = w.Run(st.dt, st.ads, st.shots, &rc);
			WtSimDebug d = w.State();
			t += st.dt;
			fprintf(f, "%zu,%.6f,%.9g,%.9g,%u,%d", i, t, st.dt, st.ads, st.shots, d.kickShot);
			const float *cols[] = {d.firedView, d.firedGun, d.viewKick, d.viewVel, d.gunKick, d.gunVel};
			for (const float *c : cols)
				fprintf(f, ",%.9g,%.9g", c[0], c[1]);
			const float *c3[] = {d.wopViewOrigin, d.wopViewAngles, d.wopWeaponOrigin, d.wopWeaponAngles,
			                     o.viewAngles, o.viewOrigin, o.gunAngles, o.gunOrigin};
			for (const float *c : c3)
				fprintf(f, ",%.9g,%.9g,%.9g", c[0], c[1], c[2]);
			fprintf(f, ",%u,\"%s\"\n", o.supported, rc ? "step failed" : o.note);
		}
		fclose(f);
		return true;
	}

	std::string Trim(const std::string &s)
	{
		size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
		return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
	}

	int TimelineMain(const char *keysPath, const char *outPath, const char *stepsPath)
	{
		Keys keys;
		FILE *f = fopen(keysPath, "r");
		if (!f)
		{
			printf("can't read %s\n", keysPath);
			return 2;
		}
		char line[1024];
		while (fgets(line, sizeof(line), f))
		{
			std::string s = Trim(line);
			size_t eq = s.find('=');
			if (s.empty() || s[0] == '#' || s[0] == '[' || eq == std::string::npos)
				continue;
			keys.push_back({Trim(s.substr(0, eq)), Trim(s.substr(eq + 1))});
		}
		fclose(f);
		Weapon w(keys);
		if (!w.sim)
		{
			printf("apex_sim_create failed: %s\n", w.err);
			return 3;
		}
		std::vector<ScriptStep> script;
		if (stepsPath)
		{
			FILE *sf = fopen(stepsPath, "r");
			if (!sf)
			{
				printf("can't read %s\n", stepsPath);
				return 2;
			}
			while (fgets(line, sizeof(line), sf))
			{
				ScriptStep st{};
				if (line[0] != '#' && sscanf_s(line, "%f,%f,%u", &st.dt, &st.ads, &st.shots) == 3)
					script.push_back(st);
			}
			fclose(sf);
		}
		else
		{
			float fireMs = 100;
			for (const auto &k : keys)
				if (k.first == "wtFireTimeMs")
					fireMs = static_cast<float>(atof(k.second.c_str()));
			script = DefaultScript(144.0f, fireMs / 1000.0f);
		}
		if (!WriteTimeline(w, script, outPath))
		{
			printf("can't write %s\n", outPath);
			return 2;
		}
		printf("wrote %s (%zu steps)\n", outPath, script.size());
		return 0;
	}

	// ---- the checks ------------------------------------------------------------------------------------------------------
	void TestInfo()
	{
		Check(Abi() == 1, "abi version is 1");
		ApexSimInfo info{};
		info.size = sizeof(info);
		Check(Info(&info) == 0 && info.abi == 1 && strcmp(info.id, "weapon-tech") == 0 && strstr(info.version, "-sim"),
		      "info: abi 1, id weapon-tech, a version");
		Check(info.size == sizeof(info), "info: size left as the caller set it");

		unsigned char buf[sizeof(ApexSimInfo) + 64];
		memset(buf, 0xCD, sizeof(buf));
		uint32_t sz = 8;
		memcpy(buf, &sz, 4);
		Check(Info(reinterpret_cast<ApexSimInfo *>(buf)) == 0 && reinterpret_cast<ApexSimInfo *>(buf)->abi == 1, "info: 8-byte struct gets the abi");
		bool untouched = true;
		for (size_t i = 8; i < sizeof(buf); i++)
			untouched &= buf[i] == 0xCD;
		Check(untouched, "info: nothing written past an 8-byte struct");

		memset(buf, 0xCD, sizeof(buf));
		sz = static_cast<uint32_t>(offsetof(ApexSimInfo, id) + 5);
		memcpy(buf, &sz, 4);
		Info(reinterpret_cast<ApexSimInfo *>(buf));
		untouched = true;
		for (size_t i = sz; i < sizeof(buf); i++)
			untouched &= buf[i] == 0xCD;
		Check(untouched && memcmp(buf + offsetof(ApexSimInfo, id), "weap", 4) == 0 && buf[sz - 1] == 0,
		      "info: an id cut by the size is cut and terminated, nothing past it");

		memset(buf, 0xCD, sizeof(buf));
		sz = sizeof(buf);
		memcpy(buf, &sz, 4);
		Info(reinterpret_cast<ApexSimInfo *>(buf));
		untouched = true;
		for (size_t i = sizeof(ApexSimInfo); i < sizeof(buf); i++)
			untouched &= buf[i] == 0xCD;
		Check(untouched, "info: a larger caller struct keeps its unknown tail");
		sz = 4;
		memcpy(buf, &sz, 4);
		Check(Info(reinterpret_cast<ApexSimInfo *>(buf)) != 0 && Info(nullptr) != 0, "info: too small or NULL fails");
	}

	void TestCreateFailures()
	{
		char err[160];
		Check(!Create(nullptr, 0, err, sizeof(err)) && strstr(err, "Nothing to preview: this weapon has no weapon tech settings"), "create: no keys");
		Check(!Create(nullptr, 3, err, sizeof(err)) && strstr(err, "no keys were passed"), "create: NULL kv with a count");
		{
			Weapon w({{"wtFireTimeMs", "80"}, {"wtSwayAdv", "1"}});
			Check(!w.sim && strstr(w.err, "Nothing to preview yet: add a Kick row and a View or Gun spring"), "create: no recoil keys");
		}
		{
			Weapon w({{"wtRecoil", "0"}, {"wtKick1", "0,0,0,0,0,10,10,1"}, {"wtSpringViewHip", "2000,0.1,1,10,10"}});
			Check(!w.sim && strstr(w.err, "Recoil settings is off for this weapon"), "create: wtRecoil off");
		}
		{
			Weapon w({{"wtKick1", "0,0,0,0,0,10,10,1"}});
			Check(!w.sim && strstr(w.err, "Set a View or Gun spring to see the kick: without one the game's own recovery takes it") == w.err,
			      "create: kick sets without springs or patterns");
		}
		{
			Weapon w({{"wtKick1", "zero"}, {"wtSpringViewHip", "fast"}});
			Check(!w.sim && strstr(w.err, "could be read"), "create: nothing readable");
		}
		{
			Weapon w({{"wtFireTimeMs", "80"}}, 8);
			Check(!w.sim && strlen(w.err) == 7, "create: message cut to errCap and terminated");
		}
		Check(!Create(nullptr, 0, nullptr, 0), "create: NULL err is fine");
		{
			Weapon w({{"wtSource", "smg_other_zm"}, {"wtKick1", ""}, {"wtFireTimeMs", "80"}});
			Check(!w.sim && strstr(w.err, "The recoil comes from smg_other_zm (Recoil from), which the preview doesn't follow"),
			      "create: wtSource and empty values are not keys of their own; the note names the weapon");
		}
	}

	// A weapon made of one-strength kick sets (dev 0, sMin = sMax) so each shot's velocity names its set.
	Keys SelectionWeapon()
	{
		return {{"wtFireTimeMs", "100"},
		        {"wtSpringViewHip", "2000,0.1,1,10,10"},
		        {"wtSpringViewAds", "2000,0.1,1,10,10"},
		        {"wtKick1", "1,0,0,0,0,10,10,1"},
		        {"wtKick2", "1,0,2,0,0,20,20,1"},
		        {"wtKick3", "1,0,4,0,0,30,30,1"},
		        {"wtKick4", "1,0,4,0,0,40,40,1"},
		        {"wtKick5", "0,0,0,0,0,5,5,1"}};
	}

	void TestSelection()
	{
		Weapon w(SelectionWeapon());
		Check(w.sim != nullptr, "selection weapon created");
		const float want[] = {-10, -20, -20, -40, -40, -40};
		bool ok = true;
		for (int i = 0; i < 6; i++)
		{
			w.Run(0.05f, 1.0f, 1);
			WtSimDebug d = w.State();
			ok &= d.kickShot == i + 1 && Same(d.firedView[0], want[i] * cosf(0.0f) * 1.0f);
		}
		Check(ok, "ADS sets: the highest bullet <= shot, a tie goes to the later row");
		w.Run(0.5f, 0.0f, 0);
		w.Run(0.05f, 0.00005f, 1);
		Check(Same(w.State().firedView[0], -5.0f) && w.State().kickShot == 1, "ads 0.00005: hip set, new burst");
		w.Run(0.5f, 0.0f, 0);
		w.Run(0.05f, 0.0001f, 1);
		Check(Same(w.State().firedView[0], -10.0f), "ads 0.0001 (bg_viewAndGunKickAdsFrac): ADS set");

		// kick percent: start until startBullets, end from endBullets, full between (a step, not a ramp)
		Weapon p({{"wtFireTimeMs", "100"}, {"wtSpringViewAds", "2000,0.1,1,10,10"}, {"wtSpringViewHip", "2000,0.1,1,10,10"},
		          {"wtKickPct", "2,4,0.1,0.2,0.3,0.4,0.5,0.6,0.7,0.8"}, {"wtKick1", "1,0,0,0,0,10,10,1"}});
		const float pct[] = {0.7f, 1.0f, 1.0f, 0.8f, 0.8f};
		ok = true;
		for (int i = 0; i < 5; i++)
		{
			p.Run(0.05f, 1.0f, 1);
			ok &= Same(p.State().firedView[0], -10.0f * cosf(0.0f) * pct[i]);
		}
		Check(ok, "kick percent: ADS view start 0.7 for shot 1, 1.0 for 2-3, end 0.8 from shot 4");

		// several shots in one step: the last one's velocity, each counted
		Weapon m(SelectionWeapon());
		m.Run(0.05f, 1.0f, 3);
		Check(m.State().kickShot == 3 && Same(m.State().firedView[0], -20.0f), "3 shots in one step: shot 3's set");
	}

	void TestBurstReset()
	{
		Weapon w(SelectionWeapon());  // fire time 100 ms: a new burst after 1.5 * 0.1 + 0.05 = 0.2 s
		w.Run(0.05f, 1.0f, 1);
		w.Run(0.19f, 1.0f, 1);
		Check(w.State().kickShot == 2, "0.19 s after a shot: same burst");
		w.Run(0.21f, 1.0f, 1);
		Check(w.State().kickShot == 1, "0.21 s after a shot: a new burst (shot 1)");
		w.Run(0.1f, 1.0f, 1);
		w.Run(0.1f, 1.0f, 1);
		Check(w.State().kickShot == 3, "shots every fire time keep counting");
		ApexSimOutput o = w.Run(0.01f, 0.0f, 0);
		(void)o;
		ResetSim(w.sim);
		w.Run(0.05f, 1.0f, 1);
		Check(w.State().kickShot == 1, "reset starts a fresh burst");
	}

	// The DLL's shot velocities against bo3_wop.h's WopShotKick / WopRand called here on a weapon parsed by ParseWop.
	void TestLcg()
	{
		g_wopCount = 0;
		for (const auto &k : kCharlie9)
		{
			std::string v = "ref," + k.second;
			if (k.first.rfind("wtKick", 0) == 0 && k.first != "wtKickPct")
				ParseWop("wop_kick", v.c_str());
			else if (k.first == "wtKickPct")
				ParseWop("wop_kickpct", v.c_str());
		}
		WopWeapon *ref = FindWop("ref", false);
		Check(ref && ref->kickCount == 9 && ref->kickSeed == 0x1234567, "reference weapon parsed by ParseWop");
		if (!ref)
			return;
		uint32_t seed = 0x1234567;
		uint32_t r1 = WopRand(seed);
		Check(r1 == ((0x1234567u * 0x343FDu + 0x269EC3u) >> 17), "WopRand is the IW8 LCG (seed 0x1234567)");

		Weapon w(kCharlie9);
		Check(w.sim != nullptr, "charlie9 created");
		bool ok = true;
		for (int i = 0; i < 30 && w.sim; i++)
		{
			const float ads = i < 12 ? 0.0f : 1.0f;  // 12 hip shots, then a new burst at ADS
			const float dt = i == 12 ? 0.5f : 0.063f;
			w.Run(dt, ads, 1);
			WtSimDebug d = w.State();
			const int shot = i < 12 ? i + 1 : i - 11;
			float vp, vy, gp, gy;
			const bool v = WopShotKick(*ref, ads >= 0.0001f, false, shot, vp, vy);
			const bool g = WopShotKick(*ref, ads >= 0.0001f, true, shot, gp, gy);
			ok &= v && g && d.kickShot == shot && Same(d.firedView[0], vp) && Same(d.firedView[1], vy) &&
			      Same(d.firedGun[0], gp) && Same(d.firedGun[1], gy) && d.kickSeed == ref->kickSeed;
		}
		Check(ok, "30 shots (hip, then ADS): velocities and LCG state bit-equal to WopShotKick called directly");
		ResetSim(w.sim);
		w.Run(0.063f, 0.0f, 1);
		ref->kickSeed = 0x1234567;
		float vp, vy;
		WopShotKick(*ref, false, false, 1, vp, vy);
		Check(Same(w.State().firedView[0], vp) && Same(w.State().firedView[1], vy), "reset restarts the LCG at 0x1234567");
		g_wopCount = 0;
	}

	// Springs against Iw8KickFire / Iw8KickAdvance(Gun) run here with the same frames.
	void TestSprings()
	{
		Keys k = {{"wtFireTimeMs", "100"},
		          {"wtSpringViewHip", "2000,0.1,1,10,10"},
		          {"wtSpringViewAds", "300,0.5,4,10,10"},
		          {"wtSpringGunHip", "600,0.25,1,5,5"},
		          {"wtSpringGunAds", "1000,0.5,2,5,5"},
		          {"wtKick1", "0,0,0,0,0,50,50,1"},
		          {"wtKick2", "1,0,0,25,0,50,50,1"},
		          {"wtKick3", "0,1,0,30,0,80,80,1"},
		          {"wtKick4", "1,1,0,30,0,80,80,1"}};
		for (float ads : {0.0f, 0.25f, 0.4f, 0.6f, 1.0f})
		{
			Weapon w(k);
			Iw8KickParams view[2], gunP[2];
			view[0] = {10, 10, 2000, 0.1f, 1};
			view[1] = {10, 10, 300, 0.5f, 4};
			gunP[0] = {5, 5, 600, 0.25f, 1};
			gunP[1] = {5, 5, 1000, 0.5f, 2};
			Iw8KickState vs, gs;
			double now = 100.0, last = 100.0;
			bool same = true, up = false, back = false;
			for (int i = 0; i < 400; i++)
			{
				const float dt = i % 3 == 0 ? 1.0f / 60 : 1.0f / 144;  // uneven frames, as a game's are
				const bool shot = i == 0;
				w.Run(dt, ads, shot ? 1 : 0);
				WtSimDebug d = w.State();
				now += dt;
				if (shot)
				{
					Iw8KickFire(vs, d.firedView[0], d.firedView[1]);
					Iw8KickFire(gs, d.firedGun[0], d.firedGun[1]);
				}
				float frame = static_cast<float>(now - last);
				last = now;
				Iw8KickAdvance(vs, view[ads > 0.5f ? 1 : 0], frame * 1000.0f);
				Iw8KickParams g = gunP[0];
				auto lerp = [ads](float x, float y) { return x + (y - x) * ads; };
				g.accel = lerp(gunP[0].accel, gunP[1].accel);
				g.returnAccelScale = lerp(gunP[0].returnAccelScale, gunP[1].returnAccelScale);
				g.returnSpeedCurveScale = lerp(gunP[0].returnSpeedCurveScale, gunP[1].returnSpeedCurveScale);
				Iw8KickAdvanceGun(gs, g, frame);
				same &= Same(d.viewKick[0], vs.angles[0]) && Same(d.viewKick[1], vs.angles[1]) && Same(d.gunKick[0], gs.angles[0]) &&
				        Same(d.gunKick[1], gs.angles[1]);
				up |= d.viewKick[0] < -0.1f;
				back = d.viewKick[0] == 0 && d.viewKick[1] == 0 && d.gunKick[0] == 0 && d.gunKick[1] == 0;
			}
			char what[160];
			snprintf(what, sizeof(what), "ads %.2f: springs bit-equal to Iw8KickAdvance / AdvanceGun with %s view params, gun lerped", ads,
			         ads > 0.5f ? "ADS" : "hip");
			Check(same, what);
			snprintf(what, sizeof(what), "ads %.2f: a dir 0 kick goes up (negative pitch) and the springs come back to exactly 0", ads);
			Check(up && back, what);
		}
		// output = spring angles while there are no patterns and no tilt: the gun's of this step, the view's of the step
		// before (the camera shows the previous frame's kickAngles in game)
		Weapon w(k);
		ApexSimOutput o = w.Run(1.0f / 120, 0.0f, 1);
		WtSimDebug d0 = w.State();
		Check(o.viewAngles[0] == 0 && o.viewAngles[1] == 0 && d0.viewKick[0] < 0, "the shot's own step still shows the view at rest");
		o = w.Run(1.0f / 120, 0.0f, 0);
		WtSimDebug d = w.State();
		Check(Same(o.viewAngles[0], d0.viewKick[0]) && Same(o.viewAngles[1], d0.viewKick[1]) && o.viewAngles[2] == 0 &&
		          Same(o.gunAngles[0], d.gunKick[0]) && Same(o.gunAngles[1], d.gunKick[1]) && o.viewAngles[0] < 0,
		      "view angles are the previous step's spring angles, gun angles this step's");
		Check(o.supported == (APEX_SIM_VIEW_ANGLES | APEX_SIM_VIEW_ORIGIN | APEX_SIM_GUN_ANGLES | APEX_SIM_GUN_ORIGIN) && !o.note[0],
		      "all four outputs supported, no note");
	}

	void TestTilt()
	{
		Weapon w({{"wtFireTimeMs", "100"},
		          {"wtSpringGunHip", "600,0.25,1,5,5"},
		          {"wtSpringGunAds", "600,0.25,1,5,5"},
		          {"wtKick1", "0,1,0,30,0,100,100,1"},
		          {"wtTilt", "2,1,0.5,3,2,1,0.5,3"}});
		w.Run(1.0f / 120, 0.0f, 1);
		ApexSimOutput o = w.Run(1.0f / 120, 0.0f, 0);
		const float *k = w.State().gunKick;
		float tilt[3] = {2 * k[0], 1 * k[1], 0.5f * k[1]}, axis[3][3];
		WopAnglesToAxis(tilt, axis);
		const float ang[3] = {0.0f + k[0] + tilt[0], 0.0f + k[1] + tilt[1], 0.0f + tilt[2]};
		const float org[3] = {0.0f + 3 * (1.0f - axis[0][0]), 0.0f + 3 * (0.0f - axis[0][1]), 0.0f + 3 * (0.0f - axis[0][2])};
		bool ok = k[0] != 0 && k[1] != 0;
		for (int i = 0; i < 3; i++)
			ok &= Same(o.gunAngles[i], ang[i]) && Same(o.gunOrigin[i], org[i]);
		Check(ok, "tilt: pitch*P, yaw*Y, roll = yaw*R about a pivot 3 forward (GunHookWork)");
		Check(!(o.supported & APEX_SIM_VIEW_ANGLES) && strstr(o.note, "Set a View spring to see the view kick: the game's own recovery isn't simulated") == o.note,
		      "gun spring only: view angles unsupported, the note says why");
	}

	void TestCamShake()
	{
		Keys base = {{"wtSpringViewHip", "2000,0.1,1,10,10"},
		             {"wtSpringViewAds", "2000,0.1,1,10,10"},
		             {"wtKick1", "0,0,0,0,0,10,10,1"},
		             {"wtKick2", "1,0,0,0,0,10,10,1"},
		             {"wtWopCurveAlwaysOn", "0,0,0,0,0,0,0,0"},
		             {"wtWop1", "5,0,1,0,0,1,2,3,1,0,1,1,0,-1"},
		             {"wtWop2", "5,0,0,0,0,1,2,3,1,0,1,1,0,-1"}};
		{
			Weapon w(base);
			ApexSimOutput o = w.Run(0.01f, 0.0f, 0);
			Check(o.viewAngles[0] == 1 && o.viewAngles[1] == 2 && o.viewAngles[2] == 3 && o.viewOrigin[0] == 1 &&
			          o.viewOrigin[1] == 2 && o.viewOrigin[2] == 3,
			      "cam_shake unset: patterns at 1,1,1");
		}
		Keys k = base;
		k.push_back({"wtCamShakeAngles", "0.5"});
		k.push_back({"wtCamShakeRoll", "0.25"});
		k.push_back({"wtCamShakeOrigin", "2"});
		{
			Weapon w(k);
			ApexSimOutput o = w.Run(0.01f, 1.0f, 0);
			Check(o.viewAngles[0] == 0.5f && o.viewAngles[1] == 1.0f && o.viewAngles[2] == 0.75f && o.viewOrigin[0] == 2 &&
			          o.viewOrigin[1] == 4 && o.viewOrigin[2] == 6,
			      "cam_shake 0.5 / 0.25 / 2 scale pitch-yaw / roll / origin");
		}
		k.push_back({"wtCamShakePitchUp", "1"});
		{
			Weapon w(k);
			ApexSimOutput o = w.Run(0.01f, 0.0f, 0);
			Check(o.viewAngles[0] == -0.5f, "cam_shake pitchUp: the shake's pitch only goes up");
		}
	}

	void TestUnsupported()
	{
		{
			Weapon w({{"wtWopCurveAlwaysOn", "0,0,0,0,0,0,0,0"}, {"wtWop1", "5,0,1,0,0,1,2,3,1,0,1,1,0,-1"},
			          {"wtWop2", "5,0,3,0,0,1,2,3,1,0,1,1,0,-1"}});
			ApexSimOutput o = w.Run(0.01f, 0.0f, 0);
			Check(w.sim && o.supported == (APEX_SIM_VIEW_ORIGIN | APEX_SIM_GUN_ORIGIN), "patterns only: origins supported, angles not");
			Check(strstr(o.note, "Add Kick rows and springs to see the kick: the game's own kick isn't simulated") == o.note, "patterns only: the note");
			Check(o.viewAngles[0] == 0 && o.viewAngles[1] == 0 && o.gunAngles[0] == 0, "unsupported outputs are 0, not half the motion");
		}
		{
			Weapon w({{"wtSpringViewAds", "2000,0.1,1,10,10"}, {"wtSpringViewHip", "2000,0.1,1,10,10"}, {"wtKick1", "1,0,3,0,0,10,10,1"}});
			ApexSimOutput o = w.Run(0.01f, 1.0f, 0);
			Check(!(o.supported & APEX_SIM_VIEW_ANGLES) && strstr(o.note, "Add an ADS view Kick row from shot 1 to see the view kick"), "ADS sets only from shot 3: unsupported");
			o = w.Run(0.01f, 0.0f, 0);
			Check(!(o.supported & APEX_SIM_VIEW_ANGLES) && strstr(o.note, "Add a Hip view Kick row from shot 1 to see the view kick"), "no hip set: unsupported at the hip");
		}
		{
			Keys k = kCharlie9;
			k.push_back({"wtKick10", "1,0,abc"});
			k.push_back({"wtKickMaintain", "0.5"});
			Weapon w(k);
			ApexSimOutput o = w.Run(0.01f, 0.0f, 0);
			Check(w.sim && strstr(o.note, "Kick row 10 can't be read: skipped, as in game"), "a bad row is skipped and named");
			Check(strstr(o.note, "Noise varies per burst in game, not here") && strstr(o.note, "Kick return: aim kept isn't shown"), "noise and kick-return notes");
			Check(strlen(o.note) < sizeof(o.note), "the note fits");
			printf("  note: %s\n", o.note);
		}
	}

	// Notes and create errors speak the Apex form's words (kit/apex/extension.json): labels, never wt* keys or "BO3".
	void TestFormWords()
	{
		std::vector<std::string> said;
		auto note = [&](const Keys &k, float ads) {
			Weapon w(k);
			if (!w.sim)
			{
				said.push_back(w.err);
				return std::string(w.err);
			}
			ApexSimOutput o = w.Run(0.01f, ads, 0);
			said.push_back(o.note);
			return std::string(o.note);
		};
		const Keys patterns = {{"wtWopCurveAlwaysOn", "0,0,0,0,0,0,0,0"}, {"wtWop1", "5,0,1,0,0,1,2,3,1,0,1,1,0,-1"}};
		Keys k = patterns;
		k.push_back({"wtKick1", "0,0,0,0,0,10,10,1"});
		Check(note(k, 0) == "Set a View and a Gun spring to see the kick: the game's own recovery isn't simulated",
		      "kick rows and patterns, no spring: set both springs");
		k.push_back({"wtSpringViewHip", "2000,0.1,1,10,10"});
		Check(note(k, 0) == "Set a Gun spring to see the gun kick: the game's own recovery isn't simulated",
		      "a view spring only: set a gun spring");
		k.push_back({"wtSpringGunHip", "600,0.25,1,5,5"});
		Check(note(k, 0) == "Add a Hip gun Kick row from shot 1 to see the gun kick",
		      "both springs, a hip view row only: add a Hip gun row (Applies to's words)");
		Check(note(k, 1) == "Add an ADS view Kick row from shot 1 to see the view kick; "
		                    "Add an ADS gun Kick row from shot 1 to see the gun kick",
		      "in ADS: add ADS view and ADS gun rows");
		{
			Keys bad = k;
			bad.push_back({"wtSpringViewAds", "fast"});
			Check(note(bad, 0).find("View spring (ADS) can't be read: skipped, as in game") != std::string::npos,
			      "a bad spring is named by its label");
			Keys badRow = k;
			badRow.push_back({"wtWop2", "5,0"});
			badRow.push_back({"wtWop3", "x"});
			Check(note(badRow, 0).find("Patterns row 2 and others can't be read: skipped, as in game") != std::string::npos,
			      "bad pattern rows are named by table and row");
		}
		Check(note(patterns, 0) == "Add Kick rows and springs to see the kick: the game's own kick isn't simulated",
		      "patterns only: add kick rows and springs");
		note({{"wtSource", "smg_other_zm"}}, 0);
		note({{"wtRecoil", "off"}, {"wtKick1", "0,0,0,0,0,10,10,1"}}, 0);
		note({{"wtKick1", "zero"}}, 0);
		note({{"wtFireTimeMs", "80"}}, 0);
		note({}, 0);
		Keys all = kCharlie9;
		all.push_back({"wtKick10", "1,0,abc"});
		all.push_back({"wtKickMaintain", "0.5"});
		note(all, 0);
		Keys hipRows;  // charlie9 in ADS with its hip rows only: two row notes and the noise note, all of them whole
		for (const auto &kv : kCharlie9)
			if (kv.first.rfind("wtKick", 0) != 0 || kv.first == "wtKickPct" || kv.second[0] == '0')
				hipRows.push_back(kv);
		Check(note(hipRows, 1) == "Add an ADS view Kick row from shot 1 to see the view kick; Add an ADS gun Kick row from shot 1 "
		                          "to see the gun kick; Noise varies per burst in game, not here",
		      "three notes fit the note whole");
		bool plain = true;
		for (const std::string &s : said)
		{
			for (size_t i = 0; i + 2 < s.size(); i++)
				plain &= !(s[i] == 'w' && s[i + 1] == 't' && isupper(static_cast<unsigned char>(s[i + 2])));
			plain &= s.find("BO3") == std::string::npos && s.size() < 159 && (s.empty() || isupper(static_cast<unsigned char>(s[0])));
		}
		Check(plain, "no note or create error names a wt* key or BO3, none is cut at 160 bytes, each starts as a sentence");
	}

	// MW4's .50 GS: its slow hold pulls the hip gun back 10 in when held, but lets go 110 ms after a shot (relDelayMs),
	// well inside the 360 ms fire time, so one shot goes only a little of the way. A plain ramp stands in for its curves.
	void TestHoldRelease()
	{
		auto deepest = [](const char *delay) {
			std::string hold = std::string("2,1.2,1,0,0,0,0,8,2,1,") + delay + ",-,-,1,1,1,0,1";
			const Keys keys = {
			    {"wtFireTimeMs", "360"},
			    {"wtWopCurveHoldSlow", hold.c_str()},
			    {"wtWop1", "0,0,2,0.8,0.15,-10,0,0,1,1,2,8,0,-1"},
			    {"wtKick1", "0,0,0,0,40,20,30,1"},
			    {"wtSpringViewHip", "2200,0.06,1,10,10"},
			};
			Weapon w(keys);
			float most = 0;
			for (int i = 0; w.sim && i < 100; i++)
			{
				w.Run(0.01f, 0, i == 0 ? 1 : 0);
				const float f = w.State().wopWeaponOrigin[0];
				most = f < most ? f : most;
			}
			return most;
		};
		const float delayed = deepest("110"), held = deepest("-1000");
		char what[128];
		snprintf(what, sizeof(what), "hold: a release delay lets go inside the fire time (%.2f in; %.2f in without one)", delayed, held);
		Check(delayed < 0 && held < 2.5f * delayed, what);
	}

	void TestSizes()
	{
		Weapon w({{"wtWopCurveAlwaysOn", "0,0,0,0,0,0,0,0"}, {"wtWop1", "5,0,0,0,0,1,2,3,1,0,1,1,0,-1"}});
		ApexSimOutput full = w.Run(0.01f, 0, 0);
		unsigned char buf[sizeof(ApexSimOutput) + 64];
		auto stepInto = [&](uint32_t size) {
			memset(buf, 0xCD, sizeof(buf));
			memcpy(buf, &size, 4);
			ResetSim(w.sim);
			ApexSimInput in{sizeof(in), 0.01f, 0, 0, 0};
			return Step(w.sim, &in, reinterpret_cast<ApexSimOutput *>(buf));
		};
		auto untouchedFrom = [&](size_t from) {
			for (size_t i = from; i < sizeof(buf); i++)
				if (buf[i] != 0xCD)
					return false;
			return true;
		};
		uint32_t sz = sizeof(buf);
		Check(stepInto(sz) == 0 && untouchedFrom(sizeof(ApexSimOutput)) && memcmp(buf, &sz, 4) == 0 &&
		          memcmp(buf + 4, reinterpret_cast<const char *>(&full) + 4, sizeof(full) - 4) == 0,
		      "output: larger caller struct: v1 fields written, its tail and size untouched");
		sz = static_cast<uint32_t>(offsetof(ApexSimOutput, note) + 10);
		Check(stepInto(sz) == 0 && untouchedFrom(sz) && buf[sz - 1] == 0 &&
		          memcmp(buf + offsetof(ApexSimOutput, note), full.note, 9) == 0,
		      "output: a note cut by the size is cut and terminated, nothing past it");
		sz = static_cast<uint32_t>(offsetof(ApexSimOutput, viewAngles));
		Check(stepInto(sz) == 0 && untouchedFrom(sz) && reinterpret_cast<ApexSimOutput *>(buf)->supported == full.supported,
		      "output: an 8-byte struct gets `supported` only");
		sz = 4;
		Check(stepInto(sz) != 0 && untouchedFrom(4), "output: a 4-byte struct fails, nothing written");

		Weapon s(SelectionWeapon());
		ApexSimInput in{static_cast<uint32_t>(offsetof(ApexSimInput, shots)), 0.05f, 1.0f, 5, 0};
		ApexSimOutput out{};
		out.size = sizeof(out);
		Check(Step(s.sim, &in, &out) == 0 && s.State().kickShot == 0, "input: a struct without `shots` fires nothing");
		in.size = 4;
		Check(Step(s.sim, &in, &out) != 0 && out.note[0], "input: a struct without dt fails with a note");
		struct
		{
			ApexSimInput in;
			uint32_t future[4];
		} big = {{sizeof(big), 0.05f, 1.0f, 1, 0}, {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF}};
		Check(Step(s.sim, &big.in, &out) == 0 && s.State().kickShot == 1, "input: a larger caller struct's tail is ignored");
		ApexSimInput bad[] = {{sizeof(ApexSimInput), 0.0f, 0, 0, 0}, {sizeof(ApexSimInput), -1.0f, 0, 0, 0},
		                      {sizeof(ApexSimInput), NAN, 0, 0, 0}, {sizeof(ApexSimInput), 0.01f, NAN, 0, 0}};
		bool ok = true;
		for (const ApexSimInput &b : bad)
		{
			out.note[0] = 0;
			ok &= Step(s.sim, &b, &out) != 0 && out.note[0];
		}
		Check(ok, "input: dt <= 0, NaN dt or NaN ads fail with a note");
		ApexSimInput good{sizeof(good), 0.01f, 0, 0, 0};
		Check(Step(nullptr, &good, &out) != 0 && out.note[0] && Step(s.sim, &good, nullptr) != 0, "step: NULL sim or out fails");
		ResetSim(nullptr);
		Destroy(nullptr);
		Check(true, "reset / destroy NULL are no-ops");
	}

	void TestDeterminism()
	{
		Weapon w(kCharlie9);
		std::vector<ScriptStep> script = DefaultScript(144.0f, 0.063f);
		std::vector<ApexSimOutput> a, b;
		for (const ScriptStep &s : script)
			a.push_back(w.Run(s.dt, s.ads, s.shots));
		ResetSim(w.sim);
		for (const ScriptStep &s : script)
			b.push_back(w.Run(s.dt, s.ads, s.shots));
		Weapon w2(kCharlie9);
		bool same = true, sameNew = true, moved = false;
		for (size_t i = 0; i < script.size(); i++)
		{
			same &= memcmp(&a[i], &b[i], sizeof(a[i])) == 0;
			ApexSimOutput c = w2.Run(script[i].dt, script[i].ads, script[i].shots);
			sameNew &= memcmp(&a[i], &c, sizeof(c)) == 0;
			moved |= a[i].viewAngles[0] != 0 && a[i].gunOrigin[0] != 0 && a[i].viewOrigin[0] != 0;
		}
		char what[96];
		snprintf(what, sizeof(what), "the same script after reset: identical bits (%zu steps)", script.size());
		Check(same, what);
		Check(sameNew, "a second simulation of the same weapon: identical bits");
		Check(moved, "the script moves the view, the view origin and the gun");
	}
}

int main(int argc, char **argv)
{
	if (argc < 2)
	{
		printf("usage: weapon_tech_sim_test <weapon_tech_sim.dll> [--out <dir>] | [--timeline <keys> <out.csv> [<steps>]]\n");
		return 2;
	}
	HMODULE dll = LoadLibraryA(argv[1]);
	if (!dll)
	{
		printf("can't load %s (error %lu)\n", argv[1], GetLastError());
		return 2;
	}
	Abi = reinterpret_cast<AbiFn>(GetProcAddress(dll, "apex_sim_abi_version"));
	Info = reinterpret_cast<InfoFn>(GetProcAddress(dll, "apex_sim_info"));
	Create = reinterpret_cast<CreateFn>(GetProcAddress(dll, "apex_sim_create"));
	ResetSim = reinterpret_cast<ResetFn>(GetProcAddress(dll, "apex_sim_reset"));
	Step = reinterpret_cast<StepFn>(GetProcAddress(dll, "apex_sim_step"));
	Destroy = reinterpret_cast<DestroyFn>(GetProcAddress(dll, "apex_sim_destroy"));
	Debug = reinterpret_cast<WtSimDebugFn>(GetProcAddress(dll, "weapon_tech_sim_debug"));
	if (!Abi || !Info || !Create || !ResetSim || !Step || !Destroy || !Debug)
	{
		printf("%s doesn't export the whole interface\n", argv[1]);
		return 2;
	}
	if (argc >= 5 && strcmp(argv[2], "--timeline") == 0)
		return TimelineMain(argv[3], argv[4], argc > 5 ? argv[5] : nullptr);

	TestInfo();
	TestCreateFailures();
	TestSelection();
	TestBurstReset();
	TestLcg();
	TestSprings();
	TestTilt();
	TestCamShake();
	TestUnsupported();
	TestFormWords();
	TestSizes();
	TestHoldRelease();
	TestDeterminism();
	printf("%d passed, %d failed\n", g_pass, g_fail);

	const char *dir = argc >= 4 && strcmp(argv[2], "--out") == 0 ? argv[3] : ".";
	char path[MAX_PATH];
	snprintf(path, sizeof(path), "%s\\timeline_charlie9.csv", dir);
	Weapon w(kCharlie9);
	if (w.sim && WriteTimeline(w, DefaultScript(144.0f, 0.063f), path))
		printf("timeline: %s\n", path);
	return g_fail ? 1 : 0;
}
