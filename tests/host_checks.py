"""Host regression tests. No device, wireless service or credentials are required."""
from pathlib import Path
import argparse, subprocess, tempfile, os, re

base = Path(__file__).resolve().parent.parent
parser = argparse.ArgumentParser()
parser.add_argument("--cc", default=os.getenv("CC","cc"), help="C compiler or zig executable")
args = parser.parse_args()
compiler = [args.cc]
if Path(args.cc).stem == "zig":
    compiler.append("cc")
with tempfile.TemporaryDirectory() as temp:
    temp = Path(temp)
    for profile in ("mini", "full"):
        root = base / profile
        main = root / "main"
        text = (main / "Kconfig.projbuild").read_text(encoding="utf-8")
        defaults = re.findall(r"config (PICO_\w+)\s+int [^\n]+\n\s+range [^\n]+\n\s+default (-?\d+)", text)
        assert {"PICO_VAD_DB", "PICO_BARGE_DB", "PICO_END_MS", "PICO_BARGE_MS"}.issubset(dict(defaults))
        (temp/"sdkconfig.h").write_text("".join(f"#define CONFIG_{name} {number}\n" for name,number in defaults),encoding="ascii")
        cases = {
            "pair": [base / "tests/pair_test.c"],
            "endpoint": [root / "tests/endpoint_test.c", main / "endpoint.c"],
            "playout": [root / "tests/playout_test.c"],
        }
        if profile == "mini":
            cases["power"] = [base / "tests/mini_test.c"]
        if profile == "full":
            cases["ring"] = [root / "tests/ring_test.c", main / "ring.c"]
        for name, inputs in cases.items():
            target = temp/(profile+"-"+name+(".exe" if os.name=="nt" else ""))
            subprocess.run([*compiler, "-std=c11", "-O1", "-I", main, "-I", temp, *inputs, "-lm", "-o", target],check=True)
            subprocess.run([target],check=True)
            print(profile,name,"OK",flush=True)
