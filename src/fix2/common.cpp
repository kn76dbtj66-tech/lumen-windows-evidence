#include "lumen/fix2/common.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace lumen::fix2 {

bool hasErrors(const Issues& issues) {
    return std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return i.isError(); });
}
int countSeverity(const Issues& issues, Severity s) {
    return static_cast<int>(std::count_if(issues.begin(), issues.end(),
                                          [s](const Issue& i) { return i.severity == s; }));
}
std::string severityName(Severity s) {
    switch (s) {
        case Severity::Error: return "error";
        case Severity::Warning: return "warning";
        case Severity::Info: return "info";
    }
    return "error";
}
std::string trim(const std::string& s) {
    const auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    auto b = std::find_if(s.begin(), s.end(), notSpace);
    auto e = std::find_if(s.rbegin(), s.rend(), notSpace).base();
    return b < e ? std::string(b, e) : std::string{};
}
std::string lowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool containsCi(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    return lowerAscii(haystack).find(lowerAscii(needle)) != std::string::npos;
}
std::vector<std::pair<int, int>> partitionRange(int lo, int hi, int n) {
    std::vector<std::pair<int, int>> out;
    if (n <= 0 || hi < lo) return out;
    const int total = hi - lo + 1;
    if (n > total) return out;
    const int base = total / n, rem = total % n;
    int cur = lo;
    for (int i = 0; i < n; ++i) {
        const int len = base + (i < rem ? 1 : 0);
        out.emplace_back(cur, cur + len - 1);
        cur += len;
    }
    return out;
}
std::string uniqueName(const std::string& base, const std::vector<std::string>& taken) {
    const std::set<std::string> set(taken.begin(), taken.end());
    const std::string root = trim(base).empty() ? "Untitled" : trim(base);
    if (!set.count(root)) return root;
    for (int i = 2;; ++i) {
        std::string cand = root + " " + std::to_string(i);
        if (!set.count(cand)) return cand;
    }
}

} // namespace lumen::fix2
