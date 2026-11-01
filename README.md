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
| **Additive layers** | Recoil, live round count (bullets) and empty-gun pose (bolt back, slide locked) as additive animations on any gun |
| **Akimbo per-hand layers** | Each dual-wield gun shows its own empty and bullet state |
| **Ammo hide** | Spent rounds disappear from see-through mags and belts as you fire, and come back on reload |
| **IW8 kick & recoil patterns** | MW2019 weapon-offset patterns, view kick, kick return, camera shake |
| **Idle, locomotion & sway** | MW2019 idle_active, walk and jog loops, advanced sway |
| **Inspect** | Press a key to inspect; separate empty-gun inspect; optional HUD hide |
| **Last shot** | The gun locks empty at the right moment, with or without a fire-last animation |
| **Melee & interrupts** *(interrupts experimental)* | Rapid melee on an empty gun; raises and reloads can be cut short like in IW games |
| **Segmented reloads** | Shell-by-shell reloads with MW2019- or MWII-style empty handling |
| **MW slide** | MW2019 slide movement and slide gestures (global opt-in) |
| **Viewmodel FOV pin** | Keeps the gun the same size on screen whatever the player's FOV (global opt-in) |
| **Hand IK** *(experimental)* | Keeps the hands on the gun during non-rigid additives |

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
  `[camera]`, `[locomotion]`, `[inspect]`, `[last_shot]`, `[empty_melee]`, `[interrupts]`, `[segreload]`, `[slide]`,
  `[vmfov]`, `[ik]`, and `[general]` for perf and debug keys.
- **Keys:** `key = value`, max 255 characters a line. Inside a section the feature prefix may be dropped (`key = I` in
  `[inspect]` is `inspect_key`); full key names work in any section.
- **Guns lists:** the simple per-gun features take a list: `guns = gun_a, gun_b:6.6, gun_c:off` (inspect, ik,
  segreload, last_shot). Data-heavy lines (`additive=`, `wop=`, `sway_*=`) stay one line per record in their section.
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
| Ammo hide | any gun with a `bullet` line | **on** | ✅ | ✅ | Stable |
| Round guard | comes with ammo hide | **on** | ✅ | ✅ | New |
| IW8 kick & recoil patterns | `wop_*` lines per gun | off | ✅ | ✅ | Stable |
| Kick return | `wop_kickreturn=1` | off | ⚠️ | ⚠️ | Experimental |
| Camera shake / free camera | `cam_shake=`, `camera_free=` | off | ✅ | ✅ | Stable |
| idle_active / locomotion / sway | `idle_active=`, `locomotion=`, `sway_*` | off | ✅ | ✅ | Stable |
| Inspect & empty inspect | `inspect_enable=1` + `inspect=` | off | ✅ | ✅ | Stable |
| Last shot (`empty_lastshot`) | automatic with an `empty` layer | auto | ✅ | ✅ | Stable |
| Empty-gun melee / rapid melee | `empty_melee_fix=1`, `interrupt_empty_melee=1` | off | ✅ | ✅ | Stable |
| Interrupts | `interrupt=` lines | off | ❌ | ❌ | Not ready |
| Segmented reloads | `segreload_empty=` | off | ✅ | ✅ | Stable |
| Scripted (count) reloads | `scripted_reload=` lines per gun | off | ✅ | ⚠️ | New (retail: installs, not yet played in game) |
| Sprint pose over rechamber | `sprint_layer=` per gun | off | ✅ | ⚠️ | New (retail: installs, not yet played in game) |
| Hip / ADS rechamber blend | `rechamber_blend=` per gun | off | ✅ | ⚠️ | New (retail: not yet run) |
| Gestures, grenade and slide gestures | `gesture=`, `gesture_offhand=`, `gesture_slide=` | off | ✅ | ⚠️ | New (retail: installs, a script gesture played; grenades and slides not yet played in game) |
| MW slide | `slide_enable=1` (map-wide) | off | ✅ | ✅ | Stable |
| LUI crosshair models | `reticle_lui=1` | off | ✅ | ✅ | New (moved from T7Overcharged) |
| Viewmodel FOV pin | `vmfov=mw` (map-wide) | off | ⚠️ | ⚠️ | Experimental |
| Hand IK | `ik_enable=1` + `ik=` | off | ⚠️ | ⚠️ | Experimental |
| Stencilled scopes | `stencil=1` (map-wide) | off | ✅ | ⚠️ | New |
| Stock ammo past 1023 | `ammo_cap=1` (map-wide; every player needs it) | off | ✅ | ⚠️ | New |
| Pause clock | always | **on** | ✅ | ✅ | Stable |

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
  ammo is added.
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

### Melee & interrupts (interrupts experimental)
- `empty_melee_fix=1`: melee works on an empty gun.
- `interrupt_empty_melee=1`: rapid melee on an empty gun, the same as with ammo.
- `interrupt=...`: lets raises, reloads and rechambers end early when the player fires, aims, sprints, melees,
  reloads or switches. The cut-off point comes from the anim's notetracks, a time, or a heuristic.

### Segmented reloads
`segreload_empty=<weapon>,end` (MW2019: rechamber at the end) or `start` (MWII: rechamber first) for shell-by-shell
weapons.

### Scripted reloads
`scripted_reload=<weapon>,<old|loaded>,<count>,<xanim>[,<add ms>][,set:<hip|ads|fast|fast_ads>]`, one line per count:
a reload plays its own clip for the rounds it loads (MW2019+ count reloads, e.g. the MW4 Mosin's `reload_1..5`). The
optional ADS clips crossfade with the ADS fraction and keep the player aimed (opt-in per gun). Fast clips can play
under Speed Cola (`scripted_reload_fast=perk`). Retail installs it but it hasn't been played there yet. See
docs/CONFIG_REFERENCE.md section 14.

### Sprint pose over a rechamber
`sprint_layer=<weapon>,<sprint additive>`: a bolt cycled mid-sprint keeps the sprint pose, as in MW2019 (BO3 plays
the bare rechamber). `tools/gen_sprint_additive.py` makes the additive from the port's idle and sprint loop. Retail
installs it but it hasn't been played there yet. See docs/CONFIG_REFERENCE.md section 15.

### Hip / ADS rechamber blend
`rechamber_blend=<weapon>`: the hip and ADS rechambers play together, weighted by the ADS fraction, as in MW2019. BO3
picks one at the shot, so aiming in or out mid-bolt shows the wrong clip. Not yet run on retail. See
docs/CONFIG_REFERENCE.md section 15.

### LUI crosshair models
`reticle_lui=1` publishes the engine crosshair as `hudItems.reticle.*` UI models, for a LUI crosshair such as Karelia's
`WeaponReticle`. The engine's own is hidden only while that widget sets `useLUI`. This moved from T7Overcharged's
`reticle_models`, with the same model names, and now runs on retail too. See docs/CONFIG_REFERENCE.md section 17.

### Gestures
`gesture=<name>,<xanim>` and CSC `SetDvar( "wt_gesture", "play <name>" )`: the left arm plays any xanim as an
override (MW2019's rules for when gestures may play and what interrupts them), with the `_rhand` additive on the gun.
`gesture_offhand=<grenade>,pull=..,cook=..,throw=..[,model=..]` throws that grenade MW-style, the gun kept in the right
hand. `gesture_slide=<weapon|*>,in=..,loop=..,out=..` plays MW's slide gesture (with `slide_enable=1`). Retail installs
it and has played a script gesture; grenades and slides there are untested. See docs/CONFIG_REFERENCE.md section 16.

### MW slide
`slide_enable=1` turns on MW2019 slide movement for the whole map, with the slide gesture animations. Off by default.
The gestures are additive in / loop / out xanims per gun, played in place of BO3's own slide anims. A gun names them in
its GDT juke fields (`jukeForwardAnim` / `jukeBackwardAnim` / `jukeForwardADSAnim`, slots zombies never plays) or in
the cfg with `slide_gesture_anims=<weapon>,<in>,<loop>,<out>`.

### Viewmodel FOV pin
`vmfov=mw` (or a number of degrees) keeps the gun the same size on screen whatever the player's FOV. Off by default.

### Hand IK *(experimental)*
`ik_enable=1` plus `ik=<weapon>,1` keeps the hands on the gun, using IW8's IK notetracks. It has seen little
in-game testing.

### Stencilled scopes
`stencil=1` (or `stencil = on` in `[features]`) stops BO3 overriding the stencil on the gun's depth passes, so a scope
lens material that writes the stencil can cut away the gun behind it. Camos on those guns get the same stencil test,
so they no longer show through the scope (no extra camo materials needed). It changes only loaded zone data, never the
exe's code. Replaces stub_boot's `stencil=1` and T7Overcharged's stencil override. The scope lens, lens mask, masked
gun and reticle material types are in `kit/share/raw` (where to copy them: docs/CONFIG_REFERENCE.md, section 11).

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
- Most setup keys need a game restart to change.
- On dual-wield guns, the left gun's spent rounds don't hide yet. Its empty and bullets layers do work.
- The bullets animation can run about one round ahead near a full mag.
- Hand IK and interrupts are experimental (little in-game testing yet). Segmented reloads and inspects may need per-gun tuning.
- Kick return needs at least one `wop_kick` line for the gun.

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
