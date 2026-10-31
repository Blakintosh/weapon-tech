"""Which frame's spring angles does the camera show? For every frame where the view spring is live, the pitch/yaw the
engine handed ViewAxisHook (minus the aim, 0 / 90) against the spring angles written by this frame's and the previous
frame's anim hook. usage: viewlag.py <weapon_tech.log>"""
import re, sys
fr = []
for l in open(sys.argv[1], errors='replace'):
    if 'SIMCMP frame' in l:
        m = re.search(r'vk=(\S+),(\S+)', l); fr.append({'vk': (float(m.group(1)), float(m.group(2)))})
    elif 'SIMCMP viewin' in l: fr[-1]['in'] = [float(x) for x in re.search(r'in=(\S+)', l).group(1).split(',')]
q = 360 / 65536
live = [i for i in range(1, len(fr)) if fr[i]['vk'] != (0.0, 0.0) or fr[i - 1]['vk'] != (0.0, 0.0)]
for name, j in (('this frame', 0), ('previous frame', 1)):
    e = [max(abs(fr[i]['in'][0] - fr[i - j]['vk'][0]), abs(fr[i]['in'][1] - 90 - fr[i - j]['vk'][1])) for i in live]
    print(f"  camera vs spring of {name:14s}: max |d| {max(e):.4f} deg, frames beyond one angle quantum ({q:.4f}): {sum(x > q + 1e-6 for x in e)} of {len(e)}")
