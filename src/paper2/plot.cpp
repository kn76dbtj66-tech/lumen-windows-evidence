#include "lumen/paper2/plot.hpp"

#include "lumen/paperwork/export.hpp"  // escapeHtml (XML-safe for our text)
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::paper2 {
namespace {

bool hasAttr(const core::FixtureMode* mode, const char* attr) {
    return mode && mode->findAttribute(attr) != nullptr;
}

std::string typeName(const core::PatchManager& patch, const core::FixtureInstance& f) {
    const auto* p = patch.profile(f.profileId);
    if (!p) return f.profileId;
    return p->manufacturer.empty() ? p->name : p->manufacturer + " " + p->name;
}

int unitKey(const std::string& unit) {  // numeric units sort numerically
    if (unit.empty()) return 1 << 28;
    char* end = nullptr;
    const long v = std::strtol(unit.c_str(), &end, 10);
    return (end && *end == '\0') ? static_cast<int>(v) : (1 << 28);
}

std::string num(double v) { return formatNumber(v, 2); }

} // namespace

const char* toString(SymbolKind k) {
    switch (k) {
        case SymbolKind::Conventional: return "Conventional";
        case SymbolKind::LedWash: return "LED wash";
        case SymbolKind::MovingSpot: return "Moving spot";
        case SymbolKind::MovingWash: return "Moving wash";
        case SymbolKind::Strobe: return "Strobe";
        case SymbolKind::Blinder: return "Blinder";
        case SymbolKind::Laser: return "Laser";
        case SymbolKind::Effect: return "Effect";
        case SymbolKind::Other: return "Other";
    }
    return "Other";
}

SymbolKind inferSymbol(const core::FixtureProfile* profile, const std::string& modeName) {
    if (!profile) return SymbolKind::Other;
    const core::FixtureMode* mode = profile->findMode(modeName);
    if (!mode && !profile->modes.empty()) mode = &profile->modes.front();
    const std::string label = profile->manufacturer + " " + profile->name + " " + profile->id;
    const bool moving = hasAttr(mode, "PAN") || hasAttr(mode, "TILT");
    if (hasAttr(mode, "LASER") || containsIgnoreCase(label, "laser")) return SymbolKind::Laser;
    if (containsIgnoreCase(label, "blinder") || containsIgnoreCase(label, "audience"))
        return SymbolKind::Blinder;
    if (containsIgnoreCase(label, "smoke") || containsIgnoreCase(label, "haze") ||
        containsIgnoreCase(label, "fog") || hasAttr(mode, "FAN"))
        return SymbolKind::Effect;
    if (moving)
        return containsIgnoreCase(label, "wash") ? SymbolKind::MovingWash
                                                 : SymbolKind::MovingSpot;
    if (hasAttr(mode, "STROBE")) return SymbolKind::Strobe;
    if (hasAttr(mode, "RED") || hasAttr(mode, "GREEN") || hasAttr(mode, "BLUE") ||
        hasAttr(mode, "WHITE") || hasAttr(mode, "AMBER"))
        return SymbolKind::LedWash;
    if (mode && mode->channels.size() == 1 && hasAttr(mode, "DIMMER"))
        return SymbolKind::Conventional;
    return SymbolKind::Other;
}

double PlotPosition::lengthM() const {
    return std::hypot(x2M - x1M, y2M - y1M);
}

std::string PlotFixture::callout(bool showAddress, bool showColor) const {
    std::string out;
    if (showAddress) out = paperwork::formatAddress(universe, address);
    if (showColor && !color.empty()) {
        if (!out.empty()) out += " · ";
        out += color;
    }
    return out;
}

LightingPlot buildPlot(const core::PatchManager& patch,
                       const paperwork::FixtureMetaMap& meta,
                       const std::vector<Placement>& placements,
                       const std::vector<PlotPosition>& positions, PlotOptions options) {
    LightingPlot plot;
    plot.header = options.header;
    plot.options = options;
    plot.positions = positions;

    std::map<int, Placement> byFixture;
    for (const auto& p : placements) {
        if (!patch.fixture(p.fixtureId)) {
            plot.issues.push_back({Severity::Error, "plot.unknown-fixture",
                                   "Placement for fixture " + std::to_string(p.fixtureId) +
                                       ", which is not patched",
                                   p.fixtureId, std::nullopt});
            continue;
        }
        if (!byFixture.emplace(p.fixtureId, p).second) {
            plot.issues.push_back({Severity::Error, "plot.duplicate-placement",
                                   "Fixture " + std::to_string(p.fixtureId) +
                                       " placed more than once; first placement kept",
                                   p.fixtureId, std::nullopt});
        }
    }

    std::set<std::string> knownPositions;
    for (const auto& pos : positions) knownPositions.insert(pos.name);

    for (const auto& f : patch.fixtures()) {
        PlotFixture pf;
        pf.fixtureId = f.id;
        pf.name = f.name;
        pf.type = typeName(patch, f);
        pf.mode = f.modeName;
        pf.universe = f.universe;
        pf.address = f.address;
        const int fp = patch.footprintOf(f);
        pf.footprint = fp > 0 ? fp : 0;
        pf.symbol = inferSymbol(patch.profile(f.profileId), f.modeName);
        if (auto it = meta.find(f.id); it != meta.end()) {
            pf.position = it->second.position;
            pf.unit = it->second.unit;
            pf.color = it->second.color;
            pf.purpose = it->second.purpose;
        }
        if (auto it = byFixture.find(f.id); it != byFixture.end()) pf.placement = it->second;
        if (pf.placed()) {
            ++plot.placedCount;
        } else {
            ++plot.unplacedCount;
            if (options.warnUnplaced)
                plot.issues.push_back({Severity::Warning, "plot.unplaced",
                                       "Fixture " + std::to_string(f.id) + " (" + pf.name +
                                           ") has no plot placement",
                                       f.id, std::nullopt});
        }
        if (!positions.empty() && !pf.position.empty() &&
            !knownPositions.count(pf.position))
            plot.issues.push_back({Severity::Warning, "plot.unknown-position",
                                   "Fixture " + std::to_string(f.id) + " position '" +
                                       pf.position + "' is not drawn on the plot",
                                   f.id, std::nullopt});
        plot.fixtures.push_back(std::move(pf));
    }

    std::sort(plot.fixtures.begin(), plot.fixtures.end(),
              [](const PlotFixture& a, const PlotFixture& b) {
                  if (a.position != b.position) {
                      if (a.position.empty()) return false;
                      if (b.position.empty()) return true;
                      return a.position < b.position;
                  }
                  if (unitKey(a.unit) != unitKey(b.unit)) return unitKey(a.unit) < unitKey(b.unit);
                  if (a.unit != b.unit) return a.unit < b.unit;
                  return a.fixtureId < b.fixtureId;
              });

    // Overlapping symbols (placed pairs closer than the warning distance).
    for (std::size_t i = 0; i < plot.fixtures.size(); ++i) {
        const auto& a = plot.fixtures[i];
        if (!a.placed()) continue;
        for (std::size_t j = i + 1; j < plot.fixtures.size(); ++j) {
            const auto& b = plot.fixtures[j];
            if (!b.placed()) continue;
            const double d = std::hypot(a.placement->xM - b.placement->xM,
                                        a.placement->yM - b.placement->yM);
            if (d < options.overlapWarnM)
                plot.issues.push_back({Severity::Warning, "plot.symbol-overlap",
                                       "Fixtures " + std::to_string(a.fixtureId) + " and " +
                                           std::to_string(b.fixtureId) + " are " + num(d) +
                                           " m apart on the plot",
                                       a.fixtureId, std::nullopt});
        }
    }

    // Legend + bounds.
    std::map<std::pair<int, std::string>, LegendEntry> legend;
    auto grow = [&](double x, double y) {
        if (plot.bounds.empty) {
            plot.bounds = {x, y, x, y, false};
        } else {
            plot.bounds.minX = std::min(plot.bounds.minX, x);
            plot.bounds.minY = std::min(plot.bounds.minY, y);
            plot.bounds.maxX = std::max(plot.bounds.maxX, x);
            plot.bounds.maxY = std::max(plot.bounds.maxY, y);
        }
    };
    for (const auto& pf : plot.fixtures) {
        auto& e = legend[{static_cast<int>(pf.symbol), pf.type}];
        e.symbol = pf.symbol;
        e.type = pf.type;
        ++e.count;
        if (pf.placed()) {
            ++e.placed;
            grow(pf.placement->xM, pf.placement->yM);
        }
    }
    for (const auto& pos : plot.positions) {
        grow(pos.x1M, pos.y1M);
        grow(pos.x2M, pos.y2M);
    }
    for (auto& [key, e] : legend) plot.legend.push_back(e);
    return plot;
}

paperwork::Report LightingPlot::toReport() const {
    paperwork::Report r;
    r.title = "Lighting Plot";
    r.showName = header.showName;
    r.meta = header.titleBlock();
    r.meta.emplace_back("Fixtures", std::to_string(fixtures.size()) + " (" +
                                        std::to_string(placedCount) + " placed, " +
                                        std::to_string(unplacedCount) + " unplaced)");

    paperwork::Table t;
    t.title = "Plot schedule";
    t.columns = {"Fixture", "Name", "Type", "Symbol", "Position", "Unit", "Address",
                 "Colour", "Purpose", "X (m)", "Y (m)", "Height (m)"};
    t.columnWeights = {0.9, 1.8, 2.2, 1.4, 1.4, 0.7, 1.0, 1.0, 1.8, 0.8, 0.8, 1.0};
    for (const auto& pf : fixtures) {
        t.rows.push_back({std::to_string(pf.fixtureId), pf.name, pf.type,
                          toString(pf.symbol), pf.position, pf.unit,
                          paperwork::formatAddress(pf.universe, pf.address), pf.color,
                          pf.purpose,
                          pf.placed() ? num(pf.placement->xM) : "",
                          pf.placed() ? num(pf.placement->yM) : "",
                          pf.placed() && pf.placement->heightM > 0
                              ? num(pf.placement->heightM) : ""});
    }
    if (t.rows.empty()) t.footnote = "No fixtures patched.";
    r.tables.push_back(std::move(t));

    paperwork::Table legendTable;
    legendTable.title = "Legend";
    legendTable.columns = {"Symbol", "Type", "Qty", "Placed"};
    legendTable.columnWeights = {1.6, 3.0, 0.8, 0.9};
    for (const auto& e : legend)
        legendTable.rows.push_back({toString(e.symbol), e.type, std::to_string(e.count),
                                    std::to_string(e.placed)});
    r.tables.push_back(std::move(legendTable));

    if (!positions.empty()) {
        paperwork::Table pos;
        pos.title = "Hang positions";
        pos.columns = {"Position", "Length (m)", "Height (m)", "Fixtures"};
        pos.columnWeights = {2.4, 1.2, 1.2, 1.0};
        for (const auto& p : positions) {
            int n = 0;
            for (const auto& pf : fixtures) if (pf.position == p.name) ++n;
            pos.rows.push_back({p.name, num(p.lengthM()),
                                p.heightM > 0 ? num(p.heightM) : "", std::to_string(n)});
        }
        r.tables.push_back(std::move(pos));
    }
    for (const auto& issue : issues) r.warnings.push_back(issue.toString());
    return r;
}

std::string LightingPlot::toSvg(double widthMm, double heightMm) const {
    if (widthMm < 100) widthMm = 100;
    if (heightMm < 100) heightMm = 100;
    const double marginMm = 12.0;
    const double titleMm = 26.0;    // title block strip at the bottom
    const double legendMm = legend.empty() ? 0.0 : 44.0;  // right column
    const double drawW = widthMm - 2 * marginMm - legendMm;
    const double drawH = heightMm - 2 * marginMm - titleMm;

    PlotBounds b = bounds;
    if (b.empty) b = {-5, -3, 5, 3, false};
    const double m = std::max(0.0, options.marginM);
    const double worldW = std::max(1.0, b.widthM() + 2 * m);
    const double worldH = std::max(1.0, b.heightM() + 2 * m);
    const double scale = std::min(drawW / worldW, drawH / worldH);  // mm per metre
    const double originX = marginMm + (drawW - worldW * scale) / 2.0;
    const double originY = marginMm + (drawH - worldH * scale) / 2.0;
    auto sx = [&](double x) { return originX + (x - (b.minX - m)) * scale; };
    auto sy = [&](double y) {  // upstage (+y) at the top
        return originY + ((b.maxY + m) - y) * scale;
    };
    const double radiusMm = std::max(1.6, options.symbolRadiusM * scale);

    std::string s;
    s += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    s += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + num(widthMm) +
         "mm\" height=\"" + num(heightMm) + "mm\" viewBox=\"0 0 " + num(widthMm) + " " +
         num(heightMm) + "\">\n";
    s += "<title>" + paperwork::escapeHtml(header.showName.empty() ? "Lighting Plot"
                                                                    : header.showName + " — Lighting Plot") +
         "</title>\n";
    s += "<rect x=\"0\" y=\"0\" width=\"" + num(widthMm) + "\" height=\"" + num(heightMm) +
         "\" fill=\"#ffffff\"/>\n";
    s += "<g font-family=\"sans-serif\" fill=\"#111318\">\n";

    // 1 m grid over the world extent.
    s += "<g stroke=\"#e3e6ee\" stroke-width=\"0.15\">\n";
    for (double x = std::ceil(b.minX - m); x <= b.maxX + m; x += 1.0)
        s += "<line x1=\"" + num(sx(x)) + "\" y1=\"" + num(sy(b.maxY + m)) + "\" x2=\"" +
             num(sx(x)) + "\" y2=\"" + num(sy(b.minY - m)) + "\"/>\n";
    for (double y = std::ceil(b.minY - m); y <= b.maxY + m; y += 1.0)
        s += "<line x1=\"" + num(sx(b.minX - m)) + "\" y1=\"" + num(sy(y)) + "\" x2=\"" +
             num(sx(b.maxX + m)) + "\" y2=\"" + num(sy(y)) + "\"/>\n";
    s += "</g>\n";

    // Hang positions.
    for (const auto& p : positions) {
        s += "<line x1=\"" + num(sx(p.x1M)) + "\" y1=\"" + num(sy(p.y1M)) + "\" x2=\"" +
             num(sx(p.x2M)) + "\" y2=\"" + num(sy(p.y2M)) +
             "\" stroke=\"#6366f1\" stroke-width=\"0.7\"/>\n";
        s += "<text x=\"" + num(sx((p.x1M + p.x2M) / 2.0)) + "\" y=\"" +
             num(sy((p.y1M + p.y2M) / 2.0) - radiusMm - 1.2) +
             "\" font-size=\"3.2\" font-weight=\"bold\" text-anchor=\"middle\" fill=\"#4338ca\">" +
             paperwork::escapeHtml(p.name) + "</text>\n";
    }

    // Fixture symbols.
    for (const auto& pf : fixtures) {
        if (!pf.placed()) continue;
        const double cx = sx(pf.placement->xM);
        const double cy = sy(pf.placement->yM);
        const double r = radiusMm;
        const std::string stroke = " stroke=\"#111318\" stroke-width=\"0.35\" fill=\"#ffffff\"";
        switch (pf.symbol) {
            case SymbolKind::MovingSpot:
            case SymbolKind::MovingWash:
                s += "<circle cx=\"" + num(cx) + "\" cy=\"" + num(cy) + "\" r=\"" + num(r) +
                     "\"" + stroke + "/><circle cx=\"" + num(cx) + "\" cy=\"" + num(cy) +
                     "\" r=\"" + num(r * 0.45) + "\" fill=\"#111318\"/>\n";
                break;
            case SymbolKind::LedWash:
                s += "<rect x=\"" + num(cx - r) + "\" y=\"" + num(cy - r * 0.7) +
                     "\" width=\"" + num(2 * r) + "\" height=\"" + num(1.4 * r) + "\"" +
                     stroke + "/>\n";
                break;
            case SymbolKind::Strobe:
            case SymbolKind::Blinder:
                s += "<rect x=\"" + num(cx - r) + "\" y=\"" + num(cy - r) + "\" width=\"" +
                     num(2 * r) + "\" height=\"" + num(2 * r) + "\"" + stroke +
                     "/><line x1=\"" + num(cx - r) + "\" y1=\"" + num(cy - r) + "\" x2=\"" +
                     num(cx + r) + "\" y2=\"" + num(cy + r) +
                     "\" stroke=\"#111318\" stroke-width=\"0.3\"/>\n";
                break;
            case SymbolKind::Laser:
            case SymbolKind::Effect:
                s += "<polygon points=\"" + num(cx) + "," + num(cy - r) + " " + num(cx + r) +
                     "," + num(cy + r) + " " + num(cx - r) + "," + num(cy + r) + "\"" +
                     stroke + "/>\n";
                break;
            case SymbolKind::Conventional:
            case SymbolKind::Other:
                s += "<circle cx=\"" + num(cx) + "\" cy=\"" + num(cy) + "\" r=\"" + num(r) +
                     "\"" + stroke + "/>\n";
                break;
        }
        // Rotation tick (0 deg = toward audience = down the sheet).
        const double rad = pf.placement->rotationDeg * 3.141592653589793 / 180.0;
        s += "<line x1=\"" + num(cx) + "\" y1=\"" + num(cy) + "\" x2=\"" +
             num(cx + std::sin(rad) * r * 1.35) + "\" y2=\"" +
             num(cy + std::cos(rad) * r * 1.35) +
             "\" stroke=\"#22d3ee\" stroke-width=\"0.45\"/>\n";
        const std::string inside = (options.showUnit && !pf.unit.empty())
                                       ? pf.unit : std::to_string(pf.fixtureId);
        s += "<text x=\"" + num(cx) + "\" y=\"" + num(cy + 1.1) +
             "\" font-size=\"3\" text-anchor=\"middle\">" +
             paperwork::escapeHtml(inside) + "</text>\n";
        const std::string callout = pf.callout(options.showAddress, options.showColor);
        if (!callout.empty())
            s += "<text x=\"" + num(cx) + "\" y=\"" + num(cy + r + 3.4) +
                 "\" font-size=\"2.6\" text-anchor=\"middle\" fill=\"#444b5e\">" +
                 paperwork::escapeHtml(callout) + "</text>\n";
    }

    // Audience arrow + scale bar (5 m, or 1 m on tiny plots).
    const double arrowY = marginMm + drawH + 5.0;
    s += "<text x=\"" + num(marginMm + drawW / 2.0) + "\" y=\"" + num(arrowY) +
         "\" font-size=\"3.4\" letter-spacing=\"2\" text-anchor=\"middle\">AUDIENCE</text>\n";
    const double barM = (5.0 * scale <= drawW / 2.0) ? 5.0 : 1.0;
    const double barY = arrowY + 3.0;
    s += "<g stroke=\"#111318\" stroke-width=\"0.4\"><line x1=\"" + num(marginMm) +
         "\" y1=\"" + num(barY) + "\" x2=\"" + num(marginMm + barM * scale) + "\" y2=\"" +
         num(barY) + "\"/></g>\n";
    s += "<text x=\"" + num(marginMm) + "\" y=\"" + num(barY + 3.6) +
         "\" font-size=\"2.6\">0</text><text x=\"" + num(marginMm + barM * scale) +
         "\" y=\"" + num(barY + 3.6) + "\" font-size=\"2.6\" text-anchor=\"end\">" +
         num(barM) + " m</text>\n";

    // Legend column.
    if (!legend.empty()) {
        const double lx = widthMm - marginMm - legendMm + 4.0;
        double ly = marginMm + 4.0;
        s += "<text x=\"" + num(lx) + "\" y=\"" + num(ly) +
             "\" font-size=\"3.6\" font-weight=\"bold\">LEGEND</text>\n";
        for (const auto& e : legend) {
            ly += 5.2;
            s += "<text x=\"" + num(lx) + "\" y=\"" + num(ly) + "\" font-size=\"2.8\">" +
                 paperwork::escapeHtml(std::string(toString(e.symbol)) + " — " + e.type +
                                       " ×" + std::to_string(e.count)) +
                 "</text>\n";
        }
        if (unplacedCount > 0) {
            ly += 6.0;
            s += "<text x=\"" + num(lx) + "\" y=\"" + num(ly) +
                 "\" font-size=\"2.8\" fill=\"#b45309\">" +
                 std::to_string(unplacedCount) + " fixture(s) not placed</text>\n";
        }
    }

    // Title block.
    const double ty = heightMm - marginMm - titleMm + 8.0;
    s += "<line x1=\"" + num(marginMm) + "\" y1=\"" + num(ty - 5.0) + "\" x2=\"" +
         num(widthMm - marginMm) + "\" y2=\"" + num(ty - 5.0) +
         "\" stroke=\"#111318\" stroke-width=\"0.5\"/>\n";
    s += "<text x=\"" + num(marginMm) + "\" y=\"" + num(ty) +
         "\" font-size=\"5\" font-weight=\"bold\">" +
         paperwork::escapeHtml(header.showName.empty() ? "Lighting Plot" : header.showName) +
         "</text>\n";
    std::string sub;
    for (const auto& [label, value] : header.titleBlock()) {
        if (label == "Show") continue;
        if (!sub.empty()) sub += "   ·   ";
        sub += label + ": " + value;
    }
    if (!sub.empty())
        s += "<text x=\"" + num(marginMm) + "\" y=\"" + num(ty + 5.0) +
             "\" font-size=\"3\">" + paperwork::escapeHtml(sub) + "</text>\n";
    s += "<text x=\"" + num(widthMm - marginMm) + "\" y=\"" + num(ty) +
         "\" font-size=\"3.4\" text-anchor=\"end\">Scale 1:" +
         std::to_string(static_cast<long long>(std::llround(1000.0 / scale))) + "</text>\n";

    s += "</g>\n</svg>\n";
    return s;
}

} // namespace lumen::paper2
