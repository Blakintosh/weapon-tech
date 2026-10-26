# Viewmodel gestures and offhand gestures: MW2019's rules and the BO3 build (2026-10-25)

Sources:
- the IW8 Test build with its PDB (Hex-Rays, scratch copy);
- the Greyhound MW2019 export (`modern_warfare_4\xanims`);
- the BO3 Enhanced IDB;
- the earlier prototype, `bo3_gesture.h` in the `interesting-swanson` worktree, which `src/bo3_gestures.h` supersedes.

Tags: [V] read in the code / data, [I] inferred.

## MW2019 (IW8)

**Data.**
- A `Gesture` asset has a `name`, `type`, `priority` and `looping`, plus 22 clips. Left hand: center, directions, in,
  out. Right hand: the `_rhand` additives. Then pitch / yaw and walk additives.
- `weaponSettings.blendToStates` is a mask of weapon states the gesture fades out into instead of cutting. Bits: fire,
  ADS, sprint, reload, switch, rechamber, prone, melee, mantle. There are also `fireDelay` and `sprintDelay`.
- There are no blend-time fields. Notetracks drive the timing: `gesture_blend_in` (default 0.2),
  `gesture_blend_out_start` / `_end`, `interruptible`, `hide` / `show`. [V]
- `GesturePriority`: a lower number wins. 0 shield, 1 thrown offhand, 2 script weapon offhand, 4 script, 5 slide,
  6 mantle, and so on. [V]
- `playerState.gestureState` has 2 slots: the active one and one crossfading out. [V]

**When a gesture may start and what interrupts it** (`BG_GesturePriority_GetGestureInterruptingState`, run at the start
and every frame, skipped for `ignoreGamePlayState`). For a script gesture these block a start and interrupt one that
plays: ADS, fire / rechamber, melee, sprint, raise / drop (switch), reload, mantle. Offhand, slide, prone and ready don't
block it.
- **How it leaves** (`GetGameplayStateBlendOutInfo`): per-state times (rechamber 35 ms, melee 85 ms, mantle 50 ms). A
  state in `blendToStates` gives the gesture's own out. ADS fades out over the ADS-in time. Anything else cuts. [V]
- **Priority between gestures:** a new gesture replaces the current one if its number is ≤ the current one's. There is
  no queue. [V]

**Layering.**
- Left clips are relative nodes; `_rhand` clips are additive nodes.
- While a gesture plays, the main tree's weight drops from 1 to **0.001** over the blend in, which is the
  per-bone-normalised override. [V]
- Left clips animate only the left arm plus `tag_accessory_left`. `_rhand` clips animate the right clavicle,
  `tag_weapon`, `tag_view`, `tag_torso` and the spine. [V]

**Offhand as a gesture** (`PM_OffhandThrow_HandleNonAnimated`, for weapons with `noFullViewmodelAnimations`).
- The gun stays READY in the right hand. `PM_Weapon_ReturnMainWeaponToIdleForGesture` forces it to idle.
- Pullback plays (priority 1, `ignoreGamePlayState`): its in clip is the pull, its loop the cook. Release plays the
  throw. A cancel plays the out clip. [V]
- The grenade model goes on the viewmodel DObj at `tag_accessory_left`, shown and hidden by notetracks and flags, and
  hidden for the first 100 ms. [V]

## BO3 build (`src/bo3_gestures.h`)

**Layering.**
- Node 168 (the dual-wield left idle, never weighted on a single gun) becomes a blend hub over K leaves of our own (the
  bo3_vmnodes.h gesture pool), one per slot.
- The hub's weight against the gun's base weights S gives the left arm coverage F: W = S F / (1 − F), with F capped at
  0.999. This is MW's 0.001.
- Every leaf's anim → model bone map is rewritten to drive only the mask's bones: the left arm, plus the grenade item
  model's bones, and never the gun's. It is redone after each engine rebuild (the ADS DObj swap: 4 call sites wrapped).
- `_rhand` plays on an additive root of our own, mirrored slot for slot and faded with the ADS fraction.
- Verified in the harness: the hub as a container keeps the gun's bones the gun's, and an unmasked full-viewmodel clip
  moves the gun, so the mask is needed.

**Rules.** MW's start / interrupt table and cut times, `blend_to`, priorities (script 4, offhand 1) and `ignore_state`.
A `then` queue is our addition. Verified in the harness:
- ADS fades a gesture out over 0.2 s and refuses a start;
- fire cuts one;
- the offhand replaces a script gesture, and a script gesture is refused during the offhand;
- reload stops one;
- a weapon switch drops one;
- a dual-wield gun refuses.

**Offhand.** The gameplay is BO3's; only the viewmodel shows MW's.
- **States** (traced): 4 quick drop → 37 / 38 prepare (400 ms) → 42 hold → 39 throw (370; release at weaponDelay
  190) → 43 → 46 → 0 → 1 quick raise → 0. Sometimes there is an extra 0 → 1 → 46 → 0 → 1 → 0 at the end.
  A weapon switch's drop is also state 4: an offhand's quick drop is told apart by bit 0x20000 of the dword at
  ps+0x18, set on every throw and clear on every switch (traced). Without that check a switch started a session.
- **The session:** right before `CG_UpdateViewWeaponAnim` the predicted ps reads READY with the gun and its last idle
  anim; it is put back at the very end of the viewmodel hook. `BG_GetViewmodelWeapon` (detoured) returns the gun to
  non-BG callers of that ps.
- **Clips:** they are fitted to the states' timers, with the throw's release fraction landing on the server's release.
- **The gun:** an anim in progress (a reload the offhand cancelled) is marked finished, as MW forces idle; without
  that, the reload played on under the throw.
- **Item model:** added to the viewmodel DObj at creation. Its bones are hidden by the last write of the frame, to the
  DObj's hide bits and to the viewmodel's own (`vm+0x338`, which the engine copies into the DObj), and shown from
  100 ms after the start until the release.
- **End and abort:** the session runs through BO3's quick raise; any other state or weapon aborts it (cancel clip or a
  fast fade).
- **Verified:** quick and cooked throws; during a sprint, a reload and ADS; spammed; a switch right after; an overcook
  (aborted cleanly); a dual-wield gun (stock throw).

**The prototype's "two handhelds": found and fixed.** The grenade item model was visible in the left hand all the
time, so a second grenade showed whenever the left hand was in view (seen here during a plain script gesture).
- **Cause:** the prototype hid the item by writing only the DObj's hide bits. BO3 copies the viewmodel's own bits
  (`vm+0x338`) into the DObj after the viewmodel hook, so those writes were lost.
- **Fix:** `GesItemsFrame` writes both (verified: an empty fist in a script gesture, the grenade in the fist in a
  throw's cook).
- Also fixed: a reload in progress kept playing under the throw (the idle rule above), and the session now runs
  through BO3's quick raise.

**Slides** (`gesture_slide=`). The pm sliding flag's rising edge plays `in` (end hold) with `loop` queued; the
falling edge plays `out`, only while the slide gesture is still the one playing. MW's slide rows of the interrupt table
(priority 5): ADS, melee, reload, switch and rechamber stop it; fire and sprint don't. Cut times from
`GAMEPLAY_STATE_BLEND_OUT_LIST`: melee 0, reload 100 ms, switch 0, rechamber 35 ms; ADS fades. `bo3_slide.h` decides
per variant who plays the slide (a gun's own juke set beats a `*` line, the gun's own `gesture_slide=` line beats both)
and keeps swapping BO3's native slide anims to the idle. Verified in the harness on the Mosin: a plain slide (in, loop,
out), ADS during one (0.2 s fade, the out refused), fire (the rechamber cuts it), reload (0.1 s), a script gesture
playing (the slide refused, priority 4 over 5), a grenade mid-slide (replaces the loop; no out after).

**Limits.**
**Notetracks (2026-10-26).**
- **Why notes never fired:** XAnim fires a leaf's notes in its time update, between the old time (info+0x14) and the
  new time (+0x10). It only does this for an info whose +0x30 is set, which ours is: that's the bone map. But it only
  moves a leaf with a non-zero rate, and ours ran at rate 0 with the DLL writing both times every frame.
- **The fix:** a live leaf now runs at the gesture's rate from the time the DLL writes. XAnim moves it one frame on and
  fires what it passes.
- **Each note fires once:** each frame the leaf starts from where XAnim stopped (info+0x10), not from the DLL's time,
  so the ranges never overlap. When XAnim is ahead of the DLL's timeline the leaf waits at rate 0; a start, a loop wrap
  or a big gap puts it back on the DLL's time. Without this, a paused game clock (the harness pauses it between
  commands) re-fired a note on every frame, about eight times per pull. Now it's once. The
  notes go through the engine's own viewmodel notetrack handler (0x1402FE520), which can't be called or wrapped: it
  decrypts with its return address. Sound custom notes play as on weapon anims. Verified with a debug logger on that
  call: a stub that logs, then jumps on with the engine's return address intact.
- **The bake:** AutoPort's gesture bake used to drop every note. It now keeps MW's `gesture_*` notes, `interruptible`
  and sound notes. `end` / `loop_end` are left to BO3, and the IK and finger timing notes are dropped.
- **The player:** it reads `gesture_blend_in`, `gesture_blend_out_start` / `_end` and `interruptible` for its blend
  times and the priority rule.
- **Verified in the harness:**
  - the slide-in blends in over 0.07 s from its note;
  - the slide-out fades between 22 % and 57 %;
  - the concussion throw fades between 62 % and 74 % and is interruptible at 76 %;
  - a test Sound custom note on the pull (the Mosin's reload foley) fired at 15.6 %.

  **Audibility:** measured with the harness audio ring (`bo3h audio`, booted with `--sound`). In three pulls the level
  rose 8–18 dB within 100 ms, about 200 ms after the note fired; three no-note cancels at the same cadence showed
  no rise. That's a level measurement, not a listen.
- Retail: mapped 2026-10-26 (bo3_retail.h). What differs there:
  - the CSC SetDvar's head is 9 bytes (`push rdi; sub rsp, 840h`);
  - the bone-map rebind has 2 sites, because Enhanced's two inlined DObjSetTree copies are calls on retail;
  - the item-model site is 16 bytes (`lea rcx, [rbp-70h]`, count in r14w);
  - BG_GetViewmodelWeapon has two more BG callers in a low block (0x160702, 0x167CF6), so there is a second BG range.

  It installs, and a script gesture played through to its end. Grenade and slide gestures haven't been played on
  retail yet, because the test input couldn't reach the window.
