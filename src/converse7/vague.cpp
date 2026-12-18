// converse7: vague quantification, quantities, units, ranges.
#include "lumen/converse7/converse7.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::converse7 {

const char* adjustDirectionName(AdjustDirection d) {
    switch (d) {
        case AdjustDirection::Increase: return "increase";
        case AdjustDirection::Decrease: return "decrease";
        case AdjustDirection::SetAbsolute: return "set-absolute";
        case AdjustDirection::Unknown: return "unknown";
    }
    return "unknown";
}

namespace {
bool anyOf(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps)
        if (containsPhrase(f, p)) return true;
    return false;
}

// First explicit number in folded text: digits (comma/dot decimal,
// optional sign) or a small number word. Sets isPercent when a '%'
// or "per cento"/"percent" immediately follows.
struct FoundNumber {
    double value;
    bool percent;
    bool signedExplicit;
};
std::optional<FoundNumber> findNumber(const std::string& f) {
    for (std::size_t i = 0; i < f.size(); ++i) {
        char c = f[i];
        bool sign = (c == '+' || c == '-') && i + 1 < f.size() &&
                    std::isdigit(static_cast<unsigned char>(f[i + 1]));
        if (!sign && !std::isdigit(static_cast<unsigned char>(c))) continue;
        if (i > 0 && std::isalnum(static_cast<unsigned char>(f[i - 1])))
            continue;
        std::size_t j = sign ? i + 1 : i;
        double v = 0;
        while (j < f.size() && std::isdigit(static_cast<unsigned char>(f[j])))
            v = v * 10 + (f[j++] - '0');
        if (j + 1 < f.size() && (f[j] == ',' || f[j] == '.') &&
            std::isdigit(static_cast<unsigned char>(f[j + 1]))) {
            double scale = 0.1;
            ++j;
            while (j < f.size() &&
                   std::isdigit(static_cast<unsigned char>(f[j]))) {
                v += (f[j++] - '0') * scale;
                scale /= 10;
            }
        }
        if (sign && c == '-') v = -v;
        std::string rest = trim(f.substr(j));
        bool pct = (!rest.empty() && rest[0] == '%') ||
                   rest.rfind("per cento", 0) == 0 ||
                   rest.rfind("percent", 0) == 0;
        return FoundNumber{v, pct, sign};
    }
    for (const auto& w : splitWords(f))
        if (auto n = parseSmallNumber(w))
            return FoundNumber{*n, containsPhrase(f, "per cento") ||
                                       containsPhrase(f, "percent"),
                               false};
    return std::nullopt;
}

std::string canonicalUnit(const std::string& w) {
    static const std::map<std::string, std::string> units = {
        {"%", "%"}, {"percento", "%"}, {"percent", "%"},
        {"gradi", "deg"}, {"grado", "deg"}, {"degrees", "deg"},
        {"degree", "deg"}, {"deg", "deg"}, {"°", "deg"},
        {"metri", "m"}, {"metro", "m"}, {"metres", "m"}, {"meters", "m"},
        {"m", "m"}, {"cm", "cm"}, {"centimetri", "cm"},
        {"piedi", "ft"}, {"piede", "ft"}, {"feet", "ft"}, {"foot", "ft"},
        {"ft", "ft"}, {"secondi", "s"}, {"secondo", "s"}, {"seconds", "s"},
        {"second", "s"}, {"sec", "s"}, {"s", "s"}, {"minuti", "min"},
        {"minuto", "min"}, {"minutes", "min"}, {"minute", "min"},
        {"min", "min"}, {"ore", "h"}, {"ora", "h"}, {"hours", "h"},
        {"hour", "h"}, {"h", "h"}, {"kelvin", "K"}, {"k", "K"},
        {"hertz", "Hz"}, {"hz", "Hz"}, {"rad", "rad"}, {"radianti", "rad"},
        {"radians", "rad"},
    };
    auto it = units.find(w);
    return it == units.end() ? "" : it->second;
}
}  // namespace

Adjustment parseAdjustment(const std::string& text, double current,
                           double minValue, double maxValue) {
    Adjustment out;
    out.target = current;
    std::string f = foldText(trim(text));
    if (f.empty() || !(maxValue > minValue)) return out;
    double range = maxValue - minValue;

    bool increase = anyOf(f, {"piu", "more", "alza", "aumenta", "increase",
                              "raise", "higher", "su", "up", "aggiungi",
                              "add", "forte", "louder", "brighter", "al massimo",
                              "to the max"});
    bool decrease = anyOf(f, {"meno", "less", "abbassa", "diminuisci",
                              "decrease", "lower", "giu", "down", "togli",
                              "reduce", "piano", "quieter", "dimmer", "al minimo",
                              "to the min"});
    // "piu' piano" / "more quietly" style: the second word wins.
    if (anyOf(f, {"piu piano", "piu basso", "more quietly", "piu lento",
                  "slower"})) {
        increase = false;
        decrease = true;
    }
    if (anyOf(f, {"meno piano", "meno basso", "piu forte", "louder"})) {
        decrease = false;
        increase = true;
    }

    auto finish = [&](double requested, AdjustDirection dir,
                      const std::string& magnitude, double conf,
                      const std::string& why) {
        out.direction = dir;
        out.target = std::clamp(requested, minValue, maxValue);
        out.saturated = out.target != requested;
        out.delta = out.target - current;
        out.magnitude = magnitude;
        out.confidence = conf;
        out.explanation = why + (out.saturated ? "; clamped" : "");
        return out;
    };

    // Multiplicative idioms first: they contain no direction verb.
    if (anyOf(f, {"il doppio", "raddoppia", "double", "twice"}))
        return finish(current * 2, AdjustDirection::Increase, "exact", 0.9,
                      "double");
    if (anyOf(f, {"la meta", "meta'", "dimezza", "half", "halve"}))
        return finish(current / 2, AdjustDirection::Decrease, "exact", 0.9,
                      "half");

    auto num = findNumber(f);
    bool absoluteCue = anyOf(f, {"imposta", "set", "porta a", "metti a",
                                 "vai a", "go to", "exactly", "esattamente"});
    if (num && (absoluteCue || (!increase && !decrease &&
                                anyOf(f, {"a", "to", "at"}))))
        return finish(num->value, AdjustDirection::SetAbsolute, "exact",
                      0.9, "absolute");
    if (num && (increase || decrease || num->signedExplicit)) {
        double dir = decrease ? -1.0 : 1.0;
        if (num->signedExplicit) dir = num->value < 0 ? -1.0 : 1.0;
        double amount = std::fabs(num->value);
        if (num->percent) amount = std::fabs(current) * amount / 100.0;
        return finish(current + dir * amount,
                      dir > 0 ? AdjustDirection::Increase
                              : AdjustDirection::Decrease,
                      "exact", 0.9,
                      num->percent ? "percent-of-current" : "exact-delta");
    }
    if (!increase && !decrease) return out;
    if (increase && decrease) {
        out.explanation = "conflicting direction words";
        return out;
    }

    double frac = 0.05;
    std::string magnitude = "small";
    if (anyOf(f, {"tantissimo", "enormemente", "hugely", "massimo",
                  "maximum", "al massimo"})) {
        frac = 0.40; magnitude = "large";
    } else if (anyOf(f, {"molto", "tanto", "a lot", "much", "parecchio",
                         "decisamente"})) {
        frac = 0.25; magnitude = "large";
    } else if (anyOf(f, {"abbastanza", "quite", "moderatamente",
                         "moderately"})) {
        frac = 0.10; magnitude = "medium";
    } else if (anyOf(f, {"appena", "leggermente", "slightly", "pochino",
                         "tiny", "un filo"})) {
        frac = 0.02; magnitude = "tiny";
    } else if (anyOf(f, {"un po'", "un po", "a bit", "a little", "poco"})) {
        frac = 0.05; magnitude = "small";
    }
    if (anyOf(f, {"al massimo", "to the max", "maximum"}))
        return finish(maxValue, AdjustDirection::Increase, "large", 0.85,
                      "to-maximum");
    if (anyOf(f, {"al minimo", "to the min", "minimum"}))
        return finish(minValue, AdjustDirection::Decrease, "large", 0.85,
                      "to-minimum");
    double dir = increase ? 1.0 : -1.0;
    return finish(current + dir * frac * range,
                  increase ? AdjustDirection::Increase
                           : AdjustDirection::Decrease,
                  magnitude, 0.75, "vague-" + magnitude);
}

std::optional<Quantity> parseQuantity(const std::string& text) {
    std::string f = foldText(trim(text));
    if (f.empty()) return std::nullopt;
    // Digit form first so the unit can be read right after the number.
    for (std::size_t i = 0; i < f.size(); ++i) {
        char c = f[i];
        bool sign = (c == '+' || c == '-') && i + 1 < f.size() &&
                    std::isdigit(static_cast<unsigned char>(f[i + 1]));
        if (!sign && !std::isdigit(static_cast<unsigned char>(c))) continue;
        if (i > 0 && std::isalnum(static_cast<unsigned char>(f[i - 1])))
            continue;
        auto num = findNumber(f.substr(i));
        if (!num) continue;
        Quantity q;
        q.value = num->value;
        std::string rest = f.substr(i);
        // Skip the numeric characters, then read the next token.
        std::size_t j = 0;
        if (j < rest.size() && (rest[j] == '+' || rest[j] == '-')) ++j;
        while (j < rest.size() &&
               (std::isdigit(static_cast<unsigned char>(rest[j])) ||
                rest[j] == ',' || rest[j] == '.'))
            ++j;
        std::string tail = trim(rest.substr(j));
        if (!tail.empty() && tail[0] == '%') q.unit = "%";
        else {
            auto words = splitWords(tail);
            if (!words.empty()) {
                std::string w = words[0];
                while (!w.empty() &&
                       !std::isalnum(static_cast<unsigned char>(w.back())) &&
                       w.back() != '%')
                    w.pop_back();
                if (w == "per" && words.size() > 1 && words[1] == "cento")
                    q.unit = "%";
                else
                    q.unit = canonicalUnit(w);
            }
        }
        return q;
    }
    auto words = splitWords(f);
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (auto n = parseSmallNumber(words[i])) {
            Quantity q;
            q.value = *n;
            if (i + 1 < words.size()) q.unit = canonicalUnit(words[i + 1]);
            return q;
        }
    }
    return std::nullopt;
}

std::optional<double> convertUnit(double value, const std::string& from,
                                  const std::string& to) {
    if (from == to) return value;
    const double pi = 3.14159265358979323846;
    auto key = from + ">" + to;
    static const std::map<std::string, double> factors = {
        {"m>ft", 3.280839895}, {"ft>m", 0.3048}, {"cm>m", 0.01},
        {"m>cm", 100.0}, {"ft>cm", 30.48}, {"cm>ft", 1.0 / 30.48},
        {"s>min", 1.0 / 60}, {"min>s", 60.0}, {"min>h", 1.0 / 60},
        {"h>min", 60.0}, {"s>h", 1.0 / 3600}, {"h>s", 3600.0},
        {"%>fraction", 0.01}, {"fraction>%", 100.0},
    };
    auto it = factors.find(key);
    if (it != factors.end()) return value * it->second;
    if (key == "deg>rad") return value * pi / 180.0;
    if (key == "rad>deg") return value * 180.0 / pi;
    if (key == "C>F") return value * 9.0 / 5.0 + 32.0;
    if (key == "F>C") return (value - 32.0) * 5.0 / 9.0;
    if (key == "K>C") return value - 273.15;
    if (key == "C>K") return value + 273.15;
    if (key == "K>F") return (value - 273.15) * 9.0 / 5.0 + 32.0;
    if (key == "F>K") return (value - 32.0) * 5.0 / 9.0 + 273.15;
    return std::nullopt;
}

std::optional<std::pair<double, double>> parseRange(const std::string& text) {
    std::string f = foldText(trim(text));
    if (f.empty()) return std::nullopt;
    // Collect up to two numbers (digits or words), in order.
    std::vector<double> nums;
    auto words = splitWords(f);
    for (const auto& w : words) {
        // A token like "10-20" carries both ends.
        auto dash = w.find('-', 1);
        if (dash != std::string::npos) {
            auto a = parseSmallNumber(w.substr(0, dash));
            auto b = parseSmallNumber(w.substr(dash + 1));
            if (a && b) {
                nums.push_back(*a);
                nums.push_back(*b);
                continue;
            }
        }
        std::string clean;
        for (char c : w)
            if (std::isdigit(static_cast<unsigned char>(c)) || c == ',' ||
                c == '.' || c == '-')
                clean += c;
        if (!clean.empty() && clean != w) {
            if (auto n = findNumber(clean)) {
                nums.push_back(n->value);
                continue;
            }
        }
        if (auto n = parseSmallNumber(w)) nums.push_back(*n);
    }
    if (nums.size() < 2) return std::nullopt;
    bool cue = anyOf(f, {"tra", "fra", "between", "da", "from", "a", "to",
                         "e", "and"}) ||
               f.find('-') != std::string::npos;
    if (!cue) return std::nullopt;
    return std::pair<double, double>{nums[0], nums[1]};
}

std::optional<double> parseProportion(const std::string& text) {
    std::string f = foldText(trim(text));
    if (f.empty()) return std::nullopt;
    if (auto num = findNumber(f); num && num->percent)
        return clamp01(num->value / 100.0);
    if (anyOf(f, {"tre quarti", "three quarters", "three-quarters"}))
        return 0.75;
    if (anyOf(f, {"un quarto", "a quarter", "one quarter"})) return 0.25;
    if (anyOf(f, {"un terzo", "a third", "one third"})) return 1.0 / 3.0;
    if (anyOf(f, {"due terzi", "two thirds"})) return 2.0 / 3.0;
    if (anyOf(f, {"meta'", "meta", "half"})) return 0.5;
    if (anyOf(f, {"tutto", "tutta", "full", "everything", "intero"}))
        return 1.0;
    if (anyOf(f, {"niente", "nulla", "none", "nothing", "zero"})) return 0.0;
    return std::nullopt;
}

std::string formatQuantity(double value, const std::string& unit) {
    char buf[64];
    if (std::fabs(value - std::round(value)) < 1e-9)
        std::snprintf(buf, sizeof buf, "%lld",
                      static_cast<long long>(std::round(value)));
    else
        std::snprintf(buf, sizeof buf, "%.2f", value);
    std::string s = buf;
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (unit.empty()) return s;
    if (unit == "%") return s + "%";
    return s + " " + unit;
}

}  // namespace lumen::converse7
