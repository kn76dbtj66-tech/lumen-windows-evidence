#pragma once
// Universe routing matrix: which logical universes go to which adapter
// outputs, with primary/backup/mirror roles and an advisory failover plan.
//
// Planning only: the matrix never sends a frame and never enables output.
// A plan says which routes *would* carry each universe given a snapshot of
// adapter health; hal::AdapterRegistry remains the only execution path and
// its per-adapter enable gate still applies to every route in the plan.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal2 {

enum class RouteRole { Primary, Backup, Mirror };
[[nodiscard]] const char* routeRoleName(RouteRole r);

// Mock snapshot of one adapter as the planner sees it. Callers build these
// from the HAL registry (or fabricate them in tests/previews).
struct AdapterEndpoint {
    std::string adapterId;
    hal::AdapterKind kind = hal::AdapterKind::VirtualDemo;
    int universeCount = 1;       // physical ports (serial kinds)
    bool connected = true;
    bool outputEnabled = false;  // informational: routing never flips this
    bool operator==(const AdapterEndpoint&) const = default;
};

struct Route {
    int logicalUniverse = 1;     // console universe, >= 1
    std::string adapterId;
    int address = 0;             // meaning per kind, see addressRangeFor()
    RouteRole role = RouteRole::Primary;
    int priority = 0;            // tie-break inside a role; higher wins
    bool enabled = true;         // route-level switch, NOT output enable
    std::string label;
    bool operator==(const Route&) const = default;
};

// Inclusive valid address range for a kind. Serial kinds address physical
// ports 0..universeCount-1; Art-Net a 15-bit Port-Address; sACN 1..63999;
// virtual demo slots 0..255.
[[nodiscard]] std::pair<int, int> addressRangeFor(hal::AdapterKind k, int universeCount);
[[nodiscard]] bool addressInRange(hal::AdapterKind k, int universeCount, int address);
// Human form: Art-Net "Net 0 / Sub 1 / Uni 2 (18)", sACN "sACN U18",
// serial "Port 1" (1-based for humans), virtual "Slot 3".
[[nodiscard]] std::string describeAddress(hal::AdapterKind k, int address);

struct RouteDecision {
    Route route;
    bool active = false;           // selected to carry the universe
    bool awaitingEnable = false;   // active, but adapter output still OFF
    std::string reason;            // why active / why suppressed
};

struct FailoverPlan {
    std::vector<RouteDecision> decisions;       // grouped by universe, best first
    std::vector<int> uncoveredUniverses;        // routed, but nothing can carry
    std::vector<int> singlePointOfFailure;      // covered, no backup/mirror
    std::vector<int> awaitingEnableUniverses;   // covered only by OFF adapters
    [[nodiscard]] std::vector<RouteDecision> activeFor(int logicalUniverse) const;
    [[nodiscard]] bool fullyCovered() const { return uncoveredUniverses.empty(); }
};

struct CoverageSummary {
    std::size_t universes = 0;
    std::size_t covered = 0;
    std::size_t uncovered = 0;
    std::size_t redundant = 0;        // backup or mirror also available
    std::size_t awaitingEnable = 0;
    std::size_t routes = 0;
    std::size_t activeRoutes = 0;
};

class RoutingMatrix {
public:
    // Structural checks only (universe >= 1, adapter id present, no exact
    // duplicate). Semantic checks need endpoints: see validate().
    bool addRoute(Route route, std::string* error = nullptr);
    bool removeRoute(const Route& route);
    // Remove every route of one adapter (e.g. adapter retired); returns count.
    std::size_t removeAdapterRoutes(const std::string& adapterId);
    void clear() { routes_.clear(); }

    // Route a run of universes onto consecutive addresses of one adapter.
    // Atomic: if any leg is structurally invalid or duplicates an existing
    // route, nothing is added. Returns legs added (0 on failure).
    int routeRange(int firstUniverse, int count, const std::string& adapterId,
                   int firstAddress, RouteRole role = RouteRole::Primary,
                   std::string* error = nullptr);

    [[nodiscard]] const std::vector<Route>& routes() const { return routes_; }
    [[nodiscard]] std::vector<Route> routesFor(int logicalUniverse) const;
    [[nodiscard]] std::vector<Route> routesForAdapter(const std::string& adapterId) const;
    [[nodiscard]] std::vector<int> universes() const;        // sorted, unique
    [[nodiscard]] std::vector<std::string> adaptersUsed() const;  // sorted, unique
    [[nodiscard]] std::size_t size() const { return routes_.size(); }
    [[nodiscard]] bool empty() const { return routes_.empty(); }

    // Semantic validation against endpoint snapshots: unknown adapters,
    // out-of-range addresses, one physical output claimed by two logical
    // universes, competing primaries, backup without primary, disconnected
    // or not-yet-enabled endpoints.
    [[nodiscard]] std::vector<Issue> validate(
        const std::vector<AdapterEndpoint>& endpoints) const;

    // Failover plan: per universe, the best connected primary carries it;
    // if none is connected the best backup is promoted; mirrors carry in
    // parallel whenever connected. Disabled routes and disconnected or
    // unknown adapters are suppressed with a reason. Output enable is
    // reported (awaitingEnable), never changed.
    [[nodiscard]] FailoverPlan plan(const std::vector<AdapterEndpoint>& endpoints) const;
    [[nodiscard]] CoverageSummary coverage(
        const std::vector<AdapterEndpoint>& endpoints) const;

    // Text grid: rows = universes, columns = adapters, cells like "P@0",
    // "B@18", "M@2", "-" for no route, suffix "!" when route disabled.
    [[nodiscard]] std::string toTextGrid() const;
    // Convert to HAL registry mappings (enabled routes only). The registry
    // still applies its own validation and enable gate on top.
    [[nodiscard]] std::vector<hal::UniverseMapping> toUniverseMappings() const;
private:
    std::vector<Route> routes_;
};

}  // namespace lumen::hal2
