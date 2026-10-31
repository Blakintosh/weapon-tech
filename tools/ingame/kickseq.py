"""Kick-velocity comparison: the game's logged 'kick shot' lines vs the simulator fed the same ordered shots.
usage: kickseq.py <weapon_tech.log> <keys.txt> <bursts>   bursts: comma list of <h|a><count>, e.g. h1,h29,h2,a1,a29,h3
Each burst: shots 1/fps-quantised at the log's measured cadence; 1 s of rest between bursts (> the 0.191 s window)."""
import re, sys, subprocess, csv, os
log, keys, spec = sys.argv[1:4]
fps, cad = 152.0, 0.080
here = os.getcwd()  # outputs go to the working folder
sim = os.environ.get('SIMDIR', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'sim'))
dt = 1.0 / fps
steps = []
for _ in range(int(fps * 0.5)): steps.append((dt, 0.0, 0))
for b in spec.split(','):
    ads = 1.0 if b[0] == 'a' else 0.0
    n = int(b[1:])
    for _ in range(int(fps * 0.5)): steps.append((dt, ads, 0))  # settle into the mode
    t, nxt, fired = 0.0, 0.0, 0
    while fired < n:
        t += dt; k = 0
        while fired < n and nxt <= t + 1e-9: k += 1; fired += 1; nxt += cad
        steps.append((dt, ads, k))
    for _ in range(int(fps * 1.0)): steps.append((dt, ads, 0))
sp = os.path.join(here, 'kickseq_steps.csv'); out = os.path.join(here, 'kickseq_sim.csv')
open(sp, 'w').write(''.join(f'{a:.9g},{b:.9g},{c}\n' for a, b, c in steps))
subprocess.run([os.path.join(sim, 'weapon_tech_sim_test.exe'), os.path.join(sim, 'weapon_tech_sim.dll'), '--timeline', keys, out, sp], check=True, capture_output=True)
simshots = [r for r in csv.DictReader(open(out)) if int(r['shots']) > 0]
assert all(int(r['shots']) == 1 for r in simshots), 'more than one shot per step'
game = [tuple(map(float, m.groups())) for m in re.finditer(r'kick shot (\d+) ads ([\d.]+) view vel \((\S+) (\S+)\) gun vel \((\S+) (\S+)\)', open(log, errors='replace').read())]
# map the game's logged shots (1-3, every 10th) onto the sim's shot sequence by burst order
gi = 0; rows = []; worst = 0
for r in simshots:
    n = int(r['kickShot'])
    if not (n <= 3 or n % 10 == 0): continue
    if gi >= len(game): break
    g = game[gi]; gi += 1
    sv = [float(r[k]) for k in ('firedViewP', 'firedViewY', 'firedGunP', 'firedGunY')]
    d = max(abs(round(x, 1) - y) for x, y in zip(sv, g[2:]))
    worst = max(worst, d)
    rows.append((int(g[0]), n, g[1], g[2:], sv, d))
for gshot, sshot, ads, gv, sv, d in rows:
    print(f'shot {gshot:2d}/{sshot:2d} ads {ads:.2f} game view ({gv[0]:6.1f} {gv[1]:6.1f}) gun ({gv[2]:6.1f} {gv[3]:6.1f}) | sim view ({sv[0]:6.1f} {sv[1]:6.1f}) gun ({sv[2]:6.1f} {sv[3]:6.1f}) | max|d| {d:.1f}')
print(f'{len(rows)} logged shots compared, {len(game)} in the log; worst difference at 0.1 resolution: {worst:.2f}')
