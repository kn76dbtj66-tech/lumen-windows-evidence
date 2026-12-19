// LUMEN i18n/a11y tests: self-contained harness (no gtest), run from repo root.
// Build: g++ -std=c++20 -Iinclude src/core/json.cpp src/i18n/*.cpp tests/i18n/main.cpp -o /tmp/i18n_tests
#include "lumen/i18n/a11y.hpp"
#include "lumen/i18n/i18n.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace lumen::i18n;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_EQ(a, b) do { ++g_checks; const std::string _a = (a), _b = (b); \
    if (_a != _b) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = \"" << _a \
                  << "\" expected \"" << _b << "\"\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (std::abs(_a - _b) > (eps)) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static void testLocaleAndPlurals() {
    CHECK(parseLocale("it") == Locale::It);
    CHECK(parseLocale("it-IT") == Locale::It);
    CHECK(parseLocale("it_IT") == Locale::It);
    CHECK(parseLocale("en-US") == Locale::En);
    CHECK(parseLocale("fr") == Locale::En);       // unknown -> reference
    CHECK(parseLocale("") == Locale::En);
    CHECK_EQ(localeTag(Locale::It), "it");
    CHECK_EQ(localeNativeName(Locale::It), "Italiano");

    // CLDR cardinals.
    CHECK(pluralCategory(Locale::It, 1) == Plural::One);
    CHECK(pluralCategory(Locale::It, 0) == Plural::Other);
    CHECK(pluralCategory(Locale::It, 2) == Plural::Other);
    CHECK(pluralCategory(Locale::It, 1.5) == Plural::Other);
    CHECK(pluralCategory(Locale::It, 1000000) == Plural::Many);
    CHECK(pluralCategory(Locale::It, 2000000) == Plural::Many);
    CHECK(pluralCategory(Locale::It, 1500000) == Plural::Other);
    CHECK(pluralCategory(Locale::En, 1) == Plural::One);
    CHECK(pluralCategory(Locale::En, 0) == Plural::Other);
    CHECK(pluralCategory(Locale::En, 1000000) == Plural::Other);
    CHECK(requiredPlurals(Locale::It).size() == 3);
    CHECK(requiredPlurals(Locale::En).size() == 2);
    CHECK(pluralFromName("many") == Plural::Many);
    CHECK(!pluralFromName("lots").has_value());
}

static void testCatalogAndTranslator() {
    Catalog it, en;
    std::string err;
    CHECK(it.loadJson(readFile("i18n/it.json"), &err));
    if (!err.empty()) std::cerr << "it.json: " << err << "\n";
    CHECK(en.loadJson(readFile("i18n/en.json"), &err));
    CHECK(it.locale == Locale::It && en.locale == Locale::En);
    CHECK(it.size() == en.size());
    CHECK(it.size() >= 150);

    // Parity: same keys, same placeholders, required plural forms, no empties.
    const CatalogAudit a1 = auditCatalog(en, it);
    const CatalogAudit a2 = auditCatalog(it, en);
    for (const auto& s : a1.missingKeys) std::cerr << "it missing " << s << "\n";
    for (const auto& s : a1.placeholderMismatch) std::cerr << "ph " << s << "\n";
    for (const auto& s : a1.missingPluralForms) std::cerr << "plural " << s << "\n";
    CHECK(a1.clean());
    CHECK(a2.clean());

    Translator t;
    t.addCatalog(it);
    t.addCatalog(en);
    CHECK(t.locale() == Locale::It);  // Italian-first default
    CHECK_EQ(t.tr("nav.settings"), "Impostazioni");
    CHECK_EQ(t.tr("console.executor", {{"number", "3"}}), "Executor 3");
    CHECK_EQ(t.tr("no.such.key"), "no.such.key");  // visible fallback
    CHECK(t.has("nav.live") && !t.has("no.such.key"));

    // Plurals with localized count injection.
    CHECK_EQ(t.trn("count.fixtures", 1), "1 fixture");
    CHECK_EQ(t.trn("count.fixtures", 14), "14 fixture");
    CHECK_EQ(t.trn("count.universes", 1), "1 universo");
    CHECK_EQ(t.trn("count.universes", 4), "4 universi");
    CHECK_EQ(t.trn("count.channels", 1234), "1.234 canali");  // IT grouping
    t.setLocale(Locale::En);
    CHECK_EQ(t.tr("nav.settings"), "Settings");
    CHECK_EQ(t.trn("count.fixtures", 1), "1 fixture");
    CHECK_EQ(t.trn("count.fixtures", 14), "14 fixtures");
    CHECK_EQ(t.trn("count.channels", 1234), "1,234 channels");

    // Fallback: key only in EN resolves while locale=IT, plural by EN rules.
    Catalog sparse;
    sparse.locale = Locale::It;
    sparse.set("only.it", "Solo italiano");
    Translator t2;
    t2.addCatalog(sparse);
    t2.addCatalog(en);
    CHECK_EQ(t2.tr("only.it"), "Solo italiano");
    CHECK_EQ(t2.tr("nav.settings"), "Settings");
    CHECK_EQ(t2.trn("count.cues", 2), "2 cues");

    // Malformed tables are rejected, catalog unchanged.
    Catalog bad;
    CHECK(!bad.loadJson("{not json", &err) && !err.empty());
    CHECK(!bad.loadJson(R"({"strings":{"k":42}})", &err));
    CHECK(!bad.loadJson(R"({"strings":{"k":{"lots":"x"}}})", &err));
    CHECK(bad.size() == 0);
}

static void testFormatPlaceholders() {
    std::vector<std::string> missing;
    CHECK_EQ(format("Cue {n} / {total}", {{"n", "3"}}, &missing), "Cue 3 / {total}");
    CHECK(missing.size() == 1 && missing[0] == "total");
    CHECK_EQ(format("{{count}} = {count}", {{"count", "5"}}), "{count} = 5");
    CHECK_EQ(format("no placeholders", {}), "no placeholders");
    CHECK_EQ(format("{unclosed", {}), "{unclosed");
    const auto ph = placeholders("{b} {a} {b} {{c}}");
    CHECK(ph.size() == 2 && ph[0] == "a" && ph[1] == "b");
}

static void testNumbers() {
    CHECK_EQ(formatNumber(Locale::It, 1234567.89, 2), "1.234.567,89");
    CHECK_EQ(formatNumber(Locale::En, 1234567.89, 2), "1,234,567.89");
    CHECK_EQ(formatNumber(Locale::It, 0.5, 1), "0,5");
    CHECK_EQ(formatNumber(Locale::En, -1234.5, 1), "-1,234.5");
    CHECK_EQ(formatNumber(Locale::It, 2.5, 0), "3");       // half-up
    CHECK_EQ(formatNumber(Locale::En, -0.4, 0), "0");      // no "-0"
    CHECK_EQ(formatInteger(Locale::It, 512), "512");
    CHECK_EQ(formatPercent(Locale::It, 0.75), "75%");
    CHECK_EQ(formatPercent(Locale::En, 0.125, 1), "12.5%");
    CHECK_EQ(formatPercent(Locale::It, 0.125, 1), "12,5%");
    CHECK_EQ(formatDuration(0), "0:00.0");
    CHECK_EQ(formatDuration(65.25), "1:05.3");
    CHECK_EQ(formatDuration(3723.5), "1:02:03.5");
    CHECK_EQ(formatDuration(-5), "0:00.0");
    CHECK_EQ(formatDuration(90, false), "1:30");
    CHECK_EQ(formatDmxValue(300), "255");
    CHECK_EQ(formatDmxValue(-1), "0");
    CHECK_EQ(formatUniverseAddress(1, 1), "U1.001");
    CHECK_EQ(formatUniverseAddress(2, 512), "U2.512");
}

static void testDates() {
    const DateTime d{2026, 12, 16, 21, 37, 5};  // Wednesday
    CHECK(d.valid());
    CHECK(weekday(d) == 3);
    CHECK_EQ(formatDateShort(Locale::It, d), "16/12/2026");
    CHECK_EQ(formatDateShort(Locale::En, d), "12/16/2026");
    CHECK_EQ(formatDateLong(Locale::It, d), "mercoledì 16 dicembre 2026");
    CHECK_EQ(formatDateLong(Locale::En, d), "Wednesday, December 16, 2026");
    CHECK_EQ(formatTime(Locale::It, d), "21:37");
    CHECK_EQ(formatTime(Locale::En, d), "9:37 PM");
    CHECK_EQ(formatTime(Locale::It, d, true), "21:37:05");
    CHECK_EQ(formatDateTime(Locale::It, d), "16/12/2026 21:37");
    const DateTime midnight{2026, 1, 1, 0, 5, 0};
    CHECK_EQ(formatTime(Locale::En, midnight), "12:05 AM");
    CHECK_EQ(formatTime(Locale::It, midnight), "00:05");
    CHECK(daysInMonth(2024, 2) == 29 && daysInMonth(2026, 2) == 28);
    CHECK(daysInMonth(2026, 13) == 0);
    CHECK(!DateTime({2026, 2, 30}).valid());
    CHECK_EQ(formatDateShort(Locale::It, {2026, 2, 30}), "—");
    CHECK(weekday({1970, 1, 1}) == 4);  // Thursday epoch
}

static void testA11y() {
    using namespace a11y;
    Catalog it, en;
    CHECK(it.loadJson(readFile("i18n/it.json")));
    CHECK(en.loadJson(readFile("i18n/en.json")));
    Translator t;
    t.addCatalog(it);
    t.addCatalog(en);

    Control gm;
    gm.id = "PageLive.grandMaster";
    gm.role = Role::Slider;
    gm.name = "Grand Master";
    gm.valueText = spokenPercent(t, 75);
    CHECK_EQ(gm.valueText, "75 percento");
    CHECK_EQ(announce(t, gm), "Grand Master, cursore, 75 percento");
    t.setLocale(Locale::En);
    gm.valueText = spokenPercent(t, 0.75, true);
    CHECK_EQ(announce(t, gm), "Grand Master, slider, 75 percent");
    t.setLocale(Locale::It);
    CHECK_EQ(roleLabel(t, Role::Button), "pulsante");

    // Audit catches each issue kind exactly once on a crafted screen.
    std::vector<Control> screen;
    Control unnamed; unnamed.id = "a"; unnamed.role = Role::Button;
    unnamed.focusable = false; unnamed.widthPx = 30; unnamed.heightPx = 30;
    screen.push_back(unnamed);
    Control redundant; redundant.id = "b"; redundant.role = Role::Button;
    redundant.name = "Pulsante GO"; redundant.hasKeyboardAction = false;
    screen.push_back(redundant);
    Control slider; slider.id = "c"; slider.role = Role::Slider;
    slider.name = "Dimmer";  // no valueText
    screen.push_back(slider);
    Control dup1; dup1.id = "d"; dup1.role = Role::ToggleButton; dup1.name = "Strobo";
    Control dup2 = dup1; dup2.id = "e";
    screen.push_back(dup1);
    screen.push_back(dup2);
    Control longName; longName.id = "f"; longName.role = Role::Button;
    longName.name = std::string(90, 'x') + ".";
    screen.push_back(longName);

    const auto issues = auditControls(screen, Locale::It);
    auto has = [&](const char* id, IssueKind k) {
        for (const auto& i : issues) if (i.controlId == id && i.kind == k) return true;
        return false;
    };
    CHECK(has("a", IssueKind::MissingName));
    CHECK(has("a", IssueKind::NotFocusable));
    CHECK(has("a", IssueKind::TargetTooSmall));
    CHECK(has("b", IssueKind::RedundantRoleWord));
    CHECK(has("b", IssueKind::NoKeyboardAction));
    CHECK(has("c", IssueKind::MissingValueText));
    CHECK(has("e", IssueKind::DuplicateName));
    CHECK(has("f", IssueKind::NameTooLong));
    CHECK(has("f", IssueKind::TrailingPunctuation));

    // A clean control produces no issues.
    Control ok; ok.id = "ok"; ok.role = Role::Slider; ok.name = "Dimmer";
    ok.valueText = "50 percento"; ok.widthPx = 48; ok.heightPx = 120;
    CHECK(auditControls({ok}, Locale::It).empty());
}

static void testComponentStatesAndDataCatalogs() {
    using namespace a11y;
    Catalog it, en;
    CHECK(it.loadJson(readFile("data/i18n/it.json")));
    CHECK(en.loadJson(readFile("data/i18n/en.json")));
    CHECK(it.size() == en.size() && it.size() >= 209);
    CHECK(auditCatalog(en, it).clean());
    Translator t; t.addCatalog(it); t.addCatalog(en);
    CHECK_EQ(componentStateLabel(t, ComponentState::Disabled), "Disabilitato");
    CHECK_EQ(t.tr("a11y.state.error"), "Errore");
    CHECK_EQ(t.tr("nav.settings"), "Impostazioni");
    t.setLocale(Locale::En);
    CHECK_EQ(componentStateLabel(t, ComponentState::Hover), "Hover");
    CHECK_EQ(t.tr("nav.settings"), "Settings");
    CHECK_EQ(t.tr("settings.experienceLabel"), "EXPERIENCE LEVEL");
    CHECK(resolveState(true,true,true,true,true,true) == ComponentState::Disabled);
    CHECK(resolveState(true,true,true,false,true,true) == ComponentState::Error);
    CHECK(resolveState(true,true,true,false,false,true) == ComponentState::Pressed);
    CHECK(resolveState(true,true,false,false,false,true) == ComponentState::Focus);
    CHECK(resolveState(true,false,false,false,false,true) == ComponentState::Hover);
    CHECK(resolveState(false,false,false,false,false,true) == ComponentState::Selected);
    CHECK(resolveState(false,false,false,false,false,false) == ComponentState::Normal);
    CHECK_EQ(componentStateName(ComponentState::Focus), "focus");
}

static void testContrast() {
    using namespace a11y;
    const auto white = parseHexColor("#ffffff");
    const auto black = parseHexColor("#000");
    CHECK(white && black);
    CHECK_NEAR(contrastRatio(*white, *black), 21.0, 0.01);
    CHECK_NEAR(contrastRatio(*white, *white), 1.0, 1e-9);
    CHECK(!parseHexColor("#xyz").has_value());
    CHECK(!parseHexColor("red").has_value());
    // Theme.qml (photon): text on panel passes AAA, faint fails AA normal.
    const auto text = parseHexColor("#f1f2ff"), panel = parseHexColor("#10111e");
    const auto faint = parseHexColor("#646b8c"), primary = parseHexColor("#6366f1");
    CHECK(text && panel && faint && primary);
    CHECK(meetsAAA(contrastRatio(*text, *panel)));
    CHECK(!meetsAA(contrastRatio(*faint, *panel)));
    CHECK(meetsAA(contrastRatio(*faint, *panel), true));   // large/UI only
    CHECK(!meetsAA(contrastRatio(*white, *primary)));      // 4.47 < 4.5
    CHECK(meetsAA(contrastRatio(*white, *primary), true));
}

int main() {
    testLocaleAndPlurals();
    testCatalogAndTranslator();
    testFormatPlaceholders();
    testNumbers();
    testDates();
    testA11y();
    testComponentStatesAndDataCatalogs();
    testContrast();
    std::cout << "i18n tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
