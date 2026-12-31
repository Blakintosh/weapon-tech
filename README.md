# weapon_tech

> **Alpha.** Things will change between builds, and some features have only been tried on a handful of maps and guns. Use at your own risk.

`weapon_tech.dll` brings modern Call of Duty weapon feel to Black Ops III custom maps. It adds recoil and empty-state
animation layers, MW2019-style kick and sway, inspects, akimbo per-hand animation, and more. Everything is driven by
one text file, `weapon_tech.cfg`.

- **Works on both PC builds:** BO3 Enhanced and the standard retail exe. On any other exe it does nothing.
- **Standalone:** load via Lua, it just works.
- **Opt-in:** each feature only switches on for the guns you list in the cfg. Guns you don't mention behave exactly
  as stock BO3.

## What it can do

| Feature | What you get |
|---|---|
| **Additive layers & akimbo** | Recoil, live round count (bullets) and empty-gun pose (bolt back, slide locked) as additive layers, plus per-hand akimbo empty/bullet layers |
| **Ammo hide & round guard** | Spent rounds disappear from see-through mags and belts as you fire, come back on reload, and stray far-parked rounds stay hidden |
| **IW8 kick, recoil & ADS fire scalar** | MW2019 weapon-offset patterns, view/gun kick springs, kick return, camera shake, and IW7/IW8 per-weapon ADS fire-time scalars (stacks with Double Tap) |
| **Idle, locomotion & sway** | MW2019 `idle_active`, walk and jog loops synced to view bob, and advanced sway / stance pivots |
| **MW additive sprints & hand poses** | MW2019/MWII additive `in`/`loop`/`out` sprints (with opt-in rechamber-in-sprint + ADS fade) and per-hand attachment pose layers driven by `fingers_*` notes |
| **Inspect & last shot** | Inspect key with separate empty-gun inspect and optional HUD hide; automatic empty lock after last round |
| **Reloads & rechamber** | Segmented empty reloads (MW2019 / MWII), count reloads, standard-mag Speed Cola fast & ADS reloads (global toggle), hip/ADS rechamber blend, and baked-sprint rechamber layer |
| **Gestures** | Left-arm override gestures with `_rhand` gun additives, MW-style offhand grenade throws, and slide gestures |
| **Melee & interrupts** | Empty-gun melee/raise fix, rapid empty melee, and early raise/reload/rechamber interrupts at notetracks or timers |
| **MW slide, dive to prone & viewmodel FOV pin** | Optional map-wide MW2019 slide movement, BO2 dive to prone and FOV-compensated gun placement |
| **Hand IK** | IW8-style 2-bone arm IK onto `tag_ik_loc_*` to prevent hand slip during non-rigid additive layers |
| **HUD, scopes & engine fixes** | LUI crosshair UI models (`hudItems.reticle.*`), stencilled scope lenses & camos, 16-bit reserve ammo past 1023, and automatic stale laser-end cleanup |

## Quick start

1. **Download** the release zip and unzip it (or [build](#building) the DLL yourself).
2. **Install** into your map. In a command prompt in the unzipped folder:

   ```
   kit\install.bat <mapname>
   ```

   It copies `weapon_tech.dll` and a starter `weapon_tech.cfg` into `usermaps\<mapname>\zone\`, copies the loader Lua
   to `ui\t7\utility\`, and adds its rawfile line to your `.zone`. It never overwrites an existing cfg, and running it
   twice changes nothing. If it can't find Black Ops III, add `-GameDir <path>`; add `-Bake` to bake the cfg into the map.
3. **Add one line** at the top of `main()` in your map's client script (`scripts\zm\<mapname>.csc`), then relink:

   ```
   LuiLoad("ui.t7.utility.weapon_tech_loader");
   ```

4. **Add a gun** to `zone\weapon_tech.cfg`. For example, a recoil layer and an inspect for one weapon:

   ```ini
   [features]
   additives = on
   inspect   = on

   [additives]
   additive=smg_charlie9_kar_zm,recoil,195,vm_sm_charlie9_recoil_additive,1.0,2.27

   [inspect]
   guns = smg_charlie9_kar_zm
   ```

5. **Check the log:** `weapon_tech.log` next to `BlackOps3.exe` lists the cfg it read, what it installed, and
   anything it skipped and why. Read it after your first run.

[`docs/QUICKSTART.md`](docs/QUICKSTART.md) has the cfg and the log line to look for, for each feature.
[`examples/weapon_tech.cfg`](examples/weapon_tech.cfg) has a commented example of every feature to copy from.

### Without the installer

1. Copy `weapon_tech.dll` and `kit\weapon_tech.cfg` (as `weapon_tech.cfg`) into `usermaps\<map>\zone\`.
2. Copy `kit\ui\t7\utility\weapon_tech_loader.lua` to `usermaps\<map>\ui\t7\utility\` and set `MAP_NAME` in it to
   your map's folder name.
3. Add `rawfile,ui/t7/utility/weapon_tech_loader.lua` to `zone_source\<map>.zone`.
4. Add the `LuiLoad` line above to your CSC, relink, and check the log.

**In a mod instead of a map:** put the DLL and cfg in `mods\<mod>\zone\`, put the loader (with `MAP_NAME` set to the mod's
folder name) in `core_mod.zone`, and `require("ui.t7.utility.weapon_tech_loader")` from a core UI Lua the mod overrides.
It loads at launch with no CSC. See [Use it in a mod](docs/QUICKSTART.md#use-it-in-a-mod).

Or load the DLL from any UI Lua you already run, before the player first raises a weapon:

```lua
local pkg = require("package")
local ok, init = pcall(pkg.loadlib, [[.\usermaps\<map>\zone\weapon_tech.dll]], "init")
if ok and init then
    local called, active = pcall(init, true)
    if called and active == true then Engine.SetDvar("weapontech_active", 1) end
end
```

`init(true)` returns `true` when weapon_tech is running. It's safe to call on every level load.

## The cfg file

- **Sections:** `[features]` switches each feature on or off: a feature that is off installs nothing, even with its
  lines in the file. Every other section holds one feature's lines: `[additives]`, `[ammo_hide]`, `[kick]`,
  `[camera]`, `[locomotion]`, `[inspect]`, `[last_shot]`, `[empty_melee]`, `[interrupts]`, `[segreload]`,
  `[scripted_reload]`, `[ads_fire_scale]`, `[sprint_layer]`, `[rechamber_blend]`, `[mw_layers]`, `[gestures]`,
  `[slide]`, `[dtp]`, `[vmfov]`, `[ik]`, `[reticle]`, `[scopeview]`, and `[general]` for perf and debug keys.
- **Keys:** `key = value`, up to 4095 characters a line. Inside a section the feature prefix may be dropped (`key = I` in
  `[inspect]` is `inspect_key`); full key names work in any section.
- **Guns lists:** the simple per-gun features take a list: `guns = gun_a, gun_b:6.6, gun_c:off` (inspect, ik,
  segreload, last_shot, rechamber_blend, reticle). Data-heavy lines (`additive=`, `wop=`, `sway_*=`) stay one line per record in their section.
- **Per weapon:** `[weapon:<name>]` sections hold one gun's settings across features with the `wt*` keys a GDT
  compiler will emit; they override that gun's guns-list entries.
- **Generated blocks:** tools write between `# ==== BEGIN generated:<tool> ====` and `# ==== END generated:<tool> ====`
  and rewrite the block whole. Edit outside the fences.
- **Old flat files** (no `[section]`) still work unchanged. `tools/cfg_migrate.py <cfg> --in-place --check` converts one
  and checks the DLL parses both to the same state (`cfg_dump = 1` does the same check in game).
- Comments start with `#`. Weapon names are the full variant names (e.g. `ar_mike16_kar_zm`) and are case-sensitive.
- **Live tuning:** while the game runs, saving the cfg reloads it (`[features]` itself is read at start). Simple values apply straight away; anything that
  sets up hooks or animation slots needs a game restart. [`docs/CONFIG_REFERENCE.md`](docs/CONFIG_REFERENCE.md) marks
  which keys are live and lists every key and default.
- **Baked cfg:** if there's no loose cfg next to the DLL, weapon_tech reads a rawfile `weapon_tech/weapon_tech.cfg`
  from your map's zone instead (see [Shipping your map](#shipping-your-map)).

## Shipping your map

No linker changes are needed. When you publish:

1. Keep `weapon_tech.dll` in `usermaps\<map>\zone\`, next to your fastfile, so it uploads with the map.
2. Ship the cfg one of two ways:
   - **Loose file** (simplest): leave `weapon_tech.cfg` next to the DLL. Players can see and edit it.
   - **Baked into the map:** put it at `usermaps\<map>\weapon_tech\weapon_tech.cfg` and add
     `rawfile,weapon_tech/weapon_tech.cfg` to your map's `.zone` file, then remove the loose copy from `zone\`.
     A loose file, if present, always wins, which is handy for tuning during development.
3. Make sure the loader is in the shipped build too: the `rawfile,ui/t7/utility/weapon_tech_loader.lua` zone line and the
   `LuiLoad` line in your CSC (Quick start, steps 2 and 3), not just in a dev build.

## Editing in Apex

[Apex](https://github.com/Blakintosh/apex), the replacement for the mod tools' Asset Property Editor, edits each
weapon's `wt*` keys beside its GDT values and previews the IW8 kick on the viewmodel. The release's `apex\weapon-tech\`
folder is the extension: copy it to `%AppData%\Apex\extensions\` (or add `-Apex` to the install line) and turn
weapon-tech on per weapon with its Enabled switch. Apex keeps the values in a `.gdtx` file beside each GDT, which the
game reads through the linker patch (a map linked with `"weapontech": true`); without the patch, copy each weapon's
section into weapon_tech.cfg with Apex's **Copy as weapon_tech.cfg**.
[`docs/APEX_EXTENSION.md`](docs/APEX_EXTENSION.md) has the details.

## Feature guide

A short guide to each feature. For copy-paste setup see the [quickstart](docs/QUICKSTART.md); the full syntax for every
key is in the [config reference](docs/CONFIG_REFERENCE.md).

| Feature | Turn it on with | Default | Enhanced | Retail | Status |
|---|---|---|:-:|:-:|---|
| Additive layers (recoil / bullets / empty) | `additive=` lines per gun | off | ✅ | ✅ | Stable |
| Akimbo per-hand layers | `,side:left` on a slot line | off | ✅ | ✅ | Stable |
| Ammo hide & round guard | any gun with a `bullet` line | **on** | ✅ | ✅ | Stable |
| IW8 kick & recoil patterns | `wop_*` lines per gun | off | ✅ | ✅ | Stable |
| Kick return | `kick_return = on` / `wop_kickreturn=1` | off | ✅ | ✅ | Stable |
| Camera shake / free camera | `cam_shake=`, `camera_free=` | off | ✅ | ✅ | Stable |
| idle_active / locomotion / sway | `idle_active=`, `locomotion=`, `sway_*` | off | ✅ | ✅ | Stable |
| Inspect & empty inspect | `inspect = on` + `[inspect] guns` | off | ✅ | ✅ | Stable |
| Last shot (`empty_lastshot`) | automatic with an `empty` layer | auto | ✅ | ✅ | Stable |
| Empty-gun melee / rapid melee | `empty_melee = on`, `interrupt_empty_melee=1` | off | ✅ | ✅ | Stable |
| Interrupts | `interrupts = on` + `interrupt=` lines | off | ✅ | ⚠️ | Core (needs retail + switch live check) |
| Segmented reloads | `segreload_empty=` | off | ✅ | ✅ | Stable |
| Scripted & fast-mag reloads | `scripted_reload=` (`old`/`loaded`/`any`) + `scripted_reload_fast=` | off | ✅ | ⚠️ | Core (retail installs; needs playtest) |
| ADS fire-time scalar | `ads_fire_scale=` per gun | off | ✅ | — | Core (Enhanced only; retail unmapped) |
| MW additive sprints & hand poses | `mw_sprint=`, `mw_sprint_rechamber=`, `mw_pose=` | off | ✅ | ⚠️ | Core (retail installs; needs playtest) |
| Sprint pose over rechamber (baked sprints) | `sprint_layer=` per gun (opt-in) | off | ✅ | ⚠️ | Core (retail installs; needs playtest) |
| Hip / ADS rechamber blend | `rechamber_blend=` per gun | off | ✅ | ⚠️ | Core (retail needs playtest) |
| Gestures (script, offhand grenades, slide) | `gesture=`, `gesture_offhand=`, `gesture_slide=` | off | ✅ | ⚠️ | Core (script tested on retail; grenades/slide need playtest) |
| MW slide | `slide = on` (map-wide) | off | ✅ | ✅ | Stable |
| Dive to prone | `dtp = on` (map-wide) | off | ✅ | ⚠️ | New (retail addresses are in, needs playtest; no third-person anims) |
| Viewmodel FOV pin | `vmfov = mw` (map-wide) | off | ✅ | ✅ | Stable |
| Hand IK | `ik = on` + `[ik] guns` | off | ✅ | ⚠️ | Audited (for non-rigid additive layers) |
| LUI crosshair models | `reticle = on` / `reticle_lui=1` | off | ✅ | ✅ | Stable |
| Stencilled scopes | `stencil = on` (map-wide) | off | ✅ | ⚠️ | Core (zone-data patch; retail needs playtest) |
| Stock ammo past 1023 | `ammo_cap = on` (map-wide; every player needs it) | off | ✅ | ⚠️ | Core (retail sites verified; needs playtest) |
| Laser end cleanup | automatic (`laser_fix=0` to opt out) | **on** | ✅ | — | Auto-fix (Enhanced only) |
| Pause clock | always | **on** | ✅ | ✅ | Stable |
| Scope view (extracam PiP) | `scopeview = on` + `scopeview=` lines | off | ⚠️ | — | Experimental (Enhanced only) |

### Additive layers
Plays an additive animation on top of the gun's normal animation, driven by game state.

- `empty`: the empty-gun pose (slide locked, bolt back), shown at 0 ammo.
- `bullet`: a round-count animation, one frame per round, driven by the clip.
- `recoil`: played per shot.

Recoil uses `additive=<weapon>,recoil,195,<xanim>,<weight>,<rate>`. Empty and bullets go in named slots:
`additive=<weapon>,empty,slot:empty,<xanim>,1.0`, or `slot:bullets` with the mag size as the last value.

### Akimbo per-hand layers
Add `,side:left` to an `empty` or `bullet` line to drive it from the left gun, so each hand's slide and rounds follow
their own ammo. The left animation must use the left gun's bone names (see [Authoring](#authoring-animations)).

### Ammo hide
On by default for every gun with a `bullet` line: spent rounds are hidden as the clip drops, and come back when the
reload puts a full mag in.

- **Hide order:** `tools/ammohide_order.py` works out the order from the bullets animation and writes it into your cfg.
- **Reload timing:** follows `hide_full_magazine` / `show_full_magazine` /
  `watch_ammo` notetracks (legacy `gramien_`-prefixed names still work) on the reload anim if they're there. Otherwise the old count shows until the
  ammo is added. Shell-by-shell reloads are timed one shell at a time.
- **Round guard:** any round the animation throws far away is hidden as well, so nothing floats near the camera.
- **Opt out:** `ammohide_auto=<weapon>,0` for one gun.
- If a mag still uses a Gramien `_dyn` material, give it a normal material or skip it in the Gramien script, or the
  feed motion is doubled.

### IW8 kick & recoil patterns
MW2019's weapon-offset patterns (`wop_*` lines) and view kick (`wop_kick`, `wop_spring`).

- **From IW8 data:** `tools/iw8_wop_cfg.py` turns an IW8 weapon JSON into cfg lines.
- **Kick return:** `wop_kickreturn=1`.
- **Camera:** `cam_shake` scales camera shake, and `camera_free` lets camera animations move only the camera.

### Idle, locomotion & sway
- `idle_active`: MW2019's looping hip idle.
- `locomotion`: walk loops synced to BO3's view bob, plus a jog layer.
- `sway_*`: MW2019's advanced hip sway, idle sway and stance pivots.

### Inspect
`inspect_enable=1`, then `inspect=<weapon>,1` per gun. The default key is **I**. It plays the gun's
`lowReadyLoopAnim`.

- **Empty inspect:** with an empty clip it plays `lowReadyInAnim` instead (MWII style). `inspect_empty` switches
  between `in`, `out` and `off`.
- **HUD:** `inspect_hidehud=1` hides the HUD while inspecting. The crosshair always hides.
- **Akimbo:** dual-wield guns are supported.

### Last shot
`empty_lastshot` decides when the empty pose comes in after the last round. The default `auto` handles both cases:

- A gun with a real fire-last animation plays it, then locks empty with no pop.
- A gun without one locks empty straight away, like MW2019.

### Melee & interrupts
- `empty_melee_fix=1`: melee works on an empty gun.
- `interrupt_empty_melee=1`: rapid melee on an empty gun, the same as with ammo.
- `interrupt=...`: lets raises, reloads and rechambers end early when the player fires, aims, sprints, melees,
  reloads or switches. The cut-off point comes from the anim's notetracks (`interruptible` / `state_timer_end`), a time,
  or a fraction; syncs cleanly with `scripted_reload` and `reloadWhileAds`.

### Segmented reloads
`segreload_empty=<weapon>,end` (MW2019: rechamber at the end) or `start` (MWII: rechamber first) for shell-by-shell
weapons.

### Scripted & fast-mag reloads
`scripted_reload=<weapon>,<old|loaded>,<count>,<xanim>[,<add ms>][,set:<hip|ads|fast|fast_ads>][,empty]` for MW2019+
count reloads (e.g. Mosin `reload_1..5`), or `scripted_reload=<weapon>,any,<xanim>[,<add ms>][,set:...][,empty]` for
standard-magazine Speed Cola fast reloads and ADS reloads. A global map-level switch (`scripted_reload_fast=off|perk|perk2x`)
decides whether Speed Cola uses the `fast` / `fast_ads` sets, so gun packs can ship fast clips while each map opts in.
Optional ADS clips crossfade continuously with the ADS fraction and keep the player aimed. See `docs/CONFIG_REFERENCE.md` section 14.

### ADS fire-time scalar
`ads_fire_scale=<weapon>,<scalar>` (Enhanced only): IW7 / IW8-style per-weapon ADS fire-time scaling, smoothly lerped
by the ADS fraction (`< 1.0` fires faster in ADS, `> 1.0` fires slower, e.g. IW7's X-Eon). Stacks multiplicatively
with BO3's Double Tap and updates WOP recoil timing automatically. See `docs/CONFIG_REFERENCE.md` section 20.

### MW additive sprints & hand poses
- `mw_sprint=<weapon>,<in>,<loop>,<out>[,<weight>][,rechamber]`: MW2019/MWII additive sprint clips over idle, fading
  out with ADS. Holding the sprint pose over a rechamber is **opt-in per gun** (`mw_sprint_rechamber=<weapon>[,<0|1>][,<ads start>,<ads end>]`
  or `,rechamber`).
- `mw_pose=<weapon>,<l|r>,<xanim>[,<weight>]`: 2-frame per-hand attachment poses driven by `fingers_*` notetracks
  (`mw_pose_baked=` marks clips that already have the pose baked in). `tools/gen_mw_layers.py` derives both from baked
  ports. See `docs/CONFIG_REFERENCE.md` section 19.

### Sprint pose over a rechamber (baked sprints) & rechamber blend
- `sprint_layer=<weapon>,<sprint additive>[,<weight>[,<ads start>,<ads end>]]`: opt-in per gun for ports using **baked**
  sprint anims so a bolt cycled mid-sprint keeps the sprint pose, fading with ADS (`tools/gen_sprint_additive.py`).
- `rechamber_blend=<weapon>`: hip and ADS rechambers play together, weighted continuously by the ADS fraction, as in
  MW2019. See `docs/CONFIG_REFERENCE.md` section 15.

### LUI crosshair models
`reticle_lui=1` (or `[features] reticle = on`) publishes the engine crosshair as `hudItems.reticle.*` UI models, for a
LUI crosshair such as Karelia's `WeaponReticle`. Weapons opt in per gun via `reticle_weapon=<gun>,1[,<widget>]` (or
`wtReticleLui` / `wtReticleWidget` in Apex, or `[reticle] guns = ...`), publishing `weaponUseLUI` and `widget` so gun
packs can declare default or custom LUI reticles without touching map Lua; `[reticle] default_weapons = on` opts every
weapon in map-wide. The engine crosshair is hidden only while LUI sets `useLUI`, so maps without a LUI reticle host
always fall back to BO3's stock crosshair. Runs on both Enhanced and retail. See `docs/CONFIG_REFERENCE.md` section 17.

### Gestures
`gesture=<name>,<xanim>` and CSC `SetDvar( "wt_gesture", "play <name>" )`: the left arm plays any xanim as an
override (MW2019's rules for when gestures may play and what interrupts them), with the `_rhand` additive on the gun.
`gesture_offhand=<grenade>,pull=..,cook=..,throw=..[,model=..]` throws that grenade MW-style, the gun kept in the right
hand. `gesture_slide=<weapon|*>,in=..,loop=..[,out=..]` is the canonical MW slide gesture path (with `slide = on`). See
`docs/CONFIG_REFERENCE.md` section 16.

### MW slide
`slide = on` (`slide_enable=1`) turns on MW2019 slide movement for the whole map. Off by default. Prefer `[gestures]
gesture_slide=` for slide gestures on new ports; the legacy juke-slot path (`jukeForwardAnim` / `jukeBackwardAnim` /
`jukeForwardADSAnim` or `slide_gesture_anims=`) remains supported for older ports.

### Dive to prone
`dtp = on` (`dtp_enable=1`) adds BO2's dive to prone for the whole map: sprint and press the slide key. Off by default. Guns
use their `swimDive*` GDT anims, a `dtp_anims=` line, or their own leap / slide anims. See `docs/CONFIG_REFERENCE.md`
section 10.

### Viewmodel FOV pin
`vmfov = mw` (or a number of degrees) keeps the gun the same size on screen whatever the player's FOV via view-axis
placement compensation. Off by default.

### Hand IK
`ik = on` plus `[ik] guns` keeps the hands pinned to `tag_ik_loc_*` during non-rigid additive layers (`idle_active`,
`walk`, `mw_sprint`, `mw_pose`), honoring IW8 `ik_*` / `fingers_*` notetracks. Supports per-gun target tags (`ik_tag=`)
and optional fixed wrist-to-locator offsets (`ik_offset=`, skipping live calibration). See `docs/CONFIG_REFERENCE.md`
section 5.

### Stencilled scopes & stock ammo past 1023
- `stencil = on`: stops BO3 overriding the stencil on weapon depth passes (and camos over masked guns), so scope lens
  materials in `kit/share/raw` can stencil-cut the gun cleanly.
- `ammo_cap = on`: widens `ammoNotInClip` snapshots from 10 bits (1023) to 16 bits (65535); map-wide, every player in
  co-op must match.
- **Laser end cleanup** (`laser_fix`, on by default on Enhanced): kills looping laser impact dots left behind when a
  laser weapon is put away.
- **Scope view** (`scopeview`, experimental, Enhanced only): renders a scoped weapon's magnified view through BO3's
  extracam as a second scene pass (see `docs/CONFIG_REFERENCE.md` section 12).

## Authoring animations

- **Pose additives need 3 frames:** frame 0 is the reference (dropped by the linker), then the pose twice. A 2-frame
  pose never shows up, and the log will tell you.
- **Bullets animations:** one frame per round, with frame 0 = full mag. Spent rounds move to their final spot, either
  into the mag or far away, as IW and BO7 do.
- **Akimbo left gun:** the dual-wield rig renames the left gun's bones, e.g. `j_slide1`, `j_bolt1`,
  `tag_weapon_le`, `j_ammo_011`. `tools/gen_left_additives.py` builds the left-gun version of a right-gun additive.
- **Inspect:** the normal inspect goes in `lowReadyLoopAnim`, the empty inspect in `lowReadyInAnim`. Remove any
  script that calls `SetLowReady` on the same gun.
- **Walk loops:** MW2019 walk loops cover several strides, so tell weapon_tech how many with a
  `locomotion=<weapon>,walk,bob,<strides>` line.
- **After GDT edits,** update your GDT database before linking, or the old data gets used.

`tools/` has the authoring helpers; see [`tools/README.md`](tools/README.md).

## Building

You need Visual Studio with the C++ x64 tools.

```
build.bat
```

This writes `build\weapon_tech.dll`.

- `-Out <dir>` changes the output folder.
- `-Extras` also builds `extras\arxan`.
- If it can't find Visual Studio, set `VCVARS` to your `vcvars64.bat`.
- `tools\package.ps1` builds, then writes `dist\weapon_tech-<version>.zip` (the DLL, `kit\`, README, LICENSE, docs,
  an `INSTALL.txt` and the Apex folder `apex\weapon-tech\`). The version comes from `src\wt_version.h`.
- `build_sim.ps1` builds `weapon_tech_sim.dll`, Apex's preview module ([`docs/APEX_SIM.md`](docs/APEX_SIM.md)). After
  changing a `wt*` key, run `python tools\gen_apex_manifest.py` to regenerate `kit\apex\extension.json`; the release
  script refuses a stale one.

## Troubleshooting

- **Which version is this?** The first line of `weapon_tech.log` says, e.g. `weapon_tech 0.1.1-alpha loaded from ...`.
  It's also in the DLL's file properties, and tools can call the exported `weapon_tech_version()`.
- **Nothing happens:** check `weapon_tech.log`. It says whether the exe was recognised, which cfg was read, and why
  a feature was skipped.
- **A cfg change didn't apply:** that key probably needs a game restart; see the reference.
- **A typo in a key:** it's ignored and logged once.
- **Retail crashes after about 20 seconds:** another mod is patching code without handling Arxan fully. weapon_tech
  handles it itself; see [`extras/arxan`](extras/arxan) if you need the same fix in your own DLL.

## Known issues

- Only BO3 Enhanced (CL 20659811) and the current Steam retail exe (build 24784313) are supported. An older or newer retail exe installs nothing until it has addresses.
- `ads_fire_scale`, `laser_fix`, and experimental `scopeview` are Enhanced-only until retail addresses are mapped (they fail closed safely on retail).
- Most setup keys need a game restart to change.
- On dual-wield guns, the left gun's spent rounds don't hide yet and there is no left-hand recoil additive. Its empty and bullets layers do work.
- The bullets animation can run about one round ahead near a full mag.
- Kick return needs at least one `wop_kick` line for the gun.
- Segmented reloads, interrupts, and inspects may need per-gun tuning.

## Repo layout

```
src/            the DLL source (weapon_tech.cpp + headers)
src/sim/        weapon_tech_sim.dll, the preview module for Apex (build_sim.ps1)
include/        apex_sim.h, Apex's preview-module interface (copied from Apex)
docs/           QUICKSTART.md (per-feature setup), CONFIG_REFERENCE.md (every key), APEX_EXTENSION.md, APEX_SIM.md
kit/            what a release installs: install.bat/.ps1, starter weapon_tech.cfg, ui/t7/utility/weapon_tech_loader.lua,
                apex/extension.json (Apex's manifest, generated by tools/gen_apex_manifest.py)
examples/       weapon_tech.cfg: a commented sample of every feature
tools/          authoring helpers (hide order, left-gun anims, IW8 recoil data), package.ps1 (builds the release zip)
extras/arxan/   standalone Arxan neutraliser for retail
build.bat, build.ps1
```

## Credits

- **BOIII:** the retail Arxan neutralising approach comes from the BOIII
  client, as do many of the reference points used to map the retail exe.
- **T7Overcharged:** weapon_tech started as a fork of T7Overcharged.

## License

MIT. See [LICENSE](LICENSE).
