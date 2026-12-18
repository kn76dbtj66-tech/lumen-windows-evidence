#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::relmat {

// Statuses are caller supplied. Readiness scoring never changes them.
enum class Status {
    planned,
    partial,
    implemented,
    verified,
    blocked,
    missing
};

struct Artifact {
    std::string id;
    std::string name;
    Status status{Status::planned};
    bool required{true};
    std::string evidence;

    bool operator==(const Artifact&) const = default;
};

struct ReleaseTarget {
    std::string platform;
    std::string architecture;
    std::string configuration;
    std::vector<Artifact> artifacts;

    // Collision-free key made from the three target fields.
    std::string key() const;
    bool operator==(const ReleaseTarget&) const = default;
};

// An empty target_key applies to every release target.
struct Blocker {
    std::string id;
    std::string target_key;
    std::string description;
    std::string owner;
    bool resolved{false};

    bool operator==(const Blocker&) const = default;
};

// An empty target_key applies to every release target.
struct SignOffGate {
    std::string id;
    std::string name;
    std::string target_key;
    bool required{true};
    bool signed_off{false};
    std::string signer;
    std::string evidence;

    bool operator==(const SignOffGate&) const = default;
};

struct ReleaseMatrix {
    std::string release;
    std::vector<ReleaseTarget> targets;
    std::vector<Blocker> blockers;
    std::vector<SignOffGate> gates;

    bool operator==(const ReleaseMatrix&) const = default;
};

struct ValidationResult {
    bool ok{false};
    std::string error;
};

struct EncodeResult {
    bool ok{false};
    std::string data;
    std::string error;
};

struct DecodeResult {
    bool ok{false};
    ReleaseMatrix matrix;
    std::string error;
};

std::string_view status_name(Status status) noexcept;
ValidationResult validate(const ReleaseMatrix& matrix);

// Required artifacts score: PLANNED 0, PARTIAL 25, IMPLEMENTED 50,
// VERIFIED 100; BLOCKED and MISSING score 0. Required pending gates and open
// blockers score 0. Optional artifacts and resolved blockers are excluded.
// A target with no applicable checks scores 100; a matrix with no targets 0.
unsigned readiness_percent(const ReleaseMatrix& matrix,
                           const ReleaseTarget& target);
unsigned readiness_percent(const ReleaseMatrix& matrix);

// Versioned, length-prefixed text encoding. Collection order is preserved.
EncodeResult encode(const ReleaseMatrix& matrix);
DecodeResult decode(std::string_view data);

} // namespace lumen::relmat
