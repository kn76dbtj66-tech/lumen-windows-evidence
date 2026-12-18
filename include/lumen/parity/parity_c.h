#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct lumen_parity lumen_parity;
lumen_parity* lumen_parity_create(void);
void lumen_parity_destroy(lumen_parity*);
// Demo matrix score 0..100 or -1; gaps out.
double lumen_parity_demo(lumen_parity*, int* gaps_out);
#ifdef __cplusplus
}
#endif
