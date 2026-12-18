#pragma once
// LUMEN fixture-editor depth layer (lumen::fix2): shared types.
// Demo mode only: editor models manipulate definition data; they never
// emit DMX or any physical output.
#include <string>
#include <utility>
#include <vector>

namespace lumen::fix2 {

enum class Severity { Error, Warning, Info };

struct Issue {
    Severity severity = Severity::Error;
    std::string code;    // stable machine code, e.g. "function.overlap"
    std::string path;    // e.g. "channels[Pan].functions[1]", "modes[0].slots[3]"
    std::string message; // human-readable, English (UI localises by code)
    [[nodiscard]] bool isError() const { return severity == Severity::Error; }
};
using Issues = std::vector<Issue>;

[[nodiscard]] bool hasErrors(const Issues& issues);
[[nodiscard]] int countSeverity(const Issues& issues, Severity s);
[[nodiscard]] std::string severityName(Severity s);

[[nodiscard]] std::string trim(const std::string& s);
[[nodiscard]] std::string lowerAscii(std::string s);
[[nodiscard]] bool containsCi(const std::string& haystack, const std::string& needle);

// Split inclusive range [lo,hi] into n contiguous sub-ranges as equal as
// possible (earlier ranges absorb the remainder). Empty when n<=0 or hi<lo
// or n exceeds the number of values in the range.
[[nodiscard]] std::vector<std::pair<int, int>> partitionRange(int lo, int hi, int n);

// "Pan" -> "Pan 2" -> "Pan 3" ... first candidate not in `taken`
// (case-sensitive, matching channel-key identity in the fixture model).
[[nodiscard]] std::string uniqueName(const std::string& base,
                                     const std::vector<std::string>& taken);

} // namespace lumen::fix2
