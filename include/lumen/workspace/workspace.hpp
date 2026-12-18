#pragma once
// LUMEN workspace: onboarding flow, docking layouts (panels/tabs/multi-monitor),
// command palette, shortcut registry, themes/density/motion, accessibility,
// and versioned persistence. Pure model layer (no Qt): the UI renders this state.
//
// Demo mode is a hard invariant of this build: onboarding/persistence can never
// enable physical output. Sanitizers force it off and report the correction.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::workspace {
// F1 loader cap: workspace settings (themes/layouts/shortcuts) JSON;
// 4 MiB is generous headroom for a settings file.
inline constexpr std::uintmax_t kMaxWorkspaceSettingsFileBytes = 4u * 1024 * 1024;

// ---------------------------------------------------------------- onboarding
enum class FlowStep {
    Language, Experience, OriginConsole, Profile, Performance,
    Audio, Ai, DemoSafety, FirstProject, FixtureSetup, Review, Done
};
enum class Experience { FirstTime, Hobbyist, WorkingOperator, Designer, TouringProfessional };
enum class OriginConsole { None, TheatreDesk, LiveConsole, PcSoftware, Hybrid, Other };
enum class Role { Operator, Designer, Programmer, VenueTech, Student, Other };
enum class VenueKind { Club, Theatre, Concert, Corporate, Worship, Festival, Studio, Other };
enum class PerformanceTier { Auto, Low, Balanced, High, Ultra };
enum class AiAutonomy { Off, SuggestOnly, PreviewAndConfirm, AutoVirtualOnly };
enum class ProjectTemplate { Empty, ClubRig, TheatreRig, ConcertRig, FestivalRig, DemoShow };
enum class FixtureSource { DemoRig, ImportLibrary, ManualPatch, Empty };

const char* toString(FlowStep s);
const char* toString(Experience e);
const char* toString(OriginConsole o);
const char* toString(PerformanceTier p);
const char* toString(AiAutonomy a);
std::optional<FlowStep> flowStepFromString(const std::string& s);

struct OnboardingFlow {
    FlowStep step = FlowStep::Language;
    bool completed = false;
    bool skippedOptional = false;
    std::vector<FlowStep> visited;          // resume/audit trail, no duplicates
    // Language
    std::string language = "it";            // BCP-47-ish: it, en, en-GB, de, es, fr
    bool followSystemLanguage = false;
    // Experience / origin
    Experience experience = Experience::FirstTime;
    OriginConsole origin = OriginConsole::None;
    std::string originDetail;               // free text, never used as syntax source
    bool importShortcutsFromOrigin = false; // maps to a generic scheme, no copied syntax
    // Profile
    std::string displayName;
    Role role = Role::Operator;
    VenueKind venue = VenueKind::Club;
    // Performance
    PerformanceTier performance = PerformanceTier::Auto;
    int targetFps = 60;                     // 15..240
    double renderScale = 1.0;               // 0.5..2.0
    bool gpuVisualizer = true;
    // Audio (analysis input only; no output routing here)
    bool audioAnalysisEnabled = true;
    std::string audioDeviceId;              // empty = system default
    int sampleRate = 48000;                 // 22050/32000/44100/48000/88200/96000/192000
    int bufferFrames = 512;                 // power of two, 64..4096
    int inputChannels = 2;                  // 1..64
    // AI (local only)
    bool aiDirectorEnabled = true;
    bool aiCopilotEnabled = true;
    AiAutonomy aiAutonomy = AiAutonomy::PreviewAndConfirm;
    bool teachFeedbackOptIn = false;        // local storage only, off by default
    // Demo safety (hard gate)
    bool demoAcknowledged = false;
    bool physicalOutputEnabled = false;     // HARD: sanitize() forces false
    // First project + fixtures
    std::string projectName;
    ProjectTemplate projectTemplate = ProjectTemplate::DemoShow;
    FixtureSource fixtureSource = FixtureSource::DemoRig;
    int plannedFixtures = 24;               // 0..10000
    int plannedUniverses = 2;               // 1..256 (virtual in demo mode)

    [[nodiscard]] bool isOptional(FlowStep s) const;
    [[nodiscard]] std::vector<std::string> validateStep(FlowStep s) const;
    [[nodiscard]] std::vector<std::string> validateAll() const;
    [[nodiscard]] bool canAdvance(std::string* reason = nullptr) const;
    bool advance();                         // false when current step invalid
    bool back();
    bool skip();                            // optional steps only; never DemoSafety
    bool goTo(FlowStep s);                  // only to visited or next step
    void reset();
    [[nodiscard]] double progress01() const;
    std::vector<std::string> sanitize();    // clamps + demo invariant; returns corrections
    [[nodiscard]] std::string toJson() const;
    static OnboardingFlow fromJson(const std::string& text, std::string* error = nullptr);
};

// Derived first-run recommendations (deterministic; also the AI "suggest" hook:
// previewable, carries rationale+confidence, applied only by explicit caller).
struct WorkspaceRecommendation {
    std::string layoutPreset;      // programming/live/stage-design/audio-ai/minimal
    std::string shortcutScheme;    // lumen/theatre/live/pc
    std::string density;           // compact/comfortable/touch
    std::string themeId;
    PerformanceTier performance = PerformanceTier::Balanced;
    double confidence = 0.0;       // 0..1
    std::vector<std::string> rationale;
};
WorkspaceRecommendation recommendWorkspace(const OnboardingFlow& flow);

// ------------------------------------------------------------------- layout
struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Rect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
    [[nodiscard]] double area() const { return w > 0 && h > 0 ? w * h : 0; }
    [[nodiscard]] bool contains(double px, double py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
    [[nodiscard]] Rect intersection(const Rect& o) const;
    [[nodiscard]] Rect clampedWithin(const Rect& bounds) const; // keeps size when possible
};

enum class PanelKind {
    Stage3D, Stage2D, FixtureGrid, Programmer, Playback, CueList, Effects,
    AudioAnalysis, AiDirector, Copilot, Inspector, FixtureBrowser, Timeline,
    OutputMonitor, CommandLine, Patch, Groups, Presets, Help, Custom
};
enum class DockArea { Left, Right, Top, Bottom, Center, Floating, Hidden };
const char* toString(PanelKind k);
const char* toString(DockArea a);
std::optional<PanelKind> panelKindFromString(const std::string& s);
std::optional<DockArea> dockAreaFromString(const std::string& s);
bool panelKindIsSingleton(PanelKind k); // e.g. one Programmer; Custom/Stage may repeat

struct Monitor {
    std::string id;                 // stable, e.g. "mon-0"
    std::string name;
    Rect geometry{0, 0, 1920, 1080};
    double scaleFactor = 1.0;       // 0.5..4
    bool primary = false;
};
struct Panel {
    std::string id;
    PanelKind kind = PanelKind::Custom;
    std::string title;
    DockArea area = DockArea::Center;
    std::string tabGroupId;         // empty = standalone in its area
    std::string monitorId;          // for Floating / detached windows
    Rect floatingRect{120, 120, 720, 480};
    double sizeFraction = 0.25;     // share of its dock area, normalized on repair
    double minWidth = 180, minHeight = 120;
    bool visible = true;
    bool pinned = false;            // survives "close others"/preset cleanup
    bool locked = false;            // cannot move/close until unlocked
};
struct TabGroup {
    std::string id;
    DockArea area = DockArea::Center;
    std::vector<std::string> panelIds; // tab order
    std::string activePanelId;
};
struct WindowPlacement {
    std::string id;                 // "main" or detached window id
    std::string monitorId;
    Rect rect{0, 0, 1600, 950};
    bool maximized = false;
    bool fullscreen = false;
};

struct Layout {
    std::string id;
    std::string name;
    std::vector<Monitor> monitors;
    std::vector<WindowPlacement> windows;
    std::vector<Panel> panels;
    std::vector<TabGroup> tabGroups;
    std::string activePanelId;
    bool builtIn = false;           // presets: not deletable, duplicable

    Panel* findPanel(const std::string& id);
    [[nodiscard]] const Panel* findPanel(const std::string& id) const;
    TabGroup* findTabGroup(const std::string& id);
    [[nodiscard]] const Monitor* findMonitor(const std::string& id) const;
    [[nodiscard]] const Monitor* primaryMonitor() const;

    // Returns panel id, or empty + error. Singleton kinds return existing id.
    std::string addPanel(Panel panel, std::string* error = nullptr);
    bool removePanel(const std::string& id, std::string* error = nullptr); // locked/pinned guard optional
    bool movePanel(const std::string& id, DockArea area, const std::string& tabGroupId = {});
    bool floatPanel(const std::string& id, const std::string& monitorId, Rect rect);
    bool dockPanel(const std::string& id, DockArea area); // from Floating/Hidden
    bool setPanelVisible(const std::string& id, bool visible);
    bool activatePanel(const std::string& id);            // also activates its tab
    bool reorderTab(const std::string& tabGroupId, const std::string& panelId, std::size_t newIndex);
    bool resizePanel(const std::string& id, double sizeFraction); // renormalizes area
    bool assignWindowToMonitor(const std::string& windowId, const std::string& monitorId);
    [[nodiscard]] std::vector<const Panel*> panelsInArea(DockArea area) const;
    [[nodiscard]] std::vector<std::string> validate() const; // human-readable problems
    std::vector<std::string> repair();  // fix orphans/dupes/active/fractions/rects; returns fixes
    [[nodiscard]] std::string toJson() const;
    static Layout fromJson(const std::string& text, std::string* error = nullptr);
};

Layout makePresetLayout(const std::string& presetId); // programming/live/stage-design/audio-ai/minimal/dual-monitor
std::vector<std::string> presetLayoutIds();

struct LayoutStore {
    std::vector<Layout> layouts;
    std::string activeLayoutId;
    LayoutStore();                                       // seeded with presets, programming active
    Layout* find(const std::string& id);
    [[nodiscard]] const Layout* find(const std::string& id) const;
    [[nodiscard]] Layout* active();
    bool save(Layout layout, std::string* error = nullptr); // insert or replace by id (not built-in)
    bool activate(const std::string& id);
    bool remove(const std::string& id, std::string* error = nullptr); // built-in/active guards
    std::string duplicate(const std::string& id, const std::string& newName, std::string* error = nullptr);
    bool rename(const std::string& id, const std::string& newName);
    [[nodiscard]] std::string exportJson(const std::string& id) const; // single layout, shareable
    bool importJson(const std::string& text, std::string* error = nullptr); // new id on collision
    [[nodiscard]] std::string toJson() const;
    static LayoutStore fromJson(const std::string& text, std::string* error = nullptr);
};

// ----------------------------------------------------------------- commands
struct Command {
    std::string id;                 // "playback.go", "layout.save", ...
    std::string title;
    std::string category;           // Playback, Layout, Fixtures, AI, Help...
    std::vector<std::string> keywords;
    bool enabled = true;
    bool requiresConfirmation = false; // destructive / show-critical
    bool demoSafe = true;              // false = unavailable in demo mode
};
struct CommandHit {
    const Command* command = nullptr;
    double score = 0;
    bool favorite = false;
    int useCount = 0;
};
struct CommandPalette {
    std::vector<Command> commands;
    std::vector<std::string> favorites;   // command ids, ordered
    std::vector<std::string> history;     // most recent first, capped
    std::vector<std::pair<std::string, int>> useCounts;
    bool demoMode = true;                 // hides/blocks demoSafe=false commands

    bool registerCommand(Command cmd, std::string* error = nullptr); // duplicate id rejected
    bool unregisterCommand(const std::string& id);
    bool setEnabled(const std::string& id, bool enabled);
    [[nodiscard]] const Command* find(const std::string& id) const;
    // Fuzzy subsequence + token/prefix scoring; empty query = favorites then recents
    // then alphabetical. Category filter optional. Disabled/demo-blocked excluded
    // unless includeUnavailable (for settings UI, marked by enabled flag).
    [[nodiscard]] std::vector<CommandHit> search(const std::string& query,
                                                 const std::string& category = {},
                                                 std::size_t limit = 30,
                                                 bool includeUnavailable = false) const;
    bool recordExecution(const std::string& id); // false if unknown/disabled/demo-blocked
    bool toggleFavorite(const std::string& id);
    [[nodiscard]] bool isFavorite(const std::string& id) const;
    void clearHistory();
    [[nodiscard]] std::string toJson() const;    // favorites/history/counts only
    void loadStateJson(const std::string& text); // tolerant of unknown ids
};
CommandPalette makeDefaultPalette(); // core LUMEN commands (original ids/titles)
double fuzzyScore(const std::string& query, const std::string& text); // 0 = no match

// ---------------------------------------------------------------- shortcuts
struct KeyChord {
    bool ctrl = false, alt = false, shift = false, meta = false;
    std::string key;                // normalized: "P", "F5", "Space", "Escape", "1"...
    bool operator==(const KeyChord& o) const {
        return ctrl == o.ctrl && alt == o.alt && shift == o.shift && meta == o.meta && key == o.key;
    }
    [[nodiscard]] bool empty() const { return key.empty(); }
    [[nodiscard]] std::string toString() const; // "Ctrl+Shift+P"
    static std::optional<KeyChord> parse(const std::string& text, std::string* error = nullptr);
    [[nodiscard]] bool isReserved() const;      // OS-level: Alt+F4, Ctrl+Alt+Delete, Meta+L...
};
enum class ShortcutContext { Global, Programmer, Live, Stage, TextInput, Dialog };
const char* toString(ShortcutContext c);
std::optional<ShortcutContext> shortcutContextFromString(const std::string& s);

struct ShortcutBinding {
    std::string commandId;
    KeyChord chord;
    ShortcutContext context = ShortcutContext::Global;
    bool userOverride = false;
};
struct ShortcutConflict {
    KeyChord chord;
    ShortcutContext context = ShortcutContext::Global;
    std::vector<std::string> commandIds;
};
struct ShortcutRegistry {
    std::string scheme = "lumen";   // lumen/theatre/live/pc (generic layouts)
    std::vector<ShortcutBinding> bindings;

    // Rejects reserved chords and same-context conflicts (unless replace=true,
    // which unbinds the conflicting command in that context).
    bool bind(const std::string& commandId, KeyChord chord,
              ShortcutContext context = ShortcutContext::Global,
              bool replace = false, std::string* error = nullptr);
    bool unbind(const std::string& commandId, ShortcutContext context = ShortcutContext::Global);
    void unbindAll(const std::string& commandId);
    [[nodiscard]] std::optional<std::string> lookup(const KeyChord& chord,
                                                    ShortcutContext context) const;
    // Context resolution: specific context wins over Global; TextInput suppresses
    // plain (unmodified) Global keys so typing never triggers show commands.
    [[nodiscard]] std::optional<std::string> resolve(const KeyChord& chord,
                                                     ShortcutContext activeContext) const;
    [[nodiscard]] std::vector<ShortcutBinding> bindingsFor(const std::string& commandId) const;
    [[nodiscard]] std::vector<ShortcutConflict> conflicts() const;
    void applyScheme(const std::string& schemeId); // resets non-override bindings
    void resetToScheme();                          // drops user overrides too
    [[nodiscard]] std::string toJson() const;
    static ShortcutRegistry fromJson(const std::string& text, std::string* error = nullptr);
};
ShortcutRegistry makeDefaultShortcuts(const std::string& scheme = "lumen");

// ------------------------------------------------------- appearance & access
enum class Density { Compact, Comfortable, Touch };
enum class Motion { Full, Reduced, None };
enum class ColorVision { None, Protanopia, Deuteranopia, Tritanopia, Achromatopsia };
const char* toString(Density d);
const char* toString(Motion m);
std::optional<Density> densityFromString(const std::string& s);
std::optional<Motion> motionFromString(const std::string& s);

struct Theme {
    std::string id = "photon-dark";
    std::string name = "Photon Dark";
    std::string background = "#111318";   // Photon graphite
    std::string surface = "#1a1d26";
    std::string text = "#e8eaf2";
    std::string mutedText = "#9aa3b8";
    std::string accent = "#6366f1";       // electric indigo
    std::string accentAlt = "#22d3ee";    // cyan
    std::string danger = "#f43f5e";
    std::string warning = "#f59e0b";
    std::string ok = "#34d399";
    bool dark = true;
    [[nodiscard]] std::vector<std::string> validate() const; // hex + WCAG contrast warnings
};
std::vector<Theme> builtInThemes();       // photon-dark/light, photon-contrast, stage-red (night)
std::optional<Theme> themeById(const std::string& id);
bool isHexColor(const std::string& s);
double contrastRatio(const std::string& hexA, const std::string& hexB); // WCAG, 1..21; 0 if invalid

struct DensityMetrics {
    double rowHeightPx, paddingPx, fontScale, minTouchTargetPx, iconPx;
};
DensityMetrics metricsFor(Density d);
struct MotionProfile {
    Motion motion = Motion::Full;
    int transitionMs = 180, panelMs = 240, hoverMs = 90;
    bool parallax = true, animatedBeamsInUi = true;
};
MotionProfile motionProfileFor(Motion m);

struct AccessibilitySettings {
    double fontScale = 1.0;               // 0.8..2.0
    bool highContrast = false;
    ColorVision colorVision = ColorVision::None;
    bool colorSafeStatusIcons = true;     // never color-only status
    double focusRingWidthPx = 2.0;        // 1..6
    bool keyboardNavigation = true;
    bool screenReaderHints = false;
    int screenReaderVerbosity = 1;        // 0 terse, 1 normal, 2 verbose
    bool reduceMotion = false;
    bool reduceFlashing = true;           // strobe/flash UI guard, default on
    bool captionsForAudioCues = false;
    bool largeTargets = false;
    double cursorScale = 1.0;             // 1..3
    bool confirmDestructive = true;
    std::vector<std::string> sanitize();
    [[nodiscard]] std::string toJson() const;
    static AccessibilitySettings fromJson(const std::string& text, std::string* error = nullptr);
};

struct AppearanceSettings {
    std::string themeId = "photon-dark";
    Theme customTheme;                    // used when themeId == "custom"
    Density density = Density::Comfortable;
    Motion motion = Motion::Full;
    double uiScale = 1.0;                 // 0.75..2.0, multiplies density metrics
    bool showPanelTitles = true;
    bool showShortcutHints = true;
    std::vector<std::string> sanitize();
    [[nodiscard]] Theme effectiveTheme(const AccessibilitySettings& a11y) const;
    [[nodiscard]] MotionProfile effectiveMotion(const AccessibilitySettings& a11y) const;
    [[nodiscard]] DensityMetrics effectiveMetrics(const AccessibilitySettings& a11y) const;
    [[nodiscard]] std::string toJson() const;
    static AppearanceSettings fromJson(const std::string& text, std::string* error = nullptr);
};

// -------------------------------------------------------------- persistence
// Aggregate workspace state, versioned JSON. Unknown fields ignored on load
// (forward compatible); older versions migrated; demo invariant enforced.
struct WorkspaceSettings {
    static constexpr int kVersion = 2;
    OnboardingFlow onboarding;
    AppearanceSettings appearance;
    AccessibilitySettings accessibility;
    LayoutStore layouts;
    ShortcutRegistry shortcuts = makeDefaultShortcuts();
    CommandPalette palette = makeDefaultPalette();
    std::string lastProjectPath;
    std::vector<std::string> recentProjects; // most recent first, deduped, cap 12

    void touchRecentProject(const std::string& path);
    std::vector<std::string> sanitize();     // all sub-sanitizers + demo invariant
    [[nodiscard]] std::string toJson() const;
    static WorkspaceSettings fromJson(const std::string& text, std::string* error = nullptr);
    bool saveToFile(const std::string& path, std::string* error = nullptr) const; // atomic tmp+rename
    static WorkspaceSettings loadFromFile(const std::string& path, std::string* error = nullptr);
    // Apply onboarding recommendation (explicit user action; undoable by caller
    // keeping the previous settings copy). Returns applied summary lines.
    std::vector<std::string> applyRecommendation(const WorkspaceRecommendation& rec);
};

} // namespace lumen::workspace
