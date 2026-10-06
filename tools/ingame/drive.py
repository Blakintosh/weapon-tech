"""Scripted fire session against the running harness game (run from J:\Github\bo3-harness).
usage: python drive.py <out_dir> <tag>
Writes <out_dir>/<tag>_drive.json: every action with harness ms and wall clock, the state readouts, ping frame counts."""
import json, os, sys, time, re
sys.path.insert(0, os.environ.get('BO3H_REPO', r'J:\Github\bo3-harness'))
from bo3h.__main__ import load_session, con_next, wait_console
from bo3h.client import Client
out, tag = sys.argv[1], sys.argv[2]
s = load_session()
c = Client(s['pid'])
log = []
def ev(name, **kw):
    p = c.call('ping')
    log.append(dict(name=name, wall=time.time(), local=time.strftime('%H:%M:%S') + f'.{int((time.time()%1)*1000):03d}',
                    ms=p['ms'], frames=p['frames'], **kw))
def state(label):
    since = con_next(c)
    c.call('exec set repl_cmd state')
    _, ms, text = wait_console(c, r'repl: state', since, 10)
    ev('state', label=label, text=text)
def clip(n):
    since = con_next(c)
    c.call(f'exec set repl_cmd clip {n}')
    wait_console(c, r'repl: (done|error)', since, 10)
    ev('clip', n=n)
def fire(hold_ms, label):
    ev('fire_down', label=label, hold=hold_ms)
    c.call(f'kev 200 tap {hold_ms}')
    time.sleep(hold_ms / 1000 + 1.5)  # > the burst window (1.5 * 94 ms + 50 ms) and the springs settle
    ev('fire_done', label=label)
    state('after ' + label)

c.call('exec com_maxfps 144')
time.sleep(2.0)
ev('fps_probe_start'); time.sleep(3.0); ev('fps_probe_end')
state('start')
fire(30, 'hip tap')
fire(1700, 'hip burst 1')
clip(30); time.sleep(0.5)
fire(600, 'hip burst 2')
clip(30); time.sleep(0.5)
ev('ads_down'); c.call('kev 201 down'); time.sleep(1.2)
state('ads in')
fire(30, 'ads tap')
fire(1700, 'ads burst 1')
clip(30); time.sleep(0.5)
fire(600, 'ads burst 2')
ev('ads_up'); c.call('kev 201 up'); time.sleep(1.0)
state('end')
json.dump(log, open(f'{out}/{tag}_drive.json', 'w'), indent=1)
for e in log:
    print(e['name'], e['local'], e.get('label', ''), e.get('text', ''), e['frames'])
p0 = next(e for e in log if e['name'] == 'fps_probe_start'); p1 = next(e for e in log if e['name'] == 'fps_probe_end')
print('fps over probe: %.2f' % ((p1['frames'] - p0['frames']) / ((p1['ms'] - p0['ms']) / 1000)))
