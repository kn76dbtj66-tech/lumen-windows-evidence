#include "lumen/pibench/pibench.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <cctype>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <string>
#include <utility>

namespace lumen::pibench {
namespace {

constexpr std::string_view profile_header = "LUMEN_PIBENCH_PROFILE_1";
constexpr std::string_view registry_header = "LUMEN_PIBENCH_REGISTRY_1";
constexpr std::size_t max_synthetic_samples = 10000;

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool valid_profile(const Profile& profile, std::string* error) {
    if (profile.id.empty() || profile.name.empty() || profile.model.empty()) {
        set_error(error, "Profile ID, name, and model must be nonempty");
        return false;
    }
    if (profile.width == 0 || profile.height == 0 || profile.batch_size == 0) {
        set_error(error, "Image dimensions and batch size must be positive");
        return false;
    }
    if (!std::isfinite(profile.budget.max_latency_ms) ||
        profile.budget.max_latency_ms <= 0.0 ||
        !std::isfinite(profile.budget.max_memory_mb) ||
        profile.budget.max_memory_mb <= 0.0 ||
        !std::isfinite(profile.budget.min_throughput_fps) ||
        profile.budget.min_throughput_fps < 0.0) {
        set_error(error, "Budget thresholds must be finite and in range");
        return false;
    }
    for (const auto& [key, value] : profile.tags) {
        (void)value;
        if (key.empty()) {
            set_error(error, "Tag keys must be nonempty");
            return false;
        }
    }
    return true;
}

bool valid_run(const Run& run, std::string* error) {
    if (run.id.empty() || run.profile_id.empty()) {
        set_error(error, "Run ID and profile ID must be nonempty");
        return false;
    }
    if (run.samples.empty()) {
        set_error(error, "Run must contain at least one sample");
        return false;
    }
    for (const Sample& sample : run.samples) {
        if (!std::isfinite(sample.latency_ms) || sample.latency_ms <= 0.0 ||
            !std::isfinite(sample.memory_mb) || sample.memory_mb <= 0.0 ||
            !std::isfinite(sample.throughput_fps) ||
            sample.throughput_fps <= 0.0) {
            set_error(error, "Sample measurements must be finite and positive");
            return false;
        }
    }
    return true;
}

std::string escape_component(std::string_view input) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string output;
    for (const char ch : input) {
        const auto byte = static_cast<unsigned char>(ch);
        switch (ch) {
        case '\\':
            output += "\\\\";
            break;
        case '=':
            output += "\\=";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        case '\t':
            output += "\\t";
            break;
        default:
            if (byte < 0x20U || byte == 0x7fU) {
                output += "\\x";
                output.push_back(hex[(byte >> 4U) & 0x0fU]);
                output.push_back(hex[byte & 0x0fU]);
            } else {
                output.push_back(ch);
            }
        }
    }
    return output;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::optional<std::string> unescape_component(std::string_view input) {
    std::string output;
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] != '\\') {
            output.push_back(input[i]);
            continue;
        }
        if (++i >= input.size()) {
            return std::nullopt;
        }
        switch (input[i]) {
        case '\\':
            output.push_back('\\');
            break;
        case '=':
            output.push_back('=');
            break;
        case 'n':
            output.push_back('\n');
            break;
        case 'r':
            output.push_back('\r');
            break;
        case 't':
            output.push_back('\t');
            break;
        case 'x': {
            if (i + 2 >= input.size()) {
                return std::nullopt;
            }
            const int high = hex_value(input[i + 1]);
            const int low = hex_value(input[i + 2]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            output.push_back(static_cast<char>((high << 4) | low));
            i += 2;
            break;
        }
        default:
            return std::nullopt;
        }
    }
    return output;
}

std::string encode_double(double value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(),
                       static_cast<std::size_t>(result.ptr - buffer.data()));
}

bool parse_u64(std::string_view input, std::uint64_t& output) {
    if (input.empty()) {
        return false;
    }
    std::uint64_t value = 0;
    const auto result =
        std::from_chars(input.data(), input.data() + input.size(), value);
    if (result.ec != std::errc{} || result.ptr != input.data() + input.size()) {
        return false;
    }
    output = value;
    return true;
}

bool parse_u32(std::string_view input, std::uint32_t& output) {
    std::uint64_t value = 0;
    if (!parse_u64(input, value) ||
        value > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    output = static_cast<std::uint32_t>(value);
    return true;
}

bool parse_double(std::string_view input, double& output) {
    if (input.empty()) {
        return false;
    }
    double value = 0.0;
    const auto result = std::from_chars(
        input.data(), input.data() + input.size(), value,
        std::chars_format::general);
    if (result.ec != std::errc{} || result.ptr != input.data() + input.size() ||
        !std::isfinite(value)) {
        return false;
    }
    output = value;
    return true;
}

bool known_profile_field(std::string_view key) {
    constexpr std::array<std::string_view, 10> fields{
        "id", "name", "model", "width", "height", "batch_size", "seed",
        "budget.max_latency_ms", "budget.max_memory_mb",
        "budget.min_throughput_fps"};
    return std::find(fields.begin(), fields.end(), key) != fields.end();
}

std::string lower_copy(std::string_view input) {
    std::string output;
    output.reserve(input.size());
    for (const char ch : input) {
        output.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(ch))));
    }
    return output;
}

bool contains_folded(std::string_view text, std::string_view query) {
    return query.empty() ||
           lower_copy(text).find(lower_copy(query)) != std::string::npos;
}

bool profile_matches_query(const Profile& profile, std::string_view query) {
    if (query.empty() || contains_folded(profile.id, query) ||
        contains_folded(profile.name, query) ||
        contains_folded(profile.model, query)) {
        return true;
    }
    for (const auto& [key, value] : profile.tags) {
        if (contains_folded(key, query) || contains_folded(value, query)) {
            return true;
        }
    }
    return false;
}

std::uint64_t mix_seed(std::uint64_t value) {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

}  // namespace

std::vector<Profile> built_in_templates() {
    std::vector<Profile> profiles;
    profiles.reserve(3);

    Profile balanced;
    balanced.id = "pi5-balanced";
    balanced.name = "Pi 5 Balanced";
    balanced.model = "demo-image-v1";
    balanced.width = 512;
    balanced.height = 512;
    balanced.batch_size = 1;
    balanced.seed = 17;
    balanced.budget = {80.0, 1024.0, 10.0};
    balanced.tags = {{"profile", "template"}, {"target", "pi5"}};
    profiles.push_back(balanced);

    Profile fast;
    fast.id = "pi5-fast";
    fast.name = "Pi 5 Fast";
    fast.model = "demo-image-v1";
    fast.width = 256;
    fast.height = 256;
    fast.batch_size = 2;
    fast.seed = 23;
    fast.budget = {35.0, 768.0, 20.0};
    fast.tags = {{"profile", "template"}, {"target", "pi5"}};
    profiles.push_back(fast);

    Profile quality;
    quality.id = "pi5-quality";
    quality.name = "Pi 5 Quality";
    quality.model = "demo-image-v1";
    quality.width = 768;
    quality.height = 768;
    quality.batch_size = 1;
    quality.seed = 31;
    quality.budget = {120.0, 2048.0, 6.0};
    quality.tags = {{"profile", "template"}, {"target", "pi5"}};
    profiles.push_back(quality);

    return profiles;
}

std::optional<Profile> make_template(std::string_view template_id,
                                     std::string id) {
    for (Profile profile : built_in_templates()) {
        if (profile.id == template_id) {
            if (!id.empty()) {
                profile.id = std::move(id);
            }
            return profile;
        }
    }
    return std::nullopt;
}

std::string encode_profile(const Profile& profile, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!valid_profile(profile, error)) {
        return {};
    }

    std::string output(profile_header);
    output += "\n";
    output += "id=" + escape_component(profile.id) + "\n";
    output += "name=" + escape_component(profile.name) + "\n";
    output += "model=" + escape_component(profile.model) + "\n";
    output += "width=" + std::to_string(profile.width) + "\n";
    output += "height=" + std::to_string(profile.height) + "\n";
    output += "batch_size=" + std::to_string(profile.batch_size) + "\n";
    output += "seed=" + std::to_string(profile.seed) + "\n";
    output += "budget.max_latency_ms=" +
              encode_double(profile.budget.max_latency_ms) + "\n";
    output += "budget.max_memory_mb=" +
              encode_double(profile.budget.max_memory_mb) + "\n";
    output += "budget.min_throughput_fps=" +
              encode_double(profile.budget.min_throughput_fps) + "\n";
    for (const auto& [key, value] : profile.tags) {
        output += "tag:" + escape_component(key) + "=" +
                  escape_component(value) + "\n";
    }
    return output;
}

std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const auto fail = [error](std::string message) -> std::optional<Profile> {
        set_error(error, std::move(message));
        return std::nullopt;
    };

    const std::size_t header_end = encoded.find('\n');
    if (header_end == std::string_view::npos ||
        encoded.substr(0, header_end) != profile_header ||
        encoded.empty() || encoded.back() != '\n') {
        return fail("Invalid profile header or terminator");
    }

    std::map<std::string, std::string, std::less<>> fields;
    std::map<std::string, std::string, std::less<>> tags;
    std::size_t position = header_end + 1;
    while (position < encoded.size()) {
        const std::size_t line_end = encoded.find('\n', position);
        if (line_end == std::string_view::npos) {
            return fail("Profile line is not terminated");
        }
        const std::string_view line =
            encoded.substr(position, line_end - position);
        position = line_end + 1;

        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) {
            return fail("Profile line has no field separator");
        }
        const std::string_view key = line.substr(0, equals);
        const std::string_view value = line.substr(equals + 1);
        const auto decoded_value = unescape_component(value);
        if (!decoded_value.has_value()) {
            return fail("Invalid escape in profile value");
        }

        if (key.starts_with("tag:")) {
            const auto decoded_key = unescape_component(key.substr(4));
            if (!decoded_key.has_value() || decoded_key->empty() ||
                !tags.emplace(*decoded_key, *decoded_value).second) {
                return fail("Invalid or duplicate profile tag");
            }
        } else {
            if (!known_profile_field(key) ||
                !fields.emplace(std::string(key), *decoded_value).second) {
                return fail("Unknown or duplicate profile field");
            }
        }
    }

    constexpr std::array<std::string_view, 10> required{
        "id", "name", "model", "width", "height", "batch_size", "seed",
        "budget.max_latency_ms", "budget.max_memory_mb",
        "budget.min_throughput_fps"};
    for (const std::string_view key : required) {
        if (fields.find(key) == fields.end()) {
            return fail("Profile is missing a required field");
        }
    }

    Profile profile;
    profile.id = fields.find("id")->second;
    profile.name = fields.find("name")->second;
    profile.model = fields.find("model")->second;
    if (!parse_u32(fields.find("width")->second, profile.width) ||
        !parse_u32(fields.find("height")->second, profile.height) ||
        !parse_u32(fields.find("batch_size")->second, profile.batch_size) ||
        !parse_u64(fields.find("seed")->second, profile.seed) ||
        !parse_double(fields.find("budget.max_latency_ms")->second,
                      profile.budget.max_latency_ms) ||
        !parse_double(fields.find("budget.max_memory_mb")->second,
                      profile.budget.max_memory_mb) ||
        !parse_double(fields.find("budget.min_throughput_fps")->second,
                      profile.budget.min_throughput_fps)) {
        return fail("Invalid numeric profile field");
    }
    profile.tags = std::move(tags);
    std::string validation_error;
    if (!valid_profile(profile, &validation_error)) {
        return fail(std::move(validation_error));
    }
    return profile;
}

Measurements measure(const Run& run) {
    Measurements result;
    result.count = run.samples.size();
    if (run.samples.empty()) {
        return result;
    }

    for (std::size_t i = 0; i < run.samples.size(); ++i) {
        const double divisor = static_cast<double>(i + 1);
        result.mean_latency_ms +=
            (run.samples[i].latency_ms - result.mean_latency_ms) / divisor;
        result.mean_throughput_fps +=
            (run.samples[i].throughput_fps - result.mean_throughput_fps) /
            divisor;
        result.peak_memory_mb =
            std::max(result.peak_memory_mb, run.samples[i].memory_mb);
    }
    return result;
}

BudgetResult check_budget(const Profile& profile, const Run& run) {
    BudgetResult result;
    result.measurements = measure(run);

    std::string validation_error;
    if (!valid_profile(profile, &validation_error)) {
        result.failures.push_back(std::move(validation_error));
    }
    if (!valid_run(run, &validation_error)) {
        result.failures.push_back(std::move(validation_error));
    }
    if (run.profile_id != profile.id) {
        result.failures.emplace_back("Run profile ID does not match profile");
    }
    if (!result.failures.empty()) {
        return result;
    }

    if (result.measurements.mean_latency_ms > profile.budget.max_latency_ms) {
        result.failures.emplace_back("Mean latency exceeds its budget");
    }
    if (result.measurements.peak_memory_mb > profile.budget.max_memory_mb) {
        result.failures.emplace_back("Peak memory exceeds its budget");
    }
    if (result.measurements.mean_throughput_fps <
        profile.budget.min_throughput_fps) {
        result.failures.emplace_back("Mean throughput is below its budget");
    }
    result.passed = result.failures.empty();
    return result;
}

std::optional<Run> make_synthetic_run(const Profile& profile,
                                      std::string run_id,
                                      std::size_t sample_count,
                                      std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!valid_profile(profile, error)) {
        return std::nullopt;
    }
    if (run_id.empty() || sample_count == 0 ||
        sample_count > max_synthetic_samples) {
        set_error(error, "Run ID or synthetic sample count is out of range");
        return std::nullopt;
    }

    const double work =
        (static_cast<double>(profile.width) *
         static_cast<double>(profile.height) *
         static_cast<double>(profile.batch_size)) /
        262144.0;

    Run run;
    run.id = std::move(run_id);
    run.profile_id = profile.id;
    run.seed = profile.seed;
    run.samples.reserve(sample_count);
    for (std::size_t i = 0; i < sample_count; ++i) {
        const std::uint64_t index = static_cast<std::uint64_t>(i);
        const std::uint64_t bits =
            mix_seed(profile.seed ^ ((index + 1U) * 0x9e3779b97f4a7c15ULL));
        const double jitter = static_cast<double>(bits % 10000U) / 10000.0;
        const double memory_jitter =
            static_cast<double>((bits >> 16U) % 2048U) / 2048.0;
        const double latency = 6.0 + work * 3.0 + jitter * 1.5;
        const double memory = 96.0 + work * 48.0 + memory_jitter * 8.0;
        const double throughput = (1000.0 / latency) * (0.95 + jitter * 0.1);
        run.samples.push_back({latency, memory, throughput});
    }
    return run;
}

std::string render_report(const Profile& profile, const Run& run) {
    const BudgetResult result = check_budget(profile, run);
    const Measurements& values = result.measurements;

    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "# LUMEN Pi Bench Report\n"
           << "Profile: " << escape_component(profile.name) << " ("
           << escape_component(profile.id) << ")\n"
           << "Model: " << escape_component(profile.model) << "\n"
           << "Run: " << escape_component(run.id) << "\n"
           << "Samples: " << values.count << "\n"
           << std::fixed << std::setprecision(3)
           << "Latency mean: " << values.mean_latency_ms
           << " ms / budget <= " << profile.budget.max_latency_ms << " ms\n"
           << "Peak memory: " << values.peak_memory_mb
           << " MB / budget <= " << profile.budget.max_memory_mb << " MB\n"
           << "Throughput mean: " << values.mean_throughput_fps
           << " fps / budget >= " << profile.budget.min_throughput_fps
           << " fps\n"
           << "Budget result: " << (result.passed ? "PASS" : "FAIL") << "\n";
    for (const std::string& failure : result.failures) {
        output << "Failure: " << escape_component(failure) << "\n";
    }
    return output.str();
}

bool Registry::add_profile(Profile profile, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!valid_profile(profile, error)) {
        return false;
    }
    if (profiles_.find(profile.id) != profiles_.end()) {
        set_error(error, "Profile ID already exists");
        return false;
    }
    profiles_.emplace(profile.id, std::move(profile));
    return true;
}

bool Registry::remove_profile(std::string_view id) {
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) {
        return false;
    }
    const std::string removed_id = found->first;
    profiles_.erase(std::string(id));
    for (auto run = runs_.begin(); run != runs_.end();) {
        if (run->second.profile_id == removed_id) {
            run = runs_.erase(run);
        } else {
            ++run;
        }
    }
    return true;
}

std::optional<Profile> Registry::find_profile(std::string_view id) const {
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<Profile> Registry::list_profiles() const {
    std::vector<Profile> result;
    result.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        result.push_back(profile);
    }
    return result;
}

std::size_t Registry::profile_count() const noexcept {
    return profiles_.size();
}

bool Registry::add_run(const Run& run, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!valid_run(run, error)) {
        return false;
    }
    if (profiles_.find(run.profile_id) == profiles_.end()) {
        set_error(error, "Run references an unknown profile");
        return false;
    }
    if (runs_.find(run.id) != runs_.end()) {
        set_error(error, "Run ID already exists");
        return false;
    }
    runs_.emplace(run.id, run);
    return true;
}

std::optional<Run> Registry::run_synthetic(std::string_view profile_id,
                                           std::string run_id,
                                           std::size_t sample_count,
                                           std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const auto profile = find_profile(profile_id);
    if (!profile.has_value()) {
        set_error(error, "Unknown profile ID");
        return std::nullopt;
    }
    auto run = make_synthetic_run(*profile, std::move(run_id), sample_count,
                                  error);
    if (!run.has_value() || !add_run(*run, error)) {
        return std::nullopt;
    }
    return run;
}

std::optional<Run> Registry::find_run(std::string_view id) const {
    const auto found = runs_.find(id);
    if (found == runs_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<Run> Registry::list_runs() const {
    std::vector<Run> result;
    result.reserve(runs_.size());
    for (const auto& [id, run] : runs_) {
        (void)id;
        result.push_back(run);
    }
    return result;
}

std::size_t Registry::run_count() const noexcept {
    return runs_.size();
}

std::vector<SearchHit> Registry::search(const SearchOptions& options) const {
    std::vector<SearchHit> hits;
    const std::string model_filter = lower_copy(options.model_filter);

    if (options.profiles && !options.passing.has_value()) {
        for (const auto& [id, profile] : profiles_) {
            if (!model_filter.empty() &&
                lower_copy(profile.model).find(model_filter) == std::string::npos) {
                continue;
            }
            if (!profile_matches_query(profile, options.query)) {
                continue;
            }
            hits.push_back({SearchHitKind::profile, id, profile.name,
                            profile.model, id, std::nullopt, std::nullopt});
        }
    }

    if (options.runs) {
        for (const auto& [id, run] : runs_) {
            const auto profile = profiles_.find(run.profile_id);
            if (profile == profiles_.end()) {
                continue;
            }
            if (!model_filter.empty() &&
                lower_copy(profile->second.model).find(model_filter) ==
                    std::string::npos) {
                continue;
            }
            if (!contains_folded(run.id, options.query) &&
                !profile_matches_query(profile->second, options.query)) {
                continue;
            }
            const BudgetResult budget = check_budget(profile->second, run);
            if (options.passing.has_value() &&
                budget.passed != *options.passing) {
                continue;
            }
            hits.push_back({SearchHitKind::run, id, id, profile->second.model,
                            run.profile_id, budget.passed,
                            budget.measurements.mean_latency_ms});
        }
    }

    const auto less = [&options](const SearchHit& left, const SearchHit& right) {
        switch (options.sort) {
        case SortKey::name: {
            const std::string left_value = lower_copy(left.name);
            const std::string right_value = lower_copy(right.name);
            if (left_value != right_value) {
                return left_value < right_value;
            }
            break;
        }
        case SortKey::id: {
            const std::string left_value = lower_copy(left.id);
            const std::string right_value = lower_copy(right.id);
            if (left_value != right_value) {
                return left_value < right_value;
            }
            break;
        }
        case SortKey::model: {
            const std::string left_value = lower_copy(left.model);
            const std::string right_value = lower_copy(right.model);
            if (left_value != right_value) {
                return left_value < right_value;
            }
            break;
        }
        case SortKey::budget_status:
            if (left.budget_passed != right.budget_passed) {
                return left.budget_passed < right.budget_passed;
            }
            break;
        case SortKey::latency:
            if (left.latency_ms != right.latency_ms) {
                return left.latency_ms < right.latency_ms;
            }
            break;
        }

        const std::string left_id = lower_copy(left.id);
        const std::string right_id = lower_copy(right.id);
        if (left_id != right_id) {
            return left_id < right_id;
        }
        return left.kind == SearchHitKind::profile &&
               right.kind == SearchHitKind::run;
    };

    std::stable_sort(hits.begin(), hits.end(),
                     [&less, &options](const SearchHit& left,
                                       const SearchHit& right) {
                         return options.descending ? less(right, left)
                                                   : less(left, right);
                     });
    return hits;
}

std::string Registry::export_profiles() const {
    std::string output(registry_header);
    output += "\n";
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        const std::string encoded = encode_profile(profile);
        output += "profile " + std::to_string(encoded.size()) + "\n";
        output += encoded;
        output += "\n";
    }
    return output;
}

bool Registry::import_profiles(std::string_view encoded, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    const std::string prefix = std::string(registry_header) + "\n";
    if (!encoded.starts_with(prefix)) {
        set_error(error, "Invalid registry header");
        return false;
    }

    std::vector<Profile> imported;
    std::set<std::string, std::less<>> seen_ids;
    std::size_t position = prefix.size();
    while (position < encoded.size()) {
        const std::size_t line_end = encoded.find('\n', position);
        if (line_end == std::string_view::npos) {
            set_error(error, "Registry record header is not terminated");
            return false;
        }
        const std::string_view line =
            encoded.substr(position, line_end - position);
        if (!line.starts_with("profile ")) {
            set_error(error, "Unknown registry record");
            return false;
        }
        std::uint64_t length = 0;
        if (!parse_u64(line.substr(8), length) ||
            length > std::numeric_limits<std::size_t>::max()) {
            set_error(error, "Invalid registry record size");
            return false;
        }

        position = line_end + 1;
        const std::size_t record_size = static_cast<std::size_t>(length);
        const std::size_t remaining = encoded.size() - position;
        if (record_size >= remaining ||
            encoded[position + record_size] != '\n') {
            set_error(error, "Registry record size does not match input");
            return false;
        }
        const std::string_view record =
            encoded.substr(position, record_size);
        auto profile = decode_profile(record, error);
        if (!profile.has_value()) {
            return false;
        }
        if (!seen_ids.insert(profile->id).second) {
            set_error(error, "Duplicate profile ID in registry input");
            return false;
        }
        imported.push_back(std::move(*profile));
        position += record_size + 1;
    }

    auto merged = profiles_;
    for (Profile& profile : imported) {
        merged.insert_or_assign(profile.id, std::move(profile));
    }
    profiles_.swap(merged);
    return true;
}

}  // namespace lumen::pibench
