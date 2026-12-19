#include "lumen/persist/gdtf.hpp"

#include "lumen/persist/xml.hpp"
#include "lumen/persist/zip.hpp"

#include <algorithm>
#include <cstdlib>

namespace lumen::persist::gdtf {
namespace {

int toInt(const std::string& s, int fallback = 0) {
    if (s.empty()) return fallback;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    return end == s.c_str() ? fallback : static_cast<int>(v);
}
std::vector<int> parseOffsets(const std::string& s) {
    std::vector<int> out;
    std::size_t pos = 0;
    while (pos <= s.size()) {
        const auto comma = s.find(',', pos);
        const std::string part =
            s.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
        if (!part.empty() && part != "None") out.push_back(toInt(part));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}
void collectGeometryNames(const xml::Node& node, std::vector<std::string>& out) {
    for (const auto& c : node.children) {
        if (c.name == "Geometry" || c.name == "Axis" || c.name == "Beam" ||
            c.name == "MediaServerLayer" || c.name == "MediaServerCamera" ||
            c.name == "Display" || c.name == "GeometryReference" ||
            c.name == "Laser" || c.name == "WiringObject" || c.name == "Inventory" ||
            c.name == "Structure" || c.name == "Support" || c.name == "Magnet" ||
            c.name == "FilterBeam" || c.name == "FilterColor" ||
            c.name == "FilterGobo" || c.name == "FilterShaper")
            if (auto n = c.attr("Name")) out.push_back(*n);
        collectGeometryNames(c, out);
    }
}

} // namespace

int Mode::footprint() const {
    int fp = 0;
    for (const auto& ch : channels)
        for (int o : ch.offsets) fp = std::max(fp, o);
    return fp;
}

Result parseDescriptionXml(const std::string& text) {
    Result r;
    const auto doc = xml::parse(text);
    if (!doc.ok) { r.error = "gdtf: XML error: " + doc.error; return r; }
    const xml::Node* ft = doc.root.name == "FixtureType"
                              ? &doc.root
                              : doc.root.child("FixtureType");
    if (!ft) { r.error = "gdtf: no FixtureType element"; return r; }
    auto& f = r.fixture;
    f.dataVersion = doc.root.attrOr("DataVersion");
    f.name = ft->attrOr("Name");
    f.shortName = ft->attrOr("ShortName");
    f.longName = ft->attrOr("LongName");
    f.manufacturer = ft->attrOr("Manufacturer");
    f.description = ft->attrOr("Description");
    f.fixtureTypeId = ft->attrOr("FixtureTypeID");
    if (f.name.empty()) { r.error = "gdtf: FixtureType has no Name"; return r; }

    if (const xml::Node* geos = ft->child("Geometries"))
        collectGeometryNames(*geos, f.geometryNames);
    if (const xml::Node* wheels = ft->child("Wheels"))
        f.wheelCount = static_cast<int>(wheels->childrenNamed("Wheel").size());
    if (const xml::Node* attrs = ft->child("AttributeDefinitions"))
        if (const xml::Node* list = attrs->child("Attributes"))
            f.attributeCount = static_cast<int>(list->childrenNamed("Attribute").size());

    const xml::Node* modes = ft->child("DMXModes");
    if (!modes || modes->childrenNamed("DMXMode").empty()) {
        r.error = "gdtf: no DMXModes/DMXMode";
        return r;
    }
    for (const xml::Node* modeNode : modes->childrenNamed("DMXMode")) {
        Mode mode;
        mode.name = modeNode->attrOr("Name");
        mode.geometry = modeNode->attrOr("Geometry");
        if (const xml::Node* chans = modeNode->child("DMXChannels")) {
            for (const xml::Node* chNode : chans->childrenNamed("DMXChannel")) {
                Channel ch;
                ch.dmxBreak = toInt(chNode->attrOr("DMXBreak", "1"), 1);
                ch.offsets = parseOffsets(chNode->attrOr("Offset"));
                ch.geometry = chNode->attrOr("Geometry");
                ch.highlight = chNode->attrOr("Highlight");
                for (const xml::Node* lc : chNode->childrenNamed("LogicalChannel")) {
                    for (const xml::Node* fn : lc->childrenNamed("ChannelFunction")) {
                        ChannelFunction cf;
                        cf.name = fn->attrOr("Name");
                        cf.attribute = fn->attrOr("Attribute", lc->attrOr("Attribute"));
                        cf.dmxFrom = fn->attrOr("DMXFrom");
                        cf.defaultValue = fn->attrOr("Default");
                        ch.functions.push_back(std::move(cf));
                    }
                    if (ch.functions.empty() && lc->attr("Attribute")) {
                        ChannelFunction cf;
                        cf.attribute = lc->attrOr("Attribute");
                        ch.functions.push_back(std::move(cf));
                    }
                }
                mode.channels.push_back(std::move(ch));
            }
        }
        f.modes.push_back(std::move(mode));
    }
    r.ok = true;
    return r;
}

Result parseFile(const std::string& path) {
    const auto archive = zip::openFile(path);
    if (!archive.ok) {
        Result r;
        r.error = "gdtf: " + archive.error;
        return r;
    }
    std::string xmlText, error;
    if (!archive.extractText("description.xml", xmlText, error)) {
        Result r;
        r.error = "gdtf: " + error;
        return r;
    }
    Result r = parseDescriptionXml(xmlText);
    for (const auto& e : archive.entries) r.containerEntries.push_back(e.name);
    return r;
}

} // namespace lumen::persist::gdtf
