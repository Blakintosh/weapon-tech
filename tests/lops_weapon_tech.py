"""weapon-tech in LibreOps3: lops up --profile anim; lops test tests/lops_weapon_tech.py"""


def test_magazine_follows_the_rounds(g):
    """each shot moves the bullet layer one frame"""
    g.give("pi_decho_iw9")
    g.ammo(7, 0)
    seen = []
    for left in range(6, 0, -1):
        g.run(200, until=f"clip == {left}", input="0k200+,4k200-")
        g.run(200, until="weapon_state == 0")
        seen.append(g.look("node.196.time")["node.196.time"])
    assert all(abs(t - (k + 1) / 7) < 0.01 for k, t in enumerate(seen)), seen


def test_slide_locks_when_empty(g):
    """the slide stays back on an empty gun, seen on the bone itself"""
    g.give("pi_decho_iw9")
    g.gsc('GetPlayers()[0] TakeWeapon(GetWeapon("pistol_standard"));')  # else the game changes to it as soon as this one is empty
    g.ammo(2, 0)
    g.ms(500)
    closed = g.look("node.193.weight")
    assert closed["node.193.weight"] == 0, closed
    g.run(200, until="clip == 1", input="0k200+,4k200-")
    g.run(200, until="weapon_state == 0")
    g.run(200, until="node.193.weight > 0.99", input="0k200+,4k200-")
    assert g.look("clip")["clip"] == 0


def test_slide_lock_ends_with_the_reload(g):
    g.give("pi_decho_iw9")
    g.ammo(1, 7)
    g.run(300, until="clip == 0", input="0k200+,4k200-")
    g.run(800, until="clip == 7")
    g.run(400, until="weapon_state == 0")
    assert g.look("node.193.weight")["node.193.weight"] < 0.01


def test_kick_climbs_and_comes_back(g):
    """the camera climbs in a burst and settles after it"""
    g.give("ar_malima_iw9")
    g.ammo(12, 0)
    g.ms(600)
    a = g.run(400, until="clip == 0", input="0k200+", probes=["kick.pitch", "node.195.weight"])["rows"]
    assert min(r[0] for r in a) < -0.5, "no climb"
    assert max(r[1] for r in a) > 0.9, "no recoil layer"
    g.ms(1500)
    assert abs(g.look("kick.pitch")["kick.pitch"]) < 0.1, g.look("kick.pitch")
