"""Validate settings against real Refract and VisBubble packages and the native renderer."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

parser=argparse.ArgumentParser()
parser.add_argument("packages",type=Path)
args=parser.parse_args()
work=Path(tempfile.mkdtemp(prefix="property-check-",dir=".tmp")).resolve()
bins=Path("build/custom/bin").resolve()
report=[]

def tool(name,*arguments,success=True):
    result=subprocess.run([str(bins/(name+".exe")),*map(str,arguments)],capture_output=True)
    assert (result.returncode==0)==success,(arguments,result.stdout,result.stderr)
    return result.stdout.decode("utf-8",errors="replace")

for package_name,fragment in [("refract_suite_1_1_by_smithxtt.rmskin","Battery usage"),
        ("visbubble_round_visualizer_for_rainmeter.rmskin","BarExtrude.ini")]:
    package=args.packages/package_name
    before=hashlib.sha256(package.read_bytes()).hexdigest()
    folder=work/package.stem
    originals=json.loads(tool("rainmeter_catalog",package,folder/"scan","--json"))
    skin=next(item for item in originals if fragment in item["source"])
    source=folder/"scan/skins"
    sandbox=folder/"sandbox"
    theme="1234567890abcdef"
    def command(*arguments,success=True):
        return tool("rainmeter_library_check",sandbox,*arguments,success=success)
    command("save",source/skin["source"],source,theme,"Original")
    if "refract" in package_name:
        output=tool("rainmeter_recovery_check",sandbox,theme,"--properties")
        assert "red=" in output,output
        key,value="HighlightTextColor4","255,0,0,255"
        invalid=[("Theme","0|1"),("Theme","8"),(key,"256,0,0"),("Unknown","1")]
    else:
        key,value="FFTSize","4096"
        command("property",theme,key,value)
        command("property",theme,"Radius","100")
        command("property",theme,"RadiusY","80")
        command("property",theme,"ExtrudeMin","8")
        command("property",theme,"ItemColor","255,0,0,128:0|0,0,255,255:100")
        output=tool("rainmeter_recovery_check",sandbox,theme,"392","352")
        output+=tool("rainmeter_recovery_check",sandbox,theme,"--gradient")
        invalid=[(key,"123"),(key,"256|512"),("ItemColor","255,0,0:110|0,0,255:100"),("ItemColor","255,0,0:50|0,0,255:50"),("Radius","nan")]
    for bad_key,bad_value in invalid:
        command("property",theme,bad_key,bad_value,success=False)
    assert key+"="+value in command("properties",theme)
    command("copy",theme,"abcdef1234567890")
    assert key+"="+value in command("properties","abcdef1234567890")
    command("property","abcdef1234567890",key,"0" if key=="Theme" else "512" if key=="FFTSize" else "0,255,0,255")
    assert key+"="+value in command("properties",theme)
    command("move",theme,"1111111111111111")
    assert key+"="+value in command("properties","1111111111111111")
    assert hashlib.sha256(package.read_bytes()).hexdigest()==before
    report.append({"package":package_name,"sha256":before,"nativeOutput":output,"invalidInputsRejected":invalid})
(work/"result.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf-8")
print("PASS persisted properties, theme isolation, copy/move, invalid values and native render",work)
