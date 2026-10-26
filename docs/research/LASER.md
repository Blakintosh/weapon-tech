# Weapon lasers in BO3 (Enhanced), and why the laser end outlived the gun (2026-10-26)

Static research on a copy of the Enhanced IDB. [V] = read in the disassembly, [I] = inferred. Addresses are Enhanced
absolute (base 0x140000000). The fix is `src/bo3_laser.h`.

## The per-frame laser

- `sub_1408CA570(lc, weapon, cent, dobj, ..., mode)` finds the beam origin (`tag_laser1`, then `tag_laser`, then a
  fallback tag) and calls the update `sub_1408CA190` [V]. Modes: 1 the view weapon (from `sub_141269850`), 2 a world
  weapon (from `sub_14126B900`), 0 entity lasers (from `sub_1408CDD30`).
- The update picks the LaserDef [V]: mode 1 takes the attachment's (+0x560) or the weapon's `laserType` (+0x1408) and
  its `rangePlayer`; the others `laserTypeWorld` (+0x568 / +0x1410) and `range`.
- A static cache of 10 slots, 0x70 bytes each, at `0x149B255C0` (used count at `0x1437C85B0`), keyed by entity
  number only, so an entity's view and world lasers share a slot [V]:

| offset | what |
|---|---|
| +0x00 | traced-once flag |
| +0x04 | entity number |
| +0x08 | frame of the last update (`dword_148DEE2B4`, incremented once per client frame at `0x14221947D`, outside the frame) |
| +0x10 | trace result (+0x20 fraction) |
| +0x60 | impact effect handle |
| +0x64 | last hit distance |

- The trace runs every frame when the LaserDef has an `impactEffect`, otherwise every 4th frame; `noCollision` forces
  a miss [V].
- `sub_1408C9AB0` draws the beam (`sub_14156A6C0`) and returns the new effect handle [V]. Beam width =
  `width x (1 + eye distance x flarePct x 0.01)`: BO3's `flarePct` is MW's beam spread, not a glint. `firstSegmentLength`
  blends colour 0 -> 1, then 1 -> 2 to the end; `endOffset` pulls the end back; `uvRepeatLength` tiles the material.
  `flarePctAlt` and `rangeAlt` aren't read on this path.

## The impact effect ("laser end")

`sub_1408C8070` [V]: with a live effect and no hit, kill it (`sub_1415B1560(lc, handle, 1)`); with a live effect and
about the same distance, move it (origin at FxEffect +92, quaternion at +76); otherwise kill and spawn a new one
(`sub_14159E080`). The effect is the LaserDef's `impactEffect`, normally looping.

## The bug

The view-weapon call only happens while the held weapon has a laser (`sub_1427CFA40`: weaponDef +0xE8A `laserSight`
or an attachment's +0x36) or `cg_laserForceOn` is set [V]. Nothing else reads the cache. So after a switch to a gun
without a laser, the update never runs again for the player: a beam that last ended on something leaves its looping
end effect alive at that spot until the player's laser next misses or jumps [I, matches the report]. A second leak:
when all ten slots are in use, the least-recently-used one is reused and its +0x60 zeroed (`0x1408CA498`) without a
kill [V].

## The fix (bo3_laser.h)

`CG_AddViewWeapon` (`0x14126DD20`) calls `sub_14126B900` at `0x14126FAAD` (`E8 4E BE FF FF`; five integer arguments,
none in xmm, void) [V]. Every laser update of the frame has run once that call returns (the entity and world lasers
come earlier in `sub_1411C01A0`) [V], and the frame counter is constant through the frame, so a slot whose +0x08 isn't
the current frame wasn't drawn: its end effect is killed and the handle cleared. `sub_1415B1560` is plain code (not
Arxan-guarded), `void (int lc, unsigned handle, bool immediate)`, and a no-op on a stale or zero handle [V]. The call
site is redirected the way `bo3_additive.h` redirects CG_CalculateWeaponPosition in the same function.

Open: `sub_1411D4950` has the same calls (its view-weapon call at `0x1411D66E3`); probably an alternate frame path,
not hooked [I].
