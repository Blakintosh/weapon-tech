// What bo3_iw8kick.h and bo3_wop.h need from their includer when they are built outside weapon_tech.dll.
//
// In the DLL they come after bo3_zone.h / bo3_build.h (bo3_additive.h), which bring in the CRT. The two headers use
// nothing of the engine: no addresses, no game structs, only the CRT (strcmp, strcpy_s, sscanf_s, uint32_t, INT32_MIN,
// sinf). So the "engine stub" for them is just these includes; nothing is declared or faked. Only the simulator
// (src/sim) includes this file; weapon_tech.dll never does.
#pragma once
#include <cmath>
#include <cstdint>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
