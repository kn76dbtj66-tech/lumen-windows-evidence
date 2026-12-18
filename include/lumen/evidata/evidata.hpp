#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::evidata {

enum class Field {
    Id,
    Subject,
    Artifact,
    Locator,
    Note,
    Tags
};

std::string field_name(Field field);
bool parse_field(std::string_view name, Field& field);

struct EvidenceLink {
    std::string id;
    std::string subject;
    std::string artifact;
    std::string locator;
    std::string note;
    std::vector<std::string> tags;
    bool archived{false};

    friend bool operator==(const EvidenceLink&, const EvidenceLink&) = default;
};

struct Profile {
    std::string name;
    std::string query;
    std::string subject;
    std::vector<Field> scopes{
        Field::Id, Field::Subject, Field::Artifact,
        Field::Locator, Field::Note, Field::Tags
    };
    std::vector<std::string> required_tags;
    Field sort_by{Field::Id};
    bool ascending{true};
    bool include_archived{false};

    friend bool operator==(const Profile&, const Profile&) = default;
};

std::string encode_profile(const Profile& profile);
bool decode_profile(
    std::string_view text,
    Profile& profile,
    std::string* error = nullptr);

std::string encode_registry(const std::vector<EvidenceLink>& links);

struct DecodeResult {
    bool ok{false};
    std::string error;
    std::vector<EvidenceLink> links;
};

DecodeResult decode_registry(std::string_view text);

std::vector<EvidenceLink> search_links(
    const std::vector<EvidenceLink>& links,
    const Profile& profile);

struct AuditEntry {
    std::uint64_t sequence{0};
    std::string actor;
    std::string action;
    std::string record_id;
    std::string detail;
};

enum class ImportMode {
    Merge,
    Replace
};

struct ImportResult {
    bool ok{false};
    std::string error;
    std::size_t added{0};
    std::size_t updated{0};
    std::size_t removed{0};
};

class Registry {
public:
    bool put(
        EvidenceLink link,
        std::string_view actor,
        std::string* error = nullptr);
    bool erase(
        std::string_view id,
        std::string_view actor,
        std::string* error = nullptr);

    const EvidenceLink* find(std::string_view id) const;
    std::vector<EvidenceLink> list() const;
    std::vector<EvidenceLink> search(const Profile& profile) const;
    const std::vector<AuditEntry>& audit() const;

    std::string export_text() const;
    ImportResult import_text(
        std::string_view text,
        ImportMode mode,
        std::string_view actor);

private:
    void append_audit(
        std::string action,
        std::string record_id,
        std::string detail,
        std::string_view actor);

    std::map<std::string, EvidenceLink, std::less<>> records_;
    std::vector<AuditEntry> audit_;
};

class PresetBook {
public:
    bool save(std::string name, Profile profile, bool overwrite = false);
    bool erase(std::string_view name);
    const Profile* find(std::string_view name) const;
    bool apply(std::string_view name, Profile& target) const;
    std::vector<std::string> names() const;

private:
    std::map<std::string, Profile, std::less<>> presets_;
};

struct CiRules {
    bool require_locator{false};
    bool require_note{false};
    bool unique_artifacts{false};
    std::vector<std::string> required_subjects;
};

struct RuleViolation {
    std::string code;
    std::string record_id;
    std::string message;

    friend bool operator==(const RuleViolation&, const RuleViolation&) = default;
};

std::vector<RuleViolation> check_ci(
    const std::vector<EvidenceLink>& links,
    const CiRules& rules);

} // namespace lumen::evidata
