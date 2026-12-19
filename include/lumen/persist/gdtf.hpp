#pragma once
// GDTF (General Device Type Format) fixture description parser: reads the
// .gdtf ZIP container, parses description.xml into fixture type, DMX modes
// and channels. Read-only import concept: geometry/wheel/physical detail is
// counted, not modelled (see limits in packaging/README.md).
#include <string>
#include <vector>

namespace lumen::persist::gdtf {

struct ChannelFunction {
    std::string name;
    std::string attribute;
    std::string dmxFrom; // as written, e.g. "0/1"
    std::string defaultValue;
};

struct Channel {
    int dmxBreak = 1;
    std::vector<int> offsets; // 1-based DMX offsets within the break
    std::string geometry;
    std::string highlight;
    std::vector<ChannelFunction> functions;
    [[nodiscard]] std::string primaryAttribute() const {
        return functions.empty() ? std::string{} : functions.front().attribute;
    }
};

struct Mode {
    std::string name;
    std::string geometry;
    std::vector<Channel> channels;
    [[nodiscard]] int footprint() const; // max offset across channels
};

struct FixtureType {
    std::string name;
    std::string shortName;
    std::string longName;
    std::string manufacturer;
    std::string description;
    std::string fixtureTypeId;
    std::string dataVersion;
    std::vector<std::string> geometryNames;
    std::vector<Mode> modes;
    int wheelCount = 0;
    int attributeCount = 0;
};

struct Result {
    bool ok = false;
    std::string error;
    FixtureType fixture;
    std::vector<std::string> containerEntries; // files inside the .gdtf
};

Result parseFile(const std::string& path);          // .gdtf ZIP container
Result parseDescriptionXml(const std::string& xml); // bare description.xml

} // namespace lumen::persist::gdtf
