// LUMEN color4 — swatch library. See library.hpp.
#include "lumen/color4/library.hpp"

#include "lumen/color/temperature.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

namespace lumen::color4 {
namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}
std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case ',': out += "\\,"; break;
            default: out += c;
        }
    }
    return out;
}
std::string unescapeField(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char n = s[++i];
            out += n == 't' ? '\t' : n == 'n' ? '\n' : n == 'r' ? '\r' : n;
        } else out += s[i];
    }
    return out;
}
std::vector<std::string> splitEscaped(const std::string& s, char delim) {
    std::vector<std::string> out;
    std::string cur;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) { cur += s[i]; cur += s[++i]; }
        else if (s[i] == delim) { out.push_back(cur); cur.clear(); }
        else cur += s[i];
    }
    out.push_back(cur);
    return out;
}
std::string cssIdent(std::string s) {
    s = lower(s);
    std::string out;
    for (char c : s) out += std::isalnum(static_cast<unsigned char>(c)) ? c : '-';
    while (!out.empty() && out.front() == '-') out.erase(out.begin());
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "color" : out;
}
} // namespace

bool Swatch::hasTag(const std::string& tag) const {
    const std::string t = lower(trim(tag));
    for (const std::string& x : tags) if (lower(x) == t) return true;
    return false;
}

std::vector<std::string> validateSwatch(const Swatch& s) {
    std::vector<std::string> issues;
    if (trim(s.name).empty()) issues.push_back("name is empty");
    if (!std::isfinite(s.color.r) || !std::isfinite(s.color.g) || !std::isfinite(s.color.b))
        issues.push_back("color is not finite");
    if (s.kelvin != 0 && !color::kelvinInRange(s.kelvin))
        issues.push_back("kelvin outside 1000..25000");
    std::set<std::string> seen;
    for (const std::string& t : s.tags) {
        if (trim(t).empty()) issues.push_back("empty tag");
        else if (!seen.insert(lower(trim(t))).second) issues.push_back("duplicate tag: " + t);
    }
    if (s.useCount < 0) issues.push_back("negative use count");
    return issues;
}

void SwatchLibrary::pushUndo() {
    undo_.push_back(swatches_);
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}
Swatch* SwatchLibrary::findMut(std::uint64_t id) {
    for (Swatch& s : swatches_) if (s.id == id) return &s;
    return nullptr;
}
bool SwatchLibrary::nameTaken(const std::string& name, const std::string& folder,
                              std::uint64_t exceptId) const {
    for (const Swatch& s : swatches_)
        if (s.id != exceptId && lower(s.name) == lower(trim(name)) &&
            lower(s.folder) == lower(trim(folder)))
            return true;
    return false;
}

std::uint64_t SwatchLibrary::add(Swatch swatch) {
    swatch.name = trim(swatch.name);
    swatch.folder = trim(swatch.folder);
    swatch.color = swatch.color.clamped();
    if (!validateSwatch(swatch).empty()) return 0;
    if (nameTaken(swatch.name, swatch.folder)) return 0;
    pushUndo();
    swatch.id = nextId_++;
    swatches_.push_back(swatch);
    return swatch.id;
}
bool SwatchLibrary::remove(std::uint64_t id) {
    const auto it = std::find_if(swatches_.begin(), swatches_.end(),
                                 [&](const Swatch& s) { return s.id == id; });
    if (it == swatches_.end()) return false;
    pushUndo();
    swatches_.erase(it);
    return true;
}
bool SwatchLibrary::rename(std::uint64_t id, const std::string& newName) {
    Swatch* s = findMut(id);
    if (!s || trim(newName).empty() || nameTaken(newName, s->folder, id)) return false;
    pushUndo();
    s->name = trim(newName);
    return true;
}
bool SwatchLibrary::setColor(std::uint64_t id, const Srgb& color, double kelvin) {
    Swatch* s = findMut(id);
    if (!s || !std::isfinite(color.r + color.g + color.b)) return false;
    if (kelvin != 0 && !color::kelvinInRange(kelvin)) return false;
    pushUndo();
    s->color = color.clamped();
    s->kelvin = kelvin;
    return true;
}
bool SwatchLibrary::setFolder(std::uint64_t id, const std::string& folder) {
    Swatch* s = findMut(id);
    if (!s || nameTaken(s->name, folder, id)) return false;
    pushUndo();
    s->folder = trim(folder);
    return true;
}
bool SwatchLibrary::setFavorite(std::uint64_t id, bool favorite) {
    Swatch* s = findMut(id);
    if (!s) return false;
    pushUndo();
    s->favorite = favorite;
    return true;
}
bool SwatchLibrary::addTag(std::uint64_t id, const std::string& tag) {
    Swatch* s = findMut(id);
    if (!s || trim(tag).empty() || s->hasTag(tag)) return false;
    pushUndo();
    s->tags.push_back(trim(tag));
    return true;
}
bool SwatchLibrary::removeTag(std::uint64_t id, const std::string& tag) {
    Swatch* s = findMut(id);
    if (!s || !s->hasTag(tag)) return false;
    pushUndo();
    const std::string t = lower(trim(tag));
    s->tags.erase(std::remove_if(s->tags.begin(), s->tags.end(),
                                 [&](const std::string& x) { return lower(x) == t; }),
                  s->tags.end());
    return true;
}
bool SwatchLibrary::recordUse(std::uint64_t id) {
    Swatch* s = findMut(id);
    if (!s) return false;
    ++s->useCount;
    return true;
}
std::uint64_t SwatchLibrary::duplicate(std::uint64_t id) {
    const Swatch* s = get(id);
    if (!s) return 0;
    Swatch copy = *s;
    copy.useCount = 0;
    std::string base = s->name + " copy";
    copy.name = base;
    for (int n = 2; nameTaken(copy.name, copy.folder); ++n)
        copy.name = base + " " + std::to_string(n);
    return add(copy);
}
const Swatch* SwatchLibrary::get(std::uint64_t id) const {
    for (const Swatch& s : swatches_) if (s.id == id) return &s;
    return nullptr;
}
std::optional<Swatch> SwatchLibrary::findByName(const std::string& name,
                                                const std::string& folder) const {
    for (const Swatch& s : swatches_)
        if (lower(s.name) == lower(trim(name)) && lower(s.folder) == lower(trim(folder)))
            return s;
    return std::nullopt;
}
void SwatchLibrary::clear() {
    if (swatches_.empty()) return;
    pushUndo();
    swatches_.clear();
}
std::vector<Swatch> SwatchLibrary::search(const std::string& query) const {
    const std::string q = lower(trim(query));
    std::vector<Swatch> out;
    for (const Swatch& s : swatches_) {
        if (q.empty()) { out.push_back(s); continue; }
        std::string hay = lower(s.name + " " + s.folder + " " + s.note);
        for (const std::string& t : s.tags) hay += " " + lower(t);
        if (hay.find(q) != std::string::npos) out.push_back(s);
    }
    return out;
}
std::vector<Swatch> SwatchLibrary::filter(const std::string& folder, const std::string& tag,
                                          bool favoritesOnly) const {
    std::vector<Swatch> out;
    for (const Swatch& s : swatches_) {
        if (!folder.empty() && lower(s.folder) != lower(trim(folder))) continue;
        if (!tag.empty() && !s.hasTag(tag)) continue;
        if (favoritesOnly && !s.favorite) continue;
        out.push_back(s);
    }
    return out;
}
std::vector<std::string> SwatchLibrary::folders() const {
    std::set<std::string> set;
    for (const Swatch& s : swatches_) if (!s.folder.empty()) set.insert(s.folder);
    return {set.begin(), set.end()};
}
std::vector<std::string> SwatchLibrary::tags() const {
    std::set<std::string> set;
    for (const Swatch& s : swatches_) for (const std::string& t : s.tags) set.insert(t);
    return {set.begin(), set.end()};
}
std::vector<Swatch> SwatchLibrary::sorted(std::vector<Swatch> in, SwatchSort key) {
    auto byName = [](const Swatch& a, const Swatch& b) { return lower(a.name) < lower(b.name); };
    switch (key) {
        case SwatchSort::Insertion: break;
        case SwatchSort::Name: std::stable_sort(in.begin(), in.end(), byName); break;
        case SwatchSort::FolderThenName:
            std::stable_sort(in.begin(), in.end(), [&](const Swatch& a, const Swatch& b) {
                return lower(a.folder) != lower(b.folder) ? lower(a.folder) < lower(b.folder)
                                                           : byName(a, b);
            });
            break;
        case SwatchSort::Hue:
            std::stable_sort(in.begin(), in.end(), [](const Swatch& a, const Swatch& b) {
                const auto ha = color::srgbToHsv(a.color), hb = color::srgbToHsv(b.color);
                // Greys (s~0) last, then hue, then value descending.
                const bool ga = ha.s < 0.02, gb = hb.s < 0.02;
                if (ga != gb) return gb;
                if (std::abs(ha.hDeg - hb.hDeg) > 1e-9) return ha.hDeg < hb.hDeg;
                return ha.v > hb.v;
            });
            break;
        case SwatchSort::Lightness:
            std::stable_sort(in.begin(), in.end(), [](const Swatch& a, const Swatch& b) {
                return color::srgbToLab(a.color).l > color::srgbToLab(b.color).l;
            });
            break;
        case SwatchSort::MostUsed:
            std::stable_sort(in.begin(), in.end(), [&](const Swatch& a, const Swatch& b) {
                return a.useCount != b.useCount ? a.useCount > b.useCount : byName(a, b);
            });
            break;
        case SwatchSort::FavoriteFirst:
            std::stable_sort(in.begin(), in.end(), [&](const Swatch& a, const Swatch& b) {
                return a.favorite != b.favorite ? a.favorite : byName(a, b);
            });
            break;
    }
    return in;
}
LibraryStats SwatchLibrary::stats() const {
    LibraryStats st;
    st.count = swatches_.size();
    st.folders = folders().size();
    st.tags = tags().size();
    double lSum = 0;
    for (const Swatch& s : swatches_) {
        st.favorites += s.favorite ? 1 : 0;
        st.kelvinWhites += s.kelvin > 0 ? 1 : 0;
        st.totalUses += s.useCount;
        lSum += color::srgbToLab(s.color).l;
    }
    st.meanLightness = st.count ? lSum / static_cast<double>(st.count) : 0.0;
    return st;
}
std::optional<Swatch> SwatchLibrary::nearest(const Srgb& color, double* deltaEOut) const {
    std::optional<Swatch> best;
    double bestD = 1e100;
    for (const Swatch& s : swatches_) {
        const double d = color::deltaE2000Srgb(color.clamped(), s.color);
        if (d < bestD) { bestD = d; best = s; }
    }
    if (deltaEOut) *deltaEOut = best ? bestD : 0.0;
    return best;
}
std::size_t SwatchLibrary::dedupe(double deltaEThreshold) {
    const double thr = std::abs(std::isfinite(deltaEThreshold) ? deltaEThreshold : 1.0);
    std::vector<bool> drop(swatches_.size(), false);
    std::size_t removed = 0;
    for (std::size_t i = 0; i < swatches_.size(); ++i) {
        if (drop[i]) continue;
        for (std::size_t j = i + 1; j < swatches_.size(); ++j) {
            if (drop[j]) continue;
            if (color::deltaE2000Srgb(swatches_[i].color, swatches_[j].color) > thr) continue;
            // Keep favourite, then most used, then earlier (i).
            const Swatch& a = swatches_[i];
            const Swatch& b = swatches_[j];
            const bool keepB = (b.favorite && !a.favorite) ||
                               (b.favorite == a.favorite && b.useCount > a.useCount);
            if (keepB) { drop[i] = true; ++removed; break; }
            drop[j] = true; ++removed;
        }
    }
    if (removed == 0) return 0;
    pushUndo();
    std::vector<Swatch> kept;
    for (std::size_t i = 0; i < swatches_.size(); ++i)
        if (!drop[i]) kept.push_back(swatches_[i]);
    swatches_ = kept;
    return removed;
}
std::size_t SwatchLibrary::merge(const SwatchLibrary& other, MergePolicy policy) {
    // Work on a copy so the whole merge is one undo step and add() rules
    // (validation, unique names) still apply per swatch.
    SwatchLibrary work = *this;
    work.undo_.clear(); work.redo_.clear();
    std::size_t changed = 0;
    for (Swatch s : other.swatches_) {
        const bool exists = work.nameTaken(s.name, s.folder);
        if (exists && policy == MergePolicy::SkipExisting) continue;
        if (exists && policy == MergePolicy::ReplaceExisting) {
            auto old = work.findByName(s.name, s.folder);
            if (old) work.remove(old->id);
        } else if (exists && policy == MergePolicy::RenameIncoming) {
            const std::string base = s.name;
            for (int n = 2; work.nameTaken(s.name, s.folder); ++n)
                s.name = base + " " + std::to_string(n);
        }
        s.id = 0;
        if (work.add(s) != 0) ++changed;
    }
    if (changed == 0) return 0;
    pushUndo();
    swatches_ = work.swatches_;
    nextId_ = work.nextId_;
    return changed;
}
bool SwatchLibrary::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(swatches_);
    swatches_ = undo_.back();
    undo_.pop_back();
    return true;
}
bool SwatchLibrary::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(swatches_);
    swatches_ = redo_.back();
    redo_.pop_back();
    return true;
}

std::string SwatchLibrary::serialize() const {
    std::string out = "LUMEN-SWATCHES 1\n";
    char buf[160];
    for (const Swatch& s : swatches_) {
        std::snprintf(buf, sizeof buf, "%.6f\t%.6f\t%.6f\t%.1f\t%d\t%d\t",
                      s.color.r, s.color.g, s.color.b, s.kelvin,
                      s.favorite ? 1 : 0, s.useCount);
        out += escapeField(s.name) + "\t" + escapeField(s.folder) + "\t" + buf;
        for (std::size_t i = 0; i < s.tags.size(); ++i) {
            if (i) out += ",";
            out += escapeField(s.tags[i]);
        }
        out += "\t" + escapeField(s.note) + "\n";
    }
    return out;
}
bool SwatchLibrary::parse(const std::string& text, std::vector<std::string>* errors) {
    auto fail = [&](const std::string& msg) {
        if (errors) errors->push_back(msg);
        return false;
    };
    std::vector<std::string> lines;
    std::string cur;
    for (char c : text) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty()) lines.push_back(cur);
    if (lines.empty() || trim(lines[0]) != "LUMEN-SWATCHES 1")
        return fail("missing LUMEN-SWATCHES 1 header");
    SwatchLibrary fresh;
    for (std::size_t li = 1; li < lines.size(); ++li) {
        if (trim(lines[li]).empty() || trim(lines[li])[0] == '#') continue;
        const auto f = splitEscaped(lines[li], '\t');
        if (f.size() != 10) return fail("line " + std::to_string(li + 1) + ": expected 10 fields");
        Swatch s;
        s.name = unescapeField(f[0]);
        s.folder = unescapeField(f[1]);
        try {
            s.color = {std::stod(f[2]), std::stod(f[3]), std::stod(f[4])};
            s.kelvin = std::stod(f[5]);
            s.favorite = std::stoi(f[6]) != 0;
            s.useCount = std::stoi(f[7]);
        } catch (...) {
            return fail("line " + std::to_string(li + 1) + ": bad number");
        }
        if (!f[8].empty())
            for (const std::string& t : splitEscaped(f[8], ','))
                s.tags.push_back(unescapeField(t));
        s.note = unescapeField(f[9]);
        if (fresh.add(s) == 0)
            return fail("line " + std::to_string(li + 1) + ": invalid or duplicate swatch");
    }
    pushUndo();
    swatches_ = fresh.swatches_;
    nextId_ = fresh.nextId_;
    return true;
}
std::string SwatchLibrary::exportCssVariables(const std::string& prefix) const {
    std::string out = ":root {\n";
    std::set<std::string> used;
    for (const Swatch& s : swatches_) {
        std::string ident = cssIdent(prefix) + "-" + cssIdent(s.name);
        std::string unique = ident;
        for (int n = 2; used.count(unique); ++n) unique = ident + "-" + std::to_string(n);
        used.insert(unique);
        out += "  --" + unique + ": " + s.color.toHex() + ";\n";
    }
    out += "}\n";
    return out;
}
std::string SwatchLibrary::exportCsv() const {
    std::string out = "name,folder,hex,kelvin,favorite,use_count,tags\n";
    auto q = [](const std::string& s) {
        std::string r = "\"";
        for (char c : s) r += c == '"' ? "\"\"" : std::string(1, c);
        return r + "\"";
    };
    for (const Swatch& s : swatches_) {
        std::string tags;
        for (std::size_t i = 0; i < s.tags.size(); ++i) tags += (i ? ";" : "") + s.tags[i];
        out += q(s.name) + "," + q(s.folder) + "," + s.color.toHex() + "," +
               (s.kelvin > 0 ? std::to_string(static_cast<int>(s.kelvin)) : "") + "," +
               (s.favorite ? "1" : "0") + "," + std::to_string(s.useCount) + "," + q(tags) + "\n";
    }
    return out;
}

SwatchLibrary starterSwatchLibrary() {
    SwatchLibrary lib;
    auto add = [&](const char* name, const char* folder, Srgb c, double kelvin = 0,
                   std::vector<std::string> tags = {}) {
        Swatch s; s.name = name; s.folder = folder; s.color = c; s.kelvin = kelvin; s.tags = tags;
        lib.add(s);
    };
    for (double k : {2700.0, 3200.0, 4000.0, 5600.0, 6500.0})
        add((std::to_string(static_cast<int>(k)) + "K White").c_str(), "Whites",
            color::kelvinToSrgb(k), k, {"white", "cct"});
    add("Stage Red", "Primaries", {1, 0.05, 0.08}, 0, {"saturated"});
    add("Stage Green", "Primaries", {0.05, 1, 0.25}, 0, {"saturated"});
    add("Stage Blue", "Primaries", {0.05, 0.2, 1}, 0, {"saturated"});
    add("Amber Wash", "Looks", {1, 0.55, 0.15}, 0, {"warm", "wash"});
    add("Ice Wash", "Looks", {0.55, 0.8, 1}, 0, {"cool", "wash"});
    add("Magenta Beam", "Looks", {1, 0.1, 0.85}, 0, {"beam"});
    add("Teal Beam", "Looks", {0.0, 0.85, 0.8}, 0, {"beam"});
    return lib;
}

} // namespace lumen::color4
