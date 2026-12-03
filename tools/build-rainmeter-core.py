"""Build the pinned Rainmeter core with safe deferred skin refreshes (x64/x86)."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import urllib.request
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[1]
COMMIT = 'cbd528813fa72fd48fb946c0e994367ed1aca415'
SOURCE_SHA256 = '019f7e1193e2a02a85533c7c29a78d14cf9a6549d32111cf224d0593f8588620'
SOURCE_URL = 'https://codeload.github.com/rainmeter/rainmeter/zip/' + COMMIT


def cmake_source(source):
    ns = {'m': 'http://schemas.microsoft.com/developer/msbuild/2003'}
    lines = ['cmake_minimum_required(VERSION 3.20)', 'project(RainmeterPatched LANGUAGES C CXX RC)',
             'set(CMAKE_CXX_STANDARD 17)', 'set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)',
             'add_compile_definitions(UNICODE _UNICODE WIN32 _WINDOWS WINVER=0x0601 _WIN32_WINNT=0x0601 '
             '_WIN32_IE=0x0601 PSAPI_VERSION=1 _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN _HAS_EXCEPTIONS=0)',
             'add_compile_options(/utf-8 /wd4996)']

    def quoted(path):
        return '"${CMAKE_CURRENT_SOURCE_DIR}/' + path.relative_to(source).as_posix() + '"'

    for file in ('Common/Common.vcxproj', 'Library/Library_Lua.vcxproj', 'Library/Library_PCRE.vcxproj',
                 'Library/Library_Zlib.vcxproj', 'Library/Library_Taglib.vcxproj', 'Library/Library.vcxproj'):
        project = source / file
        xml = ET.parse(project).getroot()
        name = project.stem
        sources = []
        for item in xml.findall('m:ItemGroup/m:ClCompile', ns) + xml.findall('m:ItemGroup/m:ResourceCompile', ns):
            if any(e.tag.endswith('ExcludedFromBuild') and e.text in ('true', '$(ExcludeTests)') for e in item):
                continue
            sources.append(quoted(project.parent / item.attrib['Include'].replace('\\', '/')))
        lines.append('add_library(' + name + (' SHARED\n' if name == 'Library' else ' STATIC\n') + '\n'.join(sources) + ')')
        includes = [quoted(project.parent)]
        defines = []
        for node in xml.findall('m:ItemDefinitionGroup/m:ClCompile/m:AdditionalIncludeDirectories', ns):
            includes += [quoted(project.parent / p.replace('\\', '/')) for p in node.text.split(';') if p and '$' not in p and '%' not in p]
        for node in xml.findall('m:ItemDefinitionGroup/m:ClCompile/m:PreprocessorDefinitions', ns):
            defines += [p for p in node.text.split(';') if p and '$' not in p and '%' not in p]
        lines.append('target_include_directories(' + name + ' PRIVATE ' + ' '.join(dict.fromkeys(includes)) + ')')
        lines.append('target_compile_definitions(' + name + ' PRIVATE ' + ' '.join(dict.fromkeys(defines)) + ')')
        if name in ('Common', 'Library'):
            lines.append('target_precompile_headers(' + name + ' PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/' +
                         (project.parent / 'StdAfx.h').relative_to(source).as_posix() + '>")')
    lines += ['set_target_properties(Library PROPERTIES OUTPUT_NAME Rainmeter PREFIX "")',
              'target_link_options(Library PRIVATE "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/Library/Exports.def" /DEBUG)',
              'target_link_libraries(Library PRIVATE Common Library_Lua Library_PCRE Library_Zlib Library_Taglib '
              'Bcrypt Wintrust comctl32 dwmapi Wininet UxTheme Winmm gdiplus Iphlpapi ws2_32 PowrProf netapi32 Ntdll '
              'shlwapi d3d11 d2d1 dwrite windowscodecs Version Imagehlp Urlmon psapi dxguid Rpcrt4 wlanapi Wtsapi32 '
              'ole32 oleaut32 uuid advapi32 crypt32 user32 gdi32 shell32 comdlg32)']
    return '\n'.join(lines) + '\n'


def write_if_changed(file, data):
    if not file.exists() or file.read_bytes() != data:
        file.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--arch', choices=['x64', 'x86'], required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--compiler', required=True)
    parser.add_argument('--cmake', default='cmake')
    parser.add_argument('--include')
    parser.add_argument('--libraries')
    args = parser.parse_args()
    cache = ROOT / '.tmp/rainmeter-core'
    cache.mkdir(parents=True, exist_ok=True)
    archive = cache / 'upstream.zip'
    if not archive.exists():
        urllib.request.urlretrieve(SOURCE_URL, archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != SOURCE_SHA256:
        raise ValueError('Upstream Rainmeter source hash mismatch')
    source = cache / args.arch / COMMIT
    source.mkdir(parents=True, exist_ok=True)
    if not (source / 'Library/Skin.cpp').exists():
        with zipfile.ZipFile(archive) as package:
            for entry in package.infolist():
                name = entry.filename.partition('/')[2]
                if not name or entry.is_dir():
                    continue
                target = (source / name).resolve()
                if not target.is_relative_to(source.resolve()):
                    raise ValueError('Invalid upstream source path')
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(package.read(entry))
    for name in ('Skin.cpp', 'Skin.h', 'TrayIcon.cpp', 'Net.cpp'):
        write_if_changed(source / 'Library' / name, (ROOT / 'vendor/rainmeter/core' / name).read_bytes())
    # Upstream includes legacy Windows-1252 files. Preserve their characters on Chinese Windows.
    for file in source.rglob('*'):
        if file.suffix.lower() not in ('.cpp', '.c', '.h', '.rc'):
            continue
        raw = file.read_bytes()
        if raw.startswith((b'\xff\xfe', b'\xfe\xff')):
            continue
        normalized = raw.replace(b'\r\r\n', b'\n').replace(b'\r\n', b'\n').replace(b'\r', b'\n')
        try:
            normalized.decode('utf-8-sig')
        except UnicodeDecodeError:
            normalized = normalized.decode('cp1252').encode('utf-8')
        write_if_changed(file, normalized)
    version = ('#pragma once\n#define FILEVER 4,5,28,3936\n#define PRODUCTVER FILEVER\n'
               '#define STRFILEVER "4.5.28.3936"\n#define STRPRODUCTVER STRFILEVER\n'
               '#define APPVERSION L"4.5.28"\n#define RAINMETER_VERSION 4005028\n'
               '#define STRCOPYRIGHT "2026 Rainmeter Team"\nconst int revision_number = 3936;\n')
    write_if_changed(source / 'Version.h', version.encode())
    write_if_changed(source / 'CMakeLists.txt', cmake_source(source).encode())
    environment = dict(os.environ)
    if args.include:
        environment['INCLUDE'] = args.include
    if args.libraries:
        environment['LIB'] = args.libraries
    build = cache / args.arch / 'build'
    subprocess.run([args.cmake, '-S', str(source), '-B', str(build), '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
                    '-DCMAKE_CXX_COMPILER=' + args.compiler, '-DCMAKE_C_COMPILER=' + args.compiler], env=environment, check=True)
    subprocess.run([args.cmake, '--build', str(build), '--parallel', '6'], env=environment, check=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(build / 'Rainmeter.dll', args.output)
    if args.arch == 'x64':
        destination = args.output.parent / 'Source/Core'
        destination.mkdir(parents=True, exist_ok=True)
        (source / 'README.Vesper.txt').write_text(
            'Upstream commit: ' + COMMIT + '\nVesper changes: defer refresh while updates/refreshes are executing; '
            'clear the action context before disposing sections; suppress tray registration in private Vesper workers; '
            'report HTTP error status codes without logging request URLs. '
            'Legacy source encoding normalized to UTF-8.\n'
            'Build in an MSVC x64/x86 developer shell: cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release\n'
            'cmake --build build --parallel 6\n', encoding='utf-8')
        with zipfile.ZipFile(destination / 'source.zip', 'w', zipfile.ZIP_DEFLATED) as package:
            for file in sorted(source.rglob('*')):
                if file.is_file():
                    package.writestr(file.relative_to(source).as_posix(), file.read_bytes())


if __name__ == '__main__':
    main()
