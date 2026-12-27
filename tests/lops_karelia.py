"""weapon-tech's features that only Karelia uses: lops up --map zm_karelia --profile anim; lops test tests/lops_karelia.py"""
import lops

GUN = "ar_accurate_kar"


def begin(g):
    """The map waits in a menu of its own; then the player stands where 700 units to the east are free."""
    if not getattr(g, "karelia", False):
        g.exec("set karelia_autostart skip")
        g.gsc('level flag::wait_till("karelia_start_game"); wait 5; level.player_out_of_playable_area_monitor = false;', using=["scripts/shared/flag_shared"], timeout_ms=40000)
        g.exec("ai_disableSpawn 1")
        g.karelia = True
    gun = lops.Gun(g, GUN)
    gun.take()
    g.go(177, -956, 40, -11)
    g.ms(500)
    gun.quiet()
    return gun


def nodes(g, keys, frames, *wanted):
    rows = g.run(frames, input=keys, probes=["speed"] + [f"node.{n}.weight" for n in wanted], must=False)["rows"]
    g.run(3, input="0k119-,0k160-,0k99-")
    return rows


def test_hands_on_the_gun(g):
    """IK holds the left hand where the gun has its place for it"""
    begin(g)
    v = g.look(*[f"bone.{b}.{p}" for b in ("j_wrist_le", "tag_ik_loc_le") for p in ("forward", "left", "up")])
    v = list(v.values())
    assert max(abs(a - b) for a, b in zip(v[:3], v[3:])) < 0.5, v


def test_sprint_and_slide_layers(g):
    """MW's sprint lies over the run and makes way for a slide, which plays its way in, its loop and its way out"""
    begin(g)
    rows = nodes(g, "0k119+,2k160+,80k99+,110k99-", 220, 198, 187, 188, 191)
    assert rows[70][1] == 1 and max(rows[70][2:]) == 0, rows[70]
    during = [r for r in rows[90:] if r[1] == 0]
    at = [next((i for i, r in enumerate(rows) if r[n] > 0.95), None) for n in (2, 3, 4)]
    assert during and None not in at and at == sorted(at), at


def test_scope_view(g):
    """the second view: the main view keeps its own field of view, and the gun is pulled back"""
    begin(g)
    gun = lops.Gun(g, "sniper_india_kar_upgraded")
    gun.take()
    gun.quiet()
    a = g.run(120, input="0k201+,12k201-", probes=["ads", "gun.forward"], must=False)["rows"]
    g.run(80, input="0k201+,12k201-", must=False)
    assert a[-1][0] == 1 and abs(a[-1][1] + 2) < 0.1, a[-1]  # back=-2
