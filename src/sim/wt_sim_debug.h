/* weapon_tech_sim.dll's one export outside Apex's ABI (include/apex_sim.h): the simulation's inner state after the last
 * apex_sim_step, for the test program and the timeline CSV (weapon_tech_sim_test.exe). Apex never calls it. Same rules as
 * the ABI structs: `size` first (filled by the caller), nothing written past it. */
#pragma once
#include <stdint.h>

typedef struct WtSimDebug
{
	uint32_t size;
	int32_t kickShot;         /* WopWeapon::kickShot: this burst's shot number (FireRecoilHook) */
	int32_t sustained;        /* WopWeapon::sustained (UpdateWop) */
	uint32_t kickSeed;        /* WopWeapon::kickSeed: the IW8 LCG state after the last shot */
	double now;               /* the simulation clock (s): kSimEpoch at reset, + every dt */
	float firedView[2];       /* the last shot's view kick velocity (pitch, yaw deg/s), as Iw8KickFire got it */
	float firedGun[2];        /* the last shot's gun kick velocity */
	float viewVel[2], viewKick[2];  /* WopWeapon::viewKick vel / angles: the view spring (= cg kickAngles in game) */
	float gunVel[2], gunKick[2];    /* WopWeapon::gunKick vel / angles: the gun spring */
	float wopViewOrigin[3], wopViewAngles[3], wopWeaponOrigin[3], wopWeaponAngles[3];  /* UpdateWop's raw outputs */
} WtSimDebug;

#ifdef __cplusplus
extern "C" {
#endif
/* Returns 0 and fills `out` (up to out->size), non-zero when sim or out is NULL or out->size < 8. */
typedef int (*WtSimDebugFn)(void *sim, WtSimDebug *out);
#ifdef __cplusplus
}
#endif
