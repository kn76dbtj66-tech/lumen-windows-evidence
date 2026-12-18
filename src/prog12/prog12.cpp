// LUMEN prog12 implementation. See include/lumen/prog12/prog12.hpp.
#include "lumen/prog12/prog12.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>
#include <sstream>

namespace lumen::prog12 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool finite(double v) { return std::isfinite(v); }
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
template <typename Map>
std::optional<int> nextFree(const Map& map, int from) {
    for (int id = std::max(from, 1); id < std::numeric_limits<int>::max();
         ++id)
        if (map.count(id) == 0) return id;
    return std::nullopt;
}
bool nameTaken(const std::vector<std::string>& names, const std::string& name,
               const std::string& exceptLower = "") {
    std::string wanted = lower(trim(name));
    if (wanted.empty()) return true;
    for (const std::string& existing : names)
        if (lower(existing) == wanted && wanted != exceptLower) return true;
    return false;
}
std::optional<FeatureGroup> featureFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (FeatureGroup f : {FeatureGroup::Dimmer, FeatureGroup::Position,
                           FeatureGroup::Color, FeatureGroup::Beam,
                           FeatureGroup::Focus, FeatureGroup::Control,
                           FeatureGroup::Other})
        if (prog2::featureName(f) == n) return f;
    return std::nullopt;
}
std::vector<FixtureId> cleanOrder(const std::vector<FixtureId>& ids) {
    std::vector<FixtureId> out;
    for (FixtureId id : ids)
        if (prog2::validFixture(id) &&
            std::find(out.begin(), out.end(), id) == out.end())
            out.push_back(id);
    return out;
}

} // namespace

// ================================================ selection expressions
namespace {

struct Token {
    enum class Kind { Number, Word, Plus, Minus, Comma, Dots } kind;
    long long number = 0;
    std::string word;  // lowercased
};
std::optional<std::vector<Token>> tokenize(const std::string& text) {
    std::vector<Token> out;
    std::size_t i = 0;
    while (i < text.size()) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (std::isspace(c)) { ++i; continue; }
        if (std::isdigit(c)) {
            long long value = 0;
            while (i < text.size() &&
                   std::isdigit(static_cast<unsigned char>(text[i]))) {
                value = value * 10 + (text[i] - '0');
                if (value > 100000000LL) return std::nullopt;
                ++i;
            }
            out.push_back({Token::Kind::Number, value, ""});
            continue;
        }
        if (std::isalpha(c)) {
            std::size_t start = i;
            while (i < text.size() &&
                   std::isalpha(static_cast<unsigned char>(text[i])))
                ++i;
            out.push_back({Token::Kind::Word, 0,
                           lower(text.substr(start, i - start))});
            continue;
        }
        if (c == '+') { out.push_back({Token::Kind::Plus, 0, ""}); ++i; }
        else if (c == '-') { out.push_back({Token::Kind::Minus, 0, ""}); ++i; }
        else if (c == ',') { out.push_back({Token::Kind::Comma, 0, ""}); ++i; }
        else if (c == '.' && i + 1 < text.size() && text[i + 1] == '.') {
            out.push_back({Token::Kind::Dots, 0, ""});
            i += 2;
        } else {
            return std::nullopt;
        }
    }
    return out;
}

constexpr std::size_t kMaxFixtures = 100000;

struct ExprParser {
    std::vector<Token> tokens;
    std::size_t pos = 0;
    std::vector<FixtureId> universe;
    bool usesUniverse = false;
    bool fail = false;

    const Token* peek() const {
        return pos < tokens.size() ? &tokens[pos] : nullptr;
    }
    bool wordIs(const char* w) const {
        const Token* t = peek();
        return t && t->kind == Token::Kind::Word && t->word == w;
    }
    // Optional step/odd/even filter, each at most once, any order.
    // `positionalParity` filters by 1-based position in the walk.
    void applyFilter(std::vector<FixtureId>& walk) {
        std::optional<long long> step;
        std::optional<bool> wantOdd;  // true odd positions, false even
        while (true) {
            if (wordIs("step")) {
                if (step) { fail = true; return; }
                ++pos;
                const Token* n = peek();
                if (!n || n->kind != Token::Kind::Number || n->number < 1) {
                    fail = true;
                    return;
                }
                step = n->number;
                ++pos;
            } else if (wordIs("odd") || wordIs("even")) {
                if (wantOdd) { fail = true; return; }
                wantOdd = wordIs("odd");
                ++pos;
            } else {
                break;
            }
        }
        if (step && *step > 1) {
            std::vector<FixtureId> kept;
            for (std::size_t i = 0; i < walk.size();
                 i += static_cast<std::size_t>(*step))
                kept.push_back(walk[i]);
            walk = std::move(kept);
        }
        if (wantOdd) {
            std::vector<FixtureId> kept;
            for (std::size_t i = 0; i < walk.size(); ++i)
                if (((i + 1) % 2 == 1) == *wantOdd) kept.push_back(walk[i]);
            walk = std::move(kept);
        }
    }
    std::vector<FixtureId> term() {
        std::vector<FixtureId> walk;
        const Token* t = peek();
        if (!t) { fail = true; return walk; }
        if (t->kind == Token::Kind::Word &&
            (t->word == "all" || t->word == "odd" || t->word == "even")) {
            usesUniverse = true;
            std::string kind = t->word;
            ++pos;
            walk = universe;
            if (kind != "all") {
                bool wantOdd = kind == "odd";
                std::vector<FixtureId> kept;
                for (FixtureId id : walk)
                    if ((id % 2 != 0) == wantOdd) kept.push_back(id);
                walk = std::move(kept);
                // A bare odd/even already consumed its parity word;
                // only a step filter may follow.
                if (wordIs("step")) applyFilter(walk);
                return walk;
            }
            applyFilter(walk);
            return walk;
        }
        if (t->kind != Token::Kind::Number || t->number < 1) {
            fail = true;
            return walk;
        }
        long long from = t->number;
        ++pos;
        long long to = from;
        if (wordIs("thru") || wordIs("through") ||
            (peek() && peek()->kind == Token::Kind::Dots)) {
            ++pos;
            const Token* n = peek();
            if (!n || n->kind != Token::Kind::Number || n->number < 1) {
                fail = true;
                return walk;
            }
            to = n->number;
            ++pos;
        }
        long long length = from <= to ? to - from + 1 : from - to + 1;
        if (length > static_cast<long long>(kMaxFixtures)) {
            fail = true;
            return walk;
        }
        long long dir = from <= to ? 1 : -1;
        for (long long id = from;; id += dir) {
            walk.push_back(static_cast<FixtureId>(id));
            if (id == to) break;
        }
        applyFilter(walk);
        return walk;
    }
};

} // namespace

std::optional<SelectionExpression> parseSelectionExpression(
    const std::string& text, const std::vector<FixtureId>& universe) {
    std::string trimmed = trim(text);
    if (trimmed.empty()) return std::nullopt;
    auto tokens = tokenize(trimmed);
    if (!tokens || tokens->empty()) return std::nullopt;
    ExprParser parser;
    parser.tokens = *tokens;
    parser.universe = cleanOrder(universe);
    std::vector<FixtureId> result;
    bool subtract = false;
    bool first = true;
    while (parser.pos < parser.tokens.size()) {
        if (!first) {
            const Token* op = parser.peek();
            if (!op || (op->kind != Token::Kind::Plus &&
                        op->kind != Token::Kind::Minus &&
                        op->kind != Token::Kind::Comma))
                return std::nullopt;
            subtract = op->kind == Token::Kind::Minus;
            ++parser.pos;
            if (parser.pos >= parser.tokens.size()) return std::nullopt;
        }
        std::vector<FixtureId> walk = parser.term();
        if (parser.fail) return std::nullopt;
        if (subtract) {
            std::set<FixtureId> drop(walk.begin(), walk.end());
            result.erase(std::remove_if(result.begin(), result.end(),
                                        [&](FixtureId id) {
                                            return drop.count(id) > 0;
                                        }),
                         result.end());
        } else {
            for (FixtureId id : walk)
                if (std::find(result.begin(), result.end(), id) ==
                    result.end())
                    result.push_back(id);
            if (result.size() > kMaxFixtures) return std::nullopt;
        }
        subtract = false;
        first = false;
    }
    SelectionExpression out;
    out.text = trimmed;
    out.fixtures = std::move(result);
    out.usesUniverse = parser.usesUniverse;
    return out;
}

std::string formatSelectionExpression(
    const std::vector<FixtureId>& fixtures) {
    std::vector<FixtureId> ids = cleanOrder(fixtures);
    std::string out;
    std::size_t i = 0;
    while (i < ids.size()) {
        std::size_t j = i;
        if (i + 1 < ids.size() &&
            std::abs(ids[i + 1] - ids[i]) == 1) {
            int dir = ids[i + 1] - ids[i];
            while (j + 1 < ids.size() && ids[j + 1] - ids[j] == dir) ++j;
        }
        if (!out.empty()) out += " + ";
        if (j - i + 1 >= 3) {
            out += std::to_string(ids[i]) + " thru " + std::to_string(ids[j]);
        } else {
            for (std::size_t k = i; k <= j; ++k) {
                if (k > i) out += " + ";
                out += std::to_string(ids[k]);
            }
        }
        i = j + 1;
    }
    return out;
}

std::vector<std::string> NamedExpression::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("expression id must be positive");
    if (trim(name).empty()) problems.push_back("expression name is empty");
    if (!parseSelectionExpression(text))
        problems.push_back("expression '" + name + "' does not parse: " +
                           text);
    return problems;
}

bool ExpressionBook::add(NamedExpression expression, bool replace,
                         bool force) {
    expression.name = trim(expression.name);
    expression.text = trim(expression.text);
    if (!expression.validate().empty()) return false;
    auto existing = expressions_.find(expression.id);
    if (existing != expressions_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    std::vector<std::string> names;
    for (const auto& [id, e] : expressions_)
        if (id != expression.id) names.push_back(e.name);
    if (nameTaken(names, expression.name)) return false;
    expressions_[expression.id] = std::move(expression);
    return true;
}
bool ExpressionBook::remove(int id, bool force) {
    auto it = expressions_.find(id);
    if (it == expressions_.end()) return false;
    if (it->second.locked && !force) return false;
    expressions_.erase(it);
    return true;
}
NamedExpression* ExpressionBook::findMut(int id) {
    auto it = expressions_.find(id);
    return it == expressions_.end() ? nullptr : &it->second;
}
bool ExpressionBook::rename(int id, std::string name) {
    NamedExpression* e = findMut(id);
    if (!e) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : expressions_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    e->name = trim(name);
    return true;
}
bool ExpressionBook::setLocked(int id, bool locked) {
    NamedExpression* e = findMut(id);
    if (!e) return false;
    e->locked = locked;
    return true;
}
bool ExpressionBook::duplicate(int id, int newId, std::string name) {
    const NamedExpression* e = find(id);
    if (!e || newId <= 0 || expressions_.count(newId)) return false;
    NamedExpression copy = *e;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
const NamedExpression* ExpressionBook::find(int id) const {
    auto it = expressions_.find(id);
    return it == expressions_.end() ? nullptr : &it->second;
}
const NamedExpression* ExpressionBook::findByName(
    const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, e] : expressions_)
        if (lower(e.name) == wanted) return &e;
    return nullptr;
}
std::vector<NamedExpression> ExpressionBook::list() const {
    std::vector<NamedExpression> out;
    for (const auto& [id, e] : expressions_) out.push_back(e);
    return out;
}
std::vector<NamedExpression> ExpressionBook::search(
    const std::string& needle) const {
    std::vector<NamedExpression> out;
    for (const NamedExpression& e : list())
        if (containsText(e.name, needle) || containsText(e.text, needle) ||
            containsText(e.notes, needle))
            out.push_back(e);
    return out;
}
std::optional<int> ExpressionBook::nextFreeId(int from) const {
    return nextFree(expressions_, from);
}
std::optional<std::vector<FixtureId>> ExpressionBook::evaluate(
    int id, const std::vector<FixtureId>& universe) const {
    const NamedExpression* e = find(id);
    if (!e) return std::nullopt;
    auto parsed = parseSelectionExpression(e->text, universe);
    if (!parsed) return std::nullopt;
    return parsed->fixtures;
}
std::vector<std::string> ExpressionBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> seen;
    for (const auto& [id, e] : expressions_) {
        for (const std::string& p : e.validate()) problems.push_back(p);
        if (!seen.insert(lower(e.name)).second)
            problems.push_back("duplicate expression name '" + e.name + "'");
    }
    return problems;
}
void ExpressionBook::setExpressions(std::map<int, NamedExpression> e) {
    expressions_.clear();
    for (auto& [id, expr] : e) {
        if (id <= 0) continue;
        expr.id = id;
        expr.name = trim(expr.name);
        expr.text = trim(expr.text);
        expressions_[id] = std::move(expr);
    }
}

// ======================================================== value shaping
std::string quantizeModeName(QuantizeMode m) {
    switch (m) {
        case QuantizeMode::Nearest: return "nearest";
        case QuantizeMode::Floor: return "floor";
        case QuantizeMode::Ceil: return "ceil";
    }
    return "nearest";
}
std::optional<QuantizeMode> quantizeModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "nearest" || n == "round") return QuantizeMode::Nearest;
    if (n == "floor" || n == "down") return QuantizeMode::Floor;
    if (n == "ceil" || n == "ceiling" || n == "up") return QuantizeMode::Ceil;
    return std::nullopt;
}

std::vector<std::string> ShapingRule::validate() const {
    std::vector<std::string> problems;
    if (fixture < 0) problems.push_back("shaping fixture must be >= 0");
    if (minValue && !finite(*minValue))
        problems.push_back("shaping min is not finite");
    if (maxValue && !finite(*maxValue))
        problems.push_back("shaping max is not finite");
    if (minValue && maxValue && *minValue > *maxValue)
        problems.push_back("shaping min is above max");
    if (!finite(quantizeStep) || quantizeStep < 0.0 || quantizeStep > 1.0)
        problems.push_back("quantize step must be 0 or in (0, 1]");
    if (!finite(quantizeOffset))
        problems.push_back("quantize offset is not finite");
    if (!constrains())
        problems.push_back("shaping rule constrains nothing");
    return problems;
}
double shapeValue(double value, const ShapingRule& rule) {
    double v = prog2::clamp01(value);
    if (!rule.enabled) return v;
    auto clampLimits = [&](double x) {
        if (rule.minValue) x = std::max(x, prog2::clamp01(*rule.minValue));
        if (rule.maxValue) x = std::min(x, prog2::clamp01(*rule.maxValue));
        return prog2::clamp01(x);
    };
    v = clampLimits(v);
    if (rule.quantizeStep > 0.0 && finite(rule.quantizeStep)) {
        double grid = (v - rule.quantizeOffset) / rule.quantizeStep;
        double snapped = grid;
        switch (rule.quantizeMode) {
            case QuantizeMode::Nearest: snapped = std::round(grid); break;
            case QuantizeMode::Floor: snapped = std::floor(grid); break;
            case QuantizeMode::Ceil: snapped = std::ceil(grid); break;
        }
        v = rule.quantizeOffset + snapped * rule.quantizeStep;
        v = clampLimits(v);  // limits win over the grid
    }
    return v;
}

bool ShapingBook::set(ShapingRule rule) {
    rule.attribute = prog2::normalizeAttr(rule.attribute);
    if (rule.attribute.empty() || !rule.validate().empty()) return false;
    rules_[{rule.fixture, rule.attribute}] = std::move(rule);
    return true;
}
bool ShapingBook::setFeatureRule(FeatureGroup feature, ShapingRule rule) {
    rule.fixture = 0;
    rule.attribute.clear();
    if (!rule.validate().empty()) return false;
    featureRules_[feature] = std::move(rule);
    return true;
}
bool ShapingBook::remove(const std::string& attribute, FixtureId fixture) {
    return rules_.erase({fixture, prog2::normalizeAttr(attribute)}) > 0;
}
bool ShapingBook::removeFeatureRule(FeatureGroup feature) {
    return featureRules_.erase(feature) > 0;
}
std::optional<ShapingRule> ShapingBook::ruleFor(
    FixtureId fixture, const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return std::nullopt;
    if (prog2::validFixture(fixture)) {
        auto it = rules_.find({fixture, attr});
        if (it != rules_.end()) return it->second;
    }
    auto global = rules_.find({0, attr});
    if (global != rules_.end()) return global->second;
    auto feature = featureRules_.find(prog2::featureOf(attr));
    if (feature != featureRules_.end()) return feature->second;
    return std::nullopt;
}
double ShapingBook::shape(FixtureId fixture, const std::string& attribute,
                          double value) const {
    auto rule = ruleFor(fixture, attribute);
    return rule ? shapeValue(value, *rule) : prog2::clamp01(value);
}
std::vector<ShapingRule> ShapingBook::list() const {
    std::vector<ShapingRule> out;
    for (const auto& [key, rule] : rules_) out.push_back(rule);
    for (const auto& [feature, rule] : featureRules_) out.push_back(rule);
    return out;
}
std::vector<ShapingRule> ShapingBook::search(
    const std::string& needle) const {
    std::vector<ShapingRule> out;
    for (const ShapingRule& rule : list())
        if (containsText(rule.attribute, needle) ||
            containsText(rule.notes, needle) ||
            containsText(std::to_string(rule.fixture), needle))
            out.push_back(rule);
    return out;
}
std::vector<std::string> ShapingBook::validate() const {
    std::vector<std::string> problems;
    for (const ShapingRule& rule : list())
        for (const std::string& p : rule.validate())
            problems.push_back((rule.attribute.empty()
                                    ? std::string("feature rule")
                                    : rule.attribute) +
                               ": " + p);
    return problems;
}
void ShapingBook::setAll(
    std::map<std::pair<FixtureId, std::string>, ShapingRule> all,
    std::map<FeatureGroup, ShapingRule> featureRules) {
    rules_.clear();
    for (auto& [key, rule] : all) {
        rule.fixture = key.first;
        rule.attribute = prog2::normalizeAttr(key.second);
        if (rule.fixture < 0 || rule.attribute.empty()) continue;
        rules_[{rule.fixture, rule.attribute}] = std::move(rule);
    }
    featureRules_.clear();
    for (auto& [feature, rule] : featureRules) {
        rule.fixture = 0;
        rule.attribute.clear();
        featureRules_[feature] = std::move(rule);
    }
}

ShapingReport shapeValues(const ValueMap& values, const ShapingBook& book) {
    ShapingReport report;
    for (const auto& [fixture, attrs] : values) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(value)) continue;
            auto rule = book.ruleFor(fixture, name);
            double shaped = rule ? shapeValue(value, *rule)
                                 : prog2::clamp01(value);
            report.values[fixture][name] = shaped;
            if (!rule || !rule->enabled) ++report.unruled;
            else if (std::abs(shaped - prog2::clamp01(value)) > 1e-12)
                ++report.shaped;
            else
                ++report.unchanged;
        }
    }
    return report;
}
std::vector<ShapingViolation> shapingViolations(const ValueMap& values,
                                                const ShapingBook& book,
                                                double epsilon) {
    std::vector<ShapingViolation> out;
    for (const auto& [fixture, attrs] : values) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(value)) continue;
            auto rule = book.ruleFor(fixture, name);
            if (!rule || !rule->enabled) continue;
            double shaped = shapeValue(value, *rule);
            if (std::abs(shaped - prog2::clamp01(value)) > epsilon)
                out.push_back({fixture, name, prog2::clamp01(value), shaped});
        }
    }
    return out;  // map order: fixture, then attribute
}

// ================================================== timing distribution
std::string distributionPatternName(DistributionPattern p) {
    switch (p) {
        case DistributionPattern::Forward: return "forward";
        case DistributionPattern::Reverse: return "reverse";
        case DistributionPattern::CentreOut: return "centre-out";
        case DistributionPattern::EdgesIn: return "edges-in";
        case DistributionPattern::OddEven: return "odd-even";
        case DistributionPattern::EvenOdd: return "even-odd";
        case DistributionPattern::SeededShuffle: return "shuffle";
    }
    return "forward";
}
std::optional<DistributionPattern> distributionPatternFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    for (DistributionPattern p :
         {DistributionPattern::Forward, DistributionPattern::Reverse,
          DistributionPattern::CentreOut, DistributionPattern::EdgesIn,
          DistributionPattern::OddEven, DistributionPattern::EvenOdd,
          DistributionPattern::SeededShuffle})
        if (distributionPatternName(p) == n) return p;
    if (n == "center-out") return DistributionPattern::CentreOut;
    if (n == "seeded-shuffle" || n == "random")
        return DistributionPattern::SeededShuffle;
    return std::nullopt;
}

std::vector<std::string> DistributionOptions::validate() const {
    std::vector<std::string> problems;
    if (!finite(span) || span < 0.0)
        problems.push_back("distribution span must be finite and >= 0");
    if (!finite(perStep) || perStep < 0.0)
        problems.push_back("distribution per-step must be finite and >= 0");
    if (!finite(baseDelay) || baseDelay < 0.0)
        problems.push_back("distribution base delay must be finite and >= 0");
    return problems;
}

std::vector<std::size_t> distributionRanks(
    const std::vector<FixtureId>& order, DistributionPattern pattern,
    std::uint64_t seed) {
    std::size_t n = cleanOrder(order).size();
    std::vector<std::size_t> positions(n);
    std::iota(positions.begin(), positions.end(), std::size_t{0});
    // Order in which positions receive ranks 0,1,2,...
    std::vector<std::size_t> sequence = positions;
    switch (pattern) {
        case DistributionPattern::Forward: break;
        case DistributionPattern::Reverse:
            std::reverse(sequence.begin(), sequence.end());
            break;
        case DistributionPattern::CentreOut:
        case DistributionPattern::EdgesIn: {
            double centre = n == 0 ? 0.0 : (static_cast<double>(n) - 1) / 2.0;
            std::sort(sequence.begin(), sequence.end(),
                      [&](std::size_t a, std::size_t b) {
                          double da = std::abs(static_cast<double>(a) - centre);
                          double db = std::abs(static_cast<double>(b) - centre);
                          if (da != db)
                              return pattern == DistributionPattern::CentreOut
                                         ? da < db
                                         : da > db;
                          return a < b;
                      });
            break;
        }
        case DistributionPattern::OddEven:
        case DistributionPattern::EvenOdd: {
            sequence.clear();
            std::size_t first =
                pattern == DistributionPattern::OddEven ? 0 : 1;
            for (std::size_t i = first; i < n; i += 2) sequence.push_back(i);
            for (std::size_t i = 1 - first; i < n; i += 2)
                sequence.push_back(i);
            break;
        }
        case DistributionPattern::SeededShuffle: {
            std::uint64_t state = seed == 0 ? 0x9e3779b97f4a7c15ULL : seed;
            auto next = [&]() {
                state ^= state << 13;
                state ^= state >> 7;
                state ^= state << 17;
                return state;
            };
            for (std::size_t i = n; i > 1; --i)
                std::swap(sequence[i - 1],
                          sequence[static_cast<std::size_t>(next() % i)]);
            break;
        }
    }
    std::vector<std::size_t> ranks(n, 0);
    for (std::size_t rank = 0; rank < sequence.size(); ++rank)
        ranks[sequence[rank]] = rank;
    return ranks;
}

std::map<FixtureId, double> planDistribution(
    const std::vector<FixtureId>& order,
    const DistributionOptions& options) {
    std::vector<FixtureId> ids = cleanOrder(order);
    std::map<FixtureId, double> out;
    if (ids.empty()) return out;
    double span = finite(options.span) ? std::max(0.0, options.span) : 0.0;
    double perStep =
        finite(options.perStep) ? std::max(0.0, options.perStep) : 0.0;
    double base =
        finite(options.baseDelay) ? std::max(0.0, options.baseDelay) : 0.0;
    double step = options.useSpan
                      ? (ids.size() > 1
                             ? span / static_cast<double>(ids.size() - 1)
                             : 0.0)
                      : perStep;
    std::vector<std::size_t> ranks =
        distributionRanks(ids, options.pattern, options.seed);
    for (std::size_t i = 0; i < ids.size(); ++i)
        out[ids[i]] = base + static_cast<double>(ranks[i]) * step;
    return out;
}

// ======================================================== statistics
ProgrammerStats computeStats(const EntryMap& entries,
                             const std::vector<FixtureId>& universe,
                             double outlierZ, bool activeOnly) {
    ProgrammerStats stats;
    std::map<std::string, std::vector<std::pair<FixtureId, double>>> byAttr;
    std::map<std::string, std::size_t> activeByAttr;
    std::map<FixtureId, std::map<std::string, double>> pictures;
    double valueSum = 0.0, fadeSum = 0.0, delaySum = 0.0;
    for (const auto& [fixture, attrs] : entries) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, entry] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(entry.value)) continue;
            if (activeOnly && !entry.active) continue;
            double value = prog2::clamp01(entry.value);
            ++stats.keyCount;
            if (entry.active) {
                ++stats.activeKeyCount;
                ++activeByAttr[name];
            }
            valueSum += value;
            double fade = prog2::clampTime(entry.fade);
            double delay = prog2::clampTime(entry.delay);
            fadeSum += fade;
            delaySum += delay;
            stats.maxFade = std::max(stats.maxFade, fade);
            stats.maxDelay = std::max(stats.maxDelay, delay);
            byAttr[name].push_back({fixture, value});
            pictures[fixture][name] = value;
        }
    }
    stats.fixtureCount = pictures.size();
    stats.attributeCount = byAttr.size();
    if (stats.keyCount > 0) {
        double n = static_cast<double>(stats.keyCount);
        stats.meanValue = valueSum / n;
        stats.meanFade = fadeSum / n;
        stats.meanDelay = delaySum / n;
    }
    std::vector<FixtureId> cleanUniverse = cleanOrder(universe);
    stats.universeCount = cleanUniverse.size();
    for (FixtureId id : cleanUniverse)
        if (pictures.count(id)) ++stats.coveredCount;

    bool reportOutliers = finite(outlierZ) && outlierZ > 0.0;
    for (const auto& [name, samples] : byAttr) {
        AttributeStats attr;
        attr.attribute = name;
        attr.count = samples.size();
        attr.activeCount = activeByAttr[name];
        std::set<FixtureId> fixtures;
        std::vector<double> values;
        for (const auto& [fixture, value] : samples) {
            fixtures.insert(fixture);
            values.push_back(value);
        }
        attr.fixtureCount = fixtures.size();
        std::sort(values.begin(), values.end());
        attr.min = values.front();
        attr.max = values.back();
        double sum = std::accumulate(values.begin(), values.end(), 0.0);
        attr.mean = sum / static_cast<double>(values.size());
        std::size_t mid = values.size() / 2;
        attr.median = values.size() % 2 == 1
                          ? values[mid]
                          : (values[mid - 1] + values[mid]) / 2.0;
        double squares = 0.0;
        for (double v : values) squares += (v - attr.mean) * (v - attr.mean);
        attr.stddev =
            std::sqrt(squares / static_cast<double>(values.size()));
        stats.perAttribute.push_back(attr);
        if (reportOutliers && samples.size() >= 4 && attr.stddev > 0.0)
            for (const auto& [fixture, value] : samples) {
                double z = (value - attr.mean) / attr.stddev;
                if (std::abs(z) >= outlierZ)
                    stats.outliers.push_back({fixture, name, value, z});
            }
    }
    std::sort(stats.outliers.begin(), stats.outliers.end(),
              [](const ValueOutlier& a, const ValueOutlier& b) {
                  if (std::abs(a.zScore) != std::abs(b.zScore))
                      return std::abs(a.zScore) > std::abs(b.zScore);
                  if (a.fixture != b.fixture) return a.fixture < b.fixture;
                  return a.attribute < b.attribute;
              });

    std::vector<FixtureId> grouped;
    for (const auto& [fixture, picture] : pictures) {
        if (std::find(grouped.begin(), grouped.end(), fixture) !=
            grouped.end())
            continue;
        std::vector<FixtureId> group{fixture};
        for (const auto& [other, otherPicture] : pictures) {
            if (other <= fixture) continue;
            if (otherPicture.size() != picture.size()) continue;
            bool same = true;
            for (const auto& [name, value] : picture) {
                auto it = otherPicture.find(name);
                if (it == otherPicture.end() ||
                    std::abs(it->second - value) > 1e-9) {
                    same = false;
                    break;
                }
            }
            if (same) group.push_back(other);
        }
        if (group.size() >= 2) {
            for (FixtureId id : group) grouped.push_back(id);
            stats.identicalGroups.push_back(std::move(group));
        }
    }
    return stats;
}

std::string formatStats(const ProgrammerStats& stats) {
    std::ostringstream out;
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "fixtures %zu  keys %zu  active %zu (%.0f%%)  "
                  "attributes %zu  mean %.1f%%\n",
                  stats.fixtureCount, stats.keyCount, stats.activeKeyCount,
                  stats.activeRatio() * 100.0, stats.attributeCount,
                  stats.meanValue * 100.0);
    out << buf;
    std::snprintf(buf, sizeof(buf),
                  "timing fade mean %.2fs max %.2fs  delay mean %.2fs "
                  "max %.2fs\n",
                  stats.meanFade, stats.maxFade, stats.meanDelay,
                  stats.maxDelay);
    out << buf;
    if (stats.universeCount > 0) {
        std::snprintf(buf, sizeof(buf), "coverage %zu/%zu (%.0f%%)\n",
                      stats.coveredCount, stats.universeCount,
                      stats.coverage() * 100.0);
        out << buf;
    }
    for (const AttributeStats& attr : stats.perAttribute) {
        std::snprintf(buf, sizeof(buf),
                      "%s n=%zu fixtures=%zu min %.1f%% max %.1f%% "
                      "mean %.1f%% median %.1f%% sd %.1f%%\n",
                      attr.attribute.c_str(), attr.count, attr.fixtureCount,
                      attr.min * 100.0, attr.max * 100.0, attr.mean * 100.0,
                      attr.median * 100.0, attr.stddev * 100.0);
        out << buf;
    }
    for (const auto& group : stats.identicalGroups) {
        out << "identical:";
        for (FixtureId id : group) out << ' ' << id;
        out << '\n';
    }
    for (const ValueOutlier& outlier : stats.outliers) {
        std::snprintf(buf, sizeof(buf), "outlier fixture %d %s %.1f%% z=%.2f\n",
                      outlier.fixture, outlier.attribute.c_str(),
                      outlier.value * 100.0, outlier.zScore);
        out << buf;
    }
    return out.str();
}

// ============================================================ fixture tags
std::string normalizeTag(const std::string& tag) {
    std::string out;
    bool pendingDash = false;
    for (unsigned char c : trim(tag)) {
        if (std::isspace(c)) {
            pendingDash = !out.empty();
            continue;
        }
        if (pendingDash) {
            out += '-';
            pendingDash = false;
        }
        out += static_cast<char>(std::tolower(c));
    }
    return out;
}
std::string tagMatchName(TagMatch m) {
    switch (m) {
        case TagMatch::All: return "all";
        case TagMatch::Any: return "any";
        case TagMatch::None: return "none";
    }
    return "all";
}
std::optional<TagMatch> tagMatchFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "all" || n == "and") return TagMatch::All;
    if (n == "any" || n == "or") return TagMatch::Any;
    if (n == "none" || n == "not") return TagMatch::None;
    return std::nullopt;
}

bool TagBook::add(FixtureId fixture, const std::string& tag) {
    std::string name = normalizeTag(tag);
    if (!prog2::validFixture(fixture) || name.empty()) return false;
    return byFixture_[fixture].insert(name).second;
}
std::size_t TagBook::addMany(const std::vector<FixtureId>& fixtures,
                             const std::string& tag) {
    std::size_t added = 0;
    for (FixtureId id : cleanOrder(fixtures))
        if (add(id, tag)) ++added;
    return added;
}
bool TagBook::remove(FixtureId fixture, const std::string& tag) {
    auto it = byFixture_.find(fixture);
    if (it == byFixture_.end()) return false;
    bool removed = it->second.erase(normalizeTag(tag)) > 0;
    if (it->second.empty()) byFixture_.erase(it);
    return removed;
}
std::size_t TagBook::clearFixture(FixtureId fixture) {
    auto it = byFixture_.find(fixture);
    if (it == byFixture_.end()) return 0;
    std::size_t removed = it->second.size();
    byFixture_.erase(it);
    return removed;
}
std::size_t TagBook::clearTag(const std::string& tag) {
    std::string name = normalizeTag(tag);
    std::size_t removed = 0;
    for (auto it = byFixture_.begin(); it != byFixture_.end();) {
        if (it->second.erase(name) > 0) ++removed;
        if (it->second.empty()) it = byFixture_.erase(it);
        else ++it;
    }
    return removed;
}
bool TagBook::renameTag(const std::string& from, const std::string& to) {
    std::string oldName = normalizeTag(from);
    std::string newName = normalizeTag(to);
    if (oldName.empty() || newName.empty() || oldName == newName)
        return false;
    bool found = false;
    for (auto& [fixture, tagSet] : byFixture_)
        if (tagSet.erase(oldName) > 0) {
            tagSet.insert(newName);  // merges when newName already held
            found = true;
        }
    return found;
}
std::set<std::string> TagBook::tagsOf(FixtureId fixture) const {
    auto it = byFixture_.find(fixture);
    return it == byFixture_.end() ? std::set<std::string>{} : it->second;
}
std::vector<FixtureId> TagBook::fixturesWith(const std::string& tag) const {
    std::string name = normalizeTag(tag);
    std::vector<FixtureId> out;
    for (const auto& [fixture, tagSet] : byFixture_)
        if (tagSet.count(name)) out.push_back(fixture);
    return out;
}
std::map<std::string, std::size_t> TagBook::tagCounts() const {
    std::map<std::string, std::size_t> counts;
    for (const auto& [fixture, tagSet] : byFixture_)
        for (const std::string& tag : tagSet) ++counts[tag];
    return counts;
}
std::set<FixtureId> TagBook::taggedFixtures() const {
    std::set<FixtureId> out;
    for (const auto& [fixture, tagSet] : byFixture_)
        if (!tagSet.empty()) out.insert(fixture);
    return out;
}
std::vector<FixtureId> TagBook::select(
    const std::set<std::string>& tags, TagMatch match,
    const std::vector<FixtureId>& universe) const {
    std::set<std::string> wanted;
    for (const std::string& tag : tags) {
        std::string name = normalizeTag(tag);
        if (!name.empty()) wanted.insert(name);
    }
    std::vector<FixtureId> candidates;
    if (!universe.empty()) {
        candidates = cleanOrder(universe);
        std::sort(candidates.begin(), candidates.end());
    } else {
        for (FixtureId id : taggedFixtures()) candidates.push_back(id);
    }
    std::vector<FixtureId> out;
    for (FixtureId id : candidates) {
        std::set<std::string> held = tagsOf(id);
        std::size_t hits = 0;
        for (const std::string& tag : wanted)
            if (held.count(tag)) ++hits;
        bool matchFixture = false;
        switch (match) {
            case TagMatch::All:
                matchFixture = !wanted.empty() && hits == wanted.size();
                break;
            case TagMatch::Any: matchFixture = hits > 0; break;
            case TagMatch::None: matchFixture = hits == 0; break;
        }
        if (matchFixture) out.push_back(id);
    }
    return out;
}
std::vector<std::string> TagBook::search(const std::string& needle) const {
    std::vector<std::string> out;
    for (const auto& [tag, count] : tagCounts())
        if (containsText(tag, needle)) out.push_back(tag);
    return out;
}
std::vector<std::string> TagBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [fixture, tagSet] : byFixture_) {
        if (!prog2::validFixture(fixture))
            problems.push_back("tags on invalid fixture " +
                               std::to_string(fixture));
        if (tagSet.empty())
            problems.push_back("fixture " + std::to_string(fixture) +
                               " holds an empty tag set");
        for (const std::string& tag : tagSet)
            if (tag.empty() || tag != normalizeTag(tag))
                problems.push_back("tag '" + tag + "' is not normalised");
    }
    return problems;
}
void TagBook::setAll(std::map<FixtureId, std::set<std::string>> all) {
    byFixture_.clear();
    for (const auto& [fixture, tagSet] : all) {
        if (!prog2::validFixture(fixture)) continue;
        for (const std::string& tag : tagSet) add(fixture, tag);
    }
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog12Desk::desk() {
    return prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog12Desk::desk() const {
    return prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog12Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog11.prog10.prog9.prog8.prog7.prog6.prog5.journal.record(
        kind, label, "", applied, skipped, ok);
}
bool Prog12Desk::guard(FixtureId fixture, const std::string& attribute,
                       std::optional<double> value,
                       EditReport12& report) const {
    if (desk().park.isParked(fixture, attribute)) {
        ++report.skippedParked;
        return false;
    }
    if (prog11.prog10.prog9.locks.isLocked(fixture, attribute)) {
        ++report.skippedLocked;
        return false;
    }
    if (!prog11.prog10.operators.allows(fixture, attribute, value)) {
        ++report.skippedDenied;
        return false;
    }
    return true;
}

EditReport12 Prog12Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    EditReport12 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || !finite(value)) {
        report.skippedOther = 1;
        journal("shaping", "set " + attr, 0, 1, false);
        return report;
    }
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::set<double> written;
    for (FixtureId id : state.selection.ids()) {
        double shaped = shaping.shape(id, attr, value);
        if (!guard(id, attr, shaped, report)) continue;
        prog2::AttrEntry entry;
        entry.value = shaped;
        entry.fade = prog2::clampTime(fade);
        entry.delay = prog2::clampTime(delay);
        entry.active = true;
        state.entries[id][attr] = entry;
        ++report.applied;
        if (std::abs(shaped - prog2::clamp01(value)) > 1e-12)
            ++report.shaped;
        written.insert(shaped);
    }
    desk().activeProgrammer().restore(std::move(state));
    for (double v : written) prog11.prog10.recents.record(attr, v);
    journal("shaping", "set " + attr, report.applied, report.skipped());
    return report;
}

EditReport12 Prog12Desk::applyValues(const ValueMap& values, bool merge) {
    EditReport12 report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    if (!merge) {
        EntryMap kept;
        std::size_t before = 0;
        for (const auto& [id, attrs] : state.entries)
            for (const auto& [attr, entry] : attrs) {
                ++before;
                EditReport12 probe;
                if (!guard(id, attr, entry.value, probe))
                    kept[id][attr] = entry;
            }
        std::size_t keptCount = 0;
        for (const auto& [id, attrs] : kept) keptCount += attrs.size();
        report.removed = before - keptCount;
        state.entries = std::move(kept);
    }
    std::set<std::pair<std::string, double>> used;
    for (const auto& [id, attrs] : values) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(value)) {
                ++report.skippedOther;
                continue;
            }
            double shaped = shaping.shape(id, name, value);
            if (!guard(id, name, shaped, report)) continue;
            prog2::AttrEntry entry;
            auto existing = state.entries.find(id);
            if (existing != state.entries.end() &&
                existing->second.count(name))
                entry = existing->second.at(name);  // keep timing
            entry.value = shaped;
            entry.active = true;
            state.entries[id][name] = entry;
            ++report.applied;
            if (std::abs(shaped - prog2::clamp01(value)) > 1e-12)
                ++report.shaped;
            used.insert({name, shaped});
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    for (const auto& [attr, value] : used)
        prog11.prog10.recents.record(attr, value);
    journal("shaping", merge ? "apply values" : "replace values",
            report.applied, report.skipped());
    return report;
}

EditReport12 Prog12Desk::applyShaping(bool selectedOnly) {
    EditReport12 report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::set<FixtureId> scope;
    if (selectedOnly)
        for (FixtureId id : state.selection.ids()) scope.insert(id);
    for (auto& [id, attrs] : state.entries) {
        if (selectedOnly && scope.count(id) == 0) continue;
        for (auto& [attr, entry] : attrs) {
            auto rule = shaping.ruleFor(id, attr);
            if (!rule || !rule->enabled) continue;
            double shaped = shapeValue(entry.value, *rule);
            if (std::abs(shaped - prog2::clamp01(entry.value)) <= 1e-12)
                continue;  // already inside the rule: untouched
            if (!guard(id, attr, shaped, report)) continue;
            entry.value = shaped;
            ++report.applied;
            ++report.shaped;
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("shaping", "apply shaping", report.applied, report.skipped());
    return report;
}
std::vector<ShapingViolation> Prog12Desk::shapingViolations(
    bool selectedOnly) const {
    ValueMap values = desk().activeProgrammer().allValues();
    if (selectedOnly) {
        std::set<FixtureId> scope;
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            scope.insert(id);
        for (auto it = values.begin(); it != values.end();)
            if (scope.count(it->first) == 0) it = values.erase(it);
            else ++it;
    }
    return prog12::shapingViolations(values, shaping);
}

std::vector<FixtureId> Prog12Desk::knownFixtures() const {
    std::set<FixtureId> known;
    const prog2::Programmer& programmer = desk().activeProgrammer();
    for (FixtureId id : programmer.selection().ids()) known.insert(id);
    for (FixtureId id : programmer.touchedFixtures()) known.insert(id);
    for (FixtureId id : tags.taggedFixtures()) known.insert(id);
    return {known.begin(), known.end()};
}
std::optional<std::vector<FixtureId>> Prog12Desk::selectExpression(
    const std::string& text, prog2::RecallMode mode,
    const std::vector<FixtureId>& universe) {
    std::vector<FixtureId> scope =
        universe.empty() ? knownFixtures() : universe;
    auto parsed = parseSelectionExpression(text, scope);
    if (!parsed) {
        journal("selection", "expression " + trim(text), 0, 1, false);
        return std::nullopt;
    }
    desk().activeProgrammer().select(parsed->fixtures, mode);
    journal("selection", "expression " + parsed->text,
            parsed->fixtures.size(), 0);
    return parsed->fixtures;
}
std::optional<std::vector<FixtureId>> Prog12Desk::recallExpression(
    int id, prog2::RecallMode mode,
    const std::vector<FixtureId>& universe) {
    const NamedExpression* expression = expressions.find(id);
    if (!expression) {
        journal("selection", "recall expression", 0, 1, false);
        return std::nullopt;
    }
    return selectExpression(expression->text, mode, universe);
}

EditReport12 Prog12Desk::distributeTiming(
    const DistributionOptions& options, const std::string& attribute,
    std::optional<FeatureGroup> feature) {
    EditReport12 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    if (!options.validate().empty()) {
        report.skippedOther = 1;
        journal("timing", "distribute", 0, 1, false);
        return report;
    }
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::map<FixtureId, double> plan =
        planDistribution(state.selection.ids(), options);
    for (FixtureId id : state.selection.ids()) {
        auto fixture = state.entries.find(id);
        std::vector<std::string> attributes;
        if (fixture != state.entries.end())
            for (const auto& [name, entry] : fixture->second)
                if ((attr.empty() || name == attr) &&
                    (!feature || prog2::featureOf(name) == *feature))
                    attributes.push_back(name);
        if (attributes.empty()) {
            ++report.skippedOther;
            continue;
        }
        for (const std::string& name : attributes) {
            // Timing-only edit: no value for the profile ceiling.
            if (!guard(id, name, std::nullopt, report)) continue;
            prog2::AttrEntry& entry = state.entries[id][name];
            double delay = options.addToExisting
                               ? entry.delay + plan[id]
                               : plan[id];
            entry.delay = prog2::clampTime(delay);
            ++report.applied;
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("timing",
            "distribute " + distributionPatternName(options.pattern),
            report.applied, report.skipped());
    return report;
}

ProgrammerStats Prog12Desk::stats(bool selectedOnly,
                                  const std::vector<FixtureId>& universe,
                                  double outlierZ) const {
    EntryMap entries = desk().activeProgrammer().entries();
    if (selectedOnly) {
        std::set<FixtureId> scope;
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            scope.insert(id);
        for (auto it = entries.begin(); it != entries.end();)
            if (scope.count(it->first) == 0) it = entries.erase(it);
            else ++it;
    }
    std::vector<FixtureId> scope =
        universe.empty() ? knownFixtures() : universe;
    return computeStats(entries, scope, outlierZ);
}

std::size_t Prog12Desk::tagSelection(const std::string& tag) {
    std::size_t added = tags.addMany(
        desk().activeProgrammer().selection().ids(), tag);
    journal("tags", "tag " + normalizeTag(tag), added, 0, added > 0);
    return added;
}
std::size_t Prog12Desk::untagSelection(const std::string& tag) {
    std::size_t removed = 0;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (tags.remove(id, tag)) ++removed;
    journal("tags", "untag " + normalizeTag(tag), removed, 0, removed > 0);
    return removed;
}
std::vector<FixtureId> Prog12Desk::selectByTag(
    const std::set<std::string>& tagSet, TagMatch match,
    prog2::RecallMode mode, const std::vector<FixtureId>& universe) {
    std::vector<FixtureId> scope =
        universe.empty() ? knownFixtures() : universe;
    std::vector<FixtureId> named = tags.select(tagSet, match, scope);
    desk().activeProgrammer().select(named, mode);
    journal("tags", "select by tag", named.size(), 0);
    return named;
}

std::vector<std::string> Prog12Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog11.validateAll(loopDuration);
    for (const std::string& p : expressions.validate())
        problems.push_back("expressions: " + p);
    for (const std::string& p : shaping.validate())
        problems.push_back("shaping: " + p);
    for (const std::string& p : tags.validate())
        problems.push_back("tags: " + p);
    return problems;
}

// ------------------------------------------------------------- persistence
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) {
        Json j; j.type = Type::Bool; j.boolean = b; return j;
    }
    static Json makeNumber(double n) {
        Json j; j.type = Type::Number; j.number = n; return j;
    }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.str = std::move(s); return j;
    }
    static Json makeArray(std::vector<Json> a = {}) {
        Json j; j.type = Type::Array; j.array = std::move(a); return j;
    }
    static Json makeObject() {
        Json j; j.type = Type::Object; return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number && finite(number) ? number : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    const char* p;
    const char* end;
    bool fail = false;
    void ws() {
        while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
    }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    Json value() {
        ws();
        if (p >= end) { fail = true; return {}; }
        if (*p == '{') return objectValue();
        if (*p == '[') return arrayValue();
        if (*p == '"') {
            Json j = Json::makeString(stringValue());
            return fail ? Json{} : j;
        }
        if (p + 4 <= end && std::strncmp(p, "true", 4) == 0) {
            p += 4; return Json::makeBool(true);
        }
        if (p + 5 <= end && std::strncmp(p, "false", 5) == 0) {
            p += 5; return Json::makeBool(false);
        }
        if (p + 4 <= end && std::strncmp(p, "null", 4) == 0) {
            p += 4; return {};
        }
        char* tail = nullptr;
        double number = std::strtod(p, &tail);
        if (tail == p || tail > end) { fail = true; return {}; }
        p = tail;
        return Json::makeNumber(number);
    }
    std::string stringValue() {
        std::string out;
        if (!consume('"')) { fail = true; return out; }
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (p + 4 >= end) { fail = true; return out; }
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            char c = p[i];
                            code <<= 4;
                            if (c >= '0' && c <= '9') code += c - '0';
                            else if (c >= 'a' && c <= 'f')
                                code += 10 + c - 'a';
                            else if (c >= 'A' && c <= 'F')
                                code += 10 + c - 'A';
                            else { fail = true; return out; }
                        }
                        p += 4;
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xc0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        } else {
                            out += static_cast<char>(0xe0 | (code >> 12));
                            out += static_cast<char>(
                                0x80 | ((code >> 6) & 0x3f));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else {
                out += *p++;
            }
        }
        if (p >= end) { fail = true; return out; }
        ++p;
        return out;
    }
    Json objectValue() {
        Json j = Json::makeObject();
        consume('{');
        if (consume('}')) return j;
        while (true) {
            ws();
            std::string key = stringValue();
            if (fail || !consume(':')) { fail = true; return {}; }
            j.object[key] = value();
            if (fail) return {};
            if (consume('}')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
    Json arrayValue() {
        Json j = Json::makeArray();
        consume('[');
        if (consume(']')) return j;
        while (true) {
            j.array.push_back(value());
            if (fail) return {};
            if (consume(']')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text.data(), text.data() + text.size()};
    Json value = parser.value();
    parser.ws();
    if (parser.fail || parser.p != parser.end) return std::nullopt;
    return value;
}
void dumpJsonInto(const Json& json, std::string& out) {
    switch (json.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += json.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!finite(json.number)) { out += "0"; break; }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", json.number);
            out += buf;
            break;
        }
        case Json::Type::String: {
            out += '"';
            for (char c : json.str) {
                switch (c) {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n"; break;
                    case '\t': out += "\\t"; break;
                    case '\r': out += "\\r"; break;
                    default:
                        if (static_cast<unsigned char>(c) < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                            out += buf;
                        } else {
                            out += c;
                        }
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            for (std::size_t i = 0; i < json.array.size(); ++i) {
                if (i) out += ',';
                dumpJsonInto(json.array[i], out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, value] : json.object) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(Json::makeString(key), out);
                out += ':';
                dumpJsonInto(value, out);
            }
            out += '}';
            break;
        }
    }
}
} // namespace

namespace {
Json ruleToJson(const ShapingRule& rule) {
    Json j = Json::makeObject();
    j.object["fixture"] = Json::makeNumber(rule.fixture);
    j.object["attribute"] = Json::makeString(rule.attribute);
    if (rule.minValue) j.object["min"] = Json::makeNumber(*rule.minValue);
    if (rule.maxValue) j.object["max"] = Json::makeNumber(*rule.maxValue);
    j.object["quantizeStep"] = Json::makeNumber(rule.quantizeStep);
    j.object["quantizeOffset"] = Json::makeNumber(rule.quantizeOffset);
    j.object["quantizeMode"] =
        Json::makeString(quantizeModeName(rule.quantizeMode));
    j.object["enabled"] = Json::makeBool(rule.enabled);
    j.object["notes"] = Json::makeString(rule.notes);
    return j;
}
ShapingRule ruleFromJson(const Json& item) {
    ShapingRule rule;
    if (const Json* v = item.find("fixture"))
        rule.fixture = static_cast<FixtureId>(v->num());
    if (const Json* v = item.find("attribute")) rule.attribute = v->text();
    if (const Json* v = item.find("min")) rule.minValue = v->num();
    if (const Json* v = item.find("max")) rule.maxValue = v->num();
    if (const Json* v = item.find("quantizeStep"))
        rule.quantizeStep = v->num();
    if (const Json* v = item.find("quantizeOffset"))
        rule.quantizeOffset = v->num();
    if (const Json* v = item.find("quantizeMode"))
        if (auto mode = quantizeModeFromName(v->text()))
            rule.quantizeMode = *mode;
    if (const Json* v = item.find("enabled")) rule.enabled = v->flag(true);
    if (const Json* v = item.find("notes")) rule.notes = v->text();
    return rule;
}
} // namespace

std::string Prog12Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(12);
    root.object["prog11"] = Json::makeString(prog11.toJson());

    Json expressionsJson = Json::makeArray();
    for (const NamedExpression& e : expressions.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(e.id);
        j.object["name"] = Json::makeString(e.name);
        j.object["text"] = Json::makeString(e.text);
        j.object["locked"] = Json::makeBool(e.locked);
        j.object["notes"] = Json::makeString(e.notes);
        expressionsJson.array.push_back(std::move(j));
    }
    root.object["expressions"] = std::move(expressionsJson);

    Json shapingJson = Json::makeObject();
    Json rules = Json::makeArray();
    for (const auto& [key, rule] : shaping.all())
        rules.array.push_back(ruleToJson(rule));
    shapingJson.object["rules"] = std::move(rules);
    Json featureRules = Json::makeObject();
    for (const auto& [feature, rule] : shaping.featureRules())
        featureRules.object[prog2::featureName(feature)] = ruleToJson(rule);
    shapingJson.object["featureRules"] = std::move(featureRules);
    root.object["shaping"] = std::move(shapingJson);

    Json tagsJson = Json::makeArray();
    for (const auto& [fixture, tagSet] : tags.all()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(fixture);
        Json names = Json::makeArray();
        for (const std::string& tag : tagSet)
            names.array.push_back(Json::makeString(tag));
        j.object["tags"] = std::move(names);
        tagsJson.array.push_back(std::move(j));
    }
    root.object["tags"] = std::move(tagsJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog12Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog12: malformed JSON");
    const Json* prog11Json = root->find("prog11");
    if (prog11Json == nullptr || prog11Json->type != Json::Type::String)
        return fail("prog12: missing prog11 document");

    // Build into a scratch desk first: malformed input (including a
    // malformed nested prog11 document) mutates nothing.
    Prog12Desk scratch;
    std::string nestedError;
    if (!scratch.prog11.fromJson(prog11Json->str, &nestedError))
        return fail("prog12: nested prog11 invalid: " + nestedError);

    if (const Json* list = root->find("expressions");
        list && list->type == Json::Type::Array) {
        std::map<int, NamedExpression> all;
        for (const Json& item : list->array) {
            NamedExpression e;
            if (const Json* v = item.find("id"))
                e.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) e.name = v->text();
            if (const Json* v = item.find("text")) e.text = v->text();
            if (const Json* v = item.find("locked")) e.locked = v->flag();
            if (const Json* v = item.find("notes")) e.notes = v->text();
            if (e.id > 0) all[e.id] = std::move(e);
        }
        scratch.expressions.setExpressions(std::move(all));
    }
    if (const Json* shapingJson = root->find("shaping");
        shapingJson && shapingJson->type == Json::Type::Object) {
        std::map<std::pair<FixtureId, std::string>, ShapingRule> all;
        if (const Json* list = shapingJson->find("rules");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                ShapingRule rule = ruleFromJson(item);
                all[{rule.fixture, prog2::normalizeAttr(rule.attribute)}] =
                    rule;
            }
        std::map<FeatureGroup, ShapingRule> featureRules;
        if (const Json* map = shapingJson->find("featureRules");
            map && map->type == Json::Type::Object)
            for (const auto& [name, value] : map->object)
                if (auto feature = featureFromName(name))
                    featureRules[*feature] = ruleFromJson(value);
        scratch.shaping.setAll(std::move(all), std::move(featureRules));
    }
    if (const Json* list = root->find("tags");
        list && list->type == Json::Type::Array) {
        std::map<FixtureId, std::set<std::string>> all;
        for (const Json& item : list->array) {
            FixtureId fixture = 0;
            if (const Json* v = item.find("fixture"))
                fixture = static_cast<FixtureId>(v->num());
            if (const Json* names = item.find("tags");
                names && names->type == Json::Type::Array)
                for (const Json& name : names->array)
                    all[fixture].insert(name.text());
        }
        scratch.tags.setAll(std::move(all));
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog12
