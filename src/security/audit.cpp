#include "lumen/security/audit.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::security {
namespace {
const std::string kGenesis(64, '0');
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\t') o += "\\t";
        else o += c;
    }
    return o;
}
bool unesc(const std::string& s, std::string& o) {
    o.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\') {
            if (++i >= s.size()) return false;
            o += s[i] == 'n' ? '\n' : s[i] == 't' ? '\t' : s[i];
        } else o += s[i];
    }
    return true;
}
std::vector<std::string> splitTabs(const std::string& s) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const auto t = s.find('\t', start);
        parts.push_back(s.substr(start, t == std::string::npos ? t : t - start));
        if (t == std::string::npos) break;
        start = t + 1;
    }
    return parts;
}
} // namespace

std::string AuditEntry::canonical() const {
    std::ostringstream o;
    o << seq << '\t' << tsMs << '\t' << esc(actor) << '\t' << esc(action) << '\t'
      << esc(detail) << '\t' << prevHash;
    return o.str();
}
std::string AuditEntry::serialize() const { return canonical() + "\t" + hash; }

bool AuditEntry::parse(const std::string& line, AuditEntry& out) {
    const auto p = splitTabs(line);
    if (p.size() != 7) return false;
    try {
        out.seq = std::stoull(p[0]);
        out.tsMs = std::stoll(p[1]);
    } catch (...) { return false; }
    if (!unesc(p[2], out.actor) || !unesc(p[3], out.action) || !unesc(p[4], out.detail))
        return false;
    out.prevHash = p[5];
    out.hash = p[6];
    return out.prevHash.size() == 64 && out.hash.size() == 64;
}

std::string AuditChain::computeHash(const AuditEntry& e) const {
    const std::string c = e.canonical();
    return key_.empty() ? hexEncode(sha256(c)) : hexEncode(hmacSha256(key_, c));
}

const AuditEntry& AuditChain::append(std::int64_t tsMs, std::string actor,
                                     std::string action, std::string detail) {
    AuditEntry e;
    e.seq = lastSeq() + 1;
    e.tsMs = tsMs;
    e.actor = std::move(actor);
    e.action = std::move(action);
    e.detail = std::move(detail);
    e.prevHash = headHash();
    e.hash = computeHash(e);
    entries_.push_back(std::move(e));
    return entries_.back();
}

std::string AuditChain::headHash() const {
    return entries_.empty() ? kGenesis : entries_.back().hash;
}

ChainReport AuditChain::verify(const std::string& expectedHead, std::uint64_t expectedSeq) const {
    ChainReport r;
    r.entries = entries_.size();
    r.headHash = headHash();
    std::string prev = kGenesis;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (e.seq != i + 1) {
            r.firstBadSeq = e.seq;
            r.problem = "sequence gap/reorder at position " + std::to_string(i + 1);
            return r;
        }
        if (!constantTimeEqual(e.prevHash, prev)) {
            r.firstBadSeq = e.seq;
            r.problem = "prevHash link broken (entry deleted or reordered)";
            return r;
        }
        if (!constantTimeEqual(computeHash(e), e.hash)) {
            r.firstBadSeq = e.seq;
            r.problem = "entry hash mismatch (edited after the fact)";
            return r;
        }
        prev = e.hash;
    }
    if (expectedSeq > 0 && lastSeq() < expectedSeq) {
        r.firstBadSeq = lastSeq() + 1;
        r.problem = "chain truncated/rolled back vs checkpoint";
        return r;
    }
    if (!expectedHead.empty() && expectedSeq == lastSeq() &&
        !constantTimeEqual(expectedHead, headHash())) {
        r.firstBadSeq = lastSeq();
        r.problem = "head differs from checkpoint (history rewritten)";
        return r;
    }
    r.ok = true;
    return r;
}

std::vector<AuditEntry> AuditChain::filter(const std::string& actor,
                                           const std::string& actionPrefix) const {
    std::vector<AuditEntry> out;
    for (const auto& e : entries_)
        if ((actor.empty() || e.actor == actor) &&
            e.action.rfind(actionPrefix, 0) == 0)
            out.push_back(e);
    return out;
}

std::string AuditChain::serialize() const {
    std::string o;
    for (const auto& e : entries_) o += e.serialize() + "\n";
    return o;
}
bool AuditChain::deserialize(const std::string& text) {
    std::vector<AuditEntry> tmp;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        AuditEntry e;
        if (!AuditEntry::parse(line, e)) return false;
        tmp.push_back(std::move(e));
    }
    entries_ = std::move(tmp);
    return true;
}
bool AuditChain::appendToFile(const std::string& path, std::int64_t tsMs,
                              const std::string& actor, const std::string& action,
                              const std::string& detail) {
    const AuditEntry& e = append(tsMs, actor, action, detail);
    std::ofstream f(path, std::ios::binary | std::ios::app);
    if (!f) { entries_.pop_back(); return false; }
    f << e.serialize() << "\n";
    f.flush();
    if (!f) { entries_.pop_back(); return false; }
    return true;
}
bool AuditChain::loadFile(const std::string& path, std::string* error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);  // stat first (F1)
    if (ec) { if (error) *error = "cannot open " + path; return false; }
    if (size > kMaxAuditFileBytes) {
        if (error) *error =
            "file too large: " + path + " is " + std::to_string(size) +
                    " bytes, cap is " + std::to_string(kMaxAuditFileBytes) +
                    " bytes (kMaxAuditFileBytes)";
        return false;
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) { if (error) *error = "cannot open " + path; return false; }
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) f.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(f.gcount()) != size || f.peek() != EOF) {
        if (error) *error = "cannot read " + path;  // truncated or grew
        return false;
    }
    return deserialize(text);
}

} // namespace lumen::security
