// IW8 (MW2019) weapon offset patterns ("WOP"), evaluated per frame for BO3 weapons.
// Ported from the decompiled IW8 bg_weapon_offsets.cpp (OpenIW8): WeaponOffsetPattern::Update,
// CalculatePatternWeight, WeaponOffsetCurve::GetCurrentCurveFraction / CalculateBlendCurrentFractionDelta /
// GetCurrentFullAutoScale. Research notes: %TEMP%\iw8rec\REPORT_recoil.md.
//
// Each pattern = shape (keyframe 1,1,1 / noisy sine / random spline / sine) * magnitude * strength, where
// strength = curve fraction * lerp(hipScale, 1, ads). Curves: hold-fire slow/fast (retargetable eased blend
// while firing), kick / snap-decay (per shot, scaled by a full-auto ramp), ADS-in transient, always on.
// Outputs, summed per target: view origin, view angles, weapon origin, weapon angles (IW axes: origin
// forward/left/up... as authored; angles pitch/yaw/roll in degrees). Weapon angle patterns with a
// rotationOffset pivot about a point that far forward, which adds P - R*P to the weapon origin.
//
// Config (bo3_additive.cfg; generate with iw8_wop_cfg.py from an IW8 weapon def dump):
//   wop_curve_asset=<hash16>,<x0>,<y0>,<type>[,<c3>,<c2>,<c1>,<c0>];...
//   wop_pat_table=<hash16>,<tenX>,<nValsX>,<valX_0>,...,<timeX_n>|<tenY>,<nValsY>,<valY_0>,...,<timeY_n>
//   wop_weapon=<weapon>,<fire time ms>
//   wop_curve=<weapon>,<curve 0-5|7>,<blend>,<decay>,<shotDecayFireTimeFrac>,<hold>,<adsBegin>,<adsEnd>,<interpIn>,<interpOut>[,<blendInMin>,<blendOutMin>,<relDelayMs>,<cInHash>,<cOutHash>[,<sdStart>,<sdEnd>,<sdBullets>,<sdDecaySec>,<sdEase>]]
//   wop=<weapon>,<curve>,<pattern>,<target>,<frequency>,<blendTime>,<mx>,<my>,<mz>,<hipScale>,<rotationOffset>,
//       <fullAutoScale>,<fullAutoBullets>,<fullAutoDecay>,<kickOrSnapDecayIndex>[,<curveHash>[,<px>,<py>,<pz>[,<hx>,<hy>,<hz>[,<apx>,<apy>,<apz>,<hpw>,<apw>[,<faStart>,<durStart>,<durEnd>,<durBullets>,<durDecay>,<fadeTime>,<fadeEase>[,<hipY2R>,<adsY2R>[,<wHip>,<wAds>,<hipYToRoll>,<adsYToRoll>[,<patTableHash>]]]]]]]]
//   wop_fade=<0|1>                                       (MW4 attack-ease ramp ep+0x24 / ep+0x12B; default 0)
//   wop_switch_decay_ms=<0..500>                         (smooth carry-over settle on weapon switch; default 200)
//   wop_gunkick_scale=<weapon>,<hipScale>,<adsScale>     (MW4 slot 8 gunKick hip->ADS scale; default 1,1)
//   wop_gunkick_pivot=<weapon>,<hpx>,<hpy>,<hpz>,<apx>,<apy>,<apz>,<hpw>,<apw>
//   wop_kick_mode=<weapon>,<0|1>                         (1 = MW4 newReturnMath, tun+0x4BC9 / 30055191: +0x4F58)
//   wop_kick_spring=<weapon>,<gun 0|1>,<k>,<c>,<wHip>,<wAds>,<fireScale>,<fireMs>,<snapFrac>,<resetOnFire 0|1>
//   wop_alias=<weapon>,<source weapon>[,<fire time ms>]   (a PaP or other variant: a copy of an earlier block)
//   wop_kickreturn=<weapon>,<0|1>[,<viewKickMaintainFraction>[,<disableInputDrivenViewReturnDampening 0|1>]]
//       (IW8 view-kick return, needs the global wop_kickreturn=1; put it before the weapon's wop_alias lines)
#pragma once
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "bo3_iw8kick.h"

namespace
{
	enum WopCurveId { WOBC_HOLD_SLOW = 0, WOBC_HOLD_FAST = 1, WOBC_KICK = 2, WOBC_SNAP_DECAY = 3, WOBC_ADS = 4, WOBC_ALWAYS_ON = 5, WOBC_CURVE_ASSET = 6, WOBC_HOLD_3 = 7 };
	enum WopPatternId { WOP_KEYFRAME, WOP_NOISY_SINE, WOP_RANDOM_SQUARE, WOP_SINE, WOP_CURVE_TABLE };
	enum WopTarget { WOTT_VIEW_ORIGIN, WOTT_VIEW_ANGLES, WOTT_WEAPON_ORIGIN, WOTT_WEAPON_ANGLES };

	constexpr int kMaxWopCurveAssets = 256;
	constexpr int kMaxWopCurveKnots = 16;
	constexpr int kMaxWopPatTables = 32;
	constexpr int kMaxWopCurve1DVals = 64;
	constexpr int kMaxWopFullAutoSlots = 32;
	bool g_wopFadeEnabled = false;  // wop_fade=<0|1>: MW4 attack-ease ramp (ep+0x24, ep+0x12B; dvar default 0)
	int g_wopSwitchDecayMs = 200;   // wop_switch_decay_ms=<0..500>: smooth carry-over settle on weapon switch (ms)
	struct WopCurveKnot
	{
		float x = 0.0f, y = 0.0f;
		uint8_t segType = 1;
		float c[4] = {};  // c[0]=c3, c[1]=c2, c[2]=c1, c[3]=c0 (Horner cubic in absolute u)
	};
	struct WopCurveAsset
	{
		char name[24] = {};
		int count = 0;
		WopCurveKnot knots[kMaxWopCurveKnots] = {};
	};
	WopCurveAsset g_wopCurveAssets[kMaxWopCurveAssets];
	int g_wopCurveAssetCount = 0;
	struct WopCurve1D
	{
		float tension = 0.0f;
		int nVals = 0, nTimes = 0;
		float vals[kMaxWopCurve1DVals] = {};
		int times[kMaxWopCurve1DVals + 1] = {};
	};
	struct WopPatTable
	{
		char hash[24] = {};
		WopCurve1D x, y;
	};
	WopPatTable g_wopPatTables[kMaxWopPatTables];
	int g_wopPatTableCount = 0;
	char g_wopLastError[256] = {};

	int FindWopPatTable(const char *hash)
	{
		if (!hash || !hash[0])
			return -1;
		for (int i = 0; i < g_wopPatTableCount; i++)
			if (_stricmp(g_wopPatTables[i].hash, hash) == 0)
				return i;
		return -1;
	}

	// Exact MW4 0x143595eb0..0x1435961fa 1D cubic Hermite evaluator (holdOffs == 0 on all 13 profiles).
	float EvalWopCurve1D(const WopCurve1D &c, int64_t t_int)
	{
		const int nVals = c.nVals, nTimes = c.nTimes;
		if (nVals <= 0 || nTimes != nVals + 1)
			return 0.0f;
		const int total = c.times[nTimes - 1];
		if (total <= 0)
			return 0.0f;
		int t = static_cast<int>(t_int % total);
		if (t < 0)
			t += total;

		// Lower-bound binary search: first i with times[i] >= t
		int lo = 0, hi = nTimes;
		while (lo < hi)
		{
			const int mid = (lo + hi) >> 1;
			if (c.times[mid] < t)
				lo = mid + 1;
			else
				hi = mid;
		}
		const int i = lo;
		const int lastInt = nTimes - 2;
		const int i2 = i;
		const int i1 = (i >= 1) ? (i - 1) : lastInt;
		const int i0 = (i1 >= 1) ? (i1 - 1) : lastInt;
		const int i3 = (i == nTimes - 1) ? 1 : (i + 1);

		int dt12 = c.times[i2] - c.times[i1];
		if (dt12 < 0)
			dt12 = total - c.times[i1];
		int dtCur = t - c.times[i1];
		if (dtCur < 0)
			dtCur = total - c.times[i1];
		const float u = (dt12 != 0) ? Iw8Clamp(static_cast<float>(dtCur) / static_cast<float>(dt12), 0.0f, 1.0f) : 0.0f;

		const float u2 = u * u, u3 = u2 * u;
		const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
		const float h10 = u3 - 2.0f * u2 + u;
		const float h01 = 3.0f * u2 - 2.0f * u3;
		const float h11 = u3 - u2;

		const float y0 = c.vals[i0 % nVals], y1 = c.vals[i1 % nVals];
		const float y2 = c.vals[i2 % nVals], y3 = c.vals[i3 % nVals];
		int dt02 = c.times[i2] - c.times[i0];
		if (dt02 < 0)
			dt02 = total - c.times[i0];
		int dt13 = c.times[i3] - c.times[i1];
		if (dt13 < 0)
			dt13 = total - c.times[i1];

		// Raw integer dt02/dt13 tangents matching MW4 0x143595eb0..0x1435961fa.
		const float m0 = (dt02 != 0) ? (1.0f - c.tension) * (y2 - y0) / static_cast<float>(dt02) : 0.0f;
		const float m1 = (dt13 != 0) ? (1.0f - c.tension) * (y3 - y1) / static_cast<float>(dt13) : 0.0f;
		return h00 * y1 + h10 * m0 + h01 * y2 + h11 * m1;
	}

	int FindWopCurveAsset(const char *name)
	{
		if (!name || !name[0])
			return -1;
		for (int i = 0; i < g_wopCurveAssetCount; i++)
			if (_stricmp(g_wopCurveAssets[i].name, name) == 0)
				return i;
		return -1;
	}

	// Evaluates a cod26 curve asset at normalized u in [0, 1] and returns clamp(y - 1.0f, -1.0f, 1.0f) (0x1435885d2).
	// Cubic segments (segType == 3 || segType == 4) use Horner's rule in absolute u: ((c3*u + c2)*u + c1)*u + c0.
	// Constant-end segments (segType == 2) return the last knot's y (matching 0x14bb41740).
	float EvalWopCurveAsset(const WopCurveAsset &a, float u)
	{
		if (a.count <= 0)
			return 0.0f;
		float y;
		if (u <= a.knots[0].x)
			y = a.knots[0].y;
		else if (u >= a.knots[a.count - 1].x)
			y = a.knots[a.count - 1].y;
		else
		{
			y = a.knots[a.count - 1].y;
			for (int i = 0; i < a.count - 1; i++)
			{
				const WopCurveKnot &k0 = a.knots[i];
				const WopCurveKnot &k1 = a.knots[i + 1];
				if (u >= k0.x && u <= k1.x)
				{
					if (k0.segType == 3 || k0.segType == 4)
						y = ((k0.c[0] * u + k0.c[1]) * u + k0.c[2]) * u + k0.c[3];
					else if (k0.segType == 2)
						y = a.knots[a.count - 1].y;
					else
					{
						const float span = k1.x - k0.x;
						const float t = span > 1e-7f ? (u - k0.x) / span : 0.0f;
						y = k0.y + (k1.y - k0.y) * t;
					}
					break;
				}
			}
		}
		const float s = y - 1.0f;
		return s < -1.0f ? -1.0f : (s > 1.0f ? 1.0f : s);
	}

	struct WopCurve
	{
		float blend, decay, shotDecayFrac, hold, adsBegin, adsEnd;
		int interpIn, interpOut;
		// Wave 14 MW4 hold-curve tail (cond = 0, 1, 2):
		float blendInMin = 0.0f, blendOutMin = 0.0f;
		int relDelayMs = -1000;
		int cInAsset = -1, cOutAsset = -1;
		bool isMw4Hold = false;
		// Wave 15 shotDecay envelope tail (cond = 0, 1, 2; cb+0x9C..+0xA8):
		float sdStart = 1.0f, sdEnd = 1.0f, sdDecaySec = 0.0f;
		int sdBullets = 0, sdEase = 0;
	};
	struct WopPattern
	{
		int curve, pattern, target;
		float frequency, blendTime, mag[3], hipScale, rotationOffset, fullAutoScale;
		int fullAutoBullets;
		float fullAutoDecay;
		int kickIndex;
		int curveAsset = -1;
		float pivot[3] = {};
		bool hasPivot3 = false;
		float hipMag[3] = {};
		bool hasHipMag = false;
		// Wave 11 Group A (fields 21..25): separate ADS 3D pivot (ep+0x94..0x9C) & pivot weights (ep+0xB0, ep+0xA0).
		float adsPivot[3] = {};
		float hipPivotWeight = 1.0f;
		float adsPivotWeight = 1.0f;
		bool hasAdsPivot = false;
		// Wave 11 Group B (fields 26..32): FA amp start, FA duration ramp, attack fade ease.
		float fullAutoStart = 1.0f;
		float durStart = 1.0f;
		float durEnd = 1.0f;
		int durBullets = 0;
		float durDecay = 0.0f;
		float fadeTime = 0.0f;
		int fadeEase = 0;
		// Wave 13 Group C (fields 33..34): tgt=1/3 yaw->roll coupling (ep+0xC0 HIP, ep+0xBC ADS).
		float hipYawToRoll = 0.0f;
		float adsYawToRoll = 0.0f;
		// Wave 15 Group D (fields 35..39): tgt=2/3 weight (ep+0x90/0x88), tgt=2 Y->roll (ep+0xB8/0xB4), pat=4 table.
		float wHip = 1.0f, wAds = 1.0f;
		float hipYToRoll = 0.0f, adsYToRoll = 0.0f;
		int patTable = -1;
		// Attack-ease ramp state (prev -> new over fadeTime on shot-driven curves).
		float lastOut[3] = {};
		float fadeFrom[3] = {};
		// random-square spline cache (IW8 BSplineRelaxedCBezier: 15 cubic Bezier curves)
		int splinePeriod = INT32_MIN;
		bool hasPrevSplineEnd = false;
		float prevSplineEnd[3] = {};
		float bez[15][4][3];
		float bezLen[15], bezTotal;
	};
	struct WopBlend  // a retargetable eased blend (hold-fire and ADS curves)
	{
		double t0 = -1e9;
		float start = 0;
		bool in = false;
	};
	struct WopKick  // an IW8 angular kick set: from shot `bullet` of a burst on
	{
		int ads, gun, bullet;
		float dir, dev, strengthMin, strengthMax, pitchScale;
		int blendBullets = 0;
	};
	struct WopWeapon
	{
		char weapon[64];
		char source[64] = {};  // wop_alias source (per-weapon camera lines fall back to it)
		float fireTime = 0.1f;     // seconds (base, from wop_weapon=)
		float fireTimeEff = 0.0f;  // live effective fireTime (base * ADS scale * Double Tap; 0 = use fireTime)
		WopCurve curves[8] = {};
		WopPattern patterns[38];
		int count = 0;
		WopKick kicks[24];
		int kickCount = 0;
		// kick percent: start -> end over shots [kickStartBullets, kickEndBullets]; [hip/ads][gun/view]
		int kickStartBullets = 0, kickEndBullets = 1;
		float kickStart[2][2] = {{1, 1}, {1, 1}}, kickEnd[2][2] = {{1, 1}, {1, 1}};
		int kickShot = 0;
		double lastKick = -1e9;
		uint32_t kickSeed = 0x1234567;
		// IW8 kick springs (bo3_iw8kick.h), replacing BO3's integrators when present: [0 view|1 gun][0 hip|1 ads]
		Iw8KickParams springs[2][2] = {};
		bool hasSpring[2] = {};
		Iw8KickState viewKick, gunKick;
		Iw8ViewKickReturn viewReturn;  // CgViewSystem::UpdateViewKickState (bo3_iw8kick.h, KickReturn in bo3_additive.h)
		bool kickReturn = true;        // wop_kickreturn=<weapon>,<0|1>,..
		float kickMaintain = 0.0f;     // viewKickMaintainFraction
		bool kickNoDampening = false;  // disableInputDrivenViewReturnDampening
		double shotIntervalSum = 0;    // measured shot cadence, to catch a wop_weapon fire time that doesn't match the GDT
		double shotExpectedSum = 0;    // expected interval sum (using effective fireTime per shot: ADS scale + Double Tap)
		int shotIntervals = 0;
		bool cadenceWarned = false;
		float tilt[2][4] = {};  // [hip|ads] pitch, yaw, roll factor, pivot offset (wop_tilt=)
		float gunKickScale[2] = {1.0f, 1.0f};  // [hip|ads] slot 8 gunKick scale (wop_gunkick_scale=)
		bool newKickReturnMath = false;        // wop_kick_mode=<weapon>,<0|1>
		float gunKickHipPivot[3] = {}, gunKickAdsPivot[3] = {};
		float gunKickPivotW[2] = {1.0f, 1.0f};  // [hip|ads] pivot weight (wop_gunkick_pivot=)
		bool hasGunKickPivot = false;
		Iw8HarmonicParams kickHarmonic[2] = {};  // [0]=view, [1]=gun (wop_kick_spring=)
		Iw8HarmonicState kickHarmonicState[2] = {};
		float gunKickOut[3] = {}, viewKickOut[3] = {};  // pitch, yaw, roll after damped spring + yawToRoll
		double lastSpringTime = -1;
		int variant = -1;
		// state
		int lastClip = -1;
		double lastShot = -1e9, sustainStart = 0, sustainStop = 0, burstSeed = 0, adsStart = 0;
		bool sustained = false;
		float fullAuto[kMaxWopFullAutoSlots] = {};     // full-auto amp fraction carried into the next burst
		float fullAutoDur[kMaxWopFullAutoSlots] = {};  // full-auto duration fraction carried into the next burst
		WopBlend hold[3], ads;
		float holdShotDecay[3] = {};
		double lastWopTime = -1.0;
		float lastAds = 0;
		bool adsLatched = false;
		// outputs
		float viewOrigin[3] = {}, viewAngles[3] = {}, weaponOrigin[3] = {}, weaponAngles[3] = {};
		bool live = false;
	};
	constexpr int kMaxWops = 256;  // a mod's whole arsenal plus every PaP (zm_worldatwar: 143) with headroom
	WopWeapon g_wops[kMaxWops];
	int g_wopCount;

	WopWeapon *FindWop(const char *weapon, bool create)
	{
		for (int i = 0; i < g_wopCount; i++)
			if (strcmp(g_wops[i].weapon, weapon) == 0)
				return &g_wops[i];
		if (!create || g_wopCount >= kMaxWops)
			return nullptr;
		WopWeapon &w = g_wops[g_wopCount++];
		strcpy_s(w.weapon, weapon);
		return &w;
	}

	bool ParseWopCurveAsset(const char *value)
	{
		g_wopLastError[0] = 0;
		const char *comma = strchr(value, ',');
		if (!comma)
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset missing knots");
			return false;
		}
		const char *ns = value;
		while (*ns == ' ' || *ns == '\t')
			ns++;
		const char *ne = comma;
		while (ne > ns && (ne[-1] == ' ' || ne[-1] == '\t'))
			ne--;
		const size_t nlen = static_cast<size_t>(ne - ns);
		if (nlen == 0 || nlen >= sizeof(WopCurveAsset::name))
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset invalid name length");
			return false;
		}
		WopCurveAsset asset{};
		memcpy(asset.name, ns, nlen);
		asset.name[nlen] = 0;

		const char *p = comma + 1;
		while (*p)
		{
			while (*p == ' ' || *p == '\t')
				p++;
			if (!*p || *p == '#' || *p == '\r' || *p == '\n')
				break;
			if (*p == ';')
			{
				p++;
				continue;
			}
			if (asset.count >= kMaxWopCurveKnots)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset '%s' exceeds %d knots", asset.name, kMaxWopCurveKnots);
				return false;
			}
			const char *semi = strchr(p, ';');
			const char *hash = strchr(p, '#');
			const char *end = p + strlen(p);
			if (semi && semi < end)
				end = semi;
			if (hash && hash < end)
				end = hash;
			char seg[256];
			size_t slen = static_cast<size_t>(end - p);
			while (slen > 0 && (p[slen - 1] == ' ' || p[slen - 1] == '\t' || p[slen - 1] == '\r' || p[slen - 1] == '\n'))
				slen--;
			if (slen == 0)
			{
				p = semi ? semi + 1 : end;
				continue;
			}
			if (slen >= sizeof(seg))
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset '%s' knot record too long", asset.name);
				return false;
			}
			memcpy(seg, p, slen);
			seg[slen] = 0;

			WopCurveKnot k{};
			int type = 0;
			char extra = 0;
			const int got = sscanf_s(seg, "%f,%f,%d,%f,%f,%f,%f %c", &k.x, &k.y, &type, &k.c[0], &k.c[1], &k.c[2], &k.c[3], &extra, 1u);
			const bool isCubic = (type == 3 || type == 4);
			if (got < 3 || (isCubic && got != 7) || (!isCubic && got != 3) || type < 0 || type > 255)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset '%s' bad knot '%s'", asset.name, seg);
				return false;
			}
			k.segType = static_cast<uint8_t>(type);
			asset.knots[asset.count++] = k;
			p = semi ? semi + 1 : end;
		}
		if (asset.count < 2)
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset '%s' needs at least 2 knots (got %d)", asset.name, asset.count);
			return false;
		}
		int idx = FindWopCurveAsset(asset.name);
		if (idx < 0)
		{
			if (g_wopCurveAssetCount >= kMaxWopCurveAssets)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve_asset table full (%d)", kMaxWopCurveAssets);
				return false;
			}
			idx = g_wopCurveAssetCount++;
		}
		g_wopCurveAssets[idx] = asset;
		return true;
	}

	bool ParseWopPatTable(const char *value)
	{
		g_wopLastError[0] = 0;
		const char *comma = strchr(value, ',');
		if (!comma)
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table missing curve data");
			return false;
		}
		const char *ns = value;
		while (*ns == ' ' || *ns == '\t')
			ns++;
		const char *ne = comma;
		while (ne > ns && (ne[-1] == ' ' || ne[-1] == '\t'))
			ne--;
		const size_t nlen = static_cast<size_t>(ne - ns);
		if (nlen == 0 || nlen >= sizeof(WopPatTable::hash))
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table invalid hash length");
			return false;
		}
		WopPatTable tbl{};
		memcpy(tbl.hash, ns, nlen);
		tbl.hash[nlen] = 0;

		const char *body = comma + 1;
		const char *end = body + strlen(body);
		const char *comment = strchr(body, '#');
		if (comment && comment < end)
			end = comment;
		while (end > body && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
			end--;
		const char *bar = nullptr;
		for (const char *q = body; q < end; q++)
			if (*q == '|')
			{
				if (bar)
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' has multiple '|' separators", tbl.hash);
					return false;
				}
				bar = q;
			}
		if (!bar)
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' missing '|' between X and Y curves", tbl.hash);
			return false;
		}

		auto parse1D = [&](const char *s, const char *sEnd, WopCurve1D &out, const char *axis) -> bool {
			auto skipWs = [&](const char *&p) {
				while (p < sEnd && (*p == ' ' || *p == '\t'))
					p++;
			};
			auto parseFloat = [&](const char *&p, float &v) -> bool {
				skipWs(p);
				if (p >= sEnd)
					return false;
				char *ep = nullptr;
				errno = 0;
				v = strtof(p, &ep);
				if (ep == p || ep > sEnd || errno == ERANGE || !std::isfinite(v))
					return false;
				p = ep;
				return true;
			};
			auto parseInt = [&](const char *&p, int &v) -> bool {
				skipWs(p);
				if (p >= sEnd)
					return false;
				char *ep = nullptr;
				errno = 0;
				const long lv = strtol(p, &ep, 10);
				if (ep == p || ep > sEnd || errno == ERANGE || lv < INT_MIN || lv > INT_MAX)
					return false;
				v = static_cast<int>(lv);
				p = ep;
				return true;
			};
			auto expectComma = [&](const char *&p) -> bool {
				skipWs(p);
				if (p >= sEnd || *p != ',')
					return false;
				p++;
				return true;
			};
			const char *p = s;
			if (!parseFloat(p, out.tension) || !expectComma(p) || !parseInt(p, out.nVals) ||
			    out.nVals < 1 || out.nVals > kMaxWopCurve1DVals)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' bad %s header", tbl.hash, axis);
				return false;
			}
			out.nTimes = out.nVals + 1;
			for (int k = 0; k < out.nVals; k++)
			{
				if (!expectComma(p) || !parseFloat(p, out.vals[k]))
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' bad %s val[%d]", tbl.hash, axis, k);
					return false;
				}
			}
			for (int k = 0; k < out.nTimes; k++)
			{
				if (!expectComma(p) || !parseInt(p, out.times[k]))
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' bad %s time[%d]", tbl.hash, axis, k);
					return false;
				}
			}
			if (out.times[out.nTimes - 1] <= 0)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' %s total time must be > 0", tbl.hash, axis);
				return false;
			}
			skipWs(p);
			if (p != sEnd)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table '%s' %s unexpected trailing data", tbl.hash, axis);
				return false;
			}
			return true;
		};

		if (!parse1D(body, bar, tbl.x, "X") || !parse1D(bar + 1, end, tbl.y, "Y"))
			return false;

		int idx = FindWopPatTable(tbl.hash);
		if (idx < 0)
		{
			if (g_wopPatTableCount >= kMaxWopPatTables)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_pat_table table full (%d)", kMaxWopPatTables);
				return false;
			}
			idx = g_wopPatTableCount++;
		}
		g_wopPatTables[idx] = tbl;
		return true;
	}

	// wop_curve_asset= / wop_pat_table= / wop_weapon= / wop_curve= / wop= lines (the part after '=').
	bool ParseWop(const char *key, const char *value)
	{
		g_wopLastError[0] = 0;
		if (strcmp(key, "wop_curve_asset") == 0)
			return ParseWopCurveAsset(value);
		if (strcmp(key, "wop_pat_table") == 0)
			return ParseWopPatTable(value);
		char weapon[64] = {};
		const char *comma = strchr(value, ',');
		if (!comma || comma - value >= 64)
			return false;
		memcpy(weapon, value, comma - value);
		if (strcmp(key, "wop_alias") == 0)
		{
			// The source's whole config under another weapon name (PaP and other variants are separate
			// weapons); the source must come earlier in the file. Optional fire time for a faster/slower PaP.
			char source[64] = {};
			int ms = 0;
			if (sscanf_s(comma + 1, "%63[^,],%d", source, static_cast<unsigned>(sizeof(source)), &ms) < 1)
				return false;
			const WopWeapon *src = FindWop(source, false);
			if (!src || FindWop(weapon, false))
				return false;
			WopWeapon *w = FindWop(weapon, true);
			if (!w)
				return false;
			*w = *src;
			strcpy_s(w->weapon, weapon);
			strcpy_s(w->source, src->source[0] ? src->source : source);
			if (ms > 0)
				w->fireTime = ms / 1000.0f;
			return true;
		}
		WopWeapon *w = FindWop(weapon, true);
		if (!w)
			return false;
		const char *rest = comma + 1;
		if (strcmp(key, "wop_weapon") == 0)
		{
			int ms = 0;
			if (sscanf_s(rest, "%d", &ms) != 1 || ms <= 0)
				return false;
			w->fireTime = ms / 1000.0f;
			return true;
		}
		if (strcmp(key, "wop_curve") == 0)
		{
			int i = -1, consumed = 0;
			WopCurve c{};
			if (sscanf_s(rest, "%d,%f,%f,%f,%f,%f,%f,%d,%d%n", &i, &c.blend, &c.decay, &c.shotDecayFrac, &c.hold, &c.adsBegin,
			             &c.adsEnd, &c.interpIn, &c.interpOut, &consumed) != 9 ||
			    !((i >= 0 && i <= 5) || i == WOBC_HOLD_3))
				return false;
			const char *tail = rest + consumed;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			if (*tail == ',')
			{
				int n2 = 0;
				if (sscanf_s(tail, ",%f,%f,%d%n", &c.blendInMin, &c.blendOutMin, &c.relDelayMs, &n2) != 3 || n2 <= 0)
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError),
					         "wop_curve '%s' curve %d bad MW4 hold tail (expected blendInMin,blendOutMin,relDelayMs,cIn,cOut)",
					         weapon, i);
					return false;
				}
				tail += n2;
				while (*tail == ' ' || *tail == '\t')
					tail++;
				if (*tail != ',')
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError),
					         "wop_curve '%s' curve %d missing cIn,cOut in MW4 hold tail", weapon, i);
					return false;
				}
				auto parseCurveRef = [&](const char *&p, int &outIdx, const char *label) -> bool {
					while (*p == ' ' || *p == '\t')
						p++;
					const char *stop = p;
					while (*stop && *stop != ',' && *stop != '#' && *stop != '\r' && *stop != '\n')
						stop++;
					const char *end = stop;
					while (end > p && (end[-1] == ' ' || end[-1] == '\t'))
						end--;
					char hash[24] = {};
					const size_t hlen = static_cast<size_t>(end - p);
					if (hlen >= sizeof(hash))
					{
						snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve '%s' curve %d %s hash too long", weapon, i, label);
						return false;
					}
					memcpy(hash, p, hlen);
					hash[hlen] = 0;
					outIdx = -1;
					if (hash[0] && strcmp(hash, "-") != 0 && strcmp(hash, "0") != 0)
					{
						outIdx = FindWopCurveAsset(hash);
						if (outIdx < 0)
						{
							snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve '%s' curve %d %s asset '%s' not found",
							         weapon, i, label, hash);
							return false;
						}
					}
					p = stop;
					return true;
				};
				tail++;  // skip ',' before cIn
				if (!parseCurveRef(tail, c.cInAsset, "cIn"))
					return false;
				if (*tail != ',')
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError),
					         "wop_curve '%s' curve %d missing cOut in MW4 hold tail", weapon, i);
					return false;
				}
				tail++;  // skip ',' before cOut
				if (!parseCurveRef(tail, c.cOutAsset, "cOut"))
					return false;
				c.isMw4Hold = true;
				while (*tail == ' ' || *tail == '\t')
					tail++;
				if (*tail == ',')
				{
					int n3 = 0;
					if (sscanf_s(tail, ",%f,%f,%d,%f,%d%n", &c.sdStart, &c.sdEnd, &c.sdBullets, &c.sdDecaySec, &c.sdEase,
					             &n3) != 5 ||
					    n3 <= 0 || c.sdBullets < 0 || c.sdDecaySec < 0.0f || c.sdEase < 0 || c.sdEase > 7 ||
					    !std::isfinite(c.sdStart) || !std::isfinite(c.sdEnd) || !std::isfinite(c.sdDecaySec))
					{
						snprintf(g_wopLastError, sizeof(g_wopLastError),
						         "wop_curve '%s' curve %d bad Wave15 shotDecay tail (expected sdStart,sdEnd,sdBullets,sdDecaySec,sdEase)",
						         weapon, i);
						return false;
					}
					tail += n3;
					while (*tail == ' ' || *tail == '\t')
						tail++;
				}
			}
			if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_curve '%s' curve %d unexpected trailing '%s'", weapon, i, tail);
				return false;
			}
			w->curves[i] = c;
			return true;
		}
		if (strcmp(key, "wop_kickpct") == 0)
		{
			// start bullets, end bullets, hip gun start/end, hip view start/end, ads gun start/end, ads view start/end
			float v[8];
			if (sscanf_s(rest, "%d,%d,%f,%f,%f,%f,%f,%f,%f,%f", &w->kickStartBullets, &w->kickEndBullets, &v[0], &v[1], &v[2],
			             &v[3], &v[4], &v[5], &v[6], &v[7]) != 10)
				return false;
			for (int a = 0; a < 2; a++)
				for (int g = 0; g < 2; g++)  // g: 1 = gun, 0 = view
				{
					int i = a * 4 + (g ? 0 : 2);
					w->kickStart[a][g] = v[i];
					w->kickEnd[a][g] = v[i + 1];
				}
			return true;
		}
		if (strcmp(key, "wop_kickreturn") == 0)
		{
			int on = 1, noDamp = 0;
			float maintain = 0.0f;
			if (sscanf_s(rest, "%d,%f,%d", &on, &maintain, &noDamp) < 1 || maintain < 0.0f || maintain > 1.0f)
				return false;
			w->kickReturn = on != 0;
			w->kickMaintain = maintain;
			w->kickNoDampening = noDamp != 0;
			return true;
		}
		if (strcmp(key, "wop_tilt") == 0)
		{
			float *t = &w->tilt[0][0];
			return sscanf_s(rest, "%f,%f,%f,%f,%f,%f,%f,%f", &t[0], &t[1], &t[2], &t[3], &t[4], &t[5], &t[6], &t[7]) == 8;
		}
		if (strcmp(key, "wop_gunkick_scale") == 0)
		{
			float hs = 1.0f, as = 1.0f;
			char extra = 0;
			const int got = sscanf_s(rest, "%f,%f %c", &hs, &as, &extra, 1u);
			if (got != 2 && !(got == 3 && extra == '#'))
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_gunkick_scale '%s' expected <hip>,<ads>", weapon);
				return false;
			}
			w->gunKickScale[0] = hs;
			w->gunKickScale[1] = as;
			return true;
		}
		if (strcmp(key, "wop_gunkick_pivot") == 0)
		{
			float v[8];
			int consumed = 0;
			if (sscanf_s(rest, "%f,%f,%f,%f,%f,%f,%f,%f%n", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7],
			             &consumed) != 8)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError),
				         "wop_gunkick_pivot '%s' expected <hpx>,<hpy>,<hpz>,<apx>,<apy>,<apz>,<hpw>,<apw>", weapon);
				return false;
			}
			const char *tail = rest + consumed;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_gunkick_pivot '%s' unexpected trailing '%s'", weapon, tail);
				return false;
			}
			for (int i = 0; i < 3; i++)
			{
				w->gunKickHipPivot[i] = v[i];
				w->gunKickAdsPivot[i] = v[3 + i];
			}
			w->gunKickPivotW[0] = v[6];
			w->gunKickPivotW[1] = v[7];
			w->hasGunKickPivot = true;
			return true;
		}
		if (strcmp(key, "wop_kick_mode") == 0)
		{
			int mode = 0, consumed = 0;
			if (sscanf_s(rest, "%d%n", &mode, &consumed) != 1 || (mode != 0 && mode != 1))
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_kick_mode '%s' expected <0|1>", weapon);
				return false;
			}
			const char *tail = rest + consumed;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_kick_mode '%s' unexpected trailing '%s'", weapon, tail);
				return false;
			}
			w->newKickReturnMath = mode != 0;
			return true;
		}
		if (strcmp(key, "wop_kick_spring") == 0)
		{
			int gun = 0, resetOnFire = 0, consumed = 0;
			Iw8HarmonicParams sp{};
			if (sscanf_s(rest, "%d,%f,%f,%f,%f,%f,%d,%f,%d%n", &gun, &sp.k, &sp.c, &sp.wHip, &sp.wAds, &sp.fireScale,
			             &sp.fireMs, &sp.snapFrac, &resetOnFire, &consumed) != 9 ||
			    gun < 0 || gun > 1 || (resetOnFire != 0 && resetOnFire != 1))
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError),
				         "wop_kick_spring '%s' expected <gun 0|1>,<k>,<c>,<wHip>,<wAds>,<fireScale>,<fireMs>,<snapFrac>,<resetOnFire 0|1>",
				         weapon);
				return false;
			}
			const char *tail = rest + consumed;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_kick_spring '%s' unexpected trailing '%s'", weapon, tail);
				return false;
			}
			sp.enabled = sp.k > 0.0f;
			sp.resetOnFire = resetOnFire != 0;
			w->kickHarmonic[gun] = sp;
			return true;
		}
		if (strcmp(key, "wop_spring") == 0)
		{
			int gun, ads, consumed = 0;
			Iw8KickParams p{};
			if (sscanf_s(rest, "%d,%d,%f,%f,%f,%f,%f%n", &gun, &ads, &p.accel, &p.returnAccelScale,
			             &p.returnSpeedCurveScale, &p.maxPitch, &p.maxYaw, &consumed) != 7 ||
			    gun < 0 || gun > 1 || ads < 0 || ads > 1)
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_spring '%s' expected 7 or 9 fields", weapon);
				return false;
			}
			const char *tail = rest + consumed;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			if (*tail == ',')
			{
				int n2 = 0;
				if (sscanf_s(tail, ",%f,%f%n", &p.maxRoll, &p.yawToRoll, &n2) != 2 || n2 <= 0)
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_spring '%s' bad maxRoll,yawToRoll '%s'", weapon, tail + 1);
					return false;
				}
				tail += n2;
				while (*tail == ' ' || *tail == '\t')
					tail++;
			}
			if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_spring '%s' unexpected trailing '%s'", weapon, tail);
				return false;
			}
			w->springs[gun][ads] = p;
			w->hasSpring[gun] = true;
			return true;
		}
		if (strcmp(key, "wop_kick") == 0)
		{
			if (w->kickCount >= 24)
				return false;
			WopKick &k = w->kicks[w->kickCount];
			int consumed = 0;
			if (sscanf_s(rest, "%d,%d,%d,%f,%f,%f,%f,%f%n", &k.ads, &k.gun, &k.bullet, &k.dir, &k.dev, &k.strengthMin,
			             &k.strengthMax, &k.pitchScale, &consumed) != 8)
				return false;
			k.blendBullets = 0;
			const char *tail = rest + consumed;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			if (*tail == ',')
			{
				int bb = 0, n2 = 0;
				if (sscanf_s(tail, ",%d%n", &bb, &n2) != 1 || n2 <= 0 || bb < 0)
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_kick '%s' bad blendBullets '%s'", weapon, tail + 1);
					return false;
				}
				k.blendBullets = bb;
				tail += n2;
				while (*tail == ' ' || *tail == '\t')
					tail++;
			}
			if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop_kick '%s' unexpected trailing '%s'", weapon, tail);
				return false;
			}
			w->kickCount++;
			return true;
		}
		if (w->count >= 38)
			return false;
		WopPattern p{};
		int consumed = 0;
		if (sscanf_s(rest, "%d,%d,%d,%f,%f,%f,%f,%f,%f,%f,%f,%d,%f,%d%n", &p.curve, &p.pattern, &p.target, &p.frequency,
		             &p.blendTime, &p.mag[0], &p.mag[1], &p.mag[2], &p.hipScale, &p.rotationOffset, &p.fullAutoScale,
		             &p.fullAutoBullets, &p.fullAutoDecay, &p.kickIndex, &consumed) != 14)
			return false;
		if (p.curve < 0 || p.curve > WOBC_HOLD_3 || p.pattern < 0 || p.pattern > 7 || p.target < 0 || p.target > 3 ||
		    p.kickIndex < -1 || p.kickIndex >= kMaxWopFullAutoSlots)
			return false;
		if (p.pattern == 6)
			p.pattern = WOP_NOISY_SINE;
		else if (p.pattern == 7)
			p.pattern = WOP_RANDOM_SQUARE;
		const char *tail = rest + consumed;
		while (*tail == ' ' || *tail == '\t')
			tail++;
		if (*tail == ',')
		{
			tail++;
			while (*tail == ' ' || *tail == '\t')
				tail++;
			const char *c2 = strchr(tail, ',');
			const char *hend = c2 ? c2 : tail + strlen(tail);
			const char *hashStop = strchr(tail, '#');
			if (hashStop && hashStop < hend)
				hend = hashStop;
			while (hend > tail && (hend[-1] == ' ' || hend[-1] == '\t' || hend[-1] == '\r' || hend[-1] == '\n'))
				hend--;
			char curveHash[24] = {};
			const size_t hlen = static_cast<size_t>(hend - tail);
			if (hlen >= sizeof(curveHash))
			{
				snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' curve hash too long", weapon);
				return false;
			}
			memcpy(curveHash, tail, hlen);
			curveHash[hlen] = 0;
			if (curveHash[0] && strcmp(curveHash, "-") != 0 && strcmp(curveHash, "0") != 0)
			{
				p.curveAsset = FindWopCurveAsset(curveHash);
				if (p.curveAsset < 0)
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' curve asset '%s' not found", weapon, curveHash);
					return false;
				}
			}
			if (c2)
			{
				const char *q = c2 + 1;
				int n = 0;
				if (sscanf_s(q, "%f,%f,%f%n", &p.pivot[0], &p.pivot[1], &p.pivot[2], &n) != 3 || n <= 0)
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' bad 3D pivot '%s'", weapon, q);
					return false;
				}
				q += n;
				while (*q == ' ' || *q == '\t')
					q++;
				if (*q == ',')
				{
					n = 0;
					if (sscanf_s(q, ",%f,%f,%f%n", &p.hipMag[0], &p.hipMag[1], &p.hipMag[2], &n) != 3 || n <= 0)
					{
						snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' bad hipMag '%s'", weapon, q + 1);
						return false;
					}
					p.hasHipMag = true;
					q += n;
					while (*q == ' ' || *q == '\t')
						q++;
					if (*q == ',')
					{
						// Group A (fields 21..25): apx,apy,apz,hpw,apw
						n = 0;
						if (sscanf_s(q, ",%f,%f,%f,%f,%f%n", &p.adsPivot[0], &p.adsPivot[1], &p.adsPivot[2],
						             &p.hipPivotWeight, &p.adsPivotWeight, &n) != 5 || n <= 0)
						{
							snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' bad ADS pivot/weights '%s'", weapon, q + 1);
							return false;
						}
						p.hasAdsPivot = true;
						q += n;
						while (*q == ' ' || *q == '\t')
							q++;
						if (*q == ',')
						{
							// Group B (fields 26..32): faStart,durStart,durEnd,durBullets,durDecay,fadeTime,fadeEase
							n = 0;
							if (sscanf_s(q, ",%f,%f,%f,%d,%f,%f,%d%n", &p.fullAutoStart, &p.durStart, &p.durEnd,
							             &p.durBullets, &p.durDecay, &p.fadeTime, &p.fadeEase, &n) != 7 || n <= 0 ||
							    p.fadeEase < 0 || p.fadeEase > 7)
							{
								snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' bad Wave11 ramp/fade group '%s'", weapon, q + 1);
								return false;
							}
							q += n;
							while (*q == ' ' || *q == '\t')
								q++;
							if (*q == ',')
							{
								// Group C (fields 33..34): hipYawToRoll (ep+0xC0), adsYawToRoll (ep+0xBC)
								n = 0;
								if (sscanf_s(q, ",%f,%f%n", &p.hipYawToRoll, &p.adsYawToRoll, &n) != 2 || n <= 0)
								{
									snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' bad Wave13 yawToRoll '%s'", weapon, q + 1);
									return false;
								}
								q += n;
								while (*q == ' ' || *q == '\t')
									q++;
								if (*q == ',')
								{
									// Group D (fields 35..39): wHip,wAds,hipYToRoll,adsYToRoll[,patTableHash]
									n = 0;
									if (sscanf_s(q, ",%f,%f,%f,%f%n", &p.wHip, &p.wAds, &p.hipYToRoll, &p.adsYToRoll, &n) != 4 ||
									    n <= 0 || !std::isfinite(p.wHip) || !std::isfinite(p.wAds) ||
									    !std::isfinite(p.hipYToRoll) || !std::isfinite(p.adsYToRoll))
									{
										snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' bad Wave15 Group D '%s'", weapon, q + 1);
										return false;
									}
									q += n;
									while (*q == ' ' || *q == '\t')
										q++;
									if (*q == ',')
									{
										q++;
										while (*q == ' ' || *q == '\t')
											q++;
										const char *stop = q;
										while (*stop && *stop != ',' && *stop != '#' && *stop != '\r' && *stop != '\n')
											stop++;
										const char *end = stop;
										while (end > q && (end[-1] == ' ' || end[-1] == '\t'))
											end--;
										char tblHash[24] = {};
										const size_t tlen = static_cast<size_t>(end - q);
										if (tlen >= sizeof(tblHash))
										{
											snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' patTable hash too long", weapon);
											return false;
										}
										memcpy(tblHash, q, tlen);
										tblHash[tlen] = 0;
										p.patTable = -1;
										if (tblHash[0] && strcmp(tblHash, "-") != 0 && strcmp(tblHash, "0") != 0)
										{
											p.patTable = FindWopPatTable(tblHash);
											if (p.patTable < 0)
											{
												snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' patTable '%s' not found",
												         weapon, tblHash);
												return false;
											}
										}
										q = stop;
										while (*q == ' ' || *q == '\t')
											q++;
									}
								}
							}
						}
					}
				}
				if (*q && *q != '#' && *q != '\r' && *q != '\n')
				{
					snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' unexpected trailing '%s'", weapon, q);
					return false;
				}
				p.hasPivot3 = (p.pivot[0] != 0.0f || p.pivot[1] != 0.0f || p.pivot[2] != 0.0f ||
				               (p.hasAdsPivot && (p.adsPivot[0] != 0.0f || p.adsPivot[1] != 0.0f || p.adsPivot[2] != 0.0f)));
			}
		}
		else if (*tail && *tail != '#' && *tail != '\r' && *tail != '\n')
			return false;
		if (p.curve == WOBC_CURVE_ASSET && p.curveAsset < 0)
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' uses curve=6 (WOBC_CURVE_ASSET) without a valid curveHash", weapon);
			return false;
		}
		if (p.pattern == WOP_CURVE_TABLE && p.patTable < 0)
		{
			snprintf(g_wopLastError, sizeof(g_wopLastError), "wop '%s' uses pattern=4 (WOP_CURVE_TABLE) without a valid patTableHash", weapon);
			return false;
		}
		w->patterns[w->count++] = p;
		return true;
	}

	// WeaponOffsetCurve::CalculateBlendCurrentFractionDelta's easing.
	float WopEase(float u, int type)
	{
		if (u <= 0.0f || u >= 1.0f)
			return u <= 0.0f ? 0.0f : 1.0f;
		switch (type)
		{
		case 1: return u * u * u;
		case 2: return (u - 1) * (u - 1) * (u - 1) + 1;
		case 3: return u * u * u * u;
		case 4: return 1 - (u - 1) * (u - 1) * (u - 1) * (u - 1);
		case 5: return powf(2.0f, (u - 1) * 10.0f);
		case 6: return 1 - powf(2.0f, u * -10.0f);
		default: return u;
		}
	}

	// start + val * ease(u): toward 1 while blending in, toward 0 while blending out, over |val| * time.
	float WopBlendFraction(const WopBlend &b, const WopCurve &c, double now)
	{
		float val = b.in ? 1.0f - b.start : -b.start;
		float T = fabsf(val) * (b.in ? c.blend : c.decay);
		float u = T > 1e-6f ? static_cast<float>((now - b.t0) / T) : 1.0f;
		u = u < 0 ? 0 : u > 1 ? 1 : u;
		float f = b.start + val * WopEase(u, b.in ? c.interpIn : c.interpOut);
		return f < 0 ? 0 : f > 1 ? 1 : f;
	}

	void WopRetarget(WopBlend &b, const WopCurve &c, double now, bool in)
	{
		if (b.in == in)
			return;
		b.start = WopBlendFraction(b, c, now);
		b.t0 = now;
		b.in = in;
	}

	// MW4 attack-ease ramp easing (0x14358a9d0, jump table 0x14cb4b180 in mw4_dec_29350644.exe; ep+0x123 / 30055191 ep+0x12B).
	float WopFadeEase(float u, int type)
	{
		if (u <= 0.0f)
			return 0.0f;
		if (u >= 1.0f)
			return 1.0f;
		float w;
		switch (type)
		{
		case 1: w = 1.0f; break;                                                // 0x14358ab80: constant 1.0
		case 2: w = u * u * u; break;                                           // 0x14358abcb: inCubic
		case 3: { const float t = u - 1.0f; w = t * t * t + 1.0f; break; }      // 0x14358aba0: outCubic
		case 4: w = u * u * u * u; break;                                       // 0x14358abba: inQuart
		case 5: { const float t = u - 1.0f; w = 1.0f - t * t * t * t; break; }  // 0x14358ab8a: outQuart
		case 6: w = powf(2.0f, (u - 1.0f) * 10.0f); break;                      // 0x14358abd8: inExpo
		case 7: w = 1.0f - powf(2.0f, u * -10.0f); break;                       // 0x14358abf3: outExpo
		default: w = u; break;                                                  // 0x14358ab40: linear
		}
		return w < 0.0f ? 0.0f : (w > 1.0f ? 1.0f : w);
	}

	// Exact MW4 hold-curve evaluator (0x143589d80 + 0x143589f80..0x14358a138) for cond in {0, 1, 2}.
	float WopMw4HoldFraction(const WopBlend &b, const WopCurve &c, float sdFrac, double now)
	{
		const float d = b.in ? fabsf(1.0f - b.start) : fabsf(-b.start);
		const float dc = d < 0.0f ? 0.0f : (d > 1.0f ? 1.0f : d);
		const float bMin = b.in ? c.blendInMin : c.blendOutMin;
		const float bMax = b.in ? c.blend : c.decay;
		const float T = (dc >= 1.0f) ? bMax : (bMin + (bMax - bMin) * dc);
		float u = T > 1e-6f ? static_cast<float>((now - b.t0) / T) : 1.0f;
		u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u);
		if (b.in)
		{
			const bool hasSd = (c.sdStart != 1.0f || c.sdEnd != 1.0f);
			const float sd = hasSd ? (c.sdStart + (c.sdEnd - c.sdStart) * sdFrac) : 1.0f;
			const float s = (c.cInAsset >= 0 && c.cOutAsset >= 0)
			                    ? EvalWopCurveAsset(g_wopCurveAssets[c.cInAsset], u)
			                    : WopEase(u, c.interpIn);
			float out = b.start + sd * (1.0f - b.start) * s;
			if (b.start > 0.0f && c.sdEase != 1 && hasSd)
			{
				const float s1 = (c.cInAsset >= 0 && c.cOutAsset >= 0)
				                     ? EvalWopCurveAsset(g_wopCurveAssets[c.cInAsset], 1.0f)
				                     : 1.0f;
				const float eu = WopFadeEase(u, c.sdEase);
				out -= eu * b.start * (1.0f - sd * s1);
			}
			return Iw8Clamp(out, -1.0f, 1.0f);
		}
		else
		{
			const float cval = (c.cInAsset >= 0 && c.cOutAsset >= 0)
			                       ? EvalWopCurveAsset(g_wopCurveAssets[c.cOutAsset], u)
			                       : (1.0f - WopEase(u, c.interpOut));
			const float out = b.start * cval;
			return Iw8Clamp(out, -1.0f, 1.0f);
		}
	}

	void WopRetargetHold(WopBlend &b, const WopCurve &c, float sdFrac, double now, bool in)
	{
		if (b.in == in)
			return;
		b.start = c.isMw4Hold ? WopMw4HoldFraction(b, c, sdFrac, now) : WopBlendFraction(b, c, now);
		b.t0 = now;
		b.in = in;
	}

	inline float WopFireTime(const WopWeapon &w) { return w.fireTimeEff > 0.0f ? w.fireTimeEff : w.fireTime; }

	// How long after a shot the weapon still counts as firing: the next automatic shot is seen up to a few frames late.
	constexpr float kWopFireSlack = 0.06f;
	inline float WopSustainTime(const WopWeapon &w)
	{
		const float ft = WopFireTime(w);
		return ft * 0.5f < kWopFireSlack ? ft * 1.5f : ft + kWopFireSlack;
	}

	// BG_WeaponOffsets_GetFullAutoScale: 0 -> 1 over fullAutoBullets shots of sustained fire, carried over
	// (and decayed over fullAutoDecay * F seconds) between bursts. The curve uses lerp(fullAutoStart, fullAutoScale, F).
	float WopFullAutoFraction(const WopWeapon &w, const WopPattern &p, double now)
	{
		if (p.kickIndex < 0 || p.kickIndex >= kMaxWopFullAutoSlots)
			return 0.0f;
		float span = WopFireTime(w) * (p.fullAutoBullets < 1 ? 1 : p.fullAutoBullets);
		float carried = w.fullAuto[p.kickIndex];
		if (w.sustained)
		{
			float t = static_cast<float>(now - w.sustainStart) + carried * span;
			return t >= span ? 1.0f : t / span;
		}
		float D = carried * p.fullAutoDecay;
		if (D <= 0)
			return 0.0f;
		float F = carried - static_cast<float>(now - w.sustainStop) * carried / D;
		return F < 0 ? 0 : F;
	}

	// MW4 full-auto duration ramp (0x143588110 flag=1, ep+0x28..0x34): lerp(durStart, durEnd, Fd).
	float WopFullAutoDurFraction(const WopWeapon &w, const WopPattern &p, double now)
	{
		if (p.kickIndex < 0 || p.kickIndex >= kMaxWopFullAutoSlots)
			return 0.0f;
		float span = WopFireTime(w) * (p.durBullets < 1 ? 1 : p.durBullets);
		float carried = w.fullAutoDur[p.kickIndex];
		if (w.sustained)
		{
			float t = static_cast<float>(now - w.sustainStart) + carried * span;
			return t >= span ? 1.0f : t / span;
		}
		float D = carried * p.durDecay;
		if (D <= 0)
			return 0.0f;
		float F = carried - static_cast<float>(now - w.sustainStop) * carried / D;
		return F < 0 ? 0 : F;
	}

	// IW8 BG_random / BG_flrand / BG_srand, bit-exact (PDB build 0x104FC10..0x104FCD0).
	uint32_t WopRand(uint32_t &seed)
	{
		seed = seed * 0x343FDu + 0x269EC3u;
		return seed >> 17;  // 15 bits
	}
	float WopRandRange(uint32_t &seed, float lo, float hi)
	{
		return static_cast<float>(WopRand(seed)) * (hi - lo) * (1.0f / 32768.0f) + lo;
	}
	void WopSrand(uint32_t &seed) { seed = 0x098520C4u - seed * 0x2200AFAFu; }

	// RANDOM_PATTERNS[0] (PDB build 0x3F0D5D0), {xmin,xmax,ymin,ymax,zmin,zmax} per point: a walk round the four
	// quadrants. Pattern 1 is unreachable (BG_irand(0,1) is always 0).
	constexpr float kWopRandomPattern[4][6] = {{-1, -0.1f, -1, -0.1f, -1, 1}, {0.1f, 1, 0.1f, 1, -1, 1},
	                                           {-1, -0.1f, 0.1f, 1, -1, 1}, {0.1f, 1, -1, -0.1f, -1, 1}};
	inline void WopBezier(const float c[4][3], float u, float o[3])
	{
		const float v = 1 - u, b0 = v * v * v, b1 = 3 * v * v * u, b2 = 3 * v * u * u, b3 = u * u * u;
		for (int j = 0; j < 3; j++)
			o[j] = b0 * c[0][j] + b1 * c[1][j] + b2 * c[2][j] + b3 * c[3][j];
	}
	// BG_BuildRandomPatternSpline + BG_BSpline_RelaxedCBezier_Build(points, 15, passThru 0, looped 1).
	void WopBuildRandomSpline(WopPattern &p, uint32_t seed)
	{
		float P[15][3] = {};
		WopSrand(seed);
		WopRand(seed);  // BG_irand(0, 1): one draw, always pattern 0
		for (int k = 1; k < 15; k++)
			for (int j = 0; j < 3; j++)
				P[k][j] = WopRandRange(seed, kWopRandomPattern[(k - 1) % 4][2 * j], kWopRandomPattern[(k - 1) % 4][2 * j + 1]);
		float prev[3] = {P[0][0], P[0][1], P[0][2]};
		for (int i = 0; i < 15; i++)
		{
			const float *a = P[i], *b = P[(i + 1) % 15], *c = P[(i + 2) % 15];
			for (int j = 0; j < 3; j++)
			{
				p.bez[i][0][j] = prev[j];
				p.bez[i][1][j] = 0.33333334f * b[j] + 0.66666669f * a[j];
				p.bez[i][2][j] = 0.66666669f * b[j] + 0.33333334f * a[j];
				p.bez[i][3][j] = (0.66666669f * b[j] + 0.16666667f * a[j]) + 0.16666667f * c[j];
				prev[j] = p.bez[i][3][j];
			}
		}
		for (int j = 0; j < 3; j++)
			p.bez[0][0][j] = p.bez[14][3][j];  // looped: the first curve starts where the last ends
		p.bezTotal = 0;
		for (int i = 0; i < 15; i++)  // arc length: 64 chords per curve
		{
			float a[3], b[3], len = 0;
			WopBezier(p.bez[i], 0, a);
			for (int k = 1; k <= 64; k++)
			{
				WopBezier(p.bez[i], k * 0.015625f, b);
				len += sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
				a[0] = b[0];
				a[1] = b[1];
				a[2] = b[2];
			}
			p.bezLen[i] = len;
			p.bezTotal += len;
		}
	}

	// WOP_RANDOM_SQUARE: a new IW8 random spline per period, seeded by adsStartTime + K*(period+1) with K =
	// 3907/4057/5857/5443 per target, evaluated by arc length (BG_BSpline_FindBezierCurve). Smoothsteps from
	// the previous consecutive period's end over the first 12% of the new period to eliminate boundary snaps.
	void WopSpline(WopPattern &p, const WopWeapon &w, float phase, int period, bool shotDriven, float out[3])
	{
		if (p.splinePeriod != period)
		{
			if (p.splinePeriod == period - 1)
			{
				for (int j = 0; j < 3; j++)
					p.prevSplineEnd[j] = p.bez[14][3][j];
				p.hasPrevSplineEnd = true;
			}
			else
				p.hasPrevSplineEnd = false;
			static const uint32_t kP[4] = {3907, 4057, 5857, 5443};
			const double seedTime = shotDriven ? w.burstSeed : w.adsStart;
			WopBuildRandomSpline(p, static_cast<uint32_t>(seedTime * 1000.0) + kP[p.target] * static_cast<uint32_t>(period + 1));
			p.splinePeriod = period;
		}
		const float t = phase < 0 ? 0 : phase > 1 ? 1 : phase, s = t * p.bezTotal;
		bool found = false;
		float acc = 0;
		for (int i = 0; i < 15; i++)
		{
			if (s >= acc && s <= p.bezLen[i] + acc)
			{
				float u = p.bezLen[i] > 0 ? (s - acc) / p.bezLen[i] : 0;
				WopBezier(p.bez[i], u < 0 ? 0 : u > 1 ? 1 : u, out);
				found = true;
				break;
			}
			acc += p.bezLen[i];
		}
		if (!found)
			for (int j = 0; j < 3; j++)
				out[j] = p.bez[0][0][j];
		if (p.hasPrevSplineEnd && t < 0.12f)
		{
			const float u = t / 0.12f;
			const float blend = u * u * (3.0f - 2.0f * u);
			for (int j = 0; j < 3; j++)
				out[j] = p.prevSplineEnd[j] + (out[j] - p.prevSplineEnd[j]) * blend;
		}
	}

	// IW AnglesToAxis (pitch, yaw, roll in degrees): forward, left... as the engine's; used for the pivot term.
	void WopAnglesToAxis(const float a[3], float axis[3][3])
	{
		const float d = 3.14159265f / 180.0f;
		float sp = sinf(a[0] * d), cp = cosf(a[0] * d), sy = sinf(a[1] * d), cy = cosf(a[1] * d), sr = sinf(a[2] * d), cr = cosf(a[2] * d);
		axis[0][0] = cp * cy; axis[0][1] = cp * sy; axis[0][2] = -sp;
		axis[1][0] = sr * sp * cy - cr * sy; axis[1][1] = sr * sp * sy + cr * cy; axis[1][2] = sr * cp;
		axis[2][0] = cr * sp * cy + sr * sy; axis[2][1] = cr * sp * sy - sr * cy; axis[2][2] = cr * cp;
	}

	// One shot's IW8 angular kick: the set for this shot of the burst (the last one whose first bullet has
	// been reached), angle dir +- dev/2 degrees from straight up, strength min..max, times the kick percent
	// (start -> end over the kick bullets). Returns false if the weapon has no set for this mode.
	bool WopShotKick(WopWeapon &w, bool ads, bool gun, int shot, float &pitch, float &yaw)
	{
		const WopKick *set = nullptr;
		for (int i = 0; i < w.kickCount; i++)
		{
			const WopKick &k = w.kicks[i];
			if (k.ads == static_cast<int>(ads) && k.gun == static_cast<int>(gun) && shot >= k.bullet &&
			    (!set || k.bullet >= set->bullet))
				set = &k;
		}
		if (!set)
			return false;
		const WopKick *prevSet = nullptr;
		for (int i = 0; i < w.kickCount; i++)
		{
			const WopKick &k = w.kicks[i];
			if (k.ads == static_cast<int>(ads) && k.gun == static_cast<int>(gun) && k.bullet < set->bullet &&
			    (!prevSet || k.bullet >= prevSet->bullet))
				prevSet = &k;
		}
		float dir = set->dir, dev = set->dev, sMin = set->strengthMin, sMax = set->strengthMax;
		if (prevSet && set->blendBullets > 0 && shot < set->bullet + set->blendBullets)
		{
			const float t = static_cast<float>(shot - set->bullet + 1) / static_cast<float>(set->blendBullets + 1);
			dir = prevSet->dir + (set->dir - prevSet->dir) * t;
			dev = prevSet->dev + (set->dev - prevSet->dev) * t;
			sMin = prevSet->strengthMin + (set->strengthMin - prevSet->strengthMin) * t;
			sMax = prevSet->strengthMax + (set->strengthMax - prevSet->strengthMax) * t;
		}
		const float d = 3.14159265f / 180.0f;
		float theta = (dir + WopRandRange(w.kickSeed, -0.5f, 0.5f) * dev) * d;
		float S = WopRandRange(w.kickSeed, sMin, sMax);
		// BG_WeaponFireRecoil: the starting percent while the starting-kick timer runs (the first
		// kickStartBullets shots), the ending percent once the ending timer has run out (kickEndBullets shots),
		// full kick in between. A step, not a ramp.
		float pct = shot < w.kickStartBullets ? w.kickStart[ads][gun] : shot >= w.kickEndBullets ? w.kickEnd[ads][gun] : 1.0f;
		// BG_CalculateKickPolar: pitch = -S cos(theta), yaw = -S sin(theta), both as angular velocities (negative
		// pitch = up; negative dir pulls left: Kilo 141 sets are all -10..-30 and it pulls up-left).
		pitch = -S * cosf(theta) * pct;  // IW8 never reads PitchScale for players (PDB build)
		yaw = -S * sinf(theta) * pct;
		return true;
	}

	// Per frame, for the held weapon. clip = rounds in the clip (a drop is a shot), ads = 0..1.
	void UpdateWop(WopWeapon &w, int clip, float ads, double now)
	{
		// Shots and sustained fire. IW8 ends sustained fire when the weapon leaves the firing state; between
		// automatic shots it stays in it, so "within a fire time and a half of the last shot" stands in, and no more
		// than kWopFireSlack past the fire time: a slow semi-auto's hold patterns would go on pulling the gun down
		// (0.18 s more at 360 ms) after the source let them go.
		bool shotFired = false;
		if (w.lastClip >= 0 && clip >= 0 && clip < w.lastClip)
		{
			shotFired = true;
			for (int i = 0; i < w.count; i++)  // snapshot previous output for attack-ease ramp before lastShot advances
				for (int j = 0; j < 3; j++)
					w.patterns[i].fadeFrom[j] = w.patterns[i].lastOut[j];
			if (!w.sustained)
			{
				float nextFa[kMaxWopFullAutoSlots] = {};
				float nextFaDur[kMaxWopFullAutoSlots] = {};
				bool usedSlot[kMaxWopFullAutoSlots] = {};
				for (int i = 0; i < w.count; i++)  // snapshot decayed full-auto fractions before mutating any slot
				{
					const int slot = w.patterns[i].kickIndex;
					if (slot >= 0 && slot < kMaxWopFullAutoSlots)
					{
						nextFa[slot] = WopFullAutoFraction(w, w.patterns[i], now);
						nextFaDur[slot] = WopFullAutoDurFraction(w, w.patterns[i], now);
						usedSlot[slot] = true;
					}
				}
				for (int s = 0; s < kMaxWopFullAutoSlots; s++)
					if (usedSlot[s])
					{
						w.fullAuto[s] = nextFa[s];
						w.fullAutoDur[s] = nextFaDur[s];
					}
				w.sustained = true;
				w.sustainStart = now;
				w.burstSeed = now;
			}
			w.lastShot = now;
		}
		w.lastClip = clip;
		if (w.sustained && now - w.lastShot > WopSustainTime(w))
		{
			float nextFa[kMaxWopFullAutoSlots] = {};
			float nextFaDur[kMaxWopFullAutoSlots] = {};
			bool usedSlot[kMaxWopFullAutoSlots] = {};
			for (int i = 0; i < w.count; i++)
			{
				const int slot = w.patterns[i].kickIndex;
				if (slot >= 0 && slot < kMaxWopFullAutoSlots)
				{
					nextFa[slot] = WopFullAutoFraction(w, w.patterns[i], now);
					nextFaDur[slot] = WopFullAutoDurFraction(w, w.patterns[i], now);
					usedSlot[slot] = true;
				}
			}
			for (int s = 0; s < kMaxWopFullAutoSlots; s++)
				if (usedSlot[s])
				{
					w.fullAuto[s] = nextFa[s];
					w.fullAutoDur[s] = nextFaDur[s];
				}
			w.sustained = false;
			w.sustainStop = now;
		}
		float wopDt = (w.lastWopTime < 0.0) ? 0.0f : static_cast<float>(now - w.lastWopTime);
		if (wopDt < 0.0f)
			wopDt = 0.0f;
		if (wopDt > 0.2f)
			wopDt = 0.2f;
		w.lastWopTime = now;
		for (int h = 0; h < 3; h++)
		{
			const int cid = (h < 2) ? h : WOBC_HOLD_3;
			const WopCurve &c = w.curves[cid];
			if (c.isMw4Hold)
			{
				if (c.sdStart != 1.0f || c.sdEnd != 1.0f)
				{
					const float ft = WopFireTime(w);
					if (w.sustained && c.sdBullets > 0 && ft > 1e-5f)
						w.holdShotDecay[h] = Iw8Clamp(w.holdShotDecay[h] + wopDt / (ft * c.sdBullets), 0.0f, 1.0f);
					else if (!w.sustained)
						w.holdShotDecay[h] = (c.sdDecaySec > 1e-5f) ? Iw8Clamp(w.holdShotDecay[h] - wopDt / c.sdDecaySec, 0.0f, 1.0f) : 0.0f;
				}
				if (shotFired && !w.hold[h].in)
					WopRetargetHold(w.hold[h], c, w.holdShotDecay[h], now, true);
				bool wantIn;
				// MW4 0x143592188: a delay releases the hold that long after the shot, whatever the weapon's state. The
				// slow guns have one, shorter than their fire time, so one shot goes only part of the way in.
				if (c.relDelayMs >= 0)
					wantIn = w.lastShot > -1e8 && (now - w.lastShot) * 1000.0 < static_cast<double>(c.relDelayMs) - 1e-4;
				else
				{
					wantIn = w.sustained;
					if (wantIn && c.shotDecayFrac > 0.0f && c.shotDecayFrac < 1.0f)
						wantIn = (now - w.lastShot < c.shotDecayFrac * WopFireTime(w));
				}
				if (w.hold[h].in && !wantIn)
					WopRetargetHold(w.hold[h], c, w.holdShotDecay[h], now, false);
			}
			else if (h < 2)
			{
				bool in = w.sustained;
				if (in && c.shotDecayFrac > 0 && c.shotDecayFrac < 1)  // releases between shots
					in = now - w.lastShot < c.shotDecayFrac * WopFireTime(w);
				WopRetarget(w.hold[h], c, now, in);
			}
		}
		// ADS-in transient: starts as the gun passes adsBegin on the way up, holds, decays; resets at the hip.
		const WopCurve &ac = w.curves[WOBC_ADS];
		if (ads > ac.adsBegin && w.lastAds <= ac.adsBegin)
		{
			w.ads = WopBlend{now, 0.0f, true};
			w.adsStart = now;
			w.adsLatched = true;
		}
		if (w.adsLatched && w.ads.in && now - w.ads.t0 >= ac.blend + ac.hold)
			WopRetarget(w.ads, ac, now, false);
		if (ads <= ac.adsBegin)
		{
			w.adsLatched = false;
			w.ads = WopBlend{};
		}
		w.lastAds = ads;

		float *outs[4] = {w.viewOrigin, w.viewAngles, w.weaponOrigin, w.weaponAngles};
		for (float *o : outs)
			o[0] = o[1] = o[2] = 0.0f;
		for (int i = 0; i < w.count; i++)
		{
			WopPattern &p = w.patterns[i];
			const WopCurve &c = w.curves[(p.curve < 6 || p.curve == WOBC_HOLD_3) ? p.curve : WOBC_SNAP_DECAY];
			float f = 0.0f;
			switch (p.curve)
			{
			case WOBC_HOLD_SLOW:
			case WOBC_HOLD_FAST:
			case WOBC_HOLD_3:
			{
				const int hs = (p.curve == WOBC_HOLD_3) ? 2 : p.curve;
				const WopCurve &hc = w.curves[p.curve];
				f = hc.isMw4Hold ? WopMw4HoldFraction(w.hold[hs], hc, w.holdShotDecay[hs], now) : WopBlendFraction(w.hold[hs], hc, now);
				break;
			}
			case WOBC_ADS: f = w.adsLatched ? WopBlendFraction(w.ads, c, now) : 0.0f; break;
			case WOBC_ALWAYS_ON: f = 1.0f; break;
			case WOBC_CURVE_ASSET:
			{
				const float baseBt = p.blendTime > 0 ? p.blendTime : w.curves[WOBC_SNAP_DECAY].blend;
				if (w.lastShot < -1e8 || baseBt <= 0 || p.curveAsset < 0 || p.curveAsset >= g_wopCurveAssetCount)
					break;
				const float Fd = (p.durStart != 1.0f || p.durEnd != 1.0f) ? WopFullAutoDurFraction(w, p, now) : 0.0f;
				const float durScale = p.durStart + (p.durEnd - p.durStart) * Fd;
				const float bt = baseBt * (durScale > 1e-4f ? durScale : 1.0f);
				const float u = static_cast<float>((now - w.lastShot) / bt);
				if (u < 0.0f || u > 1.0f)
					f = 0.0f;
				else
				{
					const float s = EvalWopCurveAsset(g_wopCurveAssets[p.curveAsset], u);
					const float F = WopFullAutoFraction(w, p, now);
					const float ampScale = p.fullAutoStart + (p.fullAutoScale - p.fullAutoStart) * F;
					f = s * ampScale;
				}
				break;
			}
			default:  // kick / snap decay, from the last shot
			{
				const float baseBt = p.blendTime > 0 ? p.blendTime : c.blend;
				if (w.lastShot < -1e8 || baseBt <= 0)
					break;
				const float Fd = (p.durStart != 1.0f || p.durEnd != 1.0f) ? WopFullAutoDurFraction(w, p, now) : 0.0f;
				const float durScale = p.durStart + (p.durEnd - p.durStart) * Fd;
				const float bt = baseBt * (durScale > 1e-4f ? durScale : 1.0f);
				float u = static_cast<float>((now - w.lastShot) / bt);
				u = u < 0 ? 0 : u > 1 ? 1 : u;
				float s = p.curve == WOBC_KICK ? sinf(u * 3.14159265f) : 1.0f - sinf(u * 3.14159265f * 0.5f);
				const float F = WopFullAutoFraction(w, p, now);
				const float ampScale = p.fullAutoStart + (p.fullAutoScale - p.fullAutoStart) * F;
				f = (s < 0 ? 0 : s > 1 ? 1 : s) * ampScale;
			}
			}
			const bool shotDriven = (p.curve == WOBC_KICK || p.curve == WOBC_SNAP_DECAY || p.curve == WOBC_CURVE_ASSET);
			const double dtShot = now - w.lastShot;
			const bool fadeActive = g_wopFadeEnabled && p.fadeTime > 0.0f && shotDriven && w.lastShot > -1e8 &&
			                        dtShot >= 0.0 && dtShot < p.fadeTime;
			float v[3] = {};
			if (fabsf(f) < 1e-6f)
			{
				const bool hasFadeFrom = fadeActive && (p.fadeFrom[0] != 0.0f || p.fadeFrom[1] != 0.0f || p.fadeFrom[2] != 0.0f);
				if (!hasFadeFrom)
				{
					p.lastOut[0] = p.lastOut[1] = p.lastOut[2] = 0.0f;
					p.fadeFrom[0] = p.fadeFrom[1] = p.fadeFrom[2] = 0.0f;
					continue;
				}
			}
			else
			{
				float strength;
				float m[3];
				if (p.hasHipMag)
				{
					// MW4 bLerpHipAds == 1: lerp hipBase -> adsBase by ads with no extra hipScale multiplication.
					strength = f;
					for (int j = 0; j < 3; j++)
						m[j] = (1.0f - ads) * p.hipMag[j] + ads * p.mag[j];
				}
				else
				{
					strength = f * (p.curve == WOBC_ADS ? 1.0f : (1.0f - ads) * p.hipScale + ads);
					for (int j = 0; j < 3; j++)
						m[j] = p.mag[j];
				}

				// MW4 0x14358ddae..0x14358e189: pat=1,2,3 all use monotonic time (now_ms - matchOrigin), NOT per-shot dtShot,
				// so sustained-fire oscillations (e.g. WOP_RANDOM_SQUARE freq=1.9s) walk smoothly across the full burst.
				const double phaseTime = fmod(now, 1000.0);
				float shape[3] = {1, 1, 1};
				if (p.pattern == WOP_NOISY_SINE && p.frequency > 0)
				{
					uint32_t seed = static_cast<uint32_t>(w.burstSeed * 1000.0);
					float r1 = WopRandRange(seed, 1.05f, 1.15f), r2 = WopRandRange(seed, 1.2f, 1.25f);
					float a = static_cast<float>(phaseTime) / p.frequency;
					shape[0] = sinf(a);
					shape[1] = sinf(a * r1);
					shape[2] = sinf(a * r2);
				}
				else if (p.pattern == WOP_SINE && p.frequency > 0)
					shape[0] = shape[1] = shape[2] = sinf(static_cast<float>(phaseTime) / p.frequency);
				else if (p.pattern == WOP_RANDOM_SQUARE && p.frequency > 0)
				{
					double x = now / p.frequency;
					int period = static_cast<int>(floor(x));
					WopSpline(p, w, static_cast<float>(x - period), period, shotDriven, shape);
				}
				else if (p.pattern == WOP_CURVE_TABLE && p.frequency > 0.0f && p.patTable >= 0 && p.patTable < g_wopPatTableCount)
				{
					const int64_t t = static_cast<int64_t>((now * 1000.0) / static_cast<double>(p.frequency));
					const WopPatTable &tbl = g_wopPatTables[p.patTable];
					shape[0] = EvalWopCurve1D(tbl.x, t);
					shape[1] = EvalWopCurve1D(tbl.y, t);
					shape[2] = 1.0f;  // MW4 0x14358e36b: constant +1.0f on Z
				}
				for (int j = 0; j < 3; j++)
					v[j] = shape[j] * m[j] * strength;
			}
			if (fadeActive)
			{
				const float u = static_cast<float>(dtShot / p.fadeTime);
				const float fw = WopFadeEase(u, p.fadeEase);
				for (int j = 0; j < 3; j++)
					v[j] = p.fadeFrom[j] + fw * (v[j] - p.fadeFrom[j]);
			}
			for (int j = 0; j < 3; j++)
				p.lastOut[j] = v[j];
			// MW4 0x143593bb4 (tgt=3) / 0x143593030 (tgt=1): yaw->roll coupling before w_rot and 3D pivot consumption.
			if ((p.target == WOTT_WEAPON_ANGLES || p.target == WOTT_VIEW_ANGLES) &&
			    (p.hipYawToRoll != 0.0f || p.adsYawToRoll != 0.0f))
			{
				const float y2r = (1.0f - ads) * p.hipYawToRoll + ads * p.adsYawToRoll;
				v[2] += Iw8AngleNormalize180(v[1]) * y2r;
			}
			// MW4 0x143564e1b (tgt=3): unclamped w_rot extrapolation before outs[3] and 3D pivot consumption.
			if (p.target == WOTT_WEAPON_ANGLES && (p.wHip != 1.0f || p.wAds != 1.0f))
			{
				const float wRot = (1.0f - ads) * p.wHip + ads * p.wAds;
				for (int j = 0; j < 3; j++)
					v[j] *= wRot;
			}
			for (int j = 0; j < 3; j++)
				outs[p.target][j] += v[j];
			// MW4 0x14359402e/0x143594055 + 0x1435655a7 (tgt=2): ep+0x88/0x90 (w_pos) does NOT scale
			// gunOrigin translation [rbx+0x20..0x28] (0x1435656d6..0x1435656f8); it scales ONLY Y->roll coupling.
			if (p.target == WOTT_WEAPON_ORIGIN && (p.hipYToRoll != 0.0f || p.adsYToRoll != 0.0f))
			{
				const float effY2R = (1.0f - ads) * (p.wHip * p.hipYToRoll) + ads * (p.wAds * p.adsYToRoll);
				w.weaponAngles[2] += v[1] * effY2R;
			}
			// BG_GetNewOriginForRotationWithOffset: rigid-body pivot P - R * P (3D pivot with ADS/HIP split & weights, or legacy 1D rotationOffset).
			if (p.target == WOTT_WEAPON_ANGLES && (p.hasPivot3 || p.rotationOffset != 0.0f))
			{
				if (p.hasPivot3)
				{
					const float pw = p.hasAdsPivot ? ((1.0f - ads) * p.hipPivotWeight + ads * p.adsPivotWeight) : 1.0f;
					if (pw > 1e-6f)
					{
						float piv[3];
						for (int j = 0; j < 3; j++)
							piv[j] = p.hasAdsPivot ? ((1.0f - ads) * p.pivot[j] + ads * p.adsPivot[j]) : p.pivot[j];
						if (piv[0] != 0.0f || piv[1] != 0.0f || piv[2] != 0.0f)
						{
							const float pv[3] = {v[0] * pw, v[1] * pw, v[2] * pw};
							float axis[3][3];
							WopAnglesToAxis(pv, axis);
							// Columns of R from WopAnglesToAxis: axis[0] = forward (+X), axis[1] = left (+Y), axis[2] = up (+Z).
							for (int j = 0; j < 3; j++)
								w.weaponOrigin[j] += piv[j] - (piv[0] * axis[0][j] + piv[1] * axis[1][j] + piv[2] * axis[2][j]);
						}
					}
				}
				else
				{
					float axis[3][3];
					WopAnglesToAxis(v, axis);
					for (int j = 0; j < 3; j++)
						w.weaponOrigin[j] += p.rotationOffset * ((j == 0 ? 1.0f : 0.0f) - axis[0][j]);
				}
			}
		}
	}

	// ---- Weapon-switch carry-over decay (pure math, zero engine deps) -----------------------------------------------
	// Captures an outgoing weapon's live recoil/offset state on weapon swap and smoothly settles it to zero via a C1
	// cubic ease-out u^2*(3 - 2*u) (zero velocity at both endpoints, strictly monotonic, zero overshoot).
	struct WopSwitchDecay
	{
		bool active = false;
		float viewAngles[3] = {};
		float viewOrigin[3] = {};
		float weaponAngles[3] = {};
		float weaponOrigin[3] = {};
		float kickAngles[3] = {};  // carried cg->kickAngles (pitch, yaw, roll)
		float timeLeft = 0.0f;
		float duration = 0.20f;    // 200 ms default smooth settle (tunable via wop_switch_decay_ms=<0..500>)
	};

	inline float WopSwitchDecayScale(const WopSwitchDecay &d)
	{
		if (!d.active || d.duration <= 0.0f || d.timeLeft <= 0.0f)
			return 0.0f;
		const float u = d.timeLeft >= d.duration ? 1.0f : d.timeLeft / d.duration;
		return u * u * (3.0f - 2.0f * u);
	}

	// Starts (or accumulates into an already-active) switch decay. Adding the current remaining decayed residual to the
	// newly outgoing weapon's live offsets and restarting timeLeft = durationSec ensures rapid double-swaps (A -> B -> C)
	// have zero discontinuity.
	inline void BeginWopSwitchDecay(WopSwitchDecay &d, const float viewAng[3], const float viewOrg[3],
	                                const float wpnAng[3], const float wpnOrg[3], const float kickAng[3],
	                                float durationSec = 0.20f)
	{
		if (durationSec <= 0.0f || !std::isfinite(durationSec))
		{
			d = {};
			return;
		}
		auto clean = [](float v) { return std::isfinite(v) ? v : 0.0f; };
		const float prevScale = WopSwitchDecayScale(d);
		float va[3], vo[3], wa[3], wo[3], ka[3];
		for (int i = 0; i < 3; i++)
		{
			va[i] = clean(viewAng[i]) + d.viewAngles[i] * prevScale;
			vo[i] = clean(viewOrg[i]) + d.viewOrigin[i] * prevScale;
			wa[i] = clean(wpnAng[i]) + d.weaponAngles[i] * prevScale;
			wo[i] = clean(wpnOrg[i]) + d.weaponOrigin[i] * prevScale;
			ka[i] = clean(kickAng[i]) + d.kickAngles[i] * prevScale;
		}
		const float eps2 = 1e-6f;
		auto nz = [eps2](const float v[3]) { return v[0] * v[0] + v[1] * v[1] + v[2] * v[2] > eps2; };
		if (!nz(va) && !nz(vo) && !nz(wa) && !nz(wo) && !nz(ka))
		{
			d = {};
			return;
		}
		memcpy(d.viewAngles, va, sizeof(d.viewAngles));
		memcpy(d.viewOrigin, vo, sizeof(d.viewOrigin));
		memcpy(d.weaponAngles, wa, sizeof(d.weaponAngles));
		memcpy(d.weaponOrigin, wo, sizeof(d.weaponOrigin));
		memcpy(d.kickAngles, ka, sizeof(d.kickAngles));
		d.duration = durationSec;
		d.timeLeft = durationSec;
		d.active = true;
	}

	// Advances decay state by dt and writes scaled carry-over outputs. Returns remaining scale in [0, 1].
	inline float StepWopSwitchDecay(WopSwitchDecay &d, float dt, float outViewAng[3], float outViewOrg[3],
	                                float outWpnAng[3], float outWpnOrg[3], float outKickAng[3])
	{
		if (!d.active || d.duration <= 0.0f)
		{
			for (int i = 0; i < 3; i++)
				outViewAng[i] = outViewOrg[i] = outWpnAng[i] = outWpnOrg[i] = outKickAng[i] = 0.0f;
			return 0.0f;
		}
		d.timeLeft -= dt > 0.0f ? dt : 0.0f;
		if (d.timeLeft <= 0.0f)
		{
			d = {};
			for (int i = 0; i < 3; i++)
				outViewAng[i] = outViewOrg[i] = outWpnAng[i] = outWpnOrg[i] = outKickAng[i] = 0.0f;
			return 0.0f;
		}
		// u = 1 at switch instant, 0 at end of duration; cubic ease-out u^2*(3 - 2u) settles smoothly with zero bounce.
		const float u = d.timeLeft >= d.duration ? 1.0f : d.timeLeft / d.duration;
		const float s = u * u * (3.0f - 2.0f * u);
		for (int i = 0; i < 3; i++)
		{
			outViewAng[i] = d.viewAngles[i] * s;
			outViewOrg[i] = d.viewOrigin[i] * s;
			outWpnAng[i] = d.weaponAngles[i] * s;
			outWpnOrg[i] = d.weaponOrigin[i] * s;
			outKickAng[i] = d.kickAngles[i] * s;
		}
		return s;
	}

	// Exact total live gun angles & origin for WopWeapon (weaponAngles + gunKickOut*gks + tilt, weaponOrigin + 3D
	// gunKick pivot + tilt pivot). Shared by GunHookWork and the switch-decay snapshot so they never diverge.
	inline void WopComputeGunOffsets(const WopWeapon &w, float outAng[3], float outOrg[3])
	{
		for (int i = 0; i < 3; i++)
		{
			outAng[i] = w.weaponAngles[i];
			outOrg[i] = w.weaponOrigin[i];
		}
		if (!w.hasSpring[1])
			return;
		const float *k = w.gunKickOut;
		const float gks = w.gunKickScale[0] + (w.gunKickScale[1] - w.gunKickScale[0]) * w.lastAds;
		const float ka[3] = {k[0] * gks, k[1] * gks, k[2] * gks};
		outAng[0] += ka[0];
		outAng[1] += ka[1];
		outAng[2] += ka[2];
		if (w.hasGunKickPivot)
		{
			const float pw = w.gunKickPivotW[0] + (w.gunKickPivotW[1] - w.gunKickPivotW[0]) * w.lastAds;
			if (pw > 1e-6f)
			{
				const float piv[3] = {
				    w.gunKickHipPivot[0] + (w.gunKickAdsPivot[0] - w.gunKickHipPivot[0]) * w.lastAds,
				    w.gunKickHipPivot[1] + (w.gunKickAdsPivot[1] - w.gunKickHipPivot[1]) * w.lastAds,
				    w.gunKickHipPivot[2] + (w.gunKickAdsPivot[2] - w.gunKickHipPivot[2]) * w.lastAds,
				};
				if (piv[0] != 0.0f || piv[1] != 0.0f || piv[2] != 0.0f)
				{
					const float pv[3] = {ka[0] * pw, ka[1] * pw, ka[2] * pw};
					float axis[3][3];
					WopAnglesToAxis(pv, axis);
					for (int j = 0; j < 3; j++)
						outOrg[j] += piv[j] - (piv[0] * axis[0][j] + piv[1] * axis[1][j] + piv[2] * axis[2][j]);
				}
			}
		}
		// Gun tilt (BG_ComputeAndApplyWeaponMovement_TiltAngles): pitch*P, yaw*Y, roll = yaw*R, factors lerped
		// hip -> ADS, rotated about a point <offset> forward (CG_CalculateWeaponMovement_CalcAngles), so
		// the rear of the gun moves against the muzzle.
		const float a = w.lastAds;
		float t[4];
		for (int i = 0; i < 4; i++)
			t[i] = w.tilt[0][i] + (w.tilt[1][i] - w.tilt[0][i]) * a;
		const float tilt[3] = {t[0] * k[0], t[1] * k[1], t[2] * k[1]};
		if (tilt[0] != 0.0f || tilt[1] != 0.0f || tilt[2] != 0.0f)
		{
			float axis[3][3];
			WopAnglesToAxis(tilt, axis);
			for (int i = 0; i < 3; i++)
			{
				outAng[i] += tilt[i];
				outOrg[i] += t[3] * ((i == 0 ? 1.0f : 0.0f) - axis[0][i]);
			}
		}
	}

	// Zeroes all live recoil/offset state on a stowed WopWeapon right after snapshotting it into WopSwitchDecay,
	// so re-equipping it later never pops stale frozen recoil back onto screen.
	inline void ZeroWopWeaponState(WopWeapon &w, double now)
	{
		w.viewKick = {};
		w.gunKick = {};
		w.viewReturn = {};
		w.kickHarmonicState[0] = {};
		w.kickHarmonicState[1] = {};
		memset(w.viewKickOut, 0, sizeof(w.viewKickOut));
		memset(w.gunKickOut, 0, sizeof(w.gunKickOut));
		memset(w.viewOrigin, 0, sizeof(w.viewOrigin));
		memset(w.viewAngles, 0, sizeof(w.viewAngles));
		memset(w.weaponOrigin, 0, sizeof(w.weaponOrigin));
		memset(w.weaponAngles, 0, sizeof(w.weaponAngles));
		w.sustained = false;
		w.sustainStop = now;
		memset(w.fullAuto, 0, sizeof(w.fullAuto));
		memset(w.fullAutoDur, 0, sizeof(w.fullAutoDur));
		for (int h = 0; h < 3; h++)
		{
			w.hold[h] = {};
			w.holdShotDecay[h] = 0.0f;
		}
		w.ads = {};
		w.adsLatched = false;
		w.lastAds = 0.0f;
		w.kickShot = 0;
		w.lastKick = -1e9;
		w.lastShot = -1e9;
		w.lastClip = -1;
		w.lastSpringTime = -1.0;
		w.lastWopTime = -1.0;
		for (int i = 0; i < w.count; i++)
		{
			memset(w.patterns[i].lastOut, 0, sizeof(w.patterns[i].lastOut));
			memset(w.patterns[i].fadeFrom, 0, sizeof(w.patterns[i].fadeFrom));
		}
		w.live = false;
	}
}
