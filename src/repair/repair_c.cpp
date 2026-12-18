// S03.06 repair wizard C ABI (Vega). SIM only, synthetic payloads.
#include "lumen/repair/repair.hpp"
#include "lumen/repair/repair_c.h"
#include <cstring>
#include <string>
struct lumen_repair { lumen::repair::RepairWizard wiz; };
static int copy_out(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    std::size_t n = std::min(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(buf, s.data(), n); buf[n] = '\0';
    return static_cast<int>(n);
}
extern "C" {
lumen_repair* lumen_repair_create(void) { return new lumen_repair(); }
void lumen_repair_destroy(lumen_repair* r) { delete r; }
int lumen_repair_seed_demo(lumen_repair* r) {
    if (!r) return -1;
    return r->wiz.seed_demo().recoverable ? 0 : 1;
}
int lumen_repair_issue_count(lumen_repair* r) {
    return r ? static_cast<int>(r->wiz.last().issues.size()) : 0; }
int lumen_repair_error_count(lumen_repair* r) {
    return r ? r->wiz.last().errors() : 0; }
int lumen_repair_warning_count(lumen_repair* r) {
    return r ? r->wiz.last().warnings() : 0; }
int lumen_repair_salvaged_count(lumen_repair* r) {
    return r ? static_cast<int>(r->wiz.last().salvaged_sections.size()) : 0; }
int lumen_repair_dropped_count(lumen_repair* r) {
    return r ? static_cast<int>(r->wiz.last().dropped_entries.size()) : 0; }
int lumen_repair_renamed_count(lumen_repair* r) {
    return r ? static_cast<int>(r->wiz.last().renamed_entries.size()) : 0; }
int lumen_repair_kept_count(lumen_repair* r) {
    return r ? r->wiz.last().kept_entries : 0; }
int lumen_repair_recoverable(lumen_repair* r) {
    return r && r->wiz.last().recoverable ? 1 : 0; }
int lumen_repair_original_preserved(lumen_repair* r) {
    return r && r->wiz.last().original_preserved ? 1 : 0; }
int lumen_repair_health_milli(lumen_repair* r) {
    return r ? r->wiz.last().health_milli : 0; }
int lumen_repair_quarantine_bytes(lumen_repair* r) {
    return r ? static_cast<int>(r->wiz.last().quarantine_copy.size()) : 0; }
int lumen_repair_summary(lumen_repair* r, char* buf, int cap) {
    return r ? copy_out(r->wiz.last().summary(), buf, cap) : 0; }
int lumen_repair_export_repaired(lumen_repair* r, char* buf, int cap) {
    return r ? copy_out(r->wiz.last().repaired_payload, buf, cap) : 0; }
int lumen_repair_export_quarantine(lumen_repair* r, char* buf, int cap) {
    return r ? copy_out(r->wiz.last().quarantine_copy, buf, cap) : 0; }
} // extern "C"
