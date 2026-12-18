#include "lumen/relmat/relmat.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace lumen::relmat {
namespace {

constexpr std::string_view kMagic = "LUMEN-RELMAT-1\n";
constexpr std::uint64_t kCheckPoints = 4;

bool parse_decimal(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }

    value = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') {
            return false;
        }
        const auto digit = static_cast<std::size_t>(ch - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10U) {
            return false;
        }
        value = value * 10U + digit;
    }
    return true;
}

unsigned status_points(Status status) {
    switch (status) {
    case Status::planned:
        return 0;
    case Status::partial:
        return 1;
    case Status::implemented:
        return 2;
    case Status::verified:
        return 4;
    case Status::blocked:
    case Status::missing:
        return 0;
    }
    return 0;
}

bool parse_status(std::string_view text, Status& status) {
    if (text == "PLANNED") {
        status = Status::planned;
    } else if (text == "PARTIAL") {
        status = Status::partial;
    } else if (text == "IMPLEMENTED") {
        status = Status::implemented;
    } else if (text == "VERIFIED") {
        status = Status::verified;
    } else if (text == "BLOCKED") {
        status = Status::blocked;
    } else if (text == "MISSING") {
        status = Status::missing;
    } else {
        return false;
    }
    return true;
}

class Writer {
public:
    Writer() : data_(kMagic) {}

    void put(std::string_view value) {
        data_ += std::to_string(value.size());
        data_.push_back(':');
        data_.append(value);
        data_.push_back('\n');
    }

    void put_size(std::size_t value) {
        put(std::to_string(value));
    }

    void put_bool(bool value) {
        put(value ? "1" : "0");
    }

    std::string data_;

private:
    // Keep payloads length-prefixed so embedded newlines and punctuation round-trip.
};

class Reader {
public:
    Reader(std::string_view input, std::size_t position)
        : input_(input), position_(position) {}

    bool read(std::string& value) {
        const auto colon = input_.find(':', position_);
        if (colon == std::string_view::npos) {
            return fail("missing field length separator");
        }

        std::size_t length = 0;
        if (!parse_decimal(input_.substr(position_, colon - position_), length)) {
            return fail("invalid field length");
        }

        const std::size_t start = colon + 1U;
        const std::size_t available = input_.size() - start;
        if (length >= available || input_[start + length] != '\n') {
            return fail("truncated field or missing field terminator");
        }

        value.assign(input_.substr(start, length));
        position_ = start + length + 1U;
        return true;
    }

    bool read_size(std::size_t& value) {
        std::string token;
        if (!read(token)) {
            return false;
        }
        if (!parse_decimal(token, value)) {
            return fail("invalid collection count");
        }
        return true;
    }

    bool read_count(std::size_t& value) {
        if (!read_size(value)) {
            return false;
        }
        if (value > remaining() / 3U) {
            return fail("collection count exceeds remaining input");
        }
        return true;
    }

    bool read_bool(bool& value) {
        std::string token;
        if (!read(token)) {
            return false;
        }
        if (token == "0") {
            value = false;
        } else if (token == "1") {
            value = true;
        } else {
            return fail("invalid boolean");
        }
        return true;
    }

    bool read_status(Status& value) {
        std::string token;
        if (!read(token)) {
            return false;
        }
        if (!parse_status(token, value)) {
            return fail("invalid artifact status");
        }
        return true;
    }

    bool done() const {
        return position_ == input_.size();
    }

    std::size_t remaining() const {
        return input_.size() - position_;
    }

    const std::string& error() const {
        return error_;
    }

private:
    bool fail(std::string message) {
        if (error_.empty()) {
            error_ = std::move(message);
        }
        return false;
    }

    std::string_view input_;
    std::size_t position_;
    std::string error_;
};

bool has_target(const ReleaseMatrix& matrix, std::string_view key) {
    for (const auto& target : matrix.targets) {
        if (target.key() == key) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string_view status_name(Status status) noexcept {
    switch (status) {
    case Status::planned:
        return "PLANNED";
    case Status::partial:
        return "PARTIAL";
    case Status::implemented:
        return "IMPLEMENTED";
    case Status::verified:
        return "VERIFIED";
    case Status::blocked:
        return "BLOCKED";
    case Status::missing:
        return "MISSING";
    }
    return "UNKNOWN";
}

std::string ReleaseTarget::key() const {
    return std::to_string(platform.size()) + ":" + platform +
           std::to_string(architecture.size()) + ":" + architecture +
           std::to_string(configuration.size()) + ":" + configuration;
}

ValidationResult validate(const ReleaseMatrix& matrix) {
    for (std::size_t i = 0; i < matrix.targets.size(); ++i) {
        const auto& target = matrix.targets[i];
        if (target.platform.empty() || target.architecture.empty() ||
            target.configuration.empty()) {
            return {false, "target platform, architecture, and configuration are required"};
        }

        for (std::size_t prior = 0; prior < i; ++prior) {
            if (target.key() == matrix.targets[prior].key()) {
                return {false, "duplicate release target"};
            }
        }

        for (std::size_t j = 0; j < target.artifacts.size(); ++j) {
            const auto& artifact = target.artifacts[j];
            if (artifact.id.empty()) {
                return {false, "artifact id is required"};
            }
            if (status_name(artifact.status) == "UNKNOWN") {
                return {false, "invalid artifact status"};
            }
            for (std::size_t prior = 0; prior < j; ++prior) {
                if (artifact.id == target.artifacts[prior].id) {
                    return {false, "duplicate artifact id within target"};
                }
            }
        }
    }

    for (std::size_t i = 0; i < matrix.blockers.size(); ++i) {
        const auto& blocker = matrix.blockers[i];
        if (blocker.id.empty()) {
            return {false, "blocker id is required"};
        }
        if (!blocker.target_key.empty() &&
            !has_target(matrix, blocker.target_key)) {
            return {false, "blocker references an unknown target"};
        }
        for (std::size_t prior = 0; prior < i; ++prior) {
            const auto& earlier = matrix.blockers[prior];
            if (blocker.id == earlier.id &&
                blocker.target_key == earlier.target_key) {
                return {false, "duplicate blocker id within target scope"};
            }
        }
    }

    for (std::size_t i = 0; i < matrix.gates.size(); ++i) {
        const auto& gate = matrix.gates[i];
        if (gate.id.empty()) {
            return {false, "sign-off gate id is required"};
        }
        if (!gate.target_key.empty() && !has_target(matrix, gate.target_key)) {
            return {false, "sign-off gate references an unknown target"};
        }
        for (std::size_t prior = 0; prior < i; ++prior) {
            const auto& earlier = matrix.gates[prior];
            if (gate.id == earlier.id &&
                gate.target_key == earlier.target_key) {
                return {false, "duplicate sign-off gate id within target scope"};
            }
        }
    }

    return {true, {}};
}

unsigned readiness_percent(const ReleaseMatrix& matrix,
                           const ReleaseTarget& target) {
    std::uint64_t possible = 0;
    std::uint64_t earned = 0;

    for (const auto& artifact : target.artifacts) {
        if (artifact.required) {
            possible += kCheckPoints;
            earned += status_points(artifact.status);
        }
    }

    const std::string target_key = target.key();
    for (const auto& gate : matrix.gates) {
        const bool applies = gate.target_key.empty() ||
                             gate.target_key == target_key;
        if (gate.required && applies) {
            possible += kCheckPoints;
            if (gate.signed_off) {
                earned += kCheckPoints;
            }
        }
    }

    for (const auto& blocker : matrix.blockers) {
        const bool applies = blocker.target_key.empty() ||
                             blocker.target_key == target_key;
        if (!blocker.resolved && applies) {
            possible += kCheckPoints;
        }
    }

    if (possible == 0) {
        return 100;
    }
    return static_cast<unsigned>((earned * 100U + possible / 2U) / possible);
}

unsigned readiness_percent(const ReleaseMatrix& matrix) {
    if (matrix.targets.empty()) {
        return 0;
    }

    std::uint64_t total = 0;
    for (const auto& target : matrix.targets) {
        total += readiness_percent(matrix, target);
    }

    const auto count = static_cast<std::uint64_t>(matrix.targets.size());
    return static_cast<unsigned>((total + count / 2U) / count);
}

EncodeResult encode(const ReleaseMatrix& matrix) {
    const auto validation = validate(matrix);
    if (!validation.ok) {
        return {false, {}, validation.error};
    }

    Writer writer;
    writer.put(matrix.release);
    writer.put_size(matrix.targets.size());
    for (const auto& target : matrix.targets) {
        writer.put(target.platform);
        writer.put(target.architecture);
        writer.put(target.configuration);
        writer.put_size(target.artifacts.size());
        for (const auto& artifact : target.artifacts) {
            writer.put(artifact.id);
            writer.put(artifact.name);
            writer.put(status_name(artifact.status));
            writer.put_bool(artifact.required);
            writer.put(artifact.evidence);
        }
    }

    writer.put_size(matrix.blockers.size());
    for (const auto& blocker : matrix.blockers) {
        writer.put(blocker.id);
        writer.put(blocker.target_key);
        writer.put(blocker.description);
        writer.put(blocker.owner);
        writer.put_bool(blocker.resolved);
    }

    writer.put_size(matrix.gates.size());
    for (const auto& gate : matrix.gates) {
        writer.put(gate.id);
        writer.put(gate.name);
        writer.put(gate.target_key);
        writer.put_bool(gate.required);
        writer.put_bool(gate.signed_off);
        writer.put(gate.signer);
        writer.put(gate.evidence);
    }

    return {true, std::move(writer.data_), {}};
}

DecodeResult decode(std::string_view data) {
    if (data.substr(0, kMagic.size()) != kMagic) {
        return {false, {}, "unsupported or missing release matrix header"};
    }

    Reader reader(data, kMagic.size());
    ReleaseMatrix matrix;
    if (!reader.read(matrix.release)) {
        return {false, {}, reader.error()};
    }

    std::size_t target_count = 0;
    if (!reader.read_count(target_count)) {
        return {false, {}, reader.error()};
    }
    matrix.targets.reserve(target_count);
    for (std::size_t i = 0; i < target_count; ++i) {
        ReleaseTarget target;
        if (!reader.read(target.platform) ||
            !reader.read(target.architecture) ||
            !reader.read(target.configuration)) {
            return {false, {}, reader.error()};
        }

        std::size_t artifact_count = 0;
        if (!reader.read_count(artifact_count)) {
            return {false, {}, reader.error()};
        }
        target.artifacts.reserve(artifact_count);
        for (std::size_t j = 0; j < artifact_count; ++j) {
            Artifact artifact;
            if (!reader.read(artifact.id) ||
                !reader.read(artifact.name) ||
                !reader.read_status(artifact.status) ||
                !reader.read_bool(artifact.required) ||
                !reader.read(artifact.evidence)) {
                return {false, {}, reader.error()};
            }
            target.artifacts.push_back(std::move(artifact));
        }
        matrix.targets.push_back(std::move(target));
    }

    std::size_t blocker_count = 0;
    if (!reader.read_count(blocker_count)) {
        return {false, {}, reader.error()};
    }
    matrix.blockers.reserve(blocker_count);
    for (std::size_t i = 0; i < blocker_count; ++i) {
        Blocker blocker;
        if (!reader.read(blocker.id) ||
            !reader.read(blocker.target_key) ||
            !reader.read(blocker.description) ||
            !reader.read(blocker.owner) ||
            !reader.read_bool(blocker.resolved)) {
            return {false, {}, reader.error()};
        }
        matrix.blockers.push_back(std::move(blocker));
    }

    std::size_t gate_count = 0;
    if (!reader.read_count(gate_count)) {
        return {false, {}, reader.error()};
    }
    matrix.gates.reserve(gate_count);
    for (std::size_t i = 0; i < gate_count; ++i) {
        SignOffGate gate;
        if (!reader.read(gate.id) ||
            !reader.read(gate.name) ||
            !reader.read(gate.target_key) ||
            !reader.read_bool(gate.required) ||
            !reader.read_bool(gate.signed_off) ||
            !reader.read(gate.signer) ||
            !reader.read(gate.evidence)) {
            return {false, {}, reader.error()};
        }
        matrix.gates.push_back(std::move(gate));
    }

    if (!reader.done()) {
        return {false, {}, "trailing data after release matrix"};
    }

    const auto validation = validate(matrix);
    if (!validation.ok) {
        return {false, {}, validation.error};
    }
    return {true, std::move(matrix), {}};
}

} // namespace lumen::relmat
