#include "lumen/surfmap/surfmap.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace lumen::surfmap {
namespace {

std::string lower(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (const unsigned char c : value)
        result.push_back(static_cast<char>(std::tolower(c)));
    return result;
}

bool has_text(std::string_view value, std::string_view query)
{
    return lower(value).find(lower(query)) != std::string::npos;
}

std::string number(double value)
{
    std::ostringstream out;
    out << std::setprecision(17) << value;
    return out.str();
}

std::string escape(std::string_view value)
{
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex[c >> 4]);
            result.push_back(hex[c & 15]);
        }
    }
    return result;
}

int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

std::optional<std::string> unescape(std::string_view value)
{
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) return std::nullopt;
        const int hi = hex_value(value[i + 1]);
        const int lo = hex_value(value[i + 2]);
        if (hi < 0 || lo < 0) return std::nullopt;
        result.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
    }
    return result;
}

std::vector<std::string_view> split(std::string_view value, char delimiter)
{
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = value.find(delimiter, start);
        parts.push_back(value.substr(start, end == std::string_view::npos
                                               ? end : end - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return parts;
}

std::optional<int> parse_int(std::string_view value)
{
    int result = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(),
                                        result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        return std::nullopt;
    return result;
}

std::optional<double> parse_double(std::string_view value)
{
    try {
        std::size_t used = 0;
        const double result = std::stod(std::string(value), &used);
        if (used != value.size() || !std::isfinite(result)) return std::nullopt;
        return result;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<Connection> parse_connection(std::string_view value)
{
    if (value == "usb-hid") return Connection::UsbHid;
    if (value == "ethernet") return Connection::Ethernet;
    return std::nullopt;
}

std::optional<ControlType> parse_control_type(std::string_view value)
{
    if (value == "encoder") return ControlType::Encoder;
    if (value == "fader") return ControlType::Fader;
    if (value == "motorized-fader") return ControlType::MotorizedFader;
    if (value == "button") return ControlType::Button;
    if (value == "display") return ControlType::Display;
    return std::nullopt;
}

std::optional<Function> parse_function(std::string_view value)
{
    if (value == "none") return Function::None;
    if (value == "executor") return Function::Executor;
    if (value == "programmer-attribute") return Function::ProgrammerAttribute;
    if (value == "cue-go") return Function::CueGo;
    if (value == "grand-master") return Function::GrandMaster;
    return std::nullopt;
}

std::optional<std::vector<std::string>> decode_fields(
    const std::vector<std::string_view>& parts, std::size_t first)
{
    std::vector<std::string> result;
    for (std::size_t i = first; i < parts.size(); ++i) {
        auto field = unescape(parts[i]);
        if (!field) return std::nullopt;
        result.push_back(std::move(*field));
    }
    return result;
}

bool matches_text(const Surface& surface, std::string_view query)
{
    if (query.empty()) return true;
    if (has_text(surface.id, query) || has_text(surface.name, query) ||
        has_text(surface.manufacturer, query) || has_text(surface.model, query))
        return true;
    for (const auto& tag : surface.tags)
        if (has_text(tag, query)) return true;
    for (const auto& page : surface.pages) {
        if (has_text(page.id, query) || has_text(page.name, query)) return true;
        for (const auto& control : page.controls)
            if (has_text(control.id, query) || has_text(control.name, query))
                return true;
    }
    return false;
}

bool has_control_type(const Surface& surface, ControlType type)
{
    for (const auto& page : surface.pages)
        for (const auto& control : page.controls)
            if (control.type == type) return true;
    return false;
}

std::string sort_value(const Surface& surface, SortKey key)
{
    switch (key) {
    case SortKey::Id: return surface.id;
    case SortKey::Name: return surface.name;
    case SortKey::Connection: return to_string(surface.connection);
    }
    return surface.id;
}

std::optional<std::string> criterion_value(const SurfaceTemplate& surface_template,
                                           const Surface& surface,
                                           std::string_view key)
{
    if (key == "name") return surface.name;
    if (key == "manufacturer")
        return surface.manufacturer.empty()
                   ? std::nullopt : std::optional<std::string>(surface.manufacturer);
    if (key == "model")
        return surface.model.empty()
                   ? std::nullopt : std::optional<std::string>(surface.model);
    if (key == "connection") return to_string(surface.connection);
    if (key == "protocol_min") return std::to_string(surface.protocol_min);
    if (key == "protocol_max") return std::to_string(surface.protocol_max);
    if (key == "control_count")
        return std::to_string(control_count(surface));
    if (key.starts_with("tag:")) {
        const std::string_view tag = key.substr(4);
        const bool found = std::find(surface.tags.begin(), surface.tags.end(), tag)
                           != surface.tags.end();
        return found ? "true" : "false";
    }
    (void)surface_template;
    return std::nullopt;
}

void merge_page(Page& destination, const Page& source)
{
    destination.name = source.name;
    for (const auto& control : source.controls) {
        const auto found = std::find_if(
            destination.controls.begin(), destination.controls.end(),
            [&](const Control& current) { return current.id == control.id; });
        if (found == destination.controls.end())
            destination.controls.push_back(control);
        else
            *found = control;
    }
}

} // namespace

std::string to_string(Connection value)
{
    switch (value) {
    case Connection::UsbHid: return "usb-hid";
    case Connection::Ethernet: return "ethernet";
    }
    return "usb-hid";
}

std::string to_string(ControlType value)
{
    switch (value) {
    case ControlType::Encoder: return "encoder";
    case ControlType::Fader: return "fader";
    case ControlType::MotorizedFader: return "motorized-fader";
    case ControlType::Button: return "button";
    case ControlType::Display: return "display";
    }
    return "button";
}

std::string to_string(Function value)
{
    switch (value) {
    case Function::None: return "none";
    case Function::Executor: return "executor";
    case Function::ProgrammerAttribute: return "programmer-attribute";
    case Function::CueGo: return "cue-go";
    case Function::GrandMaster: return "grand-master";
    }
    return "none";
}

std::size_t control_count(const Surface& surface)
{
    std::size_t count = 0;
    for (const auto& page : surface.pages) count += page.controls.size();
    return count;
}

bool valid(const Surface& surface)
{
    if (surface.id.empty() || surface.name.empty() || surface.protocol_min < 1 ||
        surface.protocol_max < surface.protocol_min)
        return false;
    if (surface.connection != Connection::UsbHid &&
        surface.connection != Connection::Ethernet)
        return false;

    auto tags = surface.tags;
    std::sort(tags.begin(), tags.end());
    if (std::adjacent_find(tags.begin(), tags.end()) != tags.end()) return false;
    for (const auto& tag : tags)
        if (tag.empty()) return false;

    std::vector<std::string> page_ids;
    for (const auto& page : surface.pages) {
        if (page.id.empty() || page.name.empty() ||
            std::find(page_ids.begin(), page_ids.end(), page.id) != page_ids.end())
            return false;
        page_ids.push_back(page.id);
        std::vector<std::string> control_ids;
        for (const auto& control : page.controls) {
            if (control.id.empty() || control.name.empty() ||
                control_ids.end() != std::find(control_ids.begin(),
                                               control_ids.end(), control.id) ||
                !std::isfinite(control.minimum) || !std::isfinite(control.maximum) ||
                !std::isfinite(control.value) ||
                !std::isfinite(control.feedback.motor_position) ||
                control.minimum > control.maximum ||
                control.value < control.minimum || control.value > control.maximum ||
                control.feedback.motor_position < control.minimum ||
                control.feedback.motor_position > control.maximum)
                return false;
            if (control.type != ControlType::Encoder &&
                control.type != ControlType::Fader &&
                control.type != ControlType::MotorizedFader &&
                control.type != ControlType::Button &&
                control.type != ControlType::Display)
                return false;
            if (control.mapping.function != Function::None &&
                control.mapping.function != Function::Executor &&
                control.mapping.function != Function::ProgrammerAttribute &&
                control.mapping.function != Function::CueGo &&
                control.mapping.function != Function::GrandMaster)
                return false;
            control_ids.push_back(control.id);
        }
    }
    return true;
}

std::optional<Negotiation> negotiate(const Surface& surface,
                                     Connection requested, int peer_min,
                                     int peer_max)
{
    if (!valid(surface) || requested != surface.connection ||
        peer_min < 1 || peer_max < peer_min)
        return std::nullopt;
    const int low = std::max(surface.protocol_min, peer_min);
    const int high = std::min(surface.protocol_max, peer_max);
    if (low > high) return std::nullopt;
    return Negotiation{requested, high};
}

Control make_control(const Preset& preset, std::string id, std::string name,
                     double minimum, double maximum)
{
    if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum > maximum)
        throw std::invalid_argument("invalid control range");
    Control result;
    result.id = std::move(id);
    result.name = std::move(name);
    result.type = preset.type;
    result.minimum = minimum;
    result.maximum = maximum;
    result.value = minimum;
    result.mapping = preset.mapping;
    result.feedback = preset.feedback;
    result.feedback.motor_position =
        std::isfinite(result.feedback.motor_position)
            ? std::clamp(result.feedback.motor_position, minimum, maximum)
            : minimum;
    return result;
}

TemplateResult evaluate(const SurfaceTemplate& surface_template,
                        const Surface& surface)
{
    TemplateResult result;
    for (const auto& [key, expected] : surface_template.criteria) {
        const auto actual = criterion_value(surface_template, surface, key);
        if (!actual)
            result.missing.push_back(key);
        else if (*actual != expected)
            result.failed.push_back(key);
    }
    return result;
}

std::string encode(const Surface& surface)
{
    if (!valid(surface)) throw std::invalid_argument("invalid surface");
    Surface ordered = surface;
    std::sort(ordered.tags.begin(), ordered.tags.end());
    std::sort(ordered.pages.begin(), ordered.pages.end(),
              [](const Page& a, const Page& b) { return a.id < b.id; });
    for (auto& page : ordered.pages)
        std::sort(page.controls.begin(), page.controls.end(),
                  [](const Control& a, const Control& b) {
                      return a.id < b.id;
                  });

    std::string out = "LUMEN-SURFMAP/1\n";
    out += "S|" + escape(ordered.id) + "|" + escape(ordered.name) + "|" +
           escape(ordered.manufacturer) + "|" + escape(ordered.model) + "|" +
           to_string(ordered.connection) + "|" +
           std::to_string(ordered.protocol_min) + "|" +
           std::to_string(ordered.protocol_max) + "\n";
    for (const auto& tag : ordered.tags) out += "T|" + escape(tag) + "\n";
    for (const auto& page : ordered.pages) {
        out += "P|" + escape(page.id) + "|" + escape(page.name) + "\n";
        for (const auto& c : page.controls) {
            out += "C|" + escape(page.id) + "|" + escape(c.id) + "|" +
                   escape(c.name) + "|" + to_string(c.type) + "|" +
                   number(c.minimum) + "|" + number(c.maximum) + "|" +
                   number(c.value) + "|" + to_string(c.mapping.function) + "|" +
                   escape(c.mapping.target) + "|" + escape(c.feedback.led_color) +
                   "|" + escape(c.feedback.display_text) + "|" +
                   number(c.feedback.motor_position) + "\n";
        }
    }
    return out;
}

std::optional<Surface> decode(std::string_view text)
{
    constexpr std::string_view header = "LUMEN-SURFMAP/1\n";
    if (!text.starts_with(header)) return std::nullopt;

    Surface surface;
    bool have_surface = false;
    std::map<std::string, std::size_t, std::less<>> pages;
    std::size_t offset = header.size();
    while (offset < text.size()) {
        const std::size_t end = text.find('\n', offset);
        const std::string_view line = text.substr(
            offset, end == std::string_view::npos ? end : end - offset);
        offset = end == std::string_view::npos ? text.size() : end + 1;
        if (line.empty()) return std::nullopt;
        const auto parts = split(line, '|');
        if (parts.empty()) return std::nullopt;

        if (parts[0] == "S") {
            if (have_surface || parts.size() != 8) return std::nullopt;
            auto f = decode_fields(parts, 1);
            if (!f || f->size() != 7) return std::nullopt;
            const auto connection = parse_connection((*f)[4]);
            const auto low = parse_int((*f)[5]);
            const auto high = parse_int((*f)[6]);
            if (!connection || !low || !high) return std::nullopt;
            surface.id = (*f)[0];
            surface.name = (*f)[1];
            surface.manufacturer = (*f)[2];
            surface.model = (*f)[3];
            surface.connection = *connection;
            surface.protocol_min = *low;
            surface.protocol_max = *high;
            have_surface = true;
        } else if (parts[0] == "T") {
            if (!have_surface || parts.size() != 2) return std::nullopt;
            auto f = decode_fields(parts, 1);
            if (!f || f->size() != 1) return std::nullopt;
            surface.tags.push_back((*f)[0]);
        } else if (parts[0] == "P") {
            if (!have_surface || parts.size() != 3) return std::nullopt;
            auto f = decode_fields(parts, 1);
            if (!f || f->size() != 2 || pages.contains((*f)[0]))
                return std::nullopt;
            pages.emplace((*f)[0], surface.pages.size());
            surface.pages.push_back(Page{(*f)[0], (*f)[1], {}});
        } else if (parts[0] == "C") {
            if (!have_surface || parts.size() != 13) return std::nullopt;
            auto f = decode_fields(parts, 1);
            if (!f || f->size() != 12) return std::nullopt;
            const auto page = pages.find((*f)[0]);
            const auto type = parse_control_type((*f)[3]);
            const auto minimum = parse_double((*f)[4]);
            const auto maximum = parse_double((*f)[5]);
            const auto value = parse_double((*f)[6]);
            const auto function = parse_function((*f)[7]);
            const auto motor = parse_double((*f)[11]);
            if (page == pages.end() || !type || !minimum || !maximum ||
                !value || !function || !motor)
                return std::nullopt;
            Control control;
            control.id = (*f)[1];
            control.name = (*f)[2];
            control.type = *type;
            control.minimum = *minimum;
            control.maximum = *maximum;
            control.value = *value;
            control.mapping = Mapping{*function, (*f)[8]};
            control.feedback =
                Feedback{(*f)[9], (*f)[10], *motor};
            surface.pages[page->second].controls.push_back(std::move(control));
        } else {
            return std::nullopt;
        }
    }
    if (!have_surface || !valid(surface)) return std::nullopt;
    return surface;
}

std::string encode_registry(const std::vector<Surface>& surfaces)
{
    std::vector<Surface> ordered = surfaces;
    std::sort(ordered.begin(), ordered.end(),
              [](const Surface& a, const Surface& b) { return a.id < b.id; });
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        if (!valid(ordered[i]) ||
            (i > 0 && ordered[i - 1].id == ordered[i].id))
            throw std::invalid_argument("invalid registry");
    }
    std::string out = "LUMEN-SURFMAP-REG/1\n";
    for (const auto& surface : ordered) {
        const std::string block = encode(surface);
        out += "R|" + std::to_string(block.size()) + "\n" + block;
    }
    return out;
}

std::optional<std::vector<Surface>> decode_registry(std::string_view text)
{
    constexpr std::string_view header = "LUMEN-SURFMAP-REG/1\n";
    if (!text.starts_with(header)) return std::nullopt;
    std::vector<Surface> result;
    std::size_t offset = header.size();
    while (offset < text.size()) {
        const std::size_t end = text.find('\n', offset);
        if (end == std::string_view::npos) return std::nullopt;
        const auto record = split(text.substr(offset, end - offset), '|');
        if (record.size() != 2 || record[0] != "R") return std::nullopt;
        const auto length = parse_int(record[1]);
        if (!length || *length < 0) return std::nullopt;
        offset = end + 1;
        const auto size = static_cast<std::size_t>(*length);
        if (size > text.size() - offset) return std::nullopt;
        auto surface = decode(text.substr(offset, size));
        if (!surface) return std::nullopt;
        if (std::any_of(result.begin(), result.end(), [&](const Surface& current) {
                return current.id == surface->id;
            }))
            return std::nullopt;
        result.push_back(std::move(*surface));
        offset += size;
    }
    return result;
}

bool Registry::add(Surface surface)
{
    if (!valid(surface) || find(surface.id)) return false;
    surfaces_.push_back(std::move(surface));
    return true;
}

bool Registry::merge(const Surface& surface)
{
    if (!valid(surface)) return false;
    Surface* current = find(surface.id);
    if (!current) {
        surfaces_.push_back(surface);
        return true;
    }

    current->name = surface.name;
    current->manufacturer = surface.manufacturer;
    current->model = surface.model;
    current->connection = surface.connection;
    current->protocol_min = surface.protocol_min;
    current->protocol_max = surface.protocol_max;
    current->tags.insert(current->tags.end(), surface.tags.begin(),
                         surface.tags.end());
    std::sort(current->tags.begin(), current->tags.end());
    current->tags.erase(std::unique(current->tags.begin(), current->tags.end()),
                        current->tags.end());
    for (const auto& page : surface.pages) {
        const auto found = std::find_if(
            current->pages.begin(), current->pages.end(),
            [&](const Page& existing) { return existing.id == page.id; });
        if (found == current->pages.end())
            current->pages.push_back(page);
        else
            merge_page(*found, page);
    }
    return true;
}

bool Registry::erase(std::string_view id)
{
    const std::string key(id);
    const auto old_size = surfaces_.size();
    std::erase_if(surfaces_,
                  [&](const Surface& surface) { return surface.id == key; });
    return surfaces_.size() != old_size;
}

Surface* Registry::find(std::string_view id)
{
    const auto found = std::find_if(surfaces_.begin(), surfaces_.end(),
                                    [&](const Surface& s) { return s.id == id; });
    return found == surfaces_.end() ? nullptr : &*found;
}

const Surface* Registry::find(std::string_view id) const
{
    const auto found = std::find_if(surfaces_.begin(), surfaces_.end(),
                                    [&](const Surface& s) { return s.id == id; });
    return found == surfaces_.end() ? nullptr : &*found;
}

std::vector<Surface> Registry::search(SearchFilter filter, SortKey sort_key,
                                      bool ascending) const
{
    std::vector<Surface> result;
    for (const auto& surface : surfaces_) {
        if (filter.connection && surface.connection != *filter.connection)
            continue;
        if (filter.control_type &&
            !has_control_type(surface, *filter.control_type))
            continue;
        if (!matches_text(surface, filter.text)) continue;
        result.push_back(surface);
    }
    std::sort(result.begin(), result.end(), [&](const Surface& a, const Surface& b) {
        const std::string left = sort_value(a, sort_key);
        const std::string right = sort_value(b, sort_key);
        if (left == right) return a.id < b.id;
        return ascending ? left < right : left > right;
    });
    return result;
}

std::string Registry::export_text() const
{
    return encode_registry(surfaces_);
}

bool Registry::import_text(std::string_view text)
{
    auto imported = decode_registry(text);
    if (!imported) return false;
    for (const auto& surface : *imported)
        if (!merge(surface)) return false;
    return true;
}

} // namespace lumen::surfmap
