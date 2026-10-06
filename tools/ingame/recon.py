"""Reconstructed comparison for an UNMODIFIED weapon_tech.dll run (only the shipped perf_hotlog=1 lines).
usage: recon.py <weapon_tech.log> <tag>_drive.json <keys.txt> <tag> [--patterns]
Timeline rebuilt from what the game exposes:
  frame dt  constant, 1 / the harness's frame rate (ping frame counter over the 3 s probe at com_maxfps 144)
  shots     the logged 'kick shot' lines (shots 1-3, 10, 20: their log times), the shots between them interpolated by shot
            number, the ones after the last logged shot extrapolated at the burst's mean cadence; the burst's round count
            from the harness state readouts (clip before - clip after)
  ADS       0, then a 0.261 s linear ramp from the drive's ADS press (the ramp measured frame by frame in session B), 1 after
  clock     the log's local time stamps (ms) map 1:1 onto the sim clock, the first sim step at the first shot - 1 s
Compared: every periodic 'kickAngles' line (cg kickAngles = the view spring angles of that frame) and 'wop' line, at
the sim step nearest the line's time stamp."""
import re, sys, os, json, csv, subprocess, datetime
log, drive, keys, tag = sys.argv[1:5]
pat = '--patterns' in sys.argv
here = os.getcwd()  # outputs go to the working folder
sim = os.environ.get('SIMDIR', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build', 'sim'))
def ts(s):
    h, m, x = s.split(':'); return int(h) * 3600 + int(m) * 60 + float(x)
D = json.load(open(drive))
p0 = next(e for e in D if e['name'] == 'fps_probe_start'); p1 = next(e for e in D if e['name'] == 'fps_probe_end')
fps = (p1['frames'] - p0['frames']) / ((p1['ms'] - p0['ms']) / 1000); dt = 1 / fps
# round counts per burst from the state readouts
clip, counts = None, []
for e in D:
    if e['name'] == 'state': c = int(re.search(r'clip=(\d+)', e['text']).group(1))
    if e['name'] == 'clip': c = e['n']
    if e['name'] == 'fire_down': before = c
    if e['name'] == 'state' and e['label'].startswith('after '): counts.append(before - c)
    if e['name'] in ('state', 'clip'): clip = c
ads_down = ts(next(e for e in D if e['name'] == 'ads_down')['local'])
ads_up = ts(next(e for e in D if e['name'] == 'ads_up')['local'])
L = open(log, errors='replace').read().splitlines()
shots = [(ts(l[:12]), int(m.group(1))) for l in L for m in [re.search(r'kick shot (\d+) ads', l)] if m]
bursts = []
for t, n in shots:
    if n == 1: bursts.append({})
    bursts[-1][n] = t
assert len(bursts) == len(counts), (len(bursts), counts)
times = []
for b, n in zip(bursts, counts):
    known = sorted(b.items()); first, last = known[0], known[-1]
    cad = (last[1] - first[1]) / (last[0] - first[0]) if len(known) > 1 else 0.08
    for k in range(1, n + 1):
        lo = max((x for x in known if x[0] <= k), key=lambda x: x[0]); hi = min((x for x in known if x[0] >= k), default=None, key=lambda x: x[0])
        times.append(lo[1] + (k - lo[0]) * ((hi[1] - lo[1]) / (hi[0] - lo[0]) if hi and hi[0] != lo[0] else cad))
def ads_at(t):
    if t < ads_down: return 0.0
    return min(1.0, (t - ads_down) / 0.261) if t < ads_up + 0.05 else 1.0  # held until the end of the drive in practice
t0 = times[0] - 1.0; t = t0; k = 0; steps = []; stept = []
end = ts(L[-1][:12]) if re.match(r'\d\d:', L[-1]) else times[-1] + 2
while t < times[-1] + 1.5:
    t += dt; n = 0
    while k < len(times) and times[k] <= t + 1e-9: n += 1; k += 1
    steps.append(f'{dt:.9g},{ads_at(t):.9g},{n}\n'); stept.append(t)
open(os.path.join(here, f'{tag}_recon_steps.csv'), 'w').write(''.join(steps))
out = os.path.join(here, f'{tag}_recon_sim.csv')
subprocess.run([os.path.join(sim, 'weapon_tech_sim_test.exe'), os.path.join(sim, 'weapon_tech_sim.dll'), '--timeline', keys, out,
                os.path.join(here, f'{tag}_recon_steps.csv')], check=True, capture_output=True)
rows = list(csv.DictReader(open(out)))
import bisect
def at(t):
    i = min(range(max(0, bisect.bisect_left(stept, t) - 1), min(len(stept), bisect.bisect_left(stept, t) + 1)), key=lambda j: abs(stept[j] - t))
    return rows[i]
K = [(ts(l[:12]), float(m.group(1)), float(m.group(2))) for l in L for m in [re.search(r'kickAngles pitch (\S+) yaw (\S+)', l)] if m]
W = [(ts(l[:12]), [float(x) for x in m.groups()]) for l in L for m in [re.search(r'wop ads (\S+) gunAng (\S+) (\S+) (\S+) gunOrg (\S+) (\S+) (\S+) viewAng (\S+) (\S+) (\S+) viewOrg (\S+) (\S+) (\S+)', l)] if m]
print(f'{tag}: fps {fps:.2f} (dt {dt*1000:.2f} ms), bursts {counts}, {len(times)} shots, {len(steps)} steps; {len(K)} kickAngles lines, {len(W)} wop lines')
dp = [abs(float(at(t)['viewKickP']) - p) for t, p, y in K]; dy = [abs(float(at(t)['viewKickY']) - y) for t, p, y in K]
pk = max(abs(p) for t, p, y in K)
import statistics as st
print(f'  kickAngles pitch: max|d| {max(dp):.2f}  median {st.median(dp):.2f}  (game |pitch| up to {pk:.2f})')
print(f'  kickAngles yaw:   max|d| {max(dy):.2f}  median {st.median(dy):.2f}')
with open(os.path.join(here, f'{tag}_recon_table.csv'), 'w') as f:
    f.write('time,game_pitch,sim_pitch,game_yaw,sim_yaw\n')
    for t, p, y in K: r = at(t); f.write(f'{t - t0:.3f},{p:.2f},{float(r["viewKickP"]):.2f},{y:.2f},{float(r["viewKickY"]):.2f}\n')
if pat:
    names = ['ads', 'gunAngP', 'gunAngY', 'gunAngR', 'gunOrgF', 'gunOrgL', 'gunOrgU', 'viewAngP', 'viewAngY', 'viewAngR', 'viewOrgF', 'viewOrgL', 'viewOrgU']
    cols = ['ads', 'wopGunAngP', 'wopGunAngY', 'wopGunAngR', 'wopGunOrgF', 'wopGunOrgL', 'wopGunOrgU', 'wopViewAngP', 'wopViewAngY', 'wopViewAngR', 'wopViewOrgF', 'wopViewOrgL', 'wopViewOrgU']
    for n, c, i in zip(names, cols, range(13)):
        d = [abs(float(at(t)[c]) - v[i]) for t, v in W]; g = max(abs(v[i]) for t, v in W)
        print(f'  wop {n:8s} max|d| {max(d):.2f} median {st.median(d):.2f} (game peak {g:.2f})')
