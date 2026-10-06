# weapon-tech in Apex

Apex replaces the mod tools' Asset Property Editor (APE). With weapon-tech's extension installed, every weapon in Apex
gets weapon-tech's settings (the `wt*` keys of a `[weapon:<name>]` section) as fields and tables after its GDT
settings, and a viewmodel preview that fires with weapon-tech's IW8 kick.

## Install

The release zip has the extension folder, `apex\weapon-tech\`:

```
apex\weapon-tech\
    extension.json        the fields and tables Apex shows
    weapon_tech_sim.dll   the preview module (the kick maths of weapon_tech.dll)
```

Copy that folder into `%AppData%\Apex\extensions\`, so you end up with
`%AppData%\Apex\extensions\weapon-tech\extension.json`. Or let the installer do it: add `-Apex` to the install line
(`kit\install.bat <mapname> -Apex`).

Close Apex before you copy a new version: while it runs, Windows keeps the module open and the copy fails. Apex reads
the folder when it starts.

## Turn it on per weapon

weapon-tech is off for every weapon until you turn it on. Open a weapon and find the **Weapon tech** section after the
GDT's own: its **Enabled** switch is the only row while it is off. On, the rest appear:

| Section | What |
|---|---|
| Weapon tech | Enabled, the weapon it copies from, and the four group switches (kick, sway, locomotion, interrupts) |
| Recoil & Kick | fire time, kick percent, the four springs, tilt, kick return, the kick sets table |
| Offset patterns | the six curves and the offset patterns table |
| Camera | camera free and the cam shake scales |
| Sway, Locomotion & Idle | the MW19 sway blocks; walk, jog and idle active |
| Additives & Animation Slots | the empty, recoil and bullets layers, the purpose slots table, the last-shot mode |
| Ammo Hide, Inspect, Interrupts, Hand IK, Segmented Reloads | one section per feature |

A weapon derived from another follows its parent's switch (and every other value) until it sets its own. Turning a
weapon off hides its settings but keeps them. Each row's tooltip says what the key does, what it means when left
empty, the cfg line it becomes, and the `[features]` switch it needs.

Tables (kick sets, offset patterns, purpose slots, interrupt rules) are numbered keys (`wtKick1`, `wtKick2`, ...).
Apex numbers them 1 to N in row order when you save, and a derived weapon with any row of its own has exactly its own
rows, not its parent's plus its own. A row Apex can't read cleanly is flagged on the row and kept as written.

## The preview

A weapon weapon-tech is on for gets its own preview (Preview, "This asset"; it needs the game installed): the
viewmodel in first person. Hold the fire button (or Space) to fire at the weapon's fire time, A to go between hip and
ADS, R to reset. The view and the gun move as weapon_tech.dll moves them: kick sets, springs, offset patterns, tilt and
cam shake. Edits show a moment after you stop typing.

It doesn't show kick return, sway, locomotion, additive layers or camera free, and the noise patterns use a fixed seed
where the game varies them per burst. The line under the preview says what isn't shown for this weapon, or why nothing
moves (for example "wtRecoil is off", or kick sets with no spring or offset pattern, which leaves BO3's own kick).
`docs/APEX_SIM.md` has the details.

### "Load weapon-tech's preview module?"

The first time a preview needs `weapon_tech_sim.dll`, Apex asks before loading it, because a module runs inside Apex
with your permissions. The question opens on **Don't load**. Apex remembers your answer for that exact file and asks
again after you install a new version. Don't load keeps everything else working (editing, saving); the preview's
**Load module…** asks again.

## Where the values live: the `.gdtx` file

APE rewrites a GDT with only the keys its deffiles know, so weapon-tech's values can't live in the GDT. Apex keeps them
in a file beside it with the same name: `my_weapons.gdt` gets `my_weapons.gdtx`. Apex writes it only when you save,
and only values you set (an empty field isn't written).

- **Keep the `.gdtx` with its GDT.** Copy, move, back up, zip or commit them together. A GDT copied anywhere without
  its `.gdtx` has lost every weapon-tech value of its weapons.
- Rename, move, duplicate or delete weapons in Apex: their values go with them. Do it in APE and they don't: Apex
  keeps the orphaned values and lists them in its startup banner.
- APE never touches a `.gdtx`, so you can keep using APE for the rest.

The game reads these values through weapon_tech.cfg's `[weapon:<name>]` sections, which a GDT compiler writes from
the `.gdtx` (same keys, one section per weapon weapon-tech is on for). Until your build does that, copy a weapon's
values into a `[weapon:<name>]` section of `weapon_tech.cfg` by hand: the key names are the same. The Enabled switch
itself (`wtEnabled`) is new: weapon_tech.dll logs it as an unknown key until `tools/wtenabled.patch` is applied, so
leave it out of hand-written sections.

## What the extension can't show exactly

- **Offset patterns** with a `# label` after the last field (iw8_wop_cfg.py writes one): the last column is plain
  text so those rows read as written; the "at most 7" check only runs on rows without a label.
- **Interrupt rules**: join states and actions with `+`. The game also takes commas, but Apex reads a comma as the
  next column (the row is kept as written and works in game).
- **Reverse order** (ammo hide) is on whenever it has any value, `0` included.
- `[features]` switches and guns lists are cfg-wide: set them in weapon_tech.cfg.
