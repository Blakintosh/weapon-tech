"""Session E: ADS transitions while the springs move (hip/ADS spring choice at 0.5, gun spring lerp, kick-set switch
at ads >= 0.0001, tilt lerp). usage: python drive_e.py <out_dir>"""
import json, os, sys, time
sys.path.insert(0, os.environ.get('BO3H_REPO', r'J:\Github\bo3-harness'))
from bo3h.__main__ import load_session, con_next, wait_console
from bo3h.client import Client
c = Client(load_session()['pid'])
def cmd(t):
    since = con_next(c); c.call(f'exec set repl_cmd {t}'); return wait_console(c, r'repl: (state|done|error)', since, 10)[2]
c.call('exec com_maxfps 144'); time.sleep(1.5)
print(cmd('state'))
c.call('kev 200 tap 1500')            # hip burst; ADS pressed 400 ms in, released 1100 ms in
time.sleep(0.4); c.call('kev 201 down'); time.sleep(0.7); c.call('kev 201 up'); time.sleep(2.0)
print(cmd('state')); cmd('clip 30'); time.sleep(0.5)
c.call('kev 201 tap 450'); time.sleep(0.15); c.call('kev 200 tap 600')   # fire through an ADS in-and-out
time.sleep(2.0)
print(cmd('state'))
