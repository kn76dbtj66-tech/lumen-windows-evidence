#include "lumen/director6/audit.hpp"
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director6 {
namespace {

std::string sanitize(std::string s) {
    for (char& c : s)
        if (c == '|' || c == ',' || c == '\n' || c == '\r') c = '_';
    return s;
}

std::string hex16(std::uint64_t v) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx",
                  static_cast<unsigned long long>(v));
    return buf;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

bool parseInt64(const std::string& s, std::int64_t& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stoll(s, &used);
        return used == s.size();
    } catch (...) { return false; }
}

} // namespace

std::string auditCanonical(const AuditRecord& r) {
    std::ostringstream os;
    os << r.seq << '|' << r.atMs << '|' << r.kind << '|' << r.outcome << '|'
       << r.variant << '|' << r.intensityMilli << '|' << r.strobeMilliHz
       << '|';
    for (std::size_t i = 0; i < r.codes.size(); ++i) {
        if (i) os << ',';
        os << r.codes[i];
    }
    os << '|' << r.prevHash;
    return os.str();
}

std::string auditHash(const AuditRecord& r) {
    std::uint64_t h = 1469598103934665603ull;  // FNV-1a 64 offset basis
    for (unsigned char c : auditCanonical(r)) {
        h ^= c;
        h *= 1099511628211ull;                 // FNV prime
    }
    return hex16(h);
}

AuditRecord AuditLog::append(std::int64_t atMs, const std::string& kind,
                             const std::string& outcome,
                             const std::string& variant, double intensity,
                             double strobeHz,
                             std::vector<std::string> codes) {
    AuditRecord r;
    r.seq = totalAppended() + 1;
    r.atMs = atMs;
    r.kind = sanitize(kind);
    r.outcome = sanitize(outcome);
    r.variant = sanitize(variant);
    r.intensityMilli = std::isfinite(intensity)
        ? static_cast<int>(std::lround(d2::clamp01(intensity) * 1000)) : 0;
    r.strobeMilliHz = std::isfinite(strobeHz) && strobeHz > 0
        ? static_cast<int>(std::lround(strobeHz * 1000)) : 0;
    for (auto& c : codes) r.codes.push_back(sanitize(c));
    r.prevHash = records_.empty() ? checkpointHash_ : records_.back().hash;
    r.hash = auditHash(r);
    records_.push_back(r);
    while (records_.size() > capacity_) {
        checkpointSeq_ = records_.front().seq;
        checkpointHash_ = records_.front().hash;
        records_.pop_front();
    }
    return r;
}

bool AuditLog::verify(std::int64_t* firstBadSeq) const {
    std::int64_t expectSeq = checkpointSeq_ + 1;
    std::string expectPrev = checkpointHash_;
    for (const auto& r : records_) {
        if (r.seq != expectSeq || r.prevHash != expectPrev ||
            r.hash != auditHash(r)) {
            if (firstBadSeq) *firstBadSeq = r.seq;
            return false;
        }
        ++expectSeq;
        expectPrev = r.hash;
    }
    return true;
}

std::string AuditLog::serialize() const {
    std::ostringstream os;
    os << "lumen-audit6 v1 checkpoint_seq=" << checkpointSeq_
       << " checkpoint_hash=" << checkpointHash_ << "\n";
    for (const auto& r : records_) {
        os << auditCanonical(r) << '|' << r.hash << "\n";
    }
    return os.str();
}

std::optional<AuditLog> AuditLog::parse(const std::string& text,
                                        std::string* err) {
    auto bad = [&](const char* m) -> std::optional<AuditLog> {
        if (err) *err = m;
        return std::nullopt;
    };
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line)) return bad("audit:empty");
    const std::string prefix = "lumen-audit6 v1 checkpoint_seq=";
    if (line.rfind(prefix, 0) != 0) return bad("audit:bad_header");
    auto parts = split(line.substr(prefix.size()), ' ');
    if (parts.size() != 2) return bad("audit:bad_header");
    std::int64_t checkpointSeq = 0;
    if (!parseInt64(parts[0], checkpointSeq) || checkpointSeq < 0)
        return bad("audit:bad_checkpoint_seq");
    const std::string hashPrefix = "checkpoint_hash=";
    if (parts[1].rfind(hashPrefix, 0) != 0 ||
        parts[1].size() != hashPrefix.size() + 16)
        return bad("audit:bad_checkpoint_hash");
    AuditLog log(1000000);  // parse keeps everything; caller may re-bound
    log.checkpointSeq_ = checkpointSeq;
    log.checkpointHash_ = parts[1].substr(hashPrefix.size());
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        auto f = split(line, '|');
        if (f.size() != 10) return bad("audit:bad_record_fields");
        AuditRecord r;
        std::int64_t intensity = 0, strobe = 0;
        if (!parseInt64(f[0], r.seq) || !parseInt64(f[1], r.atMs) ||
            !parseInt64(f[5], intensity) || !parseInt64(f[6], strobe))
            return bad("audit:bad_record_number");
        r.kind = f[2]; r.outcome = f[3]; r.variant = f[4];
        r.intensityMilli = static_cast<int>(intensity);
        r.strobeMilliHz = static_cast<int>(strobe);
        if (!f[7].empty()) r.codes = split(f[7], ',');
        r.prevHash = f[8];
        r.hash = f[9];
        if (r.prevHash.size() != 16 || r.hash.size() != 16)
            return bad("audit:bad_record_hash");
        log.records_.push_back(std::move(r));
    }
    return log;
}

std::map<std::string, int> AuditLog::outcomeCounts() const {
    std::map<std::string, int> counts;
    for (const auto& r : records_) counts[r.outcome]++;
    return counts;
}

std::string AuditLog::summary() const {
    std::ostringstream os;
    os << "audit records=" << records_.size()
       << " total=" << totalAppended()
       << " checkpoint_seq=" << checkpointSeq_
       << " verify=" << (verify() ? "ok" : "FAIL") << " outcomes:";
    for (auto& [k, v] : outcomeCounts()) os << " " << k << "=" << v;
    os << "\n";
    return os.str();
}

void AuditLog::clear() {
    records_.clear();
    checkpointSeq_ = 0;
    checkpointHash_ = "0000000000000000";
}

} // namespace lumen::director6
