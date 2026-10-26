# Scripted reloads, ADS reloads, additive sprint and super sprint: feasibility (2026-10-25)

Static research only. Nothing here is built. Sources:
- a headless decompile of BO3 Enhanced (a scratch copy of `enh.i64`);
- the mod-tools linker dump's WeaponDef field table, which gives GDT names for runtime offsets (the runtime WeaponDef is
  the linker's offset minus 0x300; the WeaponVariantDef offsets match);
- the MW4 (rex) Mosin source SEAnims (`modern_warfare_2026\mosin assets\xanims`) and the installed port
  (`source_data\blak_rex\blak_wpn_dm_moscar_*.gdt`, weapons `marksman_moscar_kar_zm` / `_upgraded_zm`);
- for sprint, the IW8 PDB build (section 5).

Tags: [V] = read in the code or the data, [I] = inferred, [?] = needs an in-game test. BO3 addresses are absolute
Enhanced addresses (RVA = address - 0x140000000).

## Verdict

| feature | feasible | effort | the hard part |
|---|---|---|---|
| Scripted reload (an anim chosen by ammo count) | yes | medium | the variants need viewmodel nodes. The free slots can't hold them, so this needs a new node mechanism (section 3) |
| ADS reloads (opt-in per gun) | yes | small on top of scripted reload | the gameplay side already exists in BO3 (`reloadWhileAds`). The visual side is a hip/ADS crossfade, which needs a second node per variant |
| Additive sprint (MW19+) | yes (client-only visual) | medium | MW19 really is additive (an offset root plus a bob-locked cycle root over an idle base). The case that matters is **rechamber during a sprint**: reload, fire, melee and so on end the sprint and go back to idle / walk. Needs about 20 nodes per gun: Option B again |
| Super sprint | deferred | large | out of scope for now (2026-10-25). Notes kept in 6.4 for later |

The answer to "does this still fit in animation slots": **no.** The Mosin alone needs 20 reload clips (`reload_1..5`,
each with `_ads`, `fast_` and `fast_..._ads` versions). The PaP version needs 44. The viewmodel tree has no free base
slots left, and the additive roots are already shared (see `bo3_slots.h`). Scripted reload is the feature that makes a
modular node mechanism necessary. It would then also serve additive sprint, super sprint and the existing purposes.

## 1. The reference gun: MW4 Mosin (`dm_moscar`)

### 1.1 What the clips mean [V]

The source SEAnims settle the naming. **`reload_N` loads N rounds**: it has one `reload_add` notetrack per round.

| clip | length | `reload_add` notes (s) | other |
|---|---|---|---|
| reload_1 | 3.30 | 1.70 | single round |
| reload_2 | 3.97 | 1.70, 2.40 | |
| reload_3 | 4.17 | 2.13, 2.17, 2.23 | partial stripper clip; `interruptible` 3.53 |
| reload_4 | 4.30 | 2.07 .. 2.23 (4) | |
| reload_5 | 4.30 | 2.00 .. 2.47 (5) | brass eject 0.50, `reload checkpoint` / `resume` pairs: the empty reload |
| reload_fast_N | shorter (fast_1 2.77, fast_5 3.67) | same pattern | the fast reload (Speed Cola) set |
| reload_N_ads | **frame for frame as long as reload_N** | | ADS versions; fast_N_ads matches fast_N too |
| xmag_reload_1..10, xmag_reload_empty_7 (+ fast, + ads) | xmag_10 6.67 | 2 stripper clips | the PaP's 10-round set |

The source also has `reload_start/loop/end_rechamber/empty_start` (a segmented set) and `branched_reload_fast_5_01/02`
(a two-part reload). The installed port uses neither.

So for a 5-round gun at 2 rounds, MW plays `reload_3`, exactly the example in the request. The key is the number of
**missing** rounds (clip size - old clip), limited by the stock. That limit matters: with 3 rounds in reserve and an
empty clip, MW would want `reload_3`, not `reload_5`.

### 1.2 The installed port [V]

- `marksman_moscar_kar_zm`: clipSize 5, `reloadAnim` = `..._kar_reload` (byte-identical to reload_3), `reloadEmptyAnim`
  = `..._kar_reload_empty` (byte-identical to reload_5), reloadTime 4.13, reloadEmptyTime 4.27, `segmentedReload` 0,
  no quick anims. All 20 count clips are already exported and listed in `blak_wpn_dm_moscar_anims.gdt`. AutoPort
  shipped them as an export-only set for this feature.
- `marksman_moscar_kar_upgraded_zm`: **clipSize 12**, but the xmag set only goes to 10. Missing 11 or 12 has no clip.
  The config needs a fallback rule (section 4.2), or the PaP's clip size should be 10.

## 2. How BO3 runs a magazine reload [V]

Everything goes through BG (server Pmove and client prediction):

- **Begin `0x1427B06B0`** (all three call sites are already redirected by `bo3_segreload.h`: `kSrLoopSites`). For a
  non-segmented gun it picks the ps anim, writes its time and enters the state:
  - anim 39 RELOAD (state 14) or 40 RELOAD_EMPTY (state 15, when the clip is 0);
  - +6 (45 / 46) when `0x1427C5EB0` says quick reload: the perk bits (8, 10, 21) **and** the `reloadQuickAnim` slot
    (node 46) is named;
  - 43 / 44 or 47 / 48 for the special-combo reloads (`0x1427A76F0`);
  - time = `0x1427B0470(ps, weapon, anim)` into `weaponTime` (ps+0x54). That is reloadTime, reloadEmptyTime, Quick
    and SpecialCombo, each scaled by attachments;
  - then `0x1427B0000` writes the **add time** into `weaponDelay` (ps+0x58): reloadAddTime / reloadEmptyAddTime /
    Quick... (WeaponDef 0xAD0..0xAEC, linker `reloadAddTime` 0xDD0 ..).
- Ammo is added when weaponDelay runs out: min(clipSize - clip, stock), all at once. That is already the
  "missing rounds" count, so **scripted reload needs no ammo logic**. It only changes the anim, its time and the add
  time.
- Viewmodel: `0x1427CC980` maps ps anim -> node (39 -> 40 reloadAnim, 40 -> 41 reloadEmptyAnim, 45 -> 46, 46 -> 47).
  The node's playback rate is the anim length / that node's GDT time (`0x1404DB320`, time table `0x143119410`).

`bo3_segreload.h` already proves the pattern: rel32 redirects of BG callees, writes only to the ps being processed,
and a per-clientNum latch. Its comment block explains why that is prediction-safe.

## 3. The node problem and the options

A clip plays only if it is the parts of some node in the viewmodel XAnimTree. Today that means a szXAnims slot, and
the tree is built from those names on a weapon change (`0x1404EC9D0` -> `0x1404EC2D0`).

### Option A: swap the parts on the stock reload nodes (no new nodes)

At the reload's anim start (client), point node 40 / 41 / 46 / 47 at the chosen variant's XAnimParts
(`DB_FindXAssetHeader(xanim, name)`, cached per variant).
- If the node has no XAnimInfo yet, set XAnim_s entry +0x10 (parts). EnsureInfo (`0x142401370`) builds the info and
  the bone map from it.
- If the node still has an info (a previous reload still fading out), change info +0x08 (parts) and rebuild its bone
  map with the rebind (`0x1423FFB20`, the call BO3 itself makes on the ADS DObj swap).
- Pros: no tree changes, fits the existing hooks. Cons: the ADS crossfade needs a second base node, and there are no
  free ones. It also depends on when infos are freed [?]. It solves only this feature.

### Option B: grow the viewmodel tree (recommended; spike first)

The viewmodel XAnim_s is one allocation per viewmodel: `sub_1409C77A0(4768)`, size field `[+4] = 197`,
`0x28 + 0x18 * 197 = 4768` [V, `0x1404EC9D0`]. The build sets the root's child count to 196 (`entry+42`) and loops
over 0xC4 entries [V, `0x1404EC2D0`]. Infos come from the global XAnimInfo pool and are linked parent / child /
next (`bo3_ik.h` offsets), not from a per-tree array [V for EnsureInfo, I for the rest].

If the build is hooked to allocate 197 + K entries, the root's child count is raised, and our entries are filled
straight from XAnimParts pointers, weapon_tech gets **its own nodes**:
- base leaves (scripted reload variants, ADS twins);
- additive roots with their leaves (sprint offset, super sprint, slide, and later the current slot purposes).

Children of a blend node must be contiguous, and base children must come before the first additive one. So the
layout is root children `1..196` (stock) + `197..197+B-1` (our base leaves) + our additive roots, with their leaves
after them.

Static scan, done [V]: an immediate-operand scan of the viewmodel code (0x140400000..0x140600000), the generic XAnim
code (0x1423F0000..0x142440000) and the tree-build callers found only six hits for 197 / 196 / 0x12A0:
- the tree build: the allocation, `[+4] = 0xC5`, the root's child count 0xC4, and the slot-name loop `cmp ebp, 0xC5`;
- `0x1404EA153` in the anim start (`0x1404E6AF0`): `cmp eax, 0xC5`. **197 is `0x1427CC980`'s "no node" value**,
  so a grown tree must leave entry 197 as an inert dummy and start our nodes at 198.

The generic XAnim code has no hard-coded count, which suggests it reads the size from XAnim_s +4 [I].

What the spike must still check before committing:
1. Every user of the 197 / 196 / 0xC4 constants and of XAnim_s `+4`: the tree build, XAnimCreateTree, XAnimCalc,
   notetrack processing, the rebind and the DObj clone on the ADS swap. Any per-tree array sized by the anim count
   would need the larger count too.
2. That XAnimCalc blends extra additive roots after 196 the way it blends 176..196. `bo3_slots.h` shows the flag and
   order rules already hold for the engine's own groups.
3. That nothing networked or in BG reads viewmodel node numbers. `0x1427CC980` has three BG callers
   (`0x1427B9C86`, `0x1427CDC67`, `0x1427CDD27`): check what they do with the node. Our nodes would only ever be
   returned by a client-side wrapper.
4. Retail: done 2026-10-26 (bo3_retail.h). Retail's tree build has no size immediates: it passes the count
   (`mov edx, 0C5h`) to XAnimCreateAnims, which sizes the allocation, so only that count is patched. It installs
   there; it hasn't been played in game on retail yet.

**Spike result (2026-10-25, Enhanced, harness zm_repl, `src/bo3_vmnodes.h`): PASS.**
- **Growing works.** Patching the three immediates at `0x1404ECA7D` / `0x1404ECA8A` / `0x1404ECAA5` gives a 205-entry
  XAnim_s (`vmnodes_extra=8`) on the first tree build after the DLL loads.
  - It stayed stable through raises, fire + rechamber, ADS in/out (the DObj swap), weapon switches (each rebuild puts
    root = 196 back, and the next frame re-binds), a full map relink, and two reloads. There was no crash with
    `WEAPONTECH_CRASHLOG=1`.
  - The XAnim_s is allocated once per process and kept across map loads. So hot-loading the DLL into a running game
    can't grow it; that case is logged and the feature stays off. A normal start is fine, because the DLL loads before
    the first spawn.
- **Additive root past 196 works.** The root's children became 1..198 (197 a dummy), with 198 an additive blend over
  leaf 199. The engine made infos for both, blended them, and the leaf time ran. The gesture pose showed on the
  Mosin at the hip.
- **Base hub works.** Node 40 (reloadAnim) became a non-additive blend over leaf 200 (`reload_1`). The engine weights
  40 on reload as usual. **A blend node's own time stays 0**, so the child's time has to be driven: here it was set
  from 1 - weaponTime / start time, which went 0.13 to 0.94 over the reload. The screenshots show the single-round
  clip instead of the stock stripper-clip reload, and the ammo and state machine are unchanged (clip 4 -> 5).
- The rate function wrapper (`0x1404DB320` callers) is installed for the hub. That it is actually *needed* (that the
  original would fault on the blend's flags word) is [I] from the decompile, not observed.
- **Not checked yet:**
  - notetracks of a leaf under a hub (sounds, rumble; zm_repl has no Mosin sound aliases);
  - an ADS swap during a hub reload;
  - retail (its build has the same allocation shape [?]).
- **Combining with existing features:** `bo3_slots.h` `XaLooksBuilt` requires root = 196, so it turns itself off on
  a tree we've grown. The allocator has to take over that check before both run on one gun.

So the slot table in `bo3_slots.h` becomes a fallback for weapons that don't use the new nodes.
New features ask an allocator for K base leaves and R additive roots per variant. **This is the modular solution
the request asks about.** It also removes the root-sharing rules (empty vs reload_add, ads vs empty_left, jog vs the
slide gesture).

If the spike fails, Option A covers scripted reload alone. ADS twins and additive sprint then compete for the few
slots that are left.

## 4. Scripted reload design (on Option B)

### 4.1 Runtime

**BG (server + prediction), in the existing `0x1427B06B0` redirect:**
1. After the original returns with state 14 / 15 and anim 39 / 40 / 45 / 46, look up the gun's table.
2. Compute the key. **old** = the clip at the begin. **new** = old + min(clipSize - old, stock).
   **loaded** = new - old. Choose the entry: an exact match, else the fallback rule.
3. Overwrite weaponTime with the entry's length and weaponDelay with its add time.
   - Length: XAnimParts frames / fps (parts +0x20 / +0x50, as `bo3_additive.h` reads them). The server and the client
     load the same fastfile, so the result is identical on both [I].
   - Add time: the last `reload_add` note in the parts' notify list (parts +0xC0 / +0xC8, as `bo3_ik.h` reads them),
     or a value from the cfg.
4. Latch (clientNum, weapon, entry index) as segreload does. Nothing else in the ps changes, and the ps anim stays
   39 / 40 / 45 / 46. That keeps every engine check keyed on those anims (interrupts, sounds, `bo3_interrupt.h`
   categories) working.

**CG (client only):**
5. Wrap the client callers of `0x1427CC980`. For ps anim 39 / 40 / 45 / 46 with a valid latch, return the entry's own
   node. Wrap `0x1404DB320` so our nodes run at rate 1 (their time already equals the clip's length).

Interrupts (`bo3_interrupt.h`), sprint-out cuts and melee keep working, because the state machine is unchanged. MW's
`reload checkpoint` notes (resume a cancelled reload part-way) are out of scope for a first version.

### 4.2 Config sketch

```
[scripted_reload]
marksman_moscar_kar_zm = loaded:1-5:vm_rex_dm_moscar_kar_reload_%d  fast:vm_rex_dm_moscar_kar_reload_fast_%d
                         ads:_ads
marksman_moscar_kar_upgraded_zm = loaded:1-10:vm_rex_dm_moscar_kar_pap_xmag_reload_%d  over:clamp  empty:7:..._empty_7
```
v1 line form: `scripted_reload=<weapon>,<old|new|loaded>,<n>,<xanim>[,<add ms>]`, repeatable. Keyed by old by
default, as requested, with `new` and `loaded` available. `%d` ranges and suffix rules (`fast`, `ads`) keep it to one
line per gun.

`empty:` entries apply only when the clip is 0. A missing count falls back as `over:` says: `clamp` (nearest entry),
`stock` (the GDT reload), or `off`. `wop_alias` inheritance works as it does in the other subsystems.

The xanims must be in the zone. They are already in the Mosin's anims GDT. A gun ported later needs `xanim,<name>`
zone lines, which AutoPort's export-only roles can emit.

The quick set needs the GDT's `reloadQuickAnim` named (for example `..._reload_fast_3`). Without it, `0x1427C5EB0`
never selects anim 45 and the fast table never runs.

## 5. ADS reloads (opt-in)

### 5.1 Gameplay: already in BO3 [V]

The ADS fraction update (`0x1427A9F30`, writes ps+0x2FC) drops ADS in reload states 12 / 14 (12..17 for segmented
guns) until the last `adsReloadTransTime` ms. **Unless WeaponDef +0xE6F is set**, which the linker table names
**`reloadWhileAds`** (linker 0x116F, next to `aimDownSight` 0x116C, `dualRenderADS` 0x116D and `rechamberWhileAds`
0x116E). That byte is read nowhere else in BG or the viewmodel code [V, displacement scan].

82 GDT entries on this install carry `"reloadWhileAds" "0"`. The Mosin's GDT doesn't have the key, but the linker
parses it. So:
- opt-in per gun = `"reloadWhileAds" "1"` in the GDT. **No DLL code is needed for the behaviour**, and a gun without
  the flag keeps the hip reload, which is the requested default;
- optional: a cfg switch that sets the byte at variant registration, for guns whose GDT you'd rather not touch. It is
  a shared WeaponDef byte, but BG reads it the same way on both sides, so prediction holds as long as every machine
  runs the same cfg.

### 5.2 Visual: the hip/ADS crossfade

With `reloadWhileAds` alone, the hip reload plays at the ADS position. MW's `_ads` clips are frame for frame as long
as the hip ones [V], so they can play as **twins**:
- the variant's hip node and its ADS node start together at the same time;
- each frame the weights are hip = 1 - ads and ADS = ads (base children are normalised per bone);
- entering or leaving ADS mid-reload blends smoothly with no time jump. This is what MW does.

That needs a second node per variant (Option B), or one spare base node per gun (Option A). The scope view
(`bo3_scopeview.h`) should fade the lens during an ADS reload [?].

A gun with `reloadWhileAds` but no `_ads` entries plays the hip clip at ADS. That is acceptable for a stock gun, and
the log should flag it.

## 6. Additive sprint and super sprint

### 6.1 How BO3 does sprint on the viewmodel today [V]

The sprint is a movement state, not a weapon state. It lives in ps+0x8C, with its timer in ps+0x90
(`0x1427C1A60` counts it down; `0x1427BF2C0` starts the out, using sprintOutTime WeaponDef+0xB34, halved by a perk).
The sprint anims share the single weapon-anim channel (ps weapAnim) with everything else. In/loop/out are
ps anims 60 / 61 / 62, mapped to nodes 72 / 73 / 74 (75..77 for the empty versions). All three are **base** nodes,
so they replace idle.

**Whenever the weapon state is busy, the sprint anim is simply not written.** Every sprint anim write is gated on
`weaponState` not being in the mask `0x2003EFBFF33E` (or 113..122, or pm_flags bit 55):

```
1-5   raise / drop      8, 9   rechamber      12-20  every reload state
21, 23-27, 29-33  melee     45
```

So a rechamber or reload during a sprint plays its own base anim, and nothing of the sprint pose remains. That is
the behaviour the request describes.

### 6.2 What the MW4 assets look like [V]

The Mosin's source export has `loco_sprint_loop`, `loco_super_sprint_loop` (+ `_tired`), the transitions
`walk / jog / sprint / super_sprint _to_ ...`, and **`loco_sprint_offset_additive`** /
**`loco_super_sprint_offset_additive`**. The two offset clips are what MW layers on top of a busy weapon state.
SEAnim type byte = 2 on all of them (the exporter's flag; check the additive frame in the port).

### 6.3 How MW2019 does it (IW8 Test PDB build, Hex-Rays) [V unless marked]

On shipped weapons, **the viewmodel sprint is an additive locomotion layer over the base weapon state.** The old
`sprint_in/loop/out` path that replaces the base anim is still in the code but switched off.
- **Switches:** `movementAnimProto` (default 1). `movementAnimProtoDefaultIdle` (1) means "always play relative idle
  when using additive sprints".
- **Base layer:** `Sprint_State_Raise_Hand 0x10C1F10` -> `Sprint_State_Loop 0x10C1C80` sets WEAPON_SPRINT_LOOP
  but plays **WEAP_IDLE** as the base. On sprint end, `PM_Weapon_CheckForSprint 0x10AA590` sets
  WEAPON_SPRINT_DROP with no out anim; its weaponTime is the sprint-out interrupt remaining.
- **The layer:** `PlayProtoMovementAnim 0x1E13620` runs every frame from `CG_Weapons_PlayAdditiveViewModelAnims`.
  It drives two additive roots:
  - `ADDITIVE_MOVE_OFFSET_ROOT`: a 1-frame pose per state (walk / jog / sprint / super sprint), reached through the
    12 `X_to_Y` transition clips (`s_transitions[4][4]` 0x42DC240);
  - `ADDITIVE_MOVE_CYCLE_ROOT`: the walk / jog / sprint / super sprint loops at rate 0, time-locked to the bob cycle
    (`BG_GetBobCycleAnimTime`), so footsteps follow movement.

  The goal state comes from `GetGoalState 0x1E0AFD0`: super sprinting, the sprint pm flag, or `CG_IsJogging`.
- **`MovementAnimState::UpdateInternal 0x1E1F770` (state change):**
  - the old offset blends out while the transition clip blends in. The blend is
    `movementAnimProto_TransitionBlendTime` 0.03 s, or min(`TransitionToTransitionBlendTime` 0.15, what is left) when
    a transition interrupts a transition;
  - the transition runs at its length / the package timer: `iTransitionTo*`, or `iTransitionDownFrom*` x
    `sprintOutTimerScale`;
  - at time 1 it crossfades into the state's offset pose. The cycles crossfade over the same duration.
- **Rechamber while sprinting:** the movement sprint may start and continue during rechamber
  (`PM_CanStartSprintStateCheck 0x1052060` blocks only reload states that aren't interruptible).
  `PlayerActionForcesWalk 0x1E152E0` forces WALK only for drop / mantle / ladder (plus raise / melee / offhand when not
  interruptible), not for rechamber. So **the rechamber plays as the base with the sprint offset + cycle on top**
  [I from the code paths; no combined clip and no per-weapon flag exist]. Everything else drops the sprint pose:
  firing ends the sprint, a reload that isn't interruptible blocks it, and melee / raise / offhand force walk. So in
  practice MW19 goes back to idle / walk for those, and **rechamber is the one action that layers with sprint**.
- **Super sprint (tac sprint):**
  - start: `PM_TryStartSuperSprint 0x1066EC0` on input bit 0x800000000000, set by the client's double-tap sequence
    (`superSprintControlType` 0);
  - length: `player_sprintTime` 2.0 s; when it runs out, `PM_UpdateSprint 0x106A1E0` drops back to normal sprint;
  - `superSprintSpeedScale` 1.2, `superSprintFromWalk` 1;
  - anims: its own offset / cycle / transitions, and the hand-off-the-gun IK notes in its transitions.
- **Slide:** WEAP_SLIDE plays idle as the base. The slide pose is a suit gesture blending over whatever the movement
  layer is doing (sprint_to_walk). There is no explicit sprint-pose-to-slide-pose lerp; it falls out of the additive
  layering [I].
- **Assets per weapon** (mike4, alpha50, romeo870, moscar):
  - `walk/jog/sprint/super_sprint_loop` (+ `_tired` in MW4);
  - `*_offset_additive` (1 frame each);
  - the 12 transitions (0.8 s; 1.43 s for moscar's walk/jog_to_sprint).

  No `sprint_in` / `sprint_out` clips exist on shipped weapons. The SEAnim type byte can't tell additive clips apart
  (Greyhound writes 2 for almost everything).

Raw notes: the agent's decompiles are in the session scratchpad (`iw8\o1..o3.txt`, `iw8\weapAnimFiles.txt`).

### 6.4 Bringing it to BO3

**Additive sprint (client only, visual). Feasible.** It is the same kind of layer `bo3_locomotion.h` already runs
for walk / jog, extended to MW's two-root model:
- **Base:** for a gun that opts in, sprint in / loop / out (nodes 72..77) play the gun's idle. Point those slots at
  the idle name, as `bo3_slide.h` does for its slide slots. BO3's sprint timers (gameplay: sprint in / out lockout)
  are untouched.
- **Layer:** an offset root (4 poses + 12 transitions) and a cycle root (4 loops, bob-locked, the code walk / jog
  already have), driven from ps+0x8C, the sprint pm flag and the jog test.
- **Which weapon states keep the layer:** idle / sprint (the idle base) and **rechamber (states 8 / 9)**: the bolt
  cycles with the sprint pose on top, which fixes what section 6.1 describes. Every other state BO3 masks out
  (reload, melee, raise / drop, offhand) fades the layer to walk / off, as MW19 does. Firing already ends the sprint.
  Reload keeps its own anim without the sprint pose, as today.
- **Node budget:** about 20 leaves under 2 additive roots per gun. Today's free roots can't hold that (walk 182 and
  the juke group 184 are already shared by jog, the slide gesture and the slots). So this also needs Option B, and
  it would also absorb `bo3_locomotion.h`'s walk / jog.
- **Sprint to slide:** with the sprint pose additive, the slide gesture layers over it while the movement layer runs
  sprint -> walk (or holds the sprint offset and fades it over the slide's in-time). The lerp starts from the sprint
  pose instead of idle, and no extra clip is needed.

**Super sprint: DEFERRED (2026-10-25).** Kept for later; not part of this work.
- **Movement (BG):** a speed scale (1.2) for a limited time (2 s), entered by a double-tap, dropping back to normal
  sprint. It must be predicted like the slide (`bo3_slide.h` pattern: BG call-site hooks, only ps and usercmd
  written).
- **Open: where the state lives.** It needs a networked bit and a timer in the ps (the slide reused BO3's own slide
  netfields), plus an input bit in the usercmd for the double-tap, or a deterministic double-tap test in BG from
  fields that are already networked.
  - Spike: list BO3's ps netfields (`0x143370CF0`) for one that is unused in ZM, and look for a free usercmd button
    bit.
  - Without a free networked field, super sprint can't be predicted and should not ship. A client-only visual would
    desync speed.
- **Visual:** the super sprint offset / cycle / transitions, as one more state in the additive layer above.
- **Slide:** IW8 ends tac sprint on slide. BO3's `CanSlide` and the slide speed rules would need checking against a
  1.2x entry speed.

## 7. Plan

1. ~~Spike: grow the viewmodel tree (Option B).~~ **Done 2026-10-25: passed** (section 3). Infos are freed at weight 0
   (`bo3_slots.h` relies on it, and the spike saw it too).
2. ~~Scripted reload v1 on the Mosin~~ **Done 2026-10-25** (`src/bo3_screload.h`, CONFIG_REFERENCE section 14).
   - Hip set, keyed by the old clip. BG writes the time and the add; nodes 40 / 41 are hubs over [stock + every
     count clip]. A count without an entry plays the stock reload; there is no clamp in v1.
   - Harness results: all five counts gave the right ammo, the view played the chosen clip in step with weaponTime,
     and a cancelled reload plus a weapon switch re-bound the hubs.
   - Found on the way: the port's clips carry only the GDT's sound / rumble notes, not MW's `reload_add`, so the add
     times go in the cfg (or AutoPort could emit a `reload_add` note).
   - Also found: an empty Mosin reloads in BG **state 14** (a bolt reload with the bolt still to cycle). BG spends
     weaponDelay on the bolt first and then re-arms it from the GDT add time, so v1 leaves weaponDelay alone there.
   - Still open: sounds of the count clips (zm_repl has no Mosin aliases), the fallback rule, and hooking the state-14
     re-arm.
3. ~~Fast set, stock accounting~~ **Done 2026-10-25.**
   - `loaded` keys, and `old` keys that count what the stock can supply.
   - `set:fast` under the fast-reload perk, opt-in (`scripted_reload_fast=perk|perk2x`; the map decides).
   - Found: **BO3's quick-reload anims (ps anim 45 / 46) are attachment-gated, not perk-gated.** `0x1427C5EB0`
     wants attachments 8, 10 and 21 and a named `reloadQuickAnim`. Speed Cola instead drains BG's reload timers at 2x
     (measured), and `0x1404DB320` doubles the reload anim rate under perk bit 0x10000000 (from `0x1427D1DA0`). So
     the fast set reuses hubs 40 / 41, and `perk` mode doubles its times back so the clip plays at its own speed.
   - **PaP xmag set: done.** The clip size stays 12 (user's call), and `scripted_reload_fallback=<gun>,clamp` sends
     11 / 12 to `xmag_reload_10`. A new `empty` flag covers MW's `reload_empty_N` (`xmag_reload_empty_7` = 7 into an
     empty gun, with the brass eject). Tested: 1, 11, 12 and empty with 7.
4. ~~ADS reloads~~ **Done 2026-10-25.**
   - `set:ads` / `set:fast_ads` twins under the same hub, crossfaded by the ADS fraction.
   - A gun with ADS lines gets WeaponDef `reloadWhileAds` (+0xE6F) set.
   - Found: the button-driven ADS intent (`0x1427A8CB0`, pm_flags 0x400000) has no reload rule, but **BO3's client
     cancels toggle-ADS when a reload starts**, so only hold-ADS players stay aimed.
   - **Fixed 2026-10-26** (`scripted_reload_toggle_ads`, default on).
     - **The flag:** the toggle is clientActive+0x7C, flipped by `+toggleads_throw` in `0x1413AA8D0`. I found it by
       diffing client-struct snapshots taken in hip, in toggled ADS, and during a reload.
     - **Who clears it on Enhanced:** the cgame reload event for the local player (`0x140859AA2`, in `0x1408541D0`;
       found with an in-process hardware write watch on the flag), and the reload button's command and button handlers
       (`0x141397BB6`, `0x141397C26`, `0x1413C051C`).
     - **Retail** clears it on the reload button, down and up (`0x12F73FD`, `0x12F747D`, `0x131BB44`, `0x131BB94`).
       Its cgame reload event clears it too, but through a small setter (`0x141326F80`, called with 0 at
       `0x14077CA07`) instead of inline. That call is wrapped as an ordinary call site, because the setter is plain
       code.
     - **The fix:** each clear goes through the clientActive getter, which decrypts with its return address. Those
       calls go to a stub. For a gun with reloadWhileAds it returns a scratch buffer, so the clear lands there.
       Otherwise it jumps on to the getter with the engine's return address.
     - **Verified on Enhanced in the harness:** the Mosin stays in ADS through the reload (its ADS twin plays), and a
       pistol still drops out. Retail installs the fix; it hasn't been played there.
5. ~~Additive sprint over rechamber~~ **Done 2026-10-25** (`src/bo3_sprintlayer.h`, CONFIG_REFERENCE section 15).
   - No re-port: `tools/gen_sprint_additive.py` makes the additive from the port's idle and baked sprint loop
     (frame 0 = idle, so the linker's delta is sprint - idle = MW's offset + cycle). It plays on an additive root at 198
     (the root pool of `bo3_vmnodes.h`; slots accept the grown root).
   - Found: BO3 ends a sprint on fire and doesn't resume it while held; a sprint pressed again mid-rechamber runs with
     weaponState 8 / 9. The way back is weapon state 58 (idle, node 1), then 59 (sprint in, node 72), then the loop
     (node 73, from 0). The layer bridges all three (idle + delta, sprint in snapped to its end, the loop given the
     layer's phase).
   - Also found: the bolt reload's second delay is re-armed in `0x1427B29E0` (add - bolt from the GDT); its two call
     sites are now redirected so count clips add at their own time.
   - Still to do: sprint to slide (the slide gesture over the sprint pose; folded into the gesture work).
6. Move `bo3_slots.h` purposes onto the allocator once it is proven (optional).
