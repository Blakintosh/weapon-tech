# weapon_tech_sim.dll: the kick in Apex's preview

Apex (the replacement for Treyarch's Asset Property Editor) edits weapon-tech's `wt*` keys and can animate a weapon's
viewmodel preview with them. It does that through one native module per extension, behind Apex's preview-simulator
interface (`include/apex_sim.h`, ABI version 1). `weapon_tech_sim.dll` is weapon-tech's: given one weapon's effective
`wt*` values, it reports, step by step, how weapon_tech.dll's IW8 recoil moves the view and the gun.

It runs the DLL's own maths. `src/sim/apex_sim.cpp` includes `bo3_iw8kick.h`, `bo3_wop.h` and `wt_cfgv2.h` as they are;
nothing of them is copied. The only code of its own is the glue that, in game, sits in `bo3_additive.h`'s hooks and
reads or writes engine memory: it is mirrored in a few dozen lines, each block citing the lines it mirrors.

| File | What |
|---|---|
| `include/apex_sim.h` | Apex's interface header, copied unmodified from Apex (`docs/plugin-abi/apex_sim.h`) |
| `src/sim/engine_stub.h` | what the two maths headers need from their includer: CRT includes, nothing else |
| `src/sim/apex_sim.cpp` | the module: key reading, the hook glue, the ABI |
| `src/sim/wt_sim_debug.h` | the one export outside the ABI (`weapon_tech_sim_debug`), for the tests and the CSV |
| `src/sim/sim_test.cpp` | `weapon_tech_sim_test.exe`: the checks, and timeline CSVs |
| `build_sim.ps1` | builds both, checks the imports, runs the tests |
| `kit/apex/extension.json` | the manifest Apex reads, generated (below) |
| `tools/gen_apex_manifest.py` | generates the manifest from the key table and guards its coverage |
| `tools/wtenabled.patch` | proposed change to `wt_cfgv2.h` for the `wtEnabled` switch (not applied) |

End users: `docs/APEX_EXTENSION.md`.

## Building

```
.\build_sim.ps1                         # build\sim\weapon_tech_sim.dll, weapon_tech_sim_test.exe, the tests, the CSV
.\build_sim.ps1 -NoTest                 # build only
.\build_sim.ps1 -Src <checkout>\src     # the maths headers from another checkout (see "After a header changes")
.\build_sim.ps1 -Out <dir>
```

Same toolchain discovery as `build.ps1` (vswhere, then `vcvars64.bat`; `VCVARS` overrides), same flags:
`cl /nologo /O2 /MT /EHsc /std:c++17 /LD`. The script fails if the DLL imports anything but system DLLs (it imports
`KERNEL32.dll` only: no VC++ redistributable, nothing of BO3) or if a test fails. It never builds or touches
`weapon_tech.dll` and never runs the game.

## How Apex finds it

An Apex extension is a folder, `%AppData%\Apex\extensions\<id>\`, with `extension.json` and optionally one module beside
it. weapon-tech's id is `weapon-tech`; the manifest names the module:

```
%AppData%\Apex\extensions\weapon-tech\
    extension.json        { "apexSchema": 1, "id": "weapon-tech", ..., "simulator": { "module": "weapon_tech_sim.dll" } }
    weapon_tech_sim.dll
```

The manifest is `kit/apex/extension.json`, generated (see "The manifest"). `apex_sim_info` reports id `weapon-tech` (it
must match the manifest) and version `<WT_VERSION_STRING>-sim`. Apex asks
the user once before it first loads the DLL (naming the extension and the file), remembers the answer by the file's
hash and asks again when the hash changes, so every rebuild is asked about again.

## What one step does

Apex calls `apex_sim_create` with the weapon's values as its form shows them (its own, else its GDT parent's, else the
manifest default), then
`apex_sim_step` per frame with `dt`, `ads` (0..1) and the rounds fired. In order:

1. **Keys -> state** (create only). The values are written as a `[weapon:apex_preview]` section and run through
   `wtc_normalise` (`wt_cfgv2.h`), exactly as the game reads a `[weapon:]` section; the resulting `wop_*` lines go to
   `ParseWop` (`bo3_wop.h`) through `ParseWeaponLine`'s key list, and the `cam_shake=` line through a mirror of
   `ParseCameraLine`'s per-weapon branch. A line the parser refuses is skipped, as in game, and the note names it by
   the form's label ("Kick row 10"). Empty values are left out, and so is `wtSource`: Apex passes this weapon's values,
   not the other weapon's, so the preview doesn't follow Recoil from (a weapon with nothing else says so).
2. **Clock.** `now += dt`. The clock starts at 100 s on create and on `apex_sim_reset`.
3. **Shots** (mirrors `FireRecoilHook`). For each round: a new burst if the last shot was more than
   `1.5 * fireTime + 0.05` s ago; shot number + 1; hip or ADS sets by `ads >= 0.0001` (`bg_viewAndGunKickAdsFrac`);
   `WopShotKick` picks the set (highest `bullet <= shot`, a tie goes to the later row), draws two values from the IW8
   LCG (`kickSeed`, `0x1234567` per weapon) and applies the kick percent; `Iw8KickFire` gives the view, then the gun,
   spring its velocity.
4. **Frame** (mirrors `ApplyWeaponOffsets`). `UpdateWop` with the virtual clip (each round is a one-round drop) and
   the clamped ADS fraction: sustained fire, hold / kick / snap-decay / ADS / always-on curves, full-auto ramp, the
   four pattern shapes, the rotation-offset pivot. Then the springs over `frame = now - last frame` (at most 0.2 s):
   view with the hip or ADS set (`ads > 0.5`) in 5 ms substeps with the remainder carried, gun with every parameter
   lerped hip -> ADS in 5 ms substeps and a shorter last one.
5. **Outputs** (mirror `ViewAxisHook` and `GunHookWork`):
   - `viewAngles` = view spring angles (pitch, yaw; cg `kickAngles` in game) + VIEW_ANGLES patterns x `cam_shake`
     (pitch/yaw, roll; with pitchUp the pattern pitch is `-|pitch|`);
   - `viewOrigin` = VIEW_ORIGIN patterns x `cam_shake` origin, in view axes (forward, left, up);
   - `gunAngles` = WEAPON_ANGLES patterns + gun spring + tilt (`pitch*P, yaw*Y, roll = yaw*R`, factors lerped
     hip -> ADS);
   - `gunOrigin` = WEAPON_ORIGIN patterns + the patterns' and the tilt's pivot terms.

   Units and signs are the engine's: degrees, inches; negative pitch is up, positive yaw is left.

### Keys and where they go

| Key | Cfg line (wt_cfgv2.h) | Used by |
|---|---|---|
| `wtFireTimeMs` | `wop_weapon` | burst reset window, sustained fire, full-auto ramp, shot-decay curves |
| `wtKickPct` | `wop_kickpct` | per-shot percent, step start -> 1 -> end (`WopShotKick`) |
| `wtKick1..24` | `wop_kick` | kick sets: `ads,gun,bullet,dir,dev,sMin,sMax,pitchScale` (pitchScale unused, as in IW8) |
| `wtSpringViewHip/Ads`, `wtSpringGunHip/Ads` | `wop_spring` | the springs (`accel,retAccelScale,retSpeedCurveScale,maxPitch,maxYaw`) |
| `wtTilt` | `wop_tilt` | gun tilt (needs a gun spring) |
| `wtWopCurve*` | `wop_curve` 0..5 | pattern curves |
| `wtWop1..16` | `wop` | offset patterns |
| `wtCamShakeAngles/Roll/Origin/PitchUp` | `cam_shake` | view pattern scales; unset parts are the global default 1, 1, 1, 0 |
| `wtKickReturn/Maintain/NoDampening` | `wop_kickreturn` | parsed; only the note uses it (kick return isn't simulated) |
| `wtRecoil` | (gate) | off: create fails, the weapon has no kick (the form shows the switch only while it is off) |
| `wtCameraFree`, `wtSway*`, others | | not used: not recoil, or nothing to animate here |

## Supported and unsupported

`ApexSimOutput.supported` says which outputs are weapon_tech.dll's alone for the current ADS mode. An output that isn't
is set to 0 (not half of it) and the note says what to do about it.

| Output | Supported when | Otherwise, in game |
|---|---|---|
| `VIEW_ANGLES` | a view spring (`wtSpringView*`) and a view kick set for this mode that the first shot reaches (`ads` matching `ads >= 0.0001`, `gun` 0, `bullet <= 1`) | the game's own recovery runs (on the game's kick, or on ours without a spring): not simulated |
| `GUN_ANGLES` | a gun spring and a gun kick set for this mode reached by shot 1 | the game's own gun kick or recovery: not simulated |
| `VIEW_ORIGIN` | always (patterns only) | |
| `GUN_ORIGIN` | always (patterns, pattern pivots, tilt pivot) | |

`apex_sim_create` returns NULL with a message when there is nothing to simulate: no keys, `wtRecoil` off, no
`wtKick*` / `wtWop*` / `wtSpring*` (naming the Recoil from weapon when that is all there is), kick sets without any
spring or pattern (the game's own recovery takes them), or nothing readable.

"The game's own" is what `FireRecoilHook` leaves in place: without a spring, a kick set's velocity goes to the game's
recovery; without a set for the mode, the shot keeps the game's kick. Which GDT fields those are isn't proven from the
hook, so no message names one.

### Notes and messages

Every note and create message uses the labels of the Apex form (`kit/apex/extension.json`), never a `wt*` key, and the
note is short enough that three parts fit its 160 bytes:

| When | Says |
|---|---|
| no spring, kick rows | Set a View and a Gun spring to see the kick: the game's own recovery isn't simulated |
| no spring, no kick rows | Add Kick rows and springs to see the kick: the game's own kick isn't simulated |
| one side's spring missing | Set a Gun spring to see the gun kick: the game's own recovery isn't simulated |
| no row for this mode from shot 1 | Add an ADS view Kick row from shot 1 to see the view kick (Hip / ADS, view / gun, as Applies to says them) |
| a refused value | Kick row 10 can't be read: skipped, as in game (also Patterns row N, View spring (hip), Curve: kick, ...) |
| a noise or spline pattern | Noise varies per burst in game, not here |
| kick return keeps part of the kick | Kick return: aim kept isn't shown |
| create: nothing set | Nothing to preview yet: add a Kick row and a View or Gun spring, or offset patterns |
| create: only Recoil from | The recoil comes from `<weapon>` (Recoil from), which the preview doesn't follow: preview that weapon instead |
| create: kick rows only | Set a View or Gun spring to see the kick: without one the game's own recovery takes it, which isn't simulated |
| create: Recoil settings off | Recoil settings is off for this weapon (Weapon tech section), so there is nothing to preview |

`FormLabel` in `apex_sim.cpp` holds the labels; change it with the generator's labels.

Not simulated at all, for any weapon:

- **Kick return** (`wop_kickreturn`, off by default): it moves the player's own aim from their mouse / stick input
  and is gated by the global switch. With no input and `wtKickMaintain` 0 it changes nothing; with a maintain fraction
  the game keeps that part of the kick in the aim and the preview doesn't (the note says so).
- **Values Apex doesn't pass**: the global `cam_shake=` (the default 1,1,1,0 is assumed), `wop_kick_consts=legacy`
  (the PDB constants are used), `[features] kick / camera = off`, `wop_debug*`.
- **BO3's ADS aim-kick quartering** on weapons whose weaponDef byte `+0xEBF` is set (a GDT setting the module doesn't
  see; weapon_tech.dll turns kick return off for them).
- `camera_free` (needs a `tag_camera` animation), sway, locomotion, additives: other features.

## Determinism

Every run of the same script gives the same bits. The kick LCG starts at `0x1234567` on create and reset. In game it is
set once per process and runs on across bursts, so only the first burst after the game starts matches it. The noisy
sine pattern seeds from the burst's start time and the random spline from the ADS start time, both in ms of the clock;
here the clock starts at 100 s on every reset, so the script fixes them (the explicit seed). In game they differ from
burst to burst, and the note says so for weapons that have such a pattern.

Two choices where the game has no single answer: the first step after create / reset integrates its `dt` (the weapon
counts as held; the game's first frame after a weapon switch integrates 0), and a step's shots are fired at the step's
time before the springs advance over its `dt`, as `CG_FireWeapon` runs before the anim hook within a game frame.

## What is the same source and what is reviewed

Same source (compiled from the headers): the key normalisation, `ParseWop`, the kick set choice, the LCG, the kick
percent, the polar velocity, `Iw8KickFire`, both spring integrators and their substeps, `UpdateWop` (curves, patterns,
full-auto, spline, pivots), `WopAnglesToAxis`.

Reviewed only (mirrored glue in `apex_sim.cpp`): the burst-reset rule and shot counting, the order view-then-gun of the
draws, the hip/ADS choice for the view spring and the gun lerp, the 0.2 s frame clamp, the output composition (spring +
patterns + tilt, cam_shake), the cam_shake line reading. `weapon_tech_sim_test.exe` checks the glue against the headers
called directly (velocities and LCG state over 30 shots, spring angles over 400 uneven frames at five ADS values, tilt
and pivot) and against hand-worked values (set choice, kick percent, burst window, cam_shake), but those checks share
the reading of the hook code with the glue: a misreading would be in both.

## Comparing with the game

The test program writes `build\sim\timeline_charlie9.csv` (smg_charlie9_kar_zm from zm_karelia, 144 fps: hip burst of
10, ADS in, ADS burst of 20, settle). For your own weapon:

```
build\sim\weapon_tech_sim_test.exe build\sim\weapon_tech_sim.dll --timeline my_gun.txt my_gun.csv [steps.csv]
```

`my_gun.txt` is the weapon's `[weapon:<name>]` body (`key = value` lines). `steps.csv` is optional: one
`dt,ads,shots` per line; without it the built-in script runs at 144 fps with the gun's fire time.

In game, set `perf_hotlog=1` (live) and lock the frame rate to the script's (`com_maxfps 144`). weapon_tech.log then has:

| Log line | CSV columns | Expect |
|---|---|---|
| `additive: kick shot N ads A view vel (p y) gun vel (p y)` (shots 1-3 and every 10th) | `kickShot`, `firedViewP/Y`, `firedGunP/Y` (with a spring the logged vel is the fired one) | equal to the printed 0.1, for the first burst of that weapon after the game starts, shots fired in the same mode (the LCG state carries over between bursts in game) |
| `additive: kickAngles pitch p yaw y ...` (every 0.1 s while firing) | `viewKickP`, `viewKickY` | close; frame and shot timing differ from the script |
| `additive: wop ads A gunAng ... gunOrg ... viewAng ... viewOrg ...` | `wopGunAng*`, `wopGunOrg*`, `wopViewAng*`, `wopViewOrg*` (raw, before cam_shake, spring and tilt) | close for the deterministic patterns; noise patterns differ |

The `out*` columns are what Apex draws: the sums above.

## After a header changes

The DLL picks up `bo3_wop.h`, `bo3_iw8kick.h`, `wt_cfgv2.h` and `wt_version.h` from `-Src` (this checkout's `src` by
default), so a change to the maths is a rebuild: `.\build_sim.ps1 -Src <checkout>\src`. The tests compare the DLL with
the same headers, so they pass after a maths change unless the glue no longer fits. The glue needs a look when:

- `FireRecoilHook`, `ApplyWeaponOffsets`, `GunHookWork`, `ViewAxisHook`, `ParseCameraLine` / `CamShake` or
  `ParseWeaponLine`'s `wop_*` key list change in `bo3_additive.h` (the comments in `apex_sim.cpp` cite each block);
- `WopWeapon`, `WopKick` or `Iw8KickParams` fields are renamed (a compile error) or change meaning;
- a new `wt*` recoil key appears in `kWtcTails` / `kWtcComposite` (wt_cfgv2.h already maps it; check whether the glue
  must use it).

Any new or changed `wt*` key also needs `python tools/gen_apex_manifest.py`: its guard fails until the key has data in
the generator (or a reason in `EXCLUDED`), and `package.ps1` refuses a stale manifest.

## The manifest

weapon-tech owns the manifest and generates it from its own key table, so the two can't drift:

```
python tools/gen_apex_manifest.py            # writes kit/apex/extension.json
python tools/gen_apex_manifest.py --check    # writes nothing; fails if it is stale or the guard fails
```

It reads `kWtcTails`, `kWtcComposite` and `kWtcLists` from `wt_cfgv2.h`, the version from `wt_version.h`, and from
`docs/CONFIG_REFERENCE.md` the `[weapon:<name>]` table (row counts such as `wtKick1 ... wtKick24` become the tables'
`max`), the `[features]` table and the per-line formats (`wop_spring=<weapon>,<gun>,<ads>,accel,...`). How each key
looks in Apex (kind, label, range, default, choices, parts) is the generator's data, each constraint citing the doc or
source line it comes from; where neither says, the field has no range or default. A default is given only where
writing the key with it configures weapon_tech.dll as leaving it out does, because a build tool reading the `.gdtx`
falls back to the manifest default; a part never has one, since the game reads each of those values with one `sscanf`
that needs every field.

The form, in order: **Weapon tech** (Enabled; the group switches show only while off), **Recoil** (Recoil from, Fire
time, Burst kick scale, the Kick table with Applies to combining `ads` and `gun`), **Recoil recovery** (the springs and
gun roll in named parts), **Animation layers**, **Inspect & reloads**, then **Offset patterns** and **More**, which fold
away until they hold a value. Labels are modder words; Apex shows each key beside its label. Every key of the table is
in the form: nothing was provably dead (the group switches switch groups off, Pitch scale is a required field, the
layer roots and the jog / idle-active slots can't be inferred), so `EXCLUDED` is empty.

Top-level members: `title` (Weapon tech), `offNotice`, `export` (Copy as weapon_tech.cfg, a `[weapon:<asset>]`
section) and `notice`, the interim line "The game doesn't read these yet. Copy this weapon's section into
weapon_tech.cfg." It is the generator's `INTERIM_NOTICE`: set it to `None` and regenerate when the map build reads the
`.gdtx` (a linker patch for that is being developed separately).

The guard fails when a `wt*` key of the header or the docs table is neither in the data nor in `EXCLUDED` (with its
reason), when the data has a key the table doesn't (`PENDING` holds `wtEnabled` until `tools/wtenabled.patch` lands),
when the docs table and the header disagree, when a group switch comes after a key it switches off (`wt_cfgv2.h` drops
only keys that follow it, and the export and the `.gdtx` keep the manifest's order), or when a value in parts or the
kick or pattern table doesn't cover its documented cfg line field for field (the count, and the names where the docs
give them; the manifest's header lists each mapping). The manifest's header comment also lists what the format can't
express (the required but unused Pitch scale, the old layer keys that can't be table rows, labelled `wtWop#` rows,
comma-joined `wtInterrupt#` rules, the presence switch `wtAmmoHideReverse`).

Run it after any change to the key table; `package.ps1` refuses a stale manifest.

## Shipping it

`tools/package.ps1` runs `build_sim.ps1` after `build.bat` (a failing test stops the release), checks the manifest with
`gen_apex_manifest.py --check`, and ships `apex\weapon-tech\extension.json` + `weapon_tech_sim.dll` in the zip (not
`kit\apex\` a second time); INSTALL.txt points at `docs\APEX_EXTENSION.md`. Users copy the folder to
`%AppData%\Apex\extensions\`, or run `kit\install.bat <map> -Apex`, which copies it from the release (or, in a
checkout, `kit\apex\extension.json` and `build\sim\weapon_tech_sim.dll`). Apex asks before the DLL first loads either
way.

## wtEnabled

Apex turns the extension on per weapon with `wtEnabled` (`enabledBy`; default off, inherited from the parent).
`tools/wtenabled.patch` (not applied) makes `wt_cfgv2.h` consume it: off drops the whole `[weapon:]` section and its
guns-list overrides, absent or on reads the section as today; it also applies the group switches (`wtRecoil` ...) at
the section's end, so a compiler writing keys in sorted order doesn't lose them. The GDT compiler should write a
`[weapon:<name>]` section only for weapons it is on for. The patch's header has the details and what was checked.
