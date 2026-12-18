#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// S39.02 C ABI over the simulated hot-plug core. Virtual bus only: plug /
// unplug mutate an in-memory enumeration fed to the core. No USB, no TX.
typedef struct lumen_hotplug lumen_hotplug;
lumen_hotplug* lumen_hotplug_create(void);
void lumen_hotplug_destroy(lumen_hotplug*);
// Add/remove a virtual adapter on the bus and ingest the new snapshot.
// Returns 0 ok, nonzero = core Error code.
int lumen_hotplug_plug(lumen_hotplug*, const char* serial, const char* port,
                       int vid, int pid, double now);
int lumen_hotplug_unplug(lumen_hotplug*, const char* serial, double now);
int lumen_hotplug_tick(lumen_hotplug*, double now);
int lumen_hotplug_assign(lumen_hotplug*, const char* serial, int universe);
int lumen_hotplug_set_policy(lumen_hotplug*, int policy);  // 0 hold, 1 blackout
int lumen_hotplug_connected(lumen_hotplug*);
int lumen_hotplug_slots(lumen_hotplug*);
// Writes "serial|port|state|universes-csv|output-on|fail-safe-look".
int lumen_hotplug_slot(lumen_hotplug*, int idx, char* buf, int bufsize);
// counters: attaches,detaches,reconnects,flaps,failSafe,attempts,failures,errors
int lumen_hotplug_counters(lumen_hotplug*, long long* out, int n);
int lumen_hotplug_last_event(lumen_hotplug*, char* buf, int bufsize);
#ifdef __cplusplus
}
#endif
