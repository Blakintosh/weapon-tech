"""Sprint-pose additives for weapon_tech's sprint layer (sprint_layer=, bo3_sprintlayer.h): the sprint loop as a delta from
the idle, so it can be layered over a rechamber (or any base anim) while the player sprints.

MW2019+ ports compose the BO3 sprint loop over the idle (AutoPort's sprintCompose: idle + MW's sprint offset + its
cycle). The linker's type=additive subtracts frame 0 per bone, so an anim whose frame 0 is the idle pose and whose frames
1..N are the sprint loop plays back as sprint - idle, i.e. MW's offset + cycle: laid over a rechamber it gives what MW
shows (the bolt cycling with the gun in its sprint pose).

Out: <out>.xanim_export / .xanim_bin with the sprint loop's parts, frame 0 = the idle's frame 0 (parts the idle lacks
keep the sprint loop's own frame 0), then every sprint loop frame. The DLL plays frames 1..N as the cycle (frame 0, the
reference, is skipped).

Usage: python gen_sprint_additive.py [--bo3 <game dir>] [--anim-dir <subdir>] [--out <dir>] [--install]
                                     --job IDLE SPRINT_LOOP OUT [--job ...]
  Anim names are relative to <game dir>/xanim_export/<anim-dir> (default "tbd"), without extension, e.g.
  rex/dm_moscar/vm_rex_dm_moscar_kar_idle. Needs the .xanim_bin files there.
  --install  also copy the results into xanim_export (an existing file is backed up as *.pre_sprintadd.bak)
Add the result to the anims GDT as "type" "additive" (same model as the gun's other anims) and to the zone.
Requires numpy and PyCoD (set PYCOD_PATH to the folder containing the PyCoD package if it is not importable).
"""
import argparse, os, sys, shutil
if os.environ.get("PYCOD_PATH"):
    sys.path.insert(0, os.environ["PYCOD_PATH"])
try:
    from PyCoD import xanim
except ImportError:  # --help still works; main() reports it
    xanim = None


def load(xa, rel):
    a = xanim.Anim()
    a.LoadFile_Bin(os.path.join(xa, rel + ".xanim_bin"))
    return a


def copy_part(p):
    return xanim.FramePart(tuple(p.offset), [tuple(r) for r in p.matrix], tuple(p.scale))


def build(xa, outdir, idle_rel, loop_rel, out_rel):
    idle, loop = load(xa, idle_rel), load(xa, loop_rel)
    names = [p.name for p in loop.parts]
    ipose = {p.name: idle.frames[0].parts[i] for i, p in enumerate(idle.parts)}
    missing = [n for n in names if n not in ipose]
    o = xanim.Anim()
    o.framerate = loop.framerate
    o.version = 3
    o.parts = [xanim.PartInfo(n) for n in names]
    o.notes = []
    ref = xanim.Frame(0)
    ref.parts = [copy_part(ipose[n]) if n in ipose else copy_part(loop.frames[0].parts[i]) for i, n in enumerate(names)]
    o.frames.append(ref)
    for k, f in enumerate(loop.frames):
        nf = xanim.Frame(k + 1)
        nf.parts = [copy_part(p) for p in f.parts]
        o.frames.append(nf)
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, os.path.basename(out_rel))
    o.WriteFile_Raw(base + ".xanim_export",
                    header_message="// gen_sprint_additive.py: %s over %s (frame 0 = the idle)\n" % (os.path.basename(loop_rel), os.path.basename(idle_rel)))
    o.WriteFile_Bin(base + ".xanim_bin")
    chk = xanim.Anim()
    chk.LoadFile_Bin(base + ".xanim_bin")
    assert [p.name for p in chk.parts] == names and len(chk.frames) == len(o.frames)
    print(f"{os.path.basename(out_rel)}: {len(names)} parts, {len(o.frames)} frames ({len(loop.frames)} loop + the idle reference) at "
          f"{loop.framerate:g} fps" + (f"; {len(missing)} part(s) not in the idle kept their own frame 0: {', '.join(missing[:6])}" if missing else ""))
    return base


def main():
    ap = argparse.ArgumentParser(description="Sprint-pose additives (see the module docstring).")
    ap.add_argument("--bo3", default=os.environ.get("BO3_DIR"), help="Black Ops III folder (default: BO3_DIR)")
    ap.add_argument("--anim-dir", default="tbd", help="subfolder of xanim_export holding the anims (default: tbd)")
    ap.add_argument("--out", default=os.path.join(os.getcwd(), "work"), help="output folder (default: ./work)")
    ap.add_argument("--install", action="store_true", help="copy results into xanim_export (backs up *.pre_sprintadd.bak)")
    ap.add_argument("--job", nargs=3, action="append", required=True, metavar=("IDLE", "SPRINT_LOOP", "OUT"),
                    help="one additive to build (repeatable)")
    opt = ap.parse_args()
    if not opt.bo3 or not os.path.isdir(opt.bo3):
        raise SystemExit("set the Black Ops III folder with --bo3 <dir> or the BO3_DIR environment variable")
    if xanim is None:
        raise SystemExit("PyCoD is not importable: install the PyCoD package or set PYCOD_PATH to the folder containing it")
    xa = os.path.join(opt.bo3, "xanim_export", opt.anim_dir)
    for idle_rel, loop_rel, out_rel in opt.job:
        base = build(xa, os.path.abspath(opt.out), idle_rel, loop_rel, out_rel)
        if opt.install:
            for ext in (".xanim_export", ".xanim_bin"):
                dst = os.path.join(xa, out_rel + ext)
                if os.path.exists(dst) and not os.path.exists(dst + ".pre_sprintadd.bak"):
                    shutil.copy2(dst, dst + ".pre_sprintadd.bak")
                shutil.copy2(base + ext, dst)
            print("  installed", out_rel)


if __name__ == "__main__":
    main()
