#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Demo model values: visible toasts after expiry, coalesced count of the
   deduplicated warning, modal stack depth, top modal severity code
   (3=error), expired toast total, toast action invoked ok (1/0), codec ok. */
int lumen_notify_demo(double* out, int capacity);
#ifdef __cplusplus
}
#endif
