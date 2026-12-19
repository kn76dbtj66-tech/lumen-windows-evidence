#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::surfmap {

enum class Connection { UsbHid, Ethernet };
enum class ControlType { Encoder, Fader, MotorizedFader, Button, Display };
enum class Function { None, Executor, ProgrammerAttribute, CueGo, GrandMaster };
enum class SortKey { Id, Name, Connection };

std::string to_string(Connection value);
std::string to_string(ControlType value);
std::string to_string(Function value);

struct Mapping {
    Function function{Function::None};
    std::string target;
};

struct Feedback {
    std::string led_color;
    std::string display_text;
    double motor_position{0.0};
};

struct Control {
    std::string id;
    std::string name;
    ControlType type{ControlType::Button};
    double minimum{0.0};
    double maximum{1.0};
    double value{0.0};
    Mapping mapping;
    Feedback feedback;
};

struct Page {
    std::string id;
    std::string name;
    std::vector<Control> controls;
};

struct Surface {
    std::string id;
    std::string name;
    std::string manufacturer;
    std::string model;
    Connection connection{Connection::UsbHid};
    int protocol_min{1};
    int protocol_max{1};
    std::vector<std::string> tags;
    std::vector<Page> pages;
};

struct Negotiation {
    Connection connection{Connection::UsbHid};
    int version{1};
};

std::optional<Negotiation> negotiate(
    const Surface& surface, Connection requested, int peer_min, int peer_max);

std::size_t control_count(const Surface& surface);
bool valid(const Surface& surface);
Control make_control(const struct Preset& preset, std::string id,
                     std::string name, double minimum, double maximum);

struct Preset {
    std::string id;
    std::string name;
    ControlType type{ControlType::Button};
    Mapping mapping;
    Feedback feedback;
};

struct SurfaceTemplate {
    std::string id;
    std::string name;
    std::map<std::string, std::string, std::less<>> criteria;
};

struct TemplateResult {
    std::vector<std::string> missing;
    std::vector<std::string> failed;
    bool passed() const { return missing.empty() && failed.empty(); }
};

TemplateResult evaluate(const SurfaceTemplate& surface_template,
                        const Surface& surface);

struct SearchFilter {
    std::string text;
    std::optional<Connection> connection{std::nullopt};
    std::optional<ControlType> control_type{std::nullopt};
};

std::string encode(const Surface& surface);
std::optional<Surface> decode(std::string_view text);
std::string encode_registry(const std::vector<Surface>& surfaces);
std::optional<std::vector<Surface>> decode_registry(std::string_view text);

class Registry {
public:
    bool add(Surface surface);
    bool merge(const Surface& surface);
    bool erase(std::string_view id);
    Surface* find(std::string_view id);
    const Surface* find(std::string_view id) const;

    std::vector<Surface> search(
        SearchFilter filter = {}, SortKey sort_key = SortKey::Name,
        bool ascending = true) const;

    std::string export_text() const;
    bool import_text(std::string_view text);
    const std::vector<Surface>& surfaces() const { return surfaces_; }

private:
    std::vector<Surface> surfaces_;
};

} // namespace lumen::surfmap
