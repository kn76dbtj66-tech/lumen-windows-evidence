#include "lumen/led2/pixel_patch.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace lumen::led2 {

int channelsPerPixel(ColorFormat f) {
    switch (f) {
        case ColorFormat::Mono: return 1;
        case ColorFormat::RGB: case ColorFormat::GRB: case ColorFormat::BGR: return 3;
        case ColorFormat::RGBW: case ColorFormat::GRBW: case ColorFormat::RGBA: return 4;
        case ColorFormat::RGBWA: return 5;
        case ColorFormat::RGBWAUV: return 6;
    }
    return 3;
}
const char* toString(ColorFormat f) {
    switch (f) {
        case ColorFormat::Mono: return "Mono";
        case ColorFormat::RGB: return "RGB";
        case ColorFormat::GRB: return "GRB";
        case ColorFormat::BGR: return "BGR";
        case ColorFormat::RGBW: return "RGBW";
        case ColorFormat::GRBW: return "GRBW";
        case ColorFormat::RGBA: return "RGBA";
        case ColorFormat::RGBWA: return "RGBWA";
        case ColorFormat::RGBWAUV: return "RGBWAUV";
    }
    return "RGB";
}
char componentAt(ColorFormat f, int channelOffset) {
    const char* layout = toString(f);
    if (f == ColorFormat::Mono) return channelOffset == 0 ? 'W' : '\0';
    if (channelOffset < 0 || channelOffset >= channelsPerPixel(f)) return '\0';
    return layout[channelOffset];
}

std::int64_t PixelRunSpec::controlPixels() const {
    if (pixelCount <= 0 || groupSize <= 0) return 0;
    return (pixelCount + groupSize - 1) / groupSize;
}

const RunPatchSummary* PixelPatchPlan::summary(const std::string& runId) const {
    for (const auto& r : runs)
        if (r.runId == runId) return &r;
    return nullptr;
}

namespace {
struct Occupied { int universe, start, end; };

bool overlapsAny(const std::vector<Occupied>& occ, int u, int s, int e) {
    for (const auto& o : occ)
        if (o.universe == u && s <= o.end && o.start <= e) return true;
    return false;
}
// First occupied start strictly after `addr` in universe u, or capacity+1.
int nextOccupiedStart(const std::vector<Occupied>& occ, int u, int addr, int capacity) {
    int best = capacity + 1;
    for (const auto& o : occ)
        if (o.universe == u && o.end >= addr) best = std::min(best, std::max(o.start, addr));
    return best;
}
// Advance (u,addr) until addr itself is free; false if beyond maxUniverse.
bool skipOccupied(const std::vector<Occupied>& occ, int& u, int& addr,
                  int capacity, int lastUniverse) {
    for (;;) {
        if (addr > capacity) { ++u; addr = 1; }
        if (lastUniverse > 0 && u > lastUniverse) return false;
        bool moved = false;
        for (const auto& o : occ) {
            if (o.universe == u && addr >= o.start && addr <= o.end) {
                addr = o.end + 1;
                moved = true;
            }
        }
        if (!moved) return true;
    }
}
} // namespace

PixelPatchPlan planPixelPatch(const std::vector<PixelRunSpec>& runs,
                              const PixelPatchOptions& opt,
                              const std::vector<ReservedRange>& reserved) {
    PixelPatchPlan plan;
    const int capacity = opt.universeCapacity;
    if (capacity < 1 || capacity > kDmxUniverseCapacity) {
        addIssue(plan.issues, Severity::Error, "bad_capacity",
                 "universeCapacity must be 1..512");
        return plan;
    }
    if (opt.firstUniverse < 1 || opt.gapChannels < 0 || opt.maxUniverses < 0) {
        addIssue(plan.issues, Severity::Error, "bad_options",
                 "firstUniverse >= 1, gapChannels/maxUniverses >= 0 required");
        return plan;
    }
    const int lastUniverse = opt.maxUniverses > 0 ? opt.firstUniverse + opt.maxUniverses - 1 : 0;

    std::vector<Occupied> occupied;
    for (const auto& r : reserved) {
        if (!r.valid(capacity)) {
            addIssue(plan.issues, Severity::Error, "bad_reserved_range",
                     "reserved range outside capacity", r.label);
            continue;
        }
        if (overlapsAny(occupied, r.universe, r.start, r.end))
            addIssue(plan.issues, Severity::Warning, "reserved_overlap",
                     "reserved ranges overlap each other", r.label);
        occupied.push_back({r.universe, r.start, r.end});
    }

    std::set<std::string> seenIds;
    int cursorU = opt.firstUniverse, cursorAddr = 1;
    bool placedAny = false;

    for (const auto& run : runs) {
        RunPatchSummary sum;
        sum.runId = run.id;
        sum.physicalPixels = run.pixelCount > 0 ? run.pixelCount : 0;
        sum.controlPixels = run.controlPixels();
        sum.channels = run.channels();
        plan.runs.push_back(sum);
        auto& summary = plan.runs.back();

        if (run.id.empty() || !seenIds.insert(run.id).second) {
            addIssue(plan.issues, Severity::Error, "duplicate_run_id",
                     "run id empty or duplicated; run skipped", run.id);
            continue;
        }
        if (!run.enabled) {
            addIssue(plan.issues, Severity::Info, "run_disabled",
                     "disabled run not patched", run.id);
            continue;
        }
        if (run.pixelCount <= 0 || run.groupSize <= 0) {
            addIssue(plan.issues, Severity::Error, "bad_run",
                     "pixelCount and groupSize must be positive", run.id);
            continue;
        }
        const int cpp = channelsPerPixel(run.format);
        if (cpp > capacity) {
            addIssue(plan.issues, Severity::Error, "pixel_wider_than_universe",
                     "one pixel does not fit a universe", run.id);
            continue;
        }
        if (!run.allowSplitAcrossUniverses && run.channels() > capacity) {
            addIssue(plan.issues, Severity::Error, "run_too_big_unsplittable",
                     "unsplittable run exceeds one universe", run.id);
            continue;
        }

        const bool pinned = run.startUniverse > 0 || run.startAddress > 0;
        int u, addr;
        if (pinned) {
            u = run.startUniverse > 0 ? run.startUniverse : opt.firstUniverse;
            addr = run.startAddress > 0 ? run.startAddress : 1;
            if (addr > capacity || u < 1) {
                addIssue(plan.issues, Severity::Error, "bad_pin",
                         "pinned start outside universe capacity", run.id);
                continue;
            }
        } else {
            u = cursorU; addr = cursorAddr;
            if (!opt.compact && placedAny) { ++u; addr = 1; }
            if (run.alignToUniverse && addr != 1) { ++u; addr = 1; }
        }

        // Tentative placement; committed only if the whole run fits, so a
        // failed run never leaves half a patch behind.
        std::vector<PixelSegment> tentative;
        std::vector<Occupied> occ = occupied;
        std::int64_t remaining = run.controlPixels();
        std::int64_t firstPixel = 0;
        bool failed = false;

        if (!run.allowSplitAcrossUniverses) {
            const int need = static_cast<int>(run.channels());
            bool found = false;
            // Search forward for a universe with a contiguous free block.
            for (int tries = 0; tries < 100000 && !found; ++tries) {
                if (lastUniverse > 0 && u > lastUniverse) break;
                if (addr + need - 1 <= capacity &&
                    !overlapsAny(occ, u, addr, addr + need - 1)) {
                    found = true;
                    break;
                }
                if (pinned) break; // a pin is honoured or reported, never moved
                // Jump past the blocker, else to the next universe.
                int jump = addr;
                for (const auto& o : occ)
                    if (o.universe == u && o.end >= addr && o.start <= addr + need - 1)
                        jump = std::max(jump, o.end + 1);
                if (jump == addr || jump + need - 1 > capacity) { ++u; addr = 1; }
                else addr = jump;
            }
            if (!found) failed = true;
            else {
                tentative.push_back(PixelSegment{run.id, 0, u, addr, addr + need - 1,
                                                 0, remaining});
                addr += need;
            }
        } else {
            while (remaining > 0) {
                if (pinned && tentative.empty()) {
                    if (overlapsAny(occ, u, addr, addr)) { failed = true; break; }
                } else if (!skipOccupied(occ, u, addr, capacity, lastUniverse)) {
                    failed = true; break;
                }
                if (lastUniverse > 0 && u > lastUniverse) { failed = true; break; }
                const int freeEnd = std::min(capacity, nextOccupiedStart(occ, u, addr, capacity) - 1);
                const std::int64_t fit = (freeEnd - addr + 1) / cpp;
                if (fit <= 0) { // tail too small for one pixel, or blocked
                    if (pinned && tentative.empty()) { failed = true; break; }
                    ++u; addr = 1;
                    continue;
                }
                const std::int64_t take = std::min(fit, remaining);
                const int end = addr + static_cast<int>(take * cpp) - 1;
                tentative.push_back(PixelSegment{run.id,
                                                 static_cast<int>(tentative.size()),
                                                 u, addr, end, firstPixel, take});
                occ.push_back({u, addr, end});
                firstPixel += take;
                remaining -= take;
                addr = end + 1;
                if (addr > capacity) { ++u; addr = 1; }
            }
        }

        if (failed) {
            addIssue(plan.issues, Severity::Error,
                     pinned ? "pin_conflict" : "does_not_fit",
                     pinned ? "pinned start conflicts or exceeds universe budget"
                            : "run does not fit within maxUniverses",
                     run.id);
            continue;
        }
        // Commit.
        for (const auto& seg : tentative) {
            plan.segments.push_back(seg);
            occupied.push_back({seg.universe, seg.startAddress, seg.endAddress});
        }
        summary.placed = true;
        summary.segmentCount = static_cast<int>(tentative.size());
        summary.firstUniverse = tentative.front().universe;
        summary.lastUniverse = tentative.back().universe;
        plan.totalPhysicalPixels += run.pixelCount;
        plan.totalControlPixels += run.controlPixels();
        plan.totalChannels += run.channels();
        placedAny = true;
        if (!pinned) {
            cursorU = u; cursorAddr = addr + opt.gapChannels;
            while (cursorAddr > capacity) { cursorAddr -= capacity; ++cursorU; }
        }
        if (summary.lastUniverse > kSacnMaxUniverse)
            addIssue(plan.issues, Severity::Error, "exceeds_sacn_universes",
                     "universe beyond sACN range 1..63999", run.id);
        else if (summary.lastUniverse > kArtNetMaxPortAddress + 1)
            addIssue(plan.issues, Severity::Warning, "exceeds_artnet_universes",
                     "universe beyond Art-Net Port-Address range", run.id);
    }

    // Universe usage table.
    std::map<int, UniverseUsage> byUniverse;
    for (const auto& seg : plan.segments) {
        auto& usage = byUniverse[seg.universe];
        usage.universe = seg.universe;
        usage.usedChannels += seg.channels();
        usage.segmentCount += 1;
    }
    for (const auto& r : reserved) {
        if (!r.valid(capacity)) continue;
        auto& usage = byUniverse[r.universe];
        usage.universe = r.universe;
        usage.reservedChannels += r.end - r.start + 1;
    }
    double utilSum = 0;
    for (auto& [u, usage] : byUniverse) {
        usage.freeChannels = capacity - usage.usedChannels - usage.reservedChannels;
        usage.utilization = capacity > 0 ? double(usage.usedChannels) / capacity : 0;
        if (usage.usedChannels > 0) {
            ++plan.universesUsed;
            utilSum += usage.utilization;
        }
        plan.universes.push_back(usage);
    }
    plan.meanUtilization = plan.universesUsed > 0 ? utilSum / plan.universesUsed : 0;
    return plan;
}

IssueList validatePixelSegments(const std::vector<PixelSegment>& segments,
                                const std::vector<PixelRunSpec>& runs,
                                int universeCapacity) {
    IssueList issues;
    std::vector<PixelSegment> sorted = segments;
    std::sort(sorted.begin(), sorted.end(), [](const PixelSegment& a, const PixelSegment& b) {
        if (a.universe != b.universe) return a.universe < b.universe;
        return a.startAddress < b.startAddress;
    });
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        const auto& s = sorted[i];
        if (s.universe < 1 || s.startAddress < 1 || s.endAddress < s.startAddress ||
            s.endAddress > universeCapacity)
            addIssue(issues, Severity::Error, "segment_out_of_range",
                     "segment outside universe capacity", s.runId);
        if (i > 0) {
            const auto& p = sorted[i - 1];
            if (p.universe == s.universe && s.startAddress <= p.endAddress)
                addIssue(issues, Severity::Error, "segment_overlap",
                         "segments overlap in universe " + std::to_string(s.universe),
                         s.runId);
        }
    }
    std::map<std::string, std::vector<PixelSegment>> byRun;
    for (const auto& s : segments) byRun[s.runId].push_back(s);
    for (auto& [runId, segs] : byRun) {
        std::set<int> indices;
        for (const auto& s : segs)
            if (!indices.insert(s.segmentIndex).second)
                addIssue(issues, Severity::Error, "duplicate_segment_index",
                         "segment index repeated within run", runId);
    }
    for (const auto& run : runs) {
        if (!run.enabled) continue;
        auto it = byRun.find(run.id);
        if (it == byRun.end()) {
            if (run.controlPixels() > 0)
                addIssue(issues, Severity::Error, "run_unpatched",
                         "enabled run has no segments", run.id);
            continue;
        }
        auto segs = it->second;
        std::sort(segs.begin(), segs.end(), [](const PixelSegment& a, const PixelSegment& b) {
            return a.firstControlPixel < b.firstControlPixel;
        });
        std::int64_t expect = 0;
        const int cpp = channelsPerPixel(run.format);
        for (const auto& s : segs) {
            if (s.firstControlPixel != expect)
                addIssue(issues, Severity::Error, "coverage_gap",
                         "control pixels missing or duplicated in run", run.id);
            if (s.channels() != s.controlPixels * cpp)
                addIssue(issues, Severity::Error, "segment_width_mismatch",
                         "segment channels != pixels * channelsPerPixel", run.id);
            expect = s.firstControlPixel + s.controlPixels;
        }
        if (expect != run.controlPixels())
            addIssue(issues, Severity::Error, "coverage_incomplete",
                     "segments do not cover the whole run", run.id);
    }
    return issues;
}

std::optional<PixelLocation> locatePixel(const PixelPatchPlan& plan,
                                         const std::vector<PixelRunSpec>& runs,
                                         const std::string& runId,
                                         std::int64_t physicalPixel) {
    const PixelRunSpec* run = nullptr;
    for (const auto& r : runs)
        if (r.id == runId) run = &r;
    if (!run || physicalPixel < 0 || physicalPixel >= run->pixelCount || run->groupSize <= 0)
        return std::nullopt;
    const std::int64_t control = physicalPixel / run->groupSize;
    const int cpp = channelsPerPixel(run->format);
    for (const auto& seg : plan.segments) {
        if (seg.runId != runId) continue;
        if (control >= seg.firstControlPixel &&
            control < seg.firstControlPixel + seg.controlPixels) {
            return PixelLocation{seg.universe,
                                 seg.startAddress + int(control - seg.firstControlPixel) * cpp,
                                 control, seg.segmentIndex};
        }
    }
    return std::nullopt;
}

PatchEstimate estimatePatch(const std::vector<PixelRunSpec>& runs, int universeCapacity) {
    PatchEstimate est;
    std::vector<PixelRunSpec> stripped;
    std::optional<ColorFormat> singleFormat;
    bool mixed = false;
    for (auto run : runs) {
        if (!run.enabled || run.controlPixels() <= 0) continue;
        est.channels += run.channels();
        if (!singleFormat) singleFormat = run.format;
        else if (*singleFormat != run.format) mixed = true;
        run.startUniverse = 0; run.startAddress = 0;
        run.alignToUniverse = false; run.allowSplitAcrossUniverses = true;
        stripped.push_back(run);
    }
    if (singleFormat && !mixed && universeCapacity > 0)
        est.pixelsPerUniverse = universeCapacity / channelsPerPixel(*singleFormat);
    PixelPatchOptions opt;
    opt.universeCapacity = universeCapacity;
    est.universes = planPixelPatch(stripped, opt).universesUsed;
    return est;
}

std::optional<ArtNetAddress> artNetFromLogical(int logicalUniverse) {
    const int portAddress = logicalUniverse - 1;
    if (portAddress < 0 || portAddress > kArtNetMaxPortAddress) return std::nullopt;
    return ArtNetAddress{(portAddress >> 8) & 0x7F, (portAddress >> 4) & 0xF,
                         portAddress & 0xF};
}
std::optional<int> logicalFromArtNet(ArtNetAddress a) {
    if (a.net < 0 || a.net > 127 || a.subNet < 0 || a.subNet > 15 ||
        a.universe < 0 || a.universe > 15)
        return std::nullopt;
    return ((a.net << 8) | (a.subNet << 4) | a.universe) + 1;
}
bool sacnUniverseValid(int logicalUniverse) {
    return logicalUniverse >= 1 && logicalUniverse <= kSacnMaxUniverse;
}

std::vector<int> gridChainOrder(int width, int height, GridOrderOptions opt) {
    std::vector<int> order;
    if (width <= 0 || height <= 0) return order;
    order.reserve(std::size_t(width) * height);
    const bool flipX = opt.start == GridStart::TopRight || opt.start == GridStart::BottomRight;
    const bool flipY = opt.start == GridStart::BottomLeft || opt.start == GridStart::BottomRight;
    const int outer = opt.columnMajor ? width : height;
    const int inner = opt.columnMajor ? height : width;
    for (int o = 0; o < outer; ++o) {
        const bool reverse = opt.serpentine && (o % 2 == 1);
        for (int i = 0; i < inner; ++i) {
            const int along = reverse ? inner - 1 - i : i;
            int x = opt.columnMajor ? o : along;
            int y = opt.columnMajor ? along : o;
            if (flipX) x = width - 1 - x;
            if (flipY) y = height - 1 - y;
            order.push_back(y * width + x);
        }
    }
    return order;
}
int gridChainIndex(int width, int height, int x, int y, GridOrderOptions opt) {
    if (x < 0 || y < 0 || x >= width || y >= height) return -1;
    const auto order = gridChainOrder(width, height, opt);
    const int cell = y * width + x;
    for (int i = 0; i < int(order.size()); ++i)
        if (order[i] == cell) return i;
    return -1;
}

std::string pixelPatchReport(const PixelPatchPlan& plan,
                             const std::vector<PixelRunSpec>& runs) {
    std::ostringstream out;
    out << "Pixel patch plan: " << plan.totalPhysicalPixels << " physical px, "
        << plan.totalControlPixels << " control px, " << plan.totalChannels
        << " channels, " << plan.universesUsed << " universe(s), mean fill "
        << int(plan.meanUtilization * 100 + 0.5) << "%\n";
    for (const auto& run : runs) {
        const auto* sum = plan.summary(run.id);
        out << "- " << (run.name.empty() ? run.id : run.name) << " [" << run.id << "] "
            << toString(run.format);
        if (run.groupSize > 1) out << " group " << run.groupSize;
        if (sum && sum->placed)
            out << ": U" << sum->firstUniverse << "..U" << sum->lastUniverse << " ("
                << sum->segmentCount << " segment(s), " << sum->channels << " ch)\n";
        else
            out << ": NOT PLACED\n";
    }
    for (const auto& issue : plan.issues)
        out << "  [" << toString(issue.severity) << "] " << issue.code << ": "
            << issue.message << (issue.subjectId.empty() ? "" : " (" + issue.subjectId + ")")
            << "\n";
    return out.str();
}
std::string pixelPatchCsv(const PixelPatchPlan& plan) {
    std::ostringstream out;
    out << "run,segment,universe,start,end,first_control_pixel,control_pixels,channels\n";
    for (const auto& s : plan.segments)
        out << csvField(s.runId) << ',' << s.segmentIndex << ',' << s.universe << ','
            << s.startAddress << ',' << s.endAddress << ',' << s.firstControlPixel << ','
            << s.controlPixels << ',' << s.channels() << "\n";
    return out.str();
}
std::string pixelPatchJson(const PixelPatchPlan& plan) {
    std::ostringstream out;
    out << "{\"schema\":\"lumen.led2.pixelpatch/1\",\"universesUsed\":" << plan.universesUsed
        << ",\"totalChannels\":" << plan.totalChannels << ",\"segments\":[";
    bool first = true;
    for (const auto& s : plan.segments) {
        if (!first) out << ',';
        first = false;
        out << "{\"run\":\"" << jsonEscape(s.runId) << "\",\"segment\":" << s.segmentIndex
            << ",\"universe\":" << s.universe << ",\"start\":" << s.startAddress
            << ",\"end\":" << s.endAddress << ",\"firstPixel\":" << s.firstControlPixel
            << ",\"pixels\":" << s.controlPixels << '}';
    }
    out << "]}";
    return out.str();
}

} // namespace lumen::led2
