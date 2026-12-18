#include "lumen/convhelp/convhelp.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace lumen::convhelp {
namespace {

constexpr std::string_view kHeader = "LUMEN_CONVHELP\t1";

bool is_ascii_alphanumeric(unsigned char ch) {
    return (ch >= static_cast<unsigned char>('a') &&
            ch <= static_cast<unsigned char>('z')) ||
           (ch >= static_cast<unsigned char>('A') &&
            ch <= static_cast<unsigned char>('Z')) ||
           (ch >= static_cast<unsigned char>('0') &&
            ch <= static_cast<unsigned char>('9'));
}

std::vector<std::string> tokenize(std::string_view text) {
    std::vector<std::string> tokens;
    std::string token;

    for (const char raw : text) {
        auto ch = static_cast<unsigned char>(raw);
        if (is_ascii_alphanumeric(ch)) {
            if (ch >= static_cast<unsigned char>('A') &&
                ch <= static_cast<unsigned char>('Z')) {
                ch = static_cast<unsigned char>(
                    ch - static_cast<unsigned char>('A') +
                    static_cast<unsigned char>('a'));
            }
            token.push_back(static_cast<char>(ch));
        } else if (!token.empty()) {
            tokens.push_back(std::move(token));
            token.clear();
        }
    }

    if (!token.empty()) {
        tokens.push_back(std::move(token));
    }
    return tokens;
}

using TermCounts = std::unordered_map<std::string, std::size_t>;

void add_terms(TermCounts& terms, std::string_view text) {
    for (const auto& token : tokenize(text)) {
        ++terms[token];
    }
}

TermCounts document_terms(const FeatureEntry& feature) {
    TermCounts terms;
    add_terms(terms, feature.title);
    add_terms(terms, feature.summary);
    add_terms(terms, feature.workspace);
    for (const auto& keyword : feature.keywords) {
        add_terms(terms, keyword);
    }
    add_terms(terms, feature.target.workspace);
    add_terms(terms, feature.target.panel);
    add_terms(terms, feature.target.anchor);
    return terms;
}

bool valid_link(const DeepLinkTarget& target) {
    return !target.workspace.empty() && !target.panel.empty();
}

bool valid_index(const KnowledgeIndex& index, std::string* error) {
    std::unordered_set<std::string> ids;

    for (const auto& feature : index.features) {
        if (feature.id.empty() || feature.title.empty() ||
            feature.workspace.empty() || !valid_link(feature.target)) {
            if (error != nullptr) {
                *error = "feature is missing a required field";
            }
            return false;
        }
        if (!ids.insert(feature.id).second) {
            if (error != nullptr) {
                *error = "duplicate record id";
            }
            return false;
        }
        for (const auto& keyword : feature.keywords) {
            if (keyword.empty()) {
                if (error != nullptr) {
                    *error = "feature contains an empty keyword";
                }
                return false;
            }
        }
    }

    for (const auto& flow : index.troubleshooting) {
        if (flow.id.empty() || flow.symptom.empty() || flow.checks.empty() ||
            !valid_link(flow.target)) {
            if (error != nullptr) {
                *error = "troubleshooting flow is missing a required field";
            }
            return false;
        }
        if (!ids.insert(flow.id).second) {
            if (error != nullptr) {
                *error = "duplicate record id";
            }
            return false;
        }
        for (const auto& check : flow.checks) {
            if (check.empty()) {
                if (error != nullptr) {
                    *error = "troubleshooting flow contains an empty check";
                }
                return false;
            }
        }
    }
    return true;
}

std::string escape_field(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string escaped;

    for (const char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        if (byte < 0x20U || byte == 0x7fU || byte == '%' ||
            byte == '\t' || byte == '\n' || byte == '\r') {
            escaped.push_back('%');
            escaped.push_back(hex[byte >> 4U]);
            escaped.push_back(hex[byte & 0x0fU]);
        } else {
            escaped.push_back(raw);
        }
    }
    return escaped;
}

void append_field(std::string& output, std::string_view value) {
    output.push_back('\t');
    output += escape_field(value);
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

std::optional<std::string> unescape_field(std::string_view value) {
    std::string decoded;
    for (std::size_t pos = 0; pos < value.size(); ++pos) {
        if (value[pos] != '%') {
            decoded.push_back(value[pos]);
            continue;
        }
        if (pos + 2U >= value.size()) {
            return std::nullopt;
        }
        const int high = hex_value(value[pos + 1U]);
        const int low = hex_value(value[pos + 2U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
        pos += 2U;
    }
    return decoded;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;

    for (std::size_t pos = 0; pos <= line.size(); ++pos) {
        if (pos == line.size() || line[pos] == '\t') {
            fields.push_back(line.substr(start, pos - start));
            start = pos + 1U;
        }
    }
    return fields;
}

bool parse_count(std::string_view value, std::size_t& count) {
    if (value.empty()) {
        return false;
    }
    const auto result =
        std::from_chars(value.data(), value.data() + value.size(), count);
    return result.ec == std::errc{} &&
           result.ptr == value.data() + value.size();
}

std::optional<KnowledgeIndex> decode_failure(
    std::string* error,
    std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return std::nullopt;
}

}  // namespace

std::vector<SearchResult> ranked_lookup(
    const KnowledgeIndex& index,
    const std::vector<std::string>& tags) {
    std::unordered_set<std::string> unique_tags;
    for (const auto& tag : tags) {
        for (auto& token : tokenize(tag)) {
            unique_tags.insert(std::move(token));
        }
    }

    std::vector<std::string> query_terms(unique_tags.begin(), unique_tags.end());
    std::sort(query_terms.begin(), query_terms.end());

    std::vector<TermCounts> documents;
    documents.reserve(index.features.size());
    for (const auto& feature : index.features) {
        documents.push_back(document_terms(feature));
    }

    std::vector<SearchResult> results;
    for (std::size_t doc = 0; doc < index.features.size(); ++doc) {
        double score = 0.0;
        for (const auto& term : query_terms) {
            std::size_t document_frequency = 0;
            for (const auto& terms : documents) {
                if (terms.find(term) != terms.end()) {
                    ++document_frequency;
                }
            }
            if (document_frequency == 0) {
                continue;
            }

            const auto found = documents[doc].find(term);
            if (found == documents[doc].end()) {
                continue;
            }

            const double count = static_cast<double>(found->second);
            const double frequency_weight = count / (count + 1.0);
            const double corpus_size = static_cast<double>(documents.size());
            const double inverse_frequency =
                1.0 + static_cast<double>(
                          documents.size() - document_frequency) /
                          (corpus_size + 1.0);
            score += frequency_weight * inverse_frequency;
        }

        if (score > 0.0) {
            results.push_back(SearchResult{index.features[doc], score});
        }
    }

    std::sort(results.begin(), results.end(),
              [](const SearchResult& left, const SearchResult& right) {
                  if (left.score != right.score) {
                      return left.score > right.score;
                  }
                  return left.feature.id < right.feature.id;
              });
    return results;
}

KnowledgeIndex make_demo_index() {
    KnowledgeIndex index;
    index.features = {
        {"cue-preview",
         "Preview a cue",
         "Review a cue on the virtual stage before local playback.",
         "Programmer",
         {"cue", "preview", "virtual", "stage", "playback"},
         {"Programmer", "CuePreview", "cue-preview"}},
        {"fixture-patch",
         "Review fixture patch",
         "Inspect fixture addressing and workspace mapping in a local demo patch.",
         "Patch",
         {"fixture", "patch", "addressing", "workspace", "mapping"},
         {"Patch", "FixturePatch", "fixture-patch"}},
        {"virtual-output",
         "Read virtual output",
         "Inspect the virtual output monitor and the latest local preview.",
         "Monitor",
         {"virtual", "output", "monitor", "preview", "demo"},
         {"Monitor", "VirtualOutput", "virtual-output"}},
    };
    index.troubleshooting = {
        {"missing-preview-fixture",
         "A fixture is missing from the virtual preview",
         {"Confirm the fixture exists in the local demo patch.",
          "Check its universe and address in the virtual mapping.",
          "Open the virtual output monitor and inspect the preview state."},
         {"Patch", "FixturePatch", "missing-fixture"}},
    };
    return index;
}

std::string encode_index(const KnowledgeIndex& index) {
    std::string error;
    if (!valid_index(index, &error)) {
        throw std::invalid_argument(error);
    }

    std::string encoded(kHeader);
    encoded.push_back('\n');

    for (const auto& feature : index.features) {
        encoded += "E";
        append_field(encoded, feature.id);
        append_field(encoded, feature.title);
        append_field(encoded, feature.summary);
        append_field(encoded, feature.workspace);
        append_field(encoded, std::to_string(feature.keywords.size()));
        for (const auto& keyword : feature.keywords) {
            append_field(encoded, keyword);
        }
        append_field(encoded, feature.target.workspace);
        append_field(encoded, feature.target.panel);
        append_field(encoded, feature.target.anchor);
        encoded.push_back('\n');
    }

    for (const auto& flow : index.troubleshooting) {
        encoded += "T";
        append_field(encoded, flow.id);
        append_field(encoded, flow.symptom);
        append_field(encoded, std::to_string(flow.checks.size()));
        for (const auto& check : flow.checks) {
            append_field(encoded, check);
        }
        append_field(encoded, flow.target.workspace);
        append_field(encoded, flow.target.panel);
        append_field(encoded, flow.target.anchor);
        encoded.push_back('\n');
    }
    return encoded;
}

std::optional<KnowledgeIndex> decode_index(
    std::string_view encoded,
    std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (encoded.size() < kHeader.size() + 1U ||
        encoded.substr(0, kHeader.size()) != kHeader ||
        encoded[kHeader.size()] != '\n' || encoded.back() != '\n') {
        return decode_failure(error, "invalid index header or terminator");
    }

    KnowledgeIndex index;
    std::size_t position = kHeader.size() + 1U;

    while (position < encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        if (newline == std::string_view::npos || newline == position) {
            return decode_failure(error, "invalid record line");
        }

        const auto fields = split_fields(encoded.substr(position, newline - position));
        if (fields.empty()) {
            return decode_failure(error, "empty record");
        }

        const auto decoded_at = [&fields](std::size_t field)
            -> std::optional<std::string> {
            if (field >= fields.size()) {
                return std::nullopt;
            }
            return unescape_field(fields[field]);
        };

        if (fields[0] == "E") {
            std::size_t keyword_count = 0;
            if (fields.size() < 9U || !parse_count(fields[5], keyword_count) ||
                keyword_count > fields.size() ||
                fields.size() - keyword_count != 9U) {
                return decode_failure(error, "invalid feature field count");
            }

            FeatureEntry feature;
            auto id = decoded_at(1U);
            auto title = decoded_at(2U);
            auto summary = decoded_at(3U);
            auto workspace = decoded_at(4U);
            if (!id || !title || !summary || !workspace) {
                return decode_failure(error, "invalid feature escape");
            }
            feature.id = std::move(*id);
            feature.title = std::move(*title);
            feature.summary = std::move(*summary);
            feature.workspace = std::move(*workspace);

            feature.keywords.reserve(keyword_count);
            for (std::size_t i = 0; i < keyword_count; ++i) {
                auto keyword = decoded_at(6U + i);
                if (!keyword) {
                    return decode_failure(error, "invalid keyword escape");
                }
                feature.keywords.push_back(std::move(*keyword));
            }

            const std::size_t link_field = 6U + keyword_count;
            auto link_workspace = decoded_at(link_field);
            auto panel = decoded_at(link_field + 1U);
            auto anchor = decoded_at(link_field + 2U);
            if (!link_workspace || !panel || !anchor) {
                return decode_failure(error, "invalid feature link escape");
            }
            feature.target = {std::move(*link_workspace), std::move(*panel),
                              std::move(*anchor)};
            index.features.push_back(std::move(feature));
        } else if (fields[0] == "T") {
            std::size_t check_count = 0;
            if (fields.size() < 7U || !parse_count(fields[3], check_count) ||
                check_count > fields.size() ||
                fields.size() - check_count != 7U) {
                return decode_failure(error, "invalid troubleshooting field count");
            }

            TroubleshootingFlow flow;
            auto id = decoded_at(1U);
            auto symptom = decoded_at(2U);
            if (!id || !symptom) {
                return decode_failure(error, "invalid troubleshooting escape");
            }
            flow.id = std::move(*id);
            flow.symptom = std::move(*symptom);

            flow.checks.reserve(check_count);
            for (std::size_t i = 0; i < check_count; ++i) {
                auto check = decoded_at(4U + i);
                if (!check) {
                    return decode_failure(error, "invalid check escape");
                }
                flow.checks.push_back(std::move(*check));
            }

            const std::size_t link_field = 4U + check_count;
            auto link_workspace = decoded_at(link_field);
            auto panel = decoded_at(link_field + 1U);
            auto anchor = decoded_at(link_field + 2U);
            if (!link_workspace || !panel || !anchor) {
                return decode_failure(error, "invalid troubleshooting link escape");
            }
            flow.target = {std::move(*link_workspace), std::move(*panel),
                           std::move(*anchor)};
            index.troubleshooting.push_back(std::move(flow));
        } else {
            return decode_failure(error, "unknown record type");
        }

        position = newline + 1U;
    }

    std::string validation_error;
    if (!valid_index(index, &validation_error)) {
        return decode_failure(error, std::move(validation_error));
    }
    return index;
}

}  // namespace lumen::convhelp
