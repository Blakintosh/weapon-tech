#!/usr/bin/env python3
"""Generates kit/apex/extension.json, weapon-tech's manifest for Apex (the APE replacement), from weapon-tech's own
key table, and fails when the two disagree.

    python tools/gen_apex_manifest.py            write kit/apex/extension.json
    python tools/gen_apex_manifest.py --check    write nothing; fail if the file isn't what the sources give
    python tools/gen_apex_manifest.py --src <checkout>\\src --docs <checkout>\\docs   read another checkout

Sources, read every run:
  src/wt_cfgv2.h            kWtcTails (the [weapon:] keys that are a cfg line's tail, with their group),
                            kWtcComposite (the keys that build one line together), kWtcLists (guns lists)
  src/wt_version.h          WT_VERSION_STRING -> "version"
  docs/CONFIG_REFERENCE.md  the [weapon:<name>] table (keys, row counts, the cfg line each becomes), the [features]
                            table, and the per-line formats (wop_spring=<weapon>,<gun>,<ads>,accel,...) that a value in
                            parts or a table's columns must cover

What each key looks like in Apex (kind, label, range, default, choices, parts) is the data below: the header has no
types. Every constraint says where it comes from in a src= note (docs = CONFIG_REFERENCE.md, else the source file);
src= notes stay out of the manifest. Where neither says, the field is left unbounded or without a default; nothing is
guessed. Labels are what a modder calls the thing; the key is shown beside each label by Apex, so tooltips never
repeat the key or the label.

Defaults. Apex never writes a default, but a build tool reading a .gdtx falls back to it ("else the manifest
default"), so a default is given only where writing the key with that value configures weapon_tech.dll exactly as
leaving it out does. That rules out every key whose presence alone emits a cfg line (wtFireTimeMs creates a WOP entry,
wtIk = 0 writes an ik= line that installs the IK hooks and overrides the [ik] guns list, wtSwayAdvFire installs the
sway hooks, ...): their documented "unset" behaviour is in the description instead. A part has no default either: the
game reads each of these values with one sscanf that needs every field, so a missing part must show as a problem.

The default view, in order: Weapon tech (the Enabled switch), Recoil, Recoil recovery, Animation layers, Inspect &
reloads. The rest folds itself away unless it holds a value (collapsedUnlessSet): Offset patterns, and More. Two
folded sections, not one: a section opens whole when any row holds a value, and every IW8 port sets offset patterns,
so one folded group would open the sway strings, ammo hide, old layer keys, hand IK and interrupts on every port.

The coverage guard (run on every call, --check included) fails when:
  - a wt* key of kWtcTails, kWtcComposite or the docs table has neither data below nor an entry in EXCLUDED;
  - the data (so the manifest) has a key that isn't in the key table (PENDING lists keys proposed but not adopted);
  - the docs table and the header disagree on the key set;
  - a group switch (wtRecoil, ...) comes after a key it switches off (wt_cfgv2.h reads them in file order, and Apex's
    export follows the form's order, tables where 'after' places them);
  - a table's 'after' names no field of its own section;
  - a hidden column isn't in HIDDEN, has another default, is combined, or its struct member is read anywhere in src/
    but its own sscanf (or no sscanf fills it any more);
  - a value in parts, or the kick or offset-pattern table, doesn't cover its cfg line's documented format field for
    field (same count; same names where the docs name them).
"""
import argparse
import itertools
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'kit', 'apex', 'extension.json')

# The line under the Weapon tech header while the linker patch that reads the .gdtx files is not installed (Apex looks
# for CONSUMER below). With the patch installed Apex shows nothing here; nothing else refers to this.
INTERIM_NOTICE = ("Your linker doesn't read these values yet, so the game won't see them. Install the weapon-tech linker patch,"
                  " or copy this weapon's section into weapon_tech.cfg.")

# What marks the patch as installed: the linker hook (a jansson64r.dll proxy in the BO3 bin folder) carries the fence it
# writes into zone\weapon_tech.cfg. The patch being installed doesn't mean it is on for a map ("weapontech": true in that
# map's linker.json); Apex can tell the first, not the second.
CONSUMER = {'file': 'bin/jansson64r.dll', 'contains': 'generated:apex-gdtx', 'alternateFile': 'bin/dragon.exe'}

# Copy as weapon_tech.cfg: the header and key = value lines of a [weapon:<name>] section (the keys are the same).
EXPORT = {'format': 'ini-section', 'header': '[weapon:{asset}]', 'command': 'Copy as weapon_tech.cfg'}

# Keys in the table that the manifest leaves out on purpose, with the reason. A key left out can't be edited in Apex
# (its stored value is kept, untouched), so a rarely used key goes in the folded More section instead. Empty: none was
# provably dead or inferable (see the notes at each candidate below).
EXCLUDED = {}

# Keys the manifest has that weapon-tech's key table doesn't have yet, with what adopts them.
PENDING = {}

# Record columns the manifest hides ("hidden": Apex shows no cell; a new row gets the default, a stored or pasted value
# is kept as written). Only a column the cfg line needs and nothing reads: the guard reads src/ every run and fails when
# the member is touched anywhere but its own sscanf (&x.member), and when the default isn't the one given here.
# (key, column) -> member: the struct member the column parses into; default: what a new row holds, a value that changes
# nothing; proof: the lines that say so (also written into the manifest's header).
HIDDEN = {
    ('wtKick#', 'pitchScale'): {
        'member': 'pitchScale', 'default': 1,
        'proof': 'bo3_wop.h:215-216 ParseWop needs all 8 fields; WopShotKick (bo3_wop.h:395-419) never reads it '
                 '(:416 "IW8 never reads PitchScale for players"); bo3_iw8kick.h:128-133 Iw8KickPolar discards it; '
                 'default 1: iw8_wop_cfg.py:80 writes 1 when IW8 has none',
    },
}

# The switch that turns a tail group off (wt_cfgv2.h: WG_* -> the mode key).
GROUP_GATE = {'WG_NONE': None, 'WG_RECOIL': 'wtRecoil', 'WG_SWAY': 'wtSway', 'WG_LOCO': 'wtLoco', 'WG_INTR': 'wtInterrupt'}

ON_OFF = ['on', 'off']


def L(value, label):
    """A labelled choice."""
    return {'value': value, 'label': label}


def F(key, kind, label, desc, **kw):
    """A flat field. kw: default, min, max, step, integer, choices, refType, visibleWhen, parts, src (where the
    constraints come from; kept out of the manifest)."""
    d = {'key': key, 'kind': kind, 'label': label}
    d.update({k: v for k, v in kw.items() if k not in ('src', 'parts')})
    d['description'] = desc
    if 'parts' in kw:
        d['parts'] = kw['parts']
    return d


def P(name, kind, label, desc, **kw):
    """A part of a comma-joined value. name: the docs' field name where it has one."""
    d = {'name': name, 'kind': kind, 'label': label}
    d.update({k: v for k, v in kw.items() if k != 'src'})
    d['description'] = desc
    return d


def C(name, kind, label, desc, **kw):
    """A record column."""
    d = {'name': name, 'kind': kind, 'label': label}
    d.update({k: v for k, v in kw.items() if k != 'src'})
    d['description'] = desc
    return d


# ---- parts shared by several keys ------------------------------------------------------------------------------------
def spring_parts(gun):
    # bo3_iw8kick.h Iw8KickParams and Iw8KickStep: accel deg/s^2, maxPitch / maxYaw deg (|angle| clamp), the return
    # scales multiply the inward acceleration and the 10-degree distance the return speed is shaped over.
    what = 'gun' if gun else 'view'
    return [
        P('accel', 'number', 'Stiffness', f'How hard the {what} is pulled back to centre, in degrees per second squared.'),
        P('retAccelScale', 'number', 'Return speed', 'Scales the pull while the kick is on its way back: higher returns '
          'faster.'),
        P('retSpeedCurveScale', 'number', 'Return curve', 'Scales the distance over which the return eases into the '
          'centre.'),
        P('maxPitch', 'number', 'Max climb', 'The furthest the kick goes up or down, in degrees.'),
        P('maxYaw', 'number', 'Max drift', 'The furthest the kick goes left or right, in degrees.'),
    ]


# bo3_wop.h WopEase (u^3, 1-(1-u)^3, u^4, ..., any other value linear); tools/iw8_wop_cfg.py INTERP names them
# WOBIT_LINEAR, WOBIT_CUBIC_EASE_IN, ... in the same order.
EASE = [L(0, 'Linear'), L(1, 'Ease in (cubic)'), L(2, 'Ease out (cubic)'), L(3, 'Ease in (quartic)'),
        L(4, 'Ease out (quartic)'), L(5, 'Ease in (exponential)'), L(6, 'Ease out (exponential)')]


def curve_parts():
    # bo3_wop.h UpdateWop / WopBlendFraction: blend and decay are the blend times of the hold and ADS curves (the kick
    # curves use blend as their length when a pattern's blend time is 0); shotDecayFrac releases a hold curve between
    # shots; hold and adsBegin are read by the ADS curve only; adsEnd is parsed and read by nothing.
    return [
        P('blend', 'number', 'Blend in (s)', 'Seconds to blend in. The kick curves use it as their length when a '
          'pattern\'s blend time is 0.'),
        P('decay', 'number', 'Blend out (s)', 'Seconds to blend out.'),
        P('shotDecayFrac', 'number', 'Release between shots',
          'Between 0 and 1: the curve lets go this fraction of a fire time after each shot. 0: it holds through the '
          'burst.'),
        P('hold', 'number', 'Hold (s)', 'Seconds the ADS curve holds before blending out (ADS curve only).'),
        P('adsBegin', 'number', 'ADS start', 'The ADS fraction the ADS curve starts at (ADS curve only).'),
        P('adsEnd', 'number', 'ADS end (unused)', 'Read but not used: any number.'),
        P('interpIn', 'choice', 'Ease in', 'The blend-in shape.', choices=EASE),
        P('interpOut', 'choice', 'Ease out', 'The blend-out shape.', choices=EASE),
    ]


def layer_root(kind, name, default):
    # bo3_slots.h kSlotDefs: idle = root 193 (leaf 194), recoil = root 195 (leaf 196), the purposes Animation layers
    # calls them. Not inferable: wt_cfgv2.h writes a fixed root per kind when unset (empty 195, recoil 195, bullet 193)
    # and ParseAdditive takes the root as written, so an empty layer on 193 needs this key.
    return F(f'wtAdditive{kind}Root', 'choice', f'Old {name} layer: slot',
             'Which of the two old layer slots it plays in.', default=default,
             choices=[L('193', 'Idle slot'), L('195', 'Recoil slot')],
             visibleWhen=f'wtAdditive{kind}Anim != ""', src='docs roots 193|195 (195 / 195 / 193)')


# ---- the manifest's sections ------------------------------------------------------------------------------------------
SECTIONS = [
    {
        'title': 'Weapon tech',
        'fields': [
            F('wtEnabled', 'toggle', 'Enabled',
              'Turns weapon tech on for this weapon and the weapons based on it. Off hides its settings and keeps their '
              'values.', default=0),
            # The group switches. On (or unset) changes nothing; off leaves the group's keys out (wt_cfgv2.h
            # wtc_weapon_key / wtc_weapon_flush). Having values is the switch, so they show only while off: a stored
            # off is never hidden. They stay first: wt_cfgv2.h only drops keys that come after them.
            F('wtRecoil', 'toggle', 'Recoil settings',
              'Off leaves this weapon\'s recoil, recovery and offset-pattern settings out of the game. Shown only while '
              'off: to drop recoil, clear its settings instead.', default=1, visibleWhen='!wtRecoil',
              src='docs: "wtRecoil ... = off: that group\'s keys are left out"; wt_cfgv2.h WG_RECOIL + wop_kickreturn'),
            F('wtSway', 'toggle', 'Sway settings',
              'Off leaves this weapon\'s sway settings out of the game. Shown only while off.', default=1,
              visibleWhen='!wtSway'),
            F('wtLoco', 'toggle', 'Movement settings',
              'Off leaves this weapon\'s walk, jog and idle-active settings out of the game. Shown only while off.',
              default=1, visibleWhen='!wtLoco', src='wt_cfgv2.h: gates the locomotion / idle_active composites'),
            F('wtInterrupt', 'toggle', 'Interrupt rules',
              'Off leaves this weapon\'s interrupt rules out of the game. Shown only while off.', default=1,
              visibleWhen='!wtInterrupt'),
            F('wtReticleLui', 'choice', 'LUI reticle',
              'Publishes hudItems.reticle.weaponUseLUI for this weapon. On: use the map\'s LUI crosshair (or the '
              'custom widget below). Off: use the stock BO3 crosshair. Unset: follows [reticle] default_weapons '
              '(off by default) or [reticle] guns.', choices=ON_OFF, src='docs reticle_weapon'),
            F('wtReticleWidget', 'text', 'LUI reticle: widget',
              'Optional custom LUI reticle widget name published to hudItems.reticle.widget (blank uses the map\'s '
              'default LUI reticle widget). Setting this without LUI reticle turns LUI reticle on.',
              visibleWhen='wtReticleLui == "" || wtReticleLui', src='docs reticle_weapon'),
        ],
    },
    {
        'title': 'Recoil',
        'fields': [
            F('wtSource', 'assetRef', 'Recoil from',
              'Starts this weapon from another weapon\'s recoil; this weapon\'s own values go on top. Where this weapon '
              'has none of its own, its sway, movement, hand IK, inspect, reload and interrupt settings follow that '
              'weapon too.', refType='weapon', src='docs wop_alias'),
            F('wtFireTimeMs', 'number', 'Fire time (ms)',
              'Milliseconds between shots that the kick is tuned for: bursts, the full-auto ramp and the preview\'s '
              'fire rate use it. Match the weapon\'s real rate of fire. Unset: 100 (the preview uses the GDT\'s '
              'fireTime).', integer=True,
              src='docs wop_weapon default 100 ms; bo3_wop.h ParseWop wants > 0; no range documented'),
            F('wtAdsFireScale', 'number', 'ADS fire-time scalar',
              'Scales fireTime at full ADS, lerped smoothly with ADS fraction (< 1 faster RPM, > 1 slower RPM). '
              'Stacks multiplicatively with Double Tap. Unset: 1.', min=0.05, max=10,
              src='docs ads_fire_scale range 0.05..10.0; bo3_adsfire.h'),
            F('wtKickPct', 'text', 'Burst kick scale',
              'Scales the kick for the first and the late shots of a burst, per mode: the start scale before the start '
              'shot, the end scale from the end shot on, full kick between. Unset: full kick throughout.',
              src='docs startBullets,endBullets,8 floats, default 1.0; bo3_wop.h WopShotKick: a step, not a ramp '
                  '(so not "Kick ramp"); order ParseWop: hip gun, hip view, ads gun, ads view',
              parts=[
                  P('startBullets', 'number', 'Start until shot', 'Shots before this one use the start scales.',
                    integer=True),
                  P('endBullets', 'number', 'End from shot', 'This shot and later ones use the end scales.',
                    integer=True),
                  P('hipGunStart', 'number', 'Hip gun: start', 'Gun kick scale at the hip, early shots.'),
                  P('hipGunEnd', 'number', 'Hip gun: end', 'Gun kick scale at the hip, late shots.'),
                  P('hipViewStart', 'number', 'Hip view: start', 'View kick scale at the hip, early shots.'),
                  P('hipViewEnd', 'number', 'Hip view: end', 'View kick scale at the hip, late shots.'),
                  P('adsGunStart', 'number', 'ADS gun: start', 'Gun kick scale in ADS, early shots.'),
                  P('adsGunEnd', 'number', 'ADS gun: end', 'Gun kick scale in ADS, late shots.'),
                  P('adsViewStart', 'number', 'ADS view: start', 'View kick scale in ADS, early shots.'),
                  P('adsViewEnd', 'number', 'ADS view: end', 'View kick scale in ADS, late shots.'),
              ]),
        ],
        'records': [
            {
                # Right after Fire time: the rows are the kick; Burst kick scale, below, scales them.
                'key': 'wtKick#', 'label': 'Kick', 'after': 'wtFireTimeMs',
                'description': 'The kick of each shot, a row per mode and starting shot. A shot uses its mode\'s row with '
                               'the highest From shot at or below it (a tie goes to the later row). With no row for a '
                               'mode, the game\'s own kick applies there.',
                'columns': [
                    C('ads', 'toggle', 'ADS', 'On: aiming down sights; off: at the hip.',
                      src='bo3_wop.h WopShotKick compares it with the 0/1 ADS flag'),
                    C('gun', 'toggle', 'Gun', 'On: the gun\'s kick; off: the view\'s.',
                      src='bo3_wop.h WopShotKick compares it with the 0/1 gun flag'),
                    C('bullet', 'number', 'From shot', 'The shot of the burst this row starts at (the first shot is 1).',
                      integer=True, src='bo3_wop.h %d; bo3_iw8kick.h: the burst\'s first shot is 1'),
                    C('dir', 'number', 'Direction (deg)', '0 kicks straight up, positive to the right, negative to the '
                      'left.', src='bo3_iw8kick.h: Dir 0 = straight up, positive Dir = right'),
                    C('dev', 'number', 'Spread (deg)', 'Each shot\'s direction varies by up to half this either way.',
                      src='bo3_wop.h WopShotKick: dir + (r - 0.5) * dev'),
                    C('sMin', 'number', 'Strength min', 'The weakest kick, in degrees per second.',
                      src='bo3_iw8kick.h: S = strength (deg/s)'),
                    C('sMax', 'number', 'Strength max', 'The strongest kick, in degrees per second; each shot is random '
                      'between the two.'),
                    # Hidden (HIDDEN has the proof): the row needs it, nothing reads it.
                    C('pitchScale', 'number', 'Pitch scale', 'Read but not used by the kick.', default=1, hidden=True),
                ],
                'combine': [
                    {'label': 'Applies to', 'columns': ['ads', 'gun'],
                     'description': 'Which kick this row drives: the view or the gun, at the hip or in ADS.',
                     'choices': [L(['0', '0'], 'Hip view'), L(['0', '1'], 'Hip gun'),
                                 L(['1', '0'], 'ADS view'), L(['1', '1'], 'ADS gun')]},
                ],
            },
        ],
    },
    {
        'title': 'Recoil recovery',
        'fields': [
            # bo3_additive.h: the view uses the hip or ADS spring (switch at half ADS); the gun lerps the two by ADS.
            F('wtSpringViewHip', 'text', 'View spring (hip)',
              'How the view comes back from its kick at the hip. Unset: the game\'s own recovery.',
              parts=spring_parts(False)),
            F('wtSpringViewAds', 'text', 'View spring (ADS)',
              'How the view comes back from its kick in ADS (from half way in). Unset: the game\'s own recovery.',
              parts=spring_parts(False)),
            F('wtSpringGunHip', 'text', 'Gun spring (hip)',
              'How the gun comes back from its kick at the hip; blends into the ADS spring as you aim. Unset: the '
              'game\'s own recovery.', parts=spring_parts(True)),
            F('wtSpringGunAds', 'text', 'Gun spring (ADS)',
              'How the gun comes back from its kick in ADS. Unset: the game\'s own recovery.',
              parts=spring_parts(True)),
            F('wtTilt', 'text', 'Gun roll with kick',
              'Turns and rolls the gun with its spring\'s kick, about a point ahead of it; blends from hip to ADS. '
              'Needs a gun spring. Unset: none.',
              src='docs 8 floats, default 0; bo3_additive.h GunHookWork: pitch * kick pitch, yaw * kick yaw, '
                  'roll = factor * kick yaw, pivot forward',
              parts=[
                  P('hipPitch', 'number', 'Hip: pitch', 'Extra pitch per degree of the gun\'s climb.'),
                  P('hipYaw', 'number', 'Hip: yaw', 'Extra yaw per degree of the gun\'s drift.'),
                  P('hipRoll', 'number', 'Hip: roll', 'Roll per degree of the gun\'s drift.'),
                  P('hipPivot', 'number', 'Hip: pivot forward', 'How far ahead of the gun it turns about.'),
                  P('adsPitch', 'number', 'ADS: pitch', 'Extra pitch per degree of the gun\'s climb.'),
                  P('adsYaw', 'number', 'ADS: yaw', 'Extra yaw per degree of the gun\'s drift.'),
                  P('adsRoll', 'number', 'ADS: roll', 'Roll per degree of the gun\'s drift.'),
                  P('adsPivot', 'number', 'ADS: pivot forward', 'How far ahead of the gun it turns about.'),
              ]),
        ],
    },
    {
        'title': 'Animation layers',
        'fields': [
            F('wtEmptyLastShot', 'choice', 'Empty layer comes on',
              'When the empty layer comes on after the last round. Unset: weapon_tech.cfg\'s default (automatic).',
              choices=[L('auto', 'Automatic'), L('hold', 'After the last-shot anim'),
                       L('iw', 'When the clip is empty (IW)')],
              src='docs empty_lastshot: auto decides from the anim names; hold; iw'),
        ],
        'records': [
            {
                'key': 'wtAdditiveSlot#', 'label': 'Layers',
                'description': 'Additive anims layered on the viewmodel, a row per purpose and side. A new or changed '
                               'anim needs a restart of the game.',
                'columns': [
                    C('kind', 'choice', 'Kind', 'What drives the layer: the empty clip, the rounds left, firing, or ADS up.',
                      choices=[L('empty', 'Empty'), L('bullet', 'Bullets'), L('recoil', 'Recoil'), L('ads', 'ADS up')],
                      src='bo3_slots.h ParseSlotAdditive'),
                    # bo3_slots.h kSlotDefs; idle_alt, gesture and reload_add are reserved (the line is ignored)
                    C('purpose', 'choice', 'Purpose',
                      'The slot it plays in. Idle and Recoil are the two older slots, which take any kind.',
                      prefix='slot:',
                      choices=[L('bullets', 'Bullets'), L('empty', 'Empty'), L('recoil_ads', 'Recoil, ADS'),
                               L('ads', 'ADS up'), L('idle', 'Idle slot'), L('recoil', 'Recoil slot'),
                               L('empty_left', 'Empty, left gun'), L('bullets_left', 'Bullets, left gun')],
                      src='docs purposes; bo3_slots.h kSlotDefs (live and legacy ones)'),
                    C('anim', 'anim', 'Anim', 'The additive xanim. A left-gun layer needs one made for the left gun\'s '
                      'bones.'),
                    C('weight', 'number', 'Weight', 'How strongly the layer plays.', default=1, optional=True,
                      src='bo3_slots.h: weight defaults to 1'),
                    C('magOrRate', 'number', 'Mag size / rate',
                      'Bullets: the magazine size the anim is made for (above 0). Recoil: its playback rate (1 when '
                      'unset).', optional=True, src='docs <mag | rate>; bo3_slots.h'),
                    C('side', 'choice', 'Side', 'Which gun of a dual-wield weapon it follows.', prefix='side:',
                      named=True, default='right', choices=[L('right', 'Right gun'), L('left', 'Left gun')],
                      src='docs side:<right|left>, default right, side:both refused'),
                ],
                'unique': ['purpose', 'side'],
                'checks': [
                    {'when': 'kind == "bullet" && !(magOrRate > 0)',
                     'message': 'A Bullets layer needs a mag size above 0.'},
                    {'when': 'side == "left" && purpose != "empty" && purpose != "bullets" && purpose != "empty_left" '
                             '&& purpose != "bullets_left"',
                     'message': 'Only the Empty and Bullets purposes have a left-gun layer.'},
                    {'when': 'purpose == "recoil_ads" && kind != "recoil"',
                     'message': 'Recoil, ADS takes a Recoil layer.'},
                    {'when': '(purpose == "empty_left" || (purpose == "empty" && side == "left")) && kind != "empty"',
                     'message': 'The left gun\'s Empty purpose takes an Empty layer.'},
                    {'when': '(purpose == "bullets_left" || (purpose == "bullets" && side == "left")) && kind != "bullet"',
                     'message': 'The left gun\'s Bullets purpose takes a Bullets layer.'},
                    {'when': '(purpose == "ads" && kind != "ads") || (kind == "ads" && purpose != "ads")',
                     'message': 'ADS up requires both Kind and Purpose set to ADS up.'},
                ],
            },
        ],
    },
    {
        'title': 'Inspect & reloads',
        'fields': [
            F('wtInspect', 'choice', 'Inspect',
              'This weapon can be inspected. Unset: on when an inspect length is set, else weapon_tech.cfg\'s [inspect] '
              'list decides.', choices=ON_OFF, src='wt_cfgv2.h inspect line: on unless set off'),
            F('wtInspectTime', 'number', 'Inspect length (s)',
              'Overrides how long the inspect lasts. Unset: the GDT\'s lowReadyLoopTime, else the anim\'s own length.',
              visibleWhen='wtInspect == "" || wtInspect', src='docs inspect seconds'),
            F('wtSegReloadEmpty', 'choice', 'Empty reload chambers',
              'Where a segmented (one round at a time) reload from empty chambers the round. Unset: weapon_tech.cfg\'s '
              '[segreload] list decides (none without one).',
              choices=[L('end', 'At the end (MW2019)'), L('start', 'At the start (MWII)'), L('off', 'Off'),
                       L('mw', 'At the end (mw)'), L('mw19', 'At the end (mw19)'), L('mw2019', 'At the end (mw2019)'),
                       L('mwii', 'At the start (mwii)'), L('mw2', 'At the start (mw2)'),
                       L('mw22', 'At the start (mw22)'), L('0', 'Off (0)')],
              src='docs segreload_empty values; bo3_segreload.h SrParseMode (aliases)'),
            F('wtRechamberBlend', 'choice', 'Blend hip / ADS rechamber',
              'Blends hip and ADS rechamber clips continuously by the ADS fraction. Unset: weapon_tech.cfg\'s '
              '[rechamber_blend] list decides.', choices=ON_OFF, src='docs rechamber_blend'),
            F('wtScriptedReloadFallback', 'choice', 'Scripted reload: missing count',
              'What happens when a reload count has no matching row: play the stock reload or clamp to the nearest '
              'count. Unset: stock.',
              choices=[L('stock', 'Stock reload'), L('clamp', 'Nearest count (clamp)')],
              src='docs scripted_reload_fallback stock|clamp'),
        ],
        'records': [
            {
                'key': 'wtScriptedReload#', 'label': 'Scripted & fast reloads', 'after': 'wtScriptedReloadFallback',
                'description': 'Count-based reloads (loaded / old) and standard-mag fast or ADS reloads (any, with '
                               'count 0). Fast clips only activate when the map enables scripted_reload_fast.',
                'columns': [
                    C('key', 'choice', 'Match',
                      'any: standard-mag reload (any count); loaded: rounds loaded; old: rounds left before reload.',
                      choices=[L('any', 'Any (standard mag)'), L('loaded', 'Rounds loaded'), L('old', 'Rounds left (old)')],
                      src='docs scripted_reload key'),
                    C('count', 'number', 'Count', 'Round count for loaded / old; 0 for any.', integer=True, min=0, max=1023,
                      src='bo3_screload.h count 0..1023; any,0,<xanim> skips count'),
                    C('anim', 'anim', 'Anim', 'The reload xanim (must be in the zone).'),
                    C('addMs', 'number', 'Add time (ms)',
                      'Milliseconds until ammo is added; leave blank to use reload_add notetrack or stock ratio.',
                      integer=True, optional=True, src='docs <add ms>'),
                    C('set', 'choice', 'Set',
                      'Which set this clip belongs to (fast sets require map-level scripted_reload_fast).',
                      prefix='set:', named=True, optional=True, default='hip',
                      choices=[L('hip', 'Hip'), L('ads', 'ADS'), L('fast', 'Fast (Speed Cola)'),
                               L('fast_ads', 'Fast ADS')],
                      src='docs set:<hip|ads|fast|fast_ads>'),
                    C('empty', 'choice', 'Empty only', 'Set to empty so this row only applies when the clip is at 0.',
                      optional=True, choices=[L('empty', 'Empty clip only')],
                      src='docs ,empty'),
                ],
            },
        ],
    },
    {
        'title': 'Offset patterns',
        'collapsedUnlessSet': True,
        'fields': [
            F('wtWopCurveHoldSlow', 'text', 'Curve: hold fire, slow',
              'How patterns on this curve fade in while the trigger is held. Unset: zeros.', parts=curve_parts()),
            F('wtWopCurveHoldFast', 'text', 'Curve: hold fire, fast',
              'How patterns on this curve fade in while the trigger is held. Unset: zeros.', parts=curve_parts()),
            F('wtWopCurveKick', 'text', 'Curve: kick',
              'A bump on every shot, scaled up by sustained fire. Unset: zeros.', parts=curve_parts()),
            F('wtWopCurveSnapDecay', 'text', 'Curve: snap decay',
              'A snap on every shot that decays, scaled up by sustained fire. Unset: zeros.', parts=curve_parts()),
            F('wtWopCurveAds', 'text', 'Curve: ADS in',
              'A settle as the weapon comes up to aim. Unset: zeros.', parts=curve_parts()),
            F('wtWopCurveAlwaysOn', 'text', 'Curve: always on',
              'Full strength at all times. Unset: zeros.', parts=curve_parts()),
            F('wtCameraFree', 'number', 'Free camera',
              '1: camera anims move only the camera and the gun stays put (IW8); 0: the gun turns with the camera '
              '(BO3); between blends. Unset: weapon_tech.cfg\'s camera_free (0).', min=0, max=1,
              src='docs camera_free <0..1>; bo3_additive.h:174-176 "Fractions blend", CamFree clamps: not a toggle'),
            F('wtCamShakeAngles', 'number', 'Shake scale: pitch and yaw',
              'Scales the view-angle patterns\' pitch and yaw. Unset or -1: the Recoil from weapon\'s, else '
              'weapon_tech.cfg\'s cam_shake (1).', src='docs cam_shake: unset = -1 falls back; global default 1,1,1,0'),
            F('wtCamShakeRoll', 'number', 'Shake scale: roll',
              'Scales the view-angle patterns\' roll. Unset or -1: the Recoil from weapon\'s, else weapon_tech.cfg\'s '
              'cam_shake (1).'),
            F('wtCamShakeOrigin', 'number', 'Shake scale: position',
              'Scales the view-position patterns. Unset or -1: the Recoil from weapon\'s, else weapon_tech.cfg\'s '
              'cam_shake (1).'),
            F('wtCamShakePitchUp', 'choice', 'Shake pitch only goes up',
              'On: the view patterns\' pitch only ever lifts the view. Unset: the Recoil from weapon\'s, else '
              'weapon_tech.cfg\'s cam_shake (off).', choices=ON_OFF, src='docs pitchUp; bo3_additive.h:172'),
        ],
        'records': [
            {
                # Right after the six curves the rows name; the camera rows below apply to all of them.
                'key': 'wtWop#', 'label': 'Patterns', 'after': 'wtWopCurveAlwaysOn',
                'description': 'IW8 offset patterns, a row each: a shape times a strength times its curve, added to the '
                               'view or the gun.',
                'columns': [
                    C('curve', 'choice', 'Curve', 'The curve that fades the pattern in and out.',
                      choices=[L(0, 'Hold fire, slow'), L(1, 'Hold fire, fast'), L(2, 'Kick'), L(3, 'Snap decay'),
                               L(4, 'ADS in'), L(5, 'Always on')],
                      src='docs curve 0-5; names: bo3_wop.h WopCurveId + header'),
                    C('pattern', 'choice', 'Shape', 'The pattern\'s shape over time.',
                      choices=[L(0, 'Steady'), L(1, 'Noisy sine'), L(2, 'Random spline'), L(3, 'Sine')],
                      src='docs pattern 0-3; bo3_wop.h WopPatternId (keyframe = shape 1,1,1: steady)'),
                    C('target', 'choice', 'Target', 'What the pattern moves.',
                      choices=[L(0, 'View position'), L(1, 'View angles'), L(2, 'Gun position'),
                               L(3, 'Gun angles')],
                      src='docs target 0-3; bo3_wop.h WopTarget'),
                    C('freq', 'number', 'Frequency',
                      'Seconds per radian of a sine, or per random spline; 0 holds the shape still.',
                      src='bo3_wop.h UpdateWop: sin(now / freq); spline period = now / freq'),
                    C('blendTime', 'number', 'Blend time (s)',
                      'Kick and snap-decay curves: how long each shot\'s bump lasts; 0 uses the curve\'s blend in.',
                      src='bo3_wop.h UpdateWop'),
                    C('mx', 'number', 'Strength x', 'Forward for a position, pitch (degrees) for angles.'),
                    C('my', 'number', 'Strength y', 'Left for a position, yaw (degrees) for angles.'),
                    C('mz', 'number', 'Strength z', 'Up for a position, roll (degrees) for angles.'),
                    C('hipScale', 'number', 'Hip scale', 'The strength at the hip, rising to full in ADS.',
                      src='bo3_wop.h UpdateWop: (1 - ads) * hipScale + ads'),
                    C('rotOffset', 'number', 'Pivot forward', 'Gun angles turn about a point this far ahead.',
                      src='bo3_wop.h header'),
                    C('faScale', 'number', 'Full-auto scale',
                      'Kick and snap-decay curves: the strength once full auto is reached.',
                      src='bo3_wop.h UpdateWop: s * (F * faScale + (1 - F))'),
                    C('faBullets', 'number', 'Full-auto shots', 'Shots of sustained fire to reach full auto.',
                      integer=True, src='bo3_wop.h %d; WopFullAutoFraction'),
                    C('faDecay', 'number', 'Full-auto decay', 'How long the full-auto build-up takes to fade between '
                      'bursts, as a multiple of itself.', src='bo3_wop.h WopFullAutoFraction'),
                    # text, not number: the docs allow "# label" after the last field (iw8_wop_cfg.py writes one, the
                    # parser stops at the number), and a number column would call every labelled row a problem.
                    C('kickIndex', 'text', 'Full-auto slot',
                      'Which of 8 shared full-auto build-ups (0 to 7) the pattern uses; -1 for none. A "# label" may '
                      'follow.', src='docs kickIndex <= 7, "a # label may follow"; bo3_wop.h fullAuto[8]'),
                ],
                'checks': [
                    {'when': 'kickIndex > 7', 'message': 'Full-auto slot is at most 7: weapon tech skips the row.'},
                ],
            },
        ],
    },
    {
        'title': 'More',
        'collapsedUnlessSet': True,
        'fields': [
            F('wtKickReturn', 'choice', 'Kick return',
              'This weapon\'s IW8 kick return: what you pull against the kick stays in your aim. Unset: on, when '
              'weapon_tech.cfg turns kick_return on in [features] (off by default).', choices=ON_OFF,
              src='docs wop_kickreturn per weapon: on, 0, 0; global wop_kickreturn default 0'),
            F('wtKickMaintain', 'number', 'Kick return: aim kept',
              'How much of the kick stays in your aim after it returns, 0 to 1. Unset: 0.', min=0, max=1,
              src='docs maintain 0..1; bo3_wop.h ParseWop refuses outside 0..1'),
            F('wtKickNoDampening', 'choice', 'Kick return: no input dampening',
              'On: your own aim movement while firing doesn\'t damp the return. Unset: off.', choices=ON_OFF,
              src='docs noDampening 0|1, default 0'),
            # Sway: bo3_sway.h header names every field; kCounts: 15, 15, 5, 16(+1), 3, 16, 7 fields, all required.
            F('wtSwayAdv', 'text', 'Sway: torso',
              'IW8 advanced sway, torso part: 15 values (torsoSmooth, fireTorsoSmooth, torsoViewSmoothMs, deadzone '
              'adjust, speed and max pitch / yaw, then mass, spring and damping pitch / yaw; masses above 0). Turns '
              'advanced sway on. Unset: off.'),
            F('wtSwayAdvGun', 'text', 'Sway: gun',
              'IW8 advanced sway, gun part: 15 values (gunViewSmoothMs, speed, offset, mass, spring and damping pitch / '
              'yaw, pivot forward / left / up, yawToRoll; masses above 0). Unset: off.'),
            F('wtSwayAdvFire', 'text', 'Sway: while firing', 'How sway changes while firing. Unset: 300,200,200,0.5,0.5.',
              src='docs sway_advfire default',
              parts=[
                  P('fireMs', 'number', 'Fire (ms)', 'How long firing counts as firing after a shot.'),
                  P('startMs', 'number', 'Blend in (ms)', 'Milliseconds to blend into the firing sway.'),
                  P('finishMs', 'number', 'Blend out (ms)', 'Milliseconds to blend back out.'),
                  P('dzScale', 'number', 'Deadzone scale', 'Scales the sway deadzone while firing.'),
                  P('toGun', 'number', 'Torso to gun', 'How much torso sway goes to the gun while firing.'),
              ]),
            F('wtSwayIdle1', 'text', 'Sway: idle 1',
              'IW8 advanced idle, first setting: 16 values (hip and ADS speed, hip pitch / yaw / roll / forward / '
              'rotation, the same in ADS, hip and ADS view pitch / yaw). Unset: off.'),
            F('wtSwayIdle2', 'text', 'Sway: idle 2', 'IW8 advanced idle, second setting: 16 values, as idle 1. Unset: off.'),
            F('wtSwayIdleMisc', 'text', 'Sway: idle crouch and prone', 'Scales the idle when crouched and prone. '
              'Unset: 1,1,0.', src='docs sway_idlemisc default 1,1,0; bo3_sway.h: gasp is logged only',
              parts=[
                  P('crouch', 'number', 'Crouch', 'Idle scale when crouched.'),
                  P('prone', 'number', 'Prone', 'Idle scale when prone.'),
                  P('gasp', 'number', 'Gasp (unused)', 'Read but not used: any number.'),
              ]),
            F('wtSwayStance', 'text', 'Sway: stance',
              '16 values: stand offset, rotation and pivot (forward / left / up each), crouch rotation and pivot, then '
              'the crouch rotation rate. Unset: off.'),
            F('wtSwayAdsBob', 'text', 'Sway: ADS bob', 'The gun\'s bob while aiming. Unset: off.',
              parts=[
                  P('pitch', 'number', 'Pitch', 'Bob pitch.'),
                  P('yaw', 'number', 'Yaw', 'Bob yaw.'),
                  P('tiltP', 'number', 'Tilt pitch', 'Tilt pitch.'),
                  P('tiltY', 'number', 'Tilt yaw', 'Tilt yaw.'),
                  P('tiltR', 'number', 'Tilt roll', 'Tilt roll.'),
                  P('tiltOffset', 'number', 'Tilt offset', 'Tilt offset.'),
                  P('crouch', 'number', 'Crouch', 'Bob scale when crouched.'),
              ]),
            F('wtSwayGraphDeadzone', 'text', 'Sway: deadzone graph',
              'x0,y0,x1,y1,... with 2 to 16 points: how the deadzone responds. Unset: linear.'),
            F('wtSwayGraphGun', 'text', 'Sway: gun graph',
              'x0,y0,x1,y1,... with 2 to 16 points: how the gun responds. Unset: linear.'),
            F('wtLocoWalkStrides', 'number', 'Walk: strides per loop',
              'Locks the walk anim to the view bob, this many strides per loop (4 for an MW2019 walk loop). Unset: the '
              'game\'s own walk.', integer=True, min=1, max=64, src='docs strides 1-64'),
            F('wtLocoWalkRate', 'number', 'Walk: rate', 'Scales the walk\'s phase; 1 keeps footsteps in step.',
              visibleWhen='wtLocoWalkStrides > 0', src='bo3_locomotion.h header; no default documented'),
            # Not inferable: any of the 8 juke anim slots can hold the jog (bo3_locomotion.h header), and its presence
            # is the jog's switch (wt_cfgv2.h: no jog line without it).
            F('wtLocoJogLeaf', 'number', 'Jog: anim slot',
              'The juke anim slot, 185 to 192 (185 is jukeLeftAnim), whose anim plays as a jog loop. Unset: no jog.',
              integer=True, min=185, max=192, src='docs leaf 185-192; bo3_locomotion.h: 185 = jukeLeftAnim'),
            F('wtLocoJogWeight', 'number', 'Jog: weight', 'How strongly the jog plays.', default=1, min=0, max=2,
              visibleWhen='wtLocoJogLeaf > 0', src='docs weight 0-2; default: wt_cfgv2.h fills 1'),
            F('wtLocoJogRate', 'number', 'Jog: rate', 'Scales the jog loop\'s speed.', default=1,
              visibleWhen='wtLocoJogLeaf > 0', src='wt_cfgv2.h fills 1; bo3_locomotion.h: rate > 0'),
            F('wtLocoJogStrides', 'number', 'Jog: strides per loop', 'Strides per jog loop.', default=4, integer=True,
              min=1, max=64, visibleWhen='wtLocoJogLeaf > 0', src='bo3_locomotion.h header: default 4; parser 1-64'),
            F('wtIdleActiveAnim', 'anim', 'Idle active: anim',
              'IW8\'s hip idle-active additive; * keeps the slot\'s own anim.'),
            # Not inferable: 194, 196 or a juke leaf, and refused when the root is taken (bo3_locomotion.h header).
            F('wtIdleActiveLeaf', 'choice', 'Idle active: slot',
              'The anim slot it plays in. Refused when this weapon\'s layers or jog use the same one.',
              default='194', choices=[L('194', 'Idle slot (194)'), L('196', 'Recoil slot (196)'), '185', '186', '187',
                                      '188', '189', '190', '191', '192'],
              visibleWhen='wtIdleActiveAnim != ""', src='docs leaf 194|196|185-192, (194); bo3_slots.h kSlotDefs'),
            F('wtIdleActiveWeight', 'number', 'Idle active: weight', 'How strongly it plays.', default=1, min=0, max=2,
              visibleWhen='wtIdleActiveAnim != ""', src='docs weight 0-2; default: wt_cfgv2.h fills 1'),
            F('wtIdleActiveRate', 'number', 'Idle active: rate', 'Scales its speed (above 0).',
              visibleWhen='wtIdleActiveAnim != ""', src='bo3_locomotion.h: rate > 0; no default documented'),
            F('wtAmmoHide', 'text', 'Ammo hide: joints',
              'joint1,joint2,... (up to 24): joint k hides while the clip holds fewer than k rounds.',
              src='docs up to 24 joints'),
            F('wtAmmoHideOrder', 'text', 'Ammo hide: spend order',
              'joint,joint,... first spent first. tools/ammohide_order.py writes it.'),
            F('wtAmmoHideSpend', 'text', 'Ammo hide: spend clips',
              'joint:clip,...: a joint hides at that clip or fewer. tools/ammohide_order.py writes it.'),
            F('wtAmmoHideReverse', 'text', 'Ammo hide: reverse order',
              'Any value reverses the built-in hide order, 0 and off included; clear it to stop. A last resort when '
              'neither written list fits.', src='docs ammohide_reverse=<weapon> has no value'),
            F('wtAmmoHideAuto', 'choice', 'Ammo hide: automatic',
              'Hides spent rounds for a weapon with a Bullets layer and no joints list. Unset: weapon_tech.cfg\'s '
              'ammohide_auto (on).', choices=ON_OFF, src='docs ammohide_auto default 1'),
            F('wtTakeJukes', 'choice', 'Layers: reclaim juke slots',
              'On: lets purpose-slot layers use the juke anim roots even when all four juke anims are named in the '
              'GDT. Unset: weapon_tech.cfg\'s [additives] take_jukes list decides.', choices=ON_OFF,
              src='docs slots_take_jukes'),
            # The old one-line-per-kind layers (additive=<w>,<kind>,<193|195>,...). Their keys are a permanent contract,
            # and Apex can't show three keys as a row of the Layers table, so they stay here, next to nothing else.
            F('wtAdditiveEmptyAnim', 'anim', 'Old empty layer: anim',
              'An Empty layer in the older form. Layers holds the same thing as a row (Idle or Recoil slot).'),
            layer_root('Empty', 'empty', '195'),
            F('wtAdditiveEmptyWeight', 'number', 'Old empty layer: weight', 'How strongly it plays.', default=1,
              visibleWhen='wtAdditiveEmptyAnim != ""', src='wt_cfgv2.h fills 1; bo3_additive.h weight = 1'),
            F('wtAdditiveRecoilAnim', 'anim', 'Old recoil layer: anim',
              'A Recoil layer in the older form. Layers holds the same thing as a row (Idle or Recoil slot).'),
            layer_root('Recoil', 'recoil', '195'),
            F('wtAdditiveRecoilWeight', 'number', 'Old recoil layer: weight', 'How strongly it plays.', default=1,
              visibleWhen='wtAdditiveRecoilAnim != ""', src='wt_cfgv2.h fills 1'),
            F('wtAdditiveRecoilRate', 'number', 'Old recoil layer: rate',
              'Playback speed: 1 is the anim\'s own 30 fps, 0 holds its first frame.', default=1,
              visibleWhen='wtAdditiveRecoilAnim != ""', src='bo3_additive.h AdditiveConfig::rate comment'),
            F('wtAdditiveBulletAnim', 'anim', 'Old bullets layer: anim',
              'A Bullets layer in the older form. Layers holds the same thing as a row (Idle or Recoil slot).'),
            layer_root('Bullet', 'bullets', '193'),
            F('wtAdditiveBulletWeight', 'number', 'Old bullets layer: weight', 'How strongly it plays.', default=1,
              visibleWhen='wtAdditiveBulletAnim != ""', src='wt_cfgv2.h fills 1'),
            F('wtAdditiveBulletMag', 'number', 'Old bullets layer: mag size',
              'The magazine size the anim is made for (above 0; the layer is refused without it).', integer=True,
              visibleWhen='wtAdditiveBulletAnim != ""', src='docs: a bullet line needs a mag size above 0'),
            F('wtMwSprint', 'text', 'MW additive sprint',
              'in,loop,out[,weight][,rechamber]: three additive sprint xanims over idle (tools/gen_mw_layers.py). '
              'Unset: stock sprint.', src='docs mw_sprint'),
            F('wtMwSprintRechamber', 'text', 'MW sprint: keep over rechamber',
              '1 (or 0 to override an alias), optionally followed by adsStart,adsEnd (default 0,1). Opt-in per gun.',
              src='docs mw_sprint_rechamber'),
            F('wtMwPoseLeft', 'text', 'MW hand pose: left',
              'xanim[,weight]: 2-frame additive support-hand pose driven by fingers_* notetracks.',
              src='docs mw_pose'),
            F('wtMwPoseRight', 'text', 'MW hand pose: right',
              'xanim[,weight]: 2-frame additive firing-hand pose driven by fingers_* notetracks.',
              src='docs mw_pose'),
            F('wtSprintLayer', 'text', 'Baked-sprint rechamber layer',
              'xanim[,weight[,adsStart,adsEnd]]: sprint-pose additive over rechamber for ports with baked sprints '
              '(tools/gen_sprint_additive.py).', src='docs sprint_layer'),
            F('wtGestureOffhand', 'text', 'Offhand grenade gesture',
              'pull=<xanim>,cook=<xanim>,throw=<xanim>[,cancel=<xanim>][,model=<xmodel>][,tag=<tag>][,release=<0..1>]: '
              'plays this offhand weapon as a left-hand MW grenade gesture.', src='docs gesture_offhand'),
            F('wtGestureSlide', 'text', 'Slide gesture (canonical)',
              'in=<xanim>,loop=<xanim>[,out=<xanim>][,blend=<s>]: MW slide gesture via the gesture system (needs '
              'slide and gestures enabled).', src='docs gesture_slide'),
            F('wtSlideGestureAnims', 'text', 'Slide gesture (legacy juke slots)',
              'in,loop,out: legacy juke-slot slide gesture xanims (prefer Slide gesture above for new ports).',
              src='docs slide_gesture_anims'),
            F('wtDtpAnims', 'text', 'Dive to prone anims',
              'in,loop,out: this gun\'s dive to prone xanims (needs dtp enabled in the cfg). Unset: its swimDive*, leap or '
              'slide anims.', src='docs dtp_anims'),
            F('wtIk', 'choice', 'Hand IK',
              'Keeps the hands on the gun with IK during non-rigid additive layers. Unset: on when another hand IK '
              'setting is set, else weapon_tech.cfg\'s [ik] list decides.', choices=ON_OFF,
              src='wt_cfgv2.h ik line: on unless set off'),
            F('wtIkHands', 'choice', 'Hand IK: hands', 'Which hands IK moves. Unset: both.',
              choices=[L('l', 'Left'), L('r', 'Right'), L('lr', 'Both')],
              visibleWhen='wtIk == "" || wtIk', src='docs l|r|lr; wt_cfgv2.h fills lr'),
            F('wtIkNotelessWeight', 'number', 'Hand IK: weight without notetracks',
              'The IK weight for anims without ik_in / ik_out notetracks, 0 to 1. Unset: 1.', min=0, max=1,
              visibleWhen='wtIk == "" || wtIk', src='bo3_ik.h header: noteless weight 0..1; wt_cfgv2.h fills 1'),
            F('wtIkOrient', 'choice', 'Hand IK: orient hands', 'Also turns the hands to the gun. Unset: on.',
              choices=ON_OFF, visibleWhen='wtIk == "" || wtIk', src='docs orient; wt_cfgv2.h fills on'),
            F('wtIkTagLeft', 'text', 'Hand IK: left target tag',
              'Overrides tag_ik_loc_le for the left hand (e.g. tag_ik_loc_le_foregrip). Unset: tag_ik_loc_le.',
              visibleWhen='wtIk == "" || wtIk', src='docs ik_tag'),
            F('wtIkTagRight', 'text', 'Hand IK: right target tag',
              'Overrides tag_ik_loc_ri for the right hand. Unset: tag_ik_loc_ri.',
              visibleWhen='wtIk == "" || wtIk', src='docs ik_tag'),
            F('wtIkOffsetLeft', 'text', 'Hand IK: left fixed offset',
              'x,y,z[,qx,qy,qz,qw]: fixed wrist-to-locator offset in locator space (skips live calibration). Unset: '
              'calibrate live.', visibleWhen='wtIk == "" || wtIk', src='docs ik_offset'),
            F('wtIkOffsetRight', 'text', 'Hand IK: right fixed offset',
              'x,y,z[,qx,qy,qz,qw]: fixed wrist-to-locator offset in locator space (skips live calibration). Unset: '
              'calibrate live.', visibleWhen='wtIk == "" || wtIk', src='docs ik_offset'),
        ],
        'records': [
            {
                # Approximate: the game finds the source as the first token that isn't a state, so states and actions
                # may also be joined by commas. Three positional columns read a +-joined rule exactly; a comma-joined
                # one shows its words in the wrong columns plus "extra fields" (kept byte for byte, valid in game).
                'key': 'wtInterrupt#', 'label': 'Interrupt rules',
                'description': 'Which of this weapon\'s states its actions may cut short, and from when. Join several '
                               'states or actions with +. A later rule for the same state replaces an earlier one.',
                'columns': [
                    C('states', 'text', 'States',
                      'raise first_raise quick_raise empty_raise raises reload reload_empty reload_start reload_loop '
                      'reload_end reloads rechamber sprint_out all, joined by +.', src='docs / bo3_interrupt.h'),
                    C('source', 'text', 'From',
                      'notetrack, interruptible, state_timer_end, fingers, statetimer, a fraction (0.85 or 85%) or ms '
                      '(850 or 850ms), joined by |: the first that resolves wins.', src='docs'),
                    C('actions', 'text', 'Actions',
                      'fire ads sprint melee reload switch all none, joined by +. Unset: the state\'s own.',
                      optional=True, src='docs'),
                ],
            },
        ],
    },
]


# ---- reading the sources --------------------------------------------------------------------------------------------
def fail(msg):
    raise SystemExit('gen_apex_manifest: ' + msg)


def block(text, start):
    i = text.find(start)
    if i < 0:
        fail(f'{start!r} not found in wt_cfgv2.h')
    j = text.find('};', i)
    return text[i:j]


def read_header(src):
    path = os.path.join(src, 'wt_cfgv2.h')
    with open(path, encoding='utf-8') as f:
        text = f.read()
    tails = {}
    for m in re.finditer(r'\{"(wt\w+#?)",\s*"(\w+)",\s*"([^"]*)",\s*(WG_\w+),\s*(?:NULL|"\w+")\}',
                         block(text, 'kWtcTails[] = {')):
        tails[m.group(1)] = {'cfgkey': m.group(2), 'pre': m.group(3), 'group': m.group(4)}
    if not tails:
        fail('no kWtcTails entries read')
    comp = re.findall(r'"(wt\w+)"', block(text, 'kWtcComposite[CF_COUNT] = {'))
    enum = re.search(r'enum\s*\{([^}]*CF_COUNT[^}]*)\}', text)
    names = [n.strip() for n in enum.group(1).split(',') if n.strip()] if enum else []
    if not names or names[-1] != 'CF_COUNT' or len(names) - 1 != len(comp):
        fail(f'kWtcComposite has {len(comp)} keys but the CF_ enum {len(names) - 1}: read them again')
    lists = re.findall(r'\{"(\w+)",\s*"(\w+)",\s*"(\w+)",\s*(WTC_\w+),\s*(?:NULL|"\w+"),\s*"(\w+)"\}',
                       block(text, 'kWtcLists[] = {'))
    return tails, comp, lists


def read_version(src):
    with open(os.path.join(src, 'wt_version.h'), encoding='utf-8') as f:
        m = re.search(r'#define\s+WT_VERSION_STRING\s+"([^"]+)"', f.read())
    if not m:
        fail('WT_VERSION_STRING not found in wt_version.h')
    return m.group(1)


def camel_words(s):
    return re.findall(r'[A-Z][a-z0-9]*|^[a-z]+', s)


def table_rows(text, heading):
    i = text.find(heading)
    if i < 0:
        fail(f'{heading!r} not found in CONFIG_REFERENCE.md')
    rows = []
    for line in text[i:].splitlines()[1:]:
        if line.startswith('#'):
            break
        if line.startswith('|') and not line.startswith('|---'):
            rows.append([c.strip() for c in line.strip().strip('|').split(' | ')])
    return rows[1:]  # without the header row


def read_docs(docs, code_keys):
    """{key: becomes} from the [weapon:<name>] table, numbered keys as 'wtKick#' with their documented last row, the
    [features] names, and {cfgkey: format} for the per-weapon cfg lines (the first row whose format starts with the
    weapon)."""
    with open(os.path.join(docs, 'CONFIG_REFERENCE.md'), encoding='utf-8') as f:
        text = f.read()
    keys, maxima, unresolved = {}, {}, []
    for row in table_rows(text, '### `[weapon:<name>]`'):
        becomes = row[1].replace('`', '').replace('\\|', '|') if len(row) > 1 else ''
        tokens = re.findall(r'`([^`]+)`', row[0])
        base = None
        numbered = {}
        for tok in tokens:
            for t in (''.join(p) for p in itertools.product(*[
                    part.split(',') for part in re.split(r'[{}]', tok)])):
                m = re.fullmatch(r'(wt[A-Za-z]+?)(\d+)', t)
                if m and m.group(1) + '#' in code_keys:
                    numbered.setdefault(m.group(1) + '#', []).append(int(m.group(2)))
                    continue
                if t.startswith('wt'):
                    base = t
                    keys[t] = becomes
                    continue
                # a short form (`ViewAds`, `Leaf`): the base key with its last word(s) swapped for it
                words = camel_words(base or '')
                cands = [''.join(words[:len(words) - k]) + t for k in range(len(words))]
                hit = next((c for c in cands if c in code_keys), None)
                if hit:
                    keys[hit] = becomes
                else:
                    unresolved.append(f'{t} (after {base})')
        for k, nums in numbered.items():
            keys[k] = becomes
            if '...' in row[0] and len(nums) > 1:
                maxima[k] = max(nums)
    features = [re.sub(r'`', '', r[0]) for r in table_rows(text, '### `[features]`')]
    formats = {}
    for line in text.splitlines():
        m = re.match(r'\|\s*`(\w+)=`[^|]*\|\s*(.+?)\s*\|', line.replace('\\|', '\x00'))
        if not m:
            continue
        fmt = m.group(2).replace('\x00', '|').replace('`', '')
        if re.match(r'<(weapon|w)>,', fmt) and m.group(1) not in formats:
            formats[m.group(1)] = fmt
    return keys, maxima, features, unresolved, formats


def doc_fields(fmt, pre):
    """The fields of a documented per-weapon format after the weapon and the tail's fixed prefix: a name, or None for
    each of an 'N floats'. None when the format isn't a fixed list (brackets, alternatives)."""
    fmt = re.sub(r'\([^)]*\)', '', fmt)
    toks = [t.strip() for t in fmt.split(',')][1:]  # without <weapon>
    toks = toks[len([p for p in pre.split(',') if p]):]
    out = []
    for t in toks:
        m = re.fullmatch(r'(\d+) floats', t)
        if m:
            out += [None] * int(m.group(1))
        elif re.fullmatch(r'[A-Za-z]\w*', t):
            out.append(t)
        else:
            return None
    return out


# ---- the guard and the manifest -------------------------------------------------------------------------------------
def manifest_keys():
    """{key: (section, item, 'field' | 'record')} in the form's order, which Apex exports in: each section's fields,
    each followed by the tables placed after it ('after'), then its other tables."""
    out = {}
    for s in SECTIONS:
        records = s.get('records', [])
        fields = [f['key'] for f in s.get('fields', [])]
        for f in s.get('fields', []):
            out[f['key']] = (s, f, 'field')
            for r in records:
                if r.get('after') == f['key']:
                    out[r['key']] = (s, r, 'record')
        for r in records:
            if r.get('after') not in fields:
                out[r['key']] = (s, r, 'record')
    return out


def member_uses(src, member):
    """[(file:line, parsed)] for every x.member / x->member in src/ (comments stripped); parsed: it is a sscanf
    target (&x.member), not a read."""
    uses = []
    for dirpath, _, files in os.walk(src):
        for name in sorted(files):
            if not name.endswith(('.h', '.cpp', '.c')):
                continue
            path = os.path.join(dirpath, name)
            with open(path, encoding='utf-8', errors='replace') as f:
                for n, line in enumerate(f, 1):
                    code = line.split('//', 1)[0]
                    for m in re.finditer(r'(&\s*)?\w+(?:\[[^\]]*\])?(?:\.|->)' + re.escape(member) + r'\b', code):
                        uses.append((f'{os.path.relpath(path, src)}:{n}', bool(m.group(1))))
    return uses


def guard(tails, comp, doc_keys, maxima, features, unresolved, formats, src):
    errors = []
    code = set(tails) | set(comp)
    table = code | set(doc_keys)
    have = manifest_keys()
    order = list(have)
    for k in sorted(table):
        if k not in have and k not in EXCLUDED:
            errors.append(f'{k} is in the key table but neither in the manifest data nor in EXCLUDED')
    for k in sorted(have):
        if k not in table and k not in PENDING:
            errors.append(f'{k} is in the manifest data but not in the key table (wt_cfgv2.h / the docs table)')
        if k in EXCLUDED:
            errors.append(f'{k} is both in the manifest data and in EXCLUDED')
    for k in sorted(EXCLUDED):
        if k not in table:
            errors.append(f'EXCLUDED lists {k}, which the key table no longer has')
    for k in sorted(set(doc_keys) - code):
        errors.append(f'the docs table has {k}, which wt_cfgv2.h doesn\'t read (it would log "unknown key")')
    for k in sorted(code - set(doc_keys)):
        errors.append(f'wt_cfgv2.h reads {k}, which the docs [weapon:<name>] table doesn\'t list')
    for u in unresolved:
        errors.append(f'the docs table\'s short form {u} names no key wt_cfgv2.h reads')
    for k, (s, item, what) in have.items():
        if (what == 'record') != k.endswith('#'):
            errors.append(f'{k}: a numbered key must be a record list and a record list a numbered key')
        gate = GROUP_GATE[tails[k]['group']] if k in tails else None
        if gate and gate in have and order.index(gate) > order.index(k):
            errors.append(f'{k} comes before {gate}, which switches it off: wt_cfgv2.h only drops keys after the switch')
    # Values in parts and fixed-format tables cover their cfg line field for field.
    covered = []
    for k, (s, item, what) in have.items():
        parts = item.get('parts') if what == 'field' else (item['columns'] if k in ('wtKick#', 'wtWop#') else None)
        if parts is None:
            continue
        if what == 'field' and item['kind'] != 'text':
            errors.append(f'{k}: parts need a text field')
        t = tails.get(k)
        fmt = formats.get(t['cfgkey']) if t else None
        want = doc_fields(fmt, t['pre']) if fmt else None
        if want is None:
            errors.append(f'{k}: no fixed documented format for {t["cfgkey"] if t else "it"} to check its parts against')
            continue
        names = [p['name'] for p in parts]
        if len(names) != len(want):
            errors.append(f'{k}: {len(names)} parts, but {t["cfgkey"]}= has {len(want)} fields after the weapon'
                          f'{" and " + t["pre"] if t["pre"] else ""} ({fmt})')
        for i, (n, w) in enumerate(zip(names, want)):
            if w is not None and n != w:
                errors.append(f'{k}: part {i + 1} is {n}, the docs call field {i + 1} of {t["cfgkey"]}= {w}')
        for p in parts:
            if what == 'field' and 'default' in p:
                errors.append(f'{k}: part {p["name"]} has a default, but {t["cfgkey"]}= needs every field')
        covered.append(f'{k} -> {t["cfgkey"]}={"<w>," + t["pre"] if t["pre"] else "<w>,"}'
                       f'{",".join(names)}')
    for s in SECTIONS:
        for f in s.get('fields', []):
            if f.get('feature') and f['feature'] not in features:
                errors.append(f'{f["key"]} names [features] {f["feature"]}, which the docs [features] table lacks')
    # A table sits after a field of its own section, or Apex notes it and puts it last.
    for s in SECTIONS:
        fields = [f['key'] for f in s.get('fields', [])]
        for r in s.get('records', []):
            if 'after' in r and r['after'] not in fields:
                errors.append(f'{r["key"]}: after names {r["after"]}, which is not a field of {s["title"]}')
    # Hidden columns: listed in HIDDEN with their proof, the same default, not combined, and still unread in src/.
    hidden = set()
    for k, (s, item, what) in have.items():
        if what != 'record':
            continue
        combined = {c for g in item.get('combine', []) for c in g['columns']}
        for c in item['columns']:
            if not c.get('hidden'):
                continue
            hidden.add((k, c['name']))
            h = HIDDEN.get((k, c['name']))
            if h is None:
                errors.append(f'{k}: column {c["name"]} is hidden but not in HIDDEN (a hidden column needs its proof)')
                continue
            if c.get('default') != h['default']:
                errors.append(f'{k}: hidden column {c["name"]} has default {c.get("default")!r}, HIDDEN says '
                              f'{h["default"]!r} (the value that changes nothing)')
            if c['name'] in combined:
                errors.append(f'{k}: hidden column {c["name"]} is in a combine (Apex would leave the group out)')
            uses = member_uses(src, h['member'])
            reads = [w for w, parsed in uses if not parsed]
            if reads:
                errors.append(f'{k}: hidden column {c["name"]} is read ({h["member"]} at {", ".join(reads)}): show it')
            if not any(parsed for _, parsed in uses):
                errors.append(f'{k}: no sscanf into {h["member"]} found in src/: check HIDDEN against the parser')
    for k, c in sorted(set(HIDDEN) - hidden):
        errors.append(f'HIDDEN lists {k} {c}, which the data does not hide')
    for k in PENDING:
        if k in code:
            print(f'gen_apex_manifest: note: {k} is in wt_cfgv2.h now; take it out of PENDING')
    return errors, covered


def build(version, maxima):
    sections = []
    for s in SECTIONS:
        out = {'title': s['title']}
        for k in ('collapsedUnlessSet', 'notice', 'visibleWhen'):
            if k in s:
                out[k] = s[k]
        if s.get('fields'):
            out['fields'] = [{k: v for k, v in f.items() if k != 'feature'} for f in s['fields']]
        if s.get('records'):
            out['records'] = []
            for r in s['records']:
                if r['key'] in maxima:
                    r = {'key': r['key'], 'label': r['label'], 'max': maxima[r['key']],
                         **{k: v for k, v in r.items() if k not in ('key', 'label')}}
                out['records'].append(r)
        sections.append(out)
    manifest = {
        'apexSchema': 1,
        'id': 'weapon-tech',
        'version': version,
        'targets': ['weapon'],
        'enabledBy': 'wtEnabled',
        'title': 'Weapon tech',
        'offNotice': 'Weapon tech is off for this weapon.',
    }
    if INTERIM_NOTICE:
        manifest['notice'] = INTERIM_NOTICE
        manifest['consumer'] = CONSUMER
    manifest['export'] = EXPORT
    manifest['simulator'] = {
        'module': 'weapon_tech_sim.dll',
        'kind': 'weapon-recoil',
        'bindings': {'fireIntervalMs': 'wtFireTimeMs'},
    }
    manifest['sections'] = sections
    return manifest


HEADER = """// GENERATED by tools/gen_apex_manifest.py from src/wt_cfgv2.h, src/wt_version.h and docs/CONFIG_REFERENCE.md.
// Don't edit: change the key table or the generator's data and run it again (package.ps1 checks this file is current).
//
// weapon-tech's extension for Apex: the [weapon:<name>] wt* keys as fields and tables, kept in <gdt>.gdtx beside each
// GDT. Install: copy this folder to %AppData%\\Apex\\extensions\\weapon-tech\\ (docs/APEX_EXTENSION.md).
//
// Keys: {nkeys} in the key table ({ntails} tails, {ncomp} composites); {nman} in this manifest, {npending} of them
// proposed; {nexcl} excluded.{pending}
// Values in parts and tables, checked field for field against the documented cfg lines:
{covered}
// Hidden columns (no cell; a new row gets the default, a stored or pasted value is kept as written), with the proof:
{hidden}
//
// What this format can't say, so it isn't here or is approximate:
// - The old additive keys (wtAdditiveEmpty/Recoil/Bullet*) can't show as rows of the Layers table (three keys, one
//   row): they sit in More, labelled as the older form of a row.
// - Parts can't be hidden, so the two read-but-unused parts show, labelled so: the curves' "ADS end (unused)" (adsEnd,
//   bo3_wop.h:161-162 parses it, nothing reads it) and "Gasp (unused)" of the idle crouch and prone value.
// - wtWop#'s last field allows a trailing "# label" (iw8_wop_cfg.py writes one): it is a text column, so labelled rows
//   read as written and only unlabelled ones get the "at most 7" check.
// - wtInterrupt#: the game finds the source as the first token that isn't a state name, so states and actions may be
//   joined by commas as well as +. The table reads a +-joined rule; a comma-joined one shows extra fields (kept as
//   written, valid in game).
// - wtAmmoHideReverse is a presence switch (ammohide_reverse=<weapon> takes no value): any value turns it on.
// - Composite keys whose presence alone writes a cfg line (wtFireTimeMs, the kick return, cam_shake, IK and inspect
//   keys, wtAmmoHideAuto, the sway blocks) have no "default": a build tool falls back to the manifest default, and
//   writing one would change the cfg. Their unset behaviour is in the description.
// - The group switches (wtRecoil, wtSway, wtLoco, wtInterrupt) show only while off, and come first: wt_cfgv2.h drops
//   only the keys that follow them in a [weapon:] section.
// - The [features] switches and guns lists are cfg-wide, not per weapon. slots_take_jukes (the [additives]
//   take_jukes list) has no wt* key, so no field. Any per-weapon cfg key also works in a [weapon:] section with the
//   weapon left out (wop = ..., ik_alias = ...); only the wt* keys are fields.
"""


def fmt_json(v, indent, width=120):
    """Compact where it fits in the width, else one member per line."""
    one = json.dumps(v, ensure_ascii=False)
    pad = ' ' * indent
    if len(pad) + len(one) <= width or not isinstance(v, (dict, list)) or not v:
        return one
    inner = ' ' * (indent + 2)
    if isinstance(v, list):
        return '[\n' + ',\n'.join(inner + fmt_json(x, indent + 2, width) for x in v) + '\n' + pad + ']'
    return '{\n' + ',\n'.join(f'{inner}{json.dumps(k)}: {fmt_json(x, indent + 2 + len(json.dumps(k)) + 2, width).lstrip()}'
                             if not isinstance(x, (dict, list)) else
                             f'{inner}{json.dumps(k)}: {fmt_json(x, indent + 2, width)}'
                             for k, x in v.items()) + '\n' + pad + '}'


def render(manifest, tails, comp, doc_keys, covered):
    table = set(tails) | set(comp) | set(doc_keys)
    have = manifest_keys()
    pending = ''.join(f'\n// Proposed: {k}: {why}.' for k, why in PENDING.items() if k in have)
    head = HEADER.format(nkeys=len(table), ntails=len(tails), ncomp=len(comp), nman=len(have),
                         npending=sum(k in have for k in PENDING), nexcl=len(EXCLUDED), pending=pending,
                         covered='\n'.join('//   ' + c for c in covered),
                         hidden='\n'.join(f'//   {k} {c} = {h["default"]}: {h["proof"]}.'
                                         for (k, c), h in HIDDEN.items()))
    return head + fmt_json(manifest, 0) + '\n'


def shown(path):
    try:
        return os.path.relpath(path, ROOT)
    except ValueError:  # another drive
        return path


def counts(manifest):
    """Sections; rows of the unfolded sections that have no rule (always shown while weapon tech is on); tables."""
    secs = manifest['sections']
    rows = tables = 0
    for s in secs:
        tables += len(s.get('records', []))
        if s.get('collapsedUnlessSet'):
            continue
        rows += sum(1 for f in s.get('fields', []) if not f.get('visibleWhen'))
        rows += len(s.get('records', []))
    return len(secs), rows, tables


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--check', action='store_true', help='write nothing; fail if the file is stale')
    ap.add_argument('--src', default=os.path.join(ROOT, 'src'))
    ap.add_argument('--docs', default=os.path.join(ROOT, 'docs'))
    ap.add_argument('--out', default=OUT)
    a = ap.parse_args()

    tails, comp, lists = read_header(a.src)
    code = set(tails) | set(comp)
    doc_keys, maxima, features, unresolved, formats = read_docs(a.docs, code)
    errors, covered = guard(tails, comp, doc_keys, maxima, features, unresolved, formats, a.src)
    if errors:
        print('gen_apex_manifest: the manifest and the key table disagree:', file=sys.stderr)
        for e in errors:
            print('  ' + e, file=sys.stderr)
        sys.exit(1)
    manifest = build(read_version(a.src), maxima)
    text = render(manifest, tails, comp, doc_keys, covered)
    json.loads(re.sub(r'^\s*//.*$', '', text, flags=re.M))  # what Apex reads, minus the comments, is JSON

    have = manifest_keys()
    table = code | set(doc_keys)
    nsec, nrows, ntables = counts(manifest)
    print(f'gen_apex_manifest: key table {len(table)} ({len(tails)} tails, {len(comp)} composites; docs table '
          f'{len(doc_keys)}), manifest {len(have)} ({sum(1 for v in have.values() if v[2] == "record")} record lists, '
          f'{len(set(have) & set(PENDING))} proposed: {", ".join(sorted(set(have) & set(PENDING)))}), excluded '
          f'{len(EXCLUDED)}; {nsec} sections, {nrows} rows always shown, {ntables} tables, {len(covered)} values '
          f'in parts or fixed tables checked against their cfg lines; guns lists in kWtcLists (cfg-wide, no wt* key): '
          f'{", ".join(f"[{s}] {k}" for s, k, *_ in lists)}')
    old = None
    if os.path.exists(a.out):
        with open(a.out, encoding='utf-8', newline='') as f:
            old = f.read().replace('\r\n', '\n')  # a checkout may have made it CRLF (core.autocrlf)
    if a.check:
        if old != text:
            print(f'gen_apex_manifest: {shown(a.out)} is stale: run python tools/gen_apex_manifest.py',
                  file=sys.stderr)
            sys.exit(1)
        print(f'gen_apex_manifest: {shown(a.out)} is current')
        return
    if old == text:
        print(f'gen_apex_manifest: {shown(a.out)} unchanged')
        return
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print(f'gen_apex_manifest: wrote {shown(a.out)}')


if __name__ == '__main__':
    main()
