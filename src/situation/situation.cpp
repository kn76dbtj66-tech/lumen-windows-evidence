#include "lumen/situation/situation.hpp"

#include <array>
#include <cctype>
#include <string>
#include <utility>

namespace lumen::situation {
namespace {

using Alias = std::pair<std::string_view, std::string_view>;

constexpr std::array venue_aliases{
    Alias{"theater", "theater"},
    Alias{"theatre", "theater"},
    Alias{"club", "club"},
    Alias{"nightclub", "club"},
    Alias{"concert-hall", "concert-hall"},
    Alias{"hall", "concert-hall"},
    Alias{"festival", "festival"},
    Alias{"festival-site", "festival"},
    Alias{"studio", "studio"},
    Alias{"ballroom", "ballroom"},
    Alias{"gallery", "gallery"},
    Alias{"church", "church"},
    Alias{"warehouse", "warehouse"},
    Alias{"arena", "arena"},
    Alias{"outdoor", "outdoor"},
    Alias{"outdoors", "outdoor"},
    Alias{"indoor", "indoor"},
    Alias{"indoors", "indoor"}
};

constexpr std::array phase_aliases{
    Alias{"setup", "setup"},
    Alias{"load-in", "setup"},
    Alias{"loadin", "setup"},
    Alias{"doors", "doors"},
    Alias{"door", "doors"},
    Alias{"opening", "doors"},
    Alias{"pre-show", "pre-show"},
    Alias{"preshow", "pre-show"},
    Alias{"performance", "performance"},
    Alias{"show", "performance"},
    Alias{"intermission", "intermission"},
    Alias{"break", "intermission"},
    Alias{"encore", "encore"},
    Alias{"teardown", "teardown"},
    Alias{"strike", "teardown"},
    Alias{"rehearsal", "rehearsal"}
};

constexpr std::array audience_aliases{
    Alias{"general", "general"},
    Alias{"general-audience", "general"},
    Alias{"family", "family"},
    Alias{"families", "family"},
    Alias{"children", "children"},
    Alias{"kids", "children"},
    Alias{"adults", "adults"},
    Alias{"seated", "seated"},
    Alias{"standing", "standing"},
    Alias{"intimate", "intimate"},
    Alias{"small", "small-crowd"},
    Alias{"small-crowd", "small-crowd"},
    Alias{"large", "large-crowd"},
    Alias{"large-crowd", "large-crowd"},
    Alias{"vip", "vip"}
};

constexpr std::array mood_aliases{
    Alias{"energetic", "energetic"},
    Alias{"high-energy", "energetic"},
    Alias{"calm", "calm"},
    Alias{"relaxed", "calm"},
    Alias{"dramatic", "dramatic"},
    Alias{"celebratory", "celebratory"},
    Alias{"intimate", "intimate"},
    Alias{"tense", "tense"},
    Alias{"playful", "playful"},
    Alias{"solemn", "solemn"},
    Alias{"cinematic", "cinematic"},
    Alias{"warm", "warm"},
    Alias{"dreamy", "dreamy"}
};

constexpr std::array constraint_aliases{
    Alias{"no-strobe", "no-strobe"},
    Alias{"no-flash", "no-strobe"},
    Alias{"no-haze", "no-haze"},
    Alias{"no-smoke", "no-haze"},
    Alias{"no-fog", "no-haze"},
    Alias{"low-noise", "low-noise"},
    Alias{"quiet", "low-noise"},
    Alias{"low-power", "low-power"},
    Alias{"limited-rig", "limited-rig"},
    Alias{"no-blackout", "no-blackout"},
    Alias{"low-brightness", "low-brightness"},
    Alias{"no-flicker", "no-flicker"}
};

template <std::size_t N>
std::string_view lookup(
    std::string_view token,
    const std::array<Alias, N>& aliases) {
    for (const auto& alias : aliases) {
        if (alias.first == token) {
            return alias.second;
        }
    }
    return {};
}

std::string_view trim(std::string_view text) {
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() &&
           std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::string canonical_token(std::string_view text) {
    text = trim(text);
    std::string result;
    bool pending_dash = false;

    for (char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (std::isspace(byte) != 0 || character == '_') {
            if (!result.empty()) {
                pending_dash = true;
            }
            continue;
        }

        if (pending_dash && character != '-') {
            result.push_back('-');
        }
        pending_dash = false;

        if (character == '-') {
            if (result.empty() || result.back() != '-') {
                result.push_back('-');
            }
            continue;
        }

        if (character >= 'A' && character <= 'Z') {
            result.push_back(static_cast<char>(character - 'A' + 'a'));
        } else {
            result.push_back(character);
        }
    }

    while (!result.empty() && result.back() == '-') {
        result.pop_back();
    }
    return result;
}

bool has_value(std::string_view value) {
    return !trim(value).empty();
}

void assign_first(std::string& destination, const std::string& value) {
    if (destination.empty() && !value.empty()) {
        destination = value;
    }
}

void append_unique(std::vector<std::string>& destination,
                   const std::string& value) {
    if (value.empty()) {
        return;
    }
    for (const auto& existing : destination) {
        if (existing == value) {
            return;
        }
    }
    destination.push_back(value);
}

std::string percent_encode(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char byte : value) {
        const bool safe =
            (byte >= 'a' && byte <= 'z') ||
            (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') ||
            byte == '-' || byte == '_' || byte == '.' || byte == '~';
        if (safe) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(hex[(byte >> 4U) & 0x0FU]);
            result.push_back(hex[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    return -1;
}

bool percent_decode(std::string_view value, std::string& result) {
    result.clear();
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '%') {
            result.push_back(value[index]);
            continue;
        }
        if (index + 2 >= value.size()) {
            return false;
        }
        const int high = hex_value(value[index + 1]);
        const int low = hex_value(value[index + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return true;
}

} // namespace

Situation understand(const std::vector<std::string>& keyword_tags) {
    Situation result;

    for (const auto& tag : keyword_tags) {
        const auto separator = tag.find_first_of(":=");
        if (separator != std::string::npos) {
            const std::string key = canonical_token(
                std::string_view(tag).substr(0, separator));
            const std::string value = canonical_token(
                std::string_view(tag).substr(separator + 1));
            if (value.empty()) {
                continue;
            }

            if (key == "venue" || key == "venue-type" ||
                key == "venue_type") {
                assign_first(result.venue_type, value);
            } else if (key == "phase" || key == "event-phase" ||
                       key == "event_phase") {
                assign_first(result.event_phase, value);
            } else if (key == "audience") {
                assign_first(result.audience, value);
            } else if (key == "mood") {
                assign_first(result.mood, value);
            } else if (key == "constraint" || key == "constraints") {
                append_unique(result.constraints, value);
            }
            continue;
        }

        const std::string token = canonical_token(tag);
        const auto venue = lookup(token, venue_aliases);
        const auto phase = lookup(token, phase_aliases);
        const auto audience = lookup(token, audience_aliases);
        const auto mood = lookup(token, mood_aliases);
        const auto constraint = lookup(token, constraint_aliases);

        if (!venue.empty()) {
            assign_first(result.venue_type, std::string(venue));
        } else if (!phase.empty()) {
            assign_first(result.event_phase, std::string(phase));
        } else if (!audience.empty()) {
            assign_first(result.audience, std::string(audience));
        } else if (!mood.empty()) {
            assign_first(result.mood, std::string(mood));
        } else if (!constraint.empty()) {
            append_unique(result.constraints, std::string(constraint));
        }
    }

    return result;
}

Completeness completeness(const Situation& situation) {
    Completeness result;
    if (has_value(situation.venue_type)) {
        ++result.filled_slots;
    } else {
        result.missing_slots.push_back(Slot::venue_type);
    }

    if (has_value(situation.event_phase)) {
        ++result.filled_slots;
    } else {
        result.missing_slots.push_back(Slot::event_phase);
    }

    if (has_value(situation.audience)) {
        ++result.filled_slots;
    } else {
        result.missing_slots.push_back(Slot::audience);
    }

    bool has_constraint = false;
    for (const auto& constraint : situation.constraints) {
        if (has_value(constraint)) {
            has_constraint = true;
            break;
        }
    }
    if (has_constraint) {
        ++result.filled_slots;
    } else {
        result.missing_slots.push_back(Slot::constraints);
    }

    if (has_value(situation.mood)) {
        ++result.filled_slots;
    } else {
        result.missing_slots.push_back(Slot::mood);
    }

    result.score = static_cast<double>(result.filled_slots) /
                   static_cast<double>(result.total_slots);
    return result;
}

std::vector<ClarifyingQuestion> clarifying_questions(
    const Situation& situation) {
    constexpr std::array questions{
        std::pair{Slot::venue_type,
                  "What type of venue is this, such as a theater, club, "
                  "or outdoor site?"},
        std::pair{Slot::event_phase,
                  "What phase is the event in: setup, doors, performance, "
                  "intermission, or teardown?"},
        std::pair{Slot::audience,
                  "Who is the audience, such as families, seated guests, "
                  "or a large crowd?"},
        std::pair{Slot::constraints,
                  "What constraints should be observed, such as no strobe, "
                  "low noise, or limited power?"},
        std::pair{Slot::mood,
                  "What mood should the lighting convey?"}
    };

    const auto state = completeness(situation);
    std::vector<ClarifyingQuestion> result;
    result.reserve(state.missing_slots.size());

    for (const auto& missing : state.missing_slots) {
        for (const auto& question : questions) {
            if (question.first == missing) {
                result.push_back({question.first, question.second});
                break;
            }
        }
    }
    return result;
}

std::string_view slot_name(Slot slot) {
    switch (slot) {
    case Slot::venue_type:
        return "venue_type";
    case Slot::event_phase:
        return "event_phase";
    case Slot::audience:
        return "audience";
    case Slot::constraints:
        return "constraints";
    case Slot::mood:
        return "mood";
    }
    return "unknown";
}

std::string encode(const Situation& situation) {
    std::string result = "LUMEN-SITUATION/1\n";
    result += "venue_type=" + percent_encode(situation.venue_type) + "\n";
    result += "event_phase=" + percent_encode(situation.event_phase) + "\n";
    result += "audience=" + percent_encode(situation.audience) + "\n";
    result += "mood=" + percent_encode(situation.mood) + "\n";
    for (const auto& constraint : situation.constraints) {
        result += "constraint=" + percent_encode(constraint) + "\n";
    }
    return result;
}

std::optional<Situation> decode(std::string_view encoded, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }

    const auto fail = [error](std::string message)
        -> std::optional<Situation> {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return std::nullopt;
    };

    const auto header_end = encoded.find('\n');
    if (header_end == std::string_view::npos) {
        return fail("missing format header");
    }

    std::string_view header = encoded.substr(0, header_end);
    if (!header.empty() && header.back() == '\r') {
        header.remove_suffix(1);
    }
    if (header != "LUMEN-SITUATION/1") {
        return fail("unsupported format header");
    }

    Situation result;
    bool seen_venue = false;
    bool seen_phase = false;
    bool seen_audience = false;
    bool seen_mood = false;

    std::string_view records = encoded.substr(header_end + 1);
    std::size_t position = 0;
    while (position < records.size()) {
        const auto line_end = records.find('\n', position);
        const auto length = line_end == std::string_view::npos
                                ? records.size() - position
                                : line_end - position;
        std::string_view line = records.substr(position, length);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            return fail("unexpected blank record");
        }

        const auto equals = line.find('=');
        if (equals == std::string_view::npos) {
            return fail("record is missing '='");
        }

        const auto key = line.substr(0, equals);
        std::string value;
        if (!percent_decode(line.substr(equals + 1), value)) {
            return fail("invalid percent escape");
        }

        if (key == "venue_type") {
            if (seen_venue) {
                return fail("duplicate venue_type record");
            }
            seen_venue = true;
            result.venue_type = std::move(value);
        } else if (key == "event_phase") {
            if (seen_phase) {
                return fail("duplicate event_phase record");
            }
            seen_phase = true;
            result.event_phase = std::move(value);
        } else if (key == "audience") {
            if (seen_audience) {
                return fail("duplicate audience record");
            }
            seen_audience = true;
            result.audience = std::move(value);
        } else if (key == "mood") {
            if (seen_mood) {
                return fail("duplicate mood record");
            }
            seen_mood = true;
            result.mood = std::move(value);
        } else if (key == "constraint") {
            result.constraints.push_back(std::move(value));
        } else {
            return fail("unknown record key");
        }

        if (line_end == std::string_view::npos) {
            break;
        }
        position = line_end + 1;
    }

    if (!seen_venue || !seen_phase || !seen_audience || !seen_mood) {
        return fail("one or more required records are missing");
    }
    return result;
}

} // namespace lumen::situation
