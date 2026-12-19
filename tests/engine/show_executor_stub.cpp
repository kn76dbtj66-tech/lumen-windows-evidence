// Astro v39 evidence stub: tests/engine/main.cpp (synced snapshot) calls
// runShowExecutorTests(), whose real TU tests/engine/show_executor_tests.cpp
// in lumen-muse now exercises the cmddata engine slice that is NOT part of
// the v39 snapshot (src/engine/cmddata_engine.cpp absent). Returning 0 keeps
// test_engine linkable on the coherent v39 snapshot; replace this stub with
// the real TU in the batch that syncs cmddata_engine.
int runShowExecutorTests() { return 0; }
