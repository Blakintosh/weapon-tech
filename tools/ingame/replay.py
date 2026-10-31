"""Frame-exact replay: the instrumented game log (SIMCMP lines) -> a steps file -> weapon_tech_sim.dll -> per-frame diff.
usage: replay.py <weapon_tech.log> <keys.txt> <tag> [--patterns]
Steps: one per logged game frame (ApplyWeaponOffsets of the held malima): dt = the frame value the game integrated the
springs over, ads = the frame's ADS fraction, shots = the fire-hook calls logged since the previous frame line."""
import re, sys, os, subprocess, csv
log, keys, tag = sys.argv[1:4]
pat = '--patterns' in sys.argv
here = os.getcwd()  # outputs go to the working folder
sim = os.environ.get('SIMDIR', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'sim'))
F = re.compile(r'SIMCMP frame now=(\S+) dt=(\S+) ads=(\S+) clip=(-?\d+) sus=(\d) vk=(\S+),(\S+) vv=(\S+),(\S+) gk=(\S+),(\S+) gv=(\S+),(\S+) '
               r'vo=(\S+),(\S+),(\S+) va=(\S+),(\S+),(\S+) wo=(\S+),(\S+),(\S+) wa=(\S+),(\S+),(\S+)')
S = re.compile(r'SIMCMP shot now=(\S+) shot=(\d+) ads=(\S+) kav=(\d) gs=(\d) view=(\S+),(\S+) gun=(\S+),(\S+) seed=(\w+)')
frames, pending, shots_total = [], 0, 0
shots = []
for l in open(log, errors='replace'):
    m = F.search(l)
    if m:
        g = m.groups(); frames.append(dict(now=float(g[0]), dt=g[1], ads=g[2], clip=int(g[3]), sus=int(g[4]), shots=pending,
                                           v=[float(x) for x in g[5:]], line=l.strip()))
        pending = 0; continue
    m = S.search(l)
    if m:
        pending += 1; shots.append(m.groups())
# from the last frame before the first shot (springs at rest there); a dt of 0 can't be a sim step: its shots go to the next
# --from-shot: from the frame before the first shot (the substep phase of the view spring's 5 ms grid is then the sim's,
# not the game's); default: from the DLL's first frame of the weapon (dt 0: the game integrates nothing, carry stays 0)
first = (next(i for i, f in enumerate(frames) if f['shots']) - 1) if '--from-shot' in sys.argv else 0
steps, idx, carry = [], [], 0
for i in range(first + 1, len(frames)):
    f = frames[i]
    if float(f['dt']) <= 0:
        carry += f['shots']; continue
    steps.append(f"{f['dt']},{f['ads']},{f['shots'] + carry}\n"); idx.append(i); carry = 0
open(os.path.join(here, f'{tag}_steps.csv'), 'w').write(''.join(steps))
out = os.path.join(here, f'{tag}_sim.csv')
subprocess.run([os.path.join(sim, 'weapon_tech_sim_test.exe'), os.path.join(sim, 'weapon_tech_sim.dll'), '--timeline', keys, out,
                os.path.join(here, f'{tag}_steps.csv')], check=True, capture_output=True)
rows = list(csv.DictReader(open(out)))
cols = ['viewKickP', 'viewKickY', 'viewVelP', 'viewVelY', 'gunKickP', 'gunKickY', 'gunVelP', 'gunVelY',
        'wopViewOrgF', 'wopViewOrgL', 'wopViewOrgU', 'wopViewAngP', 'wopViewAngY', 'wopViewAngR',
        'wopGunOrgF', 'wopGunOrgL', 'wopGunOrgU', 'wopGunAngP', 'wopGunAngY', 'wopGunAngR']
worst = {c: (0.0, None) for c in cols}; peak = {c: 0.0 for c in cols}
for r, i in zip(rows, idx):
    g = frames[i]['v']
    for c, gv in zip(cols, g):
        d = abs(float(r[c]) - gv); peak[c] = max(peak[c], abs(gv))
        if d > worst[c][0]: worst[c] = (d, i)
nshots = sum(int(r['shots']) for r in rows)
print(f'{tag}: {len(rows)} frames replayed, {nshots} shots (game logged {len(shots)}), dt {min(float(s.split(",")[0]) for s in steps)*1000:.2f}'
      f'..{max(float(s.split(",")[0]) for s in steps)*1000:.2f} ms')
print(f'shots with kickAVel / gunSpeed NULL: {sum(1 for s in shots if s[3] != "1")} / {sum(1 for s in shots if s[4] != "1")}')
for c in cols if pat else cols[:8]:
    d, i = worst[c]
    print(f'  {c:12s} max|game-sim| {d:.3g}  (game peak |{peak[c]:.3g}|)' + (f'  at frame {i}' if d > 1e-4 else ''))
# fired velocities, every shot
fired = [(float(r['firedViewP']), float(r['firedViewY']), float(r['firedGunP']), float(r['firedGunY'])) for r in rows if int(r['shots']) == 1]
gw = max(max(abs(a - float(b)) for a, b in zip(f, s[5:9])) for f, s in zip(fired, shots))
print(f'  fired velocities, all {len(fired)} single-shot steps vs the game\'s {len(shots)} shots: max|d| {gw:.3g} deg/s')
