#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::situation {

enum class Slot {
    venue_type,
    event_phase,
    audience,
    constraints,
    mood
};

struct Situation {
    std::string venue_type;
    std::string event_phase;
    std::string audience;
    std::vector<std::string> constraints;
    std::string mood;
};

struct Completeness {
    std::size_t filled_slots = 0;
    std::size_t total_slots = 5;
    double score = 0.0; // Fraction from 0.0 to 1.0.
    std::vector<Slot> missing_slots;
};

struct ClarifyingQuestion {
    Slot slot;
    std::string text;
};

// Rule-based extraction from supplied tags; this does not use a language model.
Situation understand(const std::vector<std::string>& keyword_tags);

Completeness completeness(const Situation& situation);
std::vector<ClarifyingQuestion> clarifying_questions(
    const Situation& situation);
std::string_view slot_name(Slot slot);

// Versioned, deterministic text format. Decode reports malformed input through
// the optional error string and returns an empty optional.
std::string encode(const Situation& situation);
std::optional<Situation> decode(
    std::string_view encoded,
    std::string* error = nullptr);

} // namespace lumen::situation
