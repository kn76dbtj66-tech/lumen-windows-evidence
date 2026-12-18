#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::winstall {

struct Component {
    std::string id;
    std::string name;
    bool selected{true};

    bool operator==(const Component&) const = default;
};

struct FileEntry {
    std::string source;
    std::string destination;
    std::string component;
    bool required{true};

    bool operator==(const FileEntry&) const = default;
};

struct Shortcut {
    std::string name;
    std::string target;
    std::string arguments;
    std::string working_directory;
    std::string component;

    bool operator==(const Shortcut&) const = default;
};

struct Manifest {
    std::string product_id;
    std::string product_name;
    std::string version;
    std::string install_directory;
    std::vector<Component> components;
    std::vector<FileEntry> files;
    std::vector<Shortcut> shortcuts;

    bool operator==(const Manifest&) const = default;
};

bool validate_manifest(const Manifest& manifest, std::string* error = nullptr);

// Encoding uses the versioned, deterministic LUMEN-WINSTALL text format.
// Throws std::invalid_argument when the manifest is invalid.
std::string encode_manifest(const Manifest& manifest);

// On failure, leaves `out` unchanged and optionally fills `error`.
bool decode_manifest(std::string_view text, Manifest& out,
                     std::string* error = nullptr);

enum class PlanAction {
    create_directory,
    copy_file,
    create_shortcut,
    register_installation,
    remove_file,
    remove_shortcut,
    remove_registration
};

struct PlanStep {
    PlanAction action{};
    std::string subject;
    std::string detail;

    bool operator==(const PlanStep&) const = default;
};

struct Plan {
    bool valid{false};
    std::vector<PlanStep> steps;
    std::string error;
};

std::string_view plan_action_name(PlanAction action);

Plan make_install_plan(const Manifest& manifest);
Plan make_upgrade_plan(const Manifest& installed, const Manifest& desired);
Plan make_uninstall_plan(const Manifest& installed);

enum class SigningTaskId {
    confirm_certificate_identity,
    record_artifact_digest,
    apply_signature_externally,
    verify_signature_externally,
    review_timestamp_policy
};

enum class SigningTaskStatus {
    pending,
    recorded,
    checked
};

struct SigningTask {
    SigningTaskId id{};
    SigningTaskStatus status{SigningTaskStatus::pending};
    std::string label;

    bool operator==(const SigningTask&) const = default;
};

struct SigningChecklist {
    bool model_only{true};
    bool real_signing_performed{false};
    std::array<SigningTask, 5> tasks{};
};

SigningChecklist make_signing_checklist();

}  // namespace lumen::winstall
