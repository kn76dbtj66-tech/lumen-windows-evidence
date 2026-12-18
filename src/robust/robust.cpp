#include "lumen/robust/robust.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <utility>

namespace lumen::robust {
namespace {

constexpr std::uint64_t kGoldenRatio = 0x9e3779b97f4a7c15ULL;

[[nodiscard]] std::uint64_t mix(std::uint64_t value) noexcept {
    value += kGoldenRatio;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

class DeterministicRng {
public:
    explicit DeterministicRng(std::uint64_t seed) noexcept : state_(seed) {}

    [[nodiscard]] std::uint64_t next() noexcept {
        state_ += kGoldenRatio;
        std::uint64_t value = state_;
        value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
        value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
        return value ^ (value >> 31U);
    }

    [[nodiscard]] std::size_t bounded(std::size_t bound) noexcept {
        if (bound == 0) {
            return 0;
        }

        const auto bound64 = static_cast<std::uint64_t>(bound);
        const std::uint64_t threshold = (std::uint64_t{0} - bound64) % bound64;
        std::uint64_t value = 0;
        do {
            value = next();
        } while (value < threshold);

        return static_cast<std::size_t>(value % bound64);
    }

private:
    std::uint64_t state_;
};

void apply_mutation(
    Bytes& bytes,
    std::size_t max_bytes,
    DeterministicRng& rng,
    MutationKind& selected) {
    std::array<MutationKind, 7> choices{};
    std::size_t choice_count = 0;

    if (!bytes.empty()) {
        choices[choice_count++] = MutationKind::BitFlip;
        choices[choice_count++] = MutationKind::ByteSet;
        choices[choice_count++] = MutationKind::Erase;
        choices[choice_count++] = MutationKind::Truncate;
        if (bytes.size() > 1) {
            choices[choice_count++] = MutationKind::Swap;
        }
    }
    if (bytes.size() < max_bytes) {
        choices[choice_count++] = MutationKind::Insert;
        if (!bytes.empty()) {
            choices[choice_count++] = MutationKind::Duplicate;
        }
    }

    if (choice_count == 0) {
        selected = MutationKind::Noop;
        return;
    }

    selected = choices[rng.bounded(choice_count)];
    switch (selected) {
    case MutationKind::BitFlip: {
        const std::size_t index = rng.bounded(bytes.size());
        const unsigned int bit = static_cast<unsigned int>(rng.bounded(8));
        bytes[index] ^= static_cast<std::uint8_t>(1U << bit);
        break;
    }
    case MutationKind::ByteSet: {
        const std::size_t index = rng.bounded(bytes.size());
        bytes[index] = static_cast<std::uint8_t>(rng.next() & 0xffU);
        break;
    }
    case MutationKind::Insert: {
        const std::size_t position = rng.bounded(bytes.size() + 1U);
        const auto value = static_cast<std::uint8_t>(rng.next() & 0xffU);
        bytes.insert(
            bytes.begin() + static_cast<std::ptrdiff_t>(position),
            value);
        break;
    }
    case MutationKind::Erase: {
        const std::size_t index = rng.bounded(bytes.size());
        bytes.erase(bytes.begin() + static_cast<std::ptrdiff_t>(index));
        break;
    }
    case MutationKind::Duplicate: {
        const std::size_t source = rng.bounded(bytes.size());
        const std::size_t position = rng.bounded(bytes.size() + 1U);
        const std::uint8_t value = bytes[source];
        bytes.insert(
            bytes.begin() + static_cast<std::ptrdiff_t>(position),
            value);
        break;
    }
    case MutationKind::Swap: {
        const std::size_t first = rng.bounded(bytes.size());
        std::size_t second = rng.bounded(bytes.size() - 1U);
        if (second >= first) {
            ++second;
        }
        std::swap(bytes[first], bytes[second]);
        break;
    }
    case MutationKind::Truncate: {
        bytes.resize(rng.bounded(bytes.size()));
        break;
    }
    case MutationKind::Noop:
        break;
    }
}

[[nodiscard]] std::size_t classification_index(
    ClassificationKind classification) noexcept {
    const auto index = static_cast<std::size_t>(classification);
    if (index < 5U) {
        return index;
    }
    return static_cast<std::size_t>(ClassificationKind::Inconclusive);
}

[[nodiscard]] bool valid_mutation(std::uint8_t value) noexcept {
    return value <= static_cast<std::uint8_t>(MutationKind::Truncate);
}

[[nodiscard]] bool valid_classification(std::uint8_t value) noexcept {
    return value <= static_cast<std::uint8_t>(ClassificationKind::NotRun);
}

void append_u64(Bytes& output, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        output.push_back(static_cast<std::uint8_t>((value >> shift) & 0xffU));
    }
}

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    [[nodiscard]] std::size_t remaining() const noexcept {
        return bytes_.size() - position_;
    }

    [[nodiscard]] bool read_u8(std::uint8_t& value) noexcept {
        if (remaining() < 1U) {
            return false;
        }
        value = bytes_[position_++];
        return true;
    }

    [[nodiscard]] bool read_u64(std::uint64_t& value) noexcept {
        if (remaining() < 8U) {
            return false;
        }
        value = 0;
        for (unsigned int shift = 0; shift < 64U; shift += 8U) {
            value |= static_cast<std::uint64_t>(bytes_[position_++]) << shift;
        }
        return true;
    }

    [[nodiscard]] bool read_bytes(std::uint64_t count, Bytes& output) {
        if (count > static_cast<std::uint64_t>(
                        std::numeric_limits<std::size_t>::max())) {
            return false;
        }
        const auto size = static_cast<std::size_t>(count);
        if (size > remaining()) {
            return false;
        }
        output.assign(
            bytes_.begin() + static_cast<std::ptrdiff_t>(position_),
            bytes_.begin() + static_cast<std::ptrdiff_t>(position_ + size));
        position_ += size;
        return true;
    }

private:
    std::span<const std::uint8_t> bytes_;
    std::size_t position_ = 0;
};

} // namespace

std::vector<FuzzCase> generate_cases(
    std::span<const std::uint8_t> base,
    std::uint64_t seed,
    std::size_t count,
    std::size_t max_bytes) {
    Bytes bounded_base(base.begin(), base.end());
    if (bounded_base.size() > max_bytes) {
        bounded_base.resize(max_bytes);
    }

    std::vector<FuzzCase> cases;
    cases.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        DeterministicRng rng(mix(seed ^ mix(
            static_cast<std::uint64_t>(index) + kGoldenRatio)));
        FuzzCase fuzz_case;
        fuzz_case.seed = seed;
        fuzz_case.index = static_cast<std::uint64_t>(index);
        fuzz_case.bytes = bounded_base;
        apply_mutation(
            fuzz_case.bytes,
            max_bytes,
            rng,
            fuzz_case.mutation);
        cases.push_back(std::move(fuzz_case));
    }
    return cases;
}

Classification classify(
    const RunObservation& observation,
    std::uint64_t hang_threshold_ticks) {
    switch (observation.state) {
    case RunState::Returned:
        return {ClassificationKind::Pass};
    case RunState::Crashed:
        return {ClassificationKind::Crash};
    case RunState::TimedOut:
        return {ClassificationKind::Hang};
    case RunState::StillRunning:
        return {observation.elapsed_ticks >= hang_threshold_ticks
                    ? ClassificationKind::Hang
                    : ClassificationKind::Inconclusive};
    case RunState::NotStarted:
        return {ClassificationKind::NotRun};
    }
    return {ClassificationKind::Inconclusive};
}

std::vector<CorpusEntry> minimize_corpus(
    std::span<const CorpusEntry> corpus) {
    if (corpus.empty()) {
        return {};
    }

    std::set<std::uint64_t> target_coverage;
    std::array<bool, 5> target_classifications{};
    for (const auto& entry : corpus) {
        target_coverage.insert(entry.coverage.begin(), entry.coverage.end());
        target_classifications[classification_index(entry.classification)] = true;
    }

    std::set<std::uint64_t> retained_coverage;
    std::array<bool, 5> retained_classifications{};
    std::vector<bool> selected(corpus.size(), false);
    std::size_t selected_count = 0;

    while (true) {
        std::size_t best_index = corpus.size();
        std::size_t best_score = 0;

        for (std::size_t index = 0; index < corpus.size(); ++index) {
            if (selected[index]) {
                continue;
            }

            const auto& entry = corpus[index];
            std::size_t score = 0;
            for (const auto coverage_id : entry.coverage) {
                if (retained_coverage.find(coverage_id) == retained_coverage.end()) {
                    ++score;
                }
            }

            const auto class_id = classification_index(entry.classification);
            if (target_classifications[class_id] &&
                !retained_classifications[class_id]) {
                ++score;
            }

            const bool better_tie = best_index == corpus.size() ||
                entry.test_case.bytes.size() <
                    corpus[best_index].test_case.bytes.size() ||
                (entry.test_case.bytes.size() ==
                     corpus[best_index].test_case.bytes.size() &&
                 entry.test_case.index <
                     corpus[best_index].test_case.index);

            if (score > best_score || (score == best_score && score > 0U &&
                                        better_tie)) {
                best_score = score;
                best_index = index;
            }
        }

        if (best_index == corpus.size() || best_score == 0U) {
            break;
        }

        selected[best_index] = true;
        ++selected_count;
        const auto& chosen = corpus[best_index];
        retained_coverage.insert(chosen.coverage.begin(), chosen.coverage.end());
        retained_classifications[
            classification_index(chosen.classification)] = true;
    }

    if (selected_count == 0U) {
        selected[0] = true;
    }

    std::vector<CorpusEntry> minimized;
    minimized.reserve(selected_count == 0U ? 1U : selected_count);
    for (std::size_t index = 0; index < corpus.size(); ++index) {
        if (selected[index]) {
            minimized.push_back(corpus[index]);
        }
    }
    return minimized;
}

bool RegressionRegistry::add(RegressionCase entry) {
    if (entry.id.empty() || find(entry.id) != nullptr) {
        return false;
    }
    entries_.push_back(std::move(entry));
    return true;
}

bool RegressionRegistry::erase(std::string_view id) {
    const auto found = std::find_if(
        entries_.begin(),
        entries_.end(),
        [id](const RegressionCase& entry) {
            return std::string_view(entry.id) == id;
        });
    if (found == entries_.end()) {
        return false;
    }
    entries_.erase(found);
    return true;
}

const RegressionCase* RegressionRegistry::find(
    std::string_view id) const noexcept {
    const auto found = std::find_if(
        entries_.begin(),
        entries_.end(),
        [id](const RegressionCase& entry) {
            return std::string_view(entry.id) == id;
        });
    return found == entries_.end() ? nullptr : &*found;
}

std::vector<RegressionCase> RegressionRegistry::snapshot() const {
    auto result = entries_;
    std::sort(
        result.begin(),
        result.end(),
        [](const RegressionCase& left, const RegressionCase& right) {
            return left.id < right.id;
        });
    return result;
}

Bytes encode_corpus(std::span<const CorpusEntry> corpus) {
    Bytes encoded{'L', 'R', 'C', '1'};
    append_u64(encoded, static_cast<std::uint64_t>(corpus.size()));

    for (const auto& entry : corpus) {
        append_u64(encoded, entry.test_case.seed);
        append_u64(encoded, entry.test_case.index);
        encoded.push_back(static_cast<std::uint8_t>(entry.test_case.mutation));
        encoded.push_back(static_cast<std::uint8_t>(entry.classification));
        append_u64(encoded, static_cast<std::uint64_t>(entry.test_case.bytes.size()));
        encoded.insert(
            encoded.end(),
            entry.test_case.bytes.begin(),
            entry.test_case.bytes.end());
        append_u64(encoded, static_cast<std::uint64_t>(entry.coverage.size()));
        for (const auto coverage_id : entry.coverage) {
            append_u64(encoded, coverage_id);
        }
    }
    return encoded;
}

DecodeResult decode_corpus(
    std::span<const std::uint8_t> encoded,
    DecodeLimits limits) {
    const auto failure = [](std::string message) {
        return DecodeResult{{}, std::move(message)};
    };

    if (encoded.size() > limits.max_encoded_bytes) {
        return failure("encoded corpus exceeds configured size limit");
    }
    if (encoded.size() < 4U) {
        return failure("truncated corpus magic");
    }
    if (encoded[0] != static_cast<std::uint8_t>('L') ||
        encoded[1] != static_cast<std::uint8_t>('R') ||
        encoded[2] != static_cast<std::uint8_t>('C') ||
        encoded[3] != static_cast<std::uint8_t>('1')) {
        return failure("invalid corpus magic");
    }

    Reader reader(encoded.subspan(4U));
    std::uint64_t entry_count = 0;
    if (!reader.read_u64(entry_count)) {
        return failure("truncated corpus entry count");
    }
    if (entry_count > limits.max_entries) {
        return failure("corpus entry count exceeds configured limit");
    }
    if (entry_count > static_cast<std::uint64_t>(
                          std::numeric_limits<std::size_t>::max())) {
        return failure("corpus entry count is not representable");
    }
    constexpr std::size_t kMinimumEntryBytes = 34U;
    if (entry_count > reader.remaining() / kMinimumEntryBytes) {
        return failure("corpus entry count exceeds available data");
    }

    std::vector<CorpusEntry> corpus;
    corpus.reserve(static_cast<std::size_t>(entry_count));
    std::uint64_t total_payload = 0;
    const auto payload_limit =
        static_cast<std::uint64_t>(limits.max_total_payload_bytes);

    for (std::uint64_t index = 0; index < entry_count; ++index) {
        CorpusEntry entry;
        std::uint8_t mutation = 0;
        std::uint8_t classification = 0;
        std::uint64_t byte_count = 0;

        if (!reader.read_u64(entry.test_case.seed) ||
            !reader.read_u64(entry.test_case.index) ||
            !reader.read_u8(mutation) ||
            !reader.read_u8(classification) ||
            !reader.read_u64(byte_count)) {
            return failure("truncated corpus entry header");
        }
        if (!valid_mutation(mutation) ||
            !valid_classification(classification)) {
            return failure("invalid corpus enum value");
        }
        if (byte_count > limits.max_bytes_per_case) {
            return failure("case byte count exceeds configured limit");
        }
        if (total_payload > payload_limit ||
            byte_count > payload_limit - total_payload) {
            return failure("corpus payload exceeds configured limit");
        }
        if (!reader.read_bytes(byte_count, entry.test_case.bytes)) {
            return failure("truncated case bytes");
        }
        total_payload += byte_count;

        std::uint64_t coverage_count = 0;
        if (!reader.read_u64(coverage_count)) {
            return failure("truncated coverage count");
        }
        if (coverage_count > limits.max_coverage_per_case) {
            return failure("coverage count exceeds configured limit");
        }
        if (coverage_count > reader.remaining() / 8U) {
            return failure("truncated coverage data");
        }
        if (coverage_count >
            (std::numeric_limits<std::uint64_t>::max() / 8U)) {
            return failure("coverage byte count overflows");
        }
        const std::uint64_t coverage_bytes = coverage_count * 8U;
        if (total_payload > payload_limit ||
            coverage_bytes > payload_limit - total_payload) {
            return failure("corpus payload exceeds configured limit");
        }

        entry.coverage.reserve(static_cast<std::size_t>(coverage_count));
        for (std::uint64_t coverage_index = 0;
             coverage_index < coverage_count;
             ++coverage_index) {
            std::uint64_t coverage_id = 0;
            if (!reader.read_u64(coverage_id)) {
                return failure("truncated coverage data");
            }
            entry.coverage.push_back(coverage_id);
        }

        total_payload += coverage_bytes;
        entry.test_case.mutation = static_cast<MutationKind>(mutation);
        entry.classification =
            static_cast<ClassificationKind>(classification);
        corpus.push_back(std::move(entry));
    }

    if (reader.remaining() != 0U) {
        return failure("trailing bytes after corpus");
    }
    return {std::move(corpus), {}};
}

} // namespace lumen::robust
