#include "lumen/showready/showready.hpp"

#include <algorithm>
#include <utility>

namespace lumen::showready {
namespace {

bool validStatus(Status status) noexcept {
    switch (status) {
        case Status::Pending:
        case Status::Pass:
        case Status::Warn:
        case Status::Fail:
            return true;
    }
    return false;
}

int statusRank(Status status) noexcept {
    switch (status) {
        case Status::Pending:
            return 0;
        case Status::Pass:
            return 1;
        case Status::Warn:
            return 2;
        case Status::Fail:
            return 3;
    }
    return 0;
}

std::string folded(std::string_view text) {
    std::string result(text);
    for (char& ch : result) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return result;
}

bool contains(std::string_view value, std::string_view query) {
    if (query.empty()) {
        return true;
    }
    return folded(value).find(folded(query)) != std::string::npos;
}

bool validItems(const std::vector<ChecklistItem>& items) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].id.empty() || items[i].label.empty() ||
            !validStatus(items[i].status)) {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (items[i].id == items[j].id) {
                return false;
            }
        }
    }
    return true;
}

bool validFixture(const Fixture& fixture, bool requireName = true) {
    if (fixture.id.empty() || (requireName && fixture.name.empty())) {
        return false;
    }
    for (std::size_t i = 0; i < fixture.tags.size(); ++i) {
        if (fixture.tags[i].empty()) {
            return false;
        }
    }
    return true;
}

void normalizeTags(std::vector<std::string>& tags) {
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

void normalizeItems(std::vector<ChecklistItem>& items) {
    std::sort(items.begin(), items.end(), [](const ChecklistItem& left,
                                             const ChecklistItem& right) {
        return left.id < right.id;
    });
}

void normalizeShow(Show& show) {
    normalizeItems(show.items);
    for (Fixture& fixture : show.fixtures) {
        normalizeTags(fixture.tags);
    }
    std::sort(show.fixtures.begin(), show.fixtures.end(),
              [](const Fixture& left, const Fixture& right) {
                  return left.id < right.id;
              });
}

bool showMatches(const Show& show, std::string_view query) {
    if (contains(show.id, query) || contains(show.name, query)) {
        return true;
    }
    for (const ChecklistItem& item : show.items) {
        if (contains(item.id, query) || contains(item.label, query) ||
            contains(item.detail, query)) {
            return true;
        }
    }
    for (const Fixture& fixture : show.fixtures) {
        if (contains(fixture.id, query) || contains(fixture.name, query)) {
            return true;
        }
        for (const std::string& tag : fixture.tags) {
            if (contains(tag, query)) {
                return true;
            }
        }
    }
    return false;
}

bool itemMatches(const ChecklistItem& item, std::string_view query) {
    return contains(item.id, query) || contains(item.label, query) ||
           contains(item.detail, query);
}

bool fixtureMatches(const Fixture& fixture, std::string_view query) {
    if (contains(fixture.id, query) || contains(fixture.name, query)) {
        return true;
    }
    for (const std::string& tag : fixture.tags) {
        if (contains(tag, query)) {
            return true;
        }
    }
    return false;
}

bool primaryLess(std::string_view left,
                 std::string_view right,
                 bool descending) {
    const std::string foldedLeft = folded(left);
    const std::string foldedRight = folded(right);
    if (foldedLeft == foldedRight) {
        return false;
    }
    return descending ? foldedLeft > foldedRight : foldedLeft < foldedRight;
}

int hexValue(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

std::string escapeField(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char ch : value) {
        if (ch == '%' || ch == '|' || ch == '\n' || ch == '\r' || ch == ',') {
            result.push_back('%');
            result.push_back(hex[ch >> 4U]);
            result.push_back(hex[ch & 0x0FU]);
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

bool unescapeField(std::string_view value, std::string& output) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) {
            return false;
        }
        const int high = hexValue(value[i + 1]);
        const int low = hexValue(value[i + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    output = std::move(result);
    return true;
}

std::vector<std::string_view> splitFields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = line.find('|', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
}

bool parseBool(std::string_view value, bool& result) noexcept {
    if (value == "0") {
        result = false;
        return true;
    }
    if (value == "1") {
        result = true;
        return true;
    }
    return false;
}

bool decodeTags(std::string_view value, std::vector<std::string>& tags) {
    if (value.empty()) {
        tags.clear();
        return true;
    }
    std::vector<std::string> decoded;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = value.find(',', start);
        const std::string_view rawTag =
            end == std::string_view::npos ? value.substr(start)
                                          : value.substr(start, end - start);
        std::string tag;
        if (!unescapeField(rawTag, tag) || tag.empty()) {
            return false;
        }
        decoded.push_back(std::move(tag));
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    normalizeTags(decoded);
    tags = std::move(decoded);
    return true;
}

void applyChecklist(std::vector<ChecklistItem>& target,
                    const std::vector<ChecklistItem>& source,
                    bool preserveState) {
    std::vector<ChecklistItem> result = source;
    if (preserveState) {
        for (ChecklistItem& item : result) {
            const auto old = std::find_if(
                target.begin(), target.end(),
                [&item](const ChecklistItem& current) {
                    return current.id == item.id;
                });
            if (old != target.end()) {
                item.status = old->status;
                item.detail = old->detail;
            }
        }
    }
    normalizeItems(result);
    target = std::move(result);
}

}  // namespace

std::vector<ChecklistItem> standardChecklist() {
    return {
        {"patch_complete", "Patch complete", true, Status::Pending, {}},
        {"universes_mapped", "Universes mapped", true, Status::Pending, {}},
        {"output_enable_state", "Output enable state", true, Status::Pending,
         {}},
        {"grand_master_blackout_state", "Grand master and blackout state",
         true, Status::Pending, {}},
        {"backup_saved", "Backup saved", true, Status::Pending, {}},
        {"fixtures_tested", "Fixtures tested", true, Status::Pending, {}},
        {"timecode_source", "Timecode source", false, Status::Pending, {}},
        {"audio_input", "Audio input", false, Status::Pending, {}},
        {"director_mode_armed", "Director mode armed", false, Status::Pending,
         {}},
    };
}

std::string_view statusName(Status status) noexcept {
    switch (status) {
        case Status::Pending:
            return "pending";
        case Status::Pass:
            return "pass";
        case Status::Warn:
            return "warn";
        case Status::Fail:
            return "fail";
    }
    return "pending";
}

bool parseStatus(std::string_view text, Status& status) noexcept {
    if (text == "pending") {
        status = Status::Pending;
    } else if (text == "pass") {
        status = Status::Pass;
    } else if (text == "warn") {
        status = Status::Warn;
    } else if (text == "fail") {
        status = Status::Fail;
    } else {
        return false;
    }
    return true;
}

bool isValidShow(const Show& show) {
    if (show.id.empty() || show.name.empty() || !show.demoMode ||
        !validItems(show.items)) {
        return false;
    }
    for (std::size_t i = 0; i < show.fixtures.size(); ++i) {
        if (!validFixture(show.fixtures[i])) {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (show.fixtures[i].id == show.fixtures[j].id) {
                return false;
            }
        }
    }
    return true;
}

Evaluation evaluate(const Show& show) {
    Evaluation result;
    result.ready = show.demoMode;

    if (!show.demoMode) {
        result.blockers.push_back("demo_mode");
    }

    for (const ChecklistItem& item : show.items) {
        switch (item.status) {
            case Status::Pass:
                ++result.pass;
                break;
            case Status::Warn:
                ++result.warn;
                result.warnings.push_back(item.id);
                break;
            case Status::Fail:
                ++result.fail;
                if (!item.critical) {
                    result.warnings.push_back(item.id);
                }
                break;
            case Status::Pending:
                ++result.pending;
                if (!item.critical) {
                    result.warnings.push_back(item.id);
                }
                break;
            default:
                ++result.pending;
                break;
        }
        if (item.critical && item.status != Status::Pass) {
            result.ready = false;
            result.blockers.push_back(item.id);
        }
    }

    const std::vector<ChecklistItem> required = standardChecklist();
    for (const ChecklistItem& item : required) {
        if (!item.critical) {
            continue;
        }
        const auto found = std::find_if(
            show.items.begin(), show.items.end(),
            [&item](const ChecklistItem& existing) {
                return existing.id == item.id;
            });
        if (found == show.items.end()) {
            result.ready = false;
            ++result.pending;
            result.blockers.push_back(item.id);
        }
    }

    std::sort(result.blockers.begin(), result.blockers.end());
    result.blockers.erase(
        std::unique(result.blockers.begin(), result.blockers.end()),
        result.blockers.end());
    std::sort(result.warnings.begin(), result.warnings.end());
    result.warnings.erase(
        std::unique(result.warnings.begin(), result.warnings.end()),
        result.warnings.end());
    return result;
}

std::string encode(const Show& show) {
    if (!isValidShow(show)) {
        return {};
    }
    Show canonical = show;
    normalizeShow(canonical);

    std::string output = "LUMEN_SHOWREADY_V1\nSHOW|";
    output += escapeField(canonical.id);
    output.push_back('|');
    output += escapeField(canonical.name);
    output += "|1\n";

    for (const ChecklistItem& item : canonical.items) {
        output += "ITEM|";
        output += escapeField(item.id);
        output.push_back('|');
        output += escapeField(item.label);
        output.push_back('|');
        output += item.critical ? "1|" : "0|";
        output += statusName(item.status);
        output.push_back('|');
        output += escapeField(item.detail);
        output.push_back('\n');
    }

    for (const Fixture& fixture : canonical.fixtures) {
        output += "FIXTURE|";
        output += escapeField(fixture.id);
        output.push_back('|');
        output += escapeField(fixture.name);
        output += fixture.tested ? "|1|" : "|0|";
        for (std::size_t i = 0; i < fixture.tags.size(); ++i) {
            if (i != 0) {
                output.push_back(',');
            }
            output += escapeField(fixture.tags[i]);
        }
        output.push_back('\n');
    }
    return output;
}

bool decode(std::string_view data, Show& output) {
    const std::size_t headerEnd = data.find('\n');
    if (headerEnd == std::string_view::npos ||
        data.substr(0, headerEnd) != "LUMEN_SHOWREADY_V1") {
        return false;
    }

    Show candidate;
    bool hasShow = false;
    std::size_t start = headerEnd + 1;
    while (start < data.size()) {
        const std::size_t end = data.find('\n', start);
        std::string_view line =
            end == std::string_view::npos ? data.substr(start)
                                          : data.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            return false;
        }

        const std::vector<std::string_view> fields = splitFields(line);
        if (fields[0] == "SHOW") {
            bool demoMode = false;
            if (hasShow || fields.size() != 4 ||
                !unescapeField(fields[1], candidate.id) ||
                !unescapeField(fields[2], candidate.name) ||
                !parseBool(fields[3], demoMode) || !demoMode) {
                return false;
            }
            candidate.demoMode = true;
            hasShow = true;
        } else if (fields[0] == "ITEM") {
            ChecklistItem item;
            bool critical = false;
            if (!hasShow || fields.size() != 6 ||
                !unescapeField(fields[1], item.id) ||
                !unescapeField(fields[2], item.label) ||
                !parseBool(fields[3], critical) ||
                !parseStatus(fields[4], item.status) ||
                !unescapeField(fields[5], item.detail)) {
                return false;
            }
            item.critical = critical;
            candidate.items.push_back(std::move(item));
        } else if (fields[0] == "FIXTURE") {
            Fixture fixture;
            bool tested = false;
            if (!hasShow || fields.size() != 5 ||
                !unescapeField(fields[1], fixture.id) ||
                !unescapeField(fields[2], fixture.name) ||
                !parseBool(fields[3], tested) ||
                !decodeTags(fields[4], fixture.tags)) {
                return false;
            }
            fixture.tested = tested;
            candidate.fixtures.push_back(std::move(fixture));
        } else {
            return false;
        }

        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }

    if (!hasShow || !isValidShow(candidate)) {
        return false;
    }
    normalizeShow(candidate);
    output = std::move(candidate);
    return true;
}

Registry::Registry() {
    templates_.emplace("standard", standardChecklist());
}

bool Registry::upsertShow(Show show) {
    if (!isValidShow(show)) {
        return false;
    }
    normalizeShow(show);
    shows_.insert_or_assign(show.id, std::move(show));
    return true;
}

bool Registry::eraseShow(std::string_view id) {
    return shows_.erase(std::string(id)) != 0;
}

Show* Registry::find(std::string_view id) noexcept {
    const auto found = shows_.find(id);
    return found == shows_.end() ? nullptr : &found->second;
}

const Show* Registry::find(std::string_view id) const noexcept {
    const auto found = shows_.find(id);
    return found == shows_.end() ? nullptr : &found->second;
}

bool Registry::setItemStatus(std::string_view showId,
                             std::string_view itemId,
                             Status status,
                             std::string detail) {
    if (!validStatus(status)) {
        return false;
    }
    Show* show = find(showId);
    if (show == nullptr) {
        return false;
    }
    const auto item = std::find_if(
        show->items.begin(), show->items.end(),
        [itemId](const ChecklistItem& current) {
            return current.id == itemId;
        });
    if (item == show->items.end()) {
        return false;
    }
    item->status = status;
    item->detail = std::move(detail);
    return true;
}

bool Registry::mergeFixtures(std::string_view showId,
                             const std::vector<Fixture>& fixtures) {
    Show* existing = find(showId);
    if (existing == nullptr) {
        return false;
    }

    std::vector<Fixture> merged = existing->fixtures;
    for (const Fixture& incoming : fixtures) {
        if (!validFixture(incoming, false)) {
            return false;
        }
        const auto found = std::find_if(
            merged.begin(), merged.end(),
            [&incoming](const Fixture& current) {
                return current.id == incoming.id;
            });
        if (found == merged.end()) {
            if (incoming.name.empty()) {
                return false;
            }
            merged.push_back(incoming);
        } else {
            if (!incoming.name.empty()) {
                found->name = incoming.name;
            }
            found->tested = found->tested || incoming.tested;
            found->tags.insert(found->tags.end(), incoming.tags.begin(),
                               incoming.tags.end());
            normalizeTags(found->tags);
        }
    }

    Show candidate = *existing;
    candidate.fixtures = std::move(merged);
    normalizeShow(candidate);
    if (!isValidShow(candidate)) {
        return false;
    }
    existing->fixtures = std::move(candidate.fixtures);
    return true;
}

bool Registry::setTemplate(std::string name,
                           std::vector<ChecklistItem> items) {
    if (name.empty() || items.empty() || !validItems(items)) {
        return false;
    }
    normalizeItems(items);
    templates_.insert_or_assign(std::move(name), std::move(items));
    return true;
}

bool Registry::applyTemplate(std::string_view showId,
                             std::string_view name) {
    Show* show = find(showId);
    const auto found = templates_.find(name);
    if (show == nullptr || found == templates_.end()) {
        return false;
    }
    applyChecklist(show->items, found->second, true);
    return true;
}

bool Registry::savePreset(std::string name,
                          std::vector<ChecklistItem> items) {
    if (name.empty() || !validItems(items)) {
        return false;
    }
    normalizeItems(items);
    presets_.insert_or_assign(std::move(name), std::move(items));
    return true;
}

bool Registry::applyPreset(std::string_view showId,
                           std::string_view name) {
    Show* show = find(showId);
    const auto found = presets_.find(name);
    if (show == nullptr || found == presets_.end()) {
        return false;
    }
    applyChecklist(show->items, found->second, false);
    return true;
}

std::vector<Show> Registry::searchShows(std::string_view text,
                                        bool descending) const {
    std::vector<Show> result;
    for (const auto& entry : shows_) {
        if (showMatches(entry.second, text)) {
            result.push_back(entry.second);
        }
    }
    std::sort(result.begin(), result.end(),
              [descending](const Show& left, const Show& right) {
                  if (primaryLess(left.name, right.name, descending)) {
                      return true;
                  }
                  if (primaryLess(right.name, left.name, descending)) {
                      return false;
                  }
                  return left.id < right.id;
              });
    return result;
}

std::vector<ChecklistItem> Registry::searchItems(
    std::string_view showId, const ItemQuery& query) const {
    const Show* show = find(showId);
    if (show == nullptr) {
        return {};
    }

    std::vector<ChecklistItem> result;
    for (const ChecklistItem& item : show->items) {
        if (!itemMatches(item, query.text) ||
            (query.status.has_value() && item.status != *query.status) ||
            (query.critical.has_value() && item.critical != *query.critical)) {
            continue;
        }
        result.push_back(item);
    }

    std::sort(result.begin(), result.end(),
              [&query](const ChecklistItem& left,
                       const ChecklistItem& right) {
                  bool leftBefore = false;
                  bool rightBefore = false;
                  if (query.sortBy == ItemSort::Id) {
                      leftBefore = primaryLess(left.id, right.id,
                                               query.descending);
                      rightBefore = primaryLess(right.id, left.id,
                                                query.descending);
                  } else if (query.sortBy == ItemSort::Label) {
                      leftBefore = primaryLess(left.label, right.label,
                                               query.descending);
                      rightBefore = primaryLess(right.label, left.label,
                                                query.descending);
                  } else {
                      const int leftRank = statusRank(left.status);
                      const int rightRank = statusRank(right.status);
                      leftBefore = query.descending ? leftRank > rightRank
                                                    : leftRank < rightRank;
                      rightBefore = query.descending ? rightRank > leftRank
                                                     : rightRank < leftRank;
                  }
                  if (leftBefore) {
                      return true;
                  }
                  if (rightBefore) {
                      return false;
                  }
                  return left.id < right.id;
              });
    return result;
}

std::vector<Fixture> Registry::searchFixtures(
    std::string_view showId, const FixtureQuery& query) const {
    const Show* show = find(showId);
    if (show == nullptr) {
        return {};
    }

    std::vector<Fixture> result;
    for (const Fixture& fixture : show->fixtures) {
        if (!fixtureMatches(fixture, query.text) ||
            (query.tested.has_value() && fixture.tested != *query.tested)) {
            continue;
        }
        result.push_back(fixture);
    }

    std::sort(result.begin(), result.end(),
              [&query](const Fixture& left, const Fixture& right) {
                  const std::string_view leftKey =
                      query.sortBy == FixtureSort::Id ? left.id : left.name;
                  const std::string_view rightKey =
                      query.sortBy == FixtureSort::Id ? right.id : right.name;
                  if (primaryLess(leftKey, rightKey, query.descending)) {
                      return true;
                  }
                  if (primaryLess(rightKey, leftKey, query.descending)) {
                      return false;
                  }
                  return left.id < right.id;
              });
    return result;
}

}  // namespace lumen::showready
