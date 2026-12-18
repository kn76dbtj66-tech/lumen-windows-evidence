// LUMEN gltfimp implementation — original glTF 2.0 JSON subset parser.
// See gltfimp.hpp. Stdlib only; no external assets are ever loaded.
#include "lumen/gltfimp/gltfimp.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

namespace lumen::gltfimp {

// ---------- math ----------
double Vec3::length() const { return std::sqrt(x * x + y * y + z * z); }
double Quat::norm() const { return std::sqrt(x * x + y * y + z * z + w * w); }

Mat4 Mat4::identity() {
    Mat4 r{};
    r.m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return r;
}
Vec3 Mat4::transformPoint(const Vec3& p) const {
    double w = at(3, 0) * p.x + at(3, 1) * p.y + at(3, 2) * p.z + at(3, 3);
    Vec3 r{at(0, 0) * p.x + at(0, 1) * p.y + at(0, 2) * p.z + at(0, 3),
           at(1, 0) * p.x + at(1, 1) * p.y + at(1, 2) * p.z + at(1, 3),
           at(2, 0) * p.x + at(2, 1) * p.y + at(2, 2) * p.z + at(2, 3)};
    if (w != 0.0 && w != 1.0) r = r * (1.0 / w);
    return r;
}
Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double s = 0.0;
            for (int k = 0; k < 4; ++k) s += a.at(i, k) * b.at(k, j);
            r.m[static_cast<std::size_t>(i * 4 + j)] = s;
        }
    return r;
}
Mat4 fromTRS(const Vec3& t, const Quat& qIn, const Vec3& s) {
    double n = qIn.norm();
    Quat q = n > 1e-12 ? Quat{qIn.x / n, qIn.y / n, qIn.z / n, qIn.w / n}
                       : Quat{0, 0, 0, 1};
    double x = q.x, y = q.y, z = q.z, w = q.w;
    Mat4 r = Mat4::identity();
    // R * S: scale applied first, so column j of R is scaled by s[j].
    r.m = {(1 - 2 * (y * y + z * z)) * s.x, (2 * (x * y - z * w)) * s.y,
           (2 * (x * z + y * w)) * s.z, t.x,
           (2 * (x * y + z * w)) * s.x, (1 - 2 * (x * x + z * z)) * s.y,
           (2 * (y * z - x * w)) * s.z, t.y,
           (2 * (x * z - y * w)) * s.x, (2 * (y * z + x * w)) * s.y,
           (1 - 2 * (x * x + y * y)) * s.z, t.z,
           0, 0, 0, 1};
    return r;
}
Mat4 fromColumnMajor(const std::array<double, 16>& cm) {
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[static_cast<std::size_t>(i * 4 + j)] =
                cm[static_cast<std::size_t>(j * 4 + i)];
    return r;
}

bool BBox::contains(const Vec3& p) const {
    return valid && p.x >= min.x && p.x <= max.x && p.y >= min.y &&
           p.y <= max.y && p.z >= min.z && p.z <= max.z;
}
void BBox::expand(const Vec3& p) {
    if (!valid) { min = max = p; valid = true; return; }
    min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
    max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
}
void BBox::expand(const BBox& o) {
    if (!o.valid) return;
    expand(o.min);
    expand(o.max);
}
BBox BBox::transformed(const Mat4& m) const {
    BBox r;
    if (!valid) return r;
    for (int i = 0; i < 8; ++i)
        r.expand(m.transformPoint({(i & 1) ? max.x : min.x,
                                   (i & 2) ? max.y : min.y,
                                   (i & 4) ? max.z : min.z}));
    return r;
}

Mat4 Node::localMatrix() const {
    if (hasMatrix) return fromColumnMajor(matrix);
    return fromTRS(translation, rotation, scale);
}
int Primitive::attribute(const std::string& semantic) const {
    for (const auto& [k, v] : attributes)
        if (k == semantic) return v;
    return -1;
}

// ---------- naming helpers ----------
const char* componentTypeName(int t) {
    switch (t) {
        case 5120: return "BYTE"; case 5121: return "UNSIGNED_BYTE";
        case 5122: return "SHORT"; case 5123: return "UNSIGNED_SHORT";
        case 5125: return "UNSIGNED_INT"; case 5126: return "FLOAT";
        default: return "UNKNOWN";
    }
}
int componentTypeBytes(int t) {
    switch (t) {
        case 5120: case 5121: return 1;
        case 5122: case 5123: return 2;
        case 5125: case 5126: return 4;
        default: return 0;
    }
}
int typeComponentCount(const std::string& type) {
    if (type == "SCALAR") return 1;
    if (type == "VEC2") return 2;
    if (type == "VEC3") return 3;
    if (type == "VEC4" || type == "MAT2") return 4;
    if (type == "MAT3") return 9;
    if (type == "MAT4") return 16;
    return 0;
}
const char* primitiveModeName(int mode) {
    switch (mode) {
        case 0: return "POINTS"; case 1: return "LINES";
        case 2: return "LINE_LOOP"; case 3: return "LINE_STRIP";
        case 4: return "TRIANGLES"; case 5: return "TRIANGLE_STRIP";
        case 6: return "TRIANGLE_FAN"; default: return "UNKNOWN";
    }
}
std::int64_t accessorByteSize(const Accessor& a) {
    int bytes = componentTypeBytes(a.componentType);
    int comps = typeComponentCount(a.type);
    if (bytes == 0 || comps == 0 || a.count < 0) return 0;
    return a.count * bytes * comps;
}

// ---------- conversion ----------
double metersPerUnit(Unit u) {
    switch (u) {
        case Unit::Meters: return 1.0;
        case Unit::Centimeters: return 0.01;
        case Unit::Millimeters: return 0.001;
        case Unit::Feet: return 0.3048;
        case Unit::Inches: return 0.0254;
    }
    return 1.0;
}
const char* unitName(Unit u) {
    switch (u) {
        case Unit::Meters: return "m"; case Unit::Centimeters: return "cm";
        case Unit::Millimeters: return "mm"; case Unit::Feet: return "ft";
        case Unit::Inches: return "in";
    }
    return "m";
}
ConversionPlan makeConversionPlan(Unit sourceAssumed, Unit target) {
    ConversionPlan p;
    p.sourceUnit = sourceAssumed;
    p.targetUnit = target;
    p.scale = metersPerUnit(sourceAssumed) / metersPerUnit(target);
    // (x, y, z)_glTF -> (x, -z, y)_stage : Y-up -> Z-up, proper rotation.
    p.axis = {1, 0, 0, 0, 0, -1, 0, 1, 0};
    p.determinant = 1.0;
    p.flipsWinding = false;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "glTF (right-handed, +Y up, +Z to viewer, assumed %s) -> "
                  "LUMEN stage (+X right, +Y upstage, +Z up, %s): "
                  "(x,y,z)->(x,-z,y) * %.6g; det +1, winding preserved",
                  unitName(sourceAssumed), unitName(target), p.scale);
    p.description = buf;
    return p;
}
Vec3 ConversionPlan::convertPoint(const Vec3& v) const {
    return {(axis[0] * v.x + axis[1] * v.y + axis[2] * v.z) * scale,
            (axis[3] * v.x + axis[4] * v.y + axis[5] * v.z) * scale,
            (axis[6] * v.x + axis[7] * v.y + axis[8] * v.z) * scale};
}
BBox ConversionPlan::convertBBox(const BBox& b) const {
    BBox r;
    if (!b.valid) return r;
    for (int i = 0; i < 8; ++i)
        r.expand(convertPoint({(i & 1) ? b.max.x : b.min.x,
                               (i & 2) ? b.max.y : b.min.y,
                               (i & 4) ? b.max.z : b.min.z}));
    return r;
}

// ---------- minimal original JSON parser ----------
namespace {
struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;
    const Value* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& [k, v] : obj)
            if (k == key) return &v;
        return nullptr;
    }
    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
};

struct JsonParser {
    std::string_view s;
    std::size_t pos = 0;
    int maxDepth = 128;
    std::string error;
    std::size_t errorPos = 0;

    bool fail(const std::string& msg) {
        if (error.empty()) { error = msg; errorPos = pos; }
        return false;
    }
    void skipWs() {
        while (pos < s.size() &&
               (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r'))
            ++pos;
    }
    bool consume(char c) {
        skipWs();
        if (pos < s.size() && s[pos] == c) { ++pos; return true; }
        return false;
    }
    bool parseValue(Value& out, int depth) {
        if (depth > maxDepth) return fail("nesting too deep");
        skipWs();
        if (pos >= s.size()) return fail("unexpected end of input");
        char c = s[pos];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            out.type = Value::Type::String;
            return parseString(out.str);
        }
        if (c == 't') return parseLiteral("true", Value::Type::Bool, true, out);
        if (c == 'f') return parseLiteral("false", Value::Type::Bool, false, out);
        if (c == 'n') return parseLiteral("null", Value::Type::Null, false, out);
        return parseNumber(out);
    }
    bool parseLiteral(const char* lit, Value::Type t, bool b, Value& out) {
        std::size_t len = std::char_traits<char>::length(lit);
        if (s.substr(pos, len) != lit) return fail("invalid literal");
        pos += len;
        out.type = t;
        out.boolean = b;
        return true;
    }
    bool parseNumber(Value& out) {
        std::size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos])))
            return fail("invalid number");
        if (s[pos] == '0') ++pos;
        else while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        if (pos < s.size() && s[pos] == '.') {
            ++pos;
            if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos])))
                return fail("invalid fraction");
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos])))
                return fail("invalid exponent");
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        std::string text(s.substr(start, pos - start));
        out.type = Value::Type::Number;
        out.number = std::strtod(text.c_str(), nullptr);
        if (!std::isfinite(out.number)) return fail("number out of range");
        return true;
    }
    static void appendUtf8(std::string& out, unsigned cp) {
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
    bool parseHex4(unsigned& cp) {
        if (pos + 4 > s.size()) return fail("bad \\u escape");
        cp = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s[pos++];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= static_cast<unsigned>(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }
    bool parseString(std::string& out) {
        if (pos >= s.size() || s[pos] != '"') return fail("expected string");
        ++pos;
        out.clear();
        while (true) {
            if (pos >= s.size()) return fail("unterminated string");
            char c = s[pos++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20)
                return fail("control character in string");
            if (c != '\\') { out += c; continue; }
            if (pos >= s.size()) return fail("unterminated escape");
            char e = s[pos++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos + 1 < s.size() &&
                        s[pos] == '\\' && s[pos + 1] == 'u') {
                        pos += 2;
                        unsigned lo = 0;
                        if (!parseHex4(lo)) return false;
                        if (lo >= 0xDC00 && lo <= 0xDFFF)
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        else appendUtf8(out, 0xFFFD), cp = lo;
                    } else if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
                    appendUtf8(out, cp);
                    break;
                }
                default: return fail("invalid escape");
            }
        }
    }
    bool parseArray(Value& out, int depth) {
        out.type = Value::Type::Array;
        ++pos;  // [
        if (consume(']')) return true;
        while (true) {
            Value v;
            if (!parseValue(v, depth + 1)) return false;
            out.arr.push_back(std::move(v));
            if (consume(']')) return true;
            if (!consume(',')) return fail("expected ',' or ']' in array");
        }
    }
    bool parseObject(Value& out, int depth) {
        out.type = Value::Type::Object;
        ++pos;  // {
        if (consume('}')) return true;
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            if (!consume(':')) return fail("expected ':' in object");
            Value v;
            if (!parseValue(v, depth + 1)) return false;
            out.obj.emplace_back(std::move(key), std::move(v));
            if (consume('}')) return true;
            if (!consume(',')) return fail("expected ',' or '}' in object");
        }
    }
};

// Extraction helpers: tolerant, record shape problems as parse issues.
struct Extractor {
    Document& doc;
    void issue(const std::string& code, const std::string& path,
               const std::string& msg) {
        doc.parseIssues.push_back({Severity::Warning, code, path, msg});
    }
    std::string str(const Value& o, const char* key, const std::string& path,
                    const std::string& dflt = "") {
        const Value* v = o.find(key);
        if (!v) return dflt;
        if (v->type != Value::Type::String) {
            issue("type.string", path + "." + key, "expected string");
            return dflt;
        }
        return v->str;
    }
    double num(const Value& o, const char* key, const std::string& path, double dflt) {
        const Value* v = o.find(key);
        if (!v) return dflt;
        if (v->type != Value::Type::Number) {
            issue("type.number", path + "." + key, "expected number");
            return dflt;
        }
        return v->number;
    }
    int integer(const Value& o, const char* key, const std::string& path, int dflt) {
        return static_cast<int>(std::llround(num(o, key, path, dflt)));
    }
    bool boolean(const Value& o, const char* key, const std::string& path, bool dflt) {
        const Value* v = o.find(key);
        if (!v) return dflt;
        if (v->type != Value::Type::Bool) {
            issue("type.bool", path + "." + key, "expected boolean");
            return dflt;
        }
        return v->boolean;
    }
    std::vector<double> numArray(const Value& o, const char* key,
                                 const std::string& path) {
        std::vector<double> r;
        const Value* v = o.find(key);
        if (!v) return r;
        if (!v->isArray()) {
            issue("type.array", path + "." + key, "expected array");
            return r;
        }
        for (const Value& e : v->arr) {
            if (e.type != Value::Type::Number) {
                issue("type.number", path + "." + key, "expected number element");
                r.push_back(0.0);
            } else r.push_back(e.number);
        }
        return r;
    }
    std::vector<int> intArray(const Value& o, const char* key,
                              const std::string& path) {
        std::vector<int> r;
        for (double d : numArray(o, key, path)) r.push_back(static_cast<int>(std::llround(d)));
        return r;
    }
    std::vector<std::string> strArray(const Value& o, const char* key,
                                      const std::string& path) {
        std::vector<std::string> r;
        const Value* v = o.find(key);
        if (!v) return r;
        if (!v->isArray()) {
            issue("type.array", path + "." + key, "expected array");
            return r;
        }
        for (const Value& e : v->arr)
            if (e.type == Value::Type::String) r.push_back(e.str);
        return r;
    }
    const Value* arrayField(const Value& o, const char* key, const std::string& path) {
        const Value* v = o.find(key);
        if (v && !v->isArray()) {
            issue("type.array", path + "." + key, "expected array");
            return nullptr;
        }
        return v;
    }
};

std::string idxPath(const char* base, std::size_t i) {
    return std::string(base) + "[" + std::to_string(i) + "]";
}
}  // namespace

namespace {
Document extract(const Value& root) {
    Document doc;
    Extractor ex{doc};
    if (const Value* a = root.find("asset"); a && a->isObject()) {
        doc.asset.version = ex.str(*a, "version", "asset");
        doc.asset.minVersion = ex.str(*a, "minVersion", "asset");
        doc.asset.generator = ex.str(*a, "generator", "asset");
        doc.asset.copyright = ex.str(*a, "copyright", "asset");
    }
    doc.scene = ex.integer(root, "scene", "", -1);
    doc.extensionsUsed = ex.strArray(root, "extensionsUsed", "");
    doc.extensionsRequired = ex.strArray(root, "extensionsRequired", "");

    if (const Value* v = ex.arrayField(root, "scenes", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Scene sc;
            std::string p = idxPath("scenes", i);
            if (v->arr[i].isObject()) {
                sc.name = ex.str(v->arr[i], "name", p);
                sc.nodes = ex.intArray(v->arr[i], "nodes", p);
            }
            doc.scenes.push_back(std::move(sc));
        }
    if (const Value* v = ex.arrayField(root, "nodes", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Node n;
            std::string p = idxPath("nodes", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                n.name = ex.str(o, "name", p);
                n.mesh = ex.integer(o, "mesh", p, -1);
                n.camera = ex.integer(o, "camera", p, -1);
                n.skin = ex.integer(o, "skin", p, -1);
                n.children = ex.intArray(o, "children", p);
                auto t = ex.numArray(o, "translation", p);
                auto r = ex.numArray(o, "rotation", p);
                auto s = ex.numArray(o, "scale", p);
                n.hasTRS = o.find("translation") || o.find("rotation") || o.find("scale");
                if (t.size() == 3) n.translation = {t[0], t[1], t[2]};
                else if (!t.empty()) ex.issue("node.translation.size", p, "translation needs 3 numbers");
                if (r.size() == 4) n.rotation = {r[0], r[1], r[2], r[3]};
                else if (!r.empty()) ex.issue("node.rotation.size", p, "rotation needs 4 numbers");
                if (s.size() == 3) n.scale = {s[0], s[1], s[2]};
                else if (!s.empty()) ex.issue("node.scale.size", p, "scale needs 3 numbers");
                auto m = ex.numArray(o, "matrix", p);
                if (m.size() == 16) {
                    n.hasMatrix = true;
                    std::copy(m.begin(), m.end(), n.matrix.begin());
                } else if (!m.empty())
                    ex.issue("node.matrix.size", p, "matrix needs 16 numbers");
                n.weightCount = ex.numArray(o, "weights", p).size();
            }
            doc.nodes.push_back(std::move(n));
        }
    // Parent links (first claimant wins; duplicates flagged in validate()).
    for (std::size_t i = 0; i < doc.nodes.size(); ++i)
        for (int c : doc.nodes[i].children)
            if (c >= 0 && static_cast<std::size_t>(c) < doc.nodes.size() &&
                doc.nodes[static_cast<std::size_t>(c)].parent == -1)
                doc.nodes[static_cast<std::size_t>(c)].parent = static_cast<int>(i);

    if (const Value* v = ex.arrayField(root, "meshes", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Mesh mesh;
            std::string p = idxPath("meshes", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                mesh.name = ex.str(o, "name", p);
                mesh.weightCount = ex.numArray(o, "weights", p).size();
                if (const Value* prims = ex.arrayField(o, "primitives", p))
                    for (std::size_t j = 0; j < prims->arr.size(); ++j) {
                        Primitive prim;
                        std::string pp = p + ".primitives[" + std::to_string(j) + "]";
                        const Value& po = prims->arr[j];
                        if (po.isObject()) {
                            if (const Value* at = po.find("attributes");
                                at && at->isObject())
                                for (const auto& [k, val] : at->obj)
                                    if (val.type == Value::Type::Number)
                                        prim.attributes.emplace_back(
                                            k, static_cast<int>(std::llround(val.number)));
                            prim.indices = ex.integer(po, "indices", pp, -1);
                            prim.material = ex.integer(po, "material", pp, -1);
                            prim.mode = ex.integer(po, "mode", pp, 4);
                        }
                        mesh.primitives.push_back(std::move(prim));
                    }
            }
            doc.meshes.push_back(std::move(mesh));
        }
    if (const Value* v = ex.arrayField(root, "materials", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Material mat;
            std::string p = idxPath("materials", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                mat.name = ex.str(o, "name", p);
                mat.alphaMode = ex.str(o, "alphaMode", p, "OPAQUE");
                mat.alphaCutoff = ex.num(o, "alphaCutoff", p, 0.5);
                mat.doubleSided = ex.boolean(o, "doubleSided", p, false);
                auto em = ex.numArray(o, "emissiveFactor", p);
                if (em.size() == 3) mat.emissiveFactor = {em[0], em[1], em[2]};
                if (const Value* pbr = o.find("pbrMetallicRoughness");
                    pbr && pbr->isObject()) {
                    auto bc = ex.numArray(*pbr, "baseColorFactor", p);
                    if (bc.size() == 4)
                        mat.baseColorFactor = {bc[0], bc[1], bc[2], bc[3]};
                    else if (!bc.empty())
                        ex.issue("material.baseColorFactor.size", p, "needs 4 numbers");
                    mat.metallicFactor = ex.num(*pbr, "metallicFactor", p, 1.0);
                    mat.roughnessFactor = ex.num(*pbr, "roughnessFactor", p, 1.0);
                    if (const Value* tex = pbr->find("baseColorTexture");
                        tex && tex->isObject())
                        mat.baseColorTexture = ex.integer(*tex, "index", p, -1);
                }
            }
            doc.materials.push_back(std::move(mat));
        }
    if (const Value* v = ex.arrayField(root, "accessors", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Accessor a;
            std::string p = idxPath("accessors", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                a.bufferView = ex.integer(o, "bufferView", p, -1);
                a.byteOffset = static_cast<std::int64_t>(ex.num(o, "byteOffset", p, 0));
                a.componentType = ex.integer(o, "componentType", p, 0);
                a.count = static_cast<std::int64_t>(ex.num(o, "count", p, 0));
                a.type = ex.str(o, "type", p);
                a.normalized = ex.boolean(o, "normalized", p, false);
                a.minValues = ex.numArray(o, "min", p);
                a.maxValues = ex.numArray(o, "max", p);
                a.hasMinMax = !a.minValues.empty() && !a.maxValues.empty();
            }
            doc.accessors.push_back(std::move(a));
        }
    if (const Value* v = ex.arrayField(root, "bufferViews", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            BufferView bv;
            std::string p = idxPath("bufferViews", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                bv.buffer = ex.integer(o, "buffer", p, -1);
                bv.byteOffset = static_cast<std::int64_t>(ex.num(o, "byteOffset", p, 0));
                bv.byteLength = static_cast<std::int64_t>(ex.num(o, "byteLength", p, 0));
                bv.byteStride = ex.integer(o, "byteStride", p, 0);
                bv.target = ex.integer(o, "target", p, 0);
            }
            doc.bufferViews.push_back(bv);
        }
    if (const Value* v = ex.arrayField(root, "buffers", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Buffer b;
            std::string p = idxPath("buffers", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                b.byteLength = static_cast<std::int64_t>(ex.num(o, "byteLength", p, 0));
                b.uri = ex.str(o, "uri", p);
                b.isDataUri = b.uri.rfind("data:", 0) == 0;
            }
            doc.buffers.push_back(std::move(b));
        }
    if (const Value* v = ex.arrayField(root, "cameras", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Camera cam;
            std::string p = idxPath("cameras", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                cam.name = ex.str(o, "name", p);
                cam.type = ex.str(o, "type", p);
                if (const Value* pr = o.find("perspective"); pr && pr->isObject()) {
                    cam.yfov = ex.num(*pr, "yfov", p, 0);
                    cam.aspectRatio = ex.num(*pr, "aspectRatio", p, 0);
                    cam.znear = ex.num(*pr, "znear", p, 0);
                    cam.zfar = ex.num(*pr, "zfar", p, 0);
                }
                if (const Value* pr = o.find("orthographic"); pr && pr->isObject()) {
                    cam.xmag = ex.num(*pr, "xmag", p, 0);
                    cam.ymag = ex.num(*pr, "ymag", p, 0);
                    cam.znear = ex.num(*pr, "znear", p, 0);
                    cam.zfar = ex.num(*pr, "zfar", p, 0);
                }
            }
            doc.cameras.push_back(std::move(cam));
        }
    if (const Value* v = ex.arrayField(root, "skins", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Skin sk;
            std::string p = idxPath("skins", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                sk.name = ex.str(o, "name", p);
                sk.joints = ex.intArray(o, "joints", p);
                sk.inverseBindMatrices = ex.integer(o, "inverseBindMatrices", p, -1);
                sk.skeleton = ex.integer(o, "skeleton", p, -1);
            }
            doc.skins.push_back(std::move(sk));
        }
    if (const Value* v = ex.arrayField(root, "animations", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Animation an;
            std::string p = idxPath("animations", i);
            const Value& o = v->arr[i];
            if (o.isObject()) {
                an.name = ex.str(o, "name", p);
                if (const Value* ch = ex.arrayField(o, "channels", p)) {
                    an.channelCount = ch->arr.size();
                    for (const Value& c : ch->arr)
                        if (c.isObject())
                            if (const Value* t = c.find("target"); t && t->isObject())
                                an.channelTargetNodes.push_back(
                                    ex.integer(*t, "node", p, -1));
                }
                if (const Value* sa = ex.arrayField(o, "samplers", p)) {
                    an.samplerCount = sa->arr.size();
                    for (const Value& sm : sa->arr)
                        if (sm.isObject()) {
                            an.samplerInputs.push_back(ex.integer(sm, "input", p, -1));
                            an.samplerOutputs.push_back(ex.integer(sm, "output", p, -1));
                        }
                }
            }
            doc.animations.push_back(std::move(an));
        }
    if (const Value* v = ex.arrayField(root, "textures", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            Texture t;
            std::string p = idxPath("textures", i);
            if (v->arr[i].isObject()) {
                t.source = ex.integer(v->arr[i], "source", p, -1);
                t.sampler = ex.integer(v->arr[i], "sampler", p, -1);
            }
            doc.textures.push_back(t);
        }
    if (const Value* v = ex.arrayField(root, "images", ""))
        for (std::size_t i = 0; i < v->arr.size(); ++i) {
            ImageInfo im;
            std::string p = idxPath("images", i);
            if (v->arr[i].isObject()) {
                im.name = ex.str(v->arr[i], "name", p);
                im.uri = ex.str(v->arr[i], "uri", p);
                im.mimeType = ex.str(v->arr[i], "mimeType", p);
                im.bufferView = ex.integer(v->arr[i], "bufferView", p, -1);
            }
            doc.images.push_back(std::move(im));
        }
    if (const Value* v = ex.arrayField(root, "samplers", ""))
        doc.samplerCount = v->arr.size();
    return doc;
}
}  // namespace

ParseResult parse(std::string_view json, std::size_t maxBytes, int maxDepth) {
    ParseResult r;
    if (json.size() > maxBytes) {
        r.error = "input exceeds size cap";
        r.errorPos = maxBytes;
        return r;
    }
    JsonParser p{json, 0, maxDepth, "", 0};
    Value root;
    if (!p.parseValue(root, 0)) {
        r.error = p.error;
        r.errorPos = p.errorPos;
        return r;
    }
    p.skipWs();
    if (p.pos != json.size()) {
        r.error = "trailing data after document";
        r.errorPos = p.pos;
        return r;
    }
    if (!root.isObject()) {
        r.error = "glTF root must be a JSON object";
        r.errorPos = 0;
        return r;
    }
    r.document = extract(root);
    r.ok = true;
    r.report = r.document.validate();
    return r;
}

// ---------- document queries ----------
std::vector<int> Document::rootNodes() const {
    if (scene >= 0 && static_cast<std::size_t>(scene) < scenes.size())
        return scenes[static_cast<std::size_t>(scene)].nodes;
    if (!scenes.empty()) return scenes[0].nodes;
    std::vector<int> roots;
    for (std::size_t i = 0; i < nodes.size(); ++i)
        if (nodes[i].parent == -1) roots.push_back(static_cast<int>(i));
    return roots;
}
int Document::nodeDepth(int node) const {
    if (node < 0 || static_cast<std::size_t>(node) >= nodes.size()) return -1;
    int depth = 0;
    std::set<int> seen;
    int cur = node;
    while (nodes[static_cast<std::size_t>(cur)].parent != -1) {
        if (!seen.insert(cur).second) return -1;  // cycle
        cur = nodes[static_cast<std::size_t>(cur)].parent;
        if (cur < 0 || static_cast<std::size_t>(cur) >= nodes.size()) return -1;
        ++depth;
    }
    return depth;
}
int Document::maxDepth() const {
    int m = nodes.empty() ? -1 : 0;
    for (std::size_t i = 0; i < nodes.size(); ++i)
        m = std::max(m, nodeDepth(static_cast<int>(i)));
    return m;
}
std::size_t Document::subtreeNodeCount(int node) const {
    if (node < 0 || static_cast<std::size_t>(node) >= nodes.size()) return 0;
    std::size_t count = 0;
    std::vector<int> stack{node};
    std::set<int> seen;
    while (!stack.empty()) {
        int cur = stack.back();
        stack.pop_back();
        if (cur < 0 || static_cast<std::size_t>(cur) >= nodes.size()) continue;
        if (!seen.insert(cur).second) continue;
        ++count;
        for (int c : nodes[static_cast<std::size_t>(cur)].children) stack.push_back(c);
    }
    return count;
}
Mat4 Document::worldMatrix(int node) const {
    if (node < 0 || static_cast<std::size_t>(node) >= nodes.size())
        return Mat4::identity();
    std::vector<int> chain;
    std::set<int> seen;
    int cur = node;
    while (cur >= 0 && static_cast<std::size_t>(cur) < nodes.size()) {
        if (!seen.insert(cur).second) return Mat4::identity();  // cycle guard
        chain.push_back(cur);
        cur = nodes[static_cast<std::size_t>(cur)].parent;
    }
    Mat4 r = Mat4::identity();
    for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        r = multiply(r, nodes[static_cast<std::size_t>(*it)].localMatrix());
    return r;
}
BBox Document::meshBBox(int mesh) const {
    BBox box;
    if (mesh < 0 || static_cast<std::size_t>(mesh) >= meshes.size()) return box;
    for (const Primitive& prim : meshes[static_cast<std::size_t>(mesh)].primitives) {
        int pos = prim.attribute("POSITION");
        if (pos < 0 || static_cast<std::size_t>(pos) >= accessors.size()) continue;
        const Accessor& a = accessors[static_cast<std::size_t>(pos)];
        if (a.minValues.size() >= 3 && a.maxValues.size() >= 3) {
            box.expand(Vec3{a.minValues[0], a.minValues[1], a.minValues[2]});
            box.expand(Vec3{a.maxValues[0], a.maxValues[1], a.maxValues[2]});
        }
    }
    return box;
}
BBox Document::nodeWorldBBox(int node) const {
    BBox box;
    if (node < 0 || static_cast<std::size_t>(node) >= nodes.size()) return box;
    int mesh = nodes[static_cast<std::size_t>(node)].mesh;
    if (mesh < 0) return box;
    return meshBBox(mesh).transformed(worldMatrix(node));
}
BBox Document::sceneBBox() const {
    BBox box;
    std::vector<int> stack = rootNodes();
    std::set<int> seen;
    while (!stack.empty()) {
        int cur = stack.back();
        stack.pop_back();
        if (cur < 0 || static_cast<std::size_t>(cur) >= nodes.size()) continue;
        if (!seen.insert(cur).second) continue;
        box.expand(nodeWorldBBox(cur));
        for (int c : nodes[static_cast<std::size_t>(cur)].children) stack.push_back(c);
    }
    return box;
}
std::int64_t Document::primitiveVertexCount(const Primitive& p) const {
    int pos = p.attribute("POSITION");
    if (pos < 0 || static_cast<std::size_t>(pos) >= accessors.size()) return 0;
    return std::max<std::int64_t>(0, accessors[static_cast<std::size_t>(pos)].count);
}
std::int64_t Document::primitiveTriangleCount(const Primitive& p) const {
    std::int64_t n = 0;
    if (p.indices >= 0 && static_cast<std::size_t>(p.indices) < accessors.size())
        n = accessors[static_cast<std::size_t>(p.indices)].count;
    else
        n = primitiveVertexCount(p);
    if (n <= 0) return 0;
    switch (p.mode) {
        case 4: return n / 3;                       // TRIANGLES
        case 5: case 6: return n >= 3 ? n - 2 : 0;  // STRIP / FAN
        default: return 0;
    }
}
std::int64_t Document::meshVertexCount() const {
    std::int64_t total = 0;
    for (const Mesh& m : meshes)
        for (const Primitive& p : m.primitives) total += primitiveVertexCount(p);
    return total;
}
std::int64_t Document::meshTriangleCount() const {
    std::int64_t total = 0;
    for (const Mesh& m : meshes)
        for (const Primitive& p : m.primitives) total += primitiveTriangleCount(p);
    return total;
}
namespace {
std::int64_t sceneCount(const Document& d, bool triangles) {
    std::int64_t total = 0;
    std::vector<int> stack = d.rootNodes();
    std::set<int> seen;
    while (!stack.empty()) {
        int cur = stack.back();
        stack.pop_back();
        if (cur < 0 || static_cast<std::size_t>(cur) >= d.nodes.size()) continue;
        if (!seen.insert(cur).second) continue;
        const Node& n = d.nodes[static_cast<std::size_t>(cur)];
        if (n.mesh >= 0 && static_cast<std::size_t>(n.mesh) < d.meshes.size())
            for (const Primitive& p : d.meshes[static_cast<std::size_t>(n.mesh)].primitives)
                total += triangles ? d.primitiveTriangleCount(p)
                                   : d.primitiveVertexCount(p);
        for (int c : n.children) stack.push_back(c);
    }
    return total;
}
}  // namespace
std::int64_t Document::sceneVertexCount() const { return sceneCount(*this, false); }
std::int64_t Document::sceneTriangleCount() const { return sceneCount(*this, true); }

// ---------- validation ----------
std::size_t ValidationReport::count(Severity s) const {
    std::size_t n = 0;
    for (const Issue& i : issues)
        if (i.severity == s) ++n;
    return n;
}
bool ValidationReport::hasCode(const std::string& code) const {
    for (const Issue& i : issues)
        if (i.code == code) return true;
    return false;
}
std::string ValidationReport::toText() const {
    std::string out;
    char head[128];
    std::snprintf(head, sizeof head, "validation: %zu errors, %zu warnings, %zu info\n",
                  errors(), warnings(), infos());
    out += head;
    for (const Issue& i : issues) {
        out += i.severity == Severity::Error ? "ERROR " :
               i.severity == Severity::Warning ? "WARN  " : "INFO  ";
        out += i.path.empty() ? i.code : i.path + " (" + i.code + ")";
        out += ": " + i.message + "\n";
    }
    return out;
}

ValidationReport Document::validate() const {
    ValidationReport rep;
    rep.issues = parseIssues;
    auto add = [&](Severity sev, const std::string& code, const std::string& path,
                   const std::string& msg) {
        rep.issues.push_back({sev, code, path, msg});
    };
    auto inRange = [](int idx, std::size_t n) {
        return idx >= 0 && static_cast<std::size_t>(idx) < n;
    };

    if (asset.version.empty())
        add(Severity::Error, "asset.version.missing", "asset.version",
            "asset.version is required by glTF 2.0");
    else if (asset.version.rfind("2.", 0) != 0 && asset.version != "2")
        add(Severity::Warning, "asset.version.unsupported", "asset.version",
            "only glTF 2.x is understood, got " + asset.version);
    if (scene >= static_cast<int>(scenes.size()))
        add(Severity::Error, "scene.range", "scene", "default scene index out of range");
    if (scenes.empty())
        add(Severity::Info, "scene.none", "scenes", "no scenes; roots inferred from hierarchy");

    static const char* kKnownExt[] = {
        "KHR_materials_unlit", "KHR_materials_emissive_strength",
        "KHR_texture_transform", "KHR_mesh_quantization",
        "KHR_draco_mesh_compression", "EXT_meshopt_compression",
        "KHR_lights_punctual", "KHR_materials_specular"};
    for (const std::string& e : extensionsRequired) {
        bool known = false;
        for (const char* k : kKnownExt) known = known || e == k;
        if (!known)
            add(Severity::Warning, "extensions.required.unknown", "extensionsRequired",
                "required extension not understood: " + e);
        if (std::find(extensionsUsed.begin(), extensionsUsed.end(), e) ==
            extensionsUsed.end())
            add(Severity::Error, "extensions.required.notUsed", "extensionsRequired",
                "required extension missing from extensionsUsed: " + e);
    }

    // Scenes + hierarchy structure.
    std::vector<int> childClaims(nodes.size(), 0);
    std::set<int> sceneRoots;
    for (std::size_t i = 0; i < scenes.size(); ++i)
        for (int r : scenes[i].nodes) {
            if (!inRange(r, nodes.size()))
                add(Severity::Error, "scene.node.range", idxPath("scenes", i),
                    "root node index out of range");
            else if (!sceneRoots.insert(r).second)
                add(Severity::Warning, "scene.node.duplicate", idxPath("scenes", i),
                    "node listed as scene root more than once");
        }
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const Node& n = nodes[i];
        std::string p = idxPath("nodes", i);
        if (n.mesh != -1 && !inRange(n.mesh, meshes.size()))
            add(Severity::Error, "node.mesh.range", p + ".mesh", "mesh index out of range");
        if (n.camera != -1 && !inRange(n.camera, cameras.size()))
            add(Severity::Error, "node.camera.range", p + ".camera", "camera index out of range");
        if (n.skin != -1 && !inRange(n.skin, skins.size()))
            add(Severity::Error, "node.skin.range", p + ".skin", "skin index out of range");
        if (n.hasMatrix && n.hasTRS)
            add(Severity::Error, "node.transform.both", p,
                "matrix and TRS are mutually exclusive in glTF");
        double qn = n.rotation.norm();
        if (!n.hasMatrix && std::abs(qn - 1.0) > 1e-3)
            add(Severity::Warning, "node.rotation.notNormalized", p + ".rotation",
                "rotation quaternion is not unit length");
        if (n.scale.x == 0.0 || n.scale.y == 0.0 || n.scale.z == 0.0)
            add(Severity::Warning, "node.scale.zero", p + ".scale",
                "zero scale collapses geometry");
        if (n.scale.x < 0.0 || n.scale.y < 0.0 || n.scale.z < 0.0)
            add(Severity::Info, "node.scale.negative", p + ".scale",
                "negative scale mirrors geometry (winding flips)");
        std::set<int> seenChildren;
        for (int c : n.children) {
            if (!inRange(c, nodes.size())) {
                add(Severity::Error, "node.child.range", p + ".children",
                    "child node index out of range");
                continue;
            }
            if (c == static_cast<int>(i))
                add(Severity::Error, "node.child.self", p + ".children",
                    "node is its own child");
            if (!seenChildren.insert(c).second)
                add(Severity::Warning, "node.child.duplicate", p + ".children",
                    "child listed twice");
            childClaims[static_cast<std::size_t>(c)]++;
        }
        if (nodeDepth(static_cast<int>(i)) == -1)
            add(Severity::Error, "node.hierarchy.cycle", p,
                "node hierarchy contains a cycle");
    }
    for (std::size_t i = 0; i < nodes.size(); ++i)
        if (childClaims[i] > 1)
            add(Severity::Error, "node.parent.multiple", idxPath("nodes", i),
                "node has more than one parent (glTF is a forest)");

    // Meshes / primitives.
    std::set<int> usedMeshes, usedMaterials, usedAccessors;
    for (const Node& n : nodes)
        if (inRange(n.mesh, meshes.size())) usedMeshes.insert(n.mesh);
    for (std::size_t i = 0; i < meshes.size(); ++i) {
        const Mesh& m = meshes[i];
        std::string p = idxPath("meshes", i);
        if (m.primitives.empty())
            add(Severity::Warning, "mesh.primitives.empty", p, "mesh has no primitives");
        for (std::size_t j = 0; j < m.primitives.size(); ++j) {
            const Primitive& prim = m.primitives[j];
            std::string pp = p + ".primitives[" + std::to_string(j) + "]";
            if (prim.mode < 0 || prim.mode > 6)
                add(Severity::Error, "primitive.mode.range", pp + ".mode",
                    "mode must be 0..6");
            if (prim.attribute("POSITION") == -1)
                add(Severity::Warning, "primitive.position.missing", pp,
                    "no POSITION attribute; bounding box unavailable");
            for (const auto& [semantic, acc] : prim.attributes) {
                if (!inRange(acc, accessors.size()))
                    add(Severity::Error, "primitive.attribute.range",
                        pp + ".attributes." + semantic, "accessor index out of range");
                else
                    usedAccessors.insert(acc);
            }
            if (prim.indices != -1) {
                if (!inRange(prim.indices, accessors.size()))
                    add(Severity::Error, "primitive.indices.range", pp + ".indices",
                        "indices accessor out of range");
                else {
                    usedAccessors.insert(prim.indices);
                    int ct = accessors[static_cast<std::size_t>(prim.indices)].componentType;
                    if (ct != 5121 && ct != 5123 && ct != 5125)
                        add(Severity::Error, "primitive.indices.type", pp + ".indices",
                            "indices must be UNSIGNED_BYTE/SHORT/INT");
                }
            }
            if (prim.material != -1) {
                if (!inRange(prim.material, materials.size()))
                    add(Severity::Error, "primitive.material.range", pp + ".material",
                        "material index out of range");
                else
                    usedMaterials.insert(prim.material);
            }
        }
    }

    // Materials.
    for (std::size_t i = 0; i < materials.size(); ++i) {
        const Material& m = materials[i];
        std::string p = idxPath("materials", i);
        auto factor = [&](double v, const char* what) {
            if (v < 0.0 || v > 1.0)
                add(Severity::Warning, "material.factor.range", p,
                    std::string(what) + " outside [0,1]");
        };
        for (double c : m.baseColorFactor) factor(c, "baseColorFactor");
        factor(m.metallicFactor, "metallicFactor");
        factor(m.roughnessFactor, "roughnessFactor");
        if (m.alphaMode != "OPAQUE" && m.alphaMode != "MASK" && m.alphaMode != "BLEND")
            add(Severity::Error, "material.alphaMode.invalid", p + ".alphaMode",
                "alphaMode must be OPAQUE, MASK or BLEND");
        if (m.baseColorTexture != -1 && !inRange(m.baseColorTexture, textures.size()))
            add(Severity::Error, "material.texture.range", p,
                "baseColorTexture index out of range");
    }

    // Accessors / bufferViews / buffers.
    for (std::size_t i = 0; i < accessors.size(); ++i) {
        const Accessor& a = accessors[i];
        std::string p = idxPath("accessors", i);
        if (componentTypeBytes(a.componentType) == 0)
            add(Severity::Error, "accessor.componentType.invalid", p + ".componentType",
                "unknown componentType");
        int comps = typeComponentCount(a.type);
        if (comps == 0)
            add(Severity::Error, "accessor.type.invalid", p + ".type",
                "type must be SCALAR/VEC2/VEC3/VEC4/MAT2/MAT3/MAT4");
        if (a.count <= 0)
            add(Severity::Warning, "accessor.count.empty", p + ".count",
                "accessor count is zero");
        if (a.bufferView != -1 && !inRange(a.bufferView, bufferViews.size()))
            add(Severity::Error, "accessor.bufferView.range", p + ".bufferView",
                "bufferView index out of range");
        if (a.hasMinMax && comps > 0) {
            if (static_cast<int>(a.minValues.size()) != comps ||
                static_cast<int>(a.maxValues.size()) != comps)
                add(Severity::Error, "accessor.minmax.size", p,
                    "min/max length must match component count");
            else
                for (int k = 0; k < comps; ++k)
                    if (a.minValues[static_cast<std::size_t>(k)] >
                        a.maxValues[static_cast<std::size_t>(k)]) {
                        add(Severity::Error, "accessor.minmax.inverted", p,
                            "min exceeds max");
                        break;
                    }
        }
        int elemBytes = componentTypeBytes(a.componentType);
        if (elemBytes > 0 && a.byteOffset % elemBytes != 0)
            add(Severity::Warning, "accessor.byteOffset.alignment", p + ".byteOffset",
                "byteOffset not aligned to component size");
        // Packed footprint must fit its bufferView (stride-aware lower bound).
        if (inRange(a.bufferView, bufferViews.size()) && comps > 0 && elemBytes > 0 &&
            a.count > 0) {
            const BufferView& bv = bufferViews[static_cast<std::size_t>(a.bufferView)];
            std::int64_t elem = static_cast<std::int64_t>(elemBytes) * comps;
            std::int64_t stride = bv.byteStride > 0 ? bv.byteStride : elem;
            std::int64_t need = a.byteOffset + stride * (a.count - 1) + elem;
            if (need > bv.byteLength)
                add(Severity::Error, "accessor.overflow.bufferView", p,
                    "accessor data overruns its bufferView");
        }
    }
    for (const Mesh& m : meshes)
        for (const Primitive& prim : m.primitives) {
            int pos = prim.attribute("POSITION");
            if (inRange(pos, accessors.size()) &&
                !accessors[static_cast<std::size_t>(pos)].hasMinMax)
                add(Severity::Warning, "accessor.position.minmax.missing",
                    idxPath("accessors", static_cast<std::size_t>(pos)),
                    "POSITION accessor should carry min/max (spec-required)");
        }
    for (std::size_t i = 0; i < bufferViews.size(); ++i) {
        const BufferView& bv = bufferViews[i];
        std::string p = idxPath("bufferViews", i);
        if (!inRange(bv.buffer, buffers.size())) {
            add(Severity::Error, "bufferView.buffer.range", p + ".buffer",
                "buffer index out of range");
            continue;
        }
        if (bv.byteLength <= 0)
            add(Severity::Warning, "bufferView.byteLength.empty", p + ".byteLength",
                "bufferView length is zero");
        if (bv.byteOffset < 0 ||
            bv.byteOffset + bv.byteLength >
                buffers[static_cast<std::size_t>(bv.buffer)].byteLength)
            add(Severity::Error, "bufferView.overflow.buffer", p,
                "bufferView overruns its buffer");
        if (bv.byteStride != 0 && (bv.byteStride < 4 || bv.byteStride > 252 ||
                                   bv.byteStride % 4 != 0))
            add(Severity::Warning, "bufferView.byteStride.invalid", p + ".byteStride",
                "byteStride must be a multiple of 4 in [4,252]");
    }
    for (std::size_t i = 0; i < buffers.size(); ++i) {
        const Buffer& b = buffers[i];
        std::string p = idxPath("buffers", i);
        if (b.byteLength <= 0)
            add(Severity::Warning, "buffer.byteLength.empty", p + ".byteLength",
                "buffer length is zero");
        if (b.uri.empty())
            add(Severity::Info, "buffer.embedded", p,
                "no uri: GLB-embedded buffer (inventoried, not loaded)");
        else if (b.isDataUri)
            add(Severity::Info, "buffer.dataUri", p,
                "data: URI buffer (inventoried, not decoded)");
    }

    // Cameras / skins / animations / textures.
    for (std::size_t i = 0; i < cameras.size(); ++i) {
        const Camera& c = cameras[i];
        std::string p = idxPath("cameras", i);
        if (c.type != "perspective" && c.type != "orthographic")
            add(Severity::Error, "camera.type.invalid", p + ".type",
                "camera type must be perspective or orthographic");
        if (c.znear <= 0.0)
            add(Severity::Warning, "camera.znear.invalid", p, "znear must be > 0");
        if (c.type == "perspective" && (c.yfov <= 0.0 || c.yfov >= 3.14159265358979))
            add(Severity::Warning, "camera.yfov.invalid", p, "yfov must be in (0, pi)");
        if (c.zfar > 0.0 && c.zfar <= c.znear)
            add(Severity::Warning, "camera.zfar.invalid", p, "zfar must exceed znear");
    }
    for (std::size_t i = 0; i < skins.size(); ++i) {
        const Skin& sk = skins[i];
        std::string p = idxPath("skins", i);
        for (int j : sk.joints)
            if (!inRange(j, nodes.size()))
                add(Severity::Error, "skin.joint.range", p + ".joints",
                    "joint node index out of range");
        if (sk.inverseBindMatrices != -1 &&
            !inRange(sk.inverseBindMatrices, accessors.size()))
            add(Severity::Error, "skin.ibm.range", p + ".inverseBindMatrices",
                "accessor index out of range");
    }
    for (std::size_t i = 0; i < animations.size(); ++i) {
        const Animation& an = animations[i];
        std::string p = idxPath("animations", i);
        for (int t : an.channelTargetNodes)
            if (t != -1 && !inRange(t, nodes.size()))
                add(Severity::Error, "animation.target.range", p + ".channels",
                    "channel target node out of range");
        for (int a : an.samplerInputs)
            if (!inRange(a, accessors.size()))
                add(Severity::Error, "animation.sampler.range", p + ".samplers",
                    "sampler input accessor out of range");
        for (int a : an.samplerOutputs)
            if (!inRange(a, accessors.size()))
                add(Severity::Error, "animation.sampler.range", p + ".samplers",
                    "sampler output accessor out of range");
    }
    for (std::size_t i = 0; i < textures.size(); ++i) {
        const Texture& t = textures[i];
        std::string p = idxPath("textures", i);
        if (t.source != -1 && !inRange(t.source, images.size()))
            add(Severity::Error, "texture.source.range", p + ".source",
                "image index out of range");
        if (t.sampler != -1 &&
            static_cast<std::size_t>(t.sampler) >= samplerCount)
            add(Severity::Error, "texture.sampler.range", p + ".sampler",
                "sampler index out of range");
    }
    for (std::size_t i = 0; i < images.size(); ++i)
        if (images[i].bufferView != -1 &&
            !inRange(images[i].bufferView, bufferViews.size()))
            add(Severity::Error, "image.bufferView.range", idxPath("images", i),
                "bufferView index out of range");

    // Unused inventory (info only).
    if (usedMeshes.size() < meshes.size())
        add(Severity::Info, "unused.meshes", "meshes",
            std::to_string(meshes.size() - usedMeshes.size()) +
                " mesh(es) not referenced by any node");
    if (usedMaterials.size() < materials.size())
        add(Severity::Info, "unused.materials", "materials",
            std::to_string(materials.size() - usedMaterials.size()) +
                " material(s) not referenced by any primitive");
    return rep;
}

std::string Document::summaryText() const {
    BBox box = sceneBBox();
    ConversionPlan plan = makeConversionPlan(Unit::Meters, Unit::Meters);
    BBox stage = plan.convertBBox(box);
    char buf[1024];
    if (box.valid)
        std::snprintf(
            buf, sizeof buf,
            "glTF %s%s: %zu scenes, %zu nodes (depth %d), %zu meshes, "
            "%zu materials, %zu accessors, %zu cameras, %zu animations\n"
            "scene instances: %lld vertices, %lld triangles "
            "(mesh definitions: %lld / %lld)\n"
            "bbox glTF m: [%.3f %.3f %.3f]..[%.3f %.3f %.3f] size %.3f x %.3f x %.3f\n"
            "bbox stage m: [%.3f %.3f %.3f]..[%.3f %.3f %.3f] (Z up)\n",
            asset.version.empty() ? "?" : asset.version.c_str(),
            asset.generator.empty() ? "" : (" by " + asset.generator).c_str(),
            scenes.size(), nodes.size(), maxDepth(), meshes.size(),
            materials.size(), accessors.size(), cameras.size(), animations.size(),
            static_cast<long long>(sceneVertexCount()),
            static_cast<long long>(sceneTriangleCount()),
            static_cast<long long>(meshVertexCount()),
            static_cast<long long>(meshTriangleCount()),
            box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z,
            box.size().x, box.size().y, box.size().z,
            stage.min.x, stage.min.y, stage.min.z,
            stage.max.x, stage.max.y, stage.max.z);
    else
        std::snprintf(buf, sizeof buf,
                      "glTF %s: %zu scenes, %zu nodes, %zu meshes, %zu materials; "
                      "no bounding box (no POSITION min/max)\n",
                      asset.version.empty() ? "?" : asset.version.c_str(),
                      scenes.size(), nodes.size(), meshes.size(), materials.size());
    return buf;
}

// ---------- summary encode/decode ----------
bool Summary::operator==(const Summary& o) const {
    auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    return nodes == o.nodes && meshes == o.meshes && materials == o.materials &&
           accessors == o.accessors && scenes == o.scenes &&
           triangles == o.triangles && vertices == o.vertices &&
           errors == o.errors && warnings == o.warnings &&
           bboxValid == o.bboxValid &&
           (!bboxValid || (near(bboxMin.x, o.bboxMin.x) && near(bboxMin.y, o.bboxMin.y) &&
                           near(bboxMin.z, o.bboxMin.z) && near(bboxMax.x, o.bboxMax.x) &&
                           near(bboxMax.y, o.bboxMax.y) && near(bboxMax.z, o.bboxMax.z)));
}
Summary summarize(const Document& doc, const ValidationReport& report) {
    Summary s;
    s.nodes = static_cast<std::int64_t>(doc.nodes.size());
    s.meshes = static_cast<std::int64_t>(doc.meshes.size());
    s.materials = static_cast<std::int64_t>(doc.materials.size());
    s.accessors = static_cast<std::int64_t>(doc.accessors.size());
    s.scenes = static_cast<std::int64_t>(doc.scenes.size());
    s.triangles = doc.sceneTriangleCount();
    s.vertices = doc.sceneVertexCount();
    s.errors = static_cast<std::int64_t>(report.errors());
    s.warnings = static_cast<std::int64_t>(report.warnings());
    BBox box = doc.sceneBBox();
    s.bboxValid = box.valid;
    s.bboxMin = box.min;
    s.bboxMax = box.max;
    return s;
}
std::string encodeSummary(const Summary& s) {
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "gltfimp-summary/1\n"
                  "nodes=%lld\nmeshes=%lld\nmaterials=%lld\naccessors=%lld\n"
                  "scenes=%lld\ntriangles=%lld\nvertices=%lld\n"
                  "errors=%lld\nwarnings=%lld\nbbox_valid=%d\n"
                  "bbox_min=%.6g,%.6g,%.6g\nbbox_max=%.6g,%.6g,%.6g\n",
                  static_cast<long long>(s.nodes), static_cast<long long>(s.meshes),
                  static_cast<long long>(s.materials),
                  static_cast<long long>(s.accessors),
                  static_cast<long long>(s.scenes),
                  static_cast<long long>(s.triangles),
                  static_cast<long long>(s.vertices),
                  static_cast<long long>(s.errors),
                  static_cast<long long>(s.warnings), s.bboxValid ? 1 : 0,
                  s.bboxMin.x, s.bboxMin.y, s.bboxMin.z,
                  s.bboxMax.x, s.bboxMax.y, s.bboxMax.z);
    return buf;
}
bool decodeSummary(std::string_view text, Summary& out, std::string* error) {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    Summary s;
    bool magic = false;
    std::set<std::string> seen;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t nl = text.find('\n', pos);
        std::string_view line =
            text.substr(pos, nl == std::string_view::npos ? std::string_view::npos
                                                          : nl - pos);
        pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        if (line.empty()) continue;
        if (!magic) {
            if (line != "gltfimp-summary/1") return fail("bad magic header");
            magic = true;
            continue;
        }
        std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) return fail("expected key=value line");
        std::string key(line.substr(0, eq));
        std::string val(line.substr(eq + 1));
        if (!seen.insert(key).second) return fail("duplicate key: " + key);
        auto toInt = [&](std::int64_t& dst) {
            char* end = nullptr;
            long long v = std::strtoll(val.c_str(), &end, 10);
            if (!end || *end != '\0') return false;
            dst = v;
            return true;
        };
        auto toVec = [&](Vec3& dst) {
            double a = 0, b = 0, c = 0;
            int used = 0;
            if (std::sscanf(val.c_str(), "%lf,%lf,%lf%n", &a, &b, &c, &used) != 3 ||
                used != static_cast<int>(val.size()))
                return false;
            dst = {a, b, c};
            return true;
        };
        bool ok = true;
        if (key == "nodes") ok = toInt(s.nodes);
        else if (key == "meshes") ok = toInt(s.meshes);
        else if (key == "materials") ok = toInt(s.materials);
        else if (key == "accessors") ok = toInt(s.accessors);
        else if (key == "scenes") ok = toInt(s.scenes);
        else if (key == "triangles") ok = toInt(s.triangles);
        else if (key == "vertices") ok = toInt(s.vertices);
        else if (key == "errors") ok = toInt(s.errors);
        else if (key == "warnings") ok = toInt(s.warnings);
        else if (key == "bbox_valid") {
            std::int64_t v = 0;
            ok = toInt(v) && (v == 0 || v == 1);
            s.bboxValid = v == 1;
        } else if (key == "bbox_min") ok = toVec(s.bboxMin);
        else if (key == "bbox_max") ok = toVec(s.bboxMax);
        else return fail("unknown key: " + key);
        if (!ok) return fail("bad value for key: " + key);
    }
    if (!magic) return fail("empty summary");
    for (const char* req : {"nodes", "meshes", "materials", "accessors", "scenes",
                            "triangles", "vertices", "errors", "warnings",
                            "bbox_valid", "bbox_min", "bbox_max"})
        if (!seen.count(req)) return fail(std::string("missing key: ") + req);
    if (s.nodes < 0 || s.meshes < 0 || s.triangles < 0 || s.vertices < 0)
        return fail("negative count");
    out = s;
    return true;
}

// ---------- demo venue ----------
std::string demoDocumentJson() {
    // Original synthetic venue: stage deck, two truss towers, back wall,
    // FOH camera. Box geometry described by POSITION min/max + counts only;
    // the external buffer is inventoried, never loaded.
    return R"JSON({
  "asset": {"version": "2.0", "generator": "LUMEN gltfimp demo (synthetic)"},
  "scene": 0,
  "scenes": [{"name": "Demo Venue", "nodes": [0]}],
  "nodes": [
    {"name": "Venue", "children": [1, 2, 3, 4, 5]},
    {"name": "StageDeck", "mesh": 0, "translation": [0, 0, 0]},
    {"name": "TrussLeft", "mesh": 1, "translation": [-6.5, 1, 0]},
    {"name": "TrussRight", "mesh": 1, "translation": [6.5, 1, 0]},
    {"name": "BackWall", "mesh": 2, "translation": [0, 1, -4.2]},
    {"name": "FOHCamera", "camera": 0, "translation": [0, 3, 14]}
  ],
  "meshes": [
    {"name": "DeckBox", "primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1},
      "indices": 2, "material": 0, "mode": 4}]},
    {"name": "TrussBox", "primitives": [{"attributes": {"POSITION": 3},
      "indices": 4, "material": 1, "mode": 4}]},
    {"name": "WallBox", "primitives": [{"attributes": {"POSITION": 5},
      "indices": 6, "material": 2, "mode": 4}]}
  ],
  "materials": [
    {"name": "DeckMatte", "pbrMetallicRoughness": {
      "baseColorFactor": [0.08, 0.08, 0.1, 1], "metallicFactor": 0,
      "roughnessFactor": 0.9, "baseColorTexture": {"index": 0}}},
    {"name": "TrussAlu", "pbrMetallicRoughness": {
      "baseColorFactor": [0.7, 0.72, 0.75, 1], "metallicFactor": 0.9,
      "roughnessFactor": 0.35}},
    {"name": "WallScenic", "doubleSided": true, "emissiveFactor": [0.02, 0, 0.05],
     "pbrMetallicRoughness": {"baseColorFactor": [0.15, 0.1, 0.3, 1],
      "metallicFactor": 0, "roughnessFactor": 0.8}}
  ],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 24, "type": "VEC3",
     "min": [-6, 0, -4], "max": [6, 1, 4]},
    {"bufferView": 1, "componentType": 5126, "count": 24, "type": "VEC3",
     "min": [-1, -1, -1], "max": [1, 1, 1]},
    {"bufferView": 2, "componentType": 5123, "count": 36, "type": "SCALAR"},
    {"bufferView": 3, "componentType": 5126, "count": 24, "type": "VEC3",
     "min": [-0.25, 0, -0.25], "max": [0.25, 6, 0.25]},
    {"bufferView": 4, "componentType": 5123, "count": 36, "type": "SCALAR"},
    {"bufferView": 5, "componentType": 5126, "count": 24, "type": "VEC3",
     "min": [-6, 0, -0.1], "max": [6, 5, 0.1]},
    {"bufferView": 6, "componentType": 5123, "count": 36, "type": "SCALAR"}
  ],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 288, "target": 34962},
    {"buffer": 0, "byteOffset": 288, "byteLength": 288, "target": 34962},
    {"buffer": 0, "byteOffset": 576, "byteLength": 72, "target": 34963},
    {"buffer": 0, "byteOffset": 648, "byteLength": 288, "target": 34962},
    {"buffer": 0, "byteOffset": 936, "byteLength": 72, "target": 34963},
    {"buffer": 0, "byteOffset": 1008, "byteLength": 288, "target": 34962},
    {"buffer": 0, "byteOffset": 1296, "byteLength": 72, "target": 34963}
  ],
  "buffers": [{"uri": "demo-venue.bin", "byteLength": 1368}],
  "cameras": [{"name": "FOH", "type": "perspective",
    "perspective": {"yfov": 0.7, "aspectRatio": 1.78, "znear": 0.1, "zfar": 100}}],
  "textures": [{"source": 0, "sampler": 0}],
  "images": [{"name": "deck-albedo", "uri": "deck.png", "mimeType": "image/png"}],
  "samplers": [{"magFilter": 9729, "minFilter": 9987}],
  "animations": [{"name": "TrussRaise",
    "channels": [{"sampler": 0, "target": {"node": 2, "path": "translation"}}],
    "samplers": [{"input": 2, "output": 0, "interpolation": "LINEAR"}]}],
  "extensionsUsed": ["KHR_materials_emissive_strength"]
})JSON";
}
ParseResult parseDemo() { return parse(demoDocumentJson()); }

}  // namespace lumen::gltfimp
