"""Additives for weapon_tech's MW layers (bo3_mwlayers.h) from a gun's own BO3 anims: the sprint as additives over the idle
(mw_sprint=) and the per-hand attachment poses (mw_pose=).

The linker's type=additive subtracts frame 0 per bone, so an anim whose frame 0 is the reference pose plays back as the
delta from it.

  sprint   frame 0 = the idle's frame 0, then the gun's sprint_in / sprint_loop / sprint_out frames: in and loop play back
           as MW's walk_to_sprint and offset + loop; the out ends on the idle, so it lands on no offset.
  pose     MW plays an attachment config with the weapon's own clips and a one-frame pose on each hand (pose_l_<att>,
           pose_r_<stock>). A port that baked the pose into a separate clip set has it as the difference between that
           set's idle and the base idle. Left = the left arm and hand joints (j_*_le*), right = everything else that
           differs (the right arm and the gun, which hangs off the right hand). Each comes out as 3 frames: frame 0 the
           base idle, frames 1-2 the base idle with that side's joints from the attachment idle; the DLL holds the last frame.

Usage (anim names relative to <bo3>/xanim_export/<anim-dir>, no extension):
  gen_mw_layers.py sprint --idle IDLE [--idle2 IDLE2] --in IN --loop LOOP --out OUT --name STEM [--out-dir DIR] [--install]
      writes STEM_in_add, STEM_loop_add, STEM_out_add
  gen_mw_layers.py pose --base-idle IDLE --att-idle ATT_IDLE --name STEM [--min-deg 0.05] [--out-dir DIR] [--install]
      writes STEM_l and/or STEM_r (a side with no difference is skipped)
Every result is also checked by reading the .xanim_bin back. Add them to the anims GDT as "type" "additive" (gen_gdt
below does it from a template entry).
Requires numpy-free PyCoD (PYCOD_PATH = the folder containing the PyCoD package if it is not importable).
"""
import argparse, math, os, re, shutil, sys
if os.environ.get("PYCOD_PATH"):
    sys.path.insert(0, os.environ["PYCOD_PATH"])
try:
    from PyCoD import xanim
except ImportError:
    xanim = None

LEFT_JOINT = re.compile(r"^j_.*_le(_|$|\d)")  # j_shoulder_le, j_thumb_le_3, j_sleeve1_04_le, j_wristtwist4_le ...


def load(xa, rel):
    a = xanim.Anim()
    a.LoadFile_Bin(os.path.join(xa, rel + ".xanim_bin"))
    return a


def part(p):
    return xanim.FramePart(tuple(p.offset), [tuple(r) for r in p.matrix], tuple(p.scale))


def pose_of(anim, frame=0):
    return {p.name: anim.frames[frame].parts[i] for i, p in enumerate(anim.parts)}


def differs(a, b, min_deg, min_pos=1e-3):
    if math.dist(a.offset, b.offset) > min_pos:
        return True
    tr = sum(a.matrix[i][j] * b.matrix[i][j] for i in range(3) for j in range(3))
    return math.degrees(math.acos(max(-1.0, min(1.0, (tr - 1) / 2)))) > min_deg


def write(o, outdir, name, header):
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, name)
    o.WriteFile_Raw(base + ".xanim_export", header_message=header)
    o.WriteFile_Bin(base + ".xanim_bin")
    chk = xanim.Anim()
    chk.LoadFile_Bin(base + ".xanim_bin")
    assert [p.name for p in chk.parts] == [p.name for p in o.parts] and len(chk.frames) == len(o.frames), name
    return base


def new_anim(names, fps):
    o = xanim.Anim()
    o.framerate = fps
    o.version = 3
    o.parts = [xanim.PartInfo(n) for n in names]
    o.notes = []
    return o


def sprint_additive(xa, idle_rel, src_rel, name, outdir, idle2_rel=None):
    """frame 0 = the idle's frame 0 (parts the idle lacks: the second idle's, a dual wield gun's other hand, else the clip's
    own frame 0), then every frame of the clip."""
    idle, src = load(xa, idle_rel), load(xa, src_rel)
    names = [p.name for p in src.parts]
    ipose = pose_of(idle)
    if idle2_rel:
        for n, p in pose_of(load(xa, idle2_rel)).items():
            ipose.setdefault(n, p)
    o = new_anim(names, src.framerate)
    ref = xanim.Frame(0)
    ref.parts = [part(ipose[n]) if n in ipose else part(src.frames[0].parts[i]) for i, n in enumerate(names)]
    o.frames.append(ref)
    for k, f in enumerate(src.frames):
        nf = xanim.Frame(k + 1)
        nf.parts = [part(p) for p in f.parts]
        o.frames.append(nf)
    # the clip's hand notes, one frame later (frame 0 is the reference): an IW8 sprint takes a hand off the gun with them,
    # and weapon_tech's IK and pose layers read them off the additive
    # A hand whose notes run past the clip's last frame has stale ones (an 11-frame sprint in with ik_in at frame 74, left
    # from the longer clip it was cut from): all of that hand's notes are dropped, so the base clip's weight stands.
    hand = [n for n in src.notes if n.string.startswith(("ik_", "fingers_"))]
    last = len(src.frames) - 1
    stale = {n.string.rsplit("_", 2)[-2] for n in hand if not 0 <= n.frame <= last}
    o.notes = [xanim.Note(n.frame + 1, n.string) for n in hand if n.string.rsplit("_", 2)[-2] not in stale]
    if stale:
        print("%s: %s hand notes past the clip's end: dropped" % (name, "/".join(sorted(stale))))
    write(o, outdir, name, "// gen_mw_layers.py sprint: %s over %s (frame 0 = the idle)\n" % (os.path.basename(src_rel), os.path.basename(idle_rel)))
    missing = [n for n in names if n not in ipose]
    print("%s: %d parts, %d frames (+ the idle reference) at %g fps%s" % (name, len(names), len(src.frames), src.framerate,
          "; %d part(s) not in the idle" % len(missing) if missing else ""))
    return name


def pose_additives(xa, base_rel, att_rel, stem, outdir, min_deg):
    """STEM_l / STEM_r: frame 0 the base idle, frames 1-2 the base idle with that side's differing joints from the attachment idle."""
    base, att = load(xa, base_rel), load(xa, att_rel)
    names = [p.name for p in base.parts]
    bpose, apose = pose_of(base), pose_of(att)
    diff = [n for n in names if n in apose and differs(bpose[n], apose[n], min_deg)]
    sides = {"l": [n for n in diff if LEFT_JOINT.match(n)], "r": [n for n in diff if not LEFT_JOINT.match(n)]}
    made = {}
    for side, joints in sides.items():
        if not joints:
            continue
        take = set(joints)
        o = new_anim(names, base.framerate)
        for k in range(3):  # the posed frame twice: 2 frames load with a play rate of 0 (one past the frame-0 subtraction)
            fr = xanim.Frame(k)
            fr.parts = [part(apose[n]) if k and n in take else part(bpose[n]) for n in names]
            o.frames.append(fr)
        name = "%s_%s" % (stem, side)
        write(o, outdir, name, "// gen_mw_layers.py pose %s: %s - %s (%d joints)\n" % (side, os.path.basename(att_rel), os.path.basename(base_rel), len(joints)))
        made[side] = name
        print("%s: %d joint(s) posed (%s%s)" % (name, len(joints), ", ".join(joints[:5]), ", ..." if len(joints) > 5 else ""))
    if not made:
        print("%s: the attachment idle matches the base idle: no pose" % stem)
    return made


def install(xa, outdir, rel_dir, names):
    for n in names:
        for ext in (".xanim_export", ".xanim_bin"):
            dst = os.path.join(xa, rel_dir, n + ext)
            if os.path.exists(dst) and not os.path.exists(dst + ".pre_mwlayers.bak"):
                shutil.copy2(dst, dst + ".pre_mwlayers.bak")
            shutil.copy2(os.path.join(outdir, n + ext), dst)


def main():
    ap = argparse.ArgumentParser(description="MW layer additives (see the module docstring).")
    ap.add_argument("--bo3", default=os.environ.get("BO3_DIR"))
    ap.add_argument("--anim-dir", default="tbd")
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("sprint")
    for k in ("idle", "in", "loop", "out", "name"):
        s.add_argument("--" + k, required=True)
    s.add_argument("--idle2", help="a second idle for the parts the first lacks (a dual wield gun's left hand idle)")
    p = sub.add_parser("pose")
    for k in ("base-idle", "att-idle", "name"):
        p.add_argument("--" + k, required=True)
    p.add_argument("--min-deg", type=float, default=0.05)
    for x in (s, p):
        x.add_argument("--out-dir", default=os.path.join(os.getcwd(), "work"))
        x.add_argument("--install", action="store_true", help="copy into xanim_export beside the source (backs up *.pre_mwlayers.bak)")
    o = ap.parse_args()
    if not o.bo3 or not os.path.isdir(o.bo3):
        raise SystemExit("set the Black Ops III folder with --bo3 or BO3_DIR")
    if xanim is None:
        raise SystemExit("PyCoD is not importable (PYCOD_PATH)")
    xa = os.path.join(o.bo3, "xanim_export", o.anim_dir)
    outdir = os.path.abspath(o.out_dir)
    if o.cmd == "sprint":
        rel_dir = os.path.dirname(getattr(o, "in"))
        names = [sprint_additive(xa, o.idle, src, "%s_%s_add" % (os.path.basename(o.name), k), outdir, o.idle2)
                 for k, src in (("in", getattr(o, "in")), ("loop", o.loop), ("out", o.out))]
    else:
        rel_dir = os.path.dirname(o.base_idle)
        names = list(pose_additives(xa, o.base_idle, o.att_idle, os.path.basename(o.name), outdir, o.min_deg).values())
    if o.install:
        install(xa, outdir, rel_dir, names)
        print("installed:", ", ".join(names))


if __name__ == "__main__":
    main()
