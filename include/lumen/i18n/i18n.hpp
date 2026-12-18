#pragma once
// LUMEN i18n — localization core (Qt-free, C++20, offline, zero-cost).
// IT/EN string tables (i18n/it.json, i18n/en.json), CLDR plural rules,
// number/date/time formatting. The Qt/QML layer binds to this via qsTr
// contexts or by exposing Translator::tr() to QML; see i18n/README.md.
// Demo mode only: nothing here touches output paths.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::i18n {

enum class Locale { It, En };

// "it", "it-IT", "it_IT" -> It; "en*"/unknown -> En (reference locale).
Locale parseLocale(const std::string& tag);
const char* localeTag(Locale l);          // "it" / "en"
const char* localeNativeName(Locale l);   // "Italiano" / "English"

// ------------------------------------------------------------------ plurals
// CLDR cardinal categories. IT: one (i=1, v=0), many (multiples of 1e6,
// v=0), other. EN: one (i=1, v=0), other. v = visible fraction digits.
enum class Plural { Zero, One, Two, Few, Many, Other };
const char* pluralName(Plural p);  // "zero"/"one"/"two"/"few"/"many"/"other"
std::optional<Plural> pluralFromName(const std::string& name);
Plural pluralCategory(Locale l, double n);
// Categories a complete catalog for this locale must provide.
std::vector<Plural> requiredPlurals(Locale l);

// ------------------------------------------------------------------ catalog
// One entry: either a plain string, or plural forms keyed by category.
// Placeholders are {name}; "{{" and "}}" escape literal braces.
struct Entry {
    std::string text;                        // plain form (empty if plural)
    std::map<Plural, std::string> forms;     // plural forms (empty if plain)
    [[nodiscard]] bool isPlural() const { return !forms.empty(); }
};

class Catalog {
public:
    Locale locale = Locale::En;
    // Load from the JSON table format of i18n/*.json:
    //   {"locale":"it","strings":{"key":"text",
    //                             "key.plural":{"one":"...","other":"..."}}}
    // Returns false + error on malformed input; catalog left unchanged.
    bool loadJson(const std::string& json, std::string* error = nullptr);
    void set(std::string key, std::string text);
    void setPlural(std::string key, std::map<Plural, std::string> forms);
    [[nodiscard]] const Entry* find(const std::string& key) const;
    [[nodiscard]] std::vector<std::string> keys() const;  // sorted
    [[nodiscard]] std::size_t size() const { return entries_.size(); }

private:
    std::map<std::string, Entry> entries_;
};

// Substitute {name} from args. Unknown placeholders are left as-is and
// reported via `missing` (if given) so callers/tests can catch typos.
std::string format(const std::string& pattern,
                   const std::map<std::string, std::string>& args,
                   std::vector<std::string>* missing = nullptr);
// Placeholder names used by a pattern, sorted, de-duplicated.
std::vector<std::string> placeholders(const std::string& pattern);

// Fallback chain: requested locale -> En (reference) -> the key itself.
class Translator {
public:
    void addCatalog(Catalog c);
    void setLocale(Locale l) { locale_ = l; }
    [[nodiscard]] Locale locale() const { return locale_; }
    [[nodiscard]] const Catalog* catalog(Locale l) const;

    // Plain lookup with {name} substitution. Missing key -> key itself.
    [[nodiscard]] std::string tr(const std::string& key,
                                 const std::map<std::string, std::string>& args = {}) const;
    // Plural lookup: picks the CLDR form for n, injects {count} formatted
    // for the active locale (unless args already provides "count").
    [[nodiscard]] std::string trn(const std::string& key, double n,
                                  const std::map<std::string, std::string>& args = {}) const;
    [[nodiscard]] bool has(const std::string& key) const;  // in active or fallback

private:
    std::map<Locale, Catalog> catalogs_;
    Locale locale_ = Locale::It;  // LUMEN UI ships Italian-first
};

// Catalog completeness audit (used by tests and the a11y/i18n report).
struct CatalogAudit {
    std::vector<std::string> missingKeys;        // in reference, not in target
    std::vector<std::string> extraKeys;          // in target, not in reference
    std::vector<std::string> placeholderMismatch;// "key: {a} vs {b}"
    std::vector<std::string> missingPluralForms; // "key: many"
    std::vector<std::string> emptyValues;        // keys with empty text/form
    [[nodiscard]] bool clean() const {
        return missingKeys.empty() && extraKeys.empty() &&
               placeholderMismatch.empty() && missingPluralForms.empty() &&
               emptyValues.empty();
    }
};
CatalogAudit auditCatalog(const Catalog& reference, const Catalog& target);

// ------------------------------------------------------------------ numbers
// IT: 1.234.567,89   EN: 1,234,567.89  (grouping every 3, half-up rounding)
std::string formatNumber(Locale l, double value, int decimals = 0);
std::string formatInteger(Locale l, long long value);
// "75%" (IT) / "75%" (EN); fraction 0..1 -> percent with `decimals`.
std::string formatPercent(Locale l, double fraction, int decimals = 0);
// Cue/show time: "1:02:03.5" (h:mm:ss.d), negative clamped to 0.
std::string formatDuration(double seconds, bool tenths = true);
// DMX-flavoured helpers used across the console UI.
std::string formatDmxValue(int v);        // 0..255 clamped, plain integer
std::string formatUniverseAddress(int universe, int channel);  // "U1.001"

// ------------------------------------------------------------------ dates
struct DateTime {
    int year = 1970, month = 1, day = 1;
    int hour = 0, minute = 0, second = 0;
    [[nodiscard]] bool valid() const;
};
int daysInMonth(int year, int month);          // 0 if month invalid
int weekday(const DateTime& d);                // 0=Sunday .. 6=Saturday, -1 invalid
const char* monthName(Locale l, int month, bool abbreviated = false);
const char* weekdayName(Locale l, int wd, bool abbreviated = false);
// IT short "16/12/2026", EN short "12/16/2026" (en-US console convention).
std::string formatDateShort(Locale l, const DateTime& d);
// IT "mercoledì 16 dicembre 2026", EN "Wednesday, December 16, 2026".
std::string formatDateLong(Locale l, const DateTime& d);
// IT 24h "21:37", EN 12h "9:37 PM". withSeconds appends ":05".
std::string formatTime(Locale l, const DateTime& d, bool withSeconds = false);
std::string formatDateTime(Locale l, const DateTime& d);  // short date + time

}  // namespace lumen::i18n
