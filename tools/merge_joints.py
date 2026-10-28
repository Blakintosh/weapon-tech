"""Fold child joints into their parents: an xmodel's skin weights on the child move to the parent and the child is removed
from the model and from every anim given. For rigs with a joint pair per round (IW8 j_ammo_N + tag_ammo_N), where the pairs
put a viewmodel over the linker's bone limit ("Too many bones in model") and weapon_tech's ammo hide only needs j_ammo_*.

Only exact folds: each child has to sit on its parent at the model's bind pose and on every frame of every anim (within
--tol units, and the same in rotation), or nothing is written. Every file is backed up once as *.pre_jointmerge.bak.

Usage:
  merge_joints.py --child "^tag_ammo(_\\d+)?$" --model VIEW.xmodel_bin [--model ...] --anims "DIR/vm_gun_*.xanim_bin" [--exclude _pap_] [--write]
Without --write it only reports. A .xanim_export beside a .xanim_bin is rewritten too.
Requires numpy-free PyCoD (PYCOD_PATH = the folder containing the PyCoD package if it is not importable).
"""
import argparse, glob, math, os, re, shutil, sys
if os.environ.get("PYCOD_PATH"):
    sys.path.insert(0, os.environ["PYCOD_PATH"])
from PyCoD import xanim, xmodel


def local(po, pm, co, cm):
    """The child's offset and rotation in its parent's space (PyCoD matrices: rows are the world axes)."""
    d = [co[i] - po[i] for i in range(3)]
    lo = tuple(sum(d[k] * pm[r][k] for k in range(3)) for r in range(3))
    lm = tuple(tuple(sum(cm[r][k] * pm[c][k] for k in range(3)) for c in range(3)) for r in range(3))
    return lo, lm


def deviation(a, b):
    return max(math.dist(a[0], b[0]), 10 * max(abs(a[1][r][k] - b[1][r][k]) for r in range(3) for k in range(3)))


def backup(path):
    if not os.path.exists(path + ".pre_jointmerge.bak"):
        shutil.copy2(path, path + ".pre_jointmerge.bak")


def fold_model(m, child_re):
    """{child: parent} for the folded joints; m is changed in place."""
    names = [b.name for b in m.bones]
    fold = {i: m.bones[i].parent for i, n in enumerate(names) if child_re.match(n) and m.bones[i].parent >= 0}
    for c in fold:
        if any(b.parent == c for b in m.bones):
            raise SystemExit("%s has children of its own: not folded" % names[c])
    keep = [i for i in range(len(names)) if i not in fold]
    remap = {old: new for new, old in enumerate(keep)}
    for me in m.meshes:
        for v in me.verts:
            w = {}
            for bone, weight in v.weights:
                t = remap[fold.get(bone, bone)]
                w[t] = w.get(t, 0.0) + weight
            v.weights = sorted(w.items(), key=lambda x: -x[1])
    bones = [m.bones[i] for i in keep]
    for b in bones:
        if b.parent >= 0:
            b.parent = remap[b.parent]
    m.bones = bones
    return {names[c]: names[p] for c, p in fold.items()}


def main():
    ap = argparse.ArgumentParser(description="Fold child joints into their parents (see the module docstring).")
    ap.add_argument("--child", required=True, help="regex of the joints to fold into their parents")
    ap.add_argument("--model", action="append", required=True)
    ap.add_argument("--anims", action="append", default=[], help="glob of .xanim_bin files")
    ap.add_argument("--exclude", action="append", default=[], help="skip anims whose name contains this")
    ap.add_argument("--tol", type=float, default=0.01)
    ap.add_argument("--write", action="store_true")
    o = ap.parse_args()
    child_re = re.compile(o.child)

    models, fold = [], {}
    for path in o.model:
        m = xmodel.Model()
        m.LoadFile_Bin(path)
        by = {b.name: b for b in m.bones}
        bind = {b.name: local(m.bones[b.parent].offset, m.bones[b.parent].matrix, b.offset, b.matrix)
                for b in m.bones if child_re.match(b.name) and b.parent >= 0}
        before = len(m.bones)
        pairs = fold_model(m, child_re)
        for c, p in pairs.items():
            e = deviation(bind[c], ((0, 0, 0), ((1, 0, 0), (0, 1, 0), (0, 0, 1))))
            if e > o.tol:
                raise SystemExit("%s: %s is %.4f off %s at the bind pose: not an exact fold" % (os.path.basename(path), c, e, p))
            if fold.setdefault(c, p) != p:
                raise SystemExit("%s: %s has parent %s here, %s in another model" % (os.path.basename(path), c, p, fold[c]))
        models.append((path, m))
        print("%s: %d -> %d bones (%d folded)" % (os.path.basename(path), before, len(m.bones), len(pairs)))
        del by

    anims = sorted({f for g in o.anims for f in glob.glob(g) if not any(x in os.path.basename(f) for x in o.exclude)})
    loaded, worst = [], (0.0, "")
    for path in anims:
        a = xanim.Anim()
        a.LoadFile_Bin(path)
        idx = {p.name: i for i, p in enumerate(a.parts)}
        drop = [c for c in fold if c in idx]
        for fr in a.frames:
            for c in drop:
                p = fold[c]
                if p not in idx:
                    raise SystemExit("%s animates %s without its parent %s" % (os.path.basename(path), c, p))
                P, C = fr.parts[idx[p]], fr.parts[idx[c]]
                e = deviation(local(P.offset, P.matrix, C.offset, C.matrix), ((0, 0, 0), ((1, 0, 0), (0, 1, 0), (0, 0, 1))))
                if e > worst[0]:
                    worst = (e, "%s %s frame %d" % (os.path.basename(path), c, fr.frame))
        loaded.append((path, a, drop))
    print("%d anims; the folded joints leave their parents by at most %.5f (%s)" % (len(anims), worst[0], worst[1] or "-"))
    if worst[0] > o.tol:
        raise SystemExit("over --tol %g: not an exact fold, nothing written" % o.tol)

    most = max((len(a.parts) - len(d) for _, a, d in loaded), default=0)
    print("largest anim after the fold: %d parts" % most)
    if not o.write:
        print("(report only: pass --write)")
        return
    for path, m in models:
        backup(path)
        m.WriteFile_Bin(path)
    for path, a, drop in loaded:
        if not drop:
            continue
        keep = [i for i, p in enumerate(a.parts) if p.name not in drop]
        a.parts = [a.parts[i] for i in keep]
        for fr in a.frames:
            fr.parts = [fr.parts[i] for i in keep]
        backup(path)
        a.WriteFile_Bin(path)
        raw = path[:-len(".xanim_bin")] + ".xanim_export"
        if os.path.exists(raw):
            backup(raw)
            a.WriteFile_Raw(raw)
        chk = xanim.Anim()
        chk.LoadFile_Bin(path)
        assert [p.name for p in chk.parts] == [p.name for p in a.parts] and len(chk.frames) == len(a.frames), path
    print("written: %d model(s), %d anim(s)" % (len(models), sum(1 for _, _, d in loaded if d)))


if __name__ == "__main__":
    main()
