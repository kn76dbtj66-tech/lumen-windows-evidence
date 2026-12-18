#include "lumen/fxprev/fxprev.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace lumen::fxprev {
namespace {

constexpr double kMaxDurationSeconds = 86400.0;
constexpr double kMaxRawStrobeHz = 100.0;
constexpr std::size_t kMaxFixtures = 1024;
constexpr std::size_t kMaxKeysPerTrack = 4096;
constexpr std::size_t kMaxKeysPerVariant = 100000;
constexpr std::size_t kMaxStringBytes = 1024;
constexpr std::size_t kMaxInputBytes = 64U * 1024U * 1024U;

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

bool valid_text(const std::string& value) {
    return !value.empty() && value.size() <= kMaxStringBytes;
}

bool valid_attributes(const Attributes& v) {
    return std::isfinite(v.intensity) && v.intensity >= 0.0 &&
           v.intensity <= 1.0 && std::isfinite(v.strobe_hz) &&
           v.strobe_hz >= 0.0 && v.strobe_hz <= kMaxRawStrobeHz &&
           std::isfinite(v.red) && v.red >= 0.0 && v.red <= 1.0 &&
           std::isfinite(v.green) && v.green >= 0.0 && v.green <= 1.0 &&
           std::isfinite(v.blue) && v.blue >= 0.0 && v.blue <= 1.0 &&
           std::isfinite(v.pan) && v.pan >= -1.0 && v.pan <= 1.0 &&
           std::isfinite(v.tilt) && v.tilt >= -1.0 && v.tilt <= 1.0;
}

bool validate_variant(const EffectVariant& variant,
                      const std::vector<Fixture>& fixtures,
                      double duration, std::string* error) {
    if (!valid_text(variant.name)) {
        return fail(error, "variant name is empty or too long");
    }
    if (variant.tracks.size() != fixtures.size()) {
        return fail(error, "each variant must have one track per fixture");
    }

    std::size_t total_keys = 0;
    for (std::size_t i = 0; i < variant.tracks.size(); ++i) {
        const Track& track = variant.tracks[i];
        if (!valid_text(track.fixture_id)) {
            return fail(error, "track fixture id is empty or too long");
        }

        bool fixture_found = false;
        for (const Fixture& fixture : fixtures) {
            fixture_found = fixture_found || fixture.id == track.fixture_id;
        }
        if (!fixture_found) {
            return fail(error, "track references an unknown fixture");
        }
        for (std::size_t earlier = 0; earlier < i; ++earlier) {
            if (variant.tracks[earlier].fixture_id == track.fixture_id) {
                return fail(error, "duplicate track fixture id");
            }
        }

        if (track.keyframes.size() < 2 ||
            track.keyframes.size() > kMaxKeysPerTrack) {
            return fail(error, "track keyframe count is out of range");
        }
        total_keys += track.keyframes.size();
        if (total_keys > kMaxKeysPerVariant) {
            return fail(error, "variant has too many keyframes");
        }
        if (track.keyframes.front().time_seconds != 0.0 ||
            track.keyframes.back().time_seconds != duration) {
            return fail(error, "tracks must start at zero and end at duration");
        }

        double previous = -1.0;
        for (const Keyframe& key : track.keyframes) {
            if (!std::isfinite(key.time_seconds) ||
                key.time_seconds < 0.0 || key.time_seconds > duration ||
                key.time_seconds <= previous) {
                return fail(error, "keyframe times must be finite and increasing");
            }
            if (!valid_attributes(key.values)) {
                return fail(error, "keyframe attributes are out of range");
            }
            previous = key.time_seconds;
        }
    }
    return true;
}

Attributes interpolate(const Attributes& a, const Attributes& b, double t) {
    const auto mix = [t](double x, double y) { return x + (y - x) * t; };
    return {mix(a.intensity, b.intensity),
            mix(a.strobe_hz, b.strobe_hz),
            mix(a.red, b.red),
            mix(a.green, b.green),
            mix(a.blue, b.blue),
            mix(a.pan, b.pan),
            mix(a.tilt, b.tilt)};
}

Attributes sample_track(const Track& track, double time) {
    const auto upper = std::upper_bound(
        track.keyframes.begin(), track.keyframes.end(), time,
        [](double value, const Keyframe& key) {
            return value < key.time_seconds;
        });
    if (upper == track.keyframes.begin()) {
        return upper->values;
    }
    if (upper == track.keyframes.end()) {
        return track.keyframes.back().values;
    }
    const Keyframe& right = *upper;
    const Keyframe& left = *(upper - 1);
    const double fraction =
        (time - left.time_seconds) / (right.time_seconds - left.time_seconds);
    return interpolate(left.values, right.values, fraction);
}

double wrapped_time(double time, double phase, double duration) {
    double result = std::fmod(time, duration);
    if (result < 0.0) {
        result += duration;
    }
    result += phase * duration;
    if (result >= duration) {
        result -= duration;
    }
    return result;
}

const Track& find_track(const EffectVariant& variant, const std::string& id) {
    const auto it = std::find_if(
        variant.tracks.begin(), variant.tracks.end(),
        [&id](const Track& track) { return track.fixture_id == id; });
    return *it; // Session validation guarantees that the track exists.
}

Attributes capped(Attributes value, const SafetyCaps& caps) {
    value.intensity = std::min(value.intensity, caps.max_intensity);
    value.strobe_hz = std::min(value.strobe_hz, caps.max_strobe_hz);
    return value;
}

Attributes subtract(const Attributes& b, const Attributes& a) {
    return {b.intensity - a.intensity,
            b.strobe_hz - a.strobe_hz,
            b.red - a.red,
            b.green - a.green,
            b.blue - a.blue,
            b.pan - a.pan,
            b.tilt - a.tilt};
}

Frame render_validated(const Session& session, const EffectVariant& variant,
                       double time) {
    Frame frame;
    frame.time_seconds = time;
    frame.variant_name = variant.name;
    frame.fixtures.reserve(session.fixtures.size());

    for (const Fixture& fixture : session.fixtures) {
        const double local_time =
            wrapped_time(time, fixture.phase_offset, session.duration_seconds);
        const Attributes values =
            capped(sample_track(find_track(variant, fixture.id), local_time),
                   session.caps);
        frame.fixtures.push_back(
            {fixture.id, fixture.position, fixture.phase_offset, values});
    }
    return frame;
}

void append_number(std::string& out, double value) {
    char buffer[128];
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), value, std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        throw std::runtime_error("could not format preview number");
    }
    out.append(buffer, result.ptr);
}

std::string to_hex(std::string_view bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 0x0f]);
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::optional<std::string> from_hex(std::string_view hex) {
    if (hex.empty() || hex.size() % 2 != 0) {
        return std::nullopt;
    }
    std::string result;
    result.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int high = hex_value(hex[i]);
        const int low = hex_value(hex[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return result;
}

class Reader {
public:
    Reader(std::string_view data, std::string* error)
        : input_{std::string(data)}, error_(error) {
        input_.imbue(std::locale::classic());
    }

    bool token(std::string& value) {
        if (!(input_ >> value)) {
            return fail(error_, "unexpected end of preview data");
        }
        return true;
    }

    bool expect(std::string_view expected) {
        std::string value;
        return token(value) &&
               (value == expected || fail(error_, "unexpected preview token"));
    }

    bool number(double& value) {
        std::string text;
        if (!token(text)) {
            return false;
        }
        const auto result = std::from_chars(
            text.data(), text.data() + text.size(), value,
            std::chars_format::general);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
            !std::isfinite(value)) {
            return fail(error_, "invalid preview number");
        }
        return true;
    }

    bool count(std::size_t& value, std::size_t maximum) {
        std::string text;
        if (!token(text)) {
            return false;
        }
        unsigned long long parsed = 0;
        const auto result =
            std::from_chars(text.data(), text.data() + text.size(), parsed);
        if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
            parsed > static_cast<unsigned long long>(maximum)) {
            return fail(error_, "invalid preview count");
        }
        value = static_cast<std::size_t>(parsed);
        return true;
    }

    bool hex_string(std::string& value) {
        std::string text;
        if (!token(text)) {
            return false;
        }
        auto decoded = from_hex(text);
        if (!decoded) {
            return fail(error_, "invalid hex string");
        }
        value = std::move(*decoded);
        return true;
    }

    bool finish() {
        input_ >> std::ws;
        return input_.eof() || fail(error_, "trailing preview data");
    }

private:
    std::istringstream input_;
    std::string* error_;
};

void append_variant(std::string& out, char slot, const EffectVariant& variant) {
    out += "VAR ";
    out.push_back(slot);
    out.push_back(' ');
    out += to_hex(variant.name);
    out.push_back(' ');
    out += std::to_string(variant.tracks.size());
    out.push_back('\n');

    for (const Track& track : variant.tracks) {
        out += "TRACK ";
        out += to_hex(track.fixture_id);
        out.push_back(' ');
        out += std::to_string(track.keyframes.size());
        out.push_back('\n');
        for (const Keyframe& key : track.keyframes) {
            out += "KEY ";
            append_number(out, key.time_seconds);
            const Attributes& v = key.values;
            const double values[] = {v.intensity, v.strobe_hz, v.red, v.green,
                                     v.blue, v.pan, v.tilt};
            for (double value : values) {
                out.push_back(' ');
                append_number(out, value);
            }
            out.push_back('\n');
        }
    }
    out += "ENDVAR\n";
}

bool read_variant(Reader& reader, char expected_slot, EffectVariant& variant) {
    std::string slot;
    std::size_t track_count = 0;
    if (!reader.expect("VAR") || !reader.token(slot) ||
        slot != std::string(1, expected_slot) ||
        !reader.hex_string(variant.name) ||
        !reader.count(track_count, kMaxFixtures)) {
        return false;
    }
    variant.tracks.reserve(track_count);
    std::size_t total_keys = 0;

    for (std::size_t i = 0; i < track_count; ++i) {
        Track track;
        std::size_t key_count = 0;
        if (!reader.expect("TRACK") || !reader.hex_string(track.fixture_id) ||
            !reader.count(key_count, kMaxKeysPerTrack)) {
            return false;
        }
        if (key_count > kMaxKeysPerVariant - total_keys) {
            return fail(nullptr, "variant has too many keyframes");
        }
        total_keys += key_count;
        track.keyframes.reserve(key_count);
        for (std::size_t k = 0; k < key_count; ++k) {
            Keyframe key;
            if (!reader.expect("KEY") || !reader.number(key.time_seconds) ||
                !reader.number(key.values.intensity) ||
                !reader.number(key.values.strobe_hz) ||
                !reader.number(key.values.red) ||
                !reader.number(key.values.green) ||
                !reader.number(key.values.blue) ||
                !reader.number(key.values.pan) ||
                !reader.number(key.values.tilt)) {
                return false;
            }
            track.keyframes.push_back(key);
        }
        variant.tracks.push_back(std::move(track));
    }
    return reader.expect("ENDVAR");
}

} // namespace

bool validate(const Session& session, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!std::isfinite(session.duration_seconds) ||
        session.duration_seconds <= 0.0 ||
        session.duration_seconds > kMaxDurationSeconds) {
        return fail(error, "duration must be finite and in (0, 86400]");
    }
    if (!std::isfinite(session.caps.max_intensity) ||
        session.caps.max_intensity < 0.0 ||
        session.caps.max_intensity > kMaxIntensityCap ||
        !std::isfinite(session.caps.max_strobe_hz) ||
        session.caps.max_strobe_hz < 0.0 ||
        session.caps.max_strobe_hz > kMaxStrobeCapHz) {
        return fail(error, "safety caps exceed the allowed ceiling");
    }
    if (session.fixtures.empty() || session.fixtures.size() > kMaxFixtures) {
        return fail(error, "fixture count is out of range");
    }

    for (std::size_t i = 0; i < session.fixtures.size(); ++i) {
        const Fixture& fixture = session.fixtures[i];
        if (!valid_text(fixture.id)) {
            return fail(error, "fixture id is empty or too long");
        }
        if (!std::isfinite(fixture.position.x) ||
            !std::isfinite(fixture.position.y) ||
            !std::isfinite(fixture.phase_offset) ||
            fixture.phase_offset < 0.0 || fixture.phase_offset >= 1.0) {
            return fail(error, "fixture position or phase is invalid");
        }
        for (std::size_t earlier = 0; earlier < i; ++earlier) {
            if (session.fixtures[earlier].id == fixture.id) {
                return fail(error, "duplicate fixture id");
            }
        }
    }

    if (!validate_variant(session.a, session.fixtures,
                          session.duration_seconds, error) ||
        !validate_variant(session.b, session.fixtures,
                          session.duration_seconds, error)) {
        return false;
    }
    return true;
}

bool tighten_caps(Session& session, SafetyCaps requested, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!validate(session, error)) {
        return false;
    }
    if (!std::isfinite(requested.max_intensity) ||
        requested.max_intensity < 0.0 ||
        requested.max_intensity > kMaxIntensityCap ||
        !std::isfinite(requested.max_strobe_hz) ||
        requested.max_strobe_hz < 0.0 ||
        requested.max_strobe_hz > kMaxStrobeCapHz) {
        return fail(error, "requested safety caps are out of range");
    }
    session.caps.max_intensity =
        std::min(session.caps.max_intensity, requested.max_intensity);
    session.caps.max_strobe_hz =
        std::min(session.caps.max_strobe_hz, requested.max_strobe_hz);
    return true;
}

Frame render(const Session& session, VariantSlot variant, double time_seconds) {
    std::string error;
    if (!validate(session, &error)) {
        throw std::invalid_argument(error);
    }
    if (!std::isfinite(time_seconds)) {
        throw std::invalid_argument("preview time must be finite");
    }
    if (variant != VariantSlot::a && variant != VariantSlot::b) {
        throw std::invalid_argument("unknown preview variant");
    }
    return render_validated(session,
                            variant == VariantSlot::a ? session.a : session.b,
                            time_seconds);
}

Comparison compare(const Session& session, double time_seconds) {
    std::string error;
    if (!validate(session, &error)) {
        throw std::invalid_argument(error);
    }
    if (!std::isfinite(time_seconds)) {
        throw std::invalid_argument("preview time must be finite");
    }

    const Frame frame_a = render_validated(session, session.a, time_seconds);
    const Frame frame_b = render_validated(session, session.b, time_seconds);
    Comparison result;
    result.time_seconds = time_seconds;
    result.fixtures.reserve(session.fixtures.size());
    for (std::size_t i = 0; i < frame_a.fixtures.size(); ++i) {
        const FixturePreview& a = frame_a.fixtures[i];
        const FixturePreview& b = frame_b.fixtures[i];
        result.fixtures.push_back({a, b, subtract(b.values, a.values)});
    }
    return result;
}

std::string encode(const Session& session) {
    std::string error;
    if (!validate(session, &error)) {
        throw std::invalid_argument(error);
    }

    std::string out = "FXPREV 1\nSESSION ";
    append_number(out, session.duration_seconds);
    out.push_back(' ');
    append_number(out, session.caps.max_intensity);
    out.push_back(' ');
    append_number(out, session.caps.max_strobe_hz);
    out.push_back(' ');
    out += std::to_string(session.fixtures.size());
    out.push_back('\n');

    for (const Fixture& fixture : session.fixtures) {
        out += "FIX ";
        out += to_hex(fixture.id);
        out.push_back(' ');
        append_number(out, fixture.position.x);
        out.push_back(' ');
        append_number(out, fixture.position.y);
        out.push_back(' ');
        append_number(out, fixture.phase_offset);
        out.push_back('\n');
    }
    append_variant(out, 'A', session.a);
    append_variant(out, 'B', session.b);
    out += "END\n";
    return out;
}

std::optional<Session> decode(std::string_view data, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (data.size() > kMaxInputBytes) {
        fail(error, "preview data is too large");
        return std::nullopt;
    }

    Reader reader(data, error);
    Session session;
    std::size_t fixture_count = 0;
    if (!reader.expect("FXPREV") || !reader.expect("1") ||
        !reader.expect("SESSION") ||
        !reader.number(session.duration_seconds) ||
        !reader.number(session.caps.max_intensity) ||
        !reader.number(session.caps.max_strobe_hz) ||
        !reader.count(fixture_count, kMaxFixtures)) {
        return std::nullopt;
    }

    session.fixtures.reserve(fixture_count);
    for (std::size_t i = 0; i < fixture_count; ++i) {
        Fixture fixture;
        if (!reader.expect("FIX") || !reader.hex_string(fixture.id) ||
            !reader.number(fixture.position.x) ||
            !reader.number(fixture.position.y) ||
            !reader.number(fixture.phase_offset)) {
            return std::nullopt;
        }
        session.fixtures.push_back(std::move(fixture));
    }
    if (!read_variant(reader, 'A', session.a) ||
        !read_variant(reader, 'B', session.b) || !reader.expect("END") ||
        !reader.finish()) {
        if (error != nullptr && error->empty()) {
            *error = "invalid preview structure";
        }
        return std::nullopt;
    }
    if (!validate(session, error)) {
        return std::nullopt;
    }
    return session;
}

} // namespace lumen::fxprev
