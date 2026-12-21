# weapon-tech in Apex

Apex replaces the mod tools' Asset Property Editor (APE). With weapon-tech's extension installed, every weapon in Apex
gets weapon-tech's settings after its GDT settings, and a viewmodel preview that fires with weapon-tech's IW8 kick.

## Install

The release zip has the extension folder, `apex\weapon-tech\`:

```
apex\weapon-tech\
    extension.json        the fields and tables Apex shows
    weapon_tech_sim.dll   the preview module (the kick maths of weapon_tech.dll)
```

Close Apex, copy that folder into `%AppData%\Apex\extensions\` (so you have
`%AppData%\Apex\extensions\weapon-tech\extension.json`), and start Apex again. Or let the installer copy it: add
`-Apex` to the install line (`kit\install.bat <mapname> -Apex`).

Apex reads the folder when it starts. While it runs, Windows keeps the module open and a copy over it fails.

## Turn it on per weapon

Weapon tech is off for every weapon until you turn it on. Open a weapon: the form starts with "Weapon tech is off for
this weapon." and **Turn on**. The **Weapon tech** section's **Enabled** switch does the same. To turn it on for many
weapons, select them in the Explorer (Ctrl+click, Shift+click) and run "Turn on Weapon tech for N assets" from the
command palette.

A weapon based on another follows its parent's switch, and every other value, until it sets its own. Turning a weapon
off hides its settings and keeps them.

## What you see

Each row shows its name and, beside it in small type, its key (`wtSpringViewHip`): the same key you write in
weapon_tech.cfg. The filter finds rows by either, and by section title ("recoil", "weapon tech").

| Section | What |
|---|---|
| Weapon tech | Enabled (`wtEnabled`), **LUI reticle** (`wtReticleLui`) and optional custom widget (`wtReticleWidget`) |
| Recoil | Recoil from (another weapon to start from), Fire time, **ADS fire-time scalar** (`wtAdsFireScale`), the **Kick** table right under Fire time (a row per mode, Applies to: Hip view, Hip gun, ADS view, ADS gun, and starting shot, with Direction, Spread and Strength), and Burst kick scale |
| Recoil recovery | the four springs (View and Gun, hip and ADS), each as Stiffness, Return speed, Return curve, Max climb and Max drift, and Gun roll with kick |
| Animation layers | when the empty layer comes on, and the **Layers** table (kind, purpose, anim, weight, mag size or rate, side) |
| Inspect & reloads | Inspect, its length, empty segmented reload chambering, **Blend hip / ADS rechamber**, missing-count fallback, and the **Scripted & fast reloads** table (count reloads and `any` standard-mag fast / ADS clips) |
| Offset patterns | the six curves, the **Patterns** table right under them (IW8 offset patterns), free camera and camera shake scales |
| More | kick return, sway, walk / jog / idle active, ammo hide, **reclaim juke slots** (`wtTakeJukes`), the older form of the animation layers, **MW additive sprints / rechamber hold / hand poses**, **baked-sprint rechamber layer**, **offhand grenade & slide gestures** (`wtGestureOffhand`, `wtGestureSlide` and legacy), **hand IK** (hands, tags, fixed offsets), and **interrupt rules** |

Offset patterns and More fold to their header until they hold a value; then they open by themselves. Nothing you set
is ever hidden. The tooltip on each row says what it does, its units, and what it means when left empty.

A few rows only appear when they matter: the switches that turn a whole group off (Recoil settings, Sway settings,
Movement settings, Interrupt rules) show only while one is off, since having values is what turns a group on.

Tables are numbered keys (`wtKick1`, `wtKick2`, ...). Apex numbers them 1 to N in row order, and a derived weapon with
any row of its own has exactly its own rows, not its parent's plus its own. Ctrl+V pastes rows (one per line, as
stored, from a spreadsheet, or as `wtKick1 = ...` lines); Ctrl+C copies them. A row Apex can't read cleanly is marked on
the row and kept as written.

**Importing IW8 recoil.** `tools/iw8_wop_cfg.py <iw8 weapon .json> <weapon> --rows` prints the Kick and Patterns rows in the stored form, each table under a comment line naming it: select the table in Apex and paste the rows (leave out the comment line). `--apex` prints the same data as a `[weapon:<weapon>]` block (`wtFireTimeMs`, the six curves, `wtKickPct`, `wtKick1..`, the springs, `wtTilt`, `wtWop1..`, the kick return), and with `--sway` the `wtSway*` keys, for pasting into the weapon's section. Both are the default `wop_*` output re-keyed, so the game sees the same lines either way. The tool's own fire time and the BO3 weapon's can differ: pass the BO3 one as the third argument.

## The preview

A weapon with weapon tech on gets its own preview (Preview, "This asset"; it needs the game installed): the viewmodel
in first person. Hold the fire button (or Space) to fire at the weapon's fire time, A to go between hip and ADS, R to
reset. The view and the gun move as weapon_tech.dll moves them: the kick rows, springs, offset patterns, gun roll and
camera shake. Edits show a moment after you stop typing.

The line under the preview says what to do when something isn't shown, in the form's words: "Set a Gun spring to see
the gun kick", "Add an ADS view Kick row from shot 1 to see the view kick", "Kick row 10 can't be read: skipped, as in
game". Without a spring the game's own recovery takes the kick, and without a row for a mode the game's own kick
applies; the preview doesn't simulate either. It doesn't show kick return, sway, walk and jog, animation layers or free
camera, and noise patterns use one seed where the game varies them per burst. A weapon with only Recoil from set shows
nothing: the preview doesn't follow the other weapon, so preview that one. `docs/APEX_SIM.md` has the details.

### "Load weapon-tech's preview module?"

The first time a preview needs `weapon_tech_sim.dll`, Apex asks before loading it, because a module runs inside Apex
with your permissions. The question opens on **Don't load**. Apex remembers your answer for that exact file and asks
again after you install a new version. Don't load keeps everything else working (editing, saving); the preview's
**Load module…** asks again.

## Where the values live: the `.gdtx` file

APE rewrites a GDT with only the keys its deffiles know, so weapon tech's values can't live in the GDT. Apex keeps them
in a file beside it with the same name: `my_weapons.gdt` gets `my_weapons.gdtx`. Apex writes it only when you save,
and only values you set (an empty field isn't written).

- **Keep the `.gdtx` with its GDT.** Copy, move, back up, zip or commit them together. A GDT copied anywhere without
  its `.gdtx` has lost every weapon tech value of its weapons.
- Rename, move, duplicate or delete weapons in Apex: their values go with them. Do it in APE and they don't: Apex
  keeps the orphaned values and lists them in its startup banner.
- APE never touches a `.gdtx`, so you can keep using APE for the rest.

## Getting the values into the game

The game reads weapon tech's settings from weapon_tech.cfg, not from the `.gdtx`. Two ways to get them there:

**With the linker patch (no copying).** The patched linker hook (`bin\jansson64r.dll`) reads the `.gdtx` files when a map
is linked with weapon tech on (`"weapontech": true` in the map's `linker.json`) and writes each enabled weapon's section
into a fenced `generated:apex-gdtx` block of the map's `zone\weapon_tech.cfg`, before the cfg is baked. Apex checks that
the hook is installed and, while it is, says nothing here. It can tell the hook is installed, not that it is switched on
for a given map: if a map's cfg has no generated block, check its `linker.json`.

**Without it (by hand).** The Weapon tech section then says "Your linker doesn't read these values yet, so the game won't
see them. Install the weapon-tech linker patch, or copy this weapon's section into weapon_tech.cfg." To copy:

1. Open the weapon in Apex and run **Copy as weapon_tech.cfg** (the button on the Weapon tech header, or the command
   palette). It copies the weapon's section with every value it has, its own or its parent's:

   ```
   [weapon:smg_charlie9_kar_zm]
   wtFireTimeMs = 63
   wtKickPct = 0,100,0.2,1.5,0.2,1.5,0.2,1.5,0.2,1.5
   wtKick1 = 0,0,0,0,40,20,30,1
   ...
   ```

2. Paste it into your map's weapon_tech.cfg, replacing that weapon's old `[weapon:...]` section if it has one.

The keys are the same in both places. `wtEnabled = off` is also understood directly by `weapon_tech.dll` (and drops the
whole `[weapon:...]` section), so a `.gdtx` compiler can emit disabled sections safely or omit them.

## What the extension can't show exactly

- **Pitch scale**, the Kick row's last field, is read but never used, so the table doesn't show it. A new row writes 1;
  a pasted or stored value stays as written, and Ctrl+C copies it. (An Apex from before hidden columns shows it.)
- **ADS end** in each curve and **Gasp** in the idle crouch and prone value are read but never used too. Parts can't be
  hidden, so they show, labelled "(unused)"; any number does.
- **The older animation layer keys** (the empty, recoil and bullets layer with a slot of 193 or 195) are three keys
  each, so they can't be rows of the Layers table. They sit in More; the Layers table's Idle slot and Recoil slot
  purposes do the same job as a row.
- **Offset patterns** with a `# label` after the last field (iw8_wop_cfg.py writes one): the Full-auto slot column is
  plain text so those rows read as written; the "at most 7" check only runs on rows without a label.
- **Interrupt rules**: join states and actions with `+`. The game also takes commas, but Apex reads a comma as the
  next column (the row is kept as written and works in game).
- **Ammo hide: reverse order** is on whenever it has any value, `0` included.
- `[features]` switches and guns lists are cfg-wide: set them in weapon_tech.cfg.
