"""Pack the BO3MT release bundle from the build and kit trees (gscode-installer docs/release-contract.md).

    python tools/pack_bo3mt.py <X.Y.Z>          -> dist/weapon-tech-<X.Y.Z>-win-x64.zip
    python tools/pack_bo3mt.py --verify <zip>   re-reads a bundle and checks it against its packed manifest

The zip is laid out like the BO3 folder (no top-level folder). Its root holds weapon-tech.json: components.json with
`version` filled in and every glob expanded to concrete paths, each with its size and SHA-256 (a packed
`bo3mt.components/1` manifest, which the installer reads and checks every file against). A glob that matches nothing,
a missing source, a PDB or a test artifact fails the pack, as the installer's own expansion would.
"""
import hashlib
import json
from pathlib import Path
import re
import sys
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
RELEASE = 'weapon-tech'
MANIFEST = f'{RELEASE}.json'
# Shipped by name from build outputs; everything else comes from kit/ by glob.
SOURCES = {
    'weapon_tech.dll': 'build/weapon_tech.dll',
    'weapon_tech.cfg': 'kit/weapon_tech.cfg',
    'wt_cfgdump.exe': 'build/wt_cfgdump.exe',
    'extension.json': 'kit/apex/extension.json',
    'weapon_tech_sim.dll': 'build/sim/weapon_tech_sim.dll',
}
FORBIDDEN = re.compile(r'(\.pdb|\.ilk|\.lib|\.exp|\.obj|_test\.exe|timeline_.*\.csv)$', re.I)
FIXED_TIME = (2020, 1, 1, 0, 0, 0)  # reproducible archives: same inputs, same bytes


def bundle_name(version):
    if not re.fullmatch(r'\d+\.\d+\.\d+', version):
        raise SystemExit(f'{version!r} is not X.Y.Z (the installer parses <release>-X.Y.Z-win-x64.zip)')
    return f'{RELEASE}-{version}-win-x64.zip'


def collect(component):
    kit = ROOT / 'kit'
    files = {}
    for entry in component['files']:
        if 'glob' in entry:
            hits = [s for s in sorted(kit.glob(entry['glob'])) if s.is_file()]
            if not hits:
                raise SystemExit(f'components.json: {entry["glob"]} matches nothing under kit/')
            for source in hits:
                files[source.relative_to(kit).as_posix()] = source
        else:
            path = entry['path']
            name = Path(path).name
            if name not in SOURCES:
                raise SystemExit(f'components.json: no build/kit source known for {path}')
            files[path] = ROOT / SOURCES[name]
    for path, source in files.items():
        if FORBIDDEN.search(path):
            raise SystemExit(f'{path} is a debug or test artifact and must not ship')
        if not source.is_file():
            raise SystemExit(f'{source} not found (build first)')
    return files


def pack(version):
    name = bundle_name(version)
    manifest = json.loads((ROOT / 'components.json').read_text(encoding='utf8'))
    if manifest.get('schema') != 'bo3mt.components/1':
        raise SystemExit(f'components.json schema is {manifest.get("schema")!r}, not bo3mt.components/1')
    manifest['version'] = version
    component, = manifest['components']
    files = collect(component)

    dist = ROOT / 'dist'
    dist.mkdir(exist_ok=True)
    component['files'] = []
    archive = dist / name
    temporary = archive.with_name(archive.name + '.tmp')
    with ZipFile(temporary, 'w', ZIP_DEFLATED) as out:
        for path, source in files.items():
            data = source.read_bytes()
            out.writestr(ZipInfo(path, FIXED_TIME), data, ZIP_DEFLATED)
            component['files'].append(dict(path=path, size=len(data), sha256=hashlib.sha256(data).hexdigest()))
        encoded = (json.dumps(manifest, indent=2) + '\n').encode('utf8')
        out.writestr(ZipInfo(MANIFEST, FIXED_TIME), encoded, ZIP_DEFLATED)
    temporary.replace(archive)
    print(f'Wrote {archive} ({version}, {len(files)} files)')
    verify(archive)
    return archive


def verify(archive):
    """Every entry but the manifest is listed with its exact size and SHA-256, and every listed file is present."""
    archive = Path(archive)
    problems = []
    with ZipFile(archive) as z:
        entries = {i.filename: i for i in z.infolist() if not i.is_dir()}
        if MANIFEST not in entries:
            raise SystemExit(f'{archive.name}: no {MANIFEST} at the root')
        manifest = json.loads(z.read(MANIFEST))
        if manifest.get('schema') != 'bo3mt.components/1':
            problems.append(f'schema {manifest.get("schema")!r}')
        expected = archive.name.removeprefix(f'{RELEASE}-').removesuffix('-win-x64.zip')
        if manifest.get('version') != expected:
            problems.append(f'version {manifest.get("version")!r} != {expected!r} from the file name')
        listed = {}
        for c in manifest['components']:
            for f in c['files']:
                if set(f) - {'path', 'size', 'sha256', 'source'} or not {'path', 'size', 'sha256'} <= set(f):
                    problems.append(f'not a packed entry: {f}')
                    continue
                listed[f['path']] = f
        for path, f in listed.items():
            if path not in entries:
                problems.append(f'{path} listed but not in the zip')
                continue
            data = z.read(path)
            digest = hashlib.sha256(data).hexdigest()
            ok = len(data) == f['size'] and digest == f['sha256']
            print(f'  {"ok " if ok else "BAD"} {digest}  {len(data):>8}  {path}')
            if not ok:
                problems.append(f'{path}: size/SHA-256 mismatch')
        for path in entries:
            if path != MANIFEST and path not in listed:
                problems.append(f'{path} in the zip but not in {MANIFEST}')
            if FORBIDDEN.search(path):
                problems.append(f'{path} is a debug or test artifact')
    if problems:
        raise SystemExit(f'{archive.name} failed verification:\n  ' + '\n  '.join(problems))
    print(f'Verified {archive.name}: {len(listed)} files match {MANIFEST}')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--verify':
        verify(sys.argv[2])
    elif len(sys.argv) == 2:
        pack(sys.argv[1])
    else:
        raise SystemExit(__doc__)
