#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::ledinter {

enum class ScanOrder : std::uint8_t {
    RowMajor,
    SerpentineRows,
    ColumnMajor,
    SerpentineColumns
};

struct Panel {
    std::string id;
    std::string name;
    std::uint32_t columns = 1;
    std::uint32_t rows = 1;
    std::int32_t originX = 0;
    std::int32_t originY = 0;
    std::uint32_t firstPixel = 0;
    ScanOrder scanOrder = ScanOrder::RowMajor;
    bool enabled = true;

    bool operator==(const Panel&) const = default;
};

struct PanelFilter {
    std::string query;
    std::optional<bool> enabled;
    bool selectedOnly = false;
};

struct AccessibleItem {
    std::string id;
    std::string label;
    bool selected = false;
    bool enabled = false;
    bool focusable = false;
};

struct AccessibilitySnapshot {
    std::vector<AccessibleItem> items;
    std::optional<std::string> focusedId;
    std::string announcement;
};

class Registry {
public:
    bool upsert(Panel panel);
    bool remove(std::string_view id);
    bool removeSelected();

    const Panel* get(std::string_view id) const;
    std::vector<Panel> panels() const;
    std::vector<std::string> selectedIds() const;

    bool select(std::string_view id, bool selected = true);
    bool selectMany(const std::vector<std::string>& ids, bool selected = true);
    void clearSelection();

    bool translateSelected(std::int32_t dx, std::int32_t dy);
    bool setSelectedEnabled(bool enabled);
    bool setSelectedScanOrder(ScanOrder order);

    std::vector<std::string> search(const PanelFilter& filter = {}) const;
    std::optional<std::uint32_t> pixelIndex(
        std::string_view id, std::uint32_t column, std::uint32_t row) const;

    bool setFocus(std::string_view id);
    void clearFocus();
    std::optional<std::string> accessibleLabel(std::string_view id) const;
    AccessibilitySnapshot accessibilitySnapshot() const;
    const std::string& lastAnnouncement() const;

    std::string encodeProfile() const;
    static bool decodeProfile(
        std::string_view encoded, Registry& output, std::string* error = nullptr);

private:
    std::map<std::string, Panel, std::less<>> panels_;
    std::set<std::string, std::less<>> selected_;
    std::optional<std::string> focusedId_;
    std::string lastAnnouncement_;
};

} // namespace lumen::ledinter
