// Coordinator C ABI for Luna Max S36.01 Windows evidence checklist model.
#include "lumen/winevidence/winevidence.hpp"
using namespace lumen::winevidence;
extern "C" {
int lumen_winevidence_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Checklist c;
    c.id = "windows-1.0";
    c.title = "Windows evidence";
    c.items = {
        ChecklistItem{"build", ItemKind::Build, "MSVC release build", true,
                      ItemStatus::Pending, std::nullopt},
        ChecklistItem{"installer", ItemKind::Installer, "Inno install/uninstall", true,
                      ItemStatus::Pending, std::nullopt},
        ChecklistItem{"smoke", ItemKind::Smoke, "Launch smoke", true,
                      ItemStatus::Blocked, std::nullopt},
        ChecklistItem{"hardware", ItemKind::Hardware, "DMX adapter check", true,
                      ItemStatus::Blocked, std::nullopt},
    };
    Completeness s = score(c);
    auto bl = blockers(c);
    std::string enc = encode(c);
    Checklist back;
    bool codec = decode(enc, back) && back == c;
    out[0] = static_cast<double>(c.items.size());
    out[1] = static_cast<double>(s.percent);
    out[2] = static_cast<double>(bl.size());
    out[3] = validate(c).empty() ? 1 : 0;
    out[4] = codec ? 1 : 0;
    out[5] = static_cast<double>(s.completed_required);
    out[6] = static_cast<double>(s.total_required);
    return 7;
}
}
