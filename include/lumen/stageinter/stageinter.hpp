#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::stageinter {

struct Interaction {
    std::string id;
    std::string label;
    std::string accessibleName;
    std::string shortcut;
    bool supportsMultiSelect{false};
};

class InteractionRegistry {
public:
    bool registerInteraction(Interaction interaction);
    const Interaction* find(std::string_view id) const;
    std::vector<Interaction> entries() const;

private:
    std::map<std::string, Interaction, std::less<>> interactions_;
};

struct StageObject {
    std::string id;
    std::string name;
    std::string type;
    int x{0};
    int y{0};
    bool visible{true};
    bool locked{false};
    std::vector<std::string> tags;
};

enum class SelectionMode {
    Replace,
    Add,
    Toggle,
    Remove
};

enum class BatchKind {
    SetVisible,
    SetLocked,
    MoveBy,
    RenamePrefix,
    Delete
};

struct BatchOperation {
    BatchKind kind{BatchKind::SetVisible};
    bool flag{false};
    int dx{0};
    int dy{0};
    std::string text;
};

struct OperationResult {
    bool ok{false};
    std::size_t affected{0};
    std::string error;
};

struct SearchFilter {
    std::string text;
    std::string type;
    std::string tag;
    std::optional<bool> visible;
    std::optional<bool> locked;
};

struct AccessibilityHooks {
    std::function<void(const std::string&)> announce;
    std::function<void(const std::string&)> focus;
};

class StageModel {
public:
    bool addObject(StageObject object);
    bool hasObject(std::string_view id) const;
    const StageObject* object(std::string_view id) const;
    std::vector<StageObject> objects() const;
    std::vector<std::string> selectedIds() const;

    OperationResult select(const std::vector<std::string>& ids,
                           SelectionMode mode);
    OperationResult applyBatch(const std::vector<std::string>& ids,
                               const BatchOperation& operation);
    OperationResult applyInteraction(const InteractionRegistry& registry,
                                     std::string_view interactionId,
                                     const std::vector<std::string>& ids,
                                     const BatchOperation& operation);

    std::vector<std::string> search(const SearchFilter& filter) const;
    void setAccessibilityHooks(AccessibilityHooks hooks);

private:
    std::map<std::string, StageObject, std::less<>> objects_;
    std::set<std::string> selection_;
    AccessibilityHooks accessibility_;
};

std::string encodeProfile(const StageModel& model);

struct DecodeResult {
    std::optional<StageModel> model;
    std::string error;

    explicit operator bool() const {
        return model.has_value();
    }
};

DecodeResult decodeProfile(std::string_view encoded);

} // namespace lumen::stageinter
