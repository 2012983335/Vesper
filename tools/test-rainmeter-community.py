"""Regressions against unmodified community ZIPs; packages are supplied locally."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import shutil

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--packages', type=Path, required=True)
parser.add_argument('--work', type=Path, required=True)
parser.add_argument('--catalog', type=Path, default=ROOT / 'build/custom/bin/rainmeter_catalog.exe')
parser.add_argument('--library', type=Path, default=ROOT / 'build/custom/bin/rainmeter_library_check.exe')
args = parser.parse_args()
work = args.work.resolve()
work.mkdir(parents=True, exist_ok=False)
cases = {
    'Coreglow1_2_568.zip': ('32d1ed5ae788ef17784fb52c0f4a80eec1f632c4e895851d3d06987fe4b6cd6c', 2),
    'DMelopers-Block-HUD_Global.zip': ('037318fe828576b4f1561f4e6bb7a8d22007373849146a4ea61f03b2a23715b0', 278),
    'Minima_1.2.0.zip': ('4f8cc4e652cbacbbf82d9b3f2c4574824f6dcbcf661bb2bdd91f761901cc4c6d', 1),
    'Zappo_8942.zip': ('a3ca98c2ee69db8425b0797885026d40b3de83f1953c14b92ab09476099cc52b', 13),
}
failures = []
results = []
for name, (digest, count) in cases.items():
    source = (args.packages / name).resolve()
    assert hashlib.sha256(source.read_bytes()).hexdigest() == digest, f'Original package changed: {name}'
    # Preserve the long scratch path that failed with the real HUD package.
    scratch = work / name[:-4] / 'long-community-import-resources-and-variables'
    run = subprocess.run([str(args.catalog.resolve()), str(source), str(scratch), '--json'],
                         capture_output=True, timeout=60)
    (work / (name + '.stdout')).write_bytes(run.stdout)
    (work / (name + '.stderr')).write_bytes(run.stderr)
    if run.returncode:
        failures.append(f'{name}: archive reader exit {run.returncode}')
        continue
    skins = json.loads(run.stdout.decode('utf-8'))
    if len(skins) != count:
        failures.append(f'{name}: expected {count} original configs, got {len(skins)}')
    for skin in skins:
        if not skin['source'].startswith('Skins\\'):
            failures.append(f'{name}: selected package root includes outer ZIP wrapper')
            break
    if name.startswith('DMelopers'):
        helpers = [s for s in skins if any(p in s['source'] for p in
                   ('\\Replicas\\', '\\RuntimeDriver\\', '\\AnimationDriver\\',
                    '\\ItemImageAnimationDriver\\', '\\WebNowPlayingBridge\\', '\\Editor\\'))]
        if not helpers or any(not s['auxiliary'] for s in helpers):
            failures.append(f'{name}: background drivers/editor/replicas exposed as widgets')
        clock = [s for s in skins if s['source'].endswith('\\HUD\\Clock\\Clock.ini')]
        if len(clock) != 1 or clock[0]['auxiliary']:
            failures.append(f'{name}: actual clock incorrectly hidden')
        bootstrap = [s for s in skins if s['source'].endswith('\\Utilities\\Bootstrap\\ZPosBootstrap.ini')]
        if len(bootstrap) != 1 or not bootstrap[0]['auxiliary'] or not bootstrap[0]['layoutActive']:
            failures.append(f'{name}: startup layout/config was truncated or classified as a widget')
        controllers = [s for s in skins if '\\Mirror\\Controller\\' in s['source']]
        if not controllers or any(not s['auxiliary'] for s in controllers):
            failures.append(f'{name}: hidden mirror controller exposed as widget')
    if name.startswith('Zappo'):
        language = [s for s in skins if s['source'].endswith('\\Language\\Language.ini')]
        if len(language) != 1 or not language[0]['auxiliary']:
            failures.append(f'{name}: language settings exposed as widget')
    if name.startswith('Minima') and 'HWiNFO' not in skins[0].get('information', ''):
        failures.append(f'{name}: original sensor dependency notes missing')
    selected = next(s for s in skins if not s['auxiliary'])
    if name.startswith('DMelopers'):
        selected = clock[0]
    sandbox = work / name[:-4] / 'persist'
    saved = subprocess.run([str(args.library.resolve()), str(sandbox), 'save', selected['file'],
                            selected['root'], 'f0123456789abc10', selected['name']], capture_output=True, timeout=60)
    identifier = saved.stdout.decode(errors='replace').strip()
    if saved.returncode:
        failures.append(f'{name}: cannot persist original skin: {saved.stderr.decode(errors="replace")}')
    else:
        listed = subprocess.run([str(args.library.resolve()), str(sandbox), 'list', 'f0123456789abc10'],
                                capture_output=True, timeout=15)
        if listed.returncode or listed.stdout.decode().strip() != identifier:
            failures.append(f'{name}: binding missing in new process')
        package = sandbox / 'LocalAppData/Vesper/rainmeter-components' / identifier / 'session/package'
        # Inspect actual long-path files; engine support for these paths is tested separately.
        package = Path('\\\\?\\' + str(package))
        originals = [p for p in Path(selected['root']).rglob('*') if p.is_file()]
        changed = [str(p.relative_to(selected['root'])) for p in originals
                   if not (package / p.relative_to(selected['root'])).is_file() or
                   p.read_bytes() != (package / p.relative_to(selected['root'])).read_bytes()]
        if changed:
            failures.append(f'{name}: missing/changed resources: {changed[:5]}')
        results.append({'package': name, 'configs': len(skins), 'helpers': sum(s['auxiliary'] for s in skins),
                        'savedId': identifier, 'originalFilesCompared': len(originals), 'changedFiles': changed})
        if name.startswith('Zappo'):
            for key, value, valid in [('Latitude', '-33.8688', True), ('Longitude', '151.2093', True),
                                      ('APIKey', '0123456789abcdef0123456789abcdef', True),
                                      ('Latitude', '91', False), ('Longitude', '-181', False),
                                      ('APIKey', 'bad\n[Variables]', False)]:
                changed = subprocess.run([str(args.library.resolve()), str(sandbox), 'property',
                                          'f0123456789abc10', key, value], capture_output=True, timeout=15)
                if (changed.returncode == 0) != valid:
                    failures.append(f'{name}: weather property validation failed for {key}')
            settings = subprocess.run([str(args.library.resolve()), str(sandbox), 'properties',
                                       'f0123456789abc10'], capture_output=True, timeout=15).stdout.decode()
            if 'Latitude=-33.8688' not in settings or 'Longitude=151.2093' not in settings:
                failures.append(f'{name}: weather settings did not persist across processes')
            applied = work / name[:-4] / 'applied'
            shutil.copytree(package, applied / 'package')
            run = subprocess.run([str(args.library.resolve()), str(sandbox), 'apply',
                                  'f0123456789abc10', str(applied)], capture_output=True, timeout=15)
            raw = (applied / 'package/Skins/Zappo/@Resources/Variables.inc').read_bytes()
            text = raw.decode('utf-16' if raw.startswith(b'\xff\xfe') else 'utf-8-sig')
            if run.returncode or any(s not in text for s in ('Latitude=-33.8688', 'Longitude=151.2093',
                                                            'APIKey=0123456789abcdef0123456789abcdef')):
                failures.append(f'{name}: saved preferences did not reach the runtime INI')
    print(f'{name}: parsed {len(skins)} configs')
(work / 'result.json').write_text(json.dumps({'failures': failures, 'results': results}, indent=2), encoding='utf-8')
for failure in failures:
    print('FAIL:', failure)
raise SystemExit(bool(failures))
