#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// C ABI over S39.03 nethotplug core (SIMULATED discovery only).
// No sockets/network/TX/RDM. Output-enable always OFF.
typedef struct lumen_nethotplug lumen_nethotplug;
lumen_nethotplug* lumen_nethotplug_create(void);
void lumen_nethotplug_destroy(lumen_nethotplug*);
// Inject simulated announcement. universes_csv e.g. "1,2" (may be "").
// protocol: 0=Art-Net, 1=sACN. Returns 0 ok, else typed error code (>0).
int lumen_nethotplug_announce(lumen_nethotplug*, const char* mac,
                              const char* ip, const char* short_name,
                              const char* long_name, const char* firmware,
                              const char* universes_csv, int protocol,
                              double now);
// Advance virtual clock (stale/expiry/probes). Returns 0 ok.
int lumen_nethotplug_tick(lumen_nethotplug*, double now);
// Manual rediscovery scan (backoff-gated). Returns 0 ok, targets count via out.
int lumen_nethotplug_scan(lumen_nethotplug*, double now, int* targets);
int lumen_nethotplug_assign(lumen_nethotplug*, long long node_id,
                            int announced, int logical);
int lumen_nethotplug_nodes(lumen_nethotplug*);
// Row i: "id|mac|ip|short|state|protocol|U<ann>-><log>,...|out0|fw"
int lumen_nethotplug_node_row(lumen_nethotplug*, int i, char* buf, int cap);
// counters[12]: online,stale,expired,discovered,rediscovered,expiries,
// duplicateIp,identityConflicts,universeConflicts,probes,errors,announces
int lumen_nethotplug_counters(lumen_nethotplug*, long long* out, int cap);
int lumen_nethotplug_last_event(lumen_nethotplug*, char* buf, int cap);
int lumen_nethotplug_output_enabled(lumen_nethotplug*);  // always 0
#ifdef __cplusplus
}
#endif
