#!/usr/bin/env python3
"""Compiler/linker launcher: re-emit MSVC error lines as GitHub Actions
::error:: workflow commands so they surface as check annotations (the raw
job log is not readable without auth; annotations are). Temporary diagnostic
for the chunk0/chunk1 MSVC build failures; remove once builds are green."""
import subprocess
import sys

def esc(s: str) -> str:
    return s.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")

def main() -> int:
    proc = subprocess.run(sys.argv[1:], stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT)
    out = proc.stdout.decode("utf-8", "replace")
    sys.stdout.write(out)
    if proc.returncode != 0:
        emitted = 0
        for line in out.splitlines():
            low = line.lower()
            if "error" in low and emitted < 25:
                print("::error::" + esc(line.strip()[:500]))
                emitted += 1
        if emitted == 0:
            tail = [l for l in out.splitlines() if l.strip()][-5:]
            for line in tail:
                print("::error::" + esc(line.strip()[:500]))
    return proc.returncode

if __name__ == "__main__":
    sys.exit(main())
