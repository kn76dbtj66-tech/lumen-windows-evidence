#include "lumen/stageinter/stageinter.hpp"

#include <charconv>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::stageinter {
namespace {

std::string lowercaseAscii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte >= 'A' && byte <= 'Z') {
            result.push_back(static_cast<char>(byte - 'A' + 'a'));
        } else {
            result.push_back(character);
        }
    }
    return result;
}

bool containsInsensitive(std::string_view value, std::string_view query) {
    return lowercaseAscii(value).find(lowercaseAscii(query)) != std::string::npos;
}

bool validBatchKind(BatchKind kind) {
    switch (kind) {
    case BatchKind::SetVisible:
    case BatchKind::SetLocked:
    case BatchKind::MoveBy:
    case BatchKind::RenamePrefix:
    case BatchKind::Delete:
        return true;
    }
    return false;
}

OperationResult failure(std::string error) {
    return {false, 0, std::move(error)};
}

OperationResult success(std::size_t affected) {
    return {true, affected, {}};
}

void appendField(std::string& output, std::string_view value) {
    output.push_back('\t');
    for (const char character : value) {
        switch (character) {
        case '\\':
            output += "\\\\";
            break;
        case '\t':
            output += "\\t";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        default:
            output.push_back(character);
            break;
        }
    }
}

std::vector<std::string_view> splitFields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t delimiter = line.find('\t', start);
        if (delimiter == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, delimiter - start));
        start = delimiter + 1;
    }
    return fields;
}

std::optional<std::string> unescape(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '\\') {
            result.push_back(value[index]);
            continue;
        }
        if (++index >= value.size()) {
            return std::nullopt;
        }
        switch (value[index]) {
        case '\\':
            result.push_back('\\');
            break;
        case 't':
            result.push_back('\t');
            break;
        case 'n':
            result.push_back('\n');
            break;
        case 'r':
            result.push_back('\r');
            break;
        default:
            return std::nullopt;
        }
    }
    return result;
}

template <typename Integer>
bool parseInteger(std::string_view value, Integer& result) {
    if (value.empty()) {
        return false;
    }
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, result);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parseBoolean(std::string_view value, bool& result) {
    if (value == "0") {
        result = false;
        return true;
    }
    if (value == "1") {
        result = true;
        return true;
    }
    return false;
}

DecodeResult decodeFailure(std::string error) {
    return {std::nullopt, std::move(error)};
}

} // namespace

bool InteractionRegistry::registerInteraction(Interaction interaction) {
    if (interaction.id.empty() || interaction.label.empty() ||
        interaction.accessibleName.empty() || interactions_.contains(interaction.id)) {
        return false;
    }
    const std::string id = interaction.id;
    interactions_.emplace(id, std::move(interaction));
    return true;
}

const Interaction* InteractionRegistry::find(std::string_view id) const {
    const auto found = interactions_.find(id);
    return found == interactions_.end() ? nullptr : &found->second;
}

std::vector<Interaction> InteractionRegistry::entries() const {
    std::vector<Interaction> result;
    result.reserve(interactions_.size());
    for (const auto& [id, interaction] : interactions_) {
        (void)id;
        result.push_back(interaction);
    }
    return result;
}

bool StageModel::addObject(StageObject objectValue) {
    if (objectValue.id.empty() || objects_.contains(objectValue.id)) {
        return false;
    }
    const std::string id = objectValue.id;
    objects_.emplace(id, std::move(objectValue));
    return true;
}

bool StageModel::hasObject(std::string_view id) const {
    return objects_.contains(id);
}

const StageObject* StageModel::object(std::string_view id) const {
    const auto found = objects_.find(id);
    return found == objects_.end() ? nullptr : &found->second;
}

std::vector<StageObject> StageModel::objects() const {
    std::vector<StageObject> result;
    result.reserve(objects_.size());
    for (const auto& [id, objectValue] : objects_) {
        (void)id;
        result.push_back(objectValue);
    }
    return result;
}

std::vector<std::string> StageModel::selectedIds() const {
    return {selection_.begin(), selection_.end()};
}

OperationResult StageModel::select(const std::vector<std::string>& ids,
                                   SelectionMode mode) {
    std::set<std::string> uniqueIds;
    for (const auto& id : ids) {
        if (!objects_.contains(id)) {
            return failure("selection contains an unknown object");
        }
        uniqueIds.insert(id);
    }

    switch (mode) {
    case SelectionMode::Replace:
        selection_ = uniqueIds;
        break;
    case SelectionMode::Add:
        selection_.insert(uniqueIds.begin(), uniqueIds.end());
        break;
    case SelectionMode::Toggle:
        for (const auto& id : uniqueIds) {
            if (!selection_.erase(id)) {
                selection_.insert(id);
            }
        }
        break;
    case SelectionMode::Remove:
        for (const auto& id : uniqueIds) {
            selection_.erase(id);
        }
        break;
    default:
        return failure("unsupported selection mode");
    }

    const std::string count = std::to_string(selection_.size());
    if (accessibility_.announce) {
        accessibility_.announce(count + " stage objects selected.");
    }
    if (accessibility_.focus) {
        accessibility_.focus(selection_.empty() ? std::string{} : *selection_.begin());
    }
    return success(uniqueIds.size());
}

OperationResult StageModel::applyBatch(const std::vector<std::string>& ids,
                                       const BatchOperation& operation) {
    if (!validBatchKind(operation.kind)) {
        return failure("unsupported batch operation");
    }

    std::set<std::string> uniqueIds;
    for (const auto& id : ids) {
        if (!objects_.contains(id)) {
            return failure("batch contains an unknown object");
        }
        uniqueIds.insert(id);
    }
    if (uniqueIds.empty()) {
        return failure("batch has no targets");
    }

    const bool requiresUnlocked = operation.kind != BatchKind::SetLocked;
    for (const auto& id : uniqueIds) {
        const StageObject& target = objects_.at(id);
        if (requiresUnlocked && target.locked) {
            return failure("batch contains a locked object");
        }
        if (operation.kind == BatchKind::MoveBy) {
            const long long nextX = static_cast<long long>(target.x) + operation.dx;
            const long long nextY = static_cast<long long>(target.y) + operation.dy;
            if (nextX < std::numeric_limits<int>::min() ||
                nextX > std::numeric_limits<int>::max() ||
                nextY < std::numeric_limits<int>::min() ||
                nextY > std::numeric_limits<int>::max()) {
                return failure("move exceeds stage coordinate range");
            }
        }
    }

    for (const auto& id : uniqueIds) {
        StageObject& target = objects_.at(id);
        switch (operation.kind) {
        case BatchKind::SetVisible:
            target.visible = operation.flag;
            break;
        case BatchKind::SetLocked:
            target.locked = operation.flag;
            break;
        case BatchKind::MoveBy:
            target.x += operation.dx;
            target.y += operation.dy;
            break;
        case BatchKind::RenamePrefix:
            target.name = operation.text + target.name;
            break;
        case BatchKind::Delete:
            objects_.erase(id);
            selection_.erase(id);
            break;
        }
    }

    if (accessibility_.announce) {
        const std::string verb = operation.kind == BatchKind::Delete ? "Deleted " : "Updated ";
        accessibility_.announce(verb + std::to_string(uniqueIds.size()) +
                                " stage objects.");
    }
    if (operation.kind == BatchKind::Delete && accessibility_.focus) {
        accessibility_.focus(selection_.empty() ? std::string{} : *selection_.begin());
    }
    return success(uniqueIds.size());
}

OperationResult StageModel::applyInteraction(
    const InteractionRegistry& registry,
    std::string_view interactionId,
    const std::vector<std::string>& ids,
    const BatchOperation& operation) {
    const Interaction* interaction = registry.find(interactionId);
    if (interaction == nullptr) {
        return failure("interaction is not registered");
    }

    std::set<std::string> uniqueIds(ids.begin(), ids.end());
    if (uniqueIds.size() > 1 && !interaction->supportsMultiSelect) {
        return failure("interaction does not support multiple objects");
    }
    return applyBatch(ids, operation);
}

std::vector<std::string> StageModel::search(const SearchFilter& filter) const {
    std::vector<std::string> result;
    for (const auto& [id, objectValue] : objects_) {
        if (!filter.type.empty() && objectValue.type != filter.type) {
            continue;
        }
        if (filter.visible && objectValue.visible != *filter.visible) {
            continue;
        }
        if (filter.locked && objectValue.locked != *filter.locked) {
            continue;
        }
        if (!filter.tag.empty()) {
            bool tagMatches = false;
            for (const auto& tag : objectValue.tags) {
                if (containsInsensitive(tag, filter.tag)) {
                    tagMatches = true;
                    break;
                }
            }
            if (!tagMatches) {
                continue;
            }
        }
        if (!filter.text.empty()) {
            bool textMatches = containsInsensitive(id, filter.text) ||
                               containsInsensitive(objectValue.name, filter.text) ||
                               containsInsensitive(objectValue.type, filter.text);
            for (const auto& tag : objectValue.tags) {
                textMatches = textMatches || containsInsensitive(tag, filter.text);
            }
            if (!textMatches) {
                continue;
            }
        }
        result.push_back(id);
    }
    return result;
}

void StageModel::setAccessibilityHooks(AccessibilityHooks hooks) {
    accessibility_ = std::move(hooks);
}

std::string encodeProfile(const StageModel& model) {
    std::string output = "LUMEN_STAGE_PROFILE\t1\n";
    for (const StageObject& objectValue : model.objects()) {
        output += "O";
        appendField(output, objectValue.id);
        appendField(output, objectValue.name);
        appendField(output, objectValue.type);
        appendField(output, std::to_string(objectValue.x));
        appendField(output, std::to_string(objectValue.y));
        appendField(output, objectValue.visible ? "1" : "0");
        appendField(output, objectValue.locked ? "1" : "0");
        appendField(output, std::to_string(objectValue.tags.size()));
        for (const auto& tag : objectValue.tags) {
            appendField(output, tag);
        }
        output.push_back('\n');
    }
    for (const auto& id : model.selectedIds()) {
        output += "S";
        appendField(output, id);
        output.push_back('\n');
    }
    return output;
}

DecodeResult decodeProfile(std::string_view encoded) {
    constexpr std::string_view header = "LUMEN_STAGE_PROFILE\t1";
    const std::size_t headerEnd = encoded.find('\n');
    const std::string_view firstLine =
        headerEnd == std::string_view::npos ? encoded : encoded.substr(0, headerEnd);
    if (firstLine != header) {
        return decodeFailure("invalid profile header");
    }

    StageModel model;
    std::vector<std::string> selected;
    std::set<std::string> uniqueSelected;
    if (headerEnd == std::string_view::npos) {
        return {std::move(model), {}};
    }

    std::size_t position = headerEnd + 1;
    while (position < encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        const std::size_t lineEnd =
            newline == std::string_view::npos ? encoded.size() : newline;
        const std::string_view line = encoded.substr(position, lineEnd - position);
        position = newline == std::string_view::npos ? encoded.size() : newline + 1;

        if (line.empty()) {
            return decodeFailure("empty profile record");
        }
        const auto fields = splitFields(line);
        if (fields.empty()) {
            return decodeFailure("invalid profile record");
        }

        if (fields[0] == "O") {
            if (fields.size() < 9) {
                return decodeFailure("incomplete object record");
            }
            auto id = unescape(fields[1]);
            auto name = unescape(fields[2]);
            auto type = unescape(fields[3]);
            int x = 0;
            int y = 0;
            bool visible = false;
            bool locked = false;
            std::size_t tagCount = 0;
            if (!id || !name || !type ||
                !parseInteger(fields[4], x) || !parseInteger(fields[5], y) ||
                !parseBoolean(fields[6], visible) ||
                !parseBoolean(fields[7], locked) ||
                !parseInteger(fields[8], tagCount) ||
                fields.size() != 9 + tagCount) {
                return decodeFailure("invalid object record");
            }

            StageObject objectValue{std::move(*id), std::move(*name), std::move(*type),
                                    x, y, visible, locked, {}};
            objectValue.tags.reserve(tagCount);
            for (std::size_t index = 0; index < tagCount; ++index) {
                auto tag = unescape(fields[9 + index]);
                if (!tag) {
                    return decodeFailure("invalid escaped tag");
                }
                objectValue.tags.push_back(std::move(*tag));
            }
            if (!model.addObject(std::move(objectValue))) {
                return decodeFailure("duplicate or empty object id");
            }
        } else if (fields[0] == "S") {
            if (fields.size() != 2) {
                return decodeFailure("invalid selection record");
            }
            auto id = unescape(fields[1]);
            if (!id || !uniqueSelected.insert(*id).second) {
                return decodeFailure("invalid or duplicate selection id");
            }
            selected.push_back(std::move(*id));
        } else {
            return decodeFailure("unknown profile record");
        }
    }

    for (const auto& id : selected) {
        if (!model.hasObject(id)) {
            return decodeFailure("selection references an unknown object");
        }
    }
    const OperationResult selectionResult = model.select(selected, SelectionMode::Replace);
    if (!selectionResult.ok) {
        return decodeFailure(selectionResult.error);
    }
    return {std::move(model), {}};
}

} // namespace lumen::stageinter
