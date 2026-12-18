#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: final holder access code (2=read/write), denied write
   requests, read-only readers left, takeovers, heartbeat age when the lock
   turned stale (s), encoded lock-record bytes, codec ok (1/0). */
int lumen_showlock_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif
