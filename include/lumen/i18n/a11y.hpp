#pragma once
// LUMEN accessibility helpers (Qt-free): screen-reader label rules,
// localized control announcements, WCAG contrast math for Theme.qml.
// QML binding guidance lives in i18n/A11Y_AUDIT.md (Accessible.role/name,
// activeFocusOnTab, Keys handlers on the P* controls).
#include "lumen/i18n/i18n.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::i18n::a11y {

// Mirrors the QML Accessible.Role values LUMEN controls need.
enum class Role {
    Button, ToggleButton, CheckBox, Slider, SpinBox, TextField,
    Tab, TabList, List, ListItem, Heading, StaticText, Graphic,
    ProgressBar, Dialog, MenuItem, Link, Separator
};
const char* roleName(Role r);  // stable English id, e.g. "slider"
// Localized spoken role, from the string tables ("a11y.role.slider").
std::string roleLabel(const Translator& t, Role r);

struct Control {
    std::string id;            // e.g. "PageLive.grandMaster"
    Role role = Role::Button;
    std::string name;          // accessible name (already localized)
    std::string description;   // optional longer hint
    bool focusable = true;     // reachable by keyboard / switch control
    bool hasKeyboardAction = true;
    double widthPx = 0, heightPx = 0;  // 0 = unknown, skip target check
    std::optional<double> value;       // slider/spinbox/progress value
    std::string valueText;             // spoken value, e.g. "75 percento"
};

enum class IssueKind {
    MissingName,        // interactive control with empty accessible name
    RedundantRoleWord,  // name repeats the role ("Pulsante GO" on a button)
    NameTooLong,        // > 80 chars: screen readers truncate/annoy
    TrailingPunctuation,// name ends with '.' or ':' (announced verbatim)
    NotFocusable,       // interactive but not keyboard reachable
    NoKeyboardAction,   // focusable but Enter/Space/arrows do nothing
    TargetTooSmall,     // < 44x44 px (WCAG 2.5.8 AA minimum is 24, AAA 44)
    MissingValueText,   // value-bearing control without spoken value
    DuplicateName       // same name+role twice on one screen
};
const char* issueName(IssueKind k);

struct Issue {
    std::string controlId;
    IssueKind kind;
    std::string detail;
};

// Audit one screen's controls. `locale` selects redundant-role vocabulary.
std::vector<Issue> auditControls(const std::vector<Control>& controls, Locale locale);

// "Dimmer, cursore, 75 percento" / "Dimmer, slider, 75 percent".
// Uses a11y.announce.* keys; falls back to name+role if tables absent.
std::string announce(const Translator& t, const Control& c);
// Spoken percent for faders/encoders: "75 percento" / "75 percent".
std::string spokenPercent(const Translator& t, double fractionOrPercent,
                          bool isFraction = false);

// ------------------------------------------------------- component states
// S02.03 Photon states, mirrored by every qml/P*.qml control
// (hovered/pressedState/activeFocus/disabled/error/selected properties).
enum class ComponentState { Normal, Hover, Focus, Pressed, Disabled, Error, Selected };
const char* componentStateName(ComponentState s);  // "hover", "disabled", ...
// Localized spoken state from "component.state.*" / "a11y.state.*" keys.
std::string componentStateLabel(const Translator& t, ComponentState s);
// Priority when several states coincide (disabled > error > pressed >
// focus > hover > selected > normal): the state that must win visually
// and in the accessible description.
ComponentState resolveState(bool hovered, bool focused, bool pressed,
                            bool disabled, bool error, bool selected);

// ------------------------------------------------------------------ contrast
struct Rgb { std::uint8_t r = 0, g = 0, b = 0; };
std::optional<Rgb> parseHexColor(const std::string& hex);  // "#rgb"/"#rrggbb"
double relativeLuminance(Rgb c);                            // WCAG 2.x
double contrastRatio(Rgb a, Rgb b);                         // 1.0 .. 21.0
// WCAG AA: 4.5 normal text, 3.0 large text / UI components. AAA: 7 / 4.5.
bool meetsAA(double ratio, bool largeTextOrUi = false);
bool meetsAAA(double ratio, bool largeTextOrUi = false);

}  // namespace lumen::i18n::a11y
