#pragma once
// Minimal XML DOM parser for GDTF/MVR description files. Supports elements,
// attributes, text, self-closing tags, comments, processing instructions,
// CDATA and the five predefined entities plus numeric character references.
// Namespace prefixes are stripped from element/attribute names. No DTD,
// no external entities (by design: fixture files must not fetch anything).
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::persist::xml {

struct Node {
    std::string name; // local name, prefix stripped
    std::vector<std::pair<std::string, std::string>> attrs;
    std::vector<Node> children;
    std::string text; // concatenated character data, trimmed

    [[nodiscard]] std::optional<std::string> attr(const std::string& key) const;
    [[nodiscard]] std::string attrOr(const std::string& key,
                                     const std::string& fallback = {}) const;
    [[nodiscard]] const Node* child(const std::string& name) const;
    [[nodiscard]] std::vector<const Node*> childrenNamed(const std::string& name) const;
    // Depth-first search for the first descendant (incl. self) with `name`.
    [[nodiscard]] const Node* find(const std::string& name) const;
};

struct ParseResult {
    bool ok = false;
    std::string error;
    Node root;
};

ParseResult parse(const std::string& text);

} // namespace lumen::persist::xml
