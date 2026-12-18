#pragma once
// LUMEN reliability depth — umbrella header.
// Crash recovery, watchdog, fault injection, corrupted-show repair,
// autosave journal, deterministic replay, diagnostics bundle export.
// Demo-mode safe: nothing here enables physical output; the fault injector
// is disabled by default. See src/reliability/README.md.
#include "lumen/reliability/common.hpp"
#include "lumen/reliability/journal.hpp"
#include "lumen/reliability/crash_recovery.hpp"
#include "lumen/reliability/watchdog.hpp"
#include "lumen/reliability/fault_injection.hpp"
#include "lumen/reliability/show_repair.hpp"
#include "lumen/reliability/replay.hpp"
#include "lumen/reliability/diagnostics.hpp"
