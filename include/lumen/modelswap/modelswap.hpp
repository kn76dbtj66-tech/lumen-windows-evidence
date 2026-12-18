#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::modelswap {

using Tick = std::uint64_t;

enum class Tier : std::uint8_t {
    compact,
    balanced,
    high_capacity
};

struct Descriptor {
    std::string id;
    std::string version;
    std::string checksum;
    std::uint64_t size_bytes{0};
    Tier tier{Tier::balanced};
};

struct Artifact {
    Descriptor descriptor;
    std::string payload;
};

struct SmokeEval {
    std::uint32_t cases_run{0};
    std::uint32_t cases_passed{0};
};

struct AuditEntry {
    Tick tick{0};
    std::string action;
    std::string model_id;
    std::string version;
    std::string detail;
};

std::string checksum_for(std::string_view bytes);

class Manager {
public:
    // Stores local artifact bytes and metadata; registration does not run inference.
    bool register_model(const Artifact& artifact);

    bool stage(std::string_view id, std::string_view version);

    // Requires matching checksum and size, a valid tier, and a passing smoke result.
    bool activate(const SmokeEval& smoke);

    bool rollback();

    void advance_clock(Tick ticks);
    Tick clock() const;

    std::optional<Descriptor> active() const;
    std::optional<Descriptor> previous() const;
    std::optional<Descriptor> staged() const;
    bool quarantined(std::string_view id, std::string_view version) const;

    std::vector<Descriptor> registry() const;
    std::vector<AuditEntry> audit_log() const;

private:
    static std::string key_for(std::string_view id, std::string_view version);
    static std::string validation_error(const Artifact& artifact,
                                        const SmokeEval& smoke);
    void record(std::string action, std::string model_id,
                std::string version, std::string detail);

    mutable std::mutex mutex_;
    std::map<std::string, Artifact> registry_;
    std::set<std::string> quarantined_;
    std::optional<std::string> staged_key_;
    std::optional<Descriptor> active_;
    std::optional<Descriptor> previous_;
    std::vector<AuditEntry> audit_;
    Tick virtual_tick_{0};
};

} // namespace lumen::modelswap
