"""Build the bundled UsageMonitor null-table fix from its corresponding source."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PACKAGES = [
    ('roslyn', 'microsoft.net.compilers.toolset', '4.8.0', '37333f4f1e2ce55e621355d6da651dc23d4cb5f94a8f76b9478816e87f110ad9'),
    ('ildasm', 'runtime.win-x64.microsoft.netcore.ildasm', '6.0.0', 'ba31145fa0df0acf2ba9bada17111582551a22b3c582f76f84bb0d0ba0e93599'),
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--arch', choices=['x64','x86'], default='x64')
    args = parser.parse_args()
    cache = ROOT / '.tmp/rainmeter-build-tools'
    cache.mkdir(parents=True, exist_ok=True)
    for folder, name, version, digest in PACKAGES:
        archive = cache / (name + '.' + version + '.nupkg')
        if not archive.exists():
            urllib.request.urlretrieve('https://api.nuget.org/v3-flatcontainer/' + name + '/' + version + '/' + archive.name, archive)
        if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
            raise ValueError('Build-tool package hash mismatch: ' + name)
        if not (cache / folder).exists():
            with zipfile.ZipFile(archive) as package:
                package.extractall(cache / folder)
    compiler = cache / 'roslyn/tasks/net472/csc.exe'
    ildasm = cache / 'ildasm/runtimes/win-x64/native/ildasm.exe'
    framework = Path(os.environ['WINDIR']) / ('Microsoft.NET/Framework64' if args.arch=='x64' else 'Microsoft.NET/Framework') / 'v4.0.30319'
    source = ROOT / 'vendor/rainmeter/usagemonitor'
    work = cache / ('usagemonitor-' + args.arch)
    work.mkdir(exist_ok=True)
    subprocess.run([str(compiler), '/nologo', '/target:exe', '/out:' + str(work / 'DllExporter.exe'),
                    '/reference:' + str(framework / 'Microsoft.Build.Utilities.v4.0.dll'), str(source / 'DllExporter.cs')], check=True)
    subprocess.run([str(compiler), '/nologo', '/target:library', '/platform:' + args.arch, '/define:X64' if args.arch=='x64' else '/define:X86', '/optimize+',
                    '/out:' + str(work / 'UsageMonitor.dll'), str(source / 'UsageMonitor.cs'),
                    str(source / 'RainmeterAPI.cs'), str(source / 'AssemblyInfo.cs')], check=True)
    environment = dict(os.environ, VESPER_ILDASM=str(ildasm), VESPER_ILASM=str(framework / 'ilasm.exe'))
    subprocess.run([str(work / 'DllExporter.exe'), 'Release', args.arch, str(work) + os.sep, 'UsageMonitor.dll'], env=environment, check=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes((work / 'UsageMonitor.dll').read_bytes())


if __name__ == '__main__':
    main()
