"""Verify x64 host -> automatically selected x86 engine/plugin -> lock-screen raster renderer."""
import argparse
from pathlib import Path
import struct
import subprocess


def machine(file):
    data=file.read_bytes()
    return struct.unpack_from('<H',data,struct.unpack_from('<I',data,60)[0]+4)[0]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=Path('build/custom'))
    parser.add_argument('--work',type=Path,required=True)
    args=parser.parse_args()
    work=args.work.resolve()
    if work.exists():
        raise ValueError('Use a fresh work directory')
    build=args.build.resolve()
    fixture=build/'rainmeter-x86-fixture/package'
    plugin=fixture/'Plugins/32bit/VesperX86Fixture.dll'
    assert machine(plugin)==0x14c
    assert machine(build/'bin/rainmeter_relay_check.exe')==0x8664
    result=subprocess.run([str(build/'bin/rainmeter_library_check.exe'),str(work),'save',
        str(fixture/'Skins/Check/check.ini'),str(fixture),'default','X86 regression'],capture_output=True,text=True,check=True)
    identity=result.stdout.strip()
    assert len(identity)==16 and all(c in '0123456789abcdef' for c in identity)
    engine=work/'LocalAppData/Vesper/rainmeter-components'/identity/'session/engine'
    assert machine(engine/'Rainmeter.exe')==0x14c
    assert machine(engine/'Plugins/VesperCapture.dll')==0x14c
    subprocess.run([str(build/'bin/rainmeter_relay_check.exe'),str(work),'default',str(work/'rendered')],check=True,timeout=30)
    assert (work/'rendered/0.bmp').read_bytes()!=(work/'rendered/1.bmp').read_bytes()
    print('Synthetic x86 fixture execution, dynamic pixels, cross-bitness protocol and offscreen renderer: passed; real Windows lock screen unverified')


if __name__=='__main__':
    main()
