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
  docs/CONFIG_REFERENCE.md  the [weapon:<name>] table (keys, row counts, the cfg line each becomes) and the
                            [features] table (the gates named in tooltips)

What each key looks like in Apex (kind, label, range, default, choices) is the data below: the header has no types.
Every constraint there says where it comes from (docs = CONFIG_REFERENCE.md, else the source file). Where neither
says, the field is left unbounded or without a default; nothing is guessed.

Defaults. Apex never writes a default, but a build tool reading a .gdtx falls back to it ("else the manifest
default"), so a default is given only where writing the key with that value configures weapon_tech.dll exactly as
leaving it out does. That rules out every key whose presence alone emits a cfg line (wtFireTimeMs creates a WOP entry,
wtIk = 0 writes an ik= line that installs the IK hooks and overrides the [ik] guns list, wtSwayAdvFire installs the
sway hooks, ...): their documented "unset" behaviour is in the description instead.

The coverage guard (run on every call, --check included) fails when:
  - a wt* key of kWtcTails, kWtcComposite or the docs table has neither data below nor an entry in EXCLUDED;
  - the data (so the manifest) has a key that isn't in the key table (PENDING lists keys proposed but not adopted);
  - the docs table and the header disagree on the key set, or a tail key sits in a section its group doesn't gate.
"""
import argparse
import itertools
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'kit', 'apex', 'extension.json')

# Keys in the table that the manifest leaves out on purpose, with the reason. Empty: every key is in the manifest.
EXCLUDED = {}

# Keys the manifest has that weapon-tech's key table doesn't have yet, with what adopts them.
PENDING = {
    'wtEnabled': 'tools/wtenabled.patch (not applied): wt_cfgv2.h consumes it and drops a [weapon:] section set off',
}

# The section a tail group is switched off by (wt_cfgv2.h: WG_* -> the mode key).
GROUP_GATE = {'WG_NONE': None, 'WG_RECOIL': 'wtRecoil', 'WG_SWAY': 'wtSway', 'WG_LOCO': 'wtLoco', 'WG_INTR': 'wtInterrupt'}

ON_OFF = ['on', 'off']


def F(key, kind, label, desc, **kw):
    """A flat field. kw: default, min, max, step, integer, choices, visibleWhen, src (where the constraints come from;
    kept out of the manifest)."""
    d = {'key': key, 'kind': kind, 'label': label}
    d.update({k: v for k, v in kw.items() if k != 'src'})
    d['description'] = desc
    return d


def C(name, kind, label, desc, **kw):
    """A record column."""
    d = {'name': name, 'kind': kind, 'label': label}
    d.update({k: v for k, v in kw.items() if k != 'src'})
    d['description'] = desc
    return d


# ---- the manifest's sections ------------------------------------------------------------------------------------------
# feature: the [features] switch that gates the section (named in each tooltip; checked against the docs table).
SECTIONS = [
    {
        'title': 'Weapon tech',
        'fields': [
            F('wtEnabled', 'toggle', 'Enabled',
              'Turns weapon-tech on for this weapon and the weapons derived from it. Off hides its settings and keeps '
              'their values, and the GDT compiler writes no [weapon:] section for it.', default=0),
            F('wtSource', 'text', 'Copies from',
              'Another weapon (variant name) this one starts from: its kick block is copied first and this weapon\'s '
              'own values go on top. Locomotion, sway, IK, segmented reload, inspect and interrupts treat it as an '
              'alias too.', src='docs wop_alias'),
            F('wtRecoil', 'toggle', 'Kick and offsets',
              'Off leaves this weapon\'s kick, spring, tilt, curve and offset-pattern keys out of the cfg.', default=1,
              src='docs: "wtRecoil ... = off: that group\'s keys are left out"; present and on = absent'),
            F('wtSway', 'toggle', 'Sway', 'Off leaves this weapon\'s sway keys out of the cfg.', default=1),
            F('wtLoco', 'toggle', 'Locomotion', 'Off leaves this weapon\'s walk, jog and idle-active keys out of the cfg.',
              default=1),
            F('wtInterrupt', 'toggle', 'Interrupts', 'Off leaves this weapon\'s interrupt rules out of the cfg.', default=1),
        ],
    },
    {
        'title': 'Recoil & Kick',
        'visibleWhen': 'wtRecoil',
        'feature': 'kick',
        'fields': [
            F('wtFireTimeMs', 'number', 'Fire time (ms)',
              'Milliseconds between shots as the IW8 kick sees them (burst reset, sustained fire, full-auto ramp); the '
              'preview fires at this rate. Unset: 100, and the preview uses the GDT\'s fireTime.', integer=True,
              src='docs wop_weapon default 100 ms; no range documented (the parser wants > 0)'),
            F('wtKickPct', 'text', 'Kick percent',
              'startBullets,endBullets, then hip gun start,end, hip view start,end, ADS gun start,end, ADS view '
              'start,end: the kick scales from start to end over those shots. Unset: 1.0 throughout.',
              src='docs: startBullets,endBullets,8 floats, default 1.0; order: bo3_wop.h ParseWop'),
            F('wtSpringViewHip', 'text', 'Spring: view, hip',
              'accel,retAccelScale,retSpeedCurveScale,maxPitch,maxYaw. Replaces BO3\'s view kick integrator at the hip.'),
            F('wtSpringViewAds', 'text', 'Spring: view, ADS',
              'accel,retAccelScale,retSpeedCurveScale,maxPitch,maxYaw. Replaces BO3\'s view kick integrator in ADS.'),
            F('wtSpringGunHip', 'text', 'Spring: gun, hip',
              'accel,retAccelScale,retSpeedCurveScale,maxPitch,maxYaw. Replaces BO3\'s gun kick integrator at the hip.'),
            F('wtSpringGunAds', 'text', 'Spring: gun, ADS',
              'accel,retAccelScale,retSpeedCurveScale,maxPitch,maxYaw. Replaces BO3\'s gun kick integrator in ADS.'),
            F('wtTilt', 'text', 'Tilt',
              '8 values: hip pitch, yaw, roll factor, pivot offset, then the same for ADS. Needs a gun spring. Unset: 0.',
              src='docs: 8 floats, default 0; order: bo3_wop.h WopWeapon::tilt'),
            F('wtKickReturn', 'choice', 'Kick return',
              'This weapon\'s view-kick return. Unset: on, but only when the cfg\'s global wop_kickreturn=1 (off by '
              'default).', choices=ON_OFF, feature='kick_return', src='docs wop_kickreturn per weapon: on, 0, 0'),
            F('wtKickMaintain', 'number', 'Kick return: maintain',
              'How much of the kick the aim keeps on return (0 to 1). Unset: 0.', min=0, max=1,
              feature='kick_return', src='docs maintain 0..1'),
            F('wtKickNoDampening', 'choice', 'Kick return: no dampening',
              'Turns off the input-driven dampening of the view return. Unset: off.', choices=ON_OFF,
              feature='kick_return', src='docs noDampening 0|1, default 0'),
        ],
        'records': [
            {
                'key': 'wtKick#', 'label': 'Kick sets',
                'description': 'IW8 angular kick sets, one per row. A shot uses the set for its mode (hip or ADS, view '
                               'or gun) with the highest "from shot" at or below it; a tie goes to the later row. Any '
                               'row installs the fire hook.',
                'columns': [
                    C('ads', 'toggle', 'ADS', 'On: the set applies in ADS; off: at the hip.',
                      src='bo3_wop.h WopShotKick compares it with the 0/1 ADS flag'),
                    C('gun', 'toggle', 'Gun', 'On: the gun kick; off: the view kick.',
                      src='bo3_wop.h WopShotKick compares it with the 0/1 gun flag'),
                    C('bullet', 'number', 'From shot', 'The shot of the burst this set starts at.', integer=True,
                      src='bo3_wop.h %d; no range documented'),
                    C('dir', 'number', 'Direction', 'dir.'),
                    C('dev', 'number', 'Deviation', 'dev.'),
                    C('sMin', 'number', 'Strength min', 'sMin.'),
                    C('sMax', 'number', 'Strength max', 'sMax.'),
                    C('pitchScale', 'number', 'Pitch scale', 'pitchScale (read; the IW8 kick doesn\'t use it).',
                      src='docs/APEX_SIM.md'),
                ],
            },
        ],
    },
    {
        'title': 'Offset patterns',
        'visibleWhen': 'wtRecoil',
        'feature': 'kick',
        'fields': [
            F('wtWopCurveHoldSlow', 'text', 'Curve 0: hold, slow',
              'blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut. Unset: zeros.'),
            F('wtWopCurveHoldFast', 'text', 'Curve 1: hold, fast',
              'blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut. Unset: zeros.'),
            F('wtWopCurveKick', 'text', 'Curve 2: kick',
              'blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut. Unset: zeros.'),
            F('wtWopCurveSnapDecay', 'text', 'Curve 3: snap decay',
              'blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut. Unset: zeros.'),
            F('wtWopCurveAds', 'text', 'Curve 4: ADS',
              'blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut. Unset: zeros.'),
            F('wtWopCurveAlwaysOn', 'text', 'Curve 5: always on',
              'blend,decay,shotDecayFrac,hold,adsBegin,adsEnd,interpIn,interpOut. Unset: zeros.'),
        ],
        'records': [
            {
                'key': 'wtWop#', 'label': 'Offset patterns',
                'description': 'IW8 weapon offset patterns, one per row: a shape times a magnitude times its curve\'s '
                               'strength, added to the view or the gun.',
                'columns': [
                    C('curve', 'number', 'Curve', '0 hold slow, 1 hold fast, 2 kick, 3 snap decay, 4 ADS, 5 always on.',
                      integer=True, min=0, max=5, src='docs curve 0-5; names: bo3_wop.h WopCurveId'),
                    C('pattern', 'number', 'Pattern', '0 keyframe, 1 noisy sine, 2 random spline, 3 sine.',
                      integer=True, min=0, max=3, src='docs pattern 0-3; names: bo3_wop.h WopPatternId'),
                    C('target', 'number', 'Target', '0 view origin, 1 view angles, 2 gun origin, 3 gun angles.',
                      integer=True, min=0, max=3, src='docs target 0-3; names: bo3_wop.h WopTarget'),
                    C('freq', 'number', 'Frequency', 'freq.'),
                    C('blendTime', 'number', 'Blend time', 'blendTime.'),
                    C('mx', 'number', 'Magnitude x', 'mx.'),
                    C('my', 'number', 'Magnitude y', 'my.'),
                    C('mz', 'number', 'Magnitude z', 'mz.'),
                    C('hipScale', 'number', 'Hip scale', 'hipScale: the strength at the hip, lerped to 1 in ADS.',
                      src='bo3_wop.h header comment'),
                    C('rotOffset', 'number', 'Rotation offset',
                      'rotOffset: gun-angle patterns pivot about a point this far forward.', src='bo3_wop.h header'),
                    C('faScale', 'number', 'Full-auto scale', 'faScale.'),
                    C('faBullets', 'number', 'Full-auto shots', 'faBullets.', integer=True, src='bo3_wop.h %d'),
                    C('faDecay', 'number', 'Full-auto decay', 'faDecay.'),
                    # text, not number: the docs allow "# label" after the last field (iw8_wop_cfg.py writes one, the
                    # parser stops at the number), and a number column would call every labelled row a problem.
                    C('kickIndex', 'text', 'Kick index',
                      'kickIndex, at most 7. A "# label" may follow it; Apex shows the field as text so labelled rows '
                      'read as written.', src='docs kickIndex <= 7, "a # label may follow"'),
                ],
                'checks': [
                    {'when': 'kickIndex > 7', 'message': 'Kick index is at most 7: weapon-tech refuses the row.'},
                ],
            },
        ],
    },
    {
        'title': 'Camera',
        'feature': 'camera',
        'fields': [
            F('wtCameraFree', 'number', 'Camera free',
              '1: IW8 camera anims move only the camera (tag_camera) and the viewmodel stays put, while a WOP weapon is '
              'held. Unset: the cfg\'s camera_free (0 by default).', min=0, max=1, src='docs camera_free <0..1>'),
            F('wtCamShakeAngles', 'number', 'Shake: pitch and yaw',
              'Scales the view-angle patterns\' pitch and yaw. Unset or -1: the wtSource weapon\'s, then the cfg\'s '
              'cam_shake (1).', src='docs cam_shake: unset = -1 falls back; global default 1,1,1,0'),
            F('wtCamShakeRoll', 'number', 'Shake: roll',
              'Scales the view-angle patterns\' roll. Unset or -1: the wtSource weapon\'s, then the cfg\'s cam_shake (1).'),
            F('wtCamShakeOrigin', 'number', 'Shake: origin',
              'Scales the view-origin patterns. Unset or -1: the wtSource weapon\'s, then the cfg\'s cam_shake (1).'),
            F('wtCamShakePitchUp', 'choice', 'Shake: pitch only up',
              'On: view-pattern pitch only lifts the view. Unset: the wtSource weapon\'s, then the cfg\'s cam_shake (off).',
              choices=ON_OFF, src='docs pitchUp; meaning: docs/APEX_SIM.md'),
        ],
    },
    {
        'title': 'Sway',
        'visibleWhen': 'wtSway',
        'feature': 'locomotion',
        'fields': [
            F('wtSwayAdv', 'text', 'Torso', '15 values (masses above 0). Unset: off.'),
            F('wtSwayAdvGun', 'text', 'Gun', '15 values (masses above 0). Unset: off.'),
            F('wtSwayAdvFire', 'text', 'Fire', 'fireMs,startMs,finishMs,dzScale,toGun. Unset: 300,200,200,0.5,0.5.'),
            F('wtSwayIdle1', 'text', 'Idle 1', '16 values. Unset: off.'),
            F('wtSwayIdle2', 'text', 'Idle 2', '16 values. Unset: off.'),
            F('wtSwayIdleMisc', 'text', 'Idle: crouch, prone, gasp', 'crouch,prone,gasp. Unset: 1,1,0.'),
            F('wtSwayStance', 'text', 'Stance', '16 values. Unset: off.'),
            F('wtSwayAdsBob', 'text', 'ADS bob', 'pitch,yaw,tiltP,tiltY,tiltR,tiltOffset,crouch. Unset: off.'),
            F('wtSwayGraphDeadzone', 'text', 'Graph: deadzone', 'x0,y0,x1,y1,... with 2 to 16 knots. Unset: linear.'),
            F('wtSwayGraphGun', 'text', 'Graph: gun', 'x0,y0,x1,y1,... with 2 to 16 knots. Unset: linear.'),
        ],
    },
    {
        'title': 'Locomotion & Idle',
        'visibleWhen': 'wtLoco',
        'feature': 'locomotion',
        'fields': [
            F('wtLocoWalkStrides', 'number', 'Walk strides',
              'Locks the walk anim to the bob cycle over this many strides. Unset: no walk lock.', integer=True,
              min=1, max=64, src='docs strides 1-64'),
            F('wtLocoWalkRate', 'number', 'Walk rate', 'The walk lock\'s rate (above 0).',
              visibleWhen='wtLocoWalkStrides > 0', src='bo3_locomotion.h: rate > 0; no default documented'),
            F('wtLocoJogLeaf', 'number', 'Jog leaf',
              'The juke leaf (root 184) a visual-only jog loop plays in. Unset: no jog.', integer=True, min=185,
              max=192, src='docs leaf 185-192'),
            F('wtLocoJogWeight', 'number', 'Jog weight', 'The jog layer\'s weight.', default=1, min=0, max=2,
              visibleWhen='wtLocoJogLeaf > 0', src='docs weight 0-2; default: wt_cfgv2.h fills 1'),
            F('wtLocoJogRate', 'number', 'Jog rate', 'The jog loop\'s rate (above 0).', default=1,
              visibleWhen='wtLocoJogLeaf > 0', src='wt_cfgv2.h fills 1; bo3_locomotion.h: rate > 0'),
            F('wtLocoJogStrides', 'number', 'Jog strides', 'Strides per jog loop.', default=4, integer=True, min=1,
              max=64, visibleWhen='wtLocoJogLeaf > 0', src='bo3_locomotion.h header: default 4; parser 1-64'),
            F('wtIdleActiveAnim', 'anim', 'Idle active anim',
              'IW8\'s hip idle-active additive. * keeps the slot\'s own anim.'),
            F('wtIdleActiveLeaf', 'choice', 'Idle active leaf',
              'The leaf it plays in. Refused when it shares a root with this weapon\'s additive layers or jog.',
              default='194', choices=['194', '196', '185', '186', '187', '188', '189', '190', '191', '192'],
              visibleWhen='wtIdleActiveAnim != ""', src='docs leaf 194|196|185-192, (194)'),
            F('wtIdleActiveWeight', 'number', 'Idle active weight', 'The idle-active layer\'s weight.', default=1,
              min=0, max=2, visibleWhen='wtIdleActiveAnim != ""', src='docs weight 0-2; default: wt_cfgv2.h fills 1'),
            F('wtIdleActiveRate', 'number', 'Idle active rate', 'The idle-active layer\'s rate (above 0).',
              visibleWhen='wtIdleActiveAnim != ""', src='bo3_locomotion.h: rate > 0; no default documented'),
        ],
    },
    {
        'title': 'Additives & Animation Slots',
        'feature': 'additives',
        'fields': [
            F('wtAdditiveEmptyAnim', 'anim', 'Empty anim',
              'The empty layer\'s xanim, written into slot root+1. A new or changed anim needs a restart.'),
            F('wtAdditiveEmptyRoot', 'choice', 'Empty root', 'The empty layer\'s additive root.', default='195',
              choices=['193', '195'], visibleWhen='wtAdditiveEmptyAnim != ""', src='docs roots 193|195, default 195'),
            F('wtAdditiveEmptyWeight', 'number', 'Empty weight', 'The empty layer\'s weight.', default=1,
              visibleWhen='wtAdditiveEmptyAnim != ""', src='wt_cfgv2.h fills 1; bo3_additive.h weight = 1'),
            F('wtAdditiveRecoilAnim', 'anim', 'Recoil anim', 'The recoil layer\'s xanim, written into slot root+1.'),
            F('wtAdditiveRecoilRoot', 'choice', 'Recoil root', 'The recoil layer\'s additive root.', default='195',
              choices=['193', '195'], visibleWhen='wtAdditiveRecoilAnim != ""', src='docs default 195'),
            F('wtAdditiveRecoilWeight', 'number', 'Recoil weight', 'The recoil layer\'s weight.', default=1,
              visibleWhen='wtAdditiveRecoilAnim != ""', src='wt_cfgv2.h fills 1'),
            F('wtAdditiveRecoilRate', 'number', 'Recoil rate',
              'The recoil layer\'s playback speed: 1 is the anim\'s own 30 fps, 0 holds the reference frame.',
              default=1, visibleWhen='wtAdditiveRecoilAnim != ""', src='bo3_additive.h AdditiveConfig::rate comment'),
            F('wtAdditiveBulletAnim', 'anim', 'Bullet anim', 'The bullets layer\'s xanim. Needs a mag size above 0.'),
            F('wtAdditiveBulletRoot', 'choice', 'Bullet root', 'The bullets layer\'s additive root.', default='193',
              choices=['193', '195'], visibleWhen='wtAdditiveBulletAnim != ""', src='docs default 193'),
            F('wtAdditiveBulletWeight', 'number', 'Bullet weight', 'The bullets layer\'s weight.', default=1,
              visibleWhen='wtAdditiveBulletAnim != ""', src='wt_cfgv2.h fills 1'),
            F('wtAdditiveBulletMag', 'number', 'Bullet mag size',
              'The magazine size the bullets anim is made for (above 0; the layer is refused without it).',
              integer=True, visibleWhen='wtAdditiveBulletAnim != ""', src='docs: a bullet line needs a mag size above 0'),
            F('wtEmptyLastShot', 'choice', 'Empty layer after the last shot',
              'When the empty layer comes on after the last round. hold: after the last-shot anim; iw: as soon as the '
              'clip is 0; auto: decided per weapon from its anim names. Unset: the cfg\'s default (auto).',
              choices=['auto', 'iw', 'hold'], feature='last_shot', src='docs empty_lastshot'),
        ],
        'records': [
            {
                'key': 'wtAdditiveSlot#', 'label': 'Purpose slots',
                'description': 'Purpose-slot additive layers, one per row: one per purpose and side. A layer\'s xanim '
                               'is written into its slot; a new or changed anim needs a restart.',
                'columns': [
                    C('kind', 'choice', 'Kind', 'The layer\'s kind.', choices=['empty', 'bullet', 'recoil'],
                      src='bo3_slots.h ParseSlotAdditive'),
                    # bo3_slots.h kSlotDefs; idle_alt, gesture and reload_add are reserved (the line is ignored)
                    C('purpose', 'choice', 'Purpose',
                      'bullets (root 192), empty (190), recoil_ads (189), idle and recoil (the old 193 and 195). '
                      'empty_left and bullets_left are side:left of empty and bullets.', prefix='slot:',
                      choices=['bullets', 'empty', 'recoil_ads', 'idle', 'recoil', 'empty_left', 'bullets_left'],
                      src='docs purposes; bo3_slots.h kSlotDefs (live and legacy ones)'),
                    C('anim', 'anim', 'Xanim', 'The layer\'s xanim. A left one must key the left gun\'s bones.'),
                    C('weight', 'number', 'Weight', 'The layer\'s weight.', default=1, optional=True,
                      src='bo3_slots.h: weight defaults to 1'),
                    C('magOrRate', 'number', 'Mag or rate',
                      'A bullet layer\'s mag size (above 0), or a recoil layer\'s rate (1 when unset).', optional=True,
                      src='docs <mag | rate>; bo3_slots.h'),
                    C('side', 'choice', 'Side',
                      'Which gun of a dual-wield weapon the layer follows. left works on empty and bullets; both is '
                      'refused.', prefix='side:', named=True, default='right', choices=['right', 'left'],
                      src='docs side:<right|left>, default right, side:both refused'),
                ],
                'unique': ['purpose', 'side'],
                'checks': [
                    {'when': 'kind == "bullet" && !(magOrRate > 0)',
                     'message': 'A bullet layer needs a mag size above 0 after the weight.'},
                    {'when': 'side == "left" && purpose != "empty" && purpose != "bullets" && purpose != "empty_left" '
                             '&& purpose != "bullets_left"',
                     'message': 'side:left works on empty and bullets only: there is no other left layer.'},
                    {'when': 'purpose == "recoil_ads" && kind != "recoil"', 'message': 'slot:recoil_ads takes a recoil layer.'},
                    {'when': '(purpose == "empty_left" || (purpose == "empty" && side == "left")) && kind != "empty"',
                     'message': 'The left empty layer takes an empty layer.'},
                    {'when': '(purpose == "bullets_left" || (purpose == "bullets" && side == "left")) && kind != "bullet"',
                     'message': 'The left bullets layer takes a bullet layer.'},
                ],
            },
        ],
    },
    {
        'title': 'Ammo Hide',
        'feature': 'ammo_hide',
        'fields': [
            F('wtAmmoHide', 'text', 'Joints',
              'joint1,joint2,... (up to 24): joint k hides while the clip holds fewer than k rounds.',
              src='docs up to 24 joints'),
            F('wtAmmoHideOrder', 'text', 'Spend order',
              'joint,joint,... first spent first. Usually generated by tools/ammohide_order.py.'),
            F('wtAmmoHideSpend', 'text', 'Spend clips',
              'joint:clip,...: a joint hides at that clip or fewer. Usually generated by tools/ammohide_order.py.'),
            F('wtAmmoHideReverse', 'text', 'Reverse order',
              'Any value reverses the built-in hide order (the cfg line takes no value, so 0 or off reverse it too); '
              'clear it to stop. A last resort when neither generated list fits.',
              src='docs ammohide_reverse=<weapon> has no value'),
            F('wtAmmoHideAuto', 'choice', 'Auto hide',
              'Spent-round hide for this weapon when it has a bullet layer and no joints list. Unset: the cfg\'s '
              'ammohide_auto (on by default).', choices=ON_OFF, src='docs ammohide_auto default 1'),
        ],
    },
    {
        'title': 'Inspect',
        'feature': 'inspect',
        'fields': [
            F('wtInspect', 'choice', 'Inspect',
              'This weapon can be inspected. Unset: on when an inspect time is set, else the [inspect] guns list '
              'decides.', choices=ON_OFF, src='wt_cfgv2.h inspect line: on unless set off'),
            F('wtInspectTime', 'number', 'Inspect time (s)',
              'Overrides the inspect length. Unset: the GDT\'s lowReadyLoopTime, else the xanim\'s own length.',
              visibleWhen='wtInspect == "" || wtInspect', src='docs inspect seconds'),
        ],
    },
    {
        'title': 'Interrupts',
        'visibleWhen': 'wtInterrupt',
        'feature': 'interrupts',
        'records': [
            {
                # Approximate: the game finds the source as the first token that isn't a state, so states and actions
                # may also be joined by commas. Three positional columns read a +-joined rule exactly; a comma-joined
                # one shows its words in the wrong columns plus "extra fields" (kept byte for byte, valid in game).
                'key': 'wtInterrupt#', 'label': 'Interrupt rules',
                'description': 'Which states this weapon\'s actions may cut short, and from when. Join several states '
                               'or actions with + (the game also takes commas; Apex would read those as columns). A '
                               'later rule for the same state replaces an earlier one.',
                'columns': [
                    C('states', 'text', 'States',
                      'raise first_raise quick_raise empty_raise raises reload reload_empty reload_start reload_loop '
                      'reload_end reloads rechamber sprint_out all, joined by +.', src='docs / bo3_interrupt.h'),
                    C('source', 'text', 'From',
                      'notetrack, interruptible, state_timer_end, fingers, statetimer, a fraction (0.85 or 85%) or ms '
                      '(850 or 850ms), joined by |: the first that resolves wins.', src='docs'),
                    C('actions', 'text', 'Actions',
                      'fire ads sprint melee reload switch all none, joined by +. Unset: the state\'s defaults.',
                      optional=True, src='docs'),
                ],
            },
        ],
    },
    {
        'title': 'Hand IK',
        'feature': 'ik',
        'fields': [
            F('wtIk', 'choice', 'Hand IK',
              'Turns hand IK on or off for this weapon. Unset: on when another IK key is set, else the [ik] guns list '
              'decides.', choices=ON_OFF, src='wt_cfgv2.h ik line: on unless set off'),
            F('wtIkHands', 'choice', 'Hands', 'Which hands IK moves. Unset: both.', choices=['l', 'r', 'lr'],
              visibleWhen='wtIk == "" || wtIk', src='docs l|r|lr; wt_cfgv2.h fills lr'),
            F('wtIkNotelessWeight', 'number', 'Weight without notetracks',
              'The IK weight for anims without ik_in / ik_out notetracks. Unset: 1.', min=0, max=1,
              visibleWhen='wtIk == "" || wtIk', src='bo3_ik.h header: noteless weight 0..1; wt_cfgv2.h fills 1'),
            F('wtIkOrient', 'choice', 'Orient hands', 'Also orients the hands. Unset: on.', choices=ON_OFF,
              visibleWhen='wtIk == "" || wtIk', src='docs orient; wt_cfgv2.h fills on'),
        ],
    },
    {
        'title': 'Segmented Reloads',
        'feature': 'segreload',
        'fields': [
            F('wtSegReloadEmpty', 'choice', 'Empty reload chambers at',
              'Where a segmented reload from empty chambers a round. Unset: the [segreload] guns list decides (none '
              'without one).', choices=['end', 'start', 'mw', 'mw19', 'mw2019', 'mwii', 'mw2', 'mw22', 'off', '0'],
              src='docs segreload_empty values'),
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
    """{key: becomes} from the [weapon:<name>] table, numbered keys as 'wtKick#' with their documented last row, and
    the [features] names."""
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
    return keys, maxima, features, unresolved


# ---- the guard and the manifest -------------------------------------------------------------------------------------
def manifest_keys():
    out = {}
    for s in SECTIONS:
        for f in s.get('fields', []):
            out[f['key']] = (s, f, 'field')
        for r in s.get('records', []):
            out[r['key']] = (s, r, 'record')
    return out


def guard(tails, comp, doc_keys, maxima, features, unresolved):
    errors = []
    code = set(tails) | set(comp)
    table = code | set(doc_keys)
    have = manifest_keys()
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
        if k in tails:
            gate = GROUP_GATE[tails[k]['group']]
            if gate and s.get('visibleWhen') != gate:
                errors.append(f'{k} is in group {tails[k]["group"]} but its section isn\'t gated by {gate}')
    for s in SECTIONS:
        for feat in [s.get('feature')] + [f.get('feature') for f in s.get('fields', [])]:
            if feat and feat not in features:
                errors.append(f'section {s["title"]} names [features] {feat}, which the docs [features] table lacks')
    for k in PENDING:
        if k in code:
            print(f'gen_apex_manifest: note: {k} is in wt_cfgv2.h now; take it out of PENDING')
    return errors


def describe(item, key, tails, doc_keys, feature):
    d = item['description']
    if key in tails:
        t = tails[key]
        cfg = f'{t["cfgkey"]}=<weapon>,{t["pre"]}<value>'
    else:
        # the docs' "Becomes" cell is a cfg line and sometimes prose after it: keep the line
        cfg = next((w.rstrip(',') for w in doc_keys.get(key, '').split() if '=' in w), '')
    if cfg:
        d += f' Cfg: {cfg}.'
    if feature:
        d += f' Needs [features] {feature} on.'
    return d


def build(version, tails, doc_keys, maxima):
    sections = []
    for s in SECTIONS:
        out = {'title': s['title']}
        if 'visibleWhen' in s:
            out['visibleWhen'] = s['visibleWhen']
        if s.get('fields'):
            out['fields'] = []
            for f in s['fields']:
                f = dict(f)
                feat = f.pop('feature', None) or s.get('feature')
                f['description'] = describe(f, f['key'], tails, doc_keys, feat)
                out['fields'].append(f)
        if s.get('records'):
            out['records'] = []
            for r in s['records']:
                r = dict(r)
                r['description'] = describe(r, r['key'], tails, doc_keys, s.get('feature'))
                if r['key'] in maxima:
                    r = {'key': r['key'], 'label': r['label'], 'max': maxima[r['key']],
                         **{k: v for k, v in r.items() if k not in ('key', 'label')}}
                out['records'].append(r)
        sections.append(out)
    return {
        'apexSchema': 1,
        'id': 'weapon-tech',
        'version': version,
        'targets': ['weapon'],
        'enabledBy': 'wtEnabled',
        'simulator': {'module': 'weapon_tech_sim.dll'},
        'sections': sections,
    }


HEADER = """// GENERATED by tools/gen_apex_manifest.py from src/wt_cfgv2.h, src/wt_version.h and docs/CONFIG_REFERENCE.md.
// Don't edit: change the key table or the generator's data and run it again (package.ps1 checks this file is current).
//
// weapon-tech's extension for Apex: the [weapon:<name>] wt* keys as fields and tables, kept in <gdt>.gdtx beside each
// GDT. Install: copy this folder to %AppData%\\Apex\\extensions\\weapon-tech\\ (docs/APEX_EXTENSION.md).
//
// Keys: {nkeys} in the key table ({ntails} tails, {ncomp} composites); {nman} in this manifest, {npending} of them
// proposed; {nexcl} excluded.{pending}
//
// What this format can't say, so it isn't here or is approximate:
// - wtWop#'s last field allows a trailing "# label" (iw8_wop_cfg.py writes one): kickIndex is a text column, so
//   labelled rows read as written and only unlabelled ones get the "at most 7" check.
// - wtInterrupt#: the game finds the source as the first token that isn't a state name, so states and actions may be
//   joined by commas as well as +. The table reads a +-joined rule; a comma-joined one shows extra fields (kept as
//   written, valid in game).
// - wtAmmoHideReverse is a presence switch (ammohide_reverse=<weapon> takes no value): any value turns it on.
// - Composite keys whose presence alone writes a cfg line (wtFireTimeMs, the kick return, cam_shake, IK and inspect
//   keys, wtAmmoHideAuto, the sway blocks) have no "default": a build tool falls back to the manifest default, and
//   writing one would change the cfg. Their unset behaviour is in the description.
// - The [features] switches and guns lists are cfg-wide, not per weapon: the tooltips name the switch a key needs.
//   slots_take_jukes (the [additives] take_jukes list) has no wt* key, so no field.
// - Any per-weapon cfg key also works in a [weapon:] section with the weapon left out (wop = ..., ik_alias = ...);
//   only the wt* keys are fields. A key's order inside a [weapon:] section matters for the group switches (wtRecoil
//   etc. must come before the keys they switch off) until tools/wtenabled.patch moves that check to the section's end.
"""


def render(manifest, tails, comp, doc_keys):
    table = set(tails) | set(comp) | set(doc_keys)
    have = manifest_keys()
    pending = ''.join(f'\n// Proposed: {k}: {why}.' for k, why in PENDING.items() if k in have)
    head = HEADER.format(nkeys=len(table), ntails=len(tails), ncomp=len(comp), nman=len(have),
                         npending=sum(k in have for k in PENDING), nexcl=len(EXCLUDED), pending=pending)
    lines = ['{']
    top = [(k, v) for k, v in manifest.items() if k != 'sections']
    for k, v in top:
        lines.append(f'  {json.dumps(k)}: {json.dumps(v, ensure_ascii=False)},')
    lines.append('  "sections": [')
    for si, s in enumerate(manifest['sections']):
        lines.append('    {')
        parts = []
        for k in ('title', 'visibleWhen'):
            if k in s:
                parts.append(f'      {json.dumps(k)}: {json.dumps(s[k], ensure_ascii=False)}')
        if 'fields' in s:
            body = ',\n'.join(f'        {json.dumps(f, ensure_ascii=False)}' for f in s['fields'])
            parts.append(f'      "fields": [\n{body}\n      ]')
        if 'records' in s:
            recs = []
            for r in s['records']:
                rp = []
                for k, v in r.items():
                    if k == 'columns':
                        cols = ',\n'.join(f'            {json.dumps(c, ensure_ascii=False)}' for c in v)
                        rp.append(f'          "columns": [\n{cols}\n          ]')
                    elif k == 'checks':
                        cks = ',\n'.join(f'            {json.dumps(c, ensure_ascii=False)}' for c in v)
                        rp.append(f'          "checks": [\n{cks}\n          ]')
                    else:
                        rp.append(f'          {json.dumps(k)}: {json.dumps(v, ensure_ascii=False)}')
                recs.append('        {\n' + ',\n'.join(rp) + '\n        }')
            parts.append('      "records": [\n' + ',\n'.join(recs) + '\n      ]')
        lines.append(',\n'.join(parts))
        lines.append('    }' + (',' if si < len(manifest['sections']) - 1 else ''))
    lines.append('  ]')
    lines.append('}')
    return head + '\n'.join(lines) + '\n'


def shown(path):
    try:
        return os.path.relpath(path, ROOT)
    except ValueError:  # another drive
        return path


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--check', action='store_true', help='write nothing; fail if the file is stale')
    ap.add_argument('--src', default=os.path.join(ROOT, 'src'))
    ap.add_argument('--docs', default=os.path.join(ROOT, 'docs'))
    ap.add_argument('--out', default=OUT)
    a = ap.parse_args()

    tails, comp, lists = read_header(a.src)
    code = set(tails) | set(comp)
    doc_keys, maxima, features, unresolved = read_docs(a.docs, code)
    errors = guard(tails, comp, doc_keys, maxima, features, unresolved)
    if errors:
        print('gen_apex_manifest: the manifest and the key table disagree:', file=sys.stderr)
        for e in errors:
            print('  ' + e, file=sys.stderr)
        sys.exit(1)
    manifest = build(read_version(a.src), tails, doc_keys, maxima)
    text = render(manifest, tails, comp, doc_keys)
    json.loads(re.sub(r'^\s*//.*$', '', text, flags=re.M))  # what Apex reads, minus the comments, is JSON

    have = manifest_keys()
    table = code | set(doc_keys)
    print(f'gen_apex_manifest: key table {len(table)} ({len(tails)} tails, {len(comp)} composites; docs table '
          f'{len(doc_keys)}), manifest {len(have)} ({sum(1 for v in have.values() if v[2] == "record")} record lists, '
          f'{len(set(have) & set(PENDING))} proposed: {", ".join(sorted(set(have) & set(PENDING)))}), excluded '
          f'{len(EXCLUDED)}; guns lists in kWtcLists (cfg-wide, no wt* key): '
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
