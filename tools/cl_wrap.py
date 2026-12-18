#!/usr/bin/env python3
"""Compiler/linker launcher: re-emit MSVC error lines as GitHub Actions
::error:: workflow commands so they surface as check annotations (the raw
job log is not readable without auth; annotations are).

Collect-all mode: on compile failure, drop a dummy empty .obj at the /Fo
target and return 0 so Ninja keeps compiling every TU and one run reveals
all MSVC errors instead of the first few (link then fails on the dummy
objects, keeping the run honestly red). A truly green build is unaffected:
compiler exit 0 passes through. Temporary diagnostic; remove the launcher
from CMakeLists once chunk builds are green."""
import os
import subprocess
import sys

def esc(s: str) -> str:
    return s.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")

def dummy_obj(args) -> None:
    for i, a in enumerate(args):
        target = None
        if a.startswith("/Fo") and len(a) > 3:
            target = a[3:]
        elif a in ("/Fo", "-o") and i + 1 < len(args):
            target = args[i + 1]
        if target and not target.endswith(("/", "\\")):
            try:
                os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
                if not os.path.exists(target):
                    open(target, "wb").close()
            except OSError:
                pass

def main() -> int:
    proc = subprocess.run(sys.argv[1:], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT)
    out = proc.stdout.decode("utf-8", "replace")
    sys.stdout.write(out)
    if proc.returncode != 0:
        emitted = 0
        for line in out.splitlines():
            if "error" in line.lower() and emitted < 25:
                print("::error::" + esc(line.strip()[:500]))
                emitted += 1
        if emitted == 0:
            for line in [l for l in out.splitlines() if l.strip()][-5:]:
                print("::error::" + esc(line.strip()[:500]))
        # Compile step (cl) -> collect-all; link step -> stay red.
        exe = os.path.basename(sys.argv[1]).lower() if len(sys.argv) > 1 else ""
        if exe.startswith("cl"):
            dummy_obj(sys.argv[2:])
            return 0
    return proc.returncode

if __name__ == "__main__":
    sys.exit(main())
