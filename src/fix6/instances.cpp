#include "lumen/fix6/instances.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "common.hpp"

namespace lumen::fix6 {
namespace {

bool isColorAttribute(const std::string& a) {
    return a.rfind("ColorAdd_", 0) == 0 || a.rfind("ColorSub_", 0) == 0;
}

} // namespace

const char* toString(InstanceKind kind) {
    return kind == InstanceKind::Main ? "main" : "pixel";
}
const char* toString(MatrixOrder order) {
    switch (order) {
        case MatrixOrder::RowMajor: return "row-major";
        case MatrixOrder::ColumnMajor: return "column-major";
        case MatrixOrder::SerpentineRows: return "serpentine-rows";
        case MatrixOrder::SerpentineColumns: return "serpentine-columns";
        case MatrixOrder::ReverseRowMajor: return "reverse-row-major";
    }
    return "row-major";
}

int FixtureInstance::firstSlot() const {
    return channels.empty() ? 0 : channels.front().slot;
}
int FixtureInstance::lastSlot() const {
    return channels.empty() ? 0 : channels.back().slot;
}
bool FixtureInstance::hasAttribute(const std::string& attribute) const {
    return detail::contains(attributes, attribute);
}
const FixtureInstance* InstanceLayout::instance(const std::string& id) const {
    for (const auto& i : instances)
        if (i.id == id) return &i;
    return nullptr;
}

std::optional<InstanceLayout> expandInstances(const FixtureDefinition& def,
                                              std::size_t modeIndex) {
    if (modeIndex >= def.modes.size()) return std::nullopt;
    const auto& mode = def.modes[modeIndex];
    InstanceLayout layout;
    layout.displayName = def.displayName();
    layout.modeName = mode.name;
    layout.footprint = mode.footprint();

    // Pixel order: declared matrix keys first, then undeclared in slot order.
    std::vector<std::string> pixelOrder;
    std::set<std::string> declared;
    if (def.matrix) {
        for (const auto& k : def.matrix->pixelKeys) {
            declared.insert(k);
            if (!detail::contains(pixelOrder, k)) pixelOrder.push_back(k);
        }
    }
    std::map<std::string, int> coarseSlotByKey;
    for (std::size_t s = 0; s < mode.channels.size(); ++s) {
        if (!mode.channels[s]) { ++layout.emptySlots; continue; }
        const auto* ch = def.channel(*mode.channels[s]);
        if (!ch) { ++layout.unknownSlots; continue; }
        coarseSlotByKey[ch->key] = static_cast<int>(s) + 1;
        if (ch->pixelKey && !detail::contains(pixelOrder, *ch->pixelKey))
            pixelOrder.push_back(*ch->pixelKey);
    }
    if (layout.unknownSlots)
        layout.warnings.push_back(std::to_string(layout.unknownSlots) +
                                  " mode slot(s) name an undefined channel");

    FixtureInstance main;
    main.id = "main";
    main.label = "Main";
    layout.instances.push_back(main);
    std::map<std::string, std::size_t> indexByPixel;
    for (std::size_t i = 0; i < pixelOrder.size(); ++i) {
        FixtureInstance inst;
        inst.kind = InstanceKind::Pixel;
        inst.pixelKey = pixelOrder[i];
        inst.id = "pixel:" + pixelOrder[i];
        inst.label = "Pixel " + pixelOrder[i];
        inst.ordinal = static_cast<int>(i) + 1;
        if (def.matrix && declared.count(pixelOrder[i])) {
            const int px = def.matrix->pixelCount[0] > 0 ? def.matrix->pixelCount[0] : 1;
            const int py = def.matrix->pixelCount[1] > 0 ? def.matrix->pixelCount[1] : 1;
            const int idx = static_cast<int>(i);
            inst.x = idx % px;
            inst.y = (idx / px) % py;
            inst.z = idx / (px * py);
        } else if (!pixelOrder.empty()) {
            layout.warnings.push_back("pixel '" + pixelOrder[i] +
                                      "' is not declared in the matrix; "
                                      "coordinates unknown");
        }
        indexByPixel[pixelOrder[i]] = layout.instances.size();
        layout.instances.push_back(inst);
    }
    layout.pixelCount = static_cast<int>(pixelOrder.size());

    for (std::size_t s = 0; s < mode.channels.size(); ++s) {
        if (!mode.channels[s]) continue;
        const auto* ch = def.channel(*mode.channels[s]);
        if (!ch) continue;
        InstanceChannel ic;
        ic.slot = static_cast<int>(s) + 1;
        ic.channelKey = ch->key;
        ic.attribute = ch->attribute;
        ic.fine = ch->isFine();
        if (ic.fine) {
            const auto it = coarseSlotByKey.find(ch->fineOf);
            ic.coarseSlot = it == coarseSlotByKey.end() ? 0 : it->second;
            if (!ic.coarseSlot)
                layout.warnings.push_back("fine channel '" + ch->key +
                                          "' has no coarse channel in this mode");
        }
        std::size_t target = 0;
        if (ch->pixelKey) target = indexByPixel[*ch->pixelKey];
        auto& inst = layout.instances[target];
        inst.channels.push_back(ic);
        if (!ic.fine) {
            detail::pushUnique(inst.attributes, ic.attribute);
            if (ic.attribute == "Dimmer") inst.hasDimmer = true;
            if (isColorAttribute(ic.attribute)) inst.hasColor = true;
        }
    }

    layout.hasGlobalDimmer = layout.instances.front().hasDimmer;
    bool anyPixelDimmer = false, allPixelDimmer = layout.pixelCount > 0;
    bool anyPixelColor = false;
    std::vector<std::string> referenceAttrs;
    bool firstPixel = true;
    for (const auto& inst : layout.instances) {
        if (inst.kind != InstanceKind::Pixel) continue;
        anyPixelDimmer = anyPixelDimmer || inst.hasDimmer;
        allPixelDimmer = allPixelDimmer && inst.hasDimmer;
        anyPixelColor = anyPixelColor || inst.hasColor;
        if (inst.channels.empty())
            layout.warnings.push_back("declared pixel '" + inst.pixelKey +
                                      "' has no channels in mode '" + mode.name + "'");
        std::vector<std::string> sorted = inst.attributes;
        std::sort(sorted.begin(), sorted.end());
        if (firstPixel) { referenceAttrs = sorted; firstPixel = false; }
        else if (sorted != referenceAttrs) layout.uniformPixels = false;
    }
    layout.pixelsHaveDimmer = allPixelDimmer;
    layout.needsVirtualDimmer =
        layout.pixelCount > 0 && anyPixelColor && !anyPixelDimmer;
    if (!layout.uniformPixels)
        layout.warnings.push_back("pixels are not uniform (attribute sets differ)");
    return layout;
}

std::vector<std::string> InstanceLayout::summaryLines() const {
    std::vector<std::string> lines;
    lines.push_back(displayName + " / " + modeName + ": " +
                    std::to_string(footprint) + " slots, " +
                    std::to_string(pixelCount) + " pixel(s)" +
                    (needsVirtualDimmer ? ", virtual dimmer needed" : ""));
    for (const auto& i : instances)
        lines.push_back("  " + i.id + " slots " + std::to_string(i.firstSlot()) +
                        "-" + std::to_string(i.lastSlot()) + " (" +
                        std::to_string(i.channels.size()) + " channels)");
    for (const auto& w : warnings) lines.push_back("  warning: " + w);
    return lines;
}

PatchAddressing addressInstances(const InstanceLayout& layout, int startAddress,
                                 int universe, int universeSize) {
    PatchAddressing out;
    out.startAddress = startAddress;
    out.universe = universe;
    out.universeSize = universeSize;
    if (universeSize <= 0 || startAddress < 1 || startAddress > universeSize ||
        universe < 1) {
        out.warnings.push_back("invalid patch start (address " +
                               std::to_string(startAddress) + ", universe " +
                               std::to_string(universe) + ", size " +
                               std::to_string(universeSize) + ")");
        return out;
    }
    out.valid = true;
    out.endAddress = startAddress + layout.footprint - 1;
    out.overflowSlots = std::max(0, out.endAddress - universeSize);
    out.fits = out.overflowSlots == 0;
    if (!out.fits)
        out.warnings.push_back("footprint overflows universe " +
                               std::to_string(universe) + " by " +
                               std::to_string(out.overflowSlots) + " slot(s)");
    for (const auto& inst : layout.instances) {
        InstanceAddress a;
        a.instanceId = inst.id;
        a.empty = inst.channels.empty();
        a.universe = universe;
        a.endUniverse = universe;
        if (!a.empty) {
            a.address = startAddress + inst.firstSlot() - 1;
            a.endAddress = startAddress + inst.lastSlot() - 1;
            a.crossesUniverse = a.endAddress > universeSize;
            if (a.address > universeSize) a.universe = universe; // unwrapped
        }
        out.instances.push_back(a);
    }
    return out;
}

SelectionResult parseInstanceSelection(const InstanceLayout& layout,
                                       const std::string& expression) {
    SelectionResult result;
    const std::string expr = detail::trim(expression);
    if (expr.empty()) { result.error = "empty selection"; return result; }
    std::set<std::string> wanted;
    auto addPixels = [&](auto pred) {
        for (const auto& i : layout.instances)
            if (i.kind == InstanceKind::Pixel && pred(i.ordinal)) wanted.insert(i.id);
    };
    // Split on commas.
    std::vector<std::string> tokens;
    std::size_t pos = 0;
    while (pos <= expr.size()) {
        const auto comma = expr.find(',', pos);
        tokens.push_back(detail::trim(
            expr.substr(pos, comma == std::string::npos ? comma : comma - pos)));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    for (const std::string& raw : tokens) {
        const std::string tok = detail::lower(raw);
        if (tok.empty()) { result.error = "empty token in selection"; return result; }
        if (tok == "all") {
            for (const auto& i : layout.instances) wanted.insert(i.id);
        } else if (tok == "main") {
            wanted.insert("main");
        } else if (tok == "pixels") {
            addPixels([](int) { return true; });
        } else if (tok == "odd") {
            addPixels([](int o) { return o % 2 == 1; });
        } else if (tok == "even") {
            addPixels([](int o) { return o % 2 == 0; });
        } else {
            // N, N-M, or a pixel key.
            auto parseNum = [](const std::string& s, int& v) {
                if (s.empty()) return false;
                for (char c : s) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
                v = std::stoi(s);
                return true;
            };
            const auto dash = tok.find('-', 1);
            int a = 0, b = 0;
            if (dash != std::string::npos && parseNum(tok.substr(0, dash), a) &&
                parseNum(tok.substr(dash + 1), b)) {
                const int lo = std::min(a, b), hi = std::max(a, b);
                if (lo < 1 || hi > layout.pixelCount) {
                    result.error = "pixel range '" + raw + "' out of range 1-" +
                                   std::to_string(layout.pixelCount);
                    return result;
                }
                addPixels([&](int o) { return o >= lo && o <= hi; });
            } else if (parseNum(tok, a)) {
                if (a < 1 || a > layout.pixelCount) {
                    result.error = "pixel '" + raw + "' out of range 1-" +
                                   std::to_string(layout.pixelCount);
                    return result;
                }
                addPixels([&](int o) { return o == a; });
            } else {
                const FixtureInstance* found = nullptr;
                for (const auto& i : layout.instances)
                    if (i.kind == InstanceKind::Pixel &&
                        detail::lower(i.pixelKey) == tok)
                        found = &i;
                if (!found) {
                    result.error = "unknown selection token '" + raw + "'";
                    return result;
                }
                wanted.insert(found->id);
            }
        }
    }
    result.ok = true;
    for (const auto& i : layout.instances)
        if (wanted.count(i.id)) result.instanceIds.push_back(i.id);
    return result;
}

std::optional<std::vector<std::string>> pixelGroupInstances(
    const FixtureDefinition& def, const InstanceLayout& layout,
    const std::string& groupName) {
    if (!def.matrix) return std::nullopt;
    const auto it = def.matrix->pixelGroups.find(groupName);
    if (it == def.matrix->pixelGroups.end()) return std::nullopt;
    std::vector<std::string> out;
    for (const auto& inst : layout.instances)
        if (inst.kind == InstanceKind::Pixel &&
            detail::contains(it->second, inst.pixelKey))
            out.push_back(inst.id);
    return out;
}

std::vector<std::array<int, 3>> matrixOrder(const std::array<int, 3>& counts,
                                            MatrixOrder order) {
    std::vector<std::array<int, 3>> out;
    if (counts[0] <= 0 && counts[1] <= 0 && counts[2] <= 0) return out;
    const int nx = counts[0] > 0 ? counts[0] : 1;
    const int ny = counts[1] > 0 ? counts[1] : 1;
    const int nz = counts[2] > 0 ? counts[2] : 1;
    for (int z = 0; z < nz; ++z) {
        if (order == MatrixOrder::ColumnMajor ||
            order == MatrixOrder::SerpentineColumns) {
            for (int x = 0; x < nx; ++x)
                for (int yi = 0; yi < ny; ++yi) {
                    const int y = (order == MatrixOrder::SerpentineColumns && x % 2)
                                      ? ny - 1 - yi : yi;
                    out.push_back({x, y, z});
                }
        } else {
            for (int y = 0; y < ny; ++y)
                for (int xi = 0; xi < nx; ++xi) {
                    int x = xi;
                    if (order == MatrixOrder::SerpentineRows && y % 2) x = nx - 1 - xi;
                    out.push_back({x, y, z});
                }
        }
    }
    if (order == MatrixOrder::ReverseRowMajor)
        std::reverse(out.begin(), out.end());
    return out;
}

} // namespace lumen::fix6
