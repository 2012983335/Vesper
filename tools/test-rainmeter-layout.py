"""Real Refract package regression for layout selection and persisted positions."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("package", type=Path)
args = parser.parse_args()
root = Path(tempfile.mkdtemp(prefix="layout-check-", dir=".tmp")).resolve()
bin_dir = Path("build/custom/bin").resolve()
output = subprocess.check_output([str(bin_dir / "rainmeter_catalog.exe"),
    str(args.package.resolve()), str(root / "scan"), "--json"])
originals = json.loads(output)
active = [skin for skin in originals if skin.get("layoutActive")]
assert len(active) == 13, active
assert sum(not skin["auxiliary"] for skin in active) == 12
assert next(skin for skin in active if "Large Clock" in skin["source"])["source"].endswith("24hr.ini")
assert next(skin for skin in active if "Battery usage" in skin["source"])["layoutY"] == 680
skin = next(skin for skin in active if "Battery usage" in skin["source"])
package = root / "scan/skins"
theme = "1234567890abcdef"

def run(*arguments):
    subprocess.run([str(bin_dir / "rainmeter_library_check.exe"), str(root / "sandbox"),
        *map(str, arguments)], check=True, capture_output=True)

run("save", package / skin["source"], package, theme, "Battery")
run("place-layout", theme)
run("verify-layout", theme)
run("copy", theme, "abcdef1234567890")
run("verify-layout", "abcdef1234567890")
run("move", theme, "1111111111111111")
run("verify-layout", "1111111111111111")
(root / "result.json").write_text(json.dumps(active, ensure_ascii=False, indent=2), encoding="utf-8")
print("PASS layout, variant, coordinates, reload, copy and move", root)
