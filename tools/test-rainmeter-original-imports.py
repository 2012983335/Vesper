"""Check original user packages through Vesper's production reader and persistence code.
This does not exercise the native file picker or the secure Windows lock desktop.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import zipfile
import shutil

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--packages',type=Path,required=True)
parser.add_argument('--work',type=Path,required=True)
parser.add_argument('--build',type=Path,default=Path('build/custom/bin'))
args=parser.parse_args()
work=args.work.resolve();work.mkdir(parents=True,exist_ok=False)
build=args.build.resolve()
records=[]
def run(tool,*arguments,success=True):
    result=subprocess.run([str(build/(tool+'.exe')),*map(str,arguments)],capture_output=True,timeout=40)
    record={'command':[tool,*map(str,arguments)],'exit':result.returncode,
            'stdout':result.stdout.decode('utf-8',errors='replace'),'stderr':result.stderr.decode('utf-8',errors='replace')}
    records.append(record)
    (work/'commands.json').write_text(json.dumps(records,ensure_ascii=False,indent=2),encoding='utf-8')
    assert (result.returncode==0)==success,record
    return result.stdout.decode('ascii',errors='replace').strip()

selections={
    'Bento.rmskin':'Skins/Bento/Grid/Grid.ini',
    'SystemFetch_1.1.rmskin':'Skins/SystemFetch/RAM/RAM.ini',
    'refract_suite_1_1_by_smithxtt.rmskin':'Skins/Refract/Text Clock/clock.ini',
    'visbubble_round_visualizer_for_rainmeter.rmskin':'Skins/VisBubble/Wave.ini',
}
report=[]
for index,(name,selected) in enumerate(selections.items()):
    source=args.packages/name
    original=source.read_bytes();digest=hashlib.sha256(original).hexdigest()
    folder=work/('中文 路径 '+str(index));folder.mkdir()
    package=folder/name;package.write_bytes(original)
    scan=folder/'scan';scan.mkdir()
    run('rainmeter_catalog',package,scan)
    root=scan/'skins';store=folder/'store'
    ids=[run('rainmeter_library_check',store,'save',root/selected,root,'default',name) for _ in range(2)]
    assert len(set(ids))==2
    # Each invocation is a fresh process: no in-memory entries can make restart pass.
    assert set(run('rainmeter_library_check',store,'list','default').splitlines())==set(ids)
    copied=store/'LocalAppData/Vesper/rainmeter-components'/ids[0]/'session/package'
    with zipfile.ZipFile(source) as archive:
        files=[entry for entry in archive.infolist() if not entry.is_dir()]
        for entry in files:
            saved=copied/entry.filename.replace('\\','/')
            assert saved.read_bytes()==archive.read(entry),entry.filename
    run('rainmeter_library_check',store,'save',root/'missing.ini',root,'default','missing',success=False)
    assert set(run('rainmeter_library_check',store,'list','default').splitlines())==set(ids)
    run('rainmeter_library_check',store,'copy','default','aaaaaaaaaaaaaaaa')
    run('rainmeter_library_check',store,'remove-theme','default')
    assert len(run('rainmeter_library_check',store,'list','aaaaaaaaaaaaaaaa').splitlines())==2
    assert (copied/selected).is_file()
    run('rainmeter_library_check',store,'move','aaaaaaaaaaaaaaaa','bbbbbbbbbbbbbbbb')
    assert len(run('rainmeter_library_check',store,'list','bbbbbbbbbbbbbbbb').splitlines())==2
    assert not run('rainmeter_library_check',store,'list','aaaaaaaaaaaaaaaa')
    assert source.read_bytes()==original
    report.append({'package':name,'sha256':digest,'allOriginalFilesIdentical':len(files),
                   'persistedAcrossNewProcess':True,'duplicatePolicy':'two independent copies; no deduplication',
                   'copiedRenamedSourceThemeRemoved':True,
                   'missingSelectedFileRejected':True})

for name,data in [('broken.rmskin',b'not an archive'),('truncated.rmskin',original[:100])]:
    package=work/name;package.write_bytes(data)
    scratch=work/(name+'-scan');scratch.mkdir()
    run('rainmeter_catalog',package,scratch,success=False)

# A malformed copy of a real package: never alter the user's original archive.
wrong=work/'wrong-bitness';shutil.copytree(root,wrong)
shutil.copyfile(wrong/'Plugins/32bit/Slider.dll',wrong/'Plugins/64bit/Slider.dll')
run('rainmeter_library_check',work/'wrong-store','save',
    wrong/'Skins/VisBubble/Wave.ini',wrong,'default','wrong architecture',success=False)
assert 'architecture' in records[-1]['stderr'],records[-1]
run('rainmeter_library_check',work/'helper-store','save',
    root/'Skins/VisBubble/SettingsWindow/SelectPopup/SelectPopup.ini',root,'default','helper',success=False)
assert 'helper window' in records[-1]['stderr'],records[-1]
assert not run('rainmeter_library_check',work/'wrong-store','list','default')
(work/'report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=False,indent=2))
