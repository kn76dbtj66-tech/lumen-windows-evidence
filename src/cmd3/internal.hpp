#pragma once
// Shared helpers for cmd3 translation units (not public API).
#include "lumen/cmd3/cmd3.hpp"
#include <string>
#include <vector>

namespace lumen::cmd3::detail {
std::string trim(const std::string& s);
std::string lowerAscii(std::string s);
bool startsWith(const std::string& s, const std::string& prefix);
bool isIdentStart(char c);
bool isIdentChar(char c);
bool isValidIdent(const std::string& s);       // [A-Za-z_][A-Za-z0-9_-]*
bool parseNumber(const std::string& s, double& out);  // whole-string
std::string formatNumber(double v);            // trims trailing zeros
std::string quote(const std::string& s);       // "..." with escapes
bool unquote(const std::string& s, std::string& out);  // s includes quotes
// Split on whitespace, keeping "quoted strings" as one token (quotes kept).
std::vector<std::string> splitWords(const std::string& s);
std::vector<std::string> splitChar(const std::string& s, char sep);
std::string join(const std::vector<std::string>& parts, const std::string& sep);
// Byte offset -> 1-based line/column (column counts UTF-8 code points).
std::pair<int, int> lineCol(const std::string& src, std::size_t pos);
}  // namespace lumen::cmd3::detail
