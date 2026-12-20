# SPDX-License-Identifier: MIT
"""In an activated ESP-IDF 5.5.2 shell, build without touching an attached device."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def build(key, jobs, check):
    work = ROOT / key
    env = dict(os.environ, IDF_TARGET="esp32s3", IDF_COMPONENT_CHECK_NEW_VERSION="0",
               IDF_CCACHE_ENABLE="0", SOURCE_DATE_EPOCH="1797724800",
               CMAKE_BUILD_PARALLEL_LEVEL=str(jobs))
    def run(*args):
        subprocess.run(list(args), cwd=work, env=env, check=True)
    run(sys.executable, Path(env["IDF_PATH"]) / "tools/idf.py", "-B", "build", "reconfigure")
    run("ninja", "-C", "build", "-j", str(min(2, jobs)), "bootloader")
    run("ninja", "-C", "build", "-j", str(jobs), "all")
    run(sys.executable, ROOT / "tools/merge.py", key)
    meta = json.loads((work / "build/image-check.json").read_text(encoding="utf-8"))
    ref = json.loads((ROOT / "verification" / (key+".json")).read_text(encoding="utf-8"))
    if meta["sha256"] != ref["sha256"]:
        msg = "Build differs from the published release. Review toolchain, settings and changes."
        if check:
            raise SystemExit(msg)
        print(msg)
    else:
        print("Matches the published release.", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("board", choices=("mini", "full", "both"))
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--check-release", action="store_true", help="Require a byte-for-byte release match")
    args = parser.parse_args()
    if not os.environ.get("IDF_PATH") or args.jobs < 1:
        parser.error("Activate ESP-IDF 5.5.2 and choose a positive job count.")
    for label in (("mini", "full") if args.board=="both" else (args.board,)):
        build(label, args.jobs, args.check_release)
