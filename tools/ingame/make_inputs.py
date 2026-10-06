r"""One source of truth -> both consumers.
Source: the flat malima lines of J:\cfgv2_test\repo_wz.cfg (the user's real zm_wz_hud weapon_tech.cfg).
usage: make_inputs.py [<weapon_tech.cfg with the flat malima lines>]   (writes to the working folder)
Writes malima_wt.txt: the [weapon:ar_malima_iw9_zm] section as wt* keys (what Apex exports / passes to the sim),
and game cfgs that embed that same section verbatim (what weapon_tech.dll reads)."""
import re, sys, pathlib
W = 'ar_malima_iw9_zm'
here = pathlib.Path.cwd()  # outputs go to the working folder
src = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else r'J:\cfgv2_test\repo_wz.cfg').read_text().splitlines()
curves = ['HoldSlow', 'HoldFast', 'Kick', 'SnapDecay', 'Ads', 'AlwaysOn']
springs = {('0','0'):'wtSpringViewHip',('0','1'):'wtSpringViewAds',('1','0'):'wtSpringGunHip',('1','1'):'wtSpringGunAds'}
keys, flat = [], []
nk = nw = 0
for l in src:
    l = l.split('#')[0].strip()
    m = re.match(r'(wop\w*)=' + W + r',(.*)$', l)
    if not m: continue
    k, rest = m.groups()
    flat.append(f'{k}={W},{rest}')
    if k == 'wop_weapon': keys.append(('wtFireTimeMs', rest))
    elif k == 'wop_kickpct': keys.append(('wtKickPct', rest))
    elif k == 'wop_kick': nk += 1; keys.append((f'wtKick{nk}', rest))
    elif k == 'wop_spring':
        g, a, r = rest.split(',', 2); keys.append((springs[(g, a)], r))
    elif k == 'wop_tilt': keys.append(('wtTilt', rest))
    elif k == 'wop_curve':
        i, r = rest.split(',', 1); keys.append(('wtWopCurve' + curves[int(i)], r))
    elif k == 'wop': nw += 1; keys.append((f'wtWop{nw}', rest))
    else: sys.exit('unmapped ' + k)
body = ''.join(f'{k} = {v}\n' for k, v in keys)
(here / 'malima_wt.txt').write_text(f'[weapon:{W}]\n' + body)
(here / 'malima_flat_expected.txt').write_text('\n'.join(flat) + '\n')
# deterministic-pattern variant: same keys minus the clock-seeded noise rows (pattern 1 noisy sine / 2 random spline, freq > 0)
det = []
for k, v in keys:
    if k.startswith('wtWop') and not k.startswith('wtWopCurve'):
        f = v.split(',')
        if f[1] in ('1', '2') and float(f[3]) > 0: continue
    det.append((k, v))
(here / 'malima_wt_det.txt').write_text(f'[weapon:{W}]\n' + ''.join(f'{k} = {v}\n' for k, v in det))
head = ('[features]\nadditives = off\nammo_hide = off\nkick = on\nkick_return = off\ncamera = on\nlocomotion = off\n'
        'inspect = off\ninterrupts = off\nsegreload = off\nslide = off\nik = off\n\n[general]\nperf_hotlog=1\n\n')
# ADS-spring variant (session E): the deterministic keys with ADS springs unlike the hip ones, so the hip/ADS choice at
# 0.5 (view) and the hip -> ADS lerp (gun) show in the outputs; malima's own hip and ADS springs are equal
ads = [(k, {'wtSpringViewAds': '1400,0.2,3,80,80', 'wtSpringGunAds': '1200,0.4,1,0.8,0.8'}.get(k, v)) for k, v in det]
(here / 'malima_wt_adsvar.txt').write_text(f'[weapon:{W}]\n' + ''.join(f'{k} = {v}\n' for k, v in ads))
for name, txt in (('game_full.cfg', 'malima_wt.txt'), ('game_det.cfg', 'malima_wt_det.txt'), ('game_adsvar.cfg', 'malima_wt_adsvar.txt')):
    (here / name).write_text(head + (here / txt).read_text())
print(len(keys), 'keys', nk, 'kick rows', nw, 'pattern rows;', len(det), 'in the deterministic variant')
