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
    g.run(120, input=f"0k{gun.fire}+,12k{gun.fire}-", until="weapon_state == 9")
    a = g.run(40, input="0k201+", probes=["ads", "node.11.weight", "node.108.weight", "node.11.time", "node.108.time"], must=False)
    g.run(80, input="0k201-,5k201+,17k201-", must=False)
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


RETICLE = "model.hudItems.reticle."


def settings(g, more, off=()):
    """The module anew with the pack's settings and these lines."""
    from pathlib import Path
    text = (lops.GAME / "mods" / "zm_bo7_weapons" / "weapon_tech" / "weapon_tech.cfg").read_text(errors="replace")
    file = Path(g.dir) / "home" / "weapon_tech.cfg"
    file.write_text(text + "\n" + more + "\n")
    g.hot(settings=file)


def bones(g, *names):
    probes = [f"bone.{n}.{p}" for n in names for p in ("forward", "left", "up")]
    v = g.look(*probes)
    return {n: [v[f"bone.{n}.{p}"] for p in ("forward", "left", "up")] for n in names}


def far(a, b):
    return sum((x - y) ** 2 for x, y in zip(a, b)) ** 0.5


def test_crosshair_values(g):
    """what the game would draw comes to the HUD's scripts, and theirs takes over"""
    gun = lops.Gun(g, GUN)
    gun.take()
    gun.quiet()
    names = [RETICLE + n for n in ("visible", "sideVisible", "sideOffset", "spread", "isReloading", "useLUI")]
    rest = list(g.look(*names).values())
    assert rest[0] == rest[1] == rest[5] == 1 and rest[3] == 0 and rest[4] == 0, rest
    a = g.run(60, input="0k200+,59k200-", probes=names)["rows"]
    assert max(r[3] for r in a) > 0.05 and max(r[2] for r in a) > rest[2] + 1, (rest, a[-1])
    gun.prepare("reload")
    a = g.run(100, input=gun.start("reload"), probes=names)["rows"]
    assert a[-1][4] == 1, a[-1]
    gun.quiet()
    a = g.run(80, input="0k201+,12k201-", probes=[RETICLE + "visible", RETICLE + "scale", "ads"], must=False)["rows"]
    g.run(80, input="0k201+,12k201-", must=False)
    assert a[-1][2] == 1 and a[-1][0] == 0 and min(r[1] for r in a) < 0.8, a[-1]


def test_inspect_tells_the_hud(g):
    gun = lops.Gun(g, GUN)
    gun.take()
    gun.quiet()
    assert g.look("model.hudItems.weaponTech.inspecting")["model.hudItems.weaponTech.inspecting"] == 0
    a = [r[0] for r in g.run(60, input="0k105+,12k105-", probes=["model.hudItems.weaponTech.inspecting"], must=False)["rows"]]
    assert a[-1] == 1, a[::10]
    gun.quiet()
    g.run(600, until="model.hudItems.weaponTech.inspecting == 0")


def test_gesture_moves_the_left_arm_only(g):
    gun = lops.Gun(g, GUN)
    gun.take()
    clip = [a for a in gun.record("reload")["anims"] if "reload" in a][0]
    gun.quiet()
    hands = ("j_wrist_le", "j_wrist_ri", "tag_weapon")
    rest = bones(g, *hands)
    settings(g, f"[features]\ngestures = on\n[gestures]\nenable = 1\ndebug = 1\ntest = play {clip} rhand=none blend=0.1")
    most = {h: 0 for h in hands}
    for _ in range(40):
        g.run(8)
        now = bones(g, *hands)
        most = {h: max(most[h], far(rest[h], now[h])) for h in hands}
    g.hot(undo=True)
    assert most["j_wrist_le"] > 4, most
    assert most["j_wrist_ri"] < 0.6 and most["tag_weapon"] < 0.6, most


def test_grenade_past_the_gun(g):
    """with a gesture for it, the gun stays in the hands while a grenade is thrown"""
    gun = lops.Gun(g, GUN)
    gun.take()
    clip = [a for a in gun.record("reload")["anims"] if "reload" in a][0]
    settings(g, f"[gestures]\ndebug = 1\ngesture_offhand = frag_grenade,throw={clip},model=wpn_t7_grenade_frag_world")
    g.gsc('p = GetPlayers()[0]; w = GetWeapon("frag_grenade"); p GiveWeapon(w); p SetWeaponAmmoClip(w, 4);')
    g.ms(300)
    gun.quiet()
    idle = {n["anim"] for n in g.tree() if n.get("anim")}
    states, trees = set(), []
    a = g.run(20, input="0k103+,14k103-", probes=["weapon_state"], must=False)["rows"]
    for _ in range(20):
        states |= {r[0] for r in g.run(5, probes=["weapon_state"], must=False)["rows"]}
        trees.append([n["anim"] for n in g.tree() if n.get("anim") and n["shown"] > 0.1])
    g.hot(undo=True)
    assert states - {0}, "no grenade was thrown"
    assert not [t for t in trees for x in t if "grenade" in x or "frag" in x], trees
    assert any(clip in t for t in trees), trees[:6]


def test_scope_values(g):
    gun = lops.Gun(g, GUN)
    gun.take()
    settings(g, f"[features]\nscope_lui = on\n[scope_lui]\nweapon = {GUN}_zm,JokrScopeReticle,3,512")
    gun.quiet()
    names = ["model.hudItems.scopeReticle." + n for n in ("active", "slot", "size", "ammoInClip", "adsFraction")]
    a = g.run(80, input="0k201+,12k201-", probes=names, must=False)["rows"]
    g.run(80, input="0k201+,12k201-", must=False)
    g.hot(undo=True)
    assert a[-1] == [1, 3, 512, gun.size, 1], a[-1]


def test_gun_stays_at_a_fixed_field_of_view(g):
    gun = lops.Gun(g, GUN)
    gun.take()
    gun.quiet()
    own = g.look("gun.forward")["gun.forward"]
    settings(g, "[features]\nvmfov = 100")
    gun.quiet()
    pinned = g.look("gun.forward")["gun.forward"]
    g.hot(undo=True)
    assert abs(pinned - own) > 1, (own, pinned)


def shots(g, gun, keys):
    """ms between two shots while the trigger is held"""
    gun.full()
    r = g.run(180, input=keys, probes=["clip"], must=False)["rows"]
    g.run(5, input=f"0k{gun.fire}-")
    at = [i for i in range(1, len(r)) if r[i][0] < r[i - 1][0]]
    return (at[-1] - at[1]) * gun.step / (len(at) - 2)


def test_aimed_rate_of_fire(g):
    gun = lops.Gun(g, GUN)
    gun.take()
    settings(g, f"[features]\nads_fire_scale = on\n[ads_fire_scale]\nads_fire_scale = {GUN}_zm,2")
    hip = shots(g, gun, f"60k{gun.fire}+")
    aimed = shots(g, gun, f"0k201+,12k201-,60k{gun.fire}+")
    g.run(80, input="0k201+,12k201-", must=False)
    g.hot(undo=True)
    assert 1.8 < aimed / hip < 2.2, (hip, aimed)
