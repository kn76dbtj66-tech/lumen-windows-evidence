#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::help {

enum class Locale {
    it,
    en
};

struct Version {
    int major{0};
    int minor{0};
    int patch{0};

    constexpr bool is_older_than(const Version& other) const noexcept {
        if (major != other.major) {
            return major < other.major;
        }
        if (minor != other.minor) {
            return minor < other.minor;
        }
        return patch < other.patch;
    }

    constexpr bool operator==(const Version&) const noexcept = default;
};

struct Topic {
    std::string title_it;
    std::string body_it;
    std::string title_en;
    std::string body_en;
    std::vector<std::string> related_topics;
    std::string manual_citation;
    Version reviewed_for;
};

enum class Scope {
    none,
    control,
    panel,
    workspace
};

struct Context {
    std::string control_id;
    std::string panel_id;
};

struct LookupResult {
    const Topic* topic{nullptr};
    Scope source{Scope::none};
    std::string key;

    explicit operator bool() const noexcept {
        return topic != nullptr;
    }
};

struct SearchResult {
    Scope source{Scope::none};
    std::string key;
    const Topic* topic{nullptr};
};

struct CoverageReport {
    std::size_t control_count{0};
    std::size_t covered_count{0};
    std::vector<std::string> missing_controls;
    std::vector<std::string> unknown_control_topics;
    std::vector<std::string> duplicate_controls;

    double coverage_percent() const noexcept;
};

struct StaleTopic {
    Scope source{Scope::none};
    std::string key;
    Version reviewed_for;
};

inline constexpr std::string_view workspace_topic_key{"workspace"};

class TopicRegistry {
public:
    bool set_control_topic(std::string control_id, Topic topic);
    bool set_panel_topic(std::string panel_id, Topic topic);
    void set_workspace_topic(Topic topic);

    const Topic* control_topic(const std::string& control_id) const noexcept;
    const Topic* panel_topic(const std::string& panel_id) const noexcept;
    const Topic* workspace_topic() const noexcept;

    LookupResult lookup(const Context& context) const;
    const Topic* find_topic(const std::string& key) const noexcept;

    // Searches identifiers, both locales, related-topic keys and citations.
    // Case folding is deterministic for ASCII letters; UTF-8 bytes are preserved.
    std::vector<SearchResult> search(const std::string& query) const;

    CoverageReport audit_coverage(
        const std::vector<std::string>& control_ids) const;

    std::vector<StaleTopic> stale_topics(
        const Version& current_version) const;

private:
    std::map<std::string, Topic> control_topics_;
    std::map<std::string, Topic> panel_topics_;
    std::optional<Topic> workspace_topic_;
};

const std::string& title_for(const Topic& topic, Locale locale) noexcept;
const std::string& body_for(const Topic& topic, Locale locale) noexcept;

}  // namespace lumen::help
