#ifndef LUMEN_CONVMEM_CONVMEM_HPP
#define LUMEN_CONVMEM_CONVMEM_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace lumen::convmem {

enum class Tier : std::uint8_t {
    Session = 0,
    LongTerm = 1
};

enum class Category : std::uint8_t {
    Venue = 0,
    Profile = 1,
    Language = 2,
    SafetyCap = 3,
    Custom = 4
};

enum class StoreResult : std::uint8_t {
    Stored,
    IgnoredConflict,
    Invalid,
    SecretRejected
};

struct Preference {
    Tier tier = Tier::Session;
    Category category = Category::Custom;
    std::string key;
    std::string value;
    std::string provenance;
    double confidence = 0.0;
    std::optional<std::int64_t> expires_at;
    bool explicit_choice = false;
    std::int64_t updated_at = 0;
};

class ConversationMemory {
public:
    // The caller supplies and advances the deterministic virtual clock.
    explicit ConversationMemory(std::int64_t now = 0) noexcept;

    [[nodiscard]] std::int64_t now() const noexcept;
    void set_time(std::int64_t now) noexcept;
    [[nodiscard]] bool advance(std::int64_t seconds) noexcept;

    // updated_at is set from the virtual clock. Session records take
    // precedence over long-term records when resolving the same key.
    [[nodiscard]] StoreResult remember(Preference preference);

    [[nodiscard]] std::optional<Preference> find(
        std::string_view key,
        Tier tier) const;

    [[nodiscard]] std::optional<Preference> effective(
        std::string_view key) const;

    [[nodiscard]] bool forget_item(
        std::string_view key,
        std::optional<Tier> tier = std::nullopt);

    void forget_all() noexcept;

    [[nodiscard]] bool erase_item(
        std::string_view key,
        std::optional<Tier> tier = std::nullopt);

    void erase_all() noexcept;

    [[nodiscard]] std::size_t size() const noexcept;

    // Versioned, deterministic, local-only text format. String fields are
    // hex encoded so arbitrary UTF-8 and line breaks round-trip safely.
    [[nodiscard]] std::string serialize() const;
    [[nodiscard]] static std::optional<ConversationMemory> deserialize(
        std::string_view data);

private:
    using RecordKey = std::pair<Tier, std::string>;

    std::int64_t now_;
    std::map<RecordKey, Preference> records_;
};

} // namespace lumen::convmem

#endif // LUMEN_CONVMEM_CONVMEM_HPP
