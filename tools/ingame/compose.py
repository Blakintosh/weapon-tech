"""Output composition check (session D, instrumented view/gun hooks): what the game's hooks actually added each frame
vs the simulator's out* columns for the same replayed frame (replay.py must have written <tag>_sim.csv from frame 0).
usage: compose.py <weapon_tech.log> <tag> [aimPitch aimYaw]
The view angles are checked on the frames where weapon_tech's view spring is live (this frame or the one before): with
the spring at rest the camera also moves by BO3's own kickAngles recovery and the landing dip, which aren't the DLL's."""
import re, sys, csv
log, tag = sys.argv[1:3]
aim = (float(sys.argv[3]), float(sys.argv[4])) if len(sys.argv) > 4 else (0.0, 90.0)
fr = []
for l in open(log, errors='replace'):
    if 'SIMCMP frame' in l:
        m = re.search(r'dt=(\S+) .* vk=(\S+),(\S+)', l); fr.append({'dt': float(m.group(1)), 'vk': (float(m.group(2)), float(m.group(3))), 'line': l})
    elif 'SIMCMP viewin' in l and fr: fr[-1]['in'] = [float(x) for x in re.search(r'in=(\S+)', l).group(1).split(',')]
    elif 'SIMCMP view ' in l and fr:
        m = re.search(r'out=(\S+) o=(\S+)', l); fr[-1]['out'] = [float(x) for x in m.group(1).split(',')]; fr[-1]['o'] = [float(x) for x in m.group(2).split(',')]
    elif 'SIMCMP gun' in l and fr:
        m = re.search(r'dAng=(\S+) dOrg=(\S+)', l); fr[-1]['ga'] = [float(x) for x in m.group(1).split(',')]; fr[-1]['go'] = [float(x) for x in m.group(2).split(',')]
idx = [i for i in range(1, len(fr)) if fr[i]['dt'] > 0]
rows = list(csv.DictReader(open(f'{tag}_sim.csv')))
assert len(rows) == len(idx)
def n180(a): return (a + 180) % 360 - 180
checks = {k: [0.0, 0.0, None] for k in ['viewAng P', 'viewAng Y', 'viewAng R', 'viewOrg F', 'viewOrg L', 'viewOrg U', 'gunAng P', 'gunAng Y', 'gunAng R', 'gunOrg F', 'gunOrg L', 'gunOrg U', 'view in-aim P vs this frame spring', 'view in-aim Y vs this frame spring']}
missing = 0
for r, i in zip(rows, idx):
    f = fr[i]
    if not all(k in f for k in ('in', 'out', 'ga')): missing += 1; continue
    game = {'viewAng P': n180(f['out'][0] - aim[0]), 'viewAng Y': n180(f['out'][1] - aim[1]), 'viewAng R': f['out'][2],
            'viewOrg F': f['o'][0], 'viewOrg L': f['o'][1], 'viewOrg U': f['o'][2],
            'gunAng P': f['ga'][0], 'gunAng Y': f['ga'][1], 'gunAng R': f['ga'][2], 'gunOrg F': f['go'][0], 'gunOrg L': f['go'][1], 'gunOrg U': f['go'][2],
            'view in-aim P vs this frame spring': n180(f['in'][0] - aim[0]), 'view in-aim Y vs this frame spring': n180(f['in'][1] - aim[1])}
    sim = {'viewAng P': r['outViewAngP'], 'viewAng Y': r['outViewAngY'], 'viewAng R': r['outViewAngR'], 'viewOrg F': r['outViewOrgF'],
           'viewOrg L': r['outViewOrgL'], 'viewOrg U': r['outViewOrgU'], 'gunAng P': r['outGunAngP'], 'gunAng Y': r['outGunAngY'],
           'gunAng R': r['outGunAngR'], 'gunOrg F': r['outGunOrgF'], 'gunOrg L': r['outGunOrgL'], 'gunOrg U': r['outGunOrgU'],
           'view in-aim P vs this frame spring': r['viewKickP'], 'view in-aim Y vs this frame spring': r['viewKickY']}
    live = f['vk'] != (0.0, 0.0) or fr[i - 1]['vk'] != (0.0, 0.0)
    for k in checks:
        if k.startswith('view') and 'Org' not in k and not live:
            continue
        d = abs(game[k] - float(sim[k])); c = checks[k]
        c[1] = max(c[1], abs(game[k]))
        if d > c[0]: c[0], c[2] = d, i
print(f'{tag}: {len(idx) - missing} frames with all hooks logged ({missing} without)')
for k, (d, p, i) in checks.items():
    print(f'  {k:30s} max|game-sim| {d:.3g}   game peak |{p:.3g}|' + (f'  frame {i}' if d > 1e-4 else ''))
