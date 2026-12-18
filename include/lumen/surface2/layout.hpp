#pragma once
// LUMEN surface2 -- future-console layouts (depth layer over lumen::surface).
//
// Design/model only: descriptors, placements, power/bandwidth estimates and
// migration planning for consoles that do not exist yet. No USB/HID/socket
// access, no hardware output (AGENTS.md / SAFETY.md demo guard).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/surface/mapping.hpp"
#include "lumen/surface/surface.hpp"

namespace lumen::surface2 {

using surface::Binding;
using surface::ControlDescriptor;
using surface::ControlId;
using surface::ControlKind;
using surface::SurfaceDescriptor;

enum class ConsoleModel : std::uint8_t {
    One = 1,            // reference layout (legacy ids, surface::defaultConsoleDescriptor)
    Compact = 2,        // 4 executor columns, touring/backup desk
    Pro = 3,            // 16 executor columns, 16 encoders
    PlaybackWing = 4,   // faders/buttons only, attaches to a host console
    ProgrammerWing = 5, // encoders/jog/displays only
};
[[nodiscard]] const char* consoleModelName(ConsoleModel m);
[[nodiscard]] std::optional<ConsoleModel> consoleModelFromName(const std::string& name);

// Legacy ids are frozen for LUMEN One (101..618). Larger/newer surfaces use
// the extended zones so a 16-column desk never collides with transport ids.
enum class IdScheme : std::uint8_t { Legacy = 0, Extended = 1 };

struct LayoutSpec {
    ConsoleModel model = ConsoleModel::One;
    std::string name;
    int executorColumns = 8;
    int encoderCount = 8;
    int banks = 8;
    bool grandMaster = true;
    bool jogWheel = true;
    bool transport = true;       // GO/BACK/PAUSE/BLACKOUT/PAGE/CLEAR/SHIFT
    bool stripDisplays = true;   // one scribble strip per executor column
    bool mainDisplay = true;
    bool motorFaders = true;
    int faderTravelMm = 100;
    int encoderDetentsPerRev = 24;
    double widthMm = 720.0;
    double depthMm = 430.0;
    double massKg = 11.5;
    bool operator==(const LayoutSpec&) const = default;
};

[[nodiscard]] std::vector<LayoutSpec> layoutCatalog();
[[nodiscard]] std::optional<LayoutSpec> layoutSpec(ConsoleModel m);

// Build the descriptor a future console of this model would report at
// handshake. One returns the frozen reference descriptor verbatim.
[[nodiscard]] SurfaceDescriptor descriptorFor(ConsoleModel m);
[[nodiscard]] SurfaceDescriptor descriptorForSpec(const LayoutSpec& spec,
                                                  IdScheme scheme = IdScheme::Extended);

// Executor paging geometry: bank b, column c (both 0-based) -> executor no.
[[nodiscard]] int executorFor(int column, int bank, int columns);
[[nodiscard]] int bankForExecutor(int executor, int columns);    // -1 if invalid
[[nodiscard]] int columnForExecutor(int executor, int columns);  // -1 if invalid
[[nodiscard]] int pageCount(int executorTotal, int columns);

// ---------------------------------------------------------------------------
// Validation / diff / migration
// ---------------------------------------------------------------------------
enum class Severity : std::uint8_t { Info = 0, Warning = 1, Error = 2 };
struct LayoutIssue {
    std::string code;
    Severity severity = Severity::Warning;
    std::string message;
    ControlId controlId = surface::kInvalidControl;
    bool operator==(const LayoutIssue&) const = default;
};
[[nodiscard]] bool hasLayoutErrors(const std::vector<LayoutIssue>& issues);

// Structural + ergonomic checks beyond SurfaceDescriptor::validate():
// blackout/grand-master presence, ring/touch consistency, strip-per-column,
// bank capacity vs executor total, id-zone collisions.
[[nodiscard]] std::vector<LayoutIssue> validateLayout(const SurfaceDescriptor& d,
                                                      int executorTotal = 32);

struct DescriptorDiff {
    std::vector<ControlId> added;
    std::vector<ControlId> removed;
    std::vector<ControlId> changed;       // same id, different descriptor
    std::vector<ControlId> kindChanged;   // subset of changed: breaking
    [[nodiscard]] bool breaking() const { return !removed.empty() || !kindChanged.empty(); }
    [[nodiscard]] bool empty() const {
        return added.empty() && removed.empty() && changed.empty();
    }
};
[[nodiscard]] DescriptorDiff diffDescriptors(const SurfaceDescriptor& a,
                                             const SurfaceDescriptor& b);

// Role of a control independent of its numeric id, so bindings can migrate
// between console models (One -> Pro, Compact -> One, ...).
enum class ControlRole : std::uint8_t {
    ExecutorFader, GrandMaster, Encoder, ExecutorGo, ExecutorFlash,
    TransportGo, TransportBack, Pause, Blackout, PagePrev, PageNext,
    Clear, Shift, Jog, MainDisplay, StripDisplay, Other,
};
[[nodiscard]] const char* controlRoleName(ControlRole r);
[[nodiscard]] ControlRole inferRole(const ControlDescriptor& c);

struct MigrationResult {
    std::vector<Binding> remapped;
    std::vector<Binding> unmapped;  // role/index absent on the target surface
};
// Remap bindings by (role,index); bank/shift/curve/takeover/step preserved.
[[nodiscard]] MigrationResult migrateBindings(const std::vector<Binding>& bindings,
                                              const SurfaceDescriptor& from,
                                              const SurfaceDescriptor& to);

// ---------------------------------------------------------------------------
// Physical placement (for Stage-Designer-style previews / AI layout review)
// ---------------------------------------------------------------------------
enum class Zone : std::uint8_t { Playback, Programmer, Transport, Display, Master };
[[nodiscard]] const char* zoneName(Zone z);

struct ControlPlacement {
    ControlId controlId = surface::kInvalidControl;
    Zone zone = Zone::Playback;
    double xMm = 0.0;   // centre, origin bottom-left of the surface
    double yMm = 0.0;
    double widthMm = 20.0;
    double heightMm = 20.0;
    bool operator==(const ControlPlacement&) const = default;
};
[[nodiscard]] std::vector<ControlPlacement> placementsFor(const SurfaceDescriptor& d,
                                                          const LayoutSpec& spec);
[[nodiscard]] std::vector<LayoutIssue> validatePlacements(
    const std::vector<ControlPlacement>& placements, const LayoutSpec& spec);

// ---------------------------------------------------------------------------
// Power / link budgets (planning estimates, clearly not measurements)
// ---------------------------------------------------------------------------
struct PowerBudget {
    double idleWatts = 0.0;
    double peakWatts = 0.0;          // all motors slewing + full backlight
    double usbMilliampsAt5V = 0.0;   // peak draw if bus-powered
    bool needsExternalPsu = false;   // > 4.5 W (USB 3 bus budget, derated)
    int motorCount = 0;
    int ledCount = 0;
    int displayCount = 0;
};
[[nodiscard]] PowerBudget estimatePower(const SurfaceDescriptor& d,
                                        double backlight01 = 0.7);

struct LinkBudget {
    double eventsPerSecond = 0.0;    // worst-case operator input burst
    double feedbackPerSecond = 0.0;  // motor/ring/display refresh burst
    double hidReportsPerSecond = 0.0;
    double ethernetKbitPerSecond = 0.0;
    bool fitsUsbFullSpeed = false;   // 64 B reports, 1 ms interrupt interval
};
[[nodiscard]] LinkBudget estimateLink(const SurfaceDescriptor& d);

}  // namespace lumen::surface2
