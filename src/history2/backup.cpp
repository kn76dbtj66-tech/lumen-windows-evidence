// LUMEN history2 — backup manager implementation.
#include "lumen/history2/backup.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace lumen::history2 {
namespace fs = std::filesystem;

const char* backupKindName(BackupKind k) {
    switch (k) {
        case BackupKind::Manual: return "manual";
        case BackupKind::Autosave: return "autosave";
        case BackupKind::PreRestore: return "pre-restore";
        case BackupKind::PreMerge: return "pre-merge";
        case BackupKind::Export: return "export";
    }
    return "manual";
}

bool AutosavePolicy::due(std::int64_t lastAutosaveMs, std::int64_t nowMs,
                         std::size_t editsSince) const {
    if (editsSince < minEdits) return false;
    if (lastAutosaveMs == 0) return true;
    return nowMs - lastAutosaveMs >= intervalMs;
}

namespace {

std::string sanitizeStem(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_')
            out += c;
        else if (!out.empty() && out.back() != '-')
            out += '-';
        if (out.size() >= 40) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? std::string("show") : out;
}

bool readWholeFile(const std::string& path, std::string& out,
                   std::string* error = nullptr) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);  // stat BEFORE reading (F1)
    if (ec) { if (error) *error = "cannot open " + path; return false; }
    if (size > kMaxHistoryBackupFileBytes) {
        if (error) *error =
            "file too large: " + path + " is " + std::to_string(size) +
                    " bytes, cap is " + std::to_string(kMaxHistoryBackupFileBytes) +
                    " bytes (kMaxHistoryBackupFileBytes)";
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
    out = std::move(text);
    return true;
}

bool atomicWrite(const std::string& path, const std::string& content,
                 std::string& error) {
    std::error_code ec;
    const fs::path target(path);
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) { error = "cannot write " + tmp; return false; }
        f << content;
        f.flush();
        if (!f) { error = "write failed: " + tmp; return false; }
    }
    fs::rename(tmp, target, ec);
    if (ec) { error = "rename failed: " + ec.message(); return false; }
    return true;
}

std::string renderBackup(const BackupInfo& info, const std::string& payload) {
    std::string out = "LUMEN-BACKUP2 1\n";
    out += "show\t" + escapeField(info.showName) + "\n";
    out += "label\t" + escapeField(info.label) + "\n";
    out += "kind\t" + std::to_string(static_cast<int>(info.kind)) + "\n";
    out += "created\t" + std::to_string(info.createdMs) + "\n";
    out += "sequence\t" + std::to_string(info.sequence) + "\n";
    out += "pinned\t" + std::string(info.pinned ? "1" : "0") + "\n";
    out += "bytes\t" + std::to_string(payload.size()) + "\n";
    out += "hash\t" + hex64(fnv1a64(payload)) + "\n";
    out += "crc\t" + hex32(crc32(payload)) + "\n";
    out += "payload\n";
    out += payload;
    return out;
}

// Parse + fully verify one backup file. payloadOut may be nullptr.
BackupInfo parseBackupFile(const std::string& path, std::string* payloadOut) {
    BackupInfo info;
    info.path = path;
    info.id = fs::path(path).stem().string();
    std::string content;
    std::string readError;
    if (!readWholeFile(path, content, &readError)) {
        info.problem = readError.empty() ? "cannot read file" : readError;
        return info;
    }
    const std::string marker = "\npayload\n";
    const auto pos = content.find(marker);
    if (pos == std::string::npos) { info.problem = "missing payload marker"; return info; }
    const std::string header = content.substr(0, pos + 1);
    const std::string payload = content.substr(pos + marker.size());
    std::map<std::string, std::string> meta;
    std::size_t start = 0;
    bool first = true;
    while (start < header.size()) {
        const auto nl = header.find('\n', start);
        const std::string line = header.substr(start, nl - start);
        start = nl == std::string::npos ? header.size() : nl + 1;
        if (first) {
            first = false;
            if (line != "LUMEN-BACKUP2 1") { info.problem = "not a LUMEN-BACKUP2 file"; return info; }
            continue;
        }
        const auto tab = line.find('\t');
        if (tab == std::string::npos) { info.problem = "bad header line"; return info; }
        meta[line.substr(0, tab)] = line.substr(tab + 1);
    }
    auto getStr = [&](const char* key, std::string& dst) {
        const auto it = meta.find(key);
        return it != meta.end() && unescapeField(it->second, dst);
    };
    auto getNum = [&](const char* key, auto& dst) {
        const auto it = meta.find(key);
        if (it == meta.end()) return false;
        try {
            std::size_t used = 0;
            dst = static_cast<std::decay_t<decltype(dst)>>(std::stoll(it->second, &used));
            return used == it->second.size();
        } catch (...) { return false; }
    };
    int kind = 0;
    std::int64_t bytes = -1;
    if (!getStr("show", info.showName) || !getStr("label", info.label) ||
        !getNum("kind", kind) || !getNum("created", info.createdMs) ||
        !getNum("sequence", info.sequence) || !getNum("bytes", bytes)) {
        info.problem = "incomplete backup header";
        return info;
    }
    info.kind = static_cast<BackupKind>(std::clamp(kind, 0, 4));
    info.pinned = meta.count("pinned") && meta["pinned"] == "1";
    info.payloadBytes = payload.size();
    info.payloadHash = fnv1a64(payload);
    if (bytes < 0 || static_cast<std::size_t>(bytes) != payload.size()) {
        info.problem = "payload size mismatch (truncated or padded)";
        return info;
    }
    if (!meta.count("crc") || meta["crc"] != hex32(crc32(payload))) {
        info.problem = "payload crc mismatch (corrupt)";
        return info;
    }
    if (!meta.count("hash") || meta["hash"] != hex64(info.payloadHash)) {
        info.problem = "payload hash mismatch (corrupt)";
        return info;
    }
    info.valid = true;
    if (payloadOut) *payloadOut = payload;
    return info;
}

} // namespace

BackupManager::BackupManager(std::string directory) : dir_(std::move(directory)) {}

std::vector<BackupInfo> BackupManager::list() const {
    std::vector<BackupInfo> out;
    std::error_code ec;
    if (!fs::is_directory(dir_, ec)) return out;
    for (const auto& entry : fs::directory_iterator(dir_, ec)) {
        if (ec) break;
        const auto& p = entry.path();
        if (p.extension() == ".lumenbak")
            out.push_back(parseBackupFile(p.string(), nullptr));
    }
    std::sort(out.begin(), out.end(), [](const BackupInfo& a, const BackupInfo& b) {
        if (a.createdMs != b.createdMs) return a.createdMs > b.createdMs;
        return a.sequence > b.sequence;
    });
    return out;
}

std::vector<BackupInfo> BackupManager::list(BackupKind kind) const {
    std::vector<BackupInfo> out;
    for (const auto& b : list()) if (b.kind == kind) out.push_back(b);
    return out;
}

std::optional<BackupInfo> BackupManager::find(const std::string& id) const {
    for (const auto& b : list()) if (b.id == id) return b;
    return std::nullopt;
}

std::optional<BackupInfo> BackupManager::newestValid(
    std::optional<BackupKind> kind) const {
    for (const auto& b : list())
        if (b.valid && (!kind || b.kind == *kind)) return b;
    return std::nullopt;
}

std::uint64_t BackupManager::nextSequence() const {
    std::uint64_t next = 1;
    for (const auto& b : list()) next = std::max(next, b.sequence + 1);
    // Also honour sequences embedded in filenames of corrupt files.
    std::error_code ec;
    if (fs::is_directory(dir_, ec)) {
        for (const auto& entry : fs::directory_iterator(dir_, ec)) {
            const std::string stem = entry.path().stem().string();
            std::vector<std::string> parts;
            std::size_t start = 0;
            while (true) {
                const auto dot = stem.find('.', start);
                if (dot == std::string::npos) { parts.push_back(stem.substr(start)); break; }
                parts.push_back(stem.substr(start, dot - start));
                start = dot + 1;
            }
            if (parts.size() == 4) {
                try { next = std::max(next, static_cast<std::uint64_t>(std::stoull(parts[2])) + 1); }
                catch (...) {}
            }
        }
    }
    return next;
}

BackupResult BackupManager::create(const std::string& payload,
                                   const std::string& showName,
                                   const std::string& label, BackupKind kind,
                                   std::int64_t tsMs, bool pinned) {
    BackupResult r;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    if (ec) { r.error = "cannot create backup directory: " + ec.message(); return r; }
    BackupInfo info;
    info.showName = showName;
    info.label = label;
    info.kind = kind;
    info.createdMs = tsMs;
    info.pinned = pinned;
    info.payloadBytes = payload.size();
    info.payloadHash = fnv1a64(payload);
    info.sequence = nextSequence();
    while (true) {
        char seq[16];
        std::snprintf(seq, sizeof seq, "%06llu",
                      static_cast<unsigned long long>(info.sequence));
        info.id = sanitizeStem(showName) + "." + backupKindName(kind) + "." + seq +
                  "." + std::to_string(tsMs);
        info.path = (fs::path(dir_) / (info.id + ".lumenbak")).string();
        if (!fs::exists(info.path)) break;
        ++info.sequence;
    }
    std::string error;
    if (!atomicWrite(info.path, renderBackup(info, payload), error)) {
        r.error = error;
        return r;
    }
    info.valid = true;
    r.ok = true;
    r.info = info;
    return r;
}

BackupResult BackupManager::createFromDocument(const Document& doc,
                                               const std::string& label,
                                               BackupKind kind, std::int64_t tsMs,
                                               bool pinned) {
    return create(serializeDocument(doc), doc.name, label, kind, tsMs, pinned);
}

BackupResult BackupManager::createFromHistory(const HistoryTree& tree,
                                              const std::string& label,
                                              BackupKind kind, std::int64_t tsMs,
                                              bool pinned) {
    return create(tree.serialize(), tree.currentDocument().name, label, kind, tsMs,
                  pinned);
}

bool BackupManager::read(const std::string& id, std::string& payloadOut,
                         std::string& error) const {
    const std::string path = (fs::path(dir_) / (id + ".lumenbak")).string();
    const BackupInfo info = parseBackupFile(path, &payloadOut);
    if (!info.valid) {
        error = "backup " + id + " unusable: " + info.problem;
        payloadOut.clear();
        return false;
    }
    return true;
}

bool BackupManager::readDocument(const std::string& id, Document& out,
                                 std::string& error) const {
    std::string payload;
    return read(id, payload, error) && parseDocument(payload, out, error);
}

bool BackupManager::readHistory(const std::string& id, HistoryTree& out,
                                std::string& error) const {
    std::string payload;
    return read(id, payload, error) && HistoryTree::deserialize(payload, out, error);
}

BackupInfo BackupManager::verify(const std::string& id) const {
    return parseBackupFile((fs::path(dir_) / (id + ".lumenbak")).string(), nullptr);
}

BackupResult BackupManager::restoreToFile(const std::string& id,
                                          const std::string& targetPath,
                                          std::int64_t tsMs,
                                          std::string* preRestoreIdOut) {
    BackupResult r;
    std::string payload, error;
    if (!read(id, payload, error)) { r.error = error; return r; }
    const auto info = find(id);
    std::string existing, existingError;
    const bool haveExisting = readWholeFile(targetPath, existing, &existingError);
    if (!haveExisting &&
        existingError.rfind("file too large", 0) == 0) {
        // Never overwrite an oversize target we could not back up first.
        r.error = existingError;
        return r;
    }
    if (haveExisting && existing != payload) {
        auto pre = create(existing, info ? info->showName : "show",
                          "Before restore of " + id, BackupKind::PreRestore, tsMs);
        if (!pre.ok) { r.error = "pre-restore backup failed: " + pre.error; return r; }
        if (preRestoreIdOut) *preRestoreIdOut = pre.info.id;
    }
    if (!atomicWrite(targetPath, payload, error)) { r.error = error; return r; }
    r.ok = true;
    if (info) r.info = *info;
    return r;
}

bool BackupManager::setPinned(const std::string& id, bool pinned, std::string& error) {
    std::string payload;
    if (!read(id, payload, error)) return false;
    const auto info = find(id);
    if (!info) { error = "backup not found: " + id; return false; }
    BackupInfo updated = *info;
    updated.pinned = pinned;
    return atomicWrite(updated.path, renderBackup(updated, payload), error);
}

bool BackupManager::remove(const std::string& id, std::string& error) {
    std::error_code ec;
    const std::string path = (fs::path(dir_) / (id + ".lumenbak")).string();
    if (!fs::remove(path, ec)) {
        error = "cannot remove backup " + id + (ec ? ": " + ec.message() : " (not found)");
        return false;
    }
    return true;
}

BackupResult BackupManager::exportTo(const std::string& id,
                                     const std::string& destPath) const {
    BackupResult r;
    std::string payload, error;
    if (!read(id, payload, error)) { r.error = error; return r; }
    const auto info = find(id);
    std::string content;
    if (!readWholeFile(info->path, content) || !atomicWrite(destPath, content, error)) {
        r.error = error.empty() ? "export failed" : error;
        return r;
    }
    r.ok = true;
    r.info = *info;
    r.info.path = destPath;
    return r;
}

BackupResult BackupManager::importFrom(const std::string& srcPath, std::int64_t tsMs) {
    BackupResult r;
    std::string payload;
    const BackupInfo src = parseBackupFile(srcPath, &payload);
    if (!src.valid) { r.error = "import refused: " + src.problem; return r; }
    return create(payload, src.showName, src.label, src.kind, tsMs, src.pinned);
}

PruneReport BackupManager::prune(const RetentionPolicy& policy, std::int64_t nowMs) {
    PruneReport report;
    const auto all = list(); // newest first
    std::set<std::string> toRemove;
    std::string newestValidId;
    for (const auto& b : all) if (b.valid) { newestValidId = b.id; break; }

    auto groupOf = [](BackupKind k) {
        switch (k) {
            case BackupKind::Autosave: return 1;
            case BackupKind::PreRestore:
            case BackupKind::PreMerge: return 2;
            default: return 0; // manual + export
        }
    };
    const std::size_t keepFor[3] = {policy.keepManual, policy.keepAutosave,
                                    policy.keepSafety};
    std::size_t seenInGroup[3] = {0, 0, 0};
    std::map<std::int64_t, bool> autosaveDayKept;
    for (const auto& b : all) {
        if (!b.valid) { ++report.keptCorrupt; continue; }
        if (b.pinned) { ++report.keptPinned; continue; }
        const int g = groupOf(b.kind);
        const std::size_t rank = seenInGroup[g]++;
        bool drop = rank >= keepFor[g];
        if (policy.maxAgeMs > 0 && nowMs - b.createdMs > policy.maxAgeMs) drop = true;
        if (b.kind == BackupKind::Autosave && policy.thinAutosaveAfterMs > 0 &&
            nowMs - b.createdMs > policy.thinAutosaveAfterMs) {
            const std::int64_t day = b.createdMs / 86'400'000;
            if (autosaveDayKept[day]) drop = true;
            else autosaveDayKept[day] = true; // newest of that day survives thinning
        }
        if (drop && b.id != newestValidId) toRemove.insert(b.id);
    }
    for (const auto& b : all) {
        if (toRemove.count(b.id)) {
            std::string error;
            if (remove(b.id, error)) report.removedIds.push_back(b.id);
            else ++report.kept;
        } else if (b.valid && !b.pinned) {
            ++report.kept;
        }
    }
    return report;
}

std::string BackupManager::describe() const {
    const auto all = list();
    std::map<std::string, std::size_t> byKind;
    std::size_t bytes = 0, corrupt = 0;
    for (const auto& b : all) {
        if (b.valid) { byKind[backupKindName(b.kind)]++; bytes += b.payloadBytes; }
        else ++corrupt;
    }
    std::ostringstream out;
    out << "backups in " << dir_ << ": " << all.size() << " files, " << bytes
        << " payload bytes";
    for (const auto& [kind, n] : byKind) out << ", " << n << " " << kind;
    if (corrupt) out << ", " << corrupt << " CORRUPT (kept for forensics)";
    if (const auto newest = newestValid())
        out << "; newest valid: " << newest->id << " \"" << newest->label << "\"";
    return out.str();
}

} // namespace lumen::history2
