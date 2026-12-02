"""Exercise an original RMSKIN with a private Rainmeter process and capture bridge.
This development harness does not install or advertise Vesper compatibility.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import zipfile
import uuid
import math
import wave


def stage_package(package, destination):
    total = 0
    with zipfile.ZipFile(package) as archive:
        entries = archive.infolist()
        if len(entries) > 10000:
            raise ValueError('Package contains more than 10000 entries')
        for entry in entries:
            target = (destination / entry.filename.replace('\\', '/')).resolve()
            if not target.is_relative_to(destination):
                raise ValueError('Package path escapes its directory')
            total += entry.file_size
            if entry.file_size > 128 * 1024 * 1024 or total > 512 * 1024 * 1024:
                raise ValueError('Package exceeds extraction limits')
            if entry.is_dir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(entry) as source, target.open('wb') as output:
                    shutil.copyfileobj(source, output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--rainmeter', type=Path, default=Path('build/custom/bin/runtime/rainmeter/Rainmeter.exe'))
    parser.add_argument('--audio-test', action='store_true', help='Play a low-volume frequency sweep while testing AudioLevel')
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--config', required=True)
    parser.add_argument('--variant', required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--build', type=Path, default=Path('build/custom/bin'))
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    # Reusing an active instance's folder would attach to the wrong process.
    destination = work / 'package'
    if destination.exists():
        raise ValueError('Use a fresh work directory for each test')
    destination.mkdir()
    stage_package(args.package, destination)
    engine = work / 'engine'
    engine.mkdir()
    source = args.rainmeter.resolve().parent
    for name in ['Rainmeter.exe', 'Rainmeter.dll', 'Rainmeter.exe.config']:
        shutil.copy2(source / name, engine / name)
    for name in ['Plugins', 'Languages', 'Defaults']:
        if (source / name).is_dir():
            shutil.copytree(source / name, engine / name)
    # Preserve package-provided plugins of the matching process architecture.
    pe = (engine / 'Rainmeter.exe').read_bytes()
    architecture = '32bit' if struct.unpack_from('<H',pe,struct.unpack_from('<I',pe,60)[0]+4)[0] == 0x14c else '64bit'
    for plugin in (destination / 'Plugins' / architecture).glob('*.dll'):
        (engine / 'Plugins').mkdir(exist_ok=True)
        shutil.copy2(plugin, engine / 'Plugins' / plugin.name)
    shutil.copy2(source / 'Plugins' / 'VesperCapture.dll', engine / 'Plugins' / 'VesperCapture.dll')
    prefix = uuid.uuid4().hex
    output = work / 'frames'
    bridge = output / 'bridge'
    bridge.mkdir(parents=True)
    skins = destination / 'Skins'
    selected = (skins / args.config.replace('\\', '/') / args.variant).resolve()
    if not selected.is_relative_to(skins.resolve()) or selected.suffix.lower() != '.ini':
        raise ValueError('Invalid skin selection')
    raw = selected.read_bytes()
    encoding = 'utf-16' if raw.startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8-sig' if raw.startswith(b'\xef\xbb\xbf') else 'utf-8'
    text = raw.decode(encoding)
    if '[VesperCaptureBridge]' in text:
        raise ValueError('Bridge section name already used by package')
    selected.write_text(text + '\n[VesperCaptureBridge]\nMeasure=Plugin\nPlugin=VesperCapture\nCapturePrefix=' + prefix + '\n', encoding=encoding)
    settings = destination / 'Rainmeter.ini'
    settings.write_text('[Rainmeter]\nVesperFramePrefix=' + prefix + '\nSkinPath=' + str(skins) + '\\\nLogging=1\nDisableVersionCheck=1\n', encoding='utf-16')
    command = [str((args.build / 'rainmeter_probe.exe').resolve()), str(engine / 'Rainmeter.exe'),
               str(settings), args.config.replace('/', '\\'), args.variant, str(output)]
    if args.audio_test:
        import winsound
        audio = work / 'audio-stimulus.wav'
        with wave.open(str(audio), 'wb') as output_audio:
            output_audio.setparams((1, 2, 44100, 0, 'NONE', 'not compressed'))
            samples = (int(1400 * math.sin(index * 2 * math.pi * (220 if index < 132300 else 880) / 44100))
                       for index in range(44100 * 8))
            output_audio.writeframes(b''.join(struct.pack('<h', value) for value in samples))
        winsound.PlaySound(str(audio), winsound.SND_FILENAME | winsound.SND_ASYNC)
    try:
        result = subprocess.run(command, capture_output=True, text=True, timeout=30)
    finally:
        if args.audio_test:
            winsound.PlaySound(None, 0)
    frames = []
    for file in sorted(output.glob('*-*.bmp')):
        data = file.read_bytes()
        offset = struct.unpack_from('<I', data, 10)[0]
        width, height = struct.unpack_from('<ii', data, 18)
        pixels = data[offset:]
        frames.append({'file': str(file), 'width': width, 'height': abs(height),
                       'sha256': hashlib.sha256(data).hexdigest(),
                       'nonBlackPixels': sum(max(pixels[i:i+3]) > 15 for i in range(0, len(pixels), 4))})
    log = (destination / 'Rainmeter.log').read_bytes()
    log = log.decode('utf-16' if log.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig',errors='replace')
    warnings = [line for line in log.splitlines() if 'WARN (' in line or 'ERRO (' in line]
    report = {'package': str(args.package.resolve()), 'config': args.config, 'variant': args.variant,
              'architecture': architecture, 'warningsAndErrors': warnings,
              'exitCode': result.returncode, 'stdout': result.stdout, 'stderr': result.stderr, 'frames': frames}
    (work / 'report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False, indent=2))
    if result.returncode or len(frames) < 4 or not all(frame['nonBlackPixels'] for frame in frames) or any('ERRO (' in line for line in warnings):
        raise SystemExit('Native rendering test failed; inspect report and Rainmeter.log')


if __name__ == '__main__':
    main()
