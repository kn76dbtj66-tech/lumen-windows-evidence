#include "lumen/drvmat/drvmat.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::drvmat {
namespace {

constexpr std::array<AdapterClass, adapter_class_count()> kAdapters{
    AdapterClass::EnttecOpen,
    AdapterClass::EnttecPro,
    AdapterClass::EnttecProMk2,
    AdapterClass::Ftdi,
    AdapterClass::Udmx,
    AdapterClass::GenericSerial,
    AdapterClass::ArtNet,
    AdapterClass::Sacn,
    AdapterClass::Rdm,
    AdapterClass::VirtualDemo,
};

constexpr std::array<OperatingSystem, operating_system_count()> kOperatingSystems{
    OperatingSystem::Windows,
    OperatingSystem::MacOS,
    OperatingSystem::Linux,
};

constexpr std::string_view kHeader = "LUMEN-DRVMAT\t1";

bool is_known(AdapterClass value) noexcept {
    return std::find(kAdapters.begin(), kAdapters.end(), value) != kAdapters.end();
}

bool is_known(OperatingSystem value) noexcept {
    return std::find(kOperatingSystems.begin(), kOperatingSystems.end(), value) !=
           kOperatingSystems.end();
}

bool is_known(DriverModel value) noexcept {
    return value == DriverModel::BuiltIn || value == DriverModel::Vendor ||
           value == DriverModel::None;
}

DriverModel default_driver_model(
    AdapterClass adapter,
    OperatingSystem operating_system) noexcept {
    switch (adapter) {
    case AdapterClass::ArtNet:
    case AdapterClass::Sacn:
        return DriverModel::BuiltIn;
    case AdapterClass::Rdm:
    case AdapterClass::VirtualDemo:
        return DriverModel::None;
    case AdapterClass::EnttecOpen:
    case AdapterClass::EnttecPro:
    case AdapterClass::EnttecProMk2:
    case AdapterClass::Ftdi:
    case AdapterClass::Udmx:
    case AdapterClass::GenericSerial:
        return operating_system == OperatingSystem::Windows
                   ? DriverModel::Vendor
                   : DriverModel::BuiltIn;
    }
    return DriverModel::None;
}

struct FirmwareGuidance {
    std::string_view key;
    std::string_view it;
    std::string_view en;
};

FirmwareGuidance default_firmware_guidance(AdapterClass adapter) noexcept {
    switch (adapter) {
    case AdapterClass::VirtualDemo:
        return {
            "FW-DEMO-NONE",
            "L'adattatore demo virtuale non usa firmware hardware.",
            "The virtual demo adapter does not use hardware firmware.",
        };
    case AdapterClass::Rdm:
        return {
            "FW-RDM-TRANSPORT",
            "RDM da solo non identifica il trasporto né il firmware. Verifica prima "
            "l'adattatore fisico e il dispositivo esatti.",
            "RDM alone does not identify the transport or firmware. First verify "
            "the exact physical adapter and device.",
        };
    case AdapterClass::ArtNet:
    case AdapterClass::Sacn:
        return {
            "FW-VERIFY-DEVICE",
            "Il protocollo di rete non determina il firmware del nodo. Verifica "
            "modello e revisione prima di applicare aggiornamenti.",
            "The network protocol does not determine node firmware. Verify the "
            "model and revision before applying updates.",
        };
    case AdapterClass::EnttecOpen:
    case AdapterClass::EnttecPro:
    case AdapterClass::EnttecProMk2:
    case AdapterClass::Ftdi:
    case AdapterClass::Udmx:
    case AdapterClass::GenericSerial:
        return {
            "FW-VERIFY-DEVICE",
            "Verifica modello e revisione esatti. Applica firmware solo quando "
            "l'identificazione è certa.",
            "Verify the exact model and revision. Apply firmware only when the "
            "device identification is certain.",
        };
    }
    return {
        "FW-VERIFY-DEVICE",
        "Verifica modello e revisione esatti prima di applicare firmware.",
        "Verify the exact model and revision before applying firmware.",
    };
}

bool entry_less(const MatrixEntry& left, const MatrixEntry& right) noexcept {
    const auto left_adapter = static_cast<unsigned int>(left.adapter);
    const auto right_adapter = static_cast<unsigned int>(right.adapter);
    if (left_adapter != right_adapter) {
        return left_adapter < right_adapter;
    }
    return static_cast<unsigned int>(left.operating_system) <
           static_cast<unsigned int>(right.operating_system);
}

void append_escaped(std::string& output, std::string_view field) {
    constexpr char kHex[] = "0123456789ABCDEF";
    for (const char raw : field) {
        const auto value = static_cast<unsigned char>(raw);
        switch (value) {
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
        case '\0':
            output += "\\0";
            break;
        default:
            if (value < 0x20U || value == 0x7FU) {
                output += "\\x";
                output += kHex[(value >> 4U) & 0x0FU];
                output += kHex[value & 0x0FU];
            } else {
                output += static_cast<char>(value);
            }
            break;
        }
    }
}

int hex_value(char value) noexcept {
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

std::optional<std::vector<std::string>> decode_fields(std::string_view line) {
    std::vector<std::string> fields(1);
    for (std::size_t index = 0; index < line.size(); ++index) {
        const char value = line[index];
        if (value == '\t') {
            fields.emplace_back();
            continue;
        }

        if (value == '\\') {
            if (++index >= line.size()) {
                return std::nullopt;
            }
            const char escaped = line[index];
            switch (escaped) {
            case '\\':
                fields.back() += '\\';
                break;
            case 't':
                fields.back() += '\t';
                break;
            case 'n':
                fields.back() += '\n';
                break;
            case 'r':
                fields.back() += '\r';
                break;
            case '0':
                fields.back() += '\0';
                break;
            case 'x': {
                if (index + 2 >= line.size()) {
                    return std::nullopt;
                }
                const int high = hex_value(line[index + 1]);
                const int low = hex_value(line[index + 2]);
                if (high < 0 || low < 0) {
                    return std::nullopt;
                }
                fields.back() += static_cast<char>((high << 4) | low);
                index += 2;
                break;
            }
            default:
                return std::nullopt;
            }
            continue;
        }

        const auto byte = static_cast<unsigned char>(value);
        if (byte < 0x20U || byte == 0x7FU) {
            return std::nullopt;
        }
        fields.back() += value;
    }
    return fields;
}

std::optional<Matrix> canonicalize(Matrix matrix) {
    if (!audit_coverage(matrix).complete()) {
        return std::nullopt;
    }
    std::sort(matrix.begin(), matrix.end(), entry_less);
    return matrix;
}

} // namespace

std::string_view to_string(AdapterClass value) noexcept {
    switch (value) {
    case AdapterClass::EnttecOpen:
        return "enttec-open";
    case AdapterClass::EnttecPro:
        return "enttec-pro";
    case AdapterClass::EnttecProMk2:
        return "enttec-pro-mk2";
    case AdapterClass::Ftdi:
        return "ftdi";
    case AdapterClass::Udmx:
        return "udmx";
    case AdapterClass::GenericSerial:
        return "generic-serial";
    case AdapterClass::ArtNet:
        return "artnet";
    case AdapterClass::Sacn:
        return "sacn";
    case AdapterClass::Rdm:
        return "rdm";
    case AdapterClass::VirtualDemo:
        return "virtual-demo";
    }
    return {};
}

std::string_view to_string(OperatingSystem value) noexcept {
    switch (value) {
    case OperatingSystem::Windows:
        return "windows";
    case OperatingSystem::MacOS:
        return "macos";
    case OperatingSystem::Linux:
        return "linux";
    }
    return {};
}

std::string_view to_string(DriverModel value) noexcept {
    switch (value) {
    case DriverModel::BuiltIn:
        return "built-in";
    case DriverModel::Vendor:
        return "vendor";
    case DriverModel::None:
        return "none";
    }
    return {};
}

std::optional<AdapterClass> adapter_class_from_string(std::string_view value) noexcept {
    for (const auto adapter : kAdapters) {
        if (to_string(adapter) == value) {
            return adapter;
        }
    }
    return std::nullopt;
}

std::optional<OperatingSystem> operating_system_from_string(
    std::string_view value) noexcept {
    for (const auto operating_system : kOperatingSystems) {
        if (to_string(operating_system) == value) {
            return operating_system;
        }
    }
    return std::nullopt;
}

std::optional<DriverModel> driver_model_from_string(std::string_view value) noexcept {
    constexpr std::array<DriverModel, 3> kModels{
        DriverModel::BuiltIn,
        DriverModel::Vendor,
        DriverModel::None,
    };
    for (const auto model : kModels) {
        if (to_string(model) == value) {
            return model;
        }
    }
    return std::nullopt;
}

Matrix make_default_matrix() {
    Matrix matrix;
    matrix.reserve(adapter_class_count() * operating_system_count());

    for (const auto adapter : kAdapters) {
        const auto firmware = default_firmware_guidance(adapter);
        for (const auto operating_system : kOperatingSystems) {
            matrix.push_back(MatrixEntry{
                adapter,
                operating_system,
                default_driver_model(adapter, operating_system),
                std::string(firmware.key),
                std::string(firmware.it),
                std::string(firmware.en),
            });
        }
    }
    return matrix;
}

bool CoverageAudit::complete() const noexcept {
    return present_cells == expected_cells && missing_cells == 0 &&
           duplicate_cells == 0 && invalid_entries == 0 &&
           incomplete_guidance_entries == 0;
}

CoverageAudit audit_coverage(const Matrix& matrix) noexcept {
    CoverageAudit audit;
    std::array<bool, adapter_class_count() * operating_system_count()> seen{};

    for (const auto& entry : matrix) {
        if (!is_known(entry.adapter) || !is_known(entry.operating_system) ||
            !is_known(entry.driver_model)) {
            ++audit.invalid_entries;
            continue;
        }

        const auto adapter_index = static_cast<std::size_t>(entry.adapter);
        const auto operating_system_index =
            static_cast<std::size_t>(entry.operating_system);
        const auto cell_index =
            adapter_index * operating_system_count() + operating_system_index;

        if (seen[cell_index]) {
            ++audit.duplicate_cells;
        } else {
            seen[cell_index] = true;
            ++audit.present_cells;
        }

        if (entry.firmware_note_key.empty() || entry.firmware_it.empty() ||
            entry.firmware_en.empty()) {
            ++audit.incomplete_guidance_entries;
        }
    }

    for (const bool present : seen) {
        if (!present) {
            ++audit.missing_cells;
        }
    }
    return audit;
}

CompatibilityResult lookup_compatibility(
    const Matrix& matrix,
    AdapterClass adapter,
    OperatingSystem operating_system) noexcept {
    if (!is_known(adapter)) {
        return {LookupStatus::UnknownAdapter, nullptr};
    }
    if (!is_known(operating_system)) {
        return {LookupStatus::UnknownOperatingSystem, nullptr};
    }

    const auto found = std::find_if(
        matrix.begin(),
        matrix.end(),
        [adapter, operating_system](const MatrixEntry& entry) {
            return entry.adapter == adapter &&
                   entry.operating_system == operating_system;
        });

    if (found == matrix.end()) {
        return {LookupStatus::MissingEntry, nullptr};
    }
    return {LookupStatus::GuidanceAvailable, &*found};
}

std::string_view driver_model_guidance(
    DriverModel model,
    Language language) noexcept {
    const bool italian = language == Language::Italian;
    switch (model) {
    case DriverModel::BuiltIn:
        return italian
                   ? "Il percorso si affida al supporto incluso nel sistema operativo; "
                     "verifica la versione OS e l'identificativo del dispositivo."
                   : "This path relies on operating-system support; verify the OS "
                     "version and the device identifier.";
    case DriverModel::Vendor:
        return italian
                   ? "Potrebbe servire un driver del produttore del dispositivo; "
                     "verifica modello, revisione e sistema operativo."
                   : "A device-maker driver may be needed; verify the model, "
                     "revision, and operating system.";
    case DriverModel::None:
        return italian
                   ? "Non è previsto un driver host separato per questa modalità. "
                     "Per RDM, verifica il trasporto sottostante."
                   : "No separate host driver is expected for this mode. For RDM, "
                     "check the underlying transport.";
    }
    return {};
}

std::string_view firmware_note(
    const MatrixEntry& entry,
    Language language) noexcept {
    return language == Language::Italian ? entry.firmware_it : entry.firmware_en;
}

std::string_view unknown_device_fallback(Language language) noexcept {
    return language == Language::Italian
               ? "Dispositivo non riconosciuto: non installare driver o firmware "
                 "alla cieca. Identifica modello, revisione e sistema operativo; "
                 "consulta indicazioni attendibili per quel dispositivo. Mantieni "
                 "l'uscita demo virtuale finché la compatibilità non è verificata."
               : "Unknown device: do not install drivers or firmware blindly. "
                 "Identify the model, revision, and operating system; consult "
                 "trusted guidance for that device. Keep virtual demo output "
                 "active until compatibility is verified.";
}

std::optional<std::string> encode_matrix(const Matrix& matrix) {
    auto canonical = canonicalize(matrix);
    if (!canonical) {
        return std::nullopt;
    }

    std::string output(kHeader);
    output += '\n';
    for (const auto& entry : *canonical) {
        output += to_string(entry.adapter);
        output += '\t';
        output += to_string(entry.operating_system);
        output += '\t';
        output += to_string(entry.driver_model);
        output += '\t';
        append_escaped(output, entry.firmware_note_key);
        output += '\t';
        append_escaped(output, entry.firmware_it);
        output += '\t';
        append_escaped(output, entry.firmware_en);
        output += '\n';
    }
    return output;
}

std::optional<Matrix> decode_matrix(std::string_view encoded) {
    if (encoded.empty() || encoded.back() != '\n') {
        return std::nullopt;
    }

    const auto header_end = encoded.find('\n');
    if (header_end == std::string_view::npos ||
        encoded.substr(0, header_end) != kHeader) {
        return std::nullopt;
    }

    Matrix matrix;
    std::size_t position = header_end + 1;
    while (position < encoded.size()) {
        const auto line_end = encoded.find('\n', position);
        if (line_end == std::string_view::npos || line_end == position) {
            return std::nullopt;
        }

        const auto fields = decode_fields(encoded.substr(position, line_end - position));
        if (!fields || fields->size() != 6) {
            return std::nullopt;
        }

        const auto adapter = adapter_class_from_string((*fields)[0]);
        const auto operating_system = operating_system_from_string((*fields)[1]);
        const auto driver_model = driver_model_from_string((*fields)[2]);
        if (!adapter || !operating_system || !driver_model) {
            return std::nullopt;
        }

        matrix.push_back(MatrixEntry{
            *adapter,
            *operating_system,
            *driver_model,
            (*fields)[3],
            (*fields)[4],
            (*fields)[5],
        });
        position = line_end + 1;
    }

    auto canonical = canonicalize(std::move(matrix));
    if (!canonical) {
        return std::nullopt;
    }

    const auto reencoded = encode_matrix(*canonical);
    if (!reencoded || *reencoded != encoded) {
        return std::nullopt;
    }
    return canonical;
}

} // namespace lumen::drvmat
