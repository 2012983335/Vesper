"""Exercise the actual archive reader and converter, using only E-drive fixtures."""
import io
import argparse
import pathlib
import struct
import subprocess
import tempfile
import time
import xml.etree.ElementTree as ET
import zipfile
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--exe', type=pathlib.Path, default=ROOT / 'build/custom/bin/animelogon_tests.exe')
parser.add_argument('--refract', type=pathlib.Path, help='Optional original Refract RMSKIN; never bundled with the tests')
args = parser.parse_args()
EXE = args.exe.resolve()
(ROOT / '.tmp').mkdir(exist_ok=True)


def archive(entries):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, 'w', zipfile.ZIP_DEFLATED) as package:
        for name, data in entries.items():
            package.writestr(name, data)
    return stream.getvalue()


def png(width=2, height=2, striped=False):
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    header = struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)
    row = b''.join(bytes([255, 0, 0, 255] if x % 2 else [0, 0, 255, 255]) for x in range(width)) if striped else bytes([255, 0, 0, 128]) * width
    rows = (b'\0' + row) * height
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b'')


clock = '''[Rainmeter]
@Include=#@#variables.inc
[ClockMeasure]
Measure=Time
Format=%H:%M
[Decoration]
Meter=Image
ImageName=#@#background.png
W=120
H=60
X=0
Y=0
[Clock]
Meter=String
MeasureName=ClockMeasure
Text=%1
X=60
Y=12
StringAlign=Center
FontSize=#Size#
FontColor=#Ink#
'''
plugin = '[Data]\nMeasure=Plugin\nPlugin=AudioLevel\n[Visual]\nMeter=Shape\n'


with tempfile.TemporaryDirectory(prefix='rainmeter-e2e-', dir=ROOT / '.tmp') as temporary:
    folder = pathlib.Path(temporary)
    assert folder.resolve().is_relative_to((ROOT / '.tmp').resolve())
    skin = archive({
        'Skins/Test/Clock/main.ini': clock,
        'Skins/Test/Spectrum/main.ini': plugin,
        'Skins/Test/@Resources/variables.inc': '[Variables]\nSize=24\nInk=120,200,255,220\n',
        'Skins/Test/@Resources/background.png': png(),
        'Skins/Test/Plugins/unexecuted.exe': b'fixture only',
        'RMSKIN.ini': '[rmskin]\nName=Fixture\n',
    })
    packages = {'direct.rmskin': skin, 'nested.zip': archive({'Demo.rmskin': skin})}
    for name, contents in packages.items():
        source = folder / name
        source.write_bytes(contents)
        scratch = folder / (name + '-out')
        result = subprocess.run([str(EXE), '--rainmeter-probe', str(source), str(scratch)], capture_output=True, timeout=8)
        assert result.returncode == 0, result.stdout + result.stderr
        doc = ET.parse(scratch / 'converted.xml')
        image = doc.find('./panel/image')
        assert image is not None and image.get('width') == '2'
        assert image.get('display-width') == '1.1111'
        assert '{time.hour}' in (scratch / 'converted.xml').read_text()
        assert not list(scratch.rglob('*.exe'))
        print(name, 'clock, include variables and alpha decoration converted')

    large = clock.replace('[Clock]\n', '[SecondDecoration]\nMeter=Image\nImageName=#@#background.png\n[Clock]\n')
    source = folder / 'decorations.rmskin'
    source.write_bytes(archive({
        'Skins/Test/Clock/main.ini': large,
        'Skins/Test/@Resources/variables.inc': '[Variables]\nSize=24\nInk=120,200,255,220\n',
        'Skins/Test/@Resources/background.png': png(60, 60, True),
    }))
    scratch = folder / 'large-out'
    result = subprocess.run([str(EXE), '--rainmeter-probe', str(source), str(scratch)], capture_output=True, timeout=8)
    assert result.returncode == 0, result.stdout + result.stderr
    assert len(ET.parse(scratch / 'converted.xml').findall('./panel/image')) == 1
    assert '{time.hour}' in (scratch / 'converted.xml').read_text()
    print('Oversized decorations omitted while clock text survives')

    for name, contents in {
        'escape.zip': archive({'../escape.ini': clock}),
        'plugin.rmskin': archive({'Skins/Test/main.ini': plugin}),
        'unknown-script.rmskin': archive({
            'Skins/Test/main.ini': '[Data]\nMeasure=Script\nScriptFile=textclock.lua\n[MeterData]\nMeter=String\nMeasureName=Data\n',
            'Skins/Test/textclock.lua': 'while true do end',
        }),
        'corrupt.zip': b'not a zip archive',
        'too-many.zip': archive({f'ignored/{i}.txt': b'x' for i in range(4200)}),
        'huge-text.zip': archive({'Skins/Test/main.ini': 'x' * 600000}),
        'recursive.zip': archive({'a.zip': archive({'b.zip': archive({'c.zip': archive({'d.zip': skin})})})}),
    }.items():
        source = folder / name
        source.write_bytes(contents)
        result = subprocess.run([str(EXE), '--rainmeter-probe', str(source), str(folder / (name + '-out'))], capture_output=True, timeout=8)
        assert result.returncode == 3, result.stdout + result.stderr
        assert not (folder / 'escape.ini').exists()
        print(name, 'correctly refused')

    started = time.monotonic()
    result = subprocess.run([str(EXE), '--rainmeter-probe', str(folder / 'nested.zip'), str(folder / 'cancelled'), '1'], capture_output=True, timeout=5)
    assert result.returncode == 3, result.stdout + result.stderr
    assert time.monotonic() - started < 5
    print('Cancellation ended the archive child promptly')

    if args.refract:
        # Stage an ASCII path because the probe uses a UTF-8 command line entry point.
        source = folder / 'refract.rmskin'
        source.write_bytes(args.refract.read_bytes())
        scratch = folder / 'refract-out'
        result = subprocess.run([str(EXE), '--rainmeter-probe', str(source), str(scratch)], capture_output=True, timeout=10)
        assert result.returncode == 0, result.stdout + result.stderr
        clocks = []
        words = []
        for converted in scratch.glob('converted-*.xml'):
            doc = ET.parse(converted)
            texts = doc.findall('./panel/line/text')
            if any('{time.words.en.lead}' in text.get('value', '') for text in texts):
                assert len(doc.findall('./panel')) == 3
                assert any('{time.words.en.tail}' in text.get('value', '') for text in texts)
                words.append(converted)
            if any('{time.hour}' in text.get('value', '') for text in texts):
                assert any(text.get('color') == '#41BF86FF' for text in texts)
                assert doc.find('./panel/image') is not None
                assert '#UNRESOLVED#' not in converted.read_text(encoding='utf-8')
                clocks.append(converted)
        assert len(clocks) == 4, result.stdout
        assert len(words) == 1, result.stdout
        assert result.stdout.count(b' omitted=\r\n') >= 4, result.stdout
        print('Original Refract: four digital clocks and the native Text Clock convert without omitted meters or empty hit areas')
