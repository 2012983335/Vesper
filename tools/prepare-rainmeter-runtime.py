"""Prepare the pinned official Rainmeter engine at build time, without running its installer."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import re
import struct
import subprocess
import urllib.request

VERSION = '4.5.28.3936'
URL = 'https://github.com/rainmeter/rainmeter/releases/download/v4.5.28.3936/Rainmeter-4.5.28.exe'
SHA256 = 'de6e010f8c28882bc28dcd8f319c899f34dfddec51e1e4dd4e7a23f68ebfe14d'
SOURCE = 'https://github.com/rainmeter/rainmeter/archive/refs/tags/v4.5.28.3936.zip'
ROOT = Path(__file__).resolve().parents[1]


def machine(file):
    data = file.read_bytes()
    if len(data) < 64 or data[:2] != b'MZ':
        return 0
    offset = struct.unpack_from('<I', data, 60)[0]
    if offset + 6 > len(data) or data[offset:offset+4] != b'PE\0\0':
        return 0
    return struct.unpack_from('<H', data, offset+4)[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sevenzip', type=Path, required=True)
    args = parser.parse_args()
    cache = ROOT / '.tmp/rainmeter-official' / VERSION
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / 'Rainmeter-4.5.28.exe'
    if not archive.exists():
        urllib.request.urlretrieve(URL, archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA256:
        raise ValueError('Official engine download hash does not match the pinned version')
    unpacked = cache / 'unpacked-both'
    if unpacked.exists():
        if unpacked.is_symlink() or not unpacked.resolve().is_relative_to(cache.resolve()):
            raise ValueError('Unexpected extraction path')
        shutil.rmtree(unpacked)
    # NSIS uses the same names for x86 and x64. Preserve both and select by PE machine.
    subprocess.run([str(args.sevenzip.resolve()), 'x', '-y', '-aou', '-o' + str(unpacked), str(archive)], check=True)
    license_url = 'https://raw.githubusercontent.com/rainmeter/rainmeter/v' + VERSION + '/LICENSE'
    license_text = urllib.request.urlopen(license_url).read()
    manifest = {'version': VERSION, 'download': URL, 'archiveSha256': SHA256, 'source': SOURCE}
    for arch, code in [('x64', 0x8664), ('x86', 0x14c)]:
        destination = ROOT / 'vendor/rainmeter/runtime' / arch
        if destination.is_symlink() or not destination.resolve().is_relative_to(ROOT.resolve()):
            raise ValueError('Unexpected runtime destination')
        if destination.exists():
            shutil.rmtree(destination)
        destination.mkdir(parents=True)
        for name in ['Rainmeter.exe', 'Rainmeter.dll']:
            candidates = [file for file in unpacked.glob('*')
                          if re.sub(r'_\d+(?=\.)', '', file.name) == name and machine(file) == code]
            if len(candidates) != 1:
                raise ValueError('Cannot identify ' + arch + ' ' + name)
            shutil.copy2(candidates[0], destination / name)
        shutil.copy2(unpacked / 'Rainmeter.exe.config', destination / 'Rainmeter.exe.config')
        for name in ['Languages', 'Defaults']:
            shutil.copytree(unpacked / name, destination / name)
        (destination / 'Plugins').mkdir()
        for file in (unpacked / 'Plugins').glob('*.dll'):
            if machine(file) == code:
                shutil.copy2(file, destination / 'Plugins' / re.sub(r'_\d+(?=\.)', '', file.name))
        (destination / 'LICENSE.txt').write_bytes(license_text)
        (destination / 'SOURCE.txt').write_text('Rainmeter ' + VERSION + ' ' + arch + '\nCorresponding source: ' + SOURCE +
            '\nVesper builds a patched UsageMonitor separately; corresponding source accompanies the runtime in Source/UsageMonitor.\n', encoding='utf-8')
        manifest['files' if arch == 'x64' else 'x86Files'] = {
            str(file.relative_to(destination)).replace('\\', '/'): hashlib.sha256(file.read_bytes()).hexdigest()
            for file in sorted(destination.rglob('*')) if file.is_file()}
        print('Prepared bundled official Rainmeter runtime at ' + str(destination))
    (ROOT / 'vendor/rainmeter/manifest.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
