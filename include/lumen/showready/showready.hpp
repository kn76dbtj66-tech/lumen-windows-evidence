#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::showready {

enum class Status { Pending, Pass, Warn, Fail };
enum class ItemSort { Id, Label, Status };
enum class FixtureSort { Id, Name };

inline constexpr bool kPhysicalOutputEnabled = false;

struct ChecklistItem {
    std::string id;
    std::string label;
    bool critical{true};
    Status status{Status::Pending};
    std::string detail;

    bool operator==(const ChecklistItem&) const = default;
};

struct Fixture {
    std::string id;
    std::string name;
    std::vector<std::string> tags;
    bool tested{false};

    bool operator==(const Fixture&) const = default;
};

struct Show {
    std::string id;
    std::string name;
    bool demoMode{true};
    std::vector<ChecklistItem> items;
    std::vector<Fixture> fixtures;

    bool operator==(const Show&) const = default;
};

struct Evaluation {
    bool ready{false};
    std::size_t pass{0};
    std::size_t warn{0};
    std::size_t fail{0};
    std::size_t pending{0};
    std::vector<std::string> blockers;
    std::vector<std::string> warnings;
};

struct ItemQuery {
    std::string text{};
    std::optional<Status> status{};
    std::optional<bool> critical{};
    ItemSort sortBy{ItemSort::Id};
    bool descending{false};
};

struct FixtureQuery {
    std::string text{};
    std::optional<bool> tested{};
    FixtureSort sortBy{FixtureSort::Name};
    bool descending{false};
};

std::vector<ChecklistItem> standardChecklist();
std::string_view statusName(Status status) noexcept;
bool parseStatus(std::string_view text, Status& status) noexcept;
bool isValidShow(const Show& show);
Evaluation evaluate(const Show& show);

// Empty output means the show is invalid. The format is deterministic and local.
std::string encode(const Show& show);
bool decode(std::string_view data, Show& output);

class Registry {
public:
    Registry();

    bool upsertShow(Show show);
    bool eraseShow(std::string_view id);
    Show* find(std::string_view id) noexcept;
    const Show* find(std::string_view id) const noexcept;

    bool setItemStatus(std::string_view showId,
                       std::string_view itemId,
                       Status status,
                       std::string detail = {});

    bool mergeFixtures(std::string_view showId,
                       const std::vector<Fixture>& fixtures);

    bool setTemplate(std::string name, std::vector<ChecklistItem> items);
    bool applyTemplate(std::string_view showId, std::string_view name);
    bool savePreset(std::string name, std::vector<ChecklistItem> items);
    bool applyPreset(std::string_view showId, std::string_view name);

    std::vector<Show> searchShows(std::string_view text = {},
                                 bool descending = false) const;
    std::vector<ChecklistItem> searchItems(std::string_view showId,
                                           const ItemQuery& query = {}) const;
    std::vector<Fixture> searchFixtures(std::string_view showId,
                                        const FixtureQuery& query = {}) const;

private:
    std::map<std::string, Show, std::less<>> shows_;
    std::map<std::string, std::vector<ChecklistItem>, std::less<>> templates_;
    std::map<std::string, std::vector<ChecklistItem>, std::less<>> presets_;
};

}  // namespace lumen::showready
