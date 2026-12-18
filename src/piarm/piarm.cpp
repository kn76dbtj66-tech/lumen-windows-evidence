#include "lumen/piarm/piarm.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::piarm {
namespace {

constexpr std::array<std::uint32_t, 64> kShaConstants = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

std::uint32_t rotate_right(std::uint32_t value, unsigned int count) {
    return (value >> count) | (value << (32U - count));
}

std::vector<std::string> canonical_tags(const std::vector<std::string>& tags) {
    std::vector<std::string> result = tags;
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

bool is_unreserved(unsigned char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') ||
           value == '-' || value == '_' || value == '.' || value == '~';
}

std::string percent_encode(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (is_unreserved(byte)) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(hex[byte >> 4U]);
            result.push_back(hex[byte & 0x0fU]);
        }
    }
    return result;
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

bool percent_decode(std::string_view value, std::string& result) {
    std::string decoded;
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '%') {
            decoded.push_back(value[index]);
            continue;
        }
        if (index + 2U >= value.size()) {
            return false;
        }
        const int high = hex_value(value[index + 1U]);
        const int low = hex_value(value[index + 2U]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
        index += 2U;
    }
    result = std::move(decoded);
    return true;
}

bool read_line(std::string_view input, std::size_t& position,
               std::string_view& line) {
    const std::size_t end = input.find('\n', position);
    if (end == std::string_view::npos) {
        return false;
    }
    line = input.substr(position, end - position);
    position = end + 1U;
    return true;
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    std::size_t parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(),
                                        parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_u64(std::string_view text, std::uint64_t& value) {
    if (text.empty()) {
        return false;
    }
    std::uint64_t parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(),
                                        parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    value = parsed;
    return true;
}

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte >= 'A' && byte <= 'Z') {
            result.push_back(static_cast<char>(byte + ('a' - 'A')));
        } else {
            result.push_back(static_cast<char>(byte));
        }
    }
    return result;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    return lower_ascii(haystack).find(lower_ascii(needle)) != std::string::npos;
}

bool matches_text(const Profile& profile, std::string_view text,
                  bool include_tags) {
    if (text.empty()) {
        return true;
    }
    const std::array<std::string_view, 10> fields = {
        profile.id, profile.name, profile.toolchain, profile.target,
        profile.compiler_version, profile.sysroot, profile.configuration,
        profile.artifact_name, profile.created_utc, profile.evidence_kind
    };
    for (const auto field : fields) {
        if (contains_ci(field, text)) {
            return true;
        }
    }
    if (include_tags) {
        for (const auto& tag : profile.tags) {
            if (contains_ci(tag, text)) {
                return true;
            }
        }
    }
    return false;
}

std::string_view sort_value(const Profile& profile, SortKey key) {
    switch (key) {
    case SortKey::id:
        return profile.id;
    case SortKey::name:
        return profile.name;
    case SortKey::toolchain:
        return profile.toolchain;
    case SortKey::target:
        return profile.target;
    case SortKey::created_utc:
        return profile.created_utc;
    }
    return profile.id;
}

} // namespace

std::string sha256(std::string_view bytes) {
    std::vector<std::uint8_t> padded;
    padded.reserve(bytes.size() + 72U);
    for (const char character : bytes) {
        padded.push_back(static_cast<std::uint8_t>(
            static_cast<unsigned char>(character)));
    }
    const std::uint64_t bit_length =
        static_cast<std::uint64_t>(bytes.size()) * 8U;
    padded.push_back(0x80U);
    while ((padded.size() % 64U) != 56U) {
        padded.push_back(0U);
    }
    for (unsigned int index = 0; index < 8U; ++index) {
        const unsigned int shift = 56U - (index * 8U);
        padded.push_back(static_cast<std::uint8_t>(
            (bit_length >> shift) & 0xffU));
    }

    std::array<std::uint32_t, 8> hash = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };

    for (std::size_t block = 0; block < padded.size(); block += 64U) {
        std::array<std::uint32_t, 64> words{};
        for (std::size_t index = 0; index < 16U; ++index) {
            const std::size_t offset = block + index * 4U;
            words[index] =
                (static_cast<std::uint32_t>(padded[offset]) << 24U) |
                (static_cast<std::uint32_t>(padded[offset + 1U]) << 16U) |
                (static_cast<std::uint32_t>(padded[offset + 2U]) << 8U) |
                static_cast<std::uint32_t>(padded[offset + 3U]);
        }
        for (std::size_t index = 16U; index < words.size(); ++index) {
            const std::uint32_t s0 =
                rotate_right(words[index - 15U], 7U) ^
                rotate_right(words[index - 15U], 18U) ^
                (words[index - 15U] >> 3U);
            const std::uint32_t s1 =
                rotate_right(words[index - 2U], 17U) ^
                rotate_right(words[index - 2U], 19U) ^
                (words[index - 2U] >> 10U);
            words[index] = words[index - 16U] + s0 +
                           words[index - 7U] + s1;
        }

        std::uint32_t a = hash[0];
        std::uint32_t b = hash[1];
        std::uint32_t c = hash[2];
        std::uint32_t d = hash[3];
        std::uint32_t e = hash[4];
        std::uint32_t f = hash[5];
        std::uint32_t g = hash[6];
        std::uint32_t h = hash[7];

        for (std::size_t index = 0; index < words.size(); ++index) {
            const std::uint32_t sum1 =
                rotate_right(e, 6U) ^ rotate_right(e, 11U) ^
                rotate_right(e, 25U);
            const std::uint32_t choice = (e & f) ^ ((~e) & g);
            const std::uint32_t temp1 =
                h + sum1 + choice + kShaConstants[index] + words[index];
            const std::uint32_t sum0 =
                rotate_right(a, 2U) ^ rotate_right(a, 13U) ^
                rotate_right(a, 22U);
            const std::uint32_t majority =
                (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = sum0 + majority;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        hash[0] += a;
        hash[1] += b;
        hash[2] += c;
        hash[3] += d;
        hash[4] += e;
        hash[5] += f;
        hash[6] += g;
        hash[7] += h;
    }

    std::ostringstream output;
    output << std::hex << std::setfill('0');
    for (const std::uint32_t word : hash) {
        output << std::setw(8) << word;
    }
    return output.str();
}

Validation validate_profile(const Profile& profile) {
    if (profile.id.empty() || profile.name.empty()) {
        return {false, "profile ID and name must be nonempty"};
    }
    if (profile.toolchain != "gcc" && profile.toolchain != "clang") {
        return {false, "unsupported synthetic toolchain"};
    }
    if (profile.target != "aarch64-pi5") {
        return {false, "unsupported synthetic target"};
    }
    if (profile.compiler_version.empty() || profile.sysroot.empty()) {
        return {false, "compiler version and sysroot template are required"};
    }
    if (profile.configuration != "debug" &&
        profile.configuration != "release") {
        return {false, "configuration must be debug or release"};
    }
    if (profile.artifact_name.empty() || profile.created_utc.empty()) {
        return {false, "artifact name and creation label are required"};
    }
    if (profile.evidence_kind != "synthetic") {
        return {false, "only synthetic evidence is accepted"};
    }
    for (const auto& tag : profile.tags) {
        if (tag.empty()) {
            return {false, "tags must be nonempty"};
        }
    }
    if (profile.artifact_size != profile.artifact_payload.size()) {
        return {false, "artifact size does not match synthetic payload"};
    }
    if (profile.artifact_sha256 != sha256(profile.artifact_payload)) {
        return {false, "artifact SHA-256 does not match synthetic payload"};
    }
    return {true, "synthetic evidence is valid"};
}

std::string encode_profile(const Profile& profile) {
    std::string output = "PIARM-PROFILE-1\n";
    output += "id=" + percent_encode(profile.id) + "\n";
    output += "name=" + percent_encode(profile.name) + "\n";
    output += "toolchain=" + percent_encode(profile.toolchain) + "\n";
    output += "target=" + percent_encode(profile.target) + "\n";
    output += "compiler_version=" + percent_encode(profile.compiler_version) +
              "\n";
    output += "sysroot=" + percent_encode(profile.sysroot) + "\n";
    output += "configuration=" + percent_encode(profile.configuration) + "\n";
    output += "artifact_name=" + percent_encode(profile.artifact_name) + "\n";
    output += "artifact_payload=" +
              percent_encode(profile.artifact_payload) + "\n";
    output += "artifact_size=" + std::to_string(profile.artifact_size) + "\n";
    output += "artifact_sha256=" + percent_encode(profile.artifact_sha256) +
              "\n";
    output += "created_utc=" + percent_encode(profile.created_utc) + "\n";

    const auto tags = canonical_tags(profile.tags);
    output += "tags=";
    for (std::size_t index = 0; index < tags.size(); ++index) {
        if (index != 0U) {
            output.push_back(',');
        }
        output += percent_encode(tags[index]);
    }
    output += "\n";
    output += "evidence_kind=" + percent_encode(profile.evidence_kind) + "\n";
    return output;
}

bool decode_profile(std::string_view encoded, Profile& profile,
                    std::string* error) {
    constexpr std::array<std::string_view, 14> field_names = {
        "id", "name", "toolchain", "target", "compiler_version", "sysroot",
        "configuration", "artifact_name", "artifact_payload", "artifact_size",
        "artifact_sha256", "created_utc", "tags", "evidence_kind"
    };

    std::size_t position = 0;
    std::string_view line;
    if (!read_line(encoded, position, line) || line != "PIARM-PROFILE-1") {
        set_error(error, "invalid profile header");
        return false;
    }

    std::map<std::string, std::string, std::less<>> raw_fields;
    while (position < encoded.size()) {
        if (!read_line(encoded, position, line)) {
            set_error(error, "profile line is missing its terminator");
            return false;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) {
            set_error(error, "profile field has no value separator");
            return false;
        }
        const std::string key(line.substr(0, equals));
        const bool known = std::find(field_names.begin(), field_names.end(),
                                     std::string_view(key)) != field_names.end();
        if (!known || !raw_fields.emplace(
                          key, std::string(line.substr(equals + 1U))).second) {
            set_error(error, "unknown or repeated profile field");
            return false;
        }
    }
    if (raw_fields.size() != field_names.size()) {
        set_error(error, "profile is missing fields");
        return false;
    }

    Profile decoded;
    const auto decode_field = [&](std::string_view key,
                                  std::string& destination) {
        const auto found = raw_fields.find(key);
        return found != raw_fields.end() &&
               percent_decode(found->second, destination);
    };
    if (!decode_field("id", decoded.id) ||
        !decode_field("name", decoded.name) ||
        !decode_field("toolchain", decoded.toolchain) ||
        !decode_field("target", decoded.target) ||
        !decode_field("compiler_version", decoded.compiler_version) ||
        !decode_field("sysroot", decoded.sysroot) ||
        !decode_field("configuration", decoded.configuration) ||
        !decode_field("artifact_name", decoded.artifact_name) ||
        !decode_field("artifact_payload", decoded.artifact_payload) ||
        !decode_field("artifact_sha256", decoded.artifact_sha256) ||
        !decode_field("created_utc", decoded.created_utc) ||
        !decode_field("evidence_kind", decoded.evidence_kind)) {
        set_error(error, "invalid percent escape in profile field");
        return false;
    }

    const auto size_field = raw_fields.find("artifact_size");
    if (size_field == raw_fields.end() ||
        !parse_u64(size_field->second, decoded.artifact_size)) {
        set_error(error, "invalid artifact size");
        return false;
    }

    const auto tags_field = raw_fields.find("tags");
    if (tags_field == raw_fields.end()) {
        set_error(error, "profile is missing tags");
        return false;
    }
    std::string_view raw_tags = tags_field->second;
    while (!raw_tags.empty()) {
        const std::size_t comma = raw_tags.find(',');
        const std::string_view raw_tag =
            comma == std::string_view::npos ? raw_tags
                                            : raw_tags.substr(0, comma);
        std::string tag;
        if (!percent_decode(raw_tag, tag) || tag.empty()) {
            set_error(error, "invalid encoded tag");
            return false;
        }
        decoded.tags.push_back(std::move(tag));
        if (comma == std::string_view::npos) {
            raw_tags = {};
        } else {
            raw_tags.remove_prefix(comma + 1U);
            if (raw_tags.empty()) {
                set_error(error, "empty tag in profile");
                return false;
            }
        }
    }
    decoded.tags = canonical_tags(decoded.tags);

    const Validation validation = validate_profile(decoded);
    if (!validation.ok) {
        set_error(error, validation.message);
        return false;
    }
    profile = std::move(decoded);
    set_error(error, {});
    return true;
}

const std::vector<Preset>& presets() {
    static const std::vector<Preset> values = {
        {"pi5-clang-debug", "Pi 5 Clang Debug", "clang", "aarch64-pi5",
         "18.1", "pi5-sdk-template-v1", "debug", {"arm64", "debug"}},
        {"pi5-clang-release", "Pi 5 Clang Release", "clang", "aarch64-pi5",
         "18.1", "pi5-sdk-template-v1", "release", {"arm64", "release"}},
        {"pi5-gcc-release", "Pi 5 GCC Release", "gcc", "aarch64-pi5",
         "13.2", "pi5-sdk-template-v1", "release", {"arm64", "release"}}
    };
    return values;
}

std::optional<Profile> make_profile_from_preset(
    std::string_view preset_id, std::string id, std::string name,
    std::string artifact_name, std::string artifact_payload,
    std::string created_utc) {
    const auto& available = presets();
    const auto found = std::find_if(
        available.begin(), available.end(),
        [preset_id](const Preset& preset) { return preset.id == preset_id; });
    if (found == available.end()) {
        return std::nullopt;
    }

    Profile profile;
    profile.id = std::move(id);
    profile.name = std::move(name);
    profile.toolchain = found->toolchain;
    profile.target = found->target;
    profile.compiler_version = found->compiler_version;
    profile.sysroot = found->sysroot;
    profile.configuration = found->configuration;
    profile.artifact_name = std::move(artifact_name);
    profile.artifact_payload = std::move(artifact_payload);
    profile.artifact_size = profile.artifact_payload.size();
    profile.artifact_sha256 = sha256(profile.artifact_payload);
    profile.created_utc = std::move(created_utc);
    profile.tags = found->tags;
    profile.evidence_kind = "synthetic";

    if (!validate_profile(profile).ok) {
        return std::nullopt;
    }
    return profile;
}

bool Registry::add(Profile profile, std::string* error) {
    profile.tags = canonical_tags(profile.tags);
    const Validation validation = validate_profile(profile);
    if (!validation.ok) {
        set_error(error, validation.message);
        return false;
    }
    if (entries_.find(profile.id) != entries_.end()) {
        set_error(error, "profile ID already exists");
        return false;
    }
    const std::string key = profile.id;
    entries_.emplace(key, std::move(profile));
    set_error(error, {});
    return true;
}

bool Registry::erase(std::string_view id) {
    return entries_.erase(std::string{id}) != 0U;
}

const Profile* Registry::find(std::string_view id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::size_t Registry::size() const noexcept {
    return entries_.size();
}

std::vector<Profile> Registry::all() const {
    std::vector<Profile> result;
    result.reserve(entries_.size());
    for (const auto& entry : entries_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<Profile> Registry::search(const SearchOptions& options) const {
    std::vector<Profile> result;
    for (const auto& entry : entries_) {
        const Profile& profile = entry.second;
        if (!options.toolchain.empty() &&
            profile.toolchain != options.toolchain) {
            continue;
        }
        if (!options.target.empty() && profile.target != options.target) {
            continue;
        }
        if (!matches_text(profile, options.text, options.include_tags)) {
            continue;
        }
        const bool has_all_tags = std::all_of(
            options.required_tags.begin(), options.required_tags.end(),
            [&profile](const std::string& tag) {
                return std::find(profile.tags.begin(), profile.tags.end(),
                                 tag) != profile.tags.end();
            });
        if (has_all_tags) {
            result.push_back(profile);
        }
    }

    std::sort(result.begin(), result.end(),
              [&options](const Profile& left, const Profile& right) {
                  const std::string_view left_value =
                      sort_value(left, options.sort_key);
                  const std::string_view right_value =
                      sort_value(right, options.sort_key);
                  if (left_value == right_value) {
                      return left.id < right.id;
                  }
                  return options.descending ? left_value > right_value
                                            : left_value < right_value;
              });
    return result;
}

std::string Registry::export_all() const {
    std::string output = "PIARM-REGISTRY-1\n";
    output += std::to_string(entries_.size()) + "\n";
    for (const auto& entry : entries_) {
        const std::string frame = encode_profile(entry.second);
        output += std::to_string(frame.size()) + "\n";
        output += frame;
    }
    return output;
}

bool Registry::import_all(std::string_view encoded, std::string* error) {
    std::size_t position = 0;
    std::string_view line;
    if (!read_line(encoded, position, line) || line != "PIARM-REGISTRY-1") {
        set_error(error, "invalid registry header");
        return false;
    }

    std::size_t count = 0;
    if (!read_line(encoded, position, line) || !parse_size(line, count)) {
        set_error(error, "invalid registry profile count");
        return false;
    }

    auto candidate = entries_;
    std::set<std::string, std::less<>> imported_ids;
    for (std::size_t index = 0; index < count; ++index) {
        std::size_t frame_size = 0;
        if (!read_line(encoded, position, line) ||
            !parse_size(line, frame_size) ||
            frame_size > encoded.size() - position) {
            set_error(error, "invalid registry frame size");
            return false;
        }

        Profile profile;
        const std::string_view frame = encoded.substr(position, frame_size);
        position += frame_size;
        if (!decode_profile(frame, profile, error)) {
            return false;
        }
        if (!imported_ids.emplace(profile.id).second) {
            set_error(error, "duplicate profile ID in import");
            return false;
        }
        candidate.insert_or_assign(profile.id, std::move(profile));
    }

    if (position != encoded.size()) {
        set_error(error, "extra data after registry frames");
        return false;
    }
    entries_.swap(candidate);
    set_error(error, {});
    return true;
}

} // namespace lumen::piarm
