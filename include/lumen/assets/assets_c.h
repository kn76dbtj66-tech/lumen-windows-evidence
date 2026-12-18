#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* S03.03 asset registry C ABI (Vega). Show assets with SHA-256 checksums,
   dedup by hash, integrity verify, manifest export, reference counting.
   Metadata/hashes only (SIM): no DMX/TX/RDM/laser output path. */
typedef struct lumen_assets lumen_assets;
lumen_assets* lumen_assets_create(void);
void lumen_assets_destroy(lumen_assets*);
/* Seed demo: fixture+media(x2, dedup)+model in memory, external gobo
   missing, external audio corrupt, one pin. 0=ok. */
int lumen_assets_seed_demo(lumen_assets*);
int lumen_assets_entry_count(lumen_assets*);
int lumen_assets_blob_count(lumen_assets*);
int lumen_assets_dedup_hits(lumen_assets*);
int lumen_assets_ok_count(lumen_assets*);
int lumen_assets_missing_count(lumen_assets*);
int lumen_assets_corrupt_count(lumen_assets*);
int lumen_assets_unknown_count(lumen_assets*);
int lumen_assets_total_pins(lumen_assets*);
int lumen_assets_saved_bytes(lumen_assets*);   /* dedup saving, bytes */
int lumen_assets_logical_bytes(lumen_assets*);
/* Human summary / manifest export into buf (NUL-terminated); bytes excl NUL. */
int lumen_assets_summary(lumen_assets*, char* buf, int cap);
int lumen_assets_export_manifest(lumen_assets*, char* buf, int cap);
#ifdef __cplusplus
}
#endif
