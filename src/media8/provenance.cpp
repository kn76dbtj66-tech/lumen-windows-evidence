#include "lumen/media8/provenance.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>

namespace lumen::media8 {
namespace {
bool hasTabOrNewline(const std::string& s) {
    return s.find_first_of("\t\n\r") != std::string::npos;
}
std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '=': out += "\\="; break;
            default: out += c;
        }
    }
    return out;
}
std::optional<std::string> unescapeField(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return std::nullopt;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case '=': out += '='; break;
            default: return std::nullopt;
        }
    }
    return out;
}
std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos
                                                ? std::string::npos : nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    return lines;
}
std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t pos = 0;
    while (true) {
        std::size_t tab = line.find('\t', pos);
        parts.push_back(line.substr(pos, tab == std::string::npos
                                             ? std::string::npos : tab - pos));
        if (tab == std::string::npos) break;
        pos = tab + 1;
    }
    return parts;
}
bool isHex64(const std::string& s) {
    if (s.size() != 64) return false;
    return std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}
} // namespace

// ---- SHA-256 (FIPS 180-4) -------------------------------------------------------
std::string sha256Hex(const std::vector<std::uint8_t>& data) {
    static const std::uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    std::uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                          0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::vector<std::uint8_t> msg = data;
    std::uint64_t bitLen = std::uint64_t(data.size()) * 8;
    msg.push_back(0x80);
    while (msg.size() % 64 != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(std::uint8_t(bitLen >> (8 * i)));
    auto rotr = [](std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (std::size_t block = 0; block < msg.size(); block += 64) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(msg[block + 4*i]) << 24) |
                   (std::uint32_t(msg[block + 4*i + 1]) << 16) |
                   (std::uint32_t(msg[block + 4*i + 2]) << 8) |
                   std::uint32_t(msg[block + 4*i + 3]);
        for (int i = 16; i < 64; ++i) {
            std::uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            std::uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        std::uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            std::uint32_t s1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
            std::uint32_t ch = (e & f) ^ (~e & g);
            std::uint32_t t1 = hh + s1 + ch + k[i] + w[i];
            std::uint32_t s0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
            std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            std::uint32_t t2 = s0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    std::string out;
    char buf[9];
    for (std::uint32_t v : h) {
        std::snprintf(buf, sizeof buf, "%08x", v);
        out += buf;
    }
    return out;
}
std::string sha256Hex(const std::string& text) {
    return sha256Hex(std::vector<std::uint8_t>(text.begin(), text.end()));
}

std::uint32_t crc32(const std::vector<std::uint8_t>& data) {
    std::uint32_t crc = 0xffffffffu;
    for (std::uint8_t byte : data) {
        crc ^= byte;
        for (int i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xffffffffu;
}
std::uint32_t crc32(const std::string& text) {
    return crc32(std::vector<std::uint8_t>(text.begin(), text.end()));
}

// ---- manifest ---------------------------------------------------------------------
std::uint64_t Manifest::totalBytes() const {
    std::uint64_t total = 0;
    for (const auto& e : entries) total += e.sizeBytes;
    return total;
}
const ManifestEntry* Manifest::find(const std::string& path) const {
    for (const auto& e : entries)
        if (e.path == path) return &e;
    return nullptr;
}
std::string Manifest::serialize() const {
    if (hasTabOrNewline(label)) return {};
    std::string out = "LUMEN-MANIFEST 1\nlabel\t" + label + "\n";
    for (const auto& e : entries) {
        if (hasTabOrNewline(e.path) || e.path.empty() || !isHex64(e.sha256))
            return {};
        out += e.path + "\t" + std::to_string(e.sizeBytes) + "\t" + e.sha256 + "\n";
    }
    return out;
}
std::optional<Manifest> Manifest::parse(const std::string& text) {
    auto lines = splitLines(text);
    if (lines.size() < 2 || lines[0] != "LUMEN-MANIFEST 1") return std::nullopt;
    auto labelParts = splitTabs(lines[1]);
    if (labelParts.size() != 2 || labelParts[0] != "label") return std::nullopt;
    Manifest m;
    m.label = labelParts[1];
    std::set<std::string> seen;
    for (std::size_t i = 2; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        auto parts = splitTabs(lines[i]);
        if (parts.size() != 3 || parts[0].empty() || !isHex64(parts[2]) ||
            !seen.insert(parts[0]).second)
            return std::nullopt;
        try {
            std::size_t used = 0;
            auto size = std::stoull(parts[1], &used);
            if (used != parts[1].size()) return std::nullopt;
            m.entries.push_back({parts[0], size, parts[2]});
        } catch (...) { return std::nullopt; }
    }
    std::sort(m.entries.begin(), m.entries.end(),
              [](const auto& a, const auto& b) { return a.path < b.path; });
    return m;
}
Manifest buildManifest(
    const std::string& label,
    const std::map<std::string, std::vector<std::uint8_t>>& files) {
    Manifest m;
    m.label = label;
    for (const auto& [path, bytes] : files)  // map iteration = sorted by path
        m.entries.push_back({path, bytes.size(), sha256Hex(bytes)});
    return m;
}
FixityReport verifyManifest(
    const Manifest& manifest,
    const std::map<std::string, std::vector<std::uint8_t>>& files) {
    FixityReport report;
    for (const auto& e : manifest.entries) {
        auto it = files.find(e.path);
        if (it == files.end()) report.missing.push_back(e.path);
        else if (it->second.size() != e.sizeBytes ||
                 sha256Hex(it->second) != e.sha256)
            report.mismatched.push_back(e.path);
        else report.ok.push_back(e.path);
    }
    for (const auto& [path, bytes] : files) {
        (void)bytes;
        if (!manifest.find(path)) report.extra.push_back(path);
    }
    return report;
}

// ---- sidecar ------------------------------------------------------------------------
std::string serializeSidecar(const Sidecar& sidecar) {
    std::string out;
    for (const auto& [k, v] : sidecar)
        out += escapeField(k) + "=" + escapeField(v) + "\n";
    return out;
}
std::optional<Sidecar> parseSidecar(const std::string& text) {
    Sidecar out;
    for (const auto& line : splitLines(text)) {
        if (line.empty()) continue;
        // First unescaped '=' separates key and value.
        std::size_t eq = std::string::npos;
        for (std::size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '\\') { ++i; continue; }
            if (line[i] == '=') { eq = i; break; }
        }
        if (eq == std::string::npos || eq == 0) return std::nullopt;
        auto key = unescapeField(line.substr(0, eq));
        auto val = unescapeField(line.substr(eq + 1));
        if (!key || !val || key->empty()) return std::nullopt;
        if (!out.emplace(*key, *val).second) return std::nullopt;  // duplicate
    }
    return out;
}
SidecarMerge mergeSidecars(const Sidecar& base, const Sidecar& overlay) {
    SidecarMerge result;
    result.merged = base;
    for (const auto& [k, v] : overlay) {
        auto it = result.merged.find(k);
        if (it != result.merged.end() && it->second != v)
            result.conflicts.push_back(k);
        result.merged[k] = v;
    }
    return result;
}

// ---- version graph ---------------------------------------------------------------------
bool VersionGraph::add(VersionNode node) {
    if (node.id.empty() || hasTabOrNewline(node.id) ||
        hasTabOrNewline(node.parentId) || hasTabOrNewline(node.label) ||
        find(node.id))
        return false;
    nodes_.push_back(std::move(node));
    return true;
}
const VersionNode* VersionGraph::find(const std::string& id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return &n;
    return nullptr;
}
std::vector<std::string> VersionGraph::validate() const {
    std::vector<std::string> issues;
    for (const auto& n : nodes_) {
        if (!n.parentId.empty() && !find(n.parentId))
            issues.push_back("missing parent " + n.parentId + " for " + n.id);
        if (n.parentId == n.id) issues.push_back("self-parent " + n.id);
    }
    for (const auto& n : nodes_) {
        std::set<std::string> seen{n.id};
        std::string cur = n.parentId;
        while (!cur.empty()) {
            if (!seen.insert(cur).second) {
                issues.push_back("cycle through " + n.id);
                break;
            }
            const VersionNode* node = find(cur);
            if (!node) break;
            cur = node->parentId;
        }
    }
    std::sort(issues.begin(), issues.end());
    issues.erase(std::unique(issues.begin(), issues.end()), issues.end());
    return issues;
}
std::vector<std::string> VersionGraph::ancestors(const std::string& id) const {
    std::vector<std::string> out;
    std::set<std::string> seen{id};
    const VersionNode* cur = find(id);
    while (cur && !cur->parentId.empty() && seen.insert(cur->parentId).second) {
        out.push_back(cur->parentId);
        cur = find(cur->parentId);
    }
    return out;
}
bool VersionGraph::isAncestor(const std::string& anc, const std::string& id) const {
    auto chain = ancestors(id);
    return std::find(chain.begin(), chain.end(), anc) != chain.end();
}
std::optional<std::string> VersionGraph::commonAncestor(
    const std::string& a, const std::string& b) const {
    if (!find(a) || !find(b)) return std::nullopt;
    if (a == b) return a;
    std::set<std::string> aChain{a};
    for (const auto& id : ancestors(a)) aChain.insert(id);
    if (aChain.count(b)) return b;
    for (const auto& id : ancestors(b))
        if (aChain.count(id)) return id;
    return std::nullopt;
}
std::vector<std::string> VersionGraph::children(const std::string& id) const {
    std::vector<std::string> out;
    for (const auto& n : nodes_)
        if (n.parentId == id) out.push_back(n.id);
    return out;
}
std::vector<std::string> VersionGraph::roots() const {
    std::vector<std::string> out;
    for (const auto& n : nodes_)
        if (n.parentId.empty()) out.push_back(n.id);
    return out;
}
std::string VersionGraph::serialize() const {
    std::string out;
    for (const auto& n : nodes_)
        out += n.id + "\t" + n.parentId + "\t" + n.label + "\n";
    return out;
}
std::optional<VersionGraph> VersionGraph::parse(const std::string& text) {
    VersionGraph graph;
    for (const auto& line : splitLines(text)) {
        if (line.empty()) continue;
        auto parts = splitTabs(line);
        if (parts.size() != 3) return std::nullopt;
        if (!graph.add({parts[0], parts[1], parts[2]})) return std::nullopt;
    }
    return graph;
}

// ---- review notes -------------------------------------------------------------------------
std::string toString(Severity s) {
    switch (s) {
        case Severity::Note: return "note";
        case Severity::Minor: return "minor";
        case Severity::Major: return "major";
        case Severity::Blocker: return "blocker";
    }
    return "note";
}
std::optional<Severity> severityFromString(const std::string& s) {
    if (s == "note") return Severity::Note;
    if (s == "minor") return Severity::Minor;
    if (s == "major") return Severity::Major;
    if (s == "blocker") return Severity::Blocker;
    return std::nullopt;
}
bool ReviewNotes::add(Annotation note) {
    if (note.id.empty() || note.timeSec < 0 || !std::isfinite(note.timeSec))
        return false;
    for (const auto& n : notes_)
        if (n.id == note.id) return false;
    notes_.push_back(std::move(note));
    return true;
}
bool ReviewNotes::resolve(const std::string& id, bool resolved) {
    for (auto& n : notes_)
        if (n.id == id) { n.resolved = resolved; return true; }
    return false;
}
bool ReviewNotes::remove(const std::string& id) {
    auto it = std::remove_if(notes_.begin(), notes_.end(),
                             [&](const Annotation& n) { return n.id == id; });
    if (it == notes_.end()) return false;
    notes_.erase(it, notes_.end());
    return true;
}
std::vector<Annotation> ReviewNotes::inRange(double beginSec, double endSec) const {
    std::vector<Annotation> out;
    for (const auto& n : notes_)
        if (n.timeSec >= beginSec && n.timeSec <= endSec) out.push_back(n);
    std::sort(out.begin(), out.end(), [](const Annotation& a, const Annotation& b) {
        return a.timeSec != b.timeSec ? a.timeSec < b.timeSec : a.id < b.id;
    });
    return out;
}
std::size_t ReviewNotes::openCount(Severity minSeverity) const {
    std::size_t n = 0;
    for (const auto& note : notes_)
        if (!note.resolved && int(note.severity) >= int(minSeverity)) ++n;
    return n;
}
std::string ReviewNotes::exportCsv() const {
    auto quote = [](const std::string& s) {
        std::string out = "\"";
        for (char c : s) out += (c == '"' ? "\"\"" : std::string(1, c));
        return out + "\"";
    };
    std::string out = "id,time_sec,author,severity,resolved,text\n";
    char timeBuf[32];
    for (const auto& n : inRange(0, 1e18)) {
        std::snprintf(timeBuf, sizeof timeBuf, "%.3f", n.timeSec);
        out += quote(n.id) + "," + timeBuf + "," + quote(n.author) + "," +
               toString(n.severity) + "," + (n.resolved ? "true" : "false") +
               "," + quote(n.text) + "\n";
    }
    return out;
}
std::string ReviewNotes::serialize() const {
    std::string out;
    char timeBuf[32];
    for (const auto& n : notes_) {
        std::snprintf(timeBuf, sizeof timeBuf, "%.6f", n.timeSec);
        out += escapeField(n.id) + "\t" + timeBuf + "\t" + escapeField(n.author) +
               "\t" + toString(n.severity) + "\t" + (n.resolved ? "1" : "0") +
               "\t" + escapeField(n.text) + "\n";
    }
    return out;
}
std::optional<ReviewNotes> ReviewNotes::parse(const std::string& text) {
    ReviewNotes notes;
    for (const auto& line : splitLines(text)) {
        if (line.empty()) continue;
        auto parts = splitTabs(line);
        if (parts.size() != 6) return std::nullopt;
        auto id = unescapeField(parts[0]);
        auto author = unescapeField(parts[2]);
        auto body = unescapeField(parts[5]);
        auto severity = severityFromString(parts[3]);
        if (!id || !author || !body || !severity) return std::nullopt;
        if (parts[4] != "0" && parts[4] != "1") return std::nullopt;
        try {
            std::size_t used = 0;
            double time = std::stod(parts[1], &used);
            if (used != parts[1].size()) return std::nullopt;
            if (!notes.add({*id, time, *author, *body, *severity, parts[4] == "1"}))
                return std::nullopt;
        } catch (...) { return std::nullopt; }
    }
    return notes;
}
ApprovalGate evaluateApproval(const ReviewNotes& notes,
                              const std::vector<std::string>& requiredApprovers,
                              const std::vector<std::string>& approvals) {
    ApprovalGate gate;
    std::size_t openMajor = notes.openCount(Severity::Major);
    if (openMajor > 0)
        gate.blockers.push_back(std::to_string(openMajor) +
                                " open major/blocker annotation(s)");
    std::set<std::string> given(approvals.begin(), approvals.end());
    for (const auto& who : requiredApprovers)
        if (!given.count(who)) gate.blockers.push_back("missing approval: " + who);
    gate.approved = gate.blockers.empty();
    return gate;
}

// ---- retention --------------------------------------------------------------------------------
std::string toString(RetentionAction a) {
    switch (a) {
        case RetentionAction::Keep: return "keep";
        case RetentionAction::MigrateFormat: return "migrate-format";
        case RetentionAction::ArchiveReview: return "archive-review";
        case RetentionAction::DeleteReview: return "delete-review";
    }
    return "keep";
}
RetentionAdvice suggestRetention(const AssetInfo& asset) {
    RetentionAdvice advice;
    if (asset.legalHold) {
        advice.action = RetentionAction::Keep;
        advice.confidence01 = 1.0;
        advice.reason = "legal hold: keep regardless of age (suggest-only)";
    } else if (asset.formatObsolete) {
        advice.action = RetentionAction::MigrateFormat;
        advice.confidence01 = 0.9;
        advice.reason = "obsolete format: migrate before readers disappear "
                        "(suggest-only, nothing moved)";
    } else if (asset.lastAccessDaysAgo > 730 && asset.hasVerifiedCopy) {
        advice.action = RetentionAction::DeleteReview;
        advice.confidence01 = 0.55;
        advice.reason = "untouched >2y with a verified copy: human delete review "
                        "(suggest-only, nothing deleted)";
    } else if (asset.lastAccessDaysAgo > 365) {
        advice.action = RetentionAction::ArchiveReview;
        advice.confidence01 = 0.65;
        advice.reason = "untouched >1y: archive review (suggest-only)";
    } else {
        advice.action = RetentionAction::Keep;
        advice.confidence01 = 0.8;
        advice.reason = "recently accessed: keep (suggest-only)";
    }
    return advice;
}

} // namespace lumen::media8
