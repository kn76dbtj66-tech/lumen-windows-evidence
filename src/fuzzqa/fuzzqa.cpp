#include "lumen/fuzzqa/fuzzqa.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <limits>
#include <utility>

namespace lumen::fuzzqa {
namespace {

class SplitMix64 {
public:
    explicit SplitMix64(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next() noexcept {
        std::uint64_t value = (state_ += 0x9e3779b97f4a7c15ULL);
        value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
        value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
        return value ^ (value >> 31U);
    }

private:
    std::uint64_t state_;
};

struct Evaluation {
    bool passed = false;
    std::string message;
};

std::string number(std::uint32_t value) {
    return std::to_string(value);
}

Evaluation evaluate(const Property& property,
                    const FunctionRegistry& functions,
                    const Bytes& input) {
    try {
        const Transform* primary = functions.find_transform(property.primary);
        if (primary == nullptr) {
            return {false, "unknown transform id " +
                               number(static_cast<std::uint32_t>(property.primary))};
        }

        switch (property.oracle) {
        case OracleKind::roundtrip: {
            const Transform* decoder = functions.find_transform(property.secondary);
            if (decoder == nullptr) {
                return {false, "unknown transform id " +
                                   number(static_cast<std::uint32_t>(property.secondary))};
            }
            const Bytes encoded = (*primary)(input);
            const Bytes decoded = (*decoder)(encoded);
            return decoded == input
                       ? Evaluation{true, {}}
                       : Evaluation{false, "roundtrip mismatch"};
        }
        case OracleKind::idempotence: {
            const Bytes once = (*primary)(input);
            const Bytes twice = (*primary)(once);
            return twice == once ? Evaluation{true, {}}
                                 : Evaluation{false, "idempotence mismatch"};
        }
        case OracleKind::invariant: {
            const Invariant* predicate = functions.find_invariant(property.invariant);
            if (predicate == nullptr) {
                return {false, "unknown invariant id " +
                                   number(static_cast<std::uint32_t>(property.invariant))};
            }
            const Bytes output = (*primary)(input);
            return (*predicate)(output)
                       ? Evaluation{true, {}}
                       : Evaluation{false, "invariant failed: " +
                                              number(static_cast<std::uint32_t>(
                                                  property.invariant))};
        }
        }
        return {false, "unknown oracle kind"};
    } catch (const std::exception& error) {
        return {false, std::string("function threw: ") + error.what()};
    } catch (...) {
        return {false, "function threw a non-standard exception"};
    }
}

Bytes minimize(const Bytes& original,
               const std::function<bool(const Bytes&)>& still_fails,
               std::size_t attempt_limit) {
    Bytes current = original;
    std::size_t attempts = 0;

    while (attempts < attempt_limit) {
        bool changed = false;

        for (std::size_t chunk = current.size(); chunk > 0 && attempts < attempt_limit;
             chunk /= 2U) {
            bool accepted = false;
            const std::size_t last_start = current.size() - chunk;

            for (std::size_t start = 0;
                 start <= last_start && attempts < attempt_limit;
                 start += chunk) {
                Bytes candidate = current;
                const auto first = candidate.begin() +
                                   static_cast<Bytes::difference_type>(start);
                const auto last = first + static_cast<Bytes::difference_type>(chunk);
                candidate.erase(first, last);
                ++attempts;

                if (still_fails(candidate)) {
                    current = std::move(candidate);
                    accepted = true;
                    changed = true;
                    break;
                }
            }

            if (accepted) {
                break;
            }
        }

        if (changed) {
            continue;
        }

        for (std::size_t index = 0;
             index < current.size() && attempts < attempt_limit;
             ++index) {
            const std::uint8_t original_value = current[index];
            const std::uint8_t choices[] = {
                0U,
                1U,
                static_cast<std::uint8_t>(original_value / 2U)
            };

            for (const std::uint8_t choice : choices) {
                if (choice == current[index]) {
                    continue;
                }

                Bytes candidate = current;
                candidate[index] = choice;
                ++attempts;

                if (still_fails(candidate)) {
                    current = std::move(candidate);
                    changed = true;
                    break;
                }
            }

            if (changed) {
                break;
            }
        }

        if (!changed) {
            break;
        }
    }

    return current;
}

void append_line(std::string& output, std::string_view value) {
    output.append(value);
    output.push_back('\n');
}

void append_number(std::string& output, std::uint64_t value) {
    append_line(output, std::to_string(value));
}

char hex_digit(std::uint8_t value) {
    constexpr char digits[] = "0123456789abcdef";
    return digits[value & 0x0fU];
}

std::string hex_encode(std::string_view value) {
    std::string output;
    output.reserve(value.size() * 2U);
    for (const char character : value) {
        const auto byte = static_cast<std::uint8_t>(
            static_cast<unsigned char>(character));
        output.push_back(hex_digit(static_cast<std::uint8_t>(byte >> 4U)));
        output.push_back(hex_digit(byte));
    }
    return output;
}

std::string hex_encode(const Bytes& value) {
    std::string output;
    output.reserve(value.size() * 2U);
    for (const std::uint8_t byte : value) {
        output.push_back(hex_digit(static_cast<std::uint8_t>(byte >> 4U)));
        output.push_back(hex_digit(byte));
    }
    return output;
}

int hex_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

bool hex_decode(std::string_view encoded, Bytes& output) {
    if ((encoded.size() % 2U) != 0U) {
        return false;
    }

    Bytes decoded;
    decoded.reserve(encoded.size() / 2U);
    for (std::size_t index = 0; index < encoded.size(); index += 2U) {
        const int high = hex_value(encoded[index]);
        const int low = hex_value(encoded[index + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<std::uint8_t>((high << 4) | low));
    }
    output = std::move(decoded);
    return true;
}

bool hex_decode_string(std::string_view encoded, std::string& output) {
    Bytes decoded;
    if (!hex_decode(encoded, decoded)) {
        return false;
    }
    output.clear();
    if (!decoded.empty()) {
        output.assign(reinterpret_cast<const char*>(decoded.data()), decoded.size());
    }
    return true;
}

bool take_line(std::string_view& remaining, std::string_view& line) {
    const std::size_t newline = remaining.find('\n');
    if (newline == std::string_view::npos) {
        return false;
    }
    line = remaining.substr(0, newline);
    remaining.remove_prefix(newline + 1U);
    return true;
}

bool parse_u64(std::string_view text, std::uint64_t& value) {
    if (text.empty()) {
        return false;
    }
    std::uint64_t parsed = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc{} || result.ptr != last) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_size(std::string_view text, std::size_t& value) {
    std::uint64_t parsed = 0;
    if (!parse_u64(text, parsed) ||
        parsed > static_cast<std::uint64_t>(
                     std::numeric_limits<std::size_t>::max())) {
        return false;
    }
    value = static_cast<std::size_t>(parsed);
    return true;
}

std::size_t count_lines(std::string_view text) {
    std::size_t count = 0;
    std::size_t position = 0;
    while (position < text.size()) {
        const std::size_t newline = text.find('\n', position);
        if (newline == std::string_view::npos) {
            break;
        }
        ++count;
        position = newline + 1U;
    }
    return count;
}

} // namespace

FunctionRegistry::FunctionRegistry() {
    add_transform(FunctionId::identity,
                  [](const Bytes& input) { return input; });
    add_transform(FunctionId::reverse, [](const Bytes& input) {
        return Bytes(input.rbegin(), input.rend());
    });
    add_transform(FunctionId::sort_bytes, [](const Bytes& input) {
        Bytes output = input;
        std::sort(output.begin(), output.end());
        return output;
    });
    add_transform(FunctionId::append_zero, [](const Bytes& input) {
        Bytes output = input;
        output.push_back(0U);
        return output;
    });
    add_transform(FunctionId::strip_trailing_zeroes, [](const Bytes& input) {
        Bytes output = input;
        while (!output.empty() && output.back() == 0U) {
            output.pop_back();
        }
        return output;
    });

    add_invariant(InvariantId::non_empty,
                  [](const Bytes& input) { return !input.empty(); });
    add_invariant(InvariantId::sorted, [](const Bytes& input) {
        return std::is_sorted(input.begin(), input.end());
    });
    add_invariant(InvariantId::size_at_most_32,
                  [](const Bytes& input) { return input.size() <= 32U; });
}

bool FunctionRegistry::add_transform(FunctionId id, Transform transform) {
    if (!transform) {
        return false;
    }
    return transforms_.emplace(id, std::move(transform)).second;
}

bool FunctionRegistry::add_invariant(InvariantId id, Invariant invariant) {
    if (!invariant) {
        return false;
    }
    return invariants_.emplace(id, std::move(invariant)).second;
}

const Transform* FunctionRegistry::find_transform(FunctionId id) const {
    const auto found = transforms_.find(id);
    return found == transforms_.end() ? nullptr : &found->second;
}

const Invariant* FunctionRegistry::find_invariant(InvariantId id) const {
    const auto found = invariants_.find(id);
    return found == invariants_.end() ? nullptr : &found->second;
}

bool SeedCorpus::add(std::string name, Bytes input) {
    if (name.empty()) {
        return false;
    }
    const auto duplicate = std::find_if(
        entries_.begin(), entries_.end(),
        [&name](const SeedCase& entry) { return entry.name == name; });
    if (duplicate != entries_.end()) {
        return false;
    }
    entries_.push_back({std::move(name), std::move(input)});
    return true;
}

const std::vector<SeedCase>& SeedCorpus::entries() const noexcept {
    return entries_;
}

Property make_roundtrip(std::string name,
                        FunctionId encoder,
                        FunctionId decoder) {
    return {std::move(name), OracleKind::roundtrip, encoder, decoder,
            InvariantId::non_empty};
}

Property make_idempotence(std::string name, FunctionId function) {
    return {std::move(name), OracleKind::idempotence, function, function,
            InvariantId::non_empty};
}

Property make_invariant(std::string name,
                        FunctionId function,
                        InvariantId invariant) {
    return {std::move(name), OracleKind::invariant, function, function,
            invariant};
}

bool RunReport::success() const noexcept {
    return failures.empty() && passed == executed;
}

std::string RunReport::encode() const {
    std::string output;
    append_line(output, "LFR1");
    append_number(output, seed);
    append_number(output, static_cast<std::uint64_t>(executed));
    append_number(output, static_cast<std::uint64_t>(passed));
    append_number(output, static_cast<std::uint64_t>(failures.size()));

    for (const CaseFailure& failure : failures) {
        append_line(output, hex_encode(failure.property_name));
        append_number(output, static_cast<std::uint64_t>(failure.case_index));
        append_line(output, hex_encode(failure.case_name));
        append_line(output, failure.from_corpus ? "1" : "0");
        append_line(output, hex_encode(failure.input));
        append_line(output, hex_encode(failure.minimized_input));
        append_line(output, hex_encode(failure.message));
    }
    return output;
}

bool RunReport::decode(std::string_view encoded,
                       RunReport& output,
                       std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    std::string_view remaining = encoded;
    std::string_view line;
    if (!take_line(remaining, line) || line != "LFR1") {
        return fail("invalid report header");
    }

    RunReport decoded;
    if (!take_line(remaining, line) || !parse_u64(line, decoded.seed)) {
        return fail("invalid report seed");
    }
    if (!take_line(remaining, line) || !parse_size(line, decoded.executed)) {
        return fail("invalid executed count");
    }
    if (!take_line(remaining, line) || !parse_size(line, decoded.passed)) {
        return fail("invalid passed count");
    }

    std::size_t failure_count = 0;
    if (!take_line(remaining, line) || !parse_size(line, failure_count)) {
        return fail("invalid failure count");
    }
    if (decoded.passed > decoded.executed ||
        failure_count != decoded.executed - decoded.passed) {
        return fail("inconsistent report counts");
    }
    if (failure_count > count_lines(remaining) / 7U) {
        return fail("truncated failure records");
    }

    decoded.failures.reserve(failure_count);
    for (std::size_t index = 0; index < failure_count; ++index) {
        CaseFailure failure;

        if (!take_line(remaining, line) ||
            !hex_decode_string(line, failure.property_name)) {
            return fail("invalid property name");
        }
        if (!take_line(remaining, line) ||
            !parse_size(line, failure.case_index)) {
            return fail("invalid case index");
        }
        if (!take_line(remaining, line) ||
            !hex_decode_string(line, failure.case_name)) {
            return fail("invalid case name");
        }
        if (!take_line(remaining, line) || (line != "0" && line != "1")) {
            return fail("invalid corpus flag");
        }
        failure.from_corpus = line == "1";

        if (!take_line(remaining, line) || !hex_decode(line, failure.input)) {
            return fail("invalid failure input");
        }
        if (!take_line(remaining, line) ||
            !hex_decode(line, failure.minimized_input)) {
            return fail("invalid minimized input");
        }
        if (!take_line(remaining, line) ||
            !hex_decode_string(line, failure.message)) {
            return fail("invalid failure message");
        }

        decoded.failures.push_back(std::move(failure));
    }

    if (!remaining.empty()) {
        return fail("trailing report data");
    }
    output = std::move(decoded);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

RunReport run(const std::vector<Property>& properties,
              const FunctionRegistry& functions,
              const SeedCorpus& corpus,
              const RunConfig& config) {
    RunReport report;
    report.seed = config.seed;
    SplitMix64 random(config.seed);

    for (const Property& property : properties) {
        std::size_t case_index = 0;

        const auto process_case = [&](const std::string& case_name,
                                      const Bytes& input,
                                      bool from_corpus) {
            const Evaluation result = evaluate(property, functions, input);
            ++report.executed;
            if (result.passed) {
                ++report.passed;
            } else {
                const auto still_fails = [&](const Bytes& candidate) {
                    return !evaluate(property, functions, candidate).passed;
                };
                CaseFailure failure;
                failure.property_name = property.name;
                failure.case_index = case_index;
                failure.case_name = case_name;
                failure.from_corpus = from_corpus;
                failure.input = input;
                failure.minimized_input =
                    minimize(input, still_fails, config.shrink_attempt_limit);
                failure.message = result.message;
                report.failures.push_back(std::move(failure));
            }
            ++case_index;
        };

        for (const SeedCase& seed_case : corpus.entries()) {
            process_case(seed_case.name, seed_case.input, true);
        }

        constexpr std::size_t generated_size_limit = 1U << 20U;
        const std::size_t max_size =
            std::min(config.max_input_size, generated_size_limit);
        const std::uint64_t length_range =
            static_cast<std::uint64_t>(max_size) + 1U;

        for (std::size_t iteration = 0; iteration < config.iterations; ++iteration) {
            const std::size_t length =
                static_cast<std::size_t>(random.next() % length_range);
            Bytes input;
            input.reserve(length);
            for (std::size_t index = 0; index < length; ++index) {
                input.push_back(static_cast<std::uint8_t>(random.next() & 0xffU));
            }
            process_case("generated-" + std::to_string(iteration), input, false);
        }
    }

    return report;
}

} // namespace lumen::fuzzqa
