#include "lumen/security/signing.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::security {
namespace {
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '=') o += "\\=";
        else o += c;
    }
    return o;
}
std::string unesc(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char n = s[++i];
            o += (n == 'n' ? '\n' : n);
        } else o += s[i];
    }
    return o;
}
bool readAll(const std::string& path, Bytes& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}
} // namespace

std::string SigningKey::fingerprint() const { return hexEncode(sha256(secret)).substr(0, 16); }

bool KeyRing::add(SigningKey key, bool makeActive) {
    if (key.id.empty() || key.secret.size() < 16) return false;
    const std::string id = key.id;
    keys[id] = std::move(key);
    if (makeActive || activeId.empty()) activeId = id;
    return true;
}
bool KeyRing::rotateTo(const std::string& id) {
    if (!keys.count(id)) return false;
    activeId = id; return true;
}
bool KeyRing::retire(const std::string& id) {
    if (id == activeId) return false;
    return keys.erase(id) > 0;
}
const SigningKey* KeyRing::active() const { return find(activeId); }
const SigningKey* KeyRing::find(const std::string& id) const {
    auto it = keys.find(id);
    return it == keys.end() ? nullptr : &it->second;
}
std::string KeyRing::serialize() const {
    std::string o = "lumen-keyring 1\nactive=" + esc(activeId) + "\n";
    for (const auto& [id, k] : keys) o += "key " + esc(id) + " " + hexEncode(k.secret) + "\n";
    return o;
}
bool KeyRing::deserialize(const std::string& text) {
    KeyRing tmp;
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "lumen-keyring 1") return false;
    while (std::getline(in, line)) {
        if (line.rfind("active=", 0) == 0) tmp.activeId = unesc(line.substr(7));
        else if (line.rfind("key ", 0) == 0) {
            std::istringstream ls(line.substr(4));
            std::string id, hex;
            if (!(ls >> id >> hex)) return false;
            SigningKey k; k.id = unesc(id);
            if (!hexDecode(hex, k.secret) || k.secret.size() < 16) return false;
            tmp.keys[k.id] = std::move(k);
        } else if (!line.empty()) return false;
    }
    if (!tmp.activeId.empty() && !tmp.keys.count(tmp.activeId)) return false;
    *this = std::move(tmp);
    return true;
}

std::string SignatureManifest::canonical() const {
    std::ostringstream o;
    o << "lumen-sig " << version << "\nsigner=" << esc(signer) << "\nkey=" << esc(keyId)
      << "\nsignedAtMs=" << signedAtMs << "\nfile=" << esc(fileName)
      << "\nsize=" << fileSize << "\nsha256=" << fileSha256 << "\n";
    return o.str();
}
std::string SignatureManifest::serialize() const {
    return canonical() + "signature=" + signature + "\n";
}
bool SignatureManifest::parse(const std::string& text, SignatureManifest& out) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "lumen-sig 1") return false;
    SignatureManifest m;
    bool haveSig = false, haveHash = false;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) return false;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        try {
            if (k == "signer") m.signer = unesc(v);
            else if (k == "key") m.keyId = unesc(v);
            else if (k == "signedAtMs") m.signedAtMs = std::stoll(v);
            else if (k == "file") m.fileName = unesc(v);
            else if (k == "size") m.fileSize = std::stoull(v);
            else if (k == "sha256") { m.fileSha256 = v; haveHash = v.size() == 64; }
            else if (k == "signature") { m.signature = v; haveSig = v.size() == 64; }
            else return false; // unknown field: refuse, don't guess
        } catch (...) { return false; }
    }
    if (!haveSig || !haveHash || m.keyId.empty()) return false;
    out = std::move(m);
    return true;
}

bool signBytes(const KeyRing& ring, const std::string& signer, const std::string& fileName,
               const Bytes& content, std::int64_t nowMs, SignatureManifest& out) {
    const SigningKey* k = ring.active();
    if (!k) return false;
    out = SignatureManifest{};
    out.signer = signer;
    out.keyId = k->id;
    out.signedAtMs = nowMs;
    out.fileName = std::filesystem::path(fileName).filename().string();
    out.fileSize = content.size();
    out.fileSha256 = hexEncode(sha256(content));
    out.signature = hexEncode(hmacSha256(k->secret, out.canonical()));
    return true;
}

VerifyResult verifyBytes(const KeyRing& ring, const SignatureManifest& m, const Bytes& content) {
    const SigningKey* k = ring.find(m.keyId);
    if (!k) return {VerifyStatus::UnknownKey, "key id not in ring: " + m.keyId};
    if (content.size() != m.fileSize) return {VerifyStatus::SizeMismatch, "file size differs from manifest"};
    if (!constantTimeEqual(hexEncode(sha256(content)), m.fileSha256))
        return {VerifyStatus::HashMismatch, "file content hash differs (modified after signing)"};
    const std::string expected = hexEncode(hmacSha256(k->secret, m.canonical()));
    if (!constantTimeEqual(expected, m.signature))
        return {VerifyStatus::BadSignature, "manifest signature invalid (forged or wrong key)"};
    return {VerifyStatus::Ok, "signed by " + m.signer + " key " + m.keyId};
}

bool signFile(const KeyRing& ring, const std::string& signer, const std::string& path,
              std::int64_t nowMs, std::string& err) {
    Bytes content;
    if (!readAll(path, content)) { err = "cannot read " + path; return false; }
    SignatureManifest m;
    if (!signBytes(ring, signer, path, content, nowMs, m)) { err = "no active signing key"; return false; }
    std::ofstream f(path + ".lsig", std::ios::binary | std::ios::trunc);
    if (!f) { err = "cannot write manifest"; return false; }
    f << m.serialize();
    return static_cast<bool>(f);
}

VerifyResult verifyFile(const KeyRing& ring, const std::string& path) {
    Bytes content, manifestBytes;
    if (!readAll(path, content)) return {VerifyStatus::Malformed, "cannot read file"};
    if (!readAll(path + ".lsig", manifestBytes)) return {VerifyStatus::Malformed, "missing .lsig manifest"};
    SignatureManifest m;
    if (!SignatureManifest::parse(toString(manifestBytes), m))
        return {VerifyStatus::Malformed, "unparseable .lsig manifest"};
    return verifyBytes(ring, m, content);
}

} // namespace lumen::security
