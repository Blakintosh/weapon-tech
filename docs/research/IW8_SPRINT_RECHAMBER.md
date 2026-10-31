# IW8: when the sprint pose shows over a rechamber (2026-10-31)

Static only: the IW8 Xbox One Test build with its PDB (`J:\Bo3Tools\IDA\IW8_xbone\1-game_test.i64`, headless Hex-Rays;
the decompiles are in `work\pose\decomp_out_sprint\`). Addresses are RVAs in `1-game_test.exe`. Tags: [V] = read in
the code, [I] = inferred, [?] = needs a check in MW or its data.

Question: MW seems to keep the sprint pose through a shotgun's pump but not always through a sniper's bolt. What
decides it?

## Answer

**No weapon flag allows or forbids it.** The rechamber never blocks the sprint, and the client's sprint layer never
looks at the rechamber [V]. Whether you see the pose depends on three things:

1. **Is the player sprinting again?** The shot ends the sprint. It comes back on its own after the gun's
   `sprintRestoreDelay` (WeaponDef +0x42C), but only while the attack, ADS and melee buttons are up.
2. **How far into ADS is the gun?** The layer's weight is `1 - ADS fraction`, remapped through the gun's
   `adsMovementAnimLerpStart/End` (+0x698 / +0x69C). A bolt that cycles in ADS gets no sprint pose.
3. **How long are the clips?** The sprint pose fades in over the gun's `walk/jog_to_sprint` transition (0.8 s; 1.43 s
   on moscar). The rechamber has to outlast the restore delay plus enough of that transition for the pose to show.

A hip-fired pump shotgun passes all three: you're never in ADS, you can hold sprint through the shot, and the restore
delay is presumably short. A scoped bolt sniper fails at least one: it's fired in ADS, ADS is usually still held, and
the scope may keep it in ADS through the bolt. So the shotgun/sniper split comes from data and from how each gun is
played. The code has no shotgun or sniper case.

## 1. The rechamber never blocks the sprint [V]

- **`PM_CanStartSprintStateCheck` 0x1052060.** The only weapon states it refuses are reload states 18-21 (RELOADING ..
  RELOAD_END_RECHAMBER) that aren't interruptible, and segmented reloads outside their end states. WEAPON_RECHAMBERING
  (17) isn't checked at all.
- **`PM_ShouldSprintEnd` 0x1064F60 / `PM_SprintEndingButtons` 0x10653C0.** These end the sprint on buttons (attack,
  ADS, melee and others; mask 0x3C5 before the per-feature masking), on melee states and on reload. Nothing for 17.
- **`PM_Weapon_Sprint_ShouldRaiseHand` 0x10BDA00.** It explicitly skips `weaponState == 17`, so the weapon state
  machine never cuts a rechamber to enter WEAPON_SPRINT_RAISE. `PM_Weapon_CheckForSprint` 0x10AA590 also refuses
  states 16 / 17 until the transition-to-ready check. So the rechamber anim plays to its end, with the player sprinting
  underneath.
- **`PM_Weapon_FinishRechamber` 0x10ABD30.** When the rechamber ends during a sprint, it goes back to READY. Then
  `Sprint_State_Raise_Hand` runs with an idle base (or SPRINT_COMBAT_IDLE, only when `BG_CanSprintFire`, which
  `movementAnimProto` turns off).
- **`PM_Weapon_IsInInterruptibleState` 0x10B30B0.** It has no rechamber case. State 17 falls through with no timer and
  returns false even when the clip has an `interruptible` note. So a rechamber is never "interruptible" [V]. That
  doesn't matter here, since nothing sprint-related asks.

Rechamber only exists for `BG_IsBoltAction` 0x11053B0 guns: the WeaponDef `bBoltAction` flag, overridden by an
attachment's `general->boltAction` [V]. Pump shotguns and bolt snipers both take this path.

## 2. Getting the sprint back after the shot [V]

- **Firing ends the sprint.** With `movementAnimProto` on, `BG_CanSprintFire` 0x1088640 is false, so attack (bit 0) is
  a sprint-ending and sprint-interfering button.
- **The restore is armed.** `PM_ShouldSprintEnd` calls `PM_SetSprintRestore` 0x10639D0 with
  `useDelay = PM_AnyAttackButtonPressed`. With a delay, it stores `sprintRestoreDelayStart = now + sprintRestoreDelay`
  (WeaponDef +0x42C, overridable per call; `bg_sprintReloadPredictionFixSprintRestoreDelay` when reload is held).
  Without one, it sets `sprintRestore = 1` immediately. The dvar `sprint_allowRestore` gates the whole mechanism.
- **The delay restarts while buttons are held.** `PM_UpdateSprint` 0x106A1E0 / `PM_UpdateSprintRestore` 0x106A9A0
  re-arm the delay every frame while any of the buttons in mask 0x421105 (attack, melee, ADS ...) are held. Once it
  runs out, `sprintRestore = 1`.
- **The sprint starts without a new press.** `PM_CanStartSprint` 0x1051DB0 treats `sprintRestore` like the sprint
  button being held. It still needs `PM_SprintStartInterferingButtons` 0x1065AC0 to pass: no attack / ADS / melee held
  (mask 0x3315), forward input above `player_sprintForwardMinimum`, not in air, can stand, and so on. Then
  `PM_StartSprint` sets pm flag 0x14.

So during a rechamber, the sprint comes back as soon as the player is off the trigger and ADS, plus the gun's restore
delay. Holding ADS through a sniper's bolt keeps it off for the whole rechamber.

## 3. The client layer [V]

- **`PlayProtoMovementAnim` 0x1E13620** runs every frame. The goal is SUPER_SPRINT (3) when super sprinting, SPRINT (2)
  when pm flag 0x14 is set, otherwise JOG (1) / WALK (0). It's forced to WALK by
  `MovementAnimState::PlayerActionForcesWalk` 0x1E152E0, which covers:
  - drop states 7-12, mantle 40-43 and ladder vault 50, always;
  - raise 1-5, melee 22-24 and offhand 26-32, only when not interruptible;
  - any active offhand.

  **Rechamber (17) and firing (16) are not on that list.**
- **`UpdateMovementAnimWeightRoot` 0x1E1FD90** sets the weight of both movement roots (0x2D, 0x3E):
  `1 - clamp((adsFrac - lerpStart) / (lerpEnd - lerpStart))` from `BG_ADSMovementAnimBlendFrac` 0x10CFE30, then scaled
  down when crouched or prone. It's 0 while skydiving, while pm flag 6 is set, and while an IK-target gesture plays.
- **`BG_RechamberWhileADS` 0x110F7E0.** WeaponDef `bRechamberWhileAds` (+0xF6F), overridden by the **sight attachment's**
  `rechamberWhileAds`. So whether a sniper stays in ADS for the bolt is decided by its scope. If it stays, the layer
  weight is about 0 for the whole cycle.
- **`MovementAnimState::UpdateInternal` 0x1E1F770** blends WALK/JOG -> SPRINT through the `X_to_sprint` transition at
  `iTransitionToSprint`. A rechamber that ends before the transition is well under way shows only a partial pose.

## 4. What this means for weapon_tech

`bo3_sprintlayer.h` gates on "sprinting" (pm flag 0x20 or ps+0x8C state 11-13) times the rechamber node's weight.

- **Fade with ADS (done).** The layer weight is scaled by MW's ADS fade from ps+0x2FC, with `<ads start>,<ads end>`
  per gun on the `sprint_layer=` line (default 0 -> 1). In the harness, BO3 drops ADS as soon as the sprint starts, so
  in practice this only matters while ADS is still fading out.
- **The rest is BO3's own sprint resume.** Whether BO3 restarts the sprint mid-rechamber (sprint held, attack and ADS
  released) decides whether the layer has anything to show. Check that in game on a bolt sniper vs a pump shotgun
  before adding anything like MW's `sprintRestoreDelay` [?].
- A per-gun "allow" switch would be a weapon_tech invention. MW has none.

Open [?]: the actual `sprintRestoreDelay` / `adsMovementAnimLerpStart/End` values on a MW pump (romeo870) and a bolt
sniper (alpha50 / kar98k), and their scopes' `rechamberWhileAds`. No IW8 weapon data dump was found on disk to read
them from.
