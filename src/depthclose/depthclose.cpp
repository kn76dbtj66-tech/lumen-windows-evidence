#include "lumen/depthclose/depthclose.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace lumen::depthclose {
namespace {

constexpr std::array<MicroKind, 3> kKinds{
    MicroKind::Interaction, MicroKind::Data, MicroKind::Robustness};

bool valid_kind(MicroKind kind) {
    return kind == MicroKind::Interaction || kind == MicroKind::Data ||
           kind == MicroKind::Robustness;
}

bool valid_micro(const std::vector<MicroItem>& items) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].id.empty() || !valid_kind(items[i].kind)) return false;
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            if (items[i].kind == items[j].kind && items[i].id == items[j].id)
                return false;
        }
    }
    return true;
}

bool valid_row(const Row& row) {
    return !row.id.empty() && valid_micro(row.micro);
}

bool valid_template(const RowTemplate& row_template) {
    return !row_template.id.empty() && valid_micro(row_template.micro);
}

bool valid_budget(const PerfBudget& perf) {
    return perf.budget_defined && std::isfinite(perf.budget_ms) &&
           perf.budget_ms > 0.0;
}

bool valid_measurement(const PerfBudget& perf) {
    return perf.benchmarked && std::isfinite(perf.measured_ms) &&
           perf.measured_ms >= 0.0;
}

bool within_budget(const PerfBudget& perf) {
    return perf.within_budget && valid_budget(perf) &&
           valid_measurement(perf) && perf.measured_ms <= perf.budget_ms;
}

std::array<bool, 6> ai_flags(const AiHooks& ai) {
    return {ai.read, ai.suggest, ai.preview, ai.apply, ai.teach, ai.explain};
}

std::array<bool, 3> evidence_flags(const Evidence& evidence) {
    return {evidence.build, evidence.tests, evidence.screenshot};
}

std::pair<double, double> metrics(const Row& row) {
    double done = 0.0;
    double total = 15.0 + static_cast<double>(row.micro.size());

    for (MicroKind kind : kKinds) {
        bool found = false;
        bool group_done = true;
        for (const MicroItem& item : row.micro) {
            if (item.kind == kind) {
                found = true;
                group_done = group_done && item.complete;
                if (item.complete) done += 1.0;
            }
        }
        if (found && group_done) done += 1.0;
    }

    for (bool flag : ai_flags(row.ai))
        if (flag) done += 1.0;

    if (valid_budget(row.perf)) done += 1.0;
    if (valid_measurement(row.perf)) done += 1.0;
    if (within_budget(row.perf)) done += 1.0;

    for (bool flag : evidence_flags(row.evidence))
        if (flag) done += 1.0;

    return {done, total};
}

void add_gap(std::vector<Gap>& gaps, const std::string& section_id,
             const std::string& row_id, std::string item, GapState state) {
    gaps.push_back({section_id, row_id, std::move(item), state});
}

void add_sorted_unique(std::vector<std::string>& target,
                       const std::vector<std::string>& incoming) {
    target.insert(target.end(), incoming.begin(), incoming.end());
    std::sort(target.begin(), target.end());
    target.erase(std::unique(target.begin(), target.end()), target.end());
}

void merge_row(Row& target, const Row& incoming) {
    if (target.title.empty()) target.title = incoming.title;
    add_sorted_unique(target.tags, incoming.tags);

    for (const MicroItem& item : incoming.micro) {
        auto found = std::find_if(target.micro.begin(), target.micro.end(),
            [&](const MicroItem& current) {
                return current.kind == item.kind && current.id == item.id;
            });
        if (found == target.micro.end()) {
            target.micro.push_back(item);
        } else {
            if (found->title.empty()) found->title = item.title;
            found->complete = found->complete || item.complete;
        }
    }

    target.ai.read = target.ai.read || incoming.ai.read;
    target.ai.suggest = target.ai.suggest || incoming.ai.suggest;
    target.ai.preview = target.ai.preview || incoming.ai.preview;
    target.ai.apply = target.ai.apply || incoming.ai.apply;
    target.ai.teach = target.ai.teach || incoming.ai.teach;
    target.ai.explain = target.ai.explain || incoming.ai.explain;

    if (!target.perf.budget_defined && incoming.perf.budget_defined)
        target.perf.budget_ms = incoming.perf.budget_ms;
    if (!target.perf.benchmarked && incoming.perf.benchmarked)
        target.perf.measured_ms = incoming.perf.measured_ms;
    target.perf.budget_defined =
        target.perf.budget_defined || incoming.perf.budget_defined;
    target.perf.benchmarked =
        target.perf.benchmarked || incoming.perf.benchmarked;
    target.perf.within_budget =
        target.perf.within_budget || incoming.perf.within_budget;

    target.evidence.build = target.evidence.build || incoming.evidence.build;
    target.evidence.tests = target.evidence.tests || incoming.evidence.tests;
    target.evidence.screenshot =
        target.evidence.screenshot || incoming.evidence.screenshot;
}

Row as_row(const RowTemplate& source, std::string id) {
    Row row;
    row.id = std::move(id);
    row.title = source.title;
    row.tags = source.tags;
    row.micro = source.micro;
    row.ai = source.ai;
    row.perf = source.perf;
    row.evidence = source.evidence;
    return row;
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (unsigned char ch : text)
        result.push_back(static_cast<char>(std::tolower(ch)));
    return result;
}

bool contains_ci(std::string_view value, const std::string& needle) {
    return lower_ascii(value).find(needle) != std::string::npos;
}

bool has_tag(const std::vector<std::string>& tags, const std::string& needle) {
    return std::any_of(tags.begin(), tags.end(),
        [&](const std::string& tag) { return contains_ci(tag, needle); });
}

bool text_matches(const Section& section, const Row& row,
                  const std::string& needle) {
    if (needle.empty()) return true;
    if (contains_ci(section.id, needle) || contains_ci(section.title, needle) ||
        has_tag(section.tags, needle) || contains_ci(row.id, needle) ||
        contains_ci(row.title, needle) || has_tag(row.tags, needle))
        return true;
    return std::any_of(row.micro.begin(), row.micro.end(),
        [&](const MicroItem& item) {
            return contains_ci(item.id, needle) || contains_ci(item.title, needle);
        });
}

bool has_kind(const Row& row, MicroKind kind) {
    return std::any_of(row.micro.begin(), row.micro.end(),
        [&](const MicroItem& item) { return item.kind == kind; });
}

std::string escape(std::string_view input) {
    std::string result;
    for (char ch : input) {
        switch (ch) {
            case '\\': result += "\\\\"; break;
            case '\t': result += "\\t"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            default: result.push_back(ch); break;
        }
    }
    return result;
}

bool unescape(std::string_view input, std::string& output) {
    output.clear();
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] != '\\') {
            output.push_back(input[i]);
            continue;
        }
        if (++i == input.size()) return false;
        switch (input[i]) {
            case '\\': output.push_back('\\'); break;
            case 't': output.push_back('\t'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            default: return false;
        }
    }
    return true;
}

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = line.find('\t', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

bool parse_bool(std::string_view field, bool& value) {
    if (field == "0") {
        value = false;
        return true;
    }
    if (field == "1") {
        value = true;
        return true;
    }
    return false;
}

bool parse_double(std::string_view field, double& value) {
    try {
        const std::string owned(field);
        std::size_t used = 0;
        value = std::stod(owned, &used);
        return used == owned.size();
    } catch (const std::exception&) {
        return false;
    }
}

std::string number(double value) {
    if (std::isnan(value)) return "nan";
    if (std::isinf(value)) return value < 0.0 ? "-inf" : "inf";
    std::ostringstream stream;
    stream << std::setprecision(17) << value;
    return stream.str();
}

std::string bit(bool value) {
    return value ? "1" : "0";
}

void write_line(std::string& output, const std::vector<std::string>& fields) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) output.push_back('\t');
        output += escape(fields[i]);
    }
    output.push_back('\n');
}

std::vector<std::string> ordered_tags(const std::vector<std::string>& tags) {
    std::vector<std::string> result = tags;
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

std::vector<MicroItem> ordered_micro(const std::vector<MicroItem>& items) {
    std::vector<MicroItem> result = items;
    std::sort(result.begin(), result.end(),
        [](const MicroItem& left, const MicroItem& right) {
            if (left.kind != right.kind)
                return static_cast<int>(left.kind) < static_cast<int>(right.kind);
            return left.id < right.id;
        });
    return result;
}

bool parse_kind(std::string_view field, MicroKind& kind) {
    if (field == "interaction") kind = MicroKind::Interaction;
    else if (field == "data") kind = MicroKind::Data;
    else if (field == "robustness") kind = MicroKind::Robustness;
    else return false;
    return true;
}

}  // namespace

std::string_view kind_name(MicroKind kind) {
    switch (kind) {
        case MicroKind::Interaction: return "interaction";
        case MicroKind::Data: return "data";
        case MicroKind::Robustness: return "robustness";
    }
    return "unknown";
}

bool verified_ready(const Row& row) {
    for (MicroKind kind : kKinds) {
        bool found = false;
        for (const MicroItem& item : row.micro) {
            if (item.kind == kind) {
                found = true;
                if (!item.complete) return false;
            }
        }
        if (!found) return false;
    }
    for (bool flag : ai_flags(row.ai))
        if (!flag) return false;
    return valid_budget(row.perf) && valid_measurement(row.perf) &&
           within_budget(row.perf) && row.evidence.build &&
           row.evidence.tests && row.evidence.screenshot;
}

double closure(const Row& row) {
    const auto [done, total] = metrics(row);
    return total == 0.0 ? 0.0 : 100.0 * done / total;
}

bool Tracker::add_section(Section section) {
    if (section.id.empty()) return false;
    for (const auto& [key, row] : section.rows)
        if (key != row.id || !valid_row(row)) return false;
    const std::string id = section.id;
    return sections.emplace(id, std::move(section)).second;
}

bool Tracker::add_row(std::string_view section_id, Row row) {
    auto section = sections.find(section_id);
    if (section == sections.end() || !valid_row(row)) return false;
    const std::string id = row.id;
    return section->second.rows.emplace(id, std::move(row)).second;
}

bool Tracker::register_template(RowTemplate row_template) {
    if (!valid_template(row_template)) return false;
    const std::string id = row_template.id;
    return templates.emplace(id, std::move(row_template)).second;
}

bool Tracker::register_preset(Preset preset) {
    if (preset.id.empty()) return false;
    if (std::any_of(preset.template_ids.begin(), preset.template_ids.end(),
                    [](const std::string& id) { return id.empty(); }))
        return false;
    std::sort(preset.template_ids.begin(), preset.template_ids.end());
    preset.template_ids.erase(
        std::unique(preset.template_ids.begin(), preset.template_ids.end()),
        preset.template_ids.end());
    const std::string id = preset.id;
    return presets.emplace(id, std::move(preset)).second;
}

bool Tracker::apply_template(std::string_view section_id,
                             std::string_view template_id,
                             std::string_view row_id) {
    const auto found = templates.find(template_id);
    if (found == templates.end()) return false;
    const std::string id = row_id.empty() ? std::string(template_id)
                                          : std::string(row_id);
    return add_row(section_id, as_row(found->second, id));
}

bool Tracker::apply_preset(std::string_view section_id,
                           std::string_view preset_id) {
    auto section = sections.find(section_id);
    const auto preset = presets.find(preset_id);
    if (section == sections.end() || preset == presets.end()) return false;

    std::vector<Row> pending;
    for (const std::string& template_id : preset->second.template_ids) {
        const auto found = templates.find(template_id);
        if (found == templates.end() ||
            section->second.rows.find(template_id) != section->second.rows.end())
            return false;
        pending.push_back(as_row(found->second, template_id));
    }
    for (Row& row : pending) {
        const std::string id = row.id;
        section->second.rows.emplace(id, std::move(row));
    }
    return true;
}

const Section* Tracker::find_section(std::string_view id) const {
    const auto found = sections.find(id);
    return found == sections.end() ? nullptr : &found->second;
}

double Tracker::section_closure(std::string_view section_id) const {
    const auto found = sections.find(section_id);
    if (found == sections.end() || found->second.rows.empty()) return 0.0;
    double done = 0.0;
    double total = 0.0;
    for (const auto& [id, row] : found->second.rows) {
        (void)id;
        const auto counts = metrics(row);
        done += counts.first;
        total += counts.second;
    }
    return total == 0.0 ? 0.0 : 100.0 * done / total;
}

double Tracker::overall_closure() const {
    double done = 0.0;
    double total = 0.0;
    for (const auto& [section_id, section] : sections) {
        (void)section_id;
        for (const auto& [row_id, row] : section.rows) {
            (void)row_id;
            const auto counts = metrics(row);
            done += counts.first;
            total += counts.second;
        }
    }
    return total == 0.0 ? 0.0 : 100.0 * done / total;
}

std::vector<Gap> Tracker::missing_items() const {
    std::vector<Gap> result;
    for (const auto& [section_id, section] : sections) {
        for (const auto& [row_id, row] : section.rows) {
            for (MicroKind kind : kKinds) {
                bool found = false;
                for (const MicroItem& item : row.micro) {
                    if (item.kind == kind) {
                        found = true;
                        if (!item.complete)
                            add_gap(result, section_id, row_id,
                                    "micro:" + std::string(kind_name(kind)) +
                                        ":" + item.id,
                                    GapState::Failed);
                    }
                }
                if (!found)
                    add_gap(result, section_id, row_id,
                            "micro:" + std::string(kind_name(kind)),
                            GapState::Missing);
            }

            const std::array<std::pair<bool, const char*>, 6> ai{{
                {row.ai.read, "ai:read"}, {row.ai.suggest, "ai:suggest"},
                {row.ai.preview, "ai:preview"}, {row.ai.apply, "ai:apply"},
                {row.ai.teach, "ai:teach"}, {row.ai.explain, "ai:explain"}}};
            for (const auto& [passed, name] : ai)
                if (!passed)
                    add_gap(result, section_id, row_id, name, GapState::Failed);

            if (!valid_budget(row.perf))
                add_gap(result, section_id, row_id, "perf:budget",
                        GapState::Failed);
            if (!valid_measurement(row.perf))
                add_gap(result, section_id, row_id, "perf:benchmark",
                        GapState::Failed);
            if (!within_budget(row.perf))
                add_gap(result, section_id, row_id, "perf:within_budget",
                        GapState::Failed);

            const std::array<std::pair<bool, const char*>, 3> evidence{{
                {row.evidence.build, "evidence:build"},
                {row.evidence.tests, "evidence:tests"},
                {row.evidence.screenshot, "evidence:screenshot"}}};
            for (const auto& [passed, name] : evidence)
                if (!passed)
                    add_gap(result, section_id, row_id, name, GapState::Failed);
        }
    }
    return result;
}

std::vector<RowView> Tracker::search(const SearchOptions& options) const {
    const std::string needle = lower_ascii(options.text);
    std::vector<RowView> result;
    for (const auto& [section_id, section] : sections) {
        for (const auto& [row_id, row] : section.rows) {
            const bool ready = verified_ready(row);
            if (options.readiness == ReadinessFilter::Incomplete && ready) continue;
            if (options.readiness == ReadinessFilter::VerifiedReady && !ready)
                continue;
            if (options.micro_kind && !has_kind(row, *options.micro_kind))
                continue;
            if (!text_matches(section, row, needle)) continue;
            result.push_back({section_id, row_id, row.title, closure(row),
                ready ? Readiness::VerifiedReady : Readiness::Incomplete});
        }
    }

    std::sort(result.begin(), result.end(), [&](const RowView& left,
                                                const RowView& right) {
        int comparison = 0;
        if (options.sort == SortKey::Id) {
            if (left.id < right.id) comparison = -1;
            else if (left.id > right.id) comparison = 1;
        } else if (options.sort == SortKey::Title) {
            if (left.title < right.title) comparison = -1;
            else if (left.title > right.title) comparison = 1;
        } else {
            if (left.closure < right.closure) comparison = -1;
            else if (left.closure > right.closure) comparison = 1;
        }
        if (comparison != 0)
            return options.descending ? comparison > 0 : comparison < 0;
        if (left.id != right.id) return left.id < right.id;
        return left.section_id < right.section_id;
    });
    return result;
}

void Tracker::merge_from(const Tracker& other) {
    if (this == &other) return;
    for (const auto& [id, incoming] : other.sections) {
        auto found = sections.find(id);
        if (found == sections.end()) {
            sections.emplace(id, incoming);
            continue;
        }
        Section& target = found->second;
        if (target.title.empty()) target.title = incoming.title;
        add_sorted_unique(target.tags, incoming.tags);
        for (const auto& [row_id, row] : incoming.rows) {
            auto current = target.rows.find(row_id);
            if (current == target.rows.end())
                target.rows.emplace(row_id, row);
            else
                merge_row(current->second, row);
        }
    }

    for (const auto& [id, incoming] : other.templates)
        templates.emplace(id, incoming);

    for (const auto& [id, incoming] : other.presets) {
        auto found = presets.find(id);
        if (found == presets.end()) {
            presets.emplace(id, incoming);
        } else {
            if (found->second.title.empty()) found->second.title = incoming.title;
            add_sorted_unique(found->second.template_ids,
                              incoming.template_ids);
        }
    }
}

std::string Tracker::encode() const {
    std::string output;
    write_line(output, {"LDC1"});

    for (const auto& [section_id, section] : sections) {
        write_line(output, {"S", section.id, section.title});
        for (const std::string& tag : ordered_tags(section.tags))
            write_line(output, {"ST", section_id, tag});

        for (const auto& [row_id, row] : section.rows) {
            write_line(output, {"R", section_id, row_id, row.title});
            for (const std::string& tag : ordered_tags(row.tags))
                write_line(output, {"RT", section_id, row_id, tag});
            for (const MicroItem& item : ordered_micro(row.micro))
                write_line(output, {"M", section_id, row_id,
                    std::string(kind_name(item.kind)), item.id, item.title,
                    bit(item.complete)});
            write_line(output, {"A", section_id, row_id,
                bit(row.ai.read), bit(row.ai.suggest), bit(row.ai.preview),
                bit(row.ai.apply), bit(row.ai.teach), bit(row.ai.explain)});
            write_line(output, {"P", section_id, row_id,
                bit(row.perf.budget_defined), bit(row.perf.benchmarked),
                bit(row.perf.within_budget), number(row.perf.budget_ms),
                number(row.perf.measured_ms)});
            write_line(output, {"E", section_id, row_id,
                bit(row.evidence.build), bit(row.evidence.tests),
                bit(row.evidence.screenshot)});
        }
    }

    for (const auto& [id, row_template] : templates) {
        write_line(output, {"T", id, row_template.title});
        for (const std::string& tag : ordered_tags(row_template.tags))
            write_line(output, {"TT", id, tag});
        for (const MicroItem& item : ordered_micro(row_template.micro))
            write_line(output, {"TM", id, std::string(kind_name(item.kind)),
                item.id, item.title, bit(item.complete)});
        write_line(output, {"TA", id, bit(row_template.ai.read),
            bit(row_template.ai.suggest), bit(row_template.ai.preview),
            bit(row_template.ai.apply), bit(row_template.ai.teach),
            bit(row_template.ai.explain)});
        write_line(output, {"TP", id, bit(row_template.perf.budget_defined),
            bit(row_template.perf.benchmarked), bit(row_template.perf.within_budget),
            number(row_template.perf.budget_ms), number(row_template.perf.measured_ms)});
        write_line(output, {"TE", id, bit(row_template.evidence.build),
            bit(row_template.evidence.tests), bit(row_template.evidence.screenshot)});
    }

    for (const auto& [id, preset] : presets) {
        write_line(output, {"PR", id, preset.title});
        for (const std::string& template_id : ordered_tags(preset.template_ids))
            write_line(output, {"PT", id, template_id});
    }
    return output;
}

bool Tracker::decode(std::string_view data, Tracker& output, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    try {
        Tracker decoded;
        std::set<std::pair<std::string, std::string>> ai_seen;
        std::set<std::pair<std::string, std::string>> perf_seen;
        std::set<std::pair<std::string, std::string>> evidence_seen;
        bool header_seen = false;
        std::size_t line_number = 0;
        std::size_t start = 0;

        while (start < data.size()) {
            const std::size_t end = data.find('\n', start);
            const std::size_t stop =
                end == std::string_view::npos ? data.size() : end;
            std::string_view line = data.substr(start, stop - start);
            start = end == std::string_view::npos ? data.size() : end + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            ++line_number;

            if (!header_seen) {
                if (line != "LDC1") return fail("invalid header");
                header_seen = true;
                continue;
            }
            if (line.empty()) continue;

            const auto fields = split(line);
            const std::string_view type = fields[0];
            auto text = [&](std::size_t index, std::string& value) {
                return index < fields.size() && unescape(fields[index], value);
            };
            auto exact = [&](std::size_t count) { return fields.size() == count; };
            const std::string where = " at line " + std::to_string(line_number);

            if (type == "S") {
                std::string id, title;
                if (!exact(3) || !text(1, id) || !text(2, title) || id.empty())
                    return fail("invalid section" + where);
                Section section;
                section.id = id;
                section.title = title;
                if (!decoded.sections.emplace(id, std::move(section)).second)
                    return fail("duplicate section" + where);
            } else if (type == "ST") {
                std::string id, tag;
                if (!exact(3) || !text(1, id) || !text(2, tag))
                    return fail("invalid section tag" + where);
                auto section = decoded.sections.find(id);
                if (section == decoded.sections.end())
                    return fail("unknown section" + where);
                section->second.tags.push_back(std::move(tag));
            } else if (type == "R") {
                std::string section_id, id, title;
                if (!exact(4) || !text(1, section_id) || !text(2, id) ||
                    !text(3, title) || id.empty())
                    return fail("invalid row" + where);
                auto section = decoded.sections.find(section_id);
                if (section == decoded.sections.end())
                    return fail("unknown section" + where);
                Row row;
                row.id = id;
                row.title = title;
                if (!section->second.rows.emplace(id, std::move(row)).second)
                    return fail("duplicate row" + where);
            } else if (type == "RT") {
                std::string section_id, row_id, tag;
                if (!exact(4) || !text(1, section_id) || !text(2, row_id) ||
                    !text(3, tag))
                    return fail("invalid row tag" + where);
                auto section = decoded.sections.find(section_id);
                if (section == decoded.sections.end())
                    return fail("unknown section" + where);
                auto row = section->second.rows.find(row_id);
                if (row == section->second.rows.end())
                    return fail("unknown row" + where);
                row->second.tags.push_back(std::move(tag));
            } else if (type == "M") {
                std::string section_id, row_id, id, title;
                MicroKind kind;
                bool complete = false;
                if (!exact(7) || !text(1, section_id) || !text(2, row_id) ||
                    !parse_kind(fields[3], kind) || !text(4, id) ||
                    !text(5, title) || !parse_bool(fields[6], complete) ||
                    id.empty())
                    return fail("invalid micro item" + where);
                auto section = decoded.sections.find(section_id);
                if (section == decoded.sections.end())
                    return fail("unknown section" + where);
                auto row = section->second.rows.find(row_id);
                if (row == section->second.rows.end())
                    return fail("unknown row" + where);
                row->second.micro.push_back({kind, id, title, complete});
            } else if (type == "A" || type == "P" || type == "E") {
                std::string section_id, row_id;
                if (!text(1, section_id) || !text(2, row_id))
                    return fail("invalid row flags" + where);
                auto section = decoded.sections.find(section_id);
                if (section == decoded.sections.end())
                    return fail("unknown section" + where);
                auto row = section->second.rows.find(row_id);
                if (row == section->second.rows.end())
                    return fail("unknown row" + where);

                if (type == "A") {
                    if (!exact(9) ||
                        !ai_seen.emplace(section_id, row_id).second)
                        return fail("invalid or duplicate AI flags" + where);
                    std::array<bool, 6> flags{};
                    for (std::size_t i = 0; i < flags.size(); ++i)
                        if (!parse_bool(fields[i + 3], flags[i]))
                            return fail("invalid AI flag" + where);
                    row->second.ai = {flags[0], flags[1], flags[2],
                                      flags[3], flags[4], flags[5]};
                } else if (type == "P") {
                    if (!exact(8) ||
                        !perf_seen.emplace(section_id, row_id).second)
                        return fail("invalid or duplicate performance flags" + where);
                    bool budget = false, benchmarked = false, within = false;
                    double budget_ms = 0.0, measured_ms = 0.0;
                    if (!parse_bool(fields[3], budget) ||
                        !parse_bool(fields[4], benchmarked) ||
                        !parse_bool(fields[5], within) ||
                        !parse_double(fields[6], budget_ms) ||
                        !parse_double(fields[7], measured_ms))
                        return fail("invalid performance data" + where);
                    row->second.perf =
                        {budget, benchmarked, within, budget_ms, measured_ms};
                } else {
                    if (!exact(6) ||
                        !evidence_seen.emplace(section_id, row_id).second)
                        return fail("invalid or duplicate evidence flags" + where);
                    bool build = false, tests = false, screenshot = false;
                    if (!parse_bool(fields[3], build) ||
                        !parse_bool(fields[4], tests) ||
                        !parse_bool(fields[5], screenshot))
                        return fail("invalid evidence flag" + where);
                    row->second.evidence = {build, tests, screenshot};
                }
            } else if (type == "T") {
                std::string id, title;
                if (!exact(3) || !text(1, id) || !text(2, title) || id.empty())
                    return fail("invalid template" + where);
                RowTemplate row_template;
                row_template.id = id;
                row_template.title = title;
                if (!decoded.templates.emplace(id, std::move(row_template)).second)
                    return fail("duplicate template" + where);
            } else if (type == "TT") {
                std::string id, tag;
                if (!exact(3) || !text(1, id) || !text(2, tag))
                    return fail("invalid template tag" + where);
                auto row_template = decoded.templates.find(id);
                if (row_template == decoded.templates.end())
                    return fail("unknown template" + where);
                row_template->second.tags.push_back(std::move(tag));
            } else if (type == "TM") {
                std::string id, item_id, title;
                MicroKind kind;
                bool complete = false;
                if (!exact(6) || !text(1, id) ||
                    !parse_kind(fields[2], kind) || !text(3, item_id) ||
                    !text(4, title) || !parse_bool(fields[5], complete) ||
                    item_id.empty())
                    return fail("invalid template micro item" + where);
                auto row_template = decoded.templates.find(id);
                if (row_template == decoded.templates.end())
                    return fail("unknown template" + where);
                row_template->second.micro.push_back(
                    {kind, item_id, title, complete});
            } else if (type == "TA" || type == "TP" || type == "TE") {
                std::string id;
                if (!text(1, id)) return fail("invalid template flags" + where);
                auto row_template = decoded.templates.find(id);
                if (row_template == decoded.templates.end())
                    return fail("unknown template" + where);

                if (type == "TA") {
                    if (!exact(8)) return fail("invalid template AI flags" + where);
                    std::array<bool, 6> flags{};
                    for (std::size_t i = 0; i < flags.size(); ++i)
                        if (!parse_bool(fields[i + 2], flags[i]))
                            return fail("invalid template AI flag" + where);
                    row_template->second.ai =
                        {flags[0], flags[1], flags[2], flags[3], flags[4], flags[5]};
                } else if (type == "TP") {
                    if (!exact(7)) return fail("invalid template performance" + where);
                    bool budget = false, benchmarked = false, within = false;
                    double budget_ms = 0.0, measured_ms = 0.0;
                    if (!parse_bool(fields[2], budget) ||
                        !parse_bool(fields[3], benchmarked) ||
                        !parse_bool(fields[4], within) ||
                        !parse_double(fields[5], budget_ms) ||
                        !parse_double(fields[6], measured_ms))
                        return fail("invalid template performance data" + where);
                    row_template->second.perf =
                        {budget, benchmarked, within, budget_ms, measured_ms};
                } else {
                    if (!exact(5)) return fail("invalid template evidence" + where);
                    bool build = false, tests = false, screenshot = false;
                    if (!parse_bool(fields[2], build) ||
                        !parse_bool(fields[3], tests) ||
                        !parse_bool(fields[4], screenshot))
                        return fail("invalid template evidence flag" + where);
                    row_template->second.evidence = {build, tests, screenshot};
                }
            } else if (type == "PR") {
                std::string id, title;
                if (!exact(3) || !text(1, id) || !text(2, title) || id.empty())
                    return fail("invalid preset" + where);
                Preset preset;
                preset.id = id;
                preset.title = title;
                if (!decoded.presets.emplace(id, std::move(preset)).second)
                    return fail("duplicate preset" + where);
            } else if (type == "PT") {
                std::string id, template_id;
                if (!exact(3) || !text(1, id) || !text(2, template_id) ||
                    template_id.empty())
                    return fail("invalid preset template" + where);
                auto preset = decoded.presets.find(id);
                if (preset == decoded.presets.end())
                    return fail("unknown preset" + where);
                preset->second.template_ids.push_back(std::move(template_id));
            } else {
                return fail("unknown record" + where);
            }
        }

        if (!header_seen) return fail("missing header");
        for (auto& [id, section] : decoded.sections) {
            (void)id;
            std::sort(section.tags.begin(), section.tags.end());
            section.tags.erase(std::unique(section.tags.begin(), section.tags.end()),
                               section.tags.end());
            for (auto& [row_id, row] : section.rows) {
                (void)row_id;
                std::sort(row.tags.begin(), row.tags.end());
                row.tags.erase(std::unique(row.tags.begin(), row.tags.end()),
                               row.tags.end());
                if (!valid_row(row)) return fail("invalid decoded row");
            }
        }
        for (const auto& [id, row_template] : decoded.templates) {
            (void)id;
            if (!valid_template(row_template))
                return fail("invalid decoded template");
        }
        for (auto& [id, preset] : decoded.presets) {
            (void)id;
            std::sort(preset.template_ids.begin(), preset.template_ids.end());
            preset.template_ids.erase(
                std::unique(preset.template_ids.begin(),
                            preset.template_ids.end()),
                preset.template_ids.end());
        }
        output = std::move(decoded);
        if (error) error->clear();
        return true;
    } catch (const std::exception& exception) {
        return fail(std::string("decode error: ") + exception.what());
    }
}

}  // namespace lumen::depthclose
