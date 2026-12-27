"""weapon-tech's features in LibreOps3 on a real pack: lops up --mod zm_bo7_weapons --profile anim; lops test tests/lops_features.py"""
import lops

GUN = "cobra_bo7_wt"  # wtInterrupt4 = reload,interruptible|0.79


def reload_with(g, gun, keys):
    """ms from the start of a reload to its end, or to the state that cuts it short"""
    gun.prepare("reload")
    g.run(6, input=gun.start("reload"), until="weapon_state == 12", must=False)
    g.run(100, until="weapon_state == 12")
    a = g.run(500, until="weapon_state != 12", input=keys)
    return a["frames"] * gun.step


def test_fire_cuts_a_reload_short(g):
    """not before the rounds are in, and not later than the point that its settings name"""
    gun = lops.Gun(g, GUN)
    gun.take()
    whole = reload_with(g, gun, "")
    g.run(300, until="weapon_state == 0")
    cut = reload_with(g, gun, f"0k{gun.fire}+")
    clip = g.state()["clip"]
    g.run(5, input=f"0k{gun.fire}-")
    assert clip >= gun.size - 1, clip
    assert 0.7 * whole < cut < 0.9 * whole, (cut, whole)


def test_nothing_pending_nothing_cut(g):
    """a reload that nobody interrupts takes its whole time"""
    gun = lops.Gun(g, GUN)
    gun.take()
    r = gun.record("reload")
    assert r["ended"] and abs(r["ms"] - 2560) <= 100, r["ms"]


def test_stock_past_1023(g):
    """the client sees all rounds, not only as many as ten bits hold"""
    lops.Gun(g, GUN).take()
    g.ammo(5, 5000)
    g.ms(300)
    assert g.state()["stock"] == 5000, g.state()["stock"]
    g.ammo(5, 100)


def test_hip_and_aimed_rechamber_blend(g):
    """aiming in the middle of a bolt: both clips play, by how far it is aimed, and at the same time of the clip"""
    gun = lops.Gun(g, "corso_bo7_wt")
    gun.take()
    gun.quiet()
    g.run(60, input=f"0k{gun.fire}+,6k{gun.fire}-", until="weapon_state == 9")
    a = g.run(40, input="0k201+", probes=["ads", "node.11.weight", "node.108.weight", "node.11.time", "node.108.time"], must=False)
    g.run(3, input="0k201-")
    both = [r for r in a["rows"] if r[0] and 0.2 < r[0] < 0.8 and r[1] and r[2]]
    assert both, a["rows"][::4]
    assert all(abs(r[2] - r[0]) < 0.1 and abs(r[3] - r[4]) < 0.02 for r in both), both[:4]


def slide(g):
    """the fastest and the speed at each frame, from the moment the key goes down in a sprint"""
    g.go(203, -256, 5, 0)
    g.ms(400)
    a = g.run(260, input="0k119+,2k160+,60k99+,90k99-", probes=["speed"], must=False)
    g.run(5, input="0k119-,0k160-,0k99-")
    g.ms(1200)
    return [r[0] for r in a["rows"][60:]]


def test_slide(g):
    """MW's slide has no push at the start; without it the game has its own again. On zm_repl"""
    from pathlib import Path
    g.gsc("p = GetPlayers()[0]; p AllowSlide(true); p AllowSprint(true);")
    own = slide(g)
    file = Path(g.dir) / "home" / "weapon_tech.cfg"
    file.write_text("[features]\nslide = on\n[slide]\ndebug = 1\n")
    g.hot(settings=file)
    mw = slide(g)
    g.hot(undo=True)
    assert max(own) > 400, max(own)
    assert max(mw) < 300 and min(mw[:110]) > 110, (max(mw), min(mw[:110]))
    assert abs(max(slide(g)) - max(own)) < 5
