# LUMEN — Windows evidence subset

Subset of LUMEN core modules built and tested on GitHub Actions
`windows-latest` with MSVC. A green run is real Windows compile+run evidence
for these modules. Demo mode only: no physical DMX/RDM/laser output.

Scope: the original foundation + safety/evidence gate modules, plus every
additional module under `src/` that builds standalone as C++20 with no
Qt/POSIX-only dependency and ships a `tests/<module>/main.cpp` (one static
library per module; each test links only its dependency closure). Excluded:
the Qt app, POSIX-only socket/dlopen modules, `__int128` modules, and
modules depending on those. CI builds/tests 6 interleaved chunks as
parallel matrix jobs (`LUMEN_EVIDENCE_CHUNK`) so one module's MSVC failure
cannot block evidence for the rest. The exact tree is verified with a
local Linux build+ctest before pushing; the MSVC run is the Windows
evidence.

Chunk rotation: the remote workflow configures plain Ninja with no `-D`
flags, so the chunk under test is the `LUMEN_EVIDENCE_CHUNK` default in
`CMakeLists.txt` (currently `2` of 6). To evidence the next chunk, bump
that default and push; do not edit `.github/workflows`. Builds default to
Release because test perf budgets are calibrated for optimized code.

Chunk 2 push also syncs the depth-complete core modules teachdata
(chunk 3), dirdata, fixtures/catalog and patchdata (chunk 5 / catalog)
from the main tree, so their later chunk runs evidence the current
depth code, not the older snapshot.
