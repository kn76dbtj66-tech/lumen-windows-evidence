#!/usr/bin/env python3
"""CTest emulator wrapper: re-emit failing test output as GitHub Actions
::error:: annotations (job log/artifact need auth, annotations do not).
Temporary diagnostic; remove with the compiler launcher once green."""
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
        name = sys.argv[1] if len(sys.argv) > 1 else "test"
        lines = [l for l in out.splitlines()
                 if "FAIL" in l or "error" in l.lower() or "assert" in l.lower()]
        if not lines:
            lines = [l for l in out.splitlines() if l.strip()][-8:]
        for line in lines[:25]:
            print("::error::" + esc((name + ": " + line.strip())[:500]))
    return proc.returncode

if __name__ == "__main__":
    sys.exit(main())
