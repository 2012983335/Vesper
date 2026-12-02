"""Observe real Refract measures through native Rainmeter over multiple updates."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

parser=argparse.ArgumentParser()
parser.add_argument("package",type=Path)
args=parser.parse_args()
work=Path(tempfile.mkdtemp(prefix="process-data-",dir=".tmp")).resolve()
original_hash=hashlib.sha256(args.package.read_bytes()).hexdigest()
subprocess.run([sys.executable,"tools/test-rainmeter-native.py","--package",str(args.package),
    "--config","Refract/Processes","--variant","list.ini","--work",str(work)],check=True,stdout=subprocess.DEVNULL)
config=work/"package/Skins/Refract/Processes"
ini=config/"list.ini"
with ini.open("a",encoding="utf8") as output:
    output.write("\n[VesperDataObserver]\nMeasure=Script\nScriptFile=#CURRENTPATH#VesperDataObserver.lua\n")
# Observer reads existing measures. It does not provide or replace any metric.
(config/"VesperDataObserver.lua").write_text("""function Update()
 local file=io.open(SKIN:MakePathAbsolute("samples.tsv"),"a")
 if not file then return end
 for _,kind in ipairs({"CPU","RAM","IO"}) do
  for index=1,5 do
   local name="Measure"..kind..index
   local measure=SKIN:GetMeasure(name)
   file:write(os.time(),"\\t",name,"\\t",measure:GetStringValue(),"\\t",measure:GetValue(),"\\n")
  end
 end
 file:close()
end
""",encoding="utf8")
# Relative executable/settings exercise path resolution against the child's different cwd.
import os
command=["build/custom/bin/rainmeter_probe.exe",os.path.relpath(work/"engine/Rainmeter.exe"),
    os.path.relpath(work/"package/Rainmeter.ini"),"Refract\\Processes","list.ini",str(work/"long-frames"),"--samples=20"]
result=subprocess.run(command,capture_output=True,check=True)
(work/"long-run.log").write_bytes(result.stdout+result.stderr)
rows=list(csv.reader((config/"samples.tsv").open(),delimiter="\t"))
start=int(rows[0][0])
report={"packageSha256":original_hash,"seconds":int(rows[-1][0])-start,"metrics":{}}
for kind in ["CPU","RAM","IO"]:
    data=[row for row in rows if row[1].startswith("Measure"+kind)]
    nonzero=[row for row in data if len(row)==4 and row[2] and float(row[3])>0]
    assert len(nonzero)>=10,(kind,data)
    report["metrics"][kind]={"firstNonzeroSeconds":int(nonzero[0][0])-start,"positiveSamples":len(nonzero),"lastRows":data[-5:]}
assert hashlib.sha256(args.package.read_bytes()).hexdigest()==original_hash
(work/"data-evidence.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf8")
print("PASS real process names and positive CPU/RAM/IO measures over time",work)
