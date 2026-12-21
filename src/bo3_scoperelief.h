#pragma once
// IW8-style optical scope eye-relief / scope-shadow (opt-in: [features] scope_relief = on, or scope_relief_enable=1).
// Implements the CPU half of patches/IW8_EYE_RELIEF_SCOPE_SHADOW_RE.md:
//   - Hooks bo3_ik.h's viewmodel DObjCalcSkel path (installed whenever scope_relief is on, even if ik is off) to read
//     the live optic bone (configured tag -> tag_front_lens -> tag_reticle_attach -> tag_reticle_attach2 -> tag_scope)
//     in eye/view space after animations, sway, recoil, and ADS raise have all run.
//   - Computes IW8 R_SetupScopeEffect motionT, smooth hip->ADS fadeIn, dual-frequency ping-pong micro-sway (1.3 / 1.1),
//     circularly clamped drift + physical tube-tilt offset, and focus/out-of-focus eye-distance reliefScale.
//   - Publishes into PerSceneConsts (b1) via InstallScopeParams() (bo3_scopeview_res.h):
//       extraCamParam   (+0xC40, c46): .xy = 0, .z = adsFrac, .w = scopeview_cover (left untouched here)
//       extraClipPlane0 (+0xD20, c89): .xy = reliefOffset, .z = reliefScale, .w = 1.0 when active (0.0 fallback)
//       extraClipPlane1 (+0xD30, c90): .x = pupilRadius, .y = penumbraWidth, .z = chromaStrength, .w = parallaxScale
//
// Config (weapon_tech.cfg; live-reloadable once enabled at startup):
//   [features] scope_relief = on|off       (default off; off strips/ignores scope_relief= and installs no hooks)
//   scope_relief_enable=0|1                global enable (default 0)
//   scope_relief_debug=0|1                 2 Hz trace of bone space, pView, ndc, tiltErr, offset, reliefScale
//   scope_relief=<weapon>,<tag>[,<lensRadiusIn>[,<tubeLengthIn>[,<focusDistIn>[,<outOfFocusDistIn>[,<focusScale>[,<outScale>[,<pupilRadius>[,<penumbra>[,<chroma>[,<adsMaxMove>]]]]]]]]]]
//   (wop_alias= inheritance honoured; trailing fields optional, defaulting to IW8 sniper medians.)
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
	inline float SrlfClamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
	inline float SrlfLerp(float a, float b, float t) { return a + (b - a) * t; }

	// Fully deterministic layout (no uninitialized padding bytes) so wt_cfgdump's FNV-1a table hash is stable.
	struct ScopeReliefEntry
	{
		char weapon[64];
		char tag[48];
		float lensRadius;          // in (default 0.79)
		float tubeLength;          // in (default 14.06)
		float focusDist;           // in (default 3.5)
		float outOfFocusDist;      // in (default 18.0)
		float focusScale;          // (default 1.0)
		float outOfFocusScale;     // (default 2.0)
		float pupilRadius;         // (default 0.92)
		float penumbraWidth;       // (default 0.24)
		float chromaStrength;      // (default 0.045)
		float adsMaxMove;          // (default 0.28)
		// IW8 R_SetupScopeEffect defaults (not overridden by the 11-field shorthand)
		float fadeInBegin;         // 0.10
		float fadeInEnd;           // 0.60
		float idleMoveScale;       // 0.06
		float fullSpeedMoveScale;  // 0.25
		float hipMoveScale;        // 3.00
		float hipMaxMove;          // 0.85
		float idleSwayFreq;        // 0.50
		float idleSwayAmp;         // 0.01
		float moveSwayFreq;        // 3.00
		float moveSwayAmp;         // 0.02
		float tiltGain;            // 0.35
		float parallaxScale;       // 0.35
		uint8_t mulAspect;         // 1
		uint8_t pad[3];
	};
	struct SrlfAlias
	{
		char weapon[64];
		char source[64];
	};

	constexpr int kSrlfMaxWeapons = 64, kSrlfMaxAliases = 128;
	ScopeReliefEntry g_srlfEntries[kSrlfMaxWeapons];
	int g_srlfCount;
	SrlfAlias g_srlfAliases[kSrlfMaxAliases];
	int g_srlfAliasCount;
	bool g_srlfEnable;  // default off unless [features] scope_relief = on or scope_relief_enable=1
	bool g_srlfDebug;
	bool g_srlfConfiguredAtStart;
	unsigned g_srlfCfgGen = 1;

	void SrlfInitDefaults(ScopeReliefEntry &e)
	{
		memset(&e, 0, sizeof(e));
		e.lensRadius = 0.79f;
		e.tubeLength = 14.06f;
		e.focusDist = 3.5f;
		e.outOfFocusDist = 18.0f;
		e.focusScale = 1.0f;
		e.outOfFocusScale = 2.0f;
		e.pupilRadius = 0.92f;
		e.penumbraWidth = 0.24f;
		e.chromaStrength = 0.045f;
		e.adsMaxMove = 0.28f;
		e.fadeInBegin = 0.10f;
		e.fadeInEnd = 0.60f;
		e.idleMoveScale = 0.06f;
		e.fullSpeedMoveScale = 0.25f;
		e.hipMoveScale = 3.0f;
		e.hipMaxMove = 0.85f;
		e.idleSwayFreq = 0.5f;
		e.idleSwayAmp = 0.01f;
		e.moveSwayFreq = 3.0f;
		e.moveSwayAmp = 0.02f;
		e.tiltGain = 0.35f;
		e.parallaxScale = 0.35f;
		e.mulAspect = 1;
	}

	void SrlfResetConfig()
	{
		g_srlfCount = 0;
		g_srlfAliasCount = 0;
		g_srlfEnable = false;
		g_srlfDebug = false;
		g_srlfCfgGen++;
	}

	int SrlfSplit(char *s, char **f, int max)
	{
		int n = 0;
		for (char *p = s; n < max;)
		{
			f[n++] = p;
			p = strchr(p, ',');
			if (!p)
				break;
			*p++ = 0;
		}
		for (int i = 0; i < n; i++)
		{
			while (*f[i] == ' ' || *f[i] == '\t')
				f[i]++;
			for (char *e = f[i] + strlen(f[i]); e > f[i] && (e[-1] == ' ' || e[-1] == '\t'); *--e = 0) {}
		}
		return n;
	}

	bool SrlfParseFloat(const char *s, float &out)
	{
		char *end = nullptr;
		const float v = strtof(s, &end);
		if (end == s || !std::isfinite(v))
			return false;
		while (*end == ' ' || *end == '\t')
			end++;
		if (*end != 0)
			return false;
		out = v;
		return true;
	}

	// Parses scope_relief= / scope_relief_enable= / scope_relief_debug= (and records wop_alias= while leaving known=false).
	bool ParseScopeReliefLine(const char *line, bool &known)
	{
		known = false;
		char buf[512];
		if (strncmp(line, "wop_alias=", 10) == 0)
		{
			strncpy_s(buf, line + 10, _TRUNCATE);
			buf[strcspn(buf, "#")] = 0;
			char *f[3];
			if (SrlfSplit(buf, f, 3) >= 2 && f[0][0] && f[1][0] && strlen(f[0]) < 64 && strlen(f[1]) < 64 &&
			    g_srlfAliasCount < kSrlfMaxAliases)
			{
				strcpy_s(g_srlfAliases[g_srlfAliasCount].weapon, f[0]);
				strcpy_s(g_srlfAliases[g_srlfAliasCount++].source, f[1]);
			}
			return true;
		}
		if (strncmp(line, "scope_relief", 12) != 0)
			return true;
		if (strncmp(line, "scope_relief_enable=", 20) == 0)
		{
			known = true;
			const char *val = line + 20;
			if ((val[0] != '0' && val[0] != '1') || (val[1] && val[1] != ' ' && val[1] != '\t' && val[1] != '#'))
				return false;
			g_srlfEnable = val[0] == '1';
			return true;
		}
		if (strncmp(line, "scope_relief_debug=", 19) == 0)
		{
			known = true;
			const char *val = line + 19;
			if ((val[0] != '0' && val[0] != '1') || (val[1] && val[1] != ' ' && val[1] != '\t' && val[1] != '#'))
				return false;
			g_srlfDebug = val[0] == '1';
			return true;
		}
		if (strncmp(line, "scope_relief=", 13) == 0)
		{
			known = true;
			strncpy_s(buf, line + 13, _TRUNCATE);
			buf[strcspn(buf, "#")] = 0;
			char *f[14];
			const int n = SrlfSplit(buf, f, 14);
			if (n < 2 || n > 12 || !f[0][0] || strlen(f[0]) >= 64 || strlen(f[1]) >= 48)
				return false;
			ScopeReliefEntry e;
			SrlfInitDefaults(e);
			strcpy_s(e.weapon, f[0]);
			strcpy_s(e.tag, f[1]);
			// Optional numeric fields (empty field keeps IW8 sniper default)
			float *const fields[10] = {&e.lensRadius, &e.tubeLength, &e.focusDist, &e.outOfFocusDist, &e.focusScale,
			                           &e.outOfFocusScale, &e.pupilRadius, &e.penumbraWidth, &e.chromaStrength, &e.adsMaxMove};
			for (int i = 0; i < 10 && i + 2 < n; i++)
			{
				if (!f[i + 2][0])
					continue;
				if (!SrlfParseFloat(f[i + 2], *fields[i]))
					return false;
			}
			if (e.lensRadius <= 0.0f || e.tubeLength < 0.0f || e.focusDist < 0.0f || e.outOfFocusDist <= 0.0f ||
			    e.focusScale <= 0.0f || e.outOfFocusScale <= 0.0f || e.pupilRadius <= 0.0f || e.penumbraWidth < 0.0f ||
			    e.chromaStrength < 0.0f || e.adsMaxMove < 0.0f)
				return false;
			for (int i = 0; i < g_srlfCount; i++)
			{
				if (_stricmp(g_srlfEntries[i].weapon, e.weapon) == 0)
				{
					g_srlfEntries[i] = e;
					g_srlfCfgGen++;
					return true;
				}
			}
			if (g_srlfCount >= kSrlfMaxWeapons)
				return false;
			g_srlfEntries[g_srlfCount++] = e;
			g_srlfCfgGen++;
			return true;
		}
		return true;
	}

	bool SrlfWantsSkelHook() { return g_srlfConfiguredAtStart || g_srlfEnable; }

	void ScopeReliefReloadText(const char *text)
	{
		SrlfResetConfig();
		char line[4096];
		for (const char *p = text; (p = NextCfgLine(p, line, sizeof(line))) != nullptr;)
		{
			line[strcspn(line, "\r\n")] = 0;
			bool known = false;
			if (!ParseScopeReliefLine(line, known) && known)
				Log("scope_relief: live reload: bad line '%s'", line);
		}
		if (FeatOff(kFtScopeRelief))
			SrlfResetConfig();
		else if (FeatOn(kFtScopeRelief))
			g_srlfEnable = true;
		Log("scope_relief: live: enable %d, %d weapon(s), %d alias(es), debug %d%s", g_srlfEnable, g_srlfCount, g_srlfAliasCount,
		    g_srlfDebug, g_ikHooked ? "" : " (hooks not in: needs scope_relief enabled at game start)");
	}

	// ---- runtime rig / frame state ----------------------------------------------------------------------------------
	struct SrlfRig
	{
		const void *dobj;
		uint64_t models;
		int16_t numBones;
		int16_t bone;
		unsigned cfgGen;
		char cfgTag[48];
		char foundTag[48];
		uint32_t needBits[12];
	};
	SrlfRig g_srlfRigs[3];
	int g_srlfRigSlot;
	std::atomic<SrlfRig *> g_srlfRig{nullptr};
	std::atomic<void *> g_srlfDObj{nullptr};

	struct SrlfFrameSnap
	{
		ScopeReliefEntry cfg;
		const uint8_t *rd;  // live cg + 0x131CF0 (refdef_t): read live in SrlfAfterSkel after CG_CalcViewValues!
		float viewOrg[3];
		float viewAxis[9];  // BO3 tmat33: [0..2]=fwd, [3..5]=left, [6..8]=up
		float playerVel[3]; // ps + 0x3C (horizontal movement for subtle ADS walk walling)
		int bobCycle;       // ps + 0x0C (0..255 stride phase)
		float tanHalfFovX;
		float tanHalfFovY;
		float aspect;       // height / width
		float adsFrac;
		float dtSec;
		uint32_t frameSeq;
		bool valid;
	};
	SrlfFrameSnap g_srlfSnaps[2];
	std::atomic<int> g_srlfSnapIdx{0};
	uint32_t g_srlfFrameSeq;

	// Only updated inside SrlfAfterSkel (under viewmodel DObj lock), once per frameSeq.
	uint32_t g_srlfLastFrameSeq;
	float g_srlfPrevNdcX, g_srlfPrevNdcY;
	float g_srlfPhaseX, g_srlfPhaseY;
	bool g_srlfHavePrevNdc;
	// Subtle ADS walk & camera-turn inertia (spring-damped, gentle rim walling — never aggressive)
	bool g_srlfHavePrevAxis;
	float g_srlfPrevAxis[9];
	float g_srlfWalkX, g_srlfWalkY;
	float g_srlfTurnX, g_srlfTurnY;
	// Per-weapon auto-anchored steady full-ADS eye distance & optic neutral tilt (so weapons whose real ADS eye
	// distance differs from wtScopeRelief's default focusDist, e.g. 11.4-13.7 in vs 3.5 in, are cleanly in focus at
	// steady centered ADS while recoil, bolt rechambering, sway, and ADS transitions narrow/shift the exit pupil).
	const void *g_srlfAnchorDobj;
	int16_t g_srlfAnchorBone = -1;
	unsigned g_srlfAnchorGen;
	char g_srlfAnchorWep[64];
	float g_srlfAnchorDist;
	float g_srlfAnchorTiltX, g_srlfAnchorTiltY;
	bool g_srlfAnchorSeeded;
	float g_srlfAnchorWeight; // continuous 0..1 blend, eliminates 1-frame snap on first ADS-in
	// Published for bo3_scope_aa.h (true while a scope_relief weapon is held and transitioning into / in ADS).
	std::atomic<bool> g_srlfAdsForAa{false};

	const ScopeReliefEntry *SrlfHeldEntry(int variant)
	{
		if (g_srlfCount <= 0)
			return nullptr;
		static int s_variant = -1;
		static unsigned s_gen, s_perfGen;
		static const ScopeReliefEntry *s_held;
		static const uint8_t *s_ptr;
		const uint8_t *p = At<uint8_t *>(kWeaponVariants)[variant & 0x1FF];
		if (variant == s_variant && p == s_ptr && s_gen == g_srlfCfgGen && s_perfGen == g_perfGen)
			return s_held;
		s_variant = variant;
		s_ptr = p;
		s_gen = g_srlfCfgGen;
		s_perfGen = g_perfGen;
		s_held = nullptr;
		const char *name = p && FastReadable(p, 8) ? *reinterpret_cast<const char *const *>(p) : nullptr;
		ReadCache rc;
		const size_t span = name ? rc.Span(name) : 0;
		if (!span || strnlen(name, span) >= span)
			return nullptr;
		const char *look = name;
		const char *seen[4] = {};
		for (int pass = 0; pass < 4 && look; pass++)
		{
			bool cycle = false;
			for (int k = 0; k < pass; k++)
				cycle |= _stricmp(seen[k], look) == 0;
			if (cycle)
				break;
			seen[pass] = look;
			for (int i = 0; i < g_srlfCount; i++)
				if (_stricmp(g_srlfEntries[i].weapon, look) == 0)
					s_held = &g_srlfEntries[i];
			if (s_held)
				break;
			const char *src = nullptr;
			for (int i = 0; i < g_srlfAliasCount; i++)
				if (_stricmp(g_srlfAliases[i].weapon, look) == 0)
					src = g_srlfAliases[i].source;
			look = src;
		}
		if (g_srlfDebug)
			Log("scope_relief: holding %s -> %s (tag '%s')", name, s_held ? s_held->weapon : "none", s_held ? s_held->tag : "-");
		return s_held;
	}

	SrlfRig *SrlfRigFor(uint8_t *dobj, const ScopeReliefEntry &entry)
	{
		const uint64_t models = *reinterpret_cast<uint64_t *>(dobj + kDObjModels);
		const int16_t numBones = *reinterpret_cast<int16_t *>(dobj + kDObjNumBones);
		SrlfRig *cur = g_srlfRig.load(std::memory_order_acquire);
		if (cur && cur->dobj == dobj && cur->models == models && cur->numBones == numBones && cur->cfgGen == g_srlfCfgGen &&
		    _stricmp(cur->cfgTag, entry.tag) == 0)
			return cur;
		SrlfRig &r = g_srlfRigs[g_srlfRigSlot];
		g_srlfRigSlot = (g_srlfRigSlot + 1) % 3;
		memset(&r, 0, sizeof(r));
		r.dobj = dobj;
		r.models = models;
		r.numBones = numBones;
		r.bone = -1;
		r.cfgGen = g_srlfCfgGen;
		strcpy_s(r.cfgTag, entry.tag);
		// IW8 tag priority: configured tag -> tag_front_lens -> tag_reticle_attach -> tag_reticle_attach2 -> tag_scope
		const char *candidates[5] = {entry.tag, "tag_front_lens", "tag_reticle_attach", "tag_reticle_attach2", "tag_scope"};
		for (int i = 0; i < 5; i++)
		{
			if (!candidates[i] || !candidates[i][0])
				continue;
			bool dup = false;
			for (int j = 0; j < i; j++)
				dup |= candidates[j] && _stricmp(candidates[j], candidates[i]) == 0;
			if (dup)
				continue;
			const uint32_t id = IkScr(candidates[i]);
			if (!id)
				continue;
			const int16_t b = IkBone(dobj, id);
			if (b >= 0 && b < numBones)
			{
				r.bone = b;
				strcpy_s(r.foundTag, candidates[i]);
				break;
			}
		}
		static int16_t s_parent[kIkMaxBones];
		if (r.bone >= 0 && numBones > 0 && numBones <= kIkMaxBones && IkBuildParents(dobj, numBones, s_parent))
		{
			for (int p = r.bone, depth = 0; p >= 0 && p < numBones && depth < 64; p = s_parent[p], depth++)
				r.needBits[p >> 5] |= 0x80000000u >> (p & 31);
		}
		if (r.bone >= 0)
			Log("scope_relief: viewmodel %p optic bone %d ('%s', cfg '%s')", dobj, static_cast<int>(r.bone), r.foundTag,
			    entry.tag[0] ? entry.tag : "(auto)");
		else if (g_srlfDebug)
			Log("scope_relief: viewmodel %p has no optic bone (tried '%s', tag_front_lens, tag_reticle_attach, tag_reticle_attach2, tag_scope)",
			    dobj, entry.tag);
		g_srlfRig.store(&r, std::memory_order_release);
		return &r;
	}

	void SrlfClearPublished(float adsFrac)
	{
		SvSetAdsFrac(adsFrac);
		SrlfSetShaderParams(0.0f, 0.0f, 1.0f, 0.0f, 0.92f, 0.24f, 0.045f, 0.35f);
	}

	void SrlfOff()
	{
		g_srlfDObj.store(nullptr, std::memory_order_release);
		g_srlfAdsForAa.store(false, std::memory_order_relaxed);
		g_srlfHavePrevNdc = false;
		g_srlfHavePrevAxis = false;
		g_srlfWalkX = g_srlfWalkY = 0.0f;
		g_srlfTurnX = g_srlfTurnY = 0.0f;
		g_srlfAnchorSeeded = false;
		g_srlfAnchorWeight = 0.0f;
		g_srlfAnchorDobj = nullptr;
		if (g_srlfEnable)
			SrlfClearPublished(0.0f);
	}

	// Latest published eye-relief offset/sway (extraClipPlane0.xy) when active, else (0, 0).
	void SrlfGetSway(float &outX, float &outY)
	{
		if (g_srlfEnable && g_srlfParam0 && g_srlfParam0[3] > 0.5f)
		{
			outX = g_srlfParam0[0];
			outY = g_srlfParam0[1];
			return;
		}
		outX = 0.0f;
		outY = 0.0f;
	}

	// Called from AfterViewWeaponAnim (game thread, once per frame).
	void SrlfFrame(uint8_t *ps, uint8_t *vm)
	{
		if (!g_srlfEnable || !ps || !vm)
		{
			if (g_srlfDObj.load(std::memory_order_relaxed))
				SrlfOff();
			return;
		}
		const float adsFrac = SrlfClamp(*reinterpret_cast<const float *>(ps + kPsAdsFraction), 0.0f, 1.0f);
		SvSetAdsFrac(adsFrac);
		const int variant = static_cast<int>(*reinterpret_cast<const uint64_t *>(ps + kPsWeapon) & 0x1FF);
		uint8_t *dobj = *reinterpret_cast<uint8_t **>(vm + kVmDObj);
		const ScopeReliefEntry *entry = (variant && dobj && g_ikHooked) ? SrlfHeldEntry(variant) : nullptr;
		if (!entry)
		{
			g_srlfDObj.store(nullptr, std::memory_order_release);
			g_srlfAdsForAa.store(false, std::memory_order_relaxed);
			SrlfClearPublished(adsFrac);
			return;
		}
		SrlfRig *rig = SrlfRigFor(dobj, *entry);
		if (!rig || rig->bone < 0)
		{
			g_srlfDObj.store(nullptr, std::memory_order_release);
			g_srlfAdsForAa.store(false, std::memory_order_relaxed);
			SrlfClearPublished(adsFrac);
			return;
		}
		g_srlfAdsForAa.store(adsFrac > 0.01f, std::memory_order_relaxed);
		const uint8_t *cg = ps - kCgPredictedPs;
		const uint8_t *rd = cg + 0x131CF0;  // refdef_t
		const int32_t w = *reinterpret_cast<const int32_t *>(rd + 0x0C);
		const int32_t h = *reinterpret_cast<const int32_t *>(rd + 0x10);
		const double now = GameNow();
		static double s_lastNow = -1.0;
		const float dtSec = s_lastNow < 0.0 ? 0.0f : static_cast<float>(SrlfClamp(now - s_lastNow, 0.0, 0.1));
		s_lastNow = now;
		const int next = 1 - g_srlfSnapIdx.load(std::memory_order_relaxed);
		SrlfFrameSnap &s = g_srlfSnaps[next];
		s.cfg = *entry;
		s.rd = rd;
		memcpy(s.viewOrg, rd + 0x88, sizeof(s.viewOrg));
		memcpy(s.viewAxis, rd + 0xA4, sizeof(s.viewAxis));
		memcpy(s.playerVel, ps + 0x3C, sizeof(s.playerVel));
		s.bobCycle = *reinterpret_cast<const int32_t *>(ps + 0x0C) & 0xFF;
		s.tanHalfFovX = *reinterpret_cast<const float *>(rd + 0x78);
		s.tanHalfFovY = *reinterpret_cast<const float *>(rd + 0x7C);
		s.aspect = (w > 0 && h > 0) ? static_cast<float>(h) / static_cast<float>(w) : (9.0f / 16.0f);
		s.adsFrac = adsFrac;
		s.dtSec = dtSec;
		s.frameSeq = ++g_srlfFrameSeq;
		s.valid = true;
		g_srlfSnapIdx.store(next, std::memory_order_release);
		g_srlfDObj.store(dobj, std::memory_order_release);
	}

	// Called from IkCalcSkelHook BEFORE DObjCalcSkel (under viewmodel DObj lock): ensure the optic bone & ancestors build.
	void SrlfForceBoneBits(uint8_t *obj, uint32_t *partBits)
	{
		const SrlfRig *rig = g_srlfRig.load(std::memory_order_acquire);
		if (!rig || rig->dobj != obj || rig->bone < 0)
			return;
		for (int k = 0; k < 12; k++)
			partBits[k] |= rig->needBits[k];
	}

	// Called from IkCalcSkelHook AFTER DObjCalcSkel (under viewmodel DObj lock).
	void SrlfAfterSkel(uint8_t *obj, const float *origin)
	{
		if (!g_srlfEnable)
			return;
		const SrlfRig *rig = g_srlfRig.load(std::memory_order_acquire);
		if (!rig || rig->dobj != obj || rig->bone < 0 || rig->models != *reinterpret_cast<uint64_t *>(obj + kDObjModels))
			return;
		if (!IkCalculated(obj, rig->bone))
			return;
		const SrlfFrameSnap &snap = g_srlfSnaps[g_srlfSnapIdx.load(std::memory_order_acquire)];
		if (!snap.valid)
			return;
		const float *pub = *reinterpret_cast<const float *const *>(obj + kDObjSkelMats);
		if (!pub)
			return;
		const float *m = pub + 8 * rig->bone;
		const float q2 = m[0] * m[0] + m[1] * m[1] + m[2] * m[2] + m[3] * m[3];
		if (!(q2 > 0.25f && q2 < 4.0f) || !std::isfinite(m[4]) || !std::isfinite(m[5]) || !std::isfinite(m[6]))
			return;

		const IkQ qLens = IkNorm({m[0], m[1], m[2], m[3]});
		const IkV3 lensFwd = IkRot(qLens, {1.0f, 0.0f, 0.0f});
		const IkV3 trans{m[4], m[5], m[6]};

		// Read current-frame refdef live at DObjCalcSkel time (SrlfFrame runs in AfterViewWeaponAnim BEFORE
		// CG_CalcViewValues updates refdef.view.org/axis, so snap.viewOrg lags by 1 full frame while moving!).
		float viewOrg[3], viewAxis[9];
		float tanX = snap.tanHalfFovX, tanY = snap.tanHalfFovY;
		if (snap.rd)
		{
			memcpy(viewOrg, snap.rd + 0x88, sizeof(viewOrg));
			memcpy(viewAxis, snap.rd + 0xA4, sizeof(viewAxis));
			const float lx = *reinterpret_cast<const float *>(snap.rd + 0x78);
			const float ly = *reinterpret_cast<const float *>(snap.rd + 0x7C);
			if (std::isfinite(lx) && lx > 0.05f && std::isfinite(ly) && ly > 0.05f)
				tanX = lx, tanY = ly;
		}
		else
		{
			memcpy(viewOrg, snap.viewOrg, sizeof(viewOrg));
			memcpy(viewAxis, snap.viewAxis, sizeof(viewAxis));
		}

		// Determine whether DObj+0x58 is world-relative (origin near refdef.view.org) or already camera-relative / local.
		const float ox = origin ? origin[0] : 0.0f, oy = origin ? origin[1] : 0.0f, oz = origin ? origin[2] : 0.0f;
		const float oMag2 = ox * ox + oy * oy + oz * oz;
		const float dxo = ox - viewOrg[0], dyo = oy - viewOrg[1], dzo = oz - viewOrg[2];
		const float oDistView2 = dxo * dxo + dyo * dyo + dzo * dzo;
		const bool worldSpace = (oMag2 > 1.0f) && (oDistView2 < 128.0f * 128.0f);

		IkV3 pView, axisFView;
		if (worldSpace)
		{
			const IkV3 d{trans.x - viewOrg[0], trans.y - viewOrg[1], trans.z - viewOrg[2]};
			const float *a = viewAxis;  // BO3 tmat33: fwd, left, up
			const IkV3 fwd{a[0], a[1], a[2]};
			const IkV3 right{-a[3], -a[4], -a[5]};
			const IkV3 up{a[6], a[7], a[8]};
			pView = {IkDot(d, right), IkDot(d, up), IkDot(d, fwd)};
			axisFView = {IkDot(lensFwd, right), IkDot(lensFwd, up), IkDot(lensFwd, fwd)};
		}
		else
		{
			// Camera-relative / viewmodel-local (+X fwd, +Y left, +Z up) -> (right, up, fwd)
			pView = {-trans.y, trans.z, trans.x};
			axisFView = {-lensFwd.y, lensFwd.z, lensFwd.x};
		}
		// Some optic tags face back toward the eye (-X); keep forward axis pointing downrange.
		if (axisFView.z < 0.0f)
			axisFView = {-axisFView.x, -axisFView.y, -axisFView.z};

		const ScopeReliefEntry &cfg = snap.cfg;
		const float zSafe = fmaxf(pView.z, 0.25f);
		const float tx = fmaxf(tanX, 0.05f);
		const float ty = fmaxf(tanY, 0.05f);
		const float ndcX = pView.x / (zSafe * tx);
		const float ndcY = pView.y / (zSafe * ty);

		// Reset steady-ADS auto-anchor when switching viewmodel/weapon/bone/config.
		if (g_srlfAnchorDobj != obj || g_srlfAnchorBone != rig->bone || g_srlfAnchorGen != rig->cfgGen ||
		    _stricmp(g_srlfAnchorWep, cfg.weapon) != 0)
		{
			g_srlfAnchorDobj = obj;
			g_srlfAnchorBone = rig->bone;
			g_srlfAnchorGen = rig->cfgGen;
			strcpy_s(g_srlfAnchorWep, cfg.weapon);
			g_srlfAnchorDist = cfg.focusDist;
			g_srlfAnchorTiltX = 0.0f;
			g_srlfAnchorTiltY = 0.0f;
			g_srlfAnchorSeeded = false;
			g_srlfAnchorWeight = 0.0f;
			g_srlfHavePrevAxis = false;
			g_srlfWalkX = g_srlfWalkY = 0.0f;
			g_srlfTurnX = g_srlfTurnY = 0.0f;
		}

		// 1. Physical tube angular misalignment (yaw/pitch of scope axis vs eye-to-lens ray)
		const float pLen = fmaxf(sqrtf(pView.x * pView.x + pView.y * pView.y + pView.z * pView.z), 1e-4f);
		const float rayX = pView.x / pLen;
		const float rayY = pView.y / pLen;
		const float rawTiltX = axisFView.x - rayX;
		const float rawTiltY = axisFView.y - rayY;

		// 2. IW8 motionT (advance prevNdc & sway phase only once per game frameSeq)
		const bool newFrame = (snap.frameSeq != g_srlfLastFrameSeq);
		const float dNdcX = g_srlfHavePrevNdc ? (ndcX - g_srlfPrevNdcX) : 0.0f;
		const float dNdcY = g_srlfHavePrevNdc ? (ndcY - g_srlfPrevNdcY) : 0.0f;
		const float rawFrameDelta = g_srlfHavePrevNdc ? sqrtf(dNdcX * dNdcX + dNdcY * dNdcY) : 0.0f;
		const float ndcMag = sqrtf(ndcX * ndcX + ndcY * ndcY);
		const float frameDelta = SrlfClamp((rawFrameDelta - 0.015f) / 0.085f, 0.0f, 1.0f);
		const float screenDelta = SrlfClamp((ndcMag - 0.06f) / 0.34f, 0.0f, 1.0f);
		const float motionT = fmaxf(frameDelta, screenDelta);

		// 3. Smooth hip -> ADS fadeInFrac (C1 smoothstep 0.10 -> 0.85)
		const float adsFrac = snap.adsFrac;
		const float fadeLin = SrlfClamp((adsFrac - 0.10f) / 0.75f, 0.0f, 1.0f);
		const float fadeIn = fadeLin * fadeLin * (3.0f - 2.0f * fadeLin);

		// Auto-anchor steady centered full-ADS eye distance and neutral optic tilt continuously (zero 1-frame snap).
		// Anchor freezes whenever the player is transitioning ADS, moving rapidly, or off-axis (recoil/rechamber).
		const float rawTiltMag = sqrtf(rawTiltX * rawTiltX + rawTiltY * rawTiltY);
		if (adsFrac >= 0.85f && ndcMag < 0.15f && rawFrameDelta < 0.08f)
		{
			if (!g_srlfAnchorSeeded)
			{
				g_srlfAnchorDist = pLen;
				if (rawTiltMag < 0.25f)
				{
					g_srlfAnchorTiltX = rawTiltX;
					g_srlfAnchorTiltY = rawTiltY;
				}
				g_srlfAnchorSeeded = true;
				// Note: g_srlfAnchorWeight stays 0.0f on the seed frame -> ZERO discontinuity!
			}
			else if (newFrame && snap.dtSec > 0.0f)
			{
				const float a = SrlfClamp(snap.dtSec * 1.0f, 0.0f, 0.15f);
				g_srlfAnchorDist = SrlfLerp(g_srlfAnchorDist, pLen, a);
				if (rawTiltMag < 0.25f)
				{
					g_srlfAnchorTiltX = SrlfLerp(g_srlfAnchorTiltX, rawTiltX, a);
					g_srlfAnchorTiltY = SrlfLerp(g_srlfAnchorTiltY, rawTiltY, a);
				}
				g_srlfAnchorWeight = fminf(1.0f, g_srlfAnchorWeight + snap.dtSec * 3.0f);
			}
		}

		const float tiltErrX = rawTiltX - g_srlfAnchorTiltX * g_srlfAnchorWeight;
		const float tiltErrY = rawTiltY - g_srlfAnchorTiltY * g_srlfAnchorWeight;
		const float tiltMag = sqrtf(tiltErrX * tiltErrX + tiltErrY * tiltErrY);
		const float dynamicActivity = SrlfClamp(
			fmaxf(frameDelta, fmaxf(screenDelta * 0.75f, (tiltMag - 0.03f) / 0.12f)), 0.0f, 1.0f);
		const float tubeInRadii = fminf(cfg.tubeLength / fmaxf(cfg.lensRadius, 0.1f), 4.0f);
		const float effTiltGain = cfg.tiltGain * SrlfLerp(1.0f, 1.8f, dynamicActivity);
		// Physical tube misalignment is already isotropic in circular lens-radius space (do not squash Y by aspect).
		const float geomOffX = -tiltErrX * tubeInRadii * effTiltGain;
		const float geomOffY = -tiltErrY * tubeInRadii * effTiltGain;

		// 4. IW8 dual-frequency procedural ping-pong micro-sway (1.3 / 1.1)
		const float swayAmp = SrlfLerp(cfg.idleSwayAmp, cfg.moveSwayAmp, motionT);
		const float swayFreq = SrlfLerp(cfg.idleSwayFreq, cfg.moveSwayFreq, motionT) * (newFrame ? snap.dtSec : 0.0f);
		if (newFrame)
		{
			g_srlfLastFrameSeq = snap.frameSeq;
			g_srlfPrevNdcX = ndcX;
			g_srlfPrevNdcY = ndcY;
			g_srlfHavePrevNdc = true;
			g_srlfPhaseX = fmodf(g_srlfPhaseX + swayFreq * 1.3f, 1.0f);
			g_srlfPhaseY = fmodf(g_srlfPhaseY + swayFreq * 1.1f, 1.0f);

			// 4b. Very subtle ADS walk/strafe & camera-rotation scope-wall inertia (exponentially damped, never aggressive).
			const float dt = snap.dtSec;
			if (dt > 1e-4f && dt < 0.2f)
			{
				const IkV3 curFwd{viewAxis[0], viewAxis[1], viewAxis[2]};
				const IkV3 curRight{-viewAxis[3], -viewAxis[4], -viewAxis[5]};
				const float vRight = snap.playerVel[0] * curRight.x + snap.playerVel[1] * curRight.y;
				const float vFwd = snap.playerVel[0] * curFwd.x + snap.playerVel[1] * curFwd.y;
				const float walkStrafe = SrlfClamp(vRight / 85.0f, -1.0f, 1.0f);
				const float walkSpeed = SrlfClamp(sqrtf(vRight * vRight + vFwd * vFwd) / 85.0f, 0.0f, 1.0f);
				const float bobRad = static_cast<float>(snap.bobCycle) * (6.2831853f / 256.0f);
				const float targetWalkX = (-walkStrafe * 0.095f + sinf(bobRad) * walkSpeed * 0.048f) * fadeIn;
				const float targetWalkY = (-fabsf(sinf(bobRad)) * walkSpeed * 0.036f) * fadeIn;
				const float aWalk = 1.0f - expf(-dt * 9.0f);
				g_srlfWalkX = SrlfLerp(g_srlfWalkX, targetWalkX, aWalk);
				g_srlfWalkY = SrlfLerp(g_srlfWalkY, targetWalkY, aWalk);

				float targetTurnX = 0.0f, targetTurnY = 0.0f;
				if (g_srlfHavePrevAxis)
				{
					const IkV3 prevRight{-g_srlfPrevAxis[3], -g_srlfPrevAxis[4], -g_srlfPrevAxis[5]};
					const IkV3 prevUp{g_srlfPrevAxis[6], g_srlfPrevAxis[7], g_srlfPrevAxis[8]};
					const float dYaw = IkDot(curFwd, prevRight);
					const float dPitch = IkDot(curFwd, prevUp);
					if (dYaw * dYaw + dPitch * dPitch < 0.5f)
					{
						const float yawRate = dYaw / dt;
						const float pitchRate = dPitch / dt;
						targetTurnX = -tanhf(yawRate * 0.25f) * 0.20f * fadeIn;
						targetTurnY = -tanhf(pitchRate * 0.25f) * 0.16f * fadeIn;
					}
				}
				const float aTurn = 1.0f - expf(-dt * 8.0f);
				g_srlfTurnX = SrlfLerp(g_srlfTurnX, targetTurnX, aTurn);
				g_srlfTurnY = SrlfLerp(g_srlfTurnY, targetTurnY, aTurn);
			}
			memcpy(g_srlfPrevAxis, viewAxis, sizeof(g_srlfPrevAxis));
			g_srlfHavePrevAxis = true;
		}
		const float swayX = sinf(g_srlfPhaseX * 6.2831853f) * swayAmp;
		const float swayY = sinf(g_srlfPhaseY * 6.2831853f) * swayAmp;
		float inertiaX = g_srlfWalkX + g_srlfTurnX;
		float inertiaY = g_srlfWalkY + g_srlfTurnY;
		const float inertiaMag = sqrtf(inertiaX * inertiaX + inertiaY * inertiaY);
		if (inertiaMag > 0.24f)
		{
			const float sc = 0.24f / inertiaMag;
			inertiaX *= sc;
			inertiaY *= sc;
		}

		// 5. IW8 screen-offset drift + physical tube tilt + dynamic circular clamp.
		// At steady centered ADS, keep the sight picture clean (adsMaxMove). During bolt-action rechambering, recoil,
		// flicks, heavy sway, or ADS transitions, expand the allowed shift so the shadow crescent sweeps naturally
		// across the lens instead of being crushed at 0.28.
		const float adsGain = SrlfLerp(0.05f, 0.22f, motionT);
		const float gain = SrlfLerp(2.0f, adsGain, fadeIn);
		const float dynAdsMax = fminf(0.70f, fmaxf(cfg.adsMaxMove * 2.4f, 0.50f));
		const float effAdsMax = SrlfLerp(cfg.adsMaxMove * 0.55f, dynAdsMax, dynamicActivity);
		const float maxMove = SrlfLerp(cfg.hipMaxMove, effAdsMax, fadeIn);
		const float yAspect = cfg.mulAspect ? snap.aspect : 1.0f;
		float offX = -2.0f * ndcX * gain + geomOffX + inertiaX;
		float offY = -2.0f * ndcY * gain * yAspect + geomOffY + inertiaY;
		const float offLen = sqrtf(offX * offX + offY * offY);
		if (offLen > maxMove)
		{
			const float sc = maxMove / fmaxf(offLen, 1e-6f);
			offX *= sc;
			offY *= sc;
		}

		// 6. Eye-distance reliefScale (1.0 focused -> outOfFocusScale out of focus; shader computes rPup = pupilRadius / reliefScale).
		// Anchor at steady full-ADS distance once learned; clamp steady focusScale <= 1.0 so optics like la_juliet
		// (focusScale 1.05) don't clip their UI3D corners at rest. Out-of-focus / hip-to-ADS INCREASE reliefScale
		// (narrowing the exit pupil), matching IW8.
		const float refDist = SrlfLerp(cfg.focusDist, g_srlfAnchorDist, g_srlfAnchorWeight);
		const float focusRange = fmaxf(cfg.outOfFocusDist * 0.45f, 6.0f);
		const float fLin = SrlfClamp(fabsf(pLen - refDist) / focusRange, 0.0f, 1.0f);
		const float focusT = fLin * fLin * (3.0f - 2.0f * fLin);
		const float steadyScale = fminf(cfg.focusScale, 1.0f);
		const float outScale = fmaxf(cfg.outOfFocusScale, 1.65f);
		const float entryScale = SrlfLerp(1.55f, 1.0f, fadeIn);
		const float inertiaScale = 1.0f + fminf(inertiaMag, 0.24f) * 0.25f;
		const float reliefScale = fmaxf(entryScale, fmaxf(inertiaScale, SrlfLerp(steadyScale, outScale, focusT * fadeIn)));

		// 7. Publish (aligned float stores, main view only; geomOffY is already isotropic in circular lens space).
		const float x0 = offX + swayX;
		const float y0 = offY + swayY;
		SvSetAdsFrac(adsFrac);
		SrlfSetShaderParams(x0, y0, reliefScale, 1.0f, cfg.pupilRadius, cfg.penumbraWidth, cfg.chromaStrength, cfg.parallaxScale);

		static double s_lastLog;
		if (g_srlfDebug && newFrame)
		{
			const double now = GameNow();
			if (now - s_lastLog > 0.5)
			{
				s_lastLog = now;
				Log("scope_relief: %s (%s, %s) ads %.2f fade %.2f pView (%.2f %.2f %.2f) refD %.2f (w=%.2f) axisF (%.2f %.2f %.2f) "
				    "ndc (%.3f %.3f) tilt (%.3f %.3f) motion %.2f dyn %.2f off (%.3f %.3f) scale %.2f",
				    cfg.weapon, rig->foundTag, worldSpace ? "world" : "local", adsFrac, fadeIn, pView.x, pView.y, pView.z,
				    refDist, g_srlfAnchorWeight, axisFView.x, axisFView.y, axisFView.z, ndcX, ndcY, tiltErrX, tiltErrY,
				    motionT, dynamicActivity, x0, y0, reliefScale);
			}
		}
	}

	void InstallScopeRelief()
	{
		if (!g_srlfEnable)
			return;
		g_srlfConfiguredAtStart = true;
		Log("scope_relief: enabled (%d weapon(s), %d alias(es), skel hook %s, params hook %s, debug %d)", g_srlfCount,
		    g_srlfAliasCount, g_ikHooked ? "in" : "MISSING", g_scopeParamsInstalled ? "in" : "MISSING", g_srlfDebug);
	}
}
