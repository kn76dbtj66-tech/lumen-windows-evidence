#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fuzzqa {

using Bytes = std::vector<std::uint8_t>;

enum class FunctionId : std::uint32_t {
    identity = 1,
    reverse = 2,
    sort_bytes = 3,
    append_zero = 4,
    strip_trailing_zeroes = 5,
    custom_begin = 1024
};

enum class InvariantId : std::uint32_t {
    non_empty = 1,
    sorted = 2,
    size_at_most_32 = 3,
    custom_begin = 1024
};

using Transform = std::function<Bytes(const Bytes&)>;
using Invariant = std::function<bool(const Bytes&)>;

class FunctionRegistry {
public:
    FunctionRegistry();

    bool add_transform(FunctionId id, Transform transform);
    bool add_invariant(InvariantId id, Invariant invariant);

    const Transform* find_transform(FunctionId id) const;
    const Invariant* find_invariant(InvariantId id) const;

private:
    std::map<FunctionId, Transform> transforms_;
    std::map<InvariantId, Invariant> invariants_;
};

struct SeedCase {
    std::string name;
    Bytes input;
};

class SeedCorpus {
public:
    bool add(std::string name, Bytes input);
    const std::vector<SeedCase>& entries() const noexcept;

private:
    std::vector<SeedCase> entries_;
};

enum class OracleKind : std::uint8_t {
    roundtrip,
    idempotence,
    invariant
};

struct Property {
    std::string name;
    OracleKind oracle = OracleKind::idempotence;
    FunctionId primary = FunctionId::identity;
    FunctionId secondary = FunctionId::identity;
    InvariantId invariant = InvariantId::non_empty;
};

Property make_roundtrip(std::string name, FunctionId encoder, FunctionId decoder);
Property make_idempotence(std::string name, FunctionId function);
Property make_invariant(std::string name, FunctionId function, InvariantId invariant);

struct RunConfig {
    std::uint64_t seed = 1;
    std::size_t iterations = 100;
    std::size_t max_input_size = 64;
    std::size_t shrink_attempt_limit = 4096;
};

struct CaseFailure {
    std::string property_name;
    std::size_t case_index = 0;
    std::string case_name;
    bool from_corpus = false;
    Bytes input;
    Bytes minimized_input;
    std::string message;

    friend bool operator==(const CaseFailure&, const CaseFailure&) = default;
};

struct RunReport {
    std::uint64_t seed = 0;
    std::size_t executed = 0;
    std::size_t passed = 0;
    std::vector<CaseFailure> failures;

    bool success() const noexcept;
    std::string encode() const;
    static bool decode(std::string_view encoded, RunReport& output,
                       std::string* error = nullptr);

    friend bool operator==(const RunReport&, const RunReport&) = default;
};

RunReport run(const std::vector<Property>& properties,
              const FunctionRegistry& functions,
              const SeedCorpus& corpus,
              const RunConfig& config = {});

} // namespace lumen::fuzzqa
