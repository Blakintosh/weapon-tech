# weapon_tech.cfg reference

Every key `weapon_tech.dll` reads, taken from the parsers in `src/` (weapon_tech.h and the `bo3_*.h` headers). Where a
header comment and the code disagree, this document follows the code. A commented example with a working line for each
feature is in `examples/weapon_tech.cfg`.

The file layout comes first (format v2: `[features]`, one section per feature, guns lists,
`[weapon:<name>]`, generated blocks), then the keys, grouped by the section they live in.

## File structure (format v2)

A cfg is either the old **flat** list of `key=value` lines or the **sectioned** layout below. weapon_tech tells them
apart by the first `[section]` header. A file without one is read exactly as before. A sectioned file is turned into
flat lines first (`src/wt_cfgv2.h`), so every key in this reference works in both. The weapontech linker feature uses the
same code, so its checks read the same lines. `tools/cfg_migrate.py` converts a flat file and proves the result
configures the DLL identically (see [Migrating](#migrating-a-flat-cfg)).

```ini
# lines before the first [section] are read the flat way (old files, or anything you want kept as is)

[features]            # master switches: an off feature installs nothing, even with its lines in the file
additives        = on
ammo_hide        = on
kick             = on      # IW8 WOP kick + patterns
kick_return      = off
camera           = on      # cam_shake / camera_free
locomotion       = on      # idle_active / walk / jog / sway
inspect          = on
last_shot        = auto    # auto | iw | hold: the default for every gun
empty_melee      = on
interrupts       = off
segreload        = on
scripted_reload  = on      # count reloads & standard-mag fast / ADS reloads (section 14)
sprint_layer     = on      # baked-sprint rechamber pose layer (section 15)
rechamber_blend  = on      # continuous hip / ADS rechamber crossfade (section 15)
mw_layers        = on      # MW additive sprints & per-hand pose layers (section 19)
gestures         = on      # viewmodel, offhand grenade & slide gestures (section 16)
slide            = off     # map-wide
dtp              = off     # dive to prone, map-wide (section 10)
vmfov            = off     # off | mw | <deg>
ik               = off     # hand IK for additive layering (section 5)
reticle          = off     # LUI crosshair UI models (section 17)
stencil          = off     # scope lenses can stencil-cut the gun (section 11)
scopeview        = off     # experimental (Enhanced only): scope as a second view (section 12)
ammo_cap         = off     # stock ammo past 1023 (section 13); every player in a game needs the same
ads_fire_scale   = on      # IW7 / IW8 per-weapon ADS fire-time scalar (section 20)
laser_fix        = on      # auto-fix: kill stale laser end effects when a gun is put away (section 18)

[inspect]
key  = I              # short for inspect_key
guns = smg_a_zm, smg_b_zm:6.6, smg_c_zm:off

[additives]
additive=smg_a_zm,recoil,195,vm_smg_a_recoil_additive,1.0,1.2   # per-gun detail lines keep their full key

[weapon:smg_d_zm]     # one gun's settings across features, as a GDT compiler writes them
wtInspect = on
wtFireTimeMs = 80
```

### Sections

| Section | Holds | Short keys (prefix added) |
|---|---|---|
| `[features]` | the master switches (below) | |
| `[general]` | `perf_*`, `cfg_dump`, anything no feature owns | none: keys as written |
| `[additives]` | `additive=`, `slots_*`, `belt_dump`, `additive_*` | `additive_` (`enable` = `additive_enable`) |
| `[ammo_hide]` | `ammohide*` | `ammohide_` (`guard`, `park`, `order`, ...) |
| `[kick]` | `wop*` (patterns, kick sets, springs, tilt, per-gun `wop_kickreturn`, `wop_alias`) | `wop_` (`kick_consts`, `debug`, ...) |
| `[camera]` | `cam_shake`, `camera_free` | `shake`, `free` |
| `[locomotion]` | `locomotion*`, `idle_active*`, `sway_*` | `locomotion_` (`jog`, `debug`, `enable`, `alias`) |
| `[inspect]` | `inspect*` | `inspect_` (`key`, `empty`, `hidehud` or `hide_hud`, `akimbo`) |
| `[last_shot]` | per-gun `empty_lastshot` | `default` = the global mode |
| `[empty_melee]` | `empty_melee_fix`, `interrupt_empty_melee`, `additive_melee_fade` | `fix`, `raise`, `additive_fade` |
| `[interrupts]` | `interrupt*` | `interrupt_` |
| `[segreload]` | `segreload*` | `segreload_` |
| `[scripted_reload]` | `scripted_reload*` | `scripted_reload_` (`fast`, `fallback`, `toggle_ads`, ...) |
| `[sprint_layer]` | `sprint_layer*` | `sprint_layer_` |
| `[rechamber_blend]` | `rechamber_blend*`, `guns` | `rechamber_blend_` |
| `[mw_layers]` | `mw_sprint*`, `mw_pose*`, `mw_layers_*` | `mw_` (`sprint`, `sprint_rechamber`, `pose`, `pose_baked`, `pose_blend`, `layers_debug`) |
| `[gestures]` | `gesture=`, `gesture_offhand=`, `gesture_slide=`, `gestures_*` | `gestures_` (`gesture` stays `gesture`) |
| `[slide]` | `slide_*` | `slide_` (`suit`, `dvars`, `gesture`, ...) |
| `[dtp]` | `dtp_*` | `dtp_` (`up`, `trigger_bits`, `anims`, ...) |
| `[vmfov]` | `vmfov_*` | `vmfov_` (`ads`, `depth`, `max`, `debug`); `mode` = `vmfov` |
| `[ik]` | `ik*` | `ik_` (`notes`, `tag`, `offset`, `alias`, `debug`, `blend`, ...) |
| `[reticle]` | `reticle_*`, `guns` | `reticle_` (`lui`, `default_weapons`, `weapon`, `debug`, `test_hide`) |
| `[scopeview]` | `scopeview*` | `scopeview_` |
| `[ads_fire_scale]` | `ads_fire_scale*` | `ads_fire_scale_` (`enable`, `debug`) |
| `[weapon:<name>]` | one weapon's settings (below) | |

* **Keys:** `key = value` (spaces around `=` are fine in a section). Inside a section the feature prefix may be left
  out; full key names are accepted in every section. A key that already belongs to a feature (`sway_parts` in
  `[locomotion]`, `additive_melee_fade` in `[empty_melee]`) is never prefixed.
* **Sections can repeat.** A second `[additives]` later in the file adds to the first. Lines keep their file order
  within a section, which matters for `wop_alias` (it copies a block written above it).
* **Unknown sections** are logged once (`unknown section(s): [name]`); their lines are read with the keys as written.
* **Comments:** `#` lines and blank lines are dropped. A detail line keeps a trailing `# ...` (the parsers ignore it
  where they did before); `[features]` values and guns lists drop it.
* **Line length:** lines are read up to 4095 characters at a time, and `<key>=<weapon>,+,...` still continues a
  `ammohide_order=` / `ammohide_spend=` / `ammohide=` list for older files. Split a long guns list over several `guns =` lines: they add up.
* **`[features]` is read at start.** Change it and restart; the live keys inside the sections stay live.

### `[features]`

| Feature | Values | On | Off |
|---|---|---|---|
| `additives` | on / off | layers as configured (`additive_enable` stays a live A/B fade) | no additive or slot layer |
| `ammo_hide` | on / off | | no ammohide, hide order, auto hide or round guard |
| `kick` | on / off | | no `wop*` block: no patterns, kick sets or springs |
| `kick_return` | on / off | `wop_kickreturn=1` | `wop_kickreturn=0` |
| `camera` | on / off | | no `cam_shake` / `camera_free`, global or per gun (live reloads keep it off) |
| `locomotion` | on / off | | no walk, jog, idle_active or sway |
| `inspect` | on / off | `inspect_enable=1` | `inspect_enable=0` |
| `last_shot` | auto / iw / hold | the default `empty_lastshot` mode | |
| `empty_melee` | on / off | `empty_melee_fix=1` | no empty-melee fix and no `interrupt_empty_melee` |
| `interrupts` | on / off | | `interrupt_enable=0` |
| `segreload` | on / off | | `segreload_enable=0` |
| `scripted_reload` | on / off | | no count / fast / ADS scripted reloads (`scripted_reload_enable=0`) |
| `sprint_layer` | on / off | | no baked-sprint rechamber pose layer |
| `rechamber_blend` | on / off | | no hip / ADS rechamber crossfade |
| `mw_layers` | on / off | | no MW additive sprints or hand pose layers |
| `gestures` | on / off | | no viewmodel, offhand grenade or slide gestures |
| `slide` | on / off | `slide_enable=1` | `slide_enable=0` |
| `dtp` | on / off | `dtp_enable=1` | `dtp_enable=0` |
| `vmfov` | off / mw / <deg> | the mode, as `vmfov=` | `vmfov=off` |
| `ik` | on / off | `ik_enable=1` | no IK lines at all (no hooks; `mw_pose_baked=` is kept) |
| `reticle` | on / off | `reticle_lui=1` | `reticle_lui=0` |
| `stencil` | on / off | `stencil=1` | `stencil=0` |
| `scopeview` | on / off | the `scopeview=` lines | no scope view |
| `ammo_cap` | on / off | `ammo_cap=1` | `ammo_cap=0` |
| `ads_fire_scale` | on / off | | no ADS fire-time scaling (`ads_fire_scale_enable=0`) |
| `laser_fix` | on / off | `laser_fix=1` (default on) | `laser_fix=0` |

A feature `[features]` doesn't name keeps the old keys' behaviour, so a file without `[features]` works as it always
did. Each `*_enable` key maps onto its feature: `cfg_migrate.py` folds them into `[features]`. The A/B switches that fade
a live feature (`additive_enable`, `locomotion_enable`, `idle_active_enable`, `sway_enable`) still work inside their
section, so `enable = 0` in `[additives]` still fades the layers without a restart.

At start the log has one line with what each feature ended up with, for example:

    weapon_tech: features (format v2, [features] applied): additives(93 guns) ammo_hide(29) kick(86) kick_return:on
    camera(1) locomotion(51, sway 30) inspect(101) last_shot:auto(+0) empty_melee:on interrupts(0) segreload(2) slide:off
    vmfov:off ik(1)

### Guns lists

The simple per-gun features take a list instead of one line per gun. `<gun>:<p1>:<p2>` passes parameters; `on` / `off`
as the first parameter sets the switch.

| Section | Key | Entry | Same as |
|---|---|---|---|
| `[inspect]` | `guns` | `<gun>[:off][:<seconds>]` | `inspect=<gun>,<1\|0>[,<seconds>]` |
| `[ik]` | `guns` | `<gun>[:off][:<l\|r\|lr>[:<noteless weight>[:<orient>]]]` | `ik=<gun>,<1\|0>[,...]` |
| `[segreload]` | `guns` | `<gun>:<end\|start\|off>` (a bare gun = end) | `segreload_empty=<gun>,<mode>` |
| `[last_shot]` | `guns` | `<gun>:<auto\|iw\|hold>` | `empty_lastshot=<gun>,<mode>` |
| `[ammo_hide]` | `auto_off` | `<gun>` | `ammohide_auto=<gun>,0` |
| `[additives]` | `take_jukes` | `<gun>` | `slots_take_jukes=<gun>` |
| `[rechamber_blend]` | `guns` | `<gun>` | `rechamber_blend=<gun>` |
| `[reticle]` | `guns` | `<gun>[:off][:<widget>]` | `reticle_weapon=<gun>,<1\|0>[,<widget>]` |

Per-gun data that doesn't fit a list (additive layers, WOP blocks, sway blocks, `wop_kickreturn` per gun, which has to
come before the gun's `wop_alias` lines) stays as detail lines in its section.

### `[weapon:<name>]`: the per-weapon form

One section per weapon, holding that weapon's settings across features. The keys are the `wt*` keys of the GDT design
(`gdt_schema/DESIGN_weapontech_gdt.md`), so a compiler that reads them from the weapon GDTs can write this form 1:1.
Precedence: a weapon's entry here replaces its entry in a feature section's guns list; `[features]` gates everything.
Any per-weapon cfg key also works here with the weapon left out (`wop = 1,0,2,...` is `wop=<name>,1,0,2,...`).

| Key | Becomes |
|---|---|
| `wtEnabled` | `off`: the section is left out whole (its guns-list entries apply again); absent or `on`: read |
| `wtSource` | `wop_alias=<w>,<source>`, written first so the weapon's own lines override the copy |
| `wtFireTimeMs` | `wop_weapon=<w>,<ms>` |
| `wtAdsFireScale` | `ads_fire_scale=<w>,<v>` |
| `wtKickPct` | `wop_kickpct=<w>,<v>` |
| `wtKick1` ... `wtKick24` | `wop_kick=<w>,<v>` (file order) |
| `wtSpringViewHip` / `ViewAds` / `GunHip` / `GunAds` | `wop_spring=<w>,0,0,<v>` / `0,1` / `1,0` / `1,1` |
| `wtTilt` | `wop_tilt=<w>,<v>` |
| `wtWopCurveHoldSlow` / `HoldFast` / `Kick` / `SnapDecay` / `Ads` / `AlwaysOn` | `wop_curve=<w>,0..5,<v>` |
| `wtWop1` ... `wtWop16` | `wop=<w>,<v>` (a `# label` may follow) |
| `wtKickReturn`, `wtKickMaintain`, `wtKickNoDampening` | `wop_kickreturn=<w>,<on>[,<maintain>[,<noDamp>]]` |
| `wtCamShakeAngles` / `Roll` / `Origin` / `PitchUp` | `cam_shake=<w>,<a>,<r>,<o>[,<pitchUp>]` (unset = -1: falls back) |
| `wtCameraFree` | `camera_free=<w>,<v>` |
| `wtSwayAdv` / `AdvGun` / `AdvFire` / `IdleMisc` / `Stance` / `AdsBob` | `sway_adv` / `sway_advgun` / ... `=<w>,<v>` |
| `wtSwayIdle1` / `wtSwayIdle2` | `sway_idle=<w>,1\|2,<v>` |
| `wtSwayGraphDeadzone` / `wtSwayGraphGun` | `sway_graph=<w>,0\|1,<v>` |
| `wtLocoWalkStrides`, `wtLocoWalkRate` | `locomotion=<w>,walk,bob,<n>[,<rate>]` |
| `wtLocoJogLeaf`, `Weight`, `Rate`, `Strides` | `locomotion=<w>,jog,<leaf>[,<w>[,<rate>[,<n>]]]` |
| `wtIdleActiveAnim`, `Leaf` (194), `Weight`, `Rate` | `idle_active=<w>,<anim>,<leaf>[,<w>[,<rate>]]` |
| `wtAdditive{Empty,Recoil,Bullet}{Anim,Root,Weight}`, `wtAdditiveRecoilRate`, `wtAdditiveBulletMag` | `additive=<w>,<kind>,<root>,<anim>[,<weight>[,<rate\|mag>]]` (roots 195 / 195 / 193) |
| `wtAdditiveSlot1` ... | `additive=<w>,<v>`: a purpose-slot line (`bullet,slot:bullets,<anim>,1,30,side:left`) |
| `wtAmmoHide` / `Order` / `Spend` / `Reverse` | `ammohide` / `ammohide_order` / `_spend` / `_reverse` `=<w>,<v>` |
| `wtAmmoHideAuto` | `ammohide_auto=<w>,<1\|0>` |
| `wtTakeJukes` | `slots_take_jukes=<w>` when `on` |
| `wtIk`, `wtIkHands`, `wtIkNotelessWeight`, `wtIkOrient` | `ik=<w>,<on>[,<hands>[,<w>[,<orient>]]]` |
| `wtIkTagLeft` / `Right` | `ik_tag=<w>,l\|r,<tag>` |
| `wtIkOffsetLeft` / `Right` | `ik_offset=<w>,l\|r,<x>,<y>,<z>[,<qx>,<qy>,<qz>,<qw>]` |
| `wtSegReloadEmpty` | `segreload_empty=<w>,<v>` |
| `wtScriptedReload1` ... `wtScriptedReload64` | `scripted_reload=<w>,<v>` (file order) |
| `wtScriptedReloadFallback` | `scripted_reload_fallback=<w>,<v>` |
| `wtRechamberBlend` | `rechamber_blend=<w>` when `on` |
| `wtSprintLayer` | `sprint_layer=<w>,<v>` |
| `wtMwSprint` | `mw_sprint=<w>,<v>` |
| `wtMwSprintRechamber` | `mw_sprint_rechamber=<w>,<v>` |
| `wtMwPoseLeft` / `Right` | `mw_pose=<w>,l\|r,<v>` |
| `wtGestureOffhand` | `gesture_offhand=<w>,<v>` |
| `wtGestureSlide` | `gesture_slide=<w>,<v>` |
| `wtSlideGestureAnims` | `slide_gesture_anims=<w>,<v>` |
| `wtDtpAnims` | `dtp_anims=<w>,<v>` |
| `wtInspect`, `wtInspectTime` | `inspect=<w>,<on>[,<seconds>]` |
| `wtReticleLui`, `wtReticleWidget` | `reticle_weapon=<w>,<on>[,<widget>]` |
| `wtInterrupt1` ... `wtInterrupt8` | `interrupt=<w>,<v>` |
| `wtEmptyLastShot` | `empty_lastshot=<w>,<v>` |
| `wtRecoil`, `wtSway`, `wtLoco`, `wtInterrupt` = off | that group's keys in this section are left out |

Modes take `on` / `off` (or `1` / `0`). An unknown `wt*` key is logged and ignored.

### Generated blocks

A tool that writes into the cfg owns a fenced block and rewrites it whole:

```ini
# ==== BEGIN generated:<tool> ====
[additives]
additive=...
# ==== END generated:<tool> ====
```

The block opens its own section, and the section in force before `BEGIN` comes back at `END`, so a block can sit
anywhere in the file. Edit by hand outside the fences only. The generators that write this form: `ammohide_order`
(`tools/ammohide_order.py`, `[ammo_hide]`), and the Karelia pipeline's `build_bullet_empty_additives`,
`build_bullet_empty_additives.slots` and `build_bo7_fill` (`[additives]`). They find and replace their old
`# ==== BEGIN <title> ====` fences too.

### Checking a cfg: `cfg_dump`

`cfg_dump = 1` (in `[general]`, or `cfg_dump=1` flat) writes two files next to `weapon_tech.log`:
`weapon_tech.cfgdump.txt` holds an FNV hash of every parsed table and switch after the `[features]` gates, with a line
per entry, and `weapon_tech.cfgnorm.txt` holds the flat lines the parsers read. Two cfgs with the same `state hash`
configure the DLL the same way. `src/wt_cfgdump.cpp` builds the same check as a console tool:

    cl /nologo /O2 /MT /EHsc /std:c++17 wt_cfgdump.cpp /Fe:wt_cfgdump.exe /link kernel32.lib
    wt_cfgdump <weapon_tech.cfg> <state out> [<flat lines out>]

### Migrating a flat cfg

    python tools/cfg_migrate.py <weapon_tech.cfg> --in-place --check [--dump-tool <wt_cfgdump.exe>]

It writes `[features]` from the old switches, moves every line into its section in file order with the comments above
it, collapses the simple per-gun lines into guns lists where every line round-trips exactly, keeps generator blocks
whole (old fences become `generated:` fences), and leaves anything a section would read differently above
`[features]`. `--check` parses the old and new file with `wt_cfgdump.exe` and only replaces the file (backup
`<cfg>.pre_cfgv2.bak`) when the parsed state is identical. `--check-only <new>` compares two existing files.

## Supported executables

| Build | SizeOfImage | TimeDateStamp | Notes |
|---|---|---|---|
| BO3 Enhanced (CL 20659811) | `0x1A53F000` | `0x67363F2A` | no Arxan |
| Stock retail (Steam build 24784313, Aug 2026) | `0x1D75BC00` | `0x6A7B6355` | Arxan is neutralised first (below) |

Any other image installs nothing and Arxan is not touched; the log names the image it found. The same cfg works on both
exes and no key is exe-specific. Every patch site is verified against the exe's code bytes before it is written, so a
mismatch fails closed with a log line.

## Where the config comes from

The DLL is started once per process by calling its exported `init` (from the map's LUI Lua through
`package.loadlib(..., "init")`). The first source found wins, and the log names it.

1. **Loose file**: `weapon_tech.cfg` next to `weapon_tech.dll`. The **live** keys (column "Live" below) are re-read when
   the file's modification time changes. Two conditions apply:
   * The general anim hook has to be installed. It installs if the cfg has any `additive=`, `ammohide=`, `wop*`,
     `locomotion=`, `idle_active=`, `sway_*` or `ik=` line. If none of those is present, the log says
     `live tuning OFF after all: the anim hook isn't in`: segreload, inspect and interrupt lines are read once and are
     never re-read. (`slide_*` and `vmfov*` have their own live paths, see section 10.)
   * `perf_cfgwatch=1` (the default) watches the file from a background thread every 250 ms. The parse itself is applied
     on the game thread. With `perf_cfgwatch=0`, the file is checked on the game thread every 120 frames.
2. **Rawfile** `weapon_tech/weapon_tech.cfg` baked into the map (the `weapontech` linker feature). It is read once and
   nothing is live.
3. **Neither**: nothing is installed, and the log says so.

The log is `weapon_tech.log`, next to the exe. After init the game thread only queues lines and a background thread
writes them every 100 ms.

## Line syntax

* `key=value`, one per line (inside a `[section]`, `key = value` also works: see above). `\r\n` and `\n` both work. Lines can be up to 4095 characters; anything longer is cut off
  and the rest is read as a new line. Legacy `<weapon>,+,...` continuation lines (`ammohide=`, `ammohide_order=`,
  `ammohide_spend=`) are still accepted for compatibility.
* **Unknown keys are ignored**, but not silently: each distinct unknown key is logged once at load as
  `unknown key '<key>' ... (ignored; typo?)` and counted in the load summary line. Two prefixes are claimed by their
  feature, so a typo under them is logged as a *bad line* on every occurrence instead: `sway_*`, `slide_*` (and any key
  starting with `vmfov`, `inspect`, `interrupt`, `segreload`).
* Comments: a line whose first non-blank character is `#` is ignored. A trailing `# ...` is stripped only by the parsers
  that split fields themselves (locomotion, sway, ik, interrupt, alias, segreload, `ammohide_order=`/`ammohide_spend=`).
  On other keys a trailing comment becomes part of the last field or fails the parse, notably `additive=` and the
  `wop*` family (`wop_alias=` with no fire time reads the comment as part of the source name). **Put comments on their
  own line.**
* Weapon names are the variant names (`variant+0`, for example `ar_mike16_kar_zm`), case-sensitive. `ik=`, `ik_alias=`
  and `ammohide_order/spend/reverse` match case-insensitively.

## Routing lines (ignored here)

`route=`, `folder=`, `alias=`, `extend=`, `preload=` and `persist=` belong to stub_boot.cfg. weapon_tech logs the first one it
sees and ignores them all. stub_boot's `stencil=1` is read here (section 11), so that line can move over as it is.

## Legend

* **Live**: re-read on a loose-file edit. "partial" means only the listed fields change.
* **Installs**: what gets patched when the key is present at game start.
* **Removed line**: what happens on a live reload when the line is deleted.

---

## 1. Additive layers, ammohide, empty melee: `[additives]`, `[ammo_hide]`, `[last_shot]`, `[empty_melee]`

| Key | Format | Default | Live | Notes |
|---|---|---|---|---|
| `additive=` | `<weapon>,<empty\|recoil\|bullet>,<193\|195>,<xanim>[,<weight>[,<magSize (bullet) \| rate (recoil)>]]` | none | partial: weight, rate and magSize of a line that already exists (same weapon, kind and root) | Writes `<xanim>` into slot root+1. New, removed or changed xanim/root needs a restart. Up to 512 lines (slot lines count). An unknown kind becomes `empty`. A `bullet` line needs a mag size above 0. |
| `additive=` (purpose slot) | `<weapon>,<kind>,slot:<purpose>,<xanim>[,<weight>[,<mag \| rate>]][,side:<right\|left>]` | none | partial: weight, mag, rate | bo3_slots.h. Purposes: `bullets` (root 192 / leaf 117), `empty` (190 / 118), `recoil_ads` (189 / 119), `ads` (186 / 124), `idle` / `recoil` (the old 193 / 195). **`ads`** takes an `ads` line (`additive=<w>,ads,slot:ads,<xanim>[,<weight>]`): the source's ADS-up additive (WWII `*_ads_up_additive`, anim slot 126; MW2019 `ads_up_additive`), added on top of the gun's own ADS anim. It runs as both games run it: its time is the ADS fraction (rate 0) and its weight is full while the fraction is above 0.001, switched on and off instantly, so the clip plays forward into ADS, holds its last frame while aimed and plays backward on the way out. Export it as an additive whose frame 0 is the gun's idle. It shares root 186 with `empty_left`, so a dual-wield gun (which never ADSes) can't have it, and a gun can't have both. One line per weapon, purpose and side. **`side:`** is optional and defaults to `right`. On a dual-wield (akimbo) gun `right` follows the right gun's clip, state and node and `left` the left gun's. `side:left` works on `empty` (its own root 186 / leaf 124) and `bullets` (185 / 108), so each gun fades on its own; `slot:empty_left` / `slot:bullets_left` mean the same. The left xanim must key the LEFT gun's bones (the akimbo rig renames them: `j_slide1`, `tag_pistol_offset1`, `tag_weapon_le`, ...); `tools/gen_left_additives.py` makes one from the right gun's. A `side:left` line on a gun that isn't dual wield stays off (logged). `side:both` is refused (one xanim can't follow two clips). There is no left recoil layer (no free root). |
| `slots_take_jukes=` | `<weapon>\|all` (repeatable) | none | no | Lets the slot layers use juke roots 185 / 186 / 189 / 190 although the gun names all four juke anims (its jukes then don't play). |
| `slots_debug=` | `0\|1` | 0 | yes | Bind / refuse / state lines, plus a 1 s trace per active slot line (side, clip, state, node, target, weight, time). |
| `slots_dump=` | `0\|1` | 0 | yes | Logs every szXAnims slot of each weapon a slot line binds, once. |
| `empty_lastshot=` | `<auto\|iw\|hold>` (default for all guns) or `<weapon>,<auto\|iw\|hold>` (repeatable, up to 64) | auto | yes; a removed line is auto again | When the empty layer (legacy `empty` 193/195 lines and `slot:empty`, both akimbo sides) comes on after the last round. **hold**: off while the last-shot anim plays (node 10 hip, 106 ADS, 167 left gun), because a real `fire_last` ends in the locked pose; when that anim ends the layer takes `1 - <last-shot node weight>` each frame, so the clip's lock and the layer never add up to two locks and nothing pops. **iw**: MW2019's rule: on as soon as the clip is 0, with a 0.05 s blend, whatever anim plays. Use it for a gun whose last-shot anim is only its fire anim. **auto**: decides per weapon and per hip / ADS / left gun from the WeaponDef's anim names. It uses hold when the last-shot slot is set and differs from the fire slot, and iw when it is blank or the same name. Each decision is logged once (`empty_lastshot: variant ... node ...`). If the names can't be read it falls back to hold. Reloads and melee still turn the layer off. |
| `additive_enable=` | `0\|1` | 1 | yes; a removed line counts as 1 | A/B switch: 0 fades the layers out. |
| `additive_debug=names` | exact text | off | no | Patches the slot names and sets no weights. Also skips **every** per-frame feature (wop, locomotion, IK, ammohide), not only the additive layers. |
| `ammohide=` | `<weapon>,<joint1>,<joint2>,...` (up to 48 joints) | none | no | Joint k is hidden while the clip holds fewer than k rounds. Up to 512 lines. Legacy `ammohide=<weapon>,+,<joint>,...` continuations are also accepted. |
| `ammohide_auto=` | `0\|1`, or `<weapon>,0` | 1 | no | Spent-round hide for every gun with a bullet line (`additive=...,bullet,...` or `slot:bullets`) and no `ammohide=` line: DObj hide bits on the round joints (plus each round's first non-round child, its link). `<weapon>,0` opts one gun out (up to 32). Round joints are recognised **by name**: `bullet`, `round`, `shell`, `j_b_<n>`, and `j_ammo*` (BO7 / IW9 `j_ammo_01`..; left gun `j_ammo_01_le`, `j_ammo_011`). Names containing `follower`, `linkempty` or `mag` are not rounds, and `tag_ammo_*` attach tags are not rounds. The joints come from the bullets anim's round-named parts, or from the `ammohide_order` / `ammohide_spend` list. |
| `ammohide_order=` | `<weapon>,<joint>,<joint>,...` | none | no | Spend order, first spent first: the last `<clip>` joints of the list stay shown. Generated by `tools/ammohide_order.py` for stack mags whose bullets anim parks every round on the same frame (nearest the follower / pusher at rest first). Joints need not be in the compiled anim (the linker drops parts its skeleton lacks). Up to 512 lines, 128 joints per weapon; use the `+` continuation for long lists. |
| `ammohide_spend=` | `<weapon>,<joint>:<clip>[+<n>...],...` | none | no | Per-joint spend clip: the joint is hidden while the clip holds `<clip>` rounds or fewer; unlisted joints are never hidden. `+<n>` hides it at that count too: a two-column magazine that models a few rounds parks its top one on alternate shots (`j_ammo_02:4+30+28+26`). Generated by `tools/ammohide_order.py` when the bullets anim brings rounds to their final pose at different frames (belts, the P90 stack): clip = mag + 1 - the export frame from which the round stays at its final pose. Same limits and `+` continuation as `ammohide_order=`. AutoPort writes this line itself wherever the clip proves the order: every spent round ends on one shared spot and no two live ones ever do. Where that spot is out of the magazine a round is gone once it is there (often a shot early, for the one in the chamber); where it is the top seat, the newest arrival is still live. |
| `ammohide_reverse=` | `<weapon>` | none | no | Reverses the built-in order (nearest the follower / pusher, else j_bolt / tag_flash, first). Last resort when neither generated line fits. |
| `ammohide_reload=` | `0\|1` | 1 | no | Through a reload the mag shows the round count the notetracks on the reload anim give (`hide_full_magazine` = keep the count the old mag left with, `show_full_magazine` = full, `watch_ammo` = live; the legacy `gramien_`-prefixed names are still accepted); a reload anim without them keeps the old count until the engine adds the ammo (the clip goes up), never full at the start. A reload in segments is judged one segment at a time: each start, loop pass and end holds the count it began with until its own `watch_ammo` note or the ammo add. A tube gun needs that note on the frame its shells step back one slot, or they sit a slot out for the rest of the pass. Applies to bullet layers (they stay on through the reload) and both hide paths. 0 = layers off and every round shown during reloads. |
| `ammohide_guard=` | `0\|1` | 1 | no | Spent-round guard (bo3_roundguard.h). IW / BO7 bullets anims *park* a spent round far out of the magazine (tens to thousands of units) instead of hiding it; BO3 draws whatever is not hidden, so a parked round floats in front of the camera wherever the name-based hide above does not cover it (unknown joint names, a hide order that differs from the park order, a frame where the hide bits are not ours). After each viewmodel skeleton build, every round-like bone is measured in its nearest non-round ancestor's frame against the XModel base pose; one further than `ammohide_park` from its base position is parked, and it and every bone below it are hidden through the DObj hide bits. The bits are rebuilt each time from the engine's own, the anim hook's and the parked set, so nothing sticks. Material-independent. It shares the DObjCalcSkel hook with IK, so with the guard on (the default) that hook is installed whenever the anim hook is, even with no `ik=` line. 0 turns it off. |
| `ammohide_park=` | float > 0, units | 12 | no | Distance from the base pose beyond which a round counts as parked. A round an `ammohide_spend=` line lists is held to at least 50 instead (a long tube's last shells slide 13 along it, and the line already hides the spent ones), and in reloads every round is. |
| `ammohide_debug=` | `0\|1` | 0 | no | Logs the parked set when it changes (`floatround:` lines). Also installs the skeleton hook even with `ammohide_guard=0`. |
| `belt_dump=` | `0\|1` | 0 | no | Debug: logs the bullet bones' model-space matrices per clip count for bullet layers, slot ones too (to design `ammohide_spend=`). |
| `belt_dump_bones=` | comma-separated bone names (up to 32) | default list | no | Debug: the bones `belt_dump=1` logs, replacing the default list (`tag_mag_attach`, `j_mag1`, `j_bullet*`, `j_ammo_*`). Empty restores the default. |
| `empty_melee_fix=1` | exact text `=1` | off | no | Three code patches: melee `jz` to `jmp`, and the `BG_ClipEmpty` calls in the empty raise and empty drop replaced by `xor eax,eax`. `empty_melee_fix=0` is accepted (it is the default spelled out). |
| `additive_melee_fade=` | `0\|1` | 0 | no | Fades the held gun's own empty / bullet / recoil layers (`additive=` and slot lines) to 0 during its melee states, back in after. Only matters for a gun with its own melee; IW8 keeps them on. Always on, with no key: while the viewmodel shows another weapon (a knife melee, an offhand), the held gun's additive / slot / ammohide / locomotion / slide / IK layers are not written into that weapon's tree. |

## 2. IW8 weapon offsets, kick and camera: `[kick]`, `[camera]` (bo3_wop.h, bo3_iw8kick.h)

| Key | Format | Default | Live | Notes |
|---|---|---|---|---|
| `wop_weapon=` | `<weapon>,<fire ms>` | 100 ms | no | |
| `wop_curve=` | `<weapon>,<curve 0-5>,blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut` | zeros | no | |
| `wop=` | `<weapon>,curve,pattern,target,freq,blendTime,mx,my,mz,hipScale,rotOffset,faScale,faBullets,faDecay,kickIndex` (14 numeric fields) | none | no | Up to 16 per weapon and 128 weapons. curve 0-5, pattern 0-3, target 0-3, kickIndex <= 7. |
| `wop_kick=` | `<weapon>,ads,gun,bullet,dir,dev,sMin,sMax,pitchScale` | none | no | Up to 24 per weapon. Any `wop_kick` installs the fire hook. |
| `wop_kickpct=` | `<weapon>,startBullets,endBullets,8 floats` | 1.0 | no | |
| `wop_spring=` | `<weapon>,<gun 0\|1>,<ads 0\|1>,accel,retAccelScale,retSpeedCurveScale,maxPitch,maxYaw` | none | no | Replaces BO3's kick integrator for that weapon. |
| `wop_tilt=` | `<weapon>,8 floats` | 0 | no | |
| `wop_alias=` | `<weapon>,<source>[,<fire ms>]` | none | the sway and IK parts are live; the wop copy isn't | Copies the source's wop block (the source has to come earlier). Every other subsystem (locomotion, sway, ik, segreload, inspect, interrupt) also treats it as an alias. |
| `wop_kickreturn=` (global) | `0\|1` | **0** | no | Installs the kick-return capture stub. Needs at least one `wop_kick`. The capture is hooked at both kickAngles copies (the second is the one the zombies game mode executes; log: `kick return: hooked (... and at the twin copy)`). |
| `wop_kickreturn=` (per weapon) | `<weapon>,<0\|1>[,maintain 0..1[,noDampening 0\|1]]` | on, 0, 0 | no | Put it before that weapon's `wop_alias` lines. |
| `wop_kick_consts=` | `iw8\|legacy` | iw8 | yes; a removed line counts as iw8 | `iw8` = the MW2019 integrator constants from the PDB build; `legacy` = the earlier estimates. |
| `wop_debug=` | `<channel 0-4>,x,y,z` | 0 | yes; a removed line counts as 0 | |
| `wop_debug_yaw=` | `<deg>` | 0 | **no**, and not reset by a reload | |
| `cam_shake=` (global) | `<pitch/yaw>,<roll>,<origin>[,<pitchUp>]` | 1,1,1,0 | yes; reset to the default | A value starting with a letter is read as a weapon name. Names that start with a digit or `_` are taken as global. |
| `cam_shake=` (per weapon) | `<weapon>,py,roll,origin[,pitchUp]` | unset (uses the global) | yes | Falls back to the wop_alias source, then the global. |
| `camera_free=` | `<0..1>` or `<weapon>,<0..1>` | 0 | yes | 1 = IW8 camera anims: `tag_camera` moves only the camera, and the gun keeps the un-animated view's position and orientation, so the camera moves independently of the gun. 0 = BO3: the gun turns with the camera. Only acts while `tag_camera` moved the view. A per-gun line needs that gun (or its `wop_alias` source) to have WOP data; the global line covers every gun. |

## 3. Locomotion and idle active: `[locomotion]` (bo3_locomotion.h)

| Key | Format | Default | Live | Notes |
|---|---|---|---|---|
| `locomotion=` | `<weapon>,walk,bob,<strides 1-64>[,<rate>]` | none | no | The walk anim locked to the bob cycle. |
| `locomotion=` | `<weapon>,jog,<leaf 185-192>[,weight 0-2[,rate[,strides]]]` | none | no | A visual-only jog loop in a juke leaf (root 184). |
| `locomotion_alias=` | `<weapon>,<source>` | none | no | |
| `idle_active=` | `<weapon>,<xanim\|*>,<leaf 194\|196\|185-192>[,weight 0-2[,rate]]` | none | partial: weight and rate | IW8's hip idle-active additive. `*` keeps the slot's own anim. Refused when it shares a root with the same weapon's `additive=` or `jog`. |
| `locomotion_jog=` | 7 floats: start,keep,startAng,keepAng,blend,adsBlend,fireBlend | 0.6,0.5,30,40,0.3,0.15,0.15 | yes; **a removed line keeps the last value** | Speed fractions and angles at which the jog starts / stays on. IW8 uses 75 degrees; 30 / 40 keeps W+A and W+D on the walk. |
| `idle_active_fade=` | `iw8\|linear[,<blend s>]` | iw8, 0.2 | yes; a removed line keeps the last value | `iw8`: weight 1 at the hip, 0 from any ADS, linear blend. `linear`: weight x (1 - ADS fraction). |
| `locomotion_debug=` | `0\|1` | 0 | yes; a removed line keeps the last value | |
| `locomotion_enable=` | `0\|1` | 1 | yes; a removed line counts as 1 | |
| `idle_active_enable=` | `0\|1` | 1 | yes; a removed line counts as 1 | |

## 4. MW19 sway: `[locomotion]` (bo3_sway.h)

Every `sway_*` line is **live** if the cfg had at least one per-weapon sway line at game start (that is when the hooks
install). The whole sway table is rebuilt on each reload, so a removed line goes back to the defaults below.

| Key | Format | Default |
|---|---|---|
| `sway_adv=` | `<w>,` 15 floats (torso part; masses > 0) | off |
| `sway_advgun=` | `<w>,` 15 floats (gun part; masses > 0) | off |
| `sway_advfire=` | `<w>,fireMs,startMs,finishMs,dzScale,toGun` | 300,200,200,0.5,0.5 |
| `sway_graph=` | `<w\|*>,<0\|1>,x0,y0,...` (2-16 knots) | linear |
| `sway_idle=` | `<w>,<1\|2>,` 16 floats | off |
| `sway_idlemisc=` | `<w>,crouch,prone,gasp` | 1,1,0 |
| `sway_stance=` | `<w>,` 16 floats | off |
| `sway_adsbob=` | `<w>,pitch,yaw,tiltP,tiltY,tiltR,tiltOffset,crouch` | off |
| `sway_alias=` | `<w>,<source>` | none |
| `sway_enable=` | `0\|1` | 1 |
| `sway_parts=` | 5 flags: adv,idle,stance,adsbob,camera idle | 1,1,1,1,1 |
| `sway_scale=` | 4 floats: torso,gun,idle,adsbob | 1,1,1,1 |
| `sway_smoothing=` | `0\|1[,clamp deg]` | 0 |
| `sway_advparts=` | 3 flags | 1,1,1 |
| `sway_gunsign=` | `1\|-1` | 1 |
| `sway_gunbobmax=` | float >= 0 | 1 |
| `sway_gunbobtrans=` | in,out seconds | 0.25,0.25 |
| `sway_boblag=` | float | 0.25 |
| `sway_idlefwd=` | timeScale,magScale | 0.001,0.01 |
| `sway_idleview=` | pitch,yaw | 0.001,0.0007 |
| `sway_substep=` | Hz, 0-2000 | 240 |
| `sway_clock=` | `game\|qpc` | game |
| `sway_bobfilter=` | Hz, 0-30 | 0 |
| `sway_debug=` | `0\|1` | 0 |

`sway_camlead` and the `frameId` / `camLead` globals mentioned in bo3_sway.h have no cfg key; they are always on.

## 5. Hand IK: `[ik]` (bo3_ik.h)

| Key | Format | Default | Live | Notes |
|---|---|---|---|---|
| `ik=` | `<weapon>,<1\|0>[,<l\|r\|lr>[,notelessWeight[,orient]]]` | none | yes, but **the hooks install only if an `ik=` line exists at start** (or the round guard is on, section 1) | The two DObjCalcSkel call sites are redirected whenever an `ik=` line exists or the guard is on, even with `ik_enable=0`.  `<weapon>` `*` is every gun without a line of its own or its alias source's (`guns = *:lr`); `ik=<gun>,0` still turns one gun off. A gun whose viewmodel lacks a hand's locator or arm chain gets that hand left alone. |
| `ik_enable=` | `0\|1` | **0** | yes; a removed line counts as 0 | Without it, IK only measures (with `ik_debug=1`). |
| `ik_alias=` | `<weapon>,<source>` | none | yes | |
| `ik_notes=` | `<xanim>,<l\|r>,<is\|ie\|os\|oe>:<t>,...` | none | yes | Supplies IK in/out markers for an anim that has no `ik_in` / `ik_out` notetracks (is / ie = in start / end, os / oe = out start / end, `<t>` in seconds). |
| `ik_noteless_busy=` | 0-1 | 0 | yes | The weight of a clip with **no** IK notes for either hand while the hands are busy: raise / drop, reload, melee, offhand (weapon states 1-5, 12-51) and inspect. IW8's clips mark those hand-offs with `ik_out` / `ik_in`; a port whose clips lost them (the warlord shotgun's shell reload) had its hands pinned to the grips through the reload and dragged part-way as they left and came back. On within 0.05 s, off over 0.15 s. Outside those states such a clip takes the `ik=` line's noteless weight as before; clips with notes keep their own curves. |
| `ik_blend=` | seconds, 0-2 | 0 | yes | |
| `ik_always=` | `0\|1` | 0 | yes | |
| `ik_debug=` | `0\|1` | 0 | yes | Also logs every solve that swings the arm (elbow moved over 1.5, shoulder over 12 deg, elbow bend over 20 deg) as `ik: BIG ... solve`, with what it was given; at most 80 lines. |
| `ik_tag=` | `<weapon>,<l\|r>,<tag>` | `tag_ik_loc_le` / `tag_ik_loc_ri` | yes | The joint that hand reaches for (MW's targets: `tag_ik_loc_le_foregrip`, `_shotgun`, `_launcher`, `_akimbo`, ...). A tag the viewmodel lacks falls back to the plain one, with a log line. Follows `wop_alias` / `ik_alias` like `ik=`. |
| `ik_fingers_fallback=` | `0\|1` | 1 | yes | A hand with no `ik_*` notes in a clip takes that clip's `fingers_*` window as its IK window (MW4 rechambers carry only fingers notes, as AutoPort's IK reads them). |
| `ik_offset=` | `<weapon>,<l\|r>,<x>,<y>,<z>[,<qx>,<qy>,<qz>,<qw>]` | none | yes | Fixed wrist-to-locator offset in the locator's frame (identity rotation if `q` omitted). Skips live calibration for that hand when set; inherits from `ik_alias` / `wop_alias`. |

Notes are read per clip from its notetracks: `ik_{in,out}_{start,end}_{left,right}_hand` (MW2019 and MWII use the same
names). Active `[start, end)` ramps are evaluated first (out before in, matching IW8, so back-to-back windows sharing a
frame ramp smoothly); outside an active ramp, a shared-frame pair lets END win (BO7 puts `*_out_start` and `*_out_end`
on frame 0 to mean "off from the start"). The weight per hand is the anim-weighted average over playing base clips that
animate that hand's arm chain (or carry notes for it); non-arm clips and BO3's ADS up/down leaves (nodes 173..175) are
excluded so they don't pull the average toward 1. The IK solves after the MW pose layers (section 19) and calibrates
only while a pose layer is fully on or absent (unless `ik_offset=` supplies a fixed offset).

BO3 builds only the bones a skeleton pass asks for, and nothing asks for `tag_ik_loc_*`; the IK'd viewmodel's passes
ask for the arm chains and the targets, each with its ancestors as BO3's own requests do (asked for alone, a bone is
built from whatever its unbuilt parent's slot held in that frame's buffer: the arm broke and jittered on tag-query
passes, `ik_debug` showed a pre-IK slip of 5 to 2000+). The IK's weight also fades in over the first 0.1 of additive
weight, so an additive fading in or out (ADS, idle_active, sway) doesn't snap the hand. A pass whose locator is more
than 12 units from the wrist is still neither calibrated on nor solved. The calibration (taken on a frame with no additive weight, so in Karelia usually ADS) is kept across a rig
rebuild, such as a reload's mag model, while the variant and its wrist and locator bones are the same. It is taken
only:

* after the hand's IK weight has been 1 for 0.15 s on this variant (a switch's first skeleton still holds the
  outgoing pose; a raise's frame 0 can sit at weight 1 just before its `ik_out`);
* with the wrist within 4 units of its locator (IW8 rigs hold about 0.35, foregrip / launcher tags 1-3). A
  hand-ported rig whose locator isn't on the hand (5-12 in Karelia) stays uncalibrated, and IK leaves that hand alone.

The solve's strength fades with the pre-IK slip: full up to 3 units (the drift BO3's per-bone additives put between
hand and gun, 0.3-2.5 in Karelia's sprints), none from 6 (the clip moves the hand on purpose, such as a pistol's
support hand in the sprint). An additive clip's own `ik_*` / `fingers_*` notes (the MW sprint's, kept by
`gen_mw_layers.py` and AutoPort when they fall inside the clip) blend over the base clips' weight, for the IK and the
pose layers alike. `ik_debug=1` also
traces the skeleton passes: how many, whether the chain was built, how many were solved or left alone.

## 6. Segmented-reload empty variants: `[segreload]` (bo3_segreload.h)

**Not live.**

| Key | Format | Default | Notes |
|---|---|---|---|
| `segreload_empty=` | `<weapon>,<end\|mw\|mw19\|mw2019\|start\|mwii\|mw2\|mw22\|off\|0>` | none | Up to 64. With any line present, 8 BG call sites are redirected (they run on the server and in client prediction). |
| `segreload_enable=` | `0\|1` | 1 | 0 means not installed. |

## 7. Inspect: `[inspect]` (bo3_inspect.h, bo3_inspect_hud.h)

**Not live.** Nothing installs unless `inspect_enable=1` **and** at least one `inspect=` line are both present.

| Key | Format | Default | Notes |
|---|---|---|---|
| `inspect_enable=` | `0\|1` | **0** | Master switch. |
| `inspect=` | `<weapon>,<1\|0>[,<seconds>]` | none | `seconds` overrides the length (default: the GDT's `lowReadyLoopTime`, else the xanim's own length). A `wop_alias` gives a PaP its source's line unless it has its own. |
| `inspect_key=` | letter or digit, F1-F24, MOUSE3/4/5, or `0xNN` | I | |
| `inspect_empty=` | `in\|out\|off\|0` (anything else means `in`) | in | Empty inspect (MWII and newer): with an empty clip, play the GDT's `lowReadyInAnim` (`in`) or `lowReadyOutAnim` (`out`) instead of the loop, timed by its `lowReadyIn/OutTime`. A blank or idle slot falls back to the normal inspect. `off` and `0` disable it. |
| `inspect_hidehud=` | `0\|1` | 0 | Also fades the whole HUD out while inspecting. The crosshair always hides. Both are done by the map's LUI from the UI models below. |
| `inspect_akimbo=` | `0\|1` | 1 | Dual-wield weapons: 1 inspects them (the inspect xanim animates both arms and guns; the left hand's idle node is faded out for the duration, and the left hand must be ready to start). 0 means they do not inspect at all. Single-wield weapons never take this path. If the akimbo checks fail at install the log says so and akimbo weapons do not inspect. |
| `inspect_debug_empty=` | `0\|1` | 0 | Debug: treat the clip as empty, to preview the empty inspects with a full mag. |

UI models published: `hudItems.weaponTech.inspecting` and `hudItems.weaponTech.inspectHideHud`.

## 8. Interrupts: `[interrupts]` (bo3_interrupt.h)

**Not live.**

| Key | Format | Default | Notes |
|---|---|---|---|
| `interrupt=` | `<weapon>,<states>,<source chain>[,<actions>]` | none | With any line present, both PM_Weapon calls are redirected (server and prediction). States: `raise first_raise quick_raise empty_raise raises reload reload_empty reload_start reload_loop reload_end reloads rechamber sprint_out all` (`sprint_out`, the sprint-out anim, is opt-in: `all` leaves it out; default actions `fire ads melee reload switch`; it cuts the sprint timer, which is a separate state machine from the weapon state). Source chain (joined by `\|`, first that resolves wins): `notetrack`, `interruptible`, `state_timer_end`, `fingers`, `statetimer`, a fraction (`0.85` / `85%`) or ms (`850` / `850ms`). Actions (joined by `+` or `,`): `fire ads sprint melee reload switch all none`. Later lines for the same weapon and state replace earlier ones. The header lists the per-state defaults. |
| `state_timer_end` scaling | automatic | | When a rule's source includes `notetrack` or `state_timer_end` and the anim has a `state_timer_end` note at fraction T < 1, the viewmodel anim's rate is multiplied by T: frames 0..T take the whole state time (2.4 s reload, note at frame 60 of 80: frame 60 at 2.4 s, the full anim 3.2 s; the tail plays out under READY). An `interruptible` note at anim fraction n is then at n / T of the state; `state_timer_end` itself is the state's native end. Fraction / ms / `statetimer` sources are state time and not rescaled. Client-side visual only: the timer is unchanged. `interrupt_debug=1` logs the rate change. |
| `interrupt_enable=` | `0\|1` | 1 | |
| `interrupt_debug=` | `0\|1` | 0 | |
| `interrupt_trace=` | `0\|1` | 0 | Debug: logs hand 0's BG weapon state / anim changes (`itrace:` lines, server and prediction ps). On its own it installs the two PM_Weapon call redirects, even with no `interrupt=` lines. |
| `interrupt_empty_melee=` | `0\|1` | 0 | Rapid melee with an empty clip, as with ammo. One code patch: the `BG_ClipEmpty` call in PM_Weapon_CheckForReload (Enhanced +0x27B3A35) becomes `xor eax,eax`, so the post-melee quick raise (state 32, which melee can interrupt) is no longer turned into an empty raise (state 1, which blocks melee) when the clip is empty. The patch is in BG, so server and prediction match. Independent of `interrupt=` lines and `interrupt_enable`. |

## 9. Perf and diagnostics: `[general]` (bo3_perf.h, bo3_additive.h)

| Key | Format | Default | Live | Notes |
|---|---|---|---|---|
| `cfg_dump=` | `0\|1` | 0 | no | Writes `weapon_tech.cfgdump.txt` (parsed state hashes) and `weapon_tech.cfgnorm.txt` (the flat lines read) next to the log; see [Checking a cfg](#checking-a-cfg-cfg_dump). |
| `perf_eventhooks=` | `0\|1` | 1 | **no** (a live edit logs "live" but does nothing) | 1 redirects the registration call and both tree-build calls whenever the anim hook is in. |
| `perf_cfgwatch=` | `0\|1` | 1 | **no** (same) | 1 starts the watcher thread. |
| `perf_pollms=` | 100-60000 | 2000 | yes; a removed line keeps the last value | Fallback poll interval for the variant table. |
| `perf_hotlog=` | `0\|1` | 0 | yes; a removed line keeps the last value | |
| `perf_timing=` | `0\|1` | 0 | yes; a removed line counts as 0 | A timing report every 10 s. |

No key: every time-driven layer (additive / slot recoil scrubs, idle_active and locomotion, sway, the slide gesture, the
WOP patterns = cam shake and gun kick, hand IK) runs on a game clock: the wall clock, held while the client time has not
moved for 50 ms, i.e. while the solo pause menu has the game stopped. The layers hold their pose and carry on from it
when the game runs again. Log: `gameclock: paused ...` / `gameclock: running again ...`. Inspect already runs on client
time.

### Splitscreen

Every viewmodel layer keeps its state per local player (bo3_client.h): additives, slots, ammo hide, kick, camera, sway,
locomotion, sprint and pose layers, scripted reload hubs, the slide gesture and hand IK. Nothing to configure. These follow
player 1 only: gestures (and `gesture_slide`), LUI-in-scope, scope relief, scope view, and toggle-ADS through a reload.

## 10. Slide, dive to prone and viewmodel FOV: `[slide]`, `[dtp]`, `[vmfov]` (bo3_slide.h, bo3_dtp.h, bo3_vmfov.h)

All are **opt-in**: with no `slide_enable=1` / `dtp_enable=1` / `vmfov=` line nothing is installed and nothing changes.

### Slide (MW2019 slide)

IW8 slide movement in BG (server Pmove and client prediction run the same hooks, from the ps, the usercmd and the cfg
only, so they match) plus the MW slide gesture as an additive viewmodel layer. `slide_enable` and the hook set are read
at start, and so are `slide_gesture_off` and `slide_gesture_anims`; everything else is **live** when the cfg is the
loose file (the slide code has its own watcher, 0.5 s). Unknown `slide_*` keys are logged as bad lines.

| Key | Format | Default | Notes |
|---|---|---|---|
| `slide_enable=` | `0\|1` | **0** | Master switch, start only. |
| `slide_suit=` | `<preset>` or `<key>=<v>[,<key>=<v>...]` | `iw8_defaultsuit_mp` | Presets: `iw8_defaultsuit_mp` (every MP / operator suit) or `iw8_defaultsuit` (SP: inAcceleration 2.8, frictionScaleBlocked 0). Overrides use the SuitDef names without the `slide_` prefix: `inTimeMs inMaxSpeedScale inAcceleration max_time_ms frictionScaleNormal frictionScaleDownhill frictionScaleUphill frictionScaleBlocked outTimeMs outFrictionScaleStart outFrictionScaleFinish inAirTimeMs inAirFrictionScaleStart inAirFrictionScaleFinish strafe_speed_scale jump_speed_scale sprintDelayMs viewBlendInTimeMs viewBlendOutTimeMs player_sprintSpeedScale player_crouchSpeedScale`. Repeatable (later keys override). |
| `slide_dvars=` | `<key>=<v>[,...]` | PDB defaults | The exe-only IW8 dvars: `min_required_velocity` 140, `min_continue_velocity` 50, `subsequentSlideTime` 1000, `subsequentSlideScale` 0.15, `lateJumpGraceMs` 300, `cameraPitchOffset` 15, `cameraRotateTimeMs` 1100, `cameraAlignmentEaseMode` -1 (-1 = BO3's own ease, 2), `view_angles` `-3 0 -1` (three numbers, space separated), `viewInterpType` 1, `stopspeed` 100, `friction` 5.5. |
| `slide_ads_ends=` | `0\|1` | 1 | ADS ends the slide. |
| `slide_sprint_lock=` | `0\|1` | 0 | No sprint for `sprintDelayMs` after a slide. |
| `slide_camera=` | `0\|1` | 0 | IW8 camera: pitch eased to `cameraPitchOffset` over `cameraRotateTimeMs` (0 = BO3's 10 degrees / 500 ms). |
| `slide_view=` | `0\|1` | 0 | IW8 view angle offsets blended `viewBlendIn/Out` (0 = BO3's -8 / -7 and roll bounce). |
| `slide_snap_round=` | `0\|1` | 1 | While sliding, BO3's per-step velocity truncation becomes round-to-nearest. 0 keeps BO3's truncation, which drains roughly 150-300 u/s^2 at high frame rates. |
| `slide_gesture=` | `0\|1` | 1 | The legacy juke-slot slide gesture layer (only with `slide_enable=1`). Prefer `gesture_slide=` (section 16) for new ports; 0 turns this legacy layer off while leaving `gesture_slide=` active. |
| `slide_gesture_nodes=` | `in,loop,out` | `187,188,191` | Leaves under root 184. |
| `slide_gesture_blend=` | `fadeIn,fadeOut,crossfade` (s) | `0.1,0.15,0.12` | Root fade in, root fade out, leaf crossfade. |
| `slide_gesture_weight=` | float | 1 | Root weight. |
| `slide_gesture_fps=` | float | 30 | The gesture xanims' frame rate (frame count = length x fps). |
| `slide_gesture_ref=` | `0\|1` | 1 | Frame 0 is the additive reference (played frames start at 1). |
| `slide_gesture_off=` | `<weapon>` (repeatable, up to 32) | none | No gesture layer (and no native-anim swap) for that weapon. Start only. |
| `slide_gesture_anims=` | `<weapon>,<in>,<loop>,<out>` (repeatable, up to 256) | none | That weapon's gesture xanims, written into its in / loop / out leaves (`slide_gesture_nodes`) before its viewmodel tree is built, the way `additive=` writes its slot. Use it to give a gun the gesture without filling its GDT juke fields, to reuse another gun's set (an alt mode on the same skeleton, say), or to override the GDT's. `-` for a leaf keeps the GDT's name there. The last line for a weapon wins. Every xanim must be loaded (an `xanim,<name>` line in the zone or one of its zpkgs, or a weapon that names it); a name that isn't loaded leaves the gun without the layer (the log says why). Start only. In `[slide]` it is `gesture_anims = ...`; in `[weapon:<name>]`, `slide_gesture_anims = <in>,<loop>,<out>`. A base gun and its PaP can share one slot-name array, so a line for one can show on both. |
| `slide_native_anims=` | `swap\|keep` | swap | `swap`: for guns with the layer, slots named `*slide_in` / `slide_loop` / `slide_out` / `slide_air_in` / `slide_in_air` are pointed at the gun's idle name, so BO3's own slide anims do not play under the gesture. Applied when a variant is first seen and again right before each of its tree builds, so it holds from the first raise. |
| `slide_debug=` | `0\|1\|2\|3` | 0 | 1: start / end / jump lines. 2: also a per-frame speed trace while sliding and for 600 ms after. 3: also velocity probes around PM_Accelerate / PM_StepSlideMove and between frames. |

The gesture runs from the viewmodel anim hook and stands down for reload, raise, drop, melee and offhand; ADS fades it.
A gun that the gesture system plays the slide for (`gesture_slide=`, section 16) gets no layer here; the native anim
swap still applies to it.
Dual-wield guns get no gesture.

Where a gun's gesture anims come from: BO3 has no anim slot for a slide additive, so the layer borrows the juke leaves
under additive root 184, which zombies never plays (no juke, and the engine zeroes 184..192 every frame unless
juking). By default the GDT juke fields hold them: `jukeForwardAnim` = in (187), `jukeBackwardAnim` = loop (188),
`jukeForwardADSAnim` = out (191). `slide_gesture_anims=` fills or overrides the same leaves from the cfg. Each
xanim is an additive whose frame 0 is the gun's own idle (the reference) and frames 1..N the gesture at
`slide_gesture_fps`; the loop is played wrapped over frames 1..N. Example, a GL alt mode taking its PaP's set:

```ini
[slide]
gesture_anims = ar_mike16_kar_upgraded_gl_zm,vm_p01_ar_mike16_ubgl_slide_in_additive,vm_p01_ar_mike16_ubgl_slide_loop_additive,vm_p01_ar_mike16_ubgl_slide_out_additive
```

Log lines: `slide: <weapon> (variant N): gesture slot 187 '' -> '<xanim>' (slide_gesture_anims)` when a name is
written, `slide: <weapon> (variant N): gesture slots 187 '...', 188 '...', 191 '...'; K native slide slot(s) swapped`
per gun with the layer, and the first time each gun is held `slide: gesture layer ON for <weapon> (variant N); frames
in A loop B out C` (or `off: <why>`).

### Dive to prone (`dtp_*`)

BO2's dive to prone for every player on the map, with or without the MW slide (over it, the dive's hooks run first). The
movement runs in BG from the playerState, the usercmd and the cfg only, so server and prediction match; **every player
needs the same cfg**. `dtp_enable` and `dtp_anims` are read at start, the rest is live. Unknown `dtp_*` keys are bad lines.
The defaults dive on the slide key while sprinting, in place of BO3's slide.

| Key | Values | Default | Effect |
|---|---|---|---|
| `dtp_enable=` | `0\|1` | **0** | Master switch (`[features] dtp`), start only. |
| `dtp_trigger_bits=` | `<n>[,<n>...]` (up to 4) | 39 | Buttons whose press dives: 39 slide, 8 prone, 9 crouch. |
| `dtp_need_sprint=` / `dtp_need_stand=` | `0\|1` | 1 / 1 | Only while sprinting / from standing. |
| `dtp_min_speed=` | u/s | 3.16 | The least speed to dive at. |
| `dtp_no_slide=` | `0\|1` | 1 | BO3's (and the MW) slide never starts. |
| `dtp_speed=` | u/s | 0 | Launch speed along the view; 0 keeps the player's own velocity (BO2). |
| `dtp_up=` | u/s | 500 | Upward launch speed. |
| `dtp_jump_height=` / `dtp_apex_ms=` | units / ms | 39 / 400 | The rise stops at this height and is held until this long after the launch; -1 = no hold. |
| `dtp_slide_ms=` | ms | 300 | The ground slide after landing (friction comes in over it). |
| `dtp_cooldown_ms=` | ms | 1500 | From a dive's end to the next. |
| `dtp_no_jump_ms=` / `dtp_no_sprint_ms=` / `dtp_no_fire_ms=` | ms | 100 / 100 / 0 | No jump / sprint / fire this long after a dive (never during one). |
| `dtp_prone_first_ms=` | 0..500 | 150 | Go down first, launch once prone or after this long. 0 = launch at once. |
| `dtp_prone_ms=` | ms | 500 | Prone is held this long after the dive. |
| `dtp_freeze_input=` / `dtp_end_stop=` | `0\|1` | 1 / 0 | Movement keys ignored in the dive / velocity zeroed at its end. |
| `dtp_fall_damage=` / `dtp_fall_min=` / `dtp_fall_max=` | `0\|1` / units / units | 1 / 65 / 200 | BO2's rule for a dive: none below min, a kill from max, linear between. The engine's perk, water and no-damage-ground rules still apply. |
| `dtp_sounds=` | `0\|1` | 1 | Plays the aliases `fly_dtp_launch_plr` and `fly_dtp_collide_plr` to the diving player. The map supplies them. |
| `dtp_cam_ms=` | ms | 750 | Length of the camera dip with `dtp_prone_first_ms=0`. |
| `dtp_anims=` | `<weapon\|*>,<in>,<loop>,<out>` (repeatable, up to 256) | none | The gun's dive xanims (an empty field leaves that one alone). GDT key `wtDtpAnims`. |
| `dtp_debug=` | `0\|1\|2` | 0 | 1: press (with the reason it was refused), start, land, end, slots. 2: also a line per frame. |
| `dtp_notify=` | any | - | Accepted and ignored: script notifies from inside the movement code crash the script VM. |

**First person.** The dive plays the engine's own dive weapon states in the GDT slots `swimDiveIn` / `swimDiveLoop` /
`swimDiveOut` (149-151), timed by `diveInTime` / `diveOutTime`. A gun's `dtp_anims` line wins, then the GDT slots, then its
`leap_in` / `leap_loop` / `leap_out`, then its `slide_in` / `slide_loop` / `slide_out`, so a gun needs nothing to dive.
These are full anims, not additives, and must be in the zone.

**Third person** is not included. The dive raises BO2's anim script events, but BO3's stock player animscripts have no dive.

**Scripts.** `self AllowProne(false)` turns the dive off for a player. A weapon that blocks prone can't dive.

### Viewmodel FOV pin (`vmfov*`)

BO3 draws the gun with the world projection and has no viewmodel FOV dvar. The pin is a placement compensation: the gun
is moved along the view axis so that at a reference depth it has the on-screen size it would have at the pinned FOV:
`shift = (tan(vmfov/2) / tan(worldFov/2) - 1) * vmfov_depth`, clamped to +-`vmfov_max` (negative = toward the eye). A
pure view-axis move keeps the sights on the crosshair at full ADS. It is exact at `vmfov_depth` only. BO3's own hip pull
(`2 * clamp((cg_fov - 65) * 0.05, 0, 1) * (1 - adsFrac)` units) is taken out, so the result replaces it. The world FOV
used is the one the frame is drawn with, latched at hip, so the ADS zoom never feeds the shift.

All `vmfov*` lines are live while the game runs, **but the hook is only installed if vmfov is on at load**; asking for it
live when it was off at load logs `restart the game`.

| Key | Format | Default | Notes |
|---|---|---|---|
| `vmfov=` | `off\|mw\|ramp\|<degrees>` | off | `<degrees>`: pin the gun at this FOV in `cg_fov`'s convention (horizontal degrees at 4:3; 65 = BO3's and MW2019's base FOV, which the viewmodels are authored for). `mw`: MW2019's default: the gun at the world FOV with IW8's hip pull, `-6 * clamp((worldFov - 70) / 15, 0, 1) * (1 - adsFrac)`, in place of BO3's. |
| `vmfov_ads=` | `fade\|hold` | fade | `fade`: the shift fades out with the ADS fraction, so at full ADS the gun is the stock one. `hold`: the hip shift is kept through ADS. |
| `vmfov_ramp=` | `a,b,c,d` | `80,120,80,95` | For `vmfov=ramp`: the world FOV (the FOV menu's number: horizontal degrees at 16:9) from `a` to `b` maps linearly to the gun FOV `c` to `d`; at or below `a` there is no shift, above `b` it stays at `d`. |
| `vmfov_depth=` | units | 20 (ramp: 10) | Reference depth for `<degrees>` and `ramp`. |
| `vmfov_max=` | units | 3 for `mw`, 6 otherwise | Largest shift either way. MW2019 pulls up to 6, which looks too far back at BO3 FOVs around 100+. |
| `vmfov_debug=` | `0\|1` | 0 | 1 Hz log line: world FOV (now / hip), ADS fraction, shift. |

## 11. Stencil: `[features] stencil` (bo3_stencil.h)

**Opt-in**, off by default. For every depth-writing technique BO3 builds a second, "forced" depth-stencil state that
throws the material's stencil away (ALWAYS / REPLACE). The depth prepass and the gbuffer lists for dynamic entities and
the viewmodel draw with it, to tag moving pixels for motion blur, so a gun part can't stencil-test and a scope lens can't
cut away the gun behind it. `stencil` rebuilds that variant from the material's own stencil (a pass op of Keep becomes
IncrSat, so a part that only tests still tags its pixels for motion blur). The materials must set up the stencil
themselves (the lens writes a ref, the parts behind it test it); this only stops the engine overriding it.

**Camos.** A camo is a separate decal pass over the gun, and stock camo techsets don't test the stencil, so without
help a camo paints the gun body the lens hides right into the scope view. With `stencil` on, every camo material that is
drawn over a stencil-tested gun material gets the gun's stencil test (same function and ref, ops Keep so it never
writes). Only the techniques' state maps change: no new materials or camo assets are needed. Camo materials and
techsets are shared, so the test applies to those camos on every gun; that only hides camo where the stencil holds the
ref (128 for Karelia's and the stock lenses), so guns without a stencil lens keep their camo.

The stencil test alone isn't enough: the camos are drawn after the dynamic entities (zombies, script models, FX
models, doors), and those draw with the forced stencil too, so one behind the lens overwrites the 128 there and the
camo paints the hidden gun parts over it. So the camo techniques also get depth Equal instead of lessEqual: a camo is
drawn on its own gun surface, so it only passes where that surface is what's on screen, and where the lens cut the
surface away the depth is whatever is behind it. Techniques that write depth or use a polygon offset keep their test.

| Key | Values | Default | Meaning |
|---|---|---|---|
| `stencil=` | `0\|1` | 0 | Same as `[features] stencil = on\|off`, and the same line stub_boot.cfg took. |
| `stencil_camo=` | `0\|1` | 1 | 0 leaves camos alone (they show through stencil scopes again). |
| `stencil_camo_depth=` | `0\|1` | 1 | 0 leaves the camos' depth test alone (stencil only: camo shows through the lens where an entity is behind it). Turn it off if camos flicker or break up on guns. |
| `stencil_debug=` | `0\|1` | 0 | A log line per camo material given the stencil test, and one per technique (depth byte before -> after). |

It changes zone data only, never the exe's code, so it runs on Enhanced and retail alike, and on an exe the weapon hooks
don't support (as long as R_GetDepthStencilState is found). `init()` patches the loaded technique sets on every call;
after the first call, a thread patches again after each zone load, once no zone is loading or unloading (a mod's
`init()` runs at launch, before any level). The log has one line per pass:

    stencil (init): 571 techsets, 231 state maps, 3 patched; 151 camos, 12 camo material(s) now stencil-tested
    (94 technique(s), <n> with depth Equal); 25.4 ms, camos 22.7 ms (getter +1dedb30, pools +f3b0c70)

### The scope shaders (`kit/share/raw`)

The DLL only stops the engine overriding the stencil; the materials do the masking. The kit ships the material types
(techsets) Karelia uses, laid out like the game folder: copy `kit\share\raw\techsetdefs_stable\blak\` into both
`share\raw\techsetdefs_stable\blak\` and `share\raw\techsetdefs_stable_toolsgfx\blak\`, and
`kit\share\raw\shaders_stable\blak\` into both `share\raw\shaders_stable\blak\` and
`share\raw\shaders_stable_toolsgfx\blak\`. They then show up as material types in APE.

| Material type | Put it on | Stencil |
|---|---|---|
| `blak_scope_lens` | the ADS lens: zoom, vignette, eye relief, dirt and reticle in one pass | writes 128 (as `distorted_scope`) |
| `blak_scope_lens_lite` | the reticle disc of a cut-out scope (`attachViewModel2`) on a gun that doesn't use weapon_tech: the scope shadow and the reticle, no zoom, distortion or scene resolve. Takes `reticle_dynamic_post_blur`'s fields as they are, or `blak_scope_lens`'s two masks | none |
| `blak_scope_stencil_mask_ads` | a copy of the lens surface: an invisible disc drawn in the depth prepass, only once the scope is most of the way into ADS | writes 128 before the gbuffer pass |
| `blak_scope_stencil_mask` | the same, at hip too | writes 128 before the gbuffer pass |
| `blak_lit_weapon_stencil_masked` | gun parts behind the lens (`lit_weapon` otherwise) | skips pixels holding 128 |
| `blak_reticle_stencil_128` / `blak_reticle_dynamic_stencil_128` | reticles (`reticle_post_blur` / `reticle_dynamic`) | draws only where it is 128 |

Each techsetdef's header comment has the details. Without `stencil`, the viewmodel's gbuffer lists use the engine's
forced stencil instead of the masked parts' test, and camos show through the lens.

It replaces stub_boot's `stencil=1` and T7Overcharged's stencil override (Enhanced only). Running either alongside it is
harmless: a patched state map rebuilds to the same state.

---

## 12. Scope view (experimental): `[scopeview]` (bo3_scopeview.h)

Enhanced only, proof of concept. A scoped weapon's magnified view renders through BO3's extracam: a second scene
view in the same frame, into its own target. The main view doesn't zoom while aimed, the lens shows the second view
at native resolution (one texel per screen pixel), and the world stays visible around the scope. Research and engine
addresses: `docs/research/EXTRACAM_SCOPE.md`.

| Key | Values | Default | Effect |
|---|---|---|---|
| `scopeview=` | `<weapon>[,<size>[,<zoom>]][,back=<u>][,cover=<f>][,adszoom=<x>][,forward=<u>][,mainfov=<deg>][,zoomin=<f>][,zoomout=<f>]` | size 0, zoom 1.8 | The weapon's scope renders as a second view into a `<size>` x `<size>` target that the lens maps one texel per screen pixel around the screen centre. 0 = cover x the screen height (re-sized with the resolution). `<zoom>` must equal its lens material's Zoom (`cg01_z`): the lens shows the weapon's own ADS view divided by it. The named options set `scopeview_back` / `_cover` / `_adszoom` / `_forward` / `_mainfov` for this weapon only. |
| `scopeview_cover=` | fraction of the screen height | 0.6 | The automatic target size. The lens is black past the target's edge, so it must cover the lens at full ADS (with some room for sway). Larger costs more. |
| `scopeview_hipfov=` | 0 / 1 | 1 | 1: the main view doesn't zoom while aimed. The weapon variant's ADS focal lengths are set to the hip focal length, so the engine itself keeps the hip FOV (world and gun); the originals give the lens its magnification. 0 leaves the weapon alone. |
| `scopeview_adszoom=` | factor, 1 or more | 1 | With hipfov: the main view still zooms this much while aimed (1.2 = 20%). |
| `scopeview_mainfov=` | degrees (cg_fov's convention: 4:3 horizontal), 0 or 20..150 | 0 (off) | With hipfov: at full ADS the main view, and so the gun, is at this absolute FOV whatever the hip FOV is. MW2019 authors it per optic (`scene.adsZoomFov0`: ACOG 25..32, sniper scopes 15..23). Replaces `scopeview_adszoom`. |
| `scopeview_zoomin=` / `scopeview_zoomout=` | 0..1 | 0 (the weapon's own) | The ADS zoom window: the FOV zoom runs over the last this-much of the ADS fraction (BO3 weapons: `adsZoomInFrac` / `adsZoomOutFrac`, 0.5 / 0.4 as ported). MW2019 applies its window only to weapons with a scope overlay; everything else zooms over the whole ADS, so 1 / 1 matches it. Per weapon: `zoomin=`, `zoomout=` on the `scopeview=` line. |
| `scopeview_back=` | units | 0 | With hipfov: at full ADS the gun sits this much farther from the eye (negative = nearer), which sets the scope's size on screen. |
| `scopeview_adsres=` | percent | 0 (off) | At full ADS the world renders at this scene resolution (the engine's own resolution percent, upscaled as usual), and the scope view is put back at native resolution after the upscale (see below). Load time to install; the value is live. |
| `scopeview_adsdetail=` | 0..1 | 1 | With adsres: how much of the native lens replaces the upscaled one (0 = none). The native replay is brought to the engine's look by a smooth gain (engine / native, both blurred at the scene's scale). |
| `scopeview_idlefov=` | degrees | 0.5 | The extracam's FOV out of ADS. It keeps rendering, so its render targets stay allocated (no hitch on the next ADS), but culls almost everything. |
| `scopeview_entity=` | entity number, or -1 | 0 | The entity the extracam is anchored to. The engine only runs an extracam whose entity is valid; -1 leaves it to a script's `SetExtraCam`. |
| `scopeview_forward=` | units | 40 | The scope view starts this far ahead of the eye, on the view axis (the aim point is unchanged), so the gun is behind it: in the scope view the gun is drawn with the world. At 24 the india's bolt cycle swung the gun into the scope. Anything nearer than this doesn't show in the scope (e.g. a wall you're pressed against). |
| `scopeview_viewmodel=` | 0 / 1 | 0 | 0: the scope view's depth-hack viewmodel lists are emptied. That doesn't keep the gun out (in the scope view it is drawn with the world); `scopeview_forward` does. Load time only. |
| `scopeview_debug=` | 0 / 1 | 0 | Log the extracam's state once a second while the weapon is held. |

All keys but `scopeview_viewmodel` are live (re-read when the cfg changes); a weapon only gets the scope view if
scopeview was installed at load.

The lens needs the material type `blak_scope_lens_extracam` (kit/share/raw): `blak_scope_lens` with the view taken
from `extracamTexture1`, and the same fields. weapon_tech passes the lens the engine's ADS fraction and the scope
view's size through the main view's `extraCamParam` code constant, so the material's full-ADS lens size (`cg03_w`)
and scope view size (`cg04_z`) aren't used with scopeview, wherever the gun sits. Debug view `cg03_x` 9 shows red
where the lens samples past the scope view's edge (raise that weapon's `cover=`), 8 the values passed in.

The scope's size on screen is set by `back=`. Negative values pull the gun toward the eye, and the eyepiece grows
roughly as 1 / its distance. The limit is the near plane: the india's lens sits ~2.5 units ahead of the eye, so from
about -2.5 it starts to vanish. The cover has to grow with it. Measured on the india with debug view 9 (lens radius
as a fraction of the screen height):

| `back=` | lens radius | cover needed |
|---|---|---|
| 0 | ~0.15 | 0.6 |
| -1.5 | ~0.25 | 0.65 |
| -2 | ~0.3 | 0.75 |
| -2.5 | ~0.45 | 1.0 |

The scope view's cost goes with cover squared. The india uses `back=-2,cover=0.75`.

**Lower-resolution world while aimed (`scopeview_adsres`).** The lens is drawn in the main scene, so a smaller
scene upscales it too. weapon_tech puts it back in D3D:
- it redirects the renderer's five DrawIndexedInstanced call sites;
- it replays the lens draw at the scene's size and at the display's;
- right after the engine's upscale, it multiplies in the detail the scene size lost. The HUD draws after that.

Requirements and costs:
- **Material:** nothing extra: the lens maps the target by the screen height from `extraCamParam` at any scene
  size.
- **Memory:** both resolutions' render-target sets are kept allocated, so switching doesn't hitch (one frame of
  ~16 ms against ~9 ms at the switch, measured).
- **Measured at 720p in zm_repl, full ADS at 50%:** frame GPU time 2.89 ms -> 2.42 ms; the main gbuffer draw
  0.21 -> 0.07 ms.
- **Sharpness inside the lens** (mean absolute Laplacian): native 7.5, upscaled 4.0, put back 8.4.

---

## 13. Stock past 1023: `[features] ammo_cap` (bo3_ammocap.h)

**Opt-in**, off by default, map-wide. Read at start (not live).

BO3 keeps reserve ammo as an int in the playerState, but the snapshot sends each changed `ammoNotInClip` slot clamped
to 1023 in 10 bits. The server's count is right (`GetWeaponAmmoStock` returns 1500) while the client's playerState, so
the HUD and the client's prediction, stops at 1023. `ammo_cap = on` widens that field to 16 bits (0..65535) on both
ends of the wire. Clip ammo stays 10 bits.

The four patches go in together or not at all (every site is checked first):

| Site | Enhanced RVA | Retail RVA | Change |
|---|---|---|---|
| writer clamp register (MSG_WriteDeltaPlayerstate) | `0x2250067` `mov r13d,3FFh` | `0x2128EF0` `mov r12d,3FFh` | 3FFh -> FFFFh |
| writer compare | `0x22500F5` `cmp edx,400h` | `0x2128F2C` `cmp eax,400h` | 400h -> 10000h |
| writer bit count | `0x22500EA` `mov r8d,0Ah` | `0x2128F31` `mov r8d,0Ah` | 10 -> 16 |
| reader bit count (MSG_ReadDeltaPlayerstate) | `0x2240564` `mov edx,0Ah` | `0x2106974` `mov edx,0Ah` | 10 -> 16 |

Log line: `ammo_cap: stock ammo is sent in 16 bits ...`.

**It changes the network format.** In co-op, every player, the host included, must have it on; the cfg baked into the
map gives everyone the same switch. A player without it (another exe, or the DLL not loaded) misreads every snapshot that
carries a stock change and drops with a parse error. A demo recorded with it on plays back only with it on. The patch
goes in at the map's first Lua init, before the player's first playerState snapshot is built. Hot-reloading the DLL
mid-game (the harness) flips the format between two snapshots.

Tested on Enhanced in the harness. The retail sites were found by the same byte patterns in the decrypted retail dump and
are checked before patching, but they haven't been run.

## 14. Scripted reloads (count, fast mag & ADS): `[scripted_reload]` (bo3_screload.h, bo3_vmnodes.h)

**Not live.** Retail: mapped and installs; not yet played in game on retail. Supports both MW2019+ count reloads (e.g. a
5-round Mosin at 2 rounds plays `reload_3`) and standard-magazine fast (Speed Cola) and ADS reloads (`any` / `*` key).
Design and research: `docs/research/SCRIPTED_RELOAD.md`.

Section `[scripted_reload]`: short keys get the `scripted_reload_` prefix (`fast = perk`, `fallback = <gun>,clamp`),
and full keys (`scripted_reload = <gun>,loaded,...` or `scripted_reload = <gun>,any,...`) work there or anywhere. A gun
with no lines of its own takes its `wop_alias` source's (a PaP with only a `fallback` line keeps its fallback and
inherits its source's clips).

| Key | Format | Default | Notes |
|---|---|---|---|
| `scripted_reload=` | `<weapon>,<old\|loaded>,<count>,<xanim>[,<add ms>][,set:<hip\|ads\|fast\|fast_ads>][,empty]` or `<weapon>,any,<xanim>[,<add ms>][,set:...][,empty]` | none | Up to 64 lines per gun, 192 guns. `any` (or `*`; `any,0,<xanim>` also accepted) matches any round count for standard-mag fast / ADS reloads. Priority within the active set: exact count (`empty` first), clamped count, `any,empty` (at clip 0), plain `any`, then stock (if the `fast` set has no match, falls back to `hip`, then stock). With `scripted_reload_fast=off`, a gun with only `fast`/`fast_ads` lines stays completely stock. A `set:ads`-only gun crossfades its ADS clip over the stock hip reload. `<add ms>` is when rounds are added; without it, a `reload_add` notetrack is used, else the stock ratio. |
| `scripted_reload_fallback=` | `<weapon>,<clamp\|stock>` | stock | A count with no line: `clamp` takes the line with the nearest count (in rounds loaded; the larger on a tie), `stock` plays the stock reload. Example: a 12-round PaP whose clips stop at 10. |
| `scripted_reload_account=` | `0\|1` | 1 | 1: an `old` key counts the rounds the stock can actually supply (below). 0: it matches the clip as it is. |
| `scripted_reload_toggle_ads=` | `0\|1` | 1 | Keeps toggle-ADS through a reload on guns with `reloadWhileAds`; BO3 cancels it on every gun. Installs with the viewmodel hook, even without `scripted_reload=` lines. Start only. |
| `scripted_reload_ads_hold=` | `0\|1` | 1 | A gun with `ads` / `fast_ads` lines gets WeaponDef `reloadWhileAds` set, so ADS stays up through its reloads. 0 leaves that to the GDT (`"reloadWhileAds" "1"`). |
| `scripted_reload_fast=` | `off\|perk\|perk2x` | off | Which perk picks which clips is the map's call. `perk`: the `fast` / `fast_ads` sets play while the fast-reload perk (Speed Cola) is on, at the clip's own speed (MW sleight of hand; BG's 2x perk drain is cancelled for them). `perk2x`: the same, with BO3's 2x on top. |
| `scripted_reload_enable=` | `0\|1` | 1 | 0 means not installed. |
| `scripted_reload_debug=` | `0\|1` | 0 | Begin / bind lines and a 1 Hz trace while reloading (the begin lines need `perf_hotlog=1`). |
| `vmnodes_extra=` | count | 0 | Grow the viewmodel tree by at least this many entries even when no feature asks. Scripted reload sizes the tree itself. |
| `vmnodes_debug=` | `0\|1` | 0 | Hub bind lines. |

Choosing the clip (the gameplay and the viewmodel make the same choice from the same playerState):
- **Rounds loaded:** `missing = clipSize - clip`, and `loaded = min(missing, stock)` (what BG will add).
- **`loaded` keys** match that count directly. This is MW's own naming: `reload_N` loads N rounds.
- **`old` keys** match the clip the reload would have begun with if the stock covered it: `clipSize - loaded`. While
  the stock lasts that is just the clip.
- **Sets:** the `fast` set is used under the perk when `scripted_reload_fast` is on and the gun has `fast` lines;
  otherwise `hip`. An `ads` / `fast_ads` line with the same key and count is its ADS twin.

The MW4 Mosin. Add times are the source clips' last `reload_add` notes; the ADS twins take the base clip's add:

```
scripted_reload=marksman_moscar_kar_zm,loaded,1,vm_rex_dm_moscar_kar_reload_1,1700
scripted_reload=marksman_moscar_kar_zm,loaded,1,vm_rex_dm_moscar_kar_reload_1_ads,set:ads
scripted_reload=marksman_moscar_kar_zm,loaded,1,vm_rex_dm_moscar_kar_reload_fast_1,1567,set:fast
scripted_reload=marksman_moscar_kar_zm,loaded,1,vm_rex_dm_moscar_kar_reload_fast_1_ads,set:fast_ads
... the same for 2 (2400 / fast 2000), 3 (2233 / 1900), 4 (2233 / 1900), 5 (2467 / 2200)
```

The whole Mosin and PaP set is in `examples/scripted_reload_mosin.cfg`. Its PaP (12-round clip; the xmag clips go to 10, and `xmag_reload_empty_7` loads 7 into an empty gun):

```
scripted_reload_fallback=marksman_moscar_kar_upgraded_zm,clamp
scripted_reload=marksman_moscar_kar_upgraded_zm,loaded,1,vm_rex_dm_moscar_kar_pap_xmag_reload_1,1700
... 1..10 in the four sets (hip adds 1700 2400 2230 2230 2500 3500 4170 4500 4500 4830; fast 1570 2000 1900 1900 2200
    3270 3730 3800 3800 4470)
scripted_reload=marksman_moscar_kar_upgraded_zm,loaded,7,vm_rex_dm_moscar_kar_pap_xmag_reload_empty_7,4170,empty
scripted_reload=marksman_moscar_kar_upgraded_zm,loaded,7,vm_rex_dm_moscar_kar_pap_xmag_reload_empty_7_ads,set:ads,empty
scripted_reload=marksman_moscar_kar_upgraded_zm,loaded,7,vm_rex_dm_moscar_kar_pap_xmag_reload_fast_empty_7,3730,set:fast,empty
scripted_reload=marksman_moscar_kar_upgraded_zm,loaded,7,vm_rex_dm_moscar_kar_pap_xmag_reload_fast_empty_7_ads,set:fast_ads,empty
```

How it works:
- **Gameplay (BG; server and client prediction run it):** after the reload begin (`0x1427B06B0`, its three call
  sites; chained onto segreload's redirects when those are in), weaponTime becomes the chosen clip's length and
  weaponDelay its add time. BG still adds the rounds when weaponDelay runs out. The ps anim stays RELOAD /
  RELOAD_EMPTY, so the engine's rules keyed on it hold.
- **Viewmodel:** the viewmodel tree is grown past 197 entries (the XAnim_s allocation in the tree build, patched at
  start). Nodes 40 (reloadAnim) and 41 (reloadEmptyAnim) become hubs over [the stock clip + every line's clip]. Each
  reload restarts the chosen child and its ADS twin, at their own speed with their own notetracks.
  - The twin pair is crossfaded by the ADS fraction every frame (same length, same time), so going in or out of ADS
    mid-reload blends.
  - A count without a line plays the stock reload at the stock time.

Limits:
- **A bolt gun reloaded with the bolt still to cycle** (an empty Mosin: BG state 14) spends weaponDelay twice: first
  on the bolt (BG's own delay is kept), then BG re-arms it from the GDT add (`0x1427B29E0`). That re-arm is redirected
  (2 call sites) to the entry's add minus the bolt delay, so the rounds land at the clip's own add there too.
- **Toggle ADS:** BO3's client cancels toggle-ADS (`+toggleads_throw`, the default mouse2 bind) when a reload starts.
  On a gun with `reloadWhileAds` (any gun with ADS lines here, or set in the GDT) weapon_tech keeps the toggle, so
  toggle-ADS players stay aimed through the reload as hold-ADS players do (`scripted_reload_toggle_ads=0` restores
  BO3's cancel). Other guns still drop out of ADS as before.
- **The DLL has to load before the first spawn.** The XAnim_s is allocated once per process. A DLL hot-loaded into a
  running game logs that the tree can't be grown and the clips don't play; the gameplay times still change.
- Purpose slots (`bo3_slots.h`) combine with scripted reloads and the sprint layer on one gun. The hubs don't touch
  the nodes slots check, and the slots' layout check accepts the root's grown child count.

Tested on Enhanced in the harness (zm_repl, Mosin):
- every hip count, with the right ammo each time;
- an empty reload with 2 in reserve (`reload_2`, 2 rounds added);
- an ADS reload held through (`_ads` twin at full weight, aimed the whole time);
- Speed Cola + `perk` (`fast_3` at its own 3.7 s, the rounds at 1.9 s);
- a reload cancelled by a weapon switch;
- the PaP: 1, 11 (clamped to `xmag_reload_10`), empty with full stock (12, clamped to 10), and empty with 7 in
  reserve (`xmag_reload_empty_7`).

## 15. Sprint pose over a rechamber: `[sprint_layer]` (bo3_sprintlayer.h), the hip / ADS rechamber blend: `[rechamber_blend]` (bo3_rechblend.h), and the anim debugger (bo3_animdebug.h)

**New, not live.** Retail: the addresses are mapped and checked against the decrypted retail dump, and it installs there (log checked);
not yet played in game on retail.

BO3 doesn't write its sprint anims while the weapon state is busy, so a bolt cycled mid-sprint plays the bare
rechamber with no sprint pose. MW2019 plays its idle as the sprint's base with the sprint pose additive on top, so a
rechamber keeps the pose. This layer does the same for the rechamber. Reload, melee, raise and the like drop the
sprint pose there too.

| Key | Format | Default | Notes |
|---|---|---|---|
| `sprint_layer=` | `<weapon>,<additive xanim>[,<weight>[,<ads start>,<ads end>]]` | none | The gun's sprint-pose additive (`tools/gen_sprint_additive.py`: frame 0 = the idle, then the sprint loop; GDT `"type" "additive"`). The layer fades out as the ADS fraction goes from `<ads start>` to `<ads end>` (default 0 → 1; MW's `adsMovementAnimLerpStart/End`; start ≥ end cuts it at start). A gun without a line takes its `wop_alias` source's. In `[sprint_layer]`, short keys get the `sprint_layer_` prefix. |
| `sprint_layer_debug=` | `0\|1` | 0 | Bind lines and a 2 Hz trace while sprinting (every frame on the way back into the sprint). |
| `anim_debug=` | `0\|1` | 0 | **Live.** Logs the viewmodel tree's live nodes: node, clip (or `blend n` / `add n`), weight, time. On every change of the set of nodes above weight 0.001, and at 4 Hz while anything other than the idle plays. `anim_debug_all=1` also lists nodes at weight 0 that still have an info. |

How it works (client only):
- An additive root of ours (node 198: a child of node 0, after the dummy 197) holds one leaf, the sprint additive.
- **Weight:** the rechamber node's own weight (both nodes' with `rechamber_blend=`) times a sprint factor (0.15 s fade) times the ADS fade. The engine
  crossfades sprint loop → rechamber → sprint, so the base (1 − a) S + a R plus a (S − I) is S + a (R − I), with no
  pop. The ADS fade is MW's: a bolt cycled in ADS gets no sprint pose (docs/research/IW8_SPRINT_RECHAMBER.md).
- **Phase:** the cycle carries on from the sprint loop's phase.
- **The way back:** a rechamber that ends mid-sprint goes idle (weapon state 58), then sprint in (59), then the loop.
  The layer stays on over the idle (idle + (S − I) = the sprint pose). sprint in is set to its last frame (the sprint
  pose) while the layer fades out under it. The loop starts from the layer's phase.

Mosin example (the xanim and a GDT entry for it were generated from the port's own idle and sprint loop):

```
sprint_layer=marksman_moscar_kar_zm,vm_rex_dm_moscar_kar_sprint_add
```

BO3 ends the sprint when you fire. A sprint pressed again during the rechamber (sprint state 11 / 12 while weaponState
is 8 / 9) is what this layers over. Tested in the harness: a rechamber during a sprint keeps the pose at full weight,
the idle → sprint in → loop sequence afterwards stays in the sprint pose, and the loop picks up the layer's phase.

### Hip / ADS rechamber blend

**New, not live.** Not yet run on retail. BO3 picks the hip rechamber (`rechamberAnim`, node 11) or
`adsRechamberAnim` (node 108) once, at the shot, and plays it to the end. Aiming in during a hip bolt, or out during an
ADS one, shows the wrong clip at full weight. MW2019 plays both as one group and reweights them every frame from the
ADS fraction: hip `1 − ads`, ADS `ads`, with the clips kept in step (docs/research/IW8_SPRINT_RECHAMBER.md section 5).

| Key | Format | Default | Notes |
|---|---|---|---|
| `rechamber_blend=` | `<weapon>` | none | Blend this gun's hip and ADS rechambers. The weapon needs both clips set, and they must be different (otherwise one log line and it stays off). A gun without a line takes its `wop_alias` source's. In `[rechamber_blend]`, short keys get the `rechamber_blend_` prefix. |
| `rechamber_blend_debug=` | `0\|1` | 0 | The bind line, a trace every frame of a rechamber, and the release. |

How it works (client only):
- The engine keeps the node it picked, with its own rate, notes and end. Its goal weight is scaled to its share, with
  a floor of 0.005: XAnim frees an info that drops to about 0, and that node carries the time and the notes.
- The other node plays at rate 0 and is set to the engine node's time every frame, so it fires no notes of its own
  (no doubled bolt sounds).
- BO3 switches these nodes without a blend (weight 1 at the start, 0 at the end). A goal the engine writes over ours
  is taken as its new weight, so a blended start or end would still carry through. When the engine drops its node, or
  moves on for 0.5 s, or the gun changes, the other node goes to 0.
- The sprint layer gates on the pair's total weight.

Example:

```
rechamber_blend=marksman_moscar_kar_zm
```

Tested in the harness with the Mosin (`vm_rex_dm_moscar_kar_rechamber` / `_rechamber_ads`):
- **Hip shot, ADS in mid-bolt:** the weight moves to the ADS clip as the fraction rises, and the clips stay at the same time.
- **ADS shot, ADS out mid-bolt:** the reverse.
- **End of the clip:** the engine's 0 releases both.

## 16. Gestures: `gesture=`, `gesture_offhand=`, `gestures_*` (bo3_gestures.h)

**New, not live.** Retail: mapped, installs, and a script gesture (`gestures_test`) played there; grenade and slide
gestures are not yet played in game on retail. MW2019-style viewmodel gestures. The left arm plays any loaded xanim as an override,
crossfading in and out, while the gun and the right arm keep the weapon's own anims. The gesture's `<clip>_rhand`
plays as an additive on the gun. Grenades can be thrown as gestures with the gun kept in the right hand. Rules and
design: `docs/research/GESTURES.md`.

| Key | Format | Default | Notes |
|---|---|---|---|
| `gesture=` | `<name>,<xanim>[,<opt>=<v>...]` | none | A named gesture. Opts: `blend=<s>` `out=<s>` `rate=<r>` `end=out\|hold\|loop` `mask=left\|right\|none\|<bone>` `rhand=<xanim>\|none` `stop=<states>` `blend_to=<states>` `priority=<n>` `ignore_state=1`. Any of them can also be given on a `play` command. |
| `gesture_offhand=` | `<offhand weapon>,pull=<xanim>,cook=<xanim>,throw=<xanim>[,cancel=<xanim>][,model=<xmodel>][,tag=<tag>][,release=<0..1>]` | none | That grenade is thrown as a gesture (the name matches with or without `_zm`). `release` is the throw clip's release fraction; by default its release-like notetrack, else 0.35. `model` is the item in the left hand, on `tag` (default: the first of `tag_accessory_left`, `tag_weapon_left`, `j_wrist_le`; clips that drive the item relative to the wrist want `j_wrist_le`). |
| `gesture_slide=` | `<weapon\|*>,in=<xanim>,loop=<xanim>[,out=<xanim>][,blend=<s>]` | none | The slide plays as a gesture (needs `slide_enable=1`, which also swaps BO3's own slide anims to the idle). A gun's own line wins, then its `wop_alias` source's. A `*` line covers guns with no slide set of their own: a gun whose juke leaves or `slide_gesture_anims=` give it the section 10 layer keeps that layer unless it has its own `gesture_slide=` line. `blend` defaults to the clips' `gesture_blend_in` note, else 0.1. |
| `gestures_enable=` | `0\|1` | 0 | On without any gesture lines (implied by `gesture=`, `gesture_offhand=` and `gesture_slide=`). |
| `gestures_stop=` | states, `all` or `none` | all | What blocks a start and interrupts a playing gesture (MW's script rule): `reload`, `melee`, `offhand`, `fire`, `ads`, `sprint`, `switch` (raise / drop), `rechamber`. |
| `gestures_blend=` | seconds | 0.2 | The default blend in and out. |
| `gestures_mask=` | `left\|right\|none\|<bone>` | left | The default mask (a bone means that bone and everything under it, on the arms model and the item models only). |
| `gestures_rhand=` / `gestures_rhand_weight=` / `gestures_rhand_ads=` | `0\|1` / scale / `0\|1` | 1 / 1 / 0 | The `_rhand` additive, its scale, and whether it stays at ADS (by default it fades with the ADS fraction). |
| `gestures_slots=` | 2..4 | 3 | Leaves under the hub: how many gestures can crossfade at once. |
| `gestures_hub=` | node | 168 | The hub node (the dual-wield left idle; dual-wield guns refuse gestures). |
| `gestures_test=` | commands | none | Run once, 1 s after the first frame with a gun. |
| `gestures_debug=` | `0\|1` | 0 | Commands, starts, ends, masks, the offhand states, each clip's notes, and a 2 Hz trace. On Enhanced it also logs every note the engine fires for a gesture. |

**Commands.** From CSC, `SetDvar( "wt_gesture", "<commands>" )` (separate several with `;`). Without the DLL this just
sets an unused dvar.
- `play <gesture|xanim> [opts]`: start now, crossfading from what plays. Refused while a stop state holds, or while a
  gesture with a lower priority number plays.
- `then <gesture|xanim> [opts]`: start when the current one reaches its end.
- `stop [blend=<s>]`: fade out and drop the queue.

**Rules (MW2019's):**
- **Blocked:** a script gesture (priority 4) can't start in, and is interrupted by, ADS, fire, rechamber, melee,
  sprint, switch, reload and offhand.
- **How it leaves:** a cut, except rechamber 35 ms, melee 85 ms and ADS about 0.2 s. A state in its `blend_to` gets
  the gesture's own out instead.
- **Priorities:** an offhand gesture (priority 1) replaces it.

**Slides** (`gesture_slide=`, priority 5). The left arm plays `in`, then `loop` while sliding, then `out`, with their
`_rhand` additives on the gun. MW's slide rules:
- **Stopped by:** ADS (0.2 s fade; with `slide_ads_ends=1` it also ends the slide), melee (cut), reload (0.1 s), a
  switch (cut) and a rechamber (35 ms). Firing and sprint don't stop it.
- **Against other gestures:** a script gesture (4) that plays keeps the slide gesture from starting (the body still
  slides). A grenade (1) replaces it, and the slide's `out` is then skipped. Most script gestures are already stopped by
  the sprint before the slide.

**Grenades.** The throw is BO3's, gameplay and timing (the server and prediction are untouched). The viewmodel shows
MW's:
- the gun stays in the right hand and goes to idle; a reload or rechamber the throw cancels is finished;
- the left arm plays pull, then cook while the button is held, then the throw, fitted to BO3's timers so the release
  lands on the server's release;
- the item model is in the left hand from 100 ms after the start until the release.

The session runs through BO3's quick raise, so the gun never dips. A switch, death, an overcook or any other state
ends it at once (the `cancel` clip, or a quick fade). Dual-wield guns throw the stock way.

Example (MW2019's concussion set, as in the harness map):

```
gesture_offhand=frag_grenade,pull=vm_equip_concussion_grenade_pull,cook=vm_equip_concussion_grenade_cook,throw=vm_equip_concussion_grenade_throw,cancel=vm_equip_concussion_grenade_cancel,model=offhand_vm_grenade_concussion,tag=j_wrist_le
gesture=cook,vm_equip_concussion_grenade_cook,end=loop
```

**Notetracks.** The engine fires a gesture clip's notes as the clip plays, as it does for the gun's anims. A sound note
(a GDT custom note of type Sound, as on a weapon anim) plays, and so does any other note BO3 handles. MW's gesture notes
also steer the player (AutoPort's gesture bake keeps them):
- `gesture_blend_in`: the blend in ends there, unless the gesture or the command gives a `blend=`.
- `gesture_blend_out_start` / `gesture_blend_out_end`: an out-ending clip fades out between them, unless `out=` is
  given. A gesture queued behind it (`then`) starts at `gesture_blend_out_start`.
- `interruptible`: past it, a gesture of any priority may replace this one.

Grenades keep their tuned blends; their throw and cancel fade from the notes.

## 17. LUI crosshair models: `[reticle]` (bo3_reticle.h)

**Opt-in.** Publishes the engine's crosshair every frame as UI models under `hudItems.reticle.*`, so the map's LUI
can draw its own, such as Karelia's `WeaponReticle` widget with its MW-style side pieces or per-weapon custom widgets.
The engine crosshair is only hidden while LUI sets `hudItems.reticle.useLUI` (the widget does, for as long as it is
active), so maps without a LUI reticle host always fall back safely to BO3's stock crosshair even if a gun pack sets
`wtReticleLui = on`.

This moved here from T7Overcharged's `reticle_models` component, which was Enhanced only. The model names are the
same, so the map's widgets work unchanged. Both supported exes. Tested on both: Enhanced in the harness, retail on
zm_repl (the published values match on both, and the hide works on both).

| Key | Format | Default | Notes |
|---|---|---|---|
| `reticle_lui=` | `0\|1` (or `on\|off`) | 0 | Install it. Start only. |
| `reticle_default_weapons=` | `0\|1` (or `on\|off`) | 0 | Default value of `hudItems.reticle.weaponUseLUI` for guns without a `reticle_weapon=` entry. `0`: guns opt in per weapon (modular packs). `1`: every gun uses the default LUI crosshair unless opted out (`reticle_weapon=<gun>,0`). |
| `reticle_weapon=` | `<weapon>,<1\|0\|on\|off>[,<widget>]` | none | Per-weapon opt-in/out and optional custom LUI widget name (up to 256 guns). Off (`0`) forces stock BO3 crosshair (`weaponUseLUI=0`, `widget=""`). On (`1`) publishes `weaponUseLUI=1` and `widget=""` (map default) or `<widget>` (custom widget name). A gun without its own line follows its `wop_alias` source. In `[reticle]`, `guns = gun_a, gun_b:CustomWidget, gun_c:off` expands to this key. |
| `reticle_debug=` | `0\|1` | 0 | A short trace: what the engine drew, the published layout, the viewport, and `weaponUseLUI` / `widget`. |
| `reticle_test_hide=` | `0\|1` | 0 | Testing: hide the engine crosshair as if LUI had set `useLUI`. |

Published (sizes and positions in LUI units, 1280x720, relative to the screen centre):
- `useLUI` (written by LUI to hide the engine crosshair), `visible`, `x`, `y`, `scale` (the ADS shrink, 1 down to 0.5).
- `weaponUseLUI` (`0` / `1`, per-weapon opt-in from `reticle_weapon=` / `wtReticleLui` / `reticle_default_weapons`), `widget` (string: `""` for the map's default LUI crosshair widget, or the custom widget name from `reticle_weapon=` / `wtReticleWidget`).
- `centreImage`, `centreSize`, `centreVisible`.
- `sideImage`, `sideSize`, `sideOffset` (centre to the inner edge), `sideAlpha`, `sideVisible`. The engine draws the
  side image four times: as-is on top, then turned 90, 180 and 270 degrees clockwise.
- `spread` (0..1), `spreadDegrees`, `adsFraction`, `cooking`.
- `weapon`, `fireType`, `weaponClass`, `weaponState`, `aspect`.
- `isReloading`, `isFiring`, `isRechambering`, `isSwitching`, `isMelee`.

**Modular LUI host pattern:** a map's LUI crosshair host subscribes to `weaponUseLUI` and `widget`:
- `weaponUseLUI == 0`: hide the LUI widget and set `useLUI = 0` → stock BO3 crosshair draws.
- `weaponUseLUI == 1` and `widget == ""`: show the map's default LUI crosshair and set `useLUI = 1`.
- `weaponUseLUI == 1` and `widget != ""`: instantiate/show `CoD[widget]` (falling back to the default LUI crosshair if
  the named widget isn't loaded) and set `useLUI = 1`.

How: the crosshair draw functions can't be wrapped (they decrypt cg with a return-address key). Instead, the helper
calls inside them are redirected: ScrPlace_ApplyRect, CG_DrawRotatedPic, CG_DrawReticleCenterAds and
CG_ShouldDrawCrosshair. The call site tells the part apart: centre, cook-off or sides. Every site is checked before
anything is patched.
Retail draws each cook-off and side piece through one wrapper (the rect and the rotated draw together), and the centre
through a stretch-pic, so there those calls are redirected instead: 15 sites, against Enhanced's 27.

## 18. Laser end cleanup: `[general]` laser_fix (bo3_laser.h)

**On by default**, Enhanced only. Read at start.

A weapon laser's end effect (the LaserDef's `impactEffect`, the dot where the beam lands) kept drawing at its last spot
after the gun was put away: BO3 only kills it from the laser's own per-frame update, which stops running once the held
gun has no laser. weapon_tech kills every laser end whose laser wasn't drawn this frame, right after the view weapon is
added (research: `docs/research/LASER.md`).

| Key | Values | Default | Effect |
|---|---|---|---|
| `laser_fix=` | 0 / 1 | 1 | 0 leaves BO3's behaviour. |
| `laser_debug=` | 0 / 1 | 0 | Log each laser end killed (slot, entity, the frame it was last drawn). |

## 19. MW layers: additive sprints and hand poses: `[mw_layers]` (bo3_mwlayers.h)

Research and design: `docs/research/MW_LAYERS.md`. Needs the viewmodel hook and the grown node tree (bo3_vmnodes.h); it
claims one additive root for the sprint (3 leaves) and one per hand for the poses. Lines are read at start.

**Sprint.** MW plays `walk_to_sprint` / `sprint_loop` / `sprint_to_walk` as additives on the idle; BO3 plays its sprint
anims as whole poses, so every gun needs its own baked sprint and loses whatever the idle is doing. With an
`mw_sprint=` line the gun's `sprintIn/Loop/OutAnim` (and the `*EmptyAnim` twins) point at its idle, and the three
additives take the engine's own sprint nodes' weights (in 72 / 75, loop 73 / 76, out 74 / 77) each frame: BO3's crossfades
and timings drive them; in and out also take their node's time, the loop runs its own phase.

**Poses.** MW plays an attachment configuration with the weapon's own clips plus a one-frame pose per hand
(`pose_l_<attachment>`, `pose_r_<stock>`), weighted by the playing clips' `fingers_*` notes (BG_CalcFingerPoseWeights:
the anim-weighted average of `fingers_{in,out}_{start,end}_<side>_hand`, no notes = 1), eased over 0.1 s. A reload's
fingers-out window takes the support hand off the grip and puts it back. With `mw_pose=` lines a configuration no longer
needs its own clip set.

| Key | Format | Default | Notes |
|---|---|---|---|
| `mw_sprint=` | `<weapon>,<in>,<loop>,<out>[,<weight>][,rechamber]` | none | Three `"type" "additive"` xanims: frame 0 the reference (the idle), frames 1..N the clip. Fades out with ADS (`adsStart`→`adsEnd`, default `0`→`1`). Keeping the sprint pose over a rechamber is **opt-in** per gun (add `,rechamber` or `mw_sprint_rechamber=`). A gun without a line takes its `wop_alias` source's. |
| `mw_sprint_rechamber=` | `<weapon>[,<0\|1>][,<ads start>,<ads end>]` | off (0,1) | Opt-in per gun: hold the `mw_sprint` loop pose over a rechamber mid-sprint, fading out across `<ads start>`→`<ads end>` (default `0`→`1`; start ≥ end cuts at start). `,0` opts out of an inherited `wop_alias` setting. |
| `mw_pose=` | `<weapon>,<l\|r>,<xanim>[,<weight>]` | none | One additive per hand, 2 frames: frame 0 the unposed idle, frame 1 posed. The last frame is held. |
| `mw_pose_baked=` | `<xanim>[,<xanim>...]` | none | Clips that already have the pose in them (a port's attachment clip with no base clip to swap to): the pose layers are off while one plays, following the engine's crossfade weight at once (not eased). Several lines add up. Preserved across `[features] ik = off` and live reloads. |
| `mw_pose_blend=` | seconds, 0-2 | 0.1 | The ease time of the fingers weight (IW8's goal time). |
| `mw_layers_debug=` | `0\|1\|2` | 0 | Bind lines, and a trace at 2 Hz (1; it also lists each base leaf counted) or 20 Hz (2): weapon state, sprint state (11 in / 12 loop / 13 out), the three sprint weights and times, the fingers and baked weights, the pose and root weights, and the rechamber hold. |

Additives for a gun that was ported with baked sprints and pose sets can be derived from its own clips:
`tools/gen_mw_layers.py sprint|pose` (PyCoD). Dual wield: one sprint additive over both hands' idles
(`--idle2`), each gun's sprint fields at its own idle (`idleAnim` / `idleAnimLeft`).

## 20. ADS fire-time scalar: `[ads_fire_scale]` (bo3_adsfire.h)

**Enhanced only (not live).** IW7 / IW8-style per-weapon ADS fire-time scaling: scales `BG_GetFireTime` smoothly with
the player's ADS fraction (`m = 1 + (scalar - 1) * clamp(adsFrac, 0, 1)`), so weapons can fire faster (`< 1.0`) or
slower (`> 1.0`, e.g. IW7's X-Eon) while aiming down sights. Runs in BG (server Pmove and client prediction match) and
stacks multiplicatively with BO3's Double Tap (`specialty_rof` / `specialty_doubletap2`), which drains `weaponTime`
separately in `BG_UpdateWeaponTimers`. WOP recoil timing and cadence checks also apply the live ADS scalar and Double
Tap factor automatically. Retail addresses are not yet mapped (fails closed with a log line on retail).

| Key | Format | Default | Notes |
|---|---|---|---|
| `ads_fire_scale=` | `<weapon>,<scalar>` | none | Fire-time multiplier at full ADS (range `0.05..10.0`; `< 1` = faster RPM, `> 1` = slower RPM, `1` = off). Up to 192 guns. A gun without a line takes its `wop_alias` source's. |
| `ads_fire_scale_enable=` | `0\|1` | 1 | 0 means not installed. |
| `ads_fire_scale_debug=` | `0\|1` | 0 | Logs bound variants, warns if WeaponDef `lastFireTime` (`+0xA20`) or initial-shot override (`+0x14C8`) bypasses `BG_GetFireTime`, and logs per-shot scaling with `perf_hotlog=1`. |

Example (a gun firing 20% slower in ADS and a gun firing 20% faster in ADS):

```ini
[ads_fire_scale]
ads_fire_scale = ar_xeon_zm,1.25
ads_fire_scale = smg_rpr_zm,0.833
```

## What installs, by configuration

| Present in the cfg at start | Patched |
|---|---|
| nothing (no cfg) | nothing |
| a cfg with only unknown or comment lines | nothing; the exe build is identified and the log writer thread starts |
| any of additive / ammohide / wop / locomotion / idle_active / sway / ik | the anim hook (a 15-byte jmp at Enhanced +0x4F3860; retail has its own site), the registration and tree-build call redirects (`perf_eventhooks`), the watcher thread (`perf_cfgwatch`), and the DObjCalcSkel call redirects for the round guard (`ammohide_guard`, on by default) |
| wop lines or sway lines | also the gun-placement, view-axis and, with kicks or sway, fire-recoil call redirects |
| `wop_kickreturn=1` plus kicks | also the kick capture call redirects |
| `ik=` | also the two DObjCalcSkel call redirects (shared with the round guard) |
| `empty_melee_fix=1` | three byte patches |
| `segreload_empty=` (and `segreload_enable` not 0) | 8 BG call redirects |
| `reticle_lui=1` | the helper calls inside the crosshair functions: on Enhanced 13 ScrPlace_ApplyRect, 12 CG_DrawRotatedPic, 1 CG_DrawReticleCenterAds and 1 CG_ShouldDrawCrosshair site (27 in all; retail's list is in bo3_retail.h) |
| `gesture=` / `gesture_offhand=` / `gestures_enable=1` (Enhanced) | the viewmodel tree growth (as for scripted reloads), the 4 bone-map rebind call redirects (+0x23F586D, +0x23F5D2A, +0x2423648, +0x242AAFB) and a 5-byte jmp at the CSC SetDvar's entry (+0x4C4C30); with `gesture_offhand=` also the hook before CG_UpdateViewWeaponAnim (shared with inspect, +0x4F384A), a 6-byte detour at BG_GetViewmodelWeapon's entry (+0x27A79C0) and, with a `model=`, the 15 bytes before the viewmodel's DObjCreate (+0x12138A5) |
| `scripted_reload=` (and `scripted_reload_enable` not 0; Enhanced) | 3 BG call redirects (the reload begin, chained onto segreload's), 2 more on the bolt reload's delay re-arm (+0x27B2DCE, +0x27B2FBD), the anim hook, and the viewmodel tree growth: three immediates in the tree build's XAnim_s allocation (+0x4ECA7D, +0x4ECA8A, +0x4ECAA5) and the 3 node-rate call redirects (+0x4DCEC8, +0x4EA851, +0x4F3933) |
| `ads_fire_scale=` (and `ads_fire_scale_enable` not 0; Enhanced) | 1 required BG call redirect on `BG_GetFireTime` in `BeginFiring` (+0x27B6324) plus 2 optional reduced-kick window calls (+0x27B6466, +0x27B6480) |
| `rechamber_blend=` | the anim hook only (node weights each frame; no patch of its own) |
| `inspect_enable=1` plus `inspect=` | a 17-byte jmp at Enhanced +0x4F384A |
| `interrupt=` (and `interrupt_enable` not 0) | 2 PM_Weapon call redirects |
| `interrupt_empty_melee=1` | one 5-byte patch (Enhanced +0x27B3A35) |
| `slide_enable=1` | the PM_Slide / PM_WalkMove call-site redirects listed in bo3_slide.h, plus the gesture layer inside the anim hook |
| `vmfov=` not `off` | one call redirect on CG_CalculateWeaponPosition, chained in front of the gun hook when that is installed |
| `scopeview=` lines (Enhanced) | call redirects on the extracam decision (+0x11C96B8), the viewmodel shadow merge (+0x1DE18EB, unless `scopeview_viewmodel=1`) and CG_CalculateWeaponPosition (chained); at run time the held scopeview weapon's ADS focal lengths (variant+0x22C) are rewritten, and put back on a cfg reload |
| `scopeview_adsres=` 1..99 | also the resolution multiplier read (+0x11715D4) and the renderer's five DrawIndexedInstanced call sites (+0x1DC6A35, +0x1DC6F7B, +0x1DEDA6E, +0x1D45CFD, +0x1D6B9EA) |
| `stencil=1` | no code: the forced depth-stencil state in loaded technique sets and the state maps of camo techniques over stencil-tested guns (zone data), on any exe R_GetDepthStencilState is found in, plus a zone watcher thread |

## Retail exe

The same cfg works on both exes. What differs on retail:

* The log says `image is the retail exe ...; retail addresses applied`.
* **Arxan.** Retail is Arxan-protected: it kills the game about 20 s after a code patch unless its integrity checks are
  neutralised first. bo3_arxan.h rewrites each check's checksum store so the check always passes, before any other patch
  is made. The log line is `arxan: 1069 integrity check(s) neutralised` (1000 intact checks plus 69 obfuscated-store
  checks). If another module already neutralised some or all of them in the same process the log says
  `already neutralised ...`, or `69 obfuscated-store integrity check(s) neutralised (the intact ones were already
  done)`. If Arxan cannot be neutralised, nothing is installed. The Enhanced exe has no Arxan and is not touched.
* The view-axis hook logs once (retail has one AnglesToAxis call where Enhanced has two).
* Everything is checked against retail's code at install, as on Enhanced.

## Debug switches (environment variables)

Environment variables of the game process, not cfg keys; for bisecting crashes.

| Variable | Effect |
|---|---|
| `WEAPONTECH_CRASHLOG=1` | access violations are written to `weapon_tech.log` as they happen (exe+RVA, stack) |
| `WEAPONTECH_SKIP=a,b,...` | leaves install groups out: `melee`, `recoil`, `anim`, `perf`, `ik`, `inspect`, `intmelee`, `interrupt`, `segreload`, `slide`, `vmfov`, `vmnodes`, `screload`, `adsfire`, `sprintlayer`, `mwlayers`, `gestures`, `reticle`, `arxan` |

## Known quirks

* `perf_eventhooks=` and `perf_cfgwatch=` log "live" on a reload but have no effect until a restart.
* `locomotion_jog=`, `idle_active_fade=`, `locomotion_debug=` and `perf_pollms=` / `perf_hotlog=` keep their last value
  when the line is deleted live (put the default back instead of deleting the line).
* `additive_debug=names` skips every per-frame feature, not only the additive layers.
* Every `ammohide*` key is read at load only; a live edit needs a restart.
* The slide switches `slide_sprint_lock`, `slide_camera` and `slide_view` default to 0 when absent from the cfg; the
  example config turns them on for the full IW8 feel.
