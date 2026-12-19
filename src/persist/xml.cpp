#include "lumen/persist/xml.hpp"

#include <cctype>

namespace lumen::persist::xml {
namespace {

std::string localName(const std::string& n) {
    const auto pos = n.find(':');
    return pos == std::string::npos ? n : n.substr(pos + 1);
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
void appendUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}
bool decodeEntities(const std::string& in, std::string& out, std::string& err) {
    out.clear();
    for (std::size_t i = 0; i < in.size();) {
        if (in[i] != '&') { out += in[i++]; continue; }
        const auto semi = in.find(';', i);
        if (semi == std::string::npos || semi - i > 12) {
            err = "unterminated entity reference";
            return false;
        }
        const std::string ent = in.substr(i + 1, semi - i - 1);
        if (ent == "amp") out += '&';
        else if (ent == "lt") out += '<';
        else if (ent == "gt") out += '>';
        else if (ent == "quot") out += '"';
        else if (ent == "apos") out += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            try {
                const bool hex = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X');
                const unsigned cp = static_cast<unsigned>(
                    std::stoul(ent.substr(hex ? 2 : 1), nullptr, hex ? 16 : 10));
                appendUtf8(out, cp);
            } catch (...) { err = "bad numeric character reference"; return false; }
        } else { err = "unknown entity &" + ent + ";"; return false; }
        i = semi + 1;
    }
    return true;
}

struct Parser {
    const std::string& s;
    std::size_t pos = 0;
    std::string err;
    explicit Parser(const std::string& text) : s(text) {}

    bool startsWith(const char* p) const {
        return s.compare(pos, std::char_traits<char>::length(p), p) == 0;
    }
    void skipWs() {
        while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    }
    // Skip prolog, comments, PIs, DOCTYPE (no internal subset support).
    bool skipMisc() {
        for (;;) {
            skipWs();
            if (startsWith("<!--")) {
                const auto e = s.find("-->", pos + 4);
                if (e == std::string::npos) { err = "unterminated comment"; return false; }
                pos = e + 3;
            } else if (startsWith("<?")) {
                const auto e = s.find("?>", pos + 2);
                if (e == std::string::npos) { err = "unterminated processing instruction"; return false; }
                pos = e + 2;
            } else if (startsWith("<!DOCTYPE") || startsWith("<!doctype")) {
                const auto e = s.find('>', pos);
                if (e == std::string::npos) { err = "unterminated DOCTYPE"; return false; }
                if (s.find('[', pos) < e) { err = "DOCTYPE internal subset not supported"; return false; }
                pos = e + 1;
            } else return true;
        }
    }
    std::string readName() {
        const std::size_t start = pos;
        while (pos < s.size()) {
            const char c = s[pos];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' ||
                c == '.' || c == ':')
                ++pos;
            else break;
        }
        return s.substr(start, pos - start);
    }
    bool parseElement(Node& node, int depth) {
        if (depth > 256) { err = "element nesting too deep"; return false; }
        if (pos >= s.size() || s[pos] != '<') { err = "expected '<'"; return false; }
        ++pos;
        const std::string rawName = readName();
        if (rawName.empty()) { err = "expected element name"; return false; }
        node.name = localName(rawName);
        for (;;) { // attributes
            skipWs();
            if (pos >= s.size()) { err = "unterminated tag <" + rawName; return false; }
            if (startsWith("/>")) { pos += 2; return true; }
            if (s[pos] == '>') { ++pos; break; }
            const std::string aname = readName();
            if (aname.empty()) { err = "expected attribute name in <" + rawName; return false; }
            skipWs();
            if (pos >= s.size() || s[pos] != '=') { err = "expected '=' after " + aname; return false; }
            ++pos; skipWs();
            if (pos >= s.size() || (s[pos] != '"' && s[pos] != '\'')) {
                err = "expected quoted value for " + aname; return false;
            }
            const char quote = s[pos++];
            const auto end = s.find(quote, pos);
            if (end == std::string::npos) { err = "unterminated attribute " + aname; return false; }
            std::string value;
            if (!decodeEntities(s.substr(pos, end - pos), value, err)) return false;
            pos = end + 1;
            node.attrs.emplace_back(localName(aname), std::move(value));
        }
        std::string text;
        for (;;) { // content
            if (pos >= s.size()) { err = "unterminated element <" + rawName; return false; }
            if (startsWith("</")) {
                pos += 2;
                const std::string close = readName();
                skipWs();
                if (pos >= s.size() || s[pos] != '>') { err = "bad closing tag"; return false; }
                ++pos;
                if (close != rawName) {
                    err = "mismatched closing tag </" + close + "> for <" + rawName + ">";
                    return false;
                }
                node.text = trim(text);
                return true;
            }
            if (startsWith("<!--") || startsWith("<?")) {
                if (!skipMisc()) return false;
                continue;
            }
            if (startsWith("<![CDATA[")) {
                const auto e = s.find("]]>", pos + 9);
                if (e == std::string::npos) { err = "unterminated CDATA"; return false; }
                text += s.substr(pos + 9, e - pos - 9);
                pos = e + 3;
                continue;
            }
            if (s[pos] == '<') {
                Node child;
                if (!parseElement(child, depth + 1)) return false;
                node.children.push_back(std::move(child));
                continue;
            }
            const auto lt = s.find('<', pos);
            const std::size_t end = lt == std::string::npos ? s.size() : lt;
            std::string decoded;
            if (!decodeEntities(s.substr(pos, end - pos), decoded, err)) return false;
            text += decoded;
            pos = end;
        }
    }
};

} // namespace

std::optional<std::string> Node::attr(const std::string& key) const {
    for (const auto& [k, v] : attrs)
        if (k == key) return v;
    return std::nullopt;
}
std::string Node::attrOr(const std::string& key, const std::string& fallback) const {
    const auto v = attr(key);
    return v ? *v : fallback;
}
const Node* Node::child(const std::string& name) const {
    for (const auto& c : children)
        if (c.name == name) return &c;
    return nullptr;
}
std::vector<const Node*> Node::childrenNamed(const std::string& name) const {
    std::vector<const Node*> out;
    for (const auto& c : children)
        if (c.name == name) out.push_back(&c);
    return out;
}
const Node* Node::find(const std::string& name) const {
    if (this->name == name) return this;
    for (const auto& c : children)
        if (const Node* hit = c.find(name)) return hit;
    return nullptr;
}

ParseResult parse(const std::string& text) {
    ParseResult r;
    std::string_view view(text);
    if (view.size() >= 3 && static_cast<unsigned char>(view[0]) == 0xEF &&
        static_cast<unsigned char>(view[1]) == 0xBB &&
        static_cast<unsigned char>(view[2]) == 0xBF)
        view.remove_prefix(3); // UTF-8 BOM
    const std::string stripped(view);
    Parser p(stripped);
    if (!p.skipMisc()) { r.error = p.err; return r; }
    if (!p.parseElement(r.root, 0)) { r.error = p.err; return r; }
    if (!p.skipMisc()) { r.error = p.err; return r; }
    if (p.pos != stripped.size()) { r.error = "trailing content after root element"; return r; }
    r.ok = true;
    return r;
}

} // namespace lumen::persist::xml
