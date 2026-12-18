#include "lumen/winstall/winstall.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace lumen::winstall {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool valid_text(std::string_view text, bool allow_empty = false) {
    if (!allow_empty && text.empty()) {
        return false;
    }
    for (const char value : text) {
        const auto byte = static_cast<unsigned char>(value);
        if (byte < 0x20 || byte == 0x7f) {
            return false;
        }
    }
    return true;
}

bool safe_relative_path(std::string_view path) {
    if (!valid_text(path) || path.front() == '/' || path.front() == '\\' ||
        path.find('\\') != std::string_view::npos) {
        return false;
    }

    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const auto segment = path.substr(
            start, end == std::string_view::npos ? path.size() - start
                                                 : end - start);
        if (segment.empty() || segment == "." || segment == ".." ||
            segment.find_first_of(":<>\"|?*") != std::string_view::npos) {
            return false;
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return true;
}

std::string folded(std::string_view text) {
    std::string result(text);
    for (char& value : result) {
        if (value >= 'A' && value <= 'Z') {
            value = static_cast<char>(value - 'A' + 'a');
        }
    }
    return result;
}

bool valid_component_reference(
    std::string_view id, const std::map<std::string, bool>& components) {
    return components.find(folded(id)) != components.end();
}

bool is_selected(std::string_view id,
                 const std::map<std::string, bool>& components) {
    const auto found = components.find(folded(id));
    return found != components.end() && found->second;
}

bool is_unreserved(unsigned char value) {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') || value == '-' || value == '_' ||
           value == '.' || value == '~';
}

char hex_digit(unsigned char value) {
    constexpr char digits[] = "0123456789ABCDEF";
    return digits[value & 0x0f];
}

std::string encode_field(std::string_view value) {
    std::string result;
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (is_unreserved(byte)) {
            result.push_back(character);
        } else {
            result.push_back('%');
            result.push_back(hex_digit(static_cast<unsigned char>(byte >> 4)));
            result.push_back(hex_digit(byte));
        }
    }
    return result;
}

int from_hex(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

bool decode_field(std::string_view encoded, std::string& decoded) {
    std::string result;
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        const char value = encoded[index];
        if (value == '%') {
            if (index + 2 >= encoded.size()) {
                return false;
            }
            const int high = from_hex(encoded[index + 1]);
            const int low = from_hex(encoded[index + 2]);
            if (high < 0 || low < 0) {
                return false;
            }
            result.push_back(static_cast<char>((high << 4) | low));
            index += 2;
        } else {
            if (!is_unreserved(static_cast<unsigned char>(value))) {
                return false;
            }
            result.push_back(value);
        }
    }
    decoded = std::move(result);
    return true;
}

std::vector<std::string_view> split(std::string_view value, char delimiter) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const auto end = value.find(delimiter, start);
        if (end == std::string_view::npos) {
            parts.push_back(value.substr(start));
            break;
        }
        parts.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

bool parse_flag(std::string_view value, bool& out) {
    if (value == "0") {
        out = false;
        return true;
    }
    if (value == "1") {
        out = true;
        return true;
    }
    return false;
}

std::vector<FileEntry> sorted_files(const Manifest& manifest,
                                    bool selected_only) {
    std::map<std::string, bool> components;
    for (const auto& component : manifest.components) {
        components.emplace(folded(component.id), component.selected);
    }

    std::vector<FileEntry> result;
    for (const auto& file : manifest.files) {
        if (!selected_only || is_selected(file.component, components)) {
            result.push_back(file);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left,
                                               const auto& right) {
        return std::make_tuple(folded(left.destination), left.destination,
                        left.source, left.component) <
               std::make_tuple(folded(right.destination), right.destination,
                        right.source, right.component);
    });
    return result;
}

std::vector<Shortcut> sorted_shortcuts(const Manifest& manifest,
                                       bool selected_only) {
    std::map<std::string, bool> components;
    for (const auto& component : manifest.components) {
        components.emplace(folded(component.id), component.selected);
    }

    std::vector<Shortcut> result;
    for (const auto& shortcut : manifest.shortcuts) {
        if (!selected_only || is_selected(shortcut.component, components)) {
            result.push_back(shortcut);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left,
                                               const auto& right) {
        return std::make_tuple(folded(left.name), left.name, left.target) <
               std::make_tuple(folded(right.name), right.name, right.target);
    });
    return result;
}

std::string join_path(std::string_view root, std::string_view relative) {
    std::string result(root);
    if (!result.empty() && result.back() != '/' && result.back() != '\\') {
        result.push_back('/');
    }
    result.append(relative);
    return result;
}

std::size_t path_depth(std::string_view path) {
    return static_cast<std::size_t>(
        std::count(path.begin(), path.end(), '/'));
}

void append_install_work(const Manifest& manifest, Plan& plan) {
    const auto files = sorted_files(manifest, true);
    const auto shortcuts = sorted_shortcuts(manifest, true);

    plan.steps.push_back(
        {PlanAction::create_directory, manifest.install_directory,
         "Install root"});

    std::set<std::string> unique_directories;
    for (const auto& file : files) {
        std::size_t slash = file.destination.find('/');
        while (slash != std::string::npos) {
            unique_directories.insert(file.destination.substr(0, slash));
            slash = file.destination.find('/', slash + 1);
        }
    }

    std::vector<std::string> directories(unique_directories.begin(),
                                          unique_directories.end());
    std::sort(directories.begin(), directories.end(),
              [](const auto& left, const auto& right) {
                  if (path_depth(left) != path_depth(right)) {
                      return path_depth(left) < path_depth(right);
                  }
                  return left < right;
              });
    for (const auto& directory : directories) {
        plan.steps.push_back(
            {PlanAction::create_directory,
             join_path(manifest.install_directory, directory),
             "Install subdirectory"});
    }

    for (const auto& file : files) {
        const std::string detail =
            "source=" + file.source + "; component=" + file.component +
            "; required=" + (file.required ? "true" : "false");
        plan.steps.push_back(
            {PlanAction::copy_file,
             join_path(manifest.install_directory, file.destination), detail});
    }

    for (const auto& shortcut : shortcuts) {
        const std::string detail =
            "target=" + join_path(manifest.install_directory, shortcut.target) +
            "; arguments=" + shortcut.arguments +
            "; working_directory=" +
            (shortcut.working_directory.empty()
                 ? std::string{}
                 : join_path(manifest.install_directory,
                             shortcut.working_directory));
        plan.steps.push_back(
            {PlanAction::create_shortcut, shortcut.name, detail});
    }
}

Plan invalid_plan(std::string error) {
    Plan plan;
    plan.error = std::move(error);
    return plan;
}

}  // namespace

bool validate_manifest(const Manifest& manifest, std::string* error) {
    if (!valid_text(manifest.product_id) ||
        !valid_text(manifest.product_name) || !valid_text(manifest.version) ||
        !valid_text(manifest.install_directory)) {
        return fail(error, "Product fields and install directory are required.");
    }

    std::map<std::string, bool> components;
    for (const auto& component : manifest.components) {
        if (!valid_text(component.id) || !valid_text(component.name)) {
            return fail(error, "Each component needs an id and name.");
        }
        if (!components.emplace(folded(component.id), component.selected).second) {
            return fail(error, "Component ids must be unique.");
        }
    }

    std::set<std::string> destinations;
    for (const auto& file : manifest.files) {
        if (!valid_text(file.source) || !safe_relative_path(file.destination)) {
            return fail(error, "File source and safe relative destination are required.");
        }
        if (!valid_component_reference(file.component, components)) {
            return fail(error, "Each file must refer to a declared component.");
        }
        if (!destinations.insert(folded(file.destination)).second) {
            return fail(error, "File destinations must be unique.");
        }
    }

    std::set<std::string> shortcut_names;
    for (const auto& shortcut : manifest.shortcuts) {
        if (!valid_text(shortcut.name) ||
            !safe_relative_path(shortcut.target) ||
            !valid_text(shortcut.arguments, true) ||
            !valid_text(shortcut.working_directory, true)) {
            return fail(error, "Shortcut fields are invalid.");
        }
        if (!valid_component_reference(shortcut.component, components)) {
            return fail(error, "Each shortcut must refer to a declared component.");
        }
        if (!shortcut_names.insert(folded(shortcut.name)).second) {
            return fail(error, "Shortcut names must be unique.");
        }
        if (destinations.find(folded(shortcut.target)) == destinations.end()) {
            return fail(error, "Each shortcut target must be a declared file.");
        }
        if (!shortcut.working_directory.empty() &&
            !safe_relative_path(shortcut.working_directory)) {
            return fail(error, "Shortcut working directory must be relative.");
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string encode_manifest(const Manifest& manifest) {
    std::string error;
    if (!validate_manifest(manifest, &error)) {
        throw std::invalid_argument(error);
    }

    std::string output = "LUMEN-WINSTALL\t1\n";
    output += "P\t" + encode_field(manifest.product_id) + "\t" +
              encode_field(manifest.product_name) + "\t" +
              encode_field(manifest.version) + "\t" +
              encode_field(manifest.install_directory) + "\n";

    std::vector<std::string> records;
    for (const auto& component : manifest.components) {
        records.push_back("C\t" + encode_field(component.id) + "\t" +
                          encode_field(component.name) + "\t" +
                          (component.selected ? "1" : "0"));
    }
    for (const auto& file : manifest.files) {
        records.push_back("F\t" + encode_field(file.source) + "\t" +
                          encode_field(file.destination) + "\t" +
                          encode_field(file.component) + "\t" +
                          (file.required ? "1" : "0"));
    }
    for (const auto& shortcut : manifest.shortcuts) {
        records.push_back("S\t" + encode_field(shortcut.name) + "\t" +
                          encode_field(shortcut.target) + "\t" +
                          encode_field(shortcut.arguments) + "\t" +
                          encode_field(shortcut.working_directory) + "\t" +
                          encode_field(shortcut.component));
    }
    std::sort(records.begin(), records.end());
    for (const auto& record : records) {
        output += record;
        output.push_back('\n');
    }
    return output;
}

bool decode_manifest(std::string_view text, Manifest& out, std::string* error) {
    if (text.empty()) {
        return fail(error, "Manifest text is empty.");
    }

    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto end = text.find('\n', start);
        const auto line = text.substr(
            start, end == std::string_view::npos ? text.size() - start
                                                 : end - start);
        if (line.empty() || line.find('\r') != std::string_view::npos) {
            return fail(error, "Manifest contains an empty or invalid line.");
        }
        lines.push_back(line);
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }

    const auto header = split(lines.front(), '\t');
    if (header.size() != 2 || header[0] != "LUMEN-WINSTALL" ||
        header[1] != "1") {
        return fail(error, "Unsupported manifest header or version.");
    }

    Manifest parsed;
    bool found_product = false;
    for (std::size_t line_index = 1; line_index < lines.size(); ++line_index) {
        const auto fields = split(lines[line_index], '\t');
        if (fields.empty()) {
            return fail(error, "Manifest record is empty.");
        }

        if (fields[0] == "P") {
            if (found_product || fields.size() != 5) {
                return fail(error, "Invalid or duplicate product record.");
            }
            if (!decode_field(fields[1], parsed.product_id) ||
                !decode_field(fields[2], parsed.product_name) ||
                !decode_field(fields[3], parsed.version) ||
                !decode_field(fields[4], parsed.install_directory)) {
                return fail(error, "Invalid product field encoding.");
            }
            found_product = true;
        } else if (fields[0] == "C") {
            if (fields.size() != 4) {
                return fail(error, "Invalid component record.");
            }
            Component component;
            if (!decode_field(fields[1], component.id) ||
                !decode_field(fields[2], component.name) ||
                !parse_flag(fields[3], component.selected)) {
                return fail(error, "Invalid component field encoding.");
            }
            parsed.components.push_back(std::move(component));
        } else if (fields[0] == "F") {
            if (fields.size() != 5) {
                return fail(error, "Invalid file record.");
            }
            FileEntry file;
            if (!decode_field(fields[1], file.source) ||
                !decode_field(fields[2], file.destination) ||
                !decode_field(fields[3], file.component) ||
                !parse_flag(fields[4], file.required)) {
                return fail(error, "Invalid file field encoding.");
            }
            parsed.files.push_back(std::move(file));
        } else if (fields[0] == "S") {
            if (fields.size() != 6) {
                return fail(error, "Invalid shortcut record.");
            }
            Shortcut shortcut;
            if (!decode_field(fields[1], shortcut.name) ||
                !decode_field(fields[2], shortcut.target) ||
                !decode_field(fields[3], shortcut.arguments) ||
                !decode_field(fields[4], shortcut.working_directory) ||
                !decode_field(fields[5], shortcut.component)) {
                return fail(error, "Invalid shortcut field encoding.");
            }
            parsed.shortcuts.push_back(std::move(shortcut));
        } else {
            return fail(error, "Unknown manifest record.");
        }
    }

    if (!found_product) {
        return fail(error, "Manifest is missing its product record.");
    }
    if (!validate_manifest(parsed, error)) {
        return false;
    }
    out = std::move(parsed);
    return true;
}

std::string_view plan_action_name(PlanAction action) {
    switch (action) {
        case PlanAction::create_directory:
            return "create_directory";
        case PlanAction::copy_file:
            return "copy_file";
        case PlanAction::create_shortcut:
            return "create_shortcut";
        case PlanAction::register_installation:
            return "register_installation";
        case PlanAction::remove_file:
            return "remove_file";
        case PlanAction::remove_shortcut:
            return "remove_shortcut";
        case PlanAction::remove_registration:
            return "remove_registration";
    }
    return "unknown";
}

Plan make_install_plan(const Manifest& manifest) {
    std::string error;
    if (!validate_manifest(manifest, &error)) {
        return invalid_plan(std::move(error));
    }

    Plan plan;
    plan.valid = true;
    append_install_work(manifest, plan);
    plan.steps.push_back(
        {PlanAction::register_installation, manifest.product_id,
         "product=" + manifest.product_name + "; version=" + manifest.version});
    return plan;
}

Plan make_upgrade_plan(const Manifest& installed, const Manifest& desired) {
    std::string error;
    if (!validate_manifest(installed, &error)) {
        return invalid_plan("Installed manifest: " + error);
    }
    if (!validate_manifest(desired, &error)) {
        return invalid_plan("Desired manifest: " + error);
    }
    if (folded(installed.product_id) != folded(desired.product_id)) {
        return invalid_plan("Upgrade manifests must identify the same product.");
    }

    Plan plan;
    plan.valid = true;
    append_install_work(desired, plan);

    std::set<std::string> desired_files;
    for (const auto& file : sorted_files(desired, true)) {
        desired_files.insert(
            folded(join_path(desired.install_directory, file.destination)));
    }
    std::set<std::string> desired_shortcuts;
    for (const auto& shortcut : sorted_shortcuts(desired, true)) {
        desired_shortcuts.insert(folded(shortcut.name));
    }

    for (const auto& shortcut : sorted_shortcuts(installed, true)) {
        if (desired_shortcuts.find(folded(shortcut.name)) ==
            desired_shortcuts.end()) {
            plan.steps.push_back({PlanAction::remove_shortcut, shortcut.name,
                                  "Obsolete from upgrade"});
        }
    }
    for (const auto& file : sorted_files(installed, true)) {
        const auto path =
            folded(join_path(installed.install_directory, file.destination));
        if (desired_files.find(path) == desired_files.end()) {
            plan.steps.push_back(
                {PlanAction::remove_file,
                 join_path(installed.install_directory, file.destination),
                 "Obsolete from upgrade"});
        }
    }

    plan.steps.push_back(
        {PlanAction::register_installation, desired.product_id,
         "product=" + desired.product_name + "; version=" + desired.version});
    return plan;
}

Plan make_uninstall_plan(const Manifest& installed) {
    std::string error;
    if (!validate_manifest(installed, &error)) {
        return invalid_plan(std::move(error));
    }

    Plan plan;
    plan.valid = true;
    for (const auto& shortcut : sorted_shortcuts(installed, true)) {
        plan.steps.push_back(
            {PlanAction::remove_shortcut, shortcut.name, "Uninstall"});
    }
    for (const auto& file : sorted_files(installed, true)) {
        plan.steps.push_back(
            {PlanAction::remove_file,
             join_path(installed.install_directory, file.destination),
             "Uninstall"});
    }
    plan.steps.push_back({PlanAction::remove_registration,
                          installed.product_id, "Uninstall"});
    return plan;
}

SigningChecklist make_signing_checklist() {
    SigningChecklist checklist;
    checklist.model_only = true;
    checklist.real_signing_performed = false;
    checklist.tasks = {{
        {SigningTaskId::confirm_certificate_identity,
         SigningTaskStatus::pending, "Confirm certificate identity"},
        {SigningTaskId::record_artifact_digest, SigningTaskStatus::pending,
         "Record artifact digest"},
        {SigningTaskId::apply_signature_externally, SigningTaskStatus::pending,
         "Apply signature with an external signing tool"},
        {SigningTaskId::verify_signature_externally, SigningTaskStatus::pending,
         "Verify signature with an external tool"},
        {SigningTaskId::review_timestamp_policy, SigningTaskStatus::pending,
         "Review timestamp policy"}
    }};
    return checklist;
}

}  // namespace lumen::winstall
