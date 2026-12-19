#include "lumen/multiop/multiop.hpp"

#include <charconv>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace lumen::multiop {
namespace {

constexpr std::size_t kMaximumRecords = 1000000;

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool valid_role(Role role) noexcept {
    return role == Role::Viewer || role == Role::Operator ||
           role == Role::Admin;
}

template <typename UInt>
bool parse_unsigned(std::string_view text, UInt& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

std::string encode_text(std::string_view text) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(1U + text.size() * 2U);
    result.push_back('x');
    for (unsigned char byte : text) {
        result.push_back(digits[byte >> 4U]);
        result.push_back(digits[byte & 0x0fU]);
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::optional<std::string> decode_text(std::string_view token) {
    if (token.empty() || token.front() != 'x' ||
        ((token.size() - 1U) % 2U) != 0U) {
        return std::nullopt;
    }

    std::string result;
    result.reserve((token.size() - 1U) / 2U);
    for (std::size_t i = 1; i < token.size(); i += 2U) {
        const int high = hex_value(token[i]);
        const int low = hex_value(token[i + 1U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return result;
}

using Tokens = std::vector<std::string>;

bool read_tokens(std::istream& input, Tokens& tokens) {
    std::string line;
    if (!std::getline(input, line)) {
        return false;
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }

    std::istringstream line_input(line);
    std::string token;
    while (line_input >> token) {
        tokens.push_back(std::move(token));
    }
    return true;
}

bool read_count(std::istream& input, std::string_view marker,
                std::size_t& count) {
    Tokens tokens;
    std::uint64_t parsed = 0;
    if (!read_tokens(input, tokens) || tokens.size() != 2U ||
        tokens[0] != marker || !parse_unsigned(tokens[1], parsed) ||
        parsed > kMaximumRecords) {
        return false;
    }
    count = static_cast<std::size_t>(parsed);
    return true;
}

enum class VectorOrder {
    Before,
    Equal,
    After,
    Concurrent
};

VectorOrder compare_vectors(const VersionVector& lhs,
                            const VersionVector& rhs) {
    bool lhs_greater = false;
    bool rhs_greater = false;

    for (const auto& [operator_id, counter] : lhs) {
        const auto found = rhs.find(operator_id);
        const std::uint64_t other =
            found == rhs.end() ? 0U : found->second;
        lhs_greater = lhs_greater || counter > other;
        rhs_greater = rhs_greater || other > counter;
    }

    for (const auto& [operator_id, counter] : rhs) {
        if (lhs.find(operator_id) == lhs.end()) {
            rhs_greater = rhs_greater || counter > 0U;
        }
    }

    if (lhs_greater && rhs_greater) {
        return VectorOrder::Concurrent;
    }
    if (lhs_greater) {
        return VectorOrder::After;
    }
    if (rhs_greater) {
        return VectorOrder::Before;
    }
    return VectorOrder::Equal;
}

bool read_vector_entry(std::string_view token, std::string& operator_id,
                       std::uint64_t& counter) {
    const std::size_t separator = token.find(':');
    if (separator == std::string_view::npos ||
        token.find(':', separator + 1U) != std::string_view::npos) {
        return false;
    }
    const auto decoded_id = decode_text(token.substr(0, separator));
    if (!decoded_id || decoded_id->empty() ||
        !parse_unsigned(token.substr(separator + 1U), counter) ||
        counter == 0U) {
        return false;
    }
    operator_id = *decoded_id;
    return true;
}

} // namespace

Session::Session(std::string session_id) : id_(std::move(session_id)) {
    if (id_.empty()) {
        throw std::invalid_argument("session id must not be empty");
    }
}

const std::string& Session::id() const noexcept {
    return id_;
}

bool Session::join(std::string operator_id, Role role,
                   std::uint64_t initial_heartbeat, std::string* error) {
    return join_with_permissions(std::move(operator_id), role,
                                 permissions_for(role), initial_heartbeat,
                                 error);
}

bool Session::join_with_permissions(std::string operator_id, Role role,
                                    PermissionMask permissions,
                                    std::uint64_t initial_heartbeat,
                                    std::string* error) {
    if (operator_id.empty()) {
        set_error(error, "operator id must not be empty");
        return false;
    }
    if (!valid_role(role)) {
        set_error(error, "unknown role");
        return false;
    }
    if ((permissions & ~permissions_for(role)) != 0U) {
        set_error(error, "permissions exceed the role capabilities");
        return false;
    }
    if (members_.find(operator_id) != members_.end()) {
        set_error(error, "operator is already a member");
        return false;
    }
    if (next_join_sequence_ == std::numeric_limits<std::uint64_t>::max()) {
        set_error(error, "join sequence exhausted");
        return false;
    }

    Member member{role, permissions, next_join_sequence_,
                  initial_heartbeat};
    members_.emplace(std::move(operator_id), member);
    ++next_join_sequence_;
    return true;
}

bool Session::leave(std::string_view operator_id) {
    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end()) {
        return false;
    }

    members_.erase(member);
    for (auto lock = locks_.begin(); lock != locks_.end();) {
        if (lock->second.owner == operator_id) {
            lock = locks_.erase(lock);
        } else {
            ++lock;
        }
    }
    return true;
}

bool Session::heartbeat(std::string_view operator_id, std::uint64_t tick,
                        std::string* error) {
    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end()) {
        set_error(error, "operator is not a member");
        return false;
    }
    if (tick < member->second.last_heartbeat) {
        set_error(error, "heartbeat tick moved backwards");
        return false;
    }
    member->second.last_heartbeat = tick;
    return true;
}

bool Session::is_present(std::string_view operator_id, std::uint64_t now,
                         std::uint64_t timeout) const {
    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end() || now < member->second.last_heartbeat) {
        return false;
    }
    return now - member->second.last_heartbeat <= timeout;
}

std::vector<std::string> Session::expire_stale(std::uint64_t now,
                                               std::uint64_t timeout) {
    std::vector<std::string> expired;
    for (const auto& [operator_id, member] : members_) {
        if (now >= member.last_heartbeat &&
            now - member.last_heartbeat > timeout) {
            expired.push_back(operator_id);
        }
    }
    for (const std::string& operator_id : expired) {
        leave(operator_id);
    }
    return expired;
}

bool Session::has_permission(std::string_view operator_id,
                             Permission permission) const {
    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end()) {
        return false;
    }
    const PermissionMask requested = permission_bit(permission);
    return requested != 0U &&
           (member->second.permissions & requested) == requested;
}

std::optional<Role> Session::member_role(
    std::string_view operator_id) const {
    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end()) {
        return std::nullopt;
    }
    return member->second.role;
}

std::optional<PermissionMask> Session::member_permissions(
    std::string_view operator_id) const {
    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end()) {
        return std::nullopt;
    }
    return member->second.permissions;
}

bool Session::valid_lock_resource(LockKind kind,
                                  std::string_view resource) noexcept {
    switch (kind) {
    case LockKind::Programmer:
        return resource.empty();
    case LockKind::Executor:
        return !resource.empty();
    }
    return false;
}

bool Session::acquire_lock(std::string_view operator_id, LockKind kind,
                           std::string resource, std::string* error) {
    if (!valid_lock_resource(kind, resource)) {
        set_error(error, "invalid lock resource");
        return false;
    }
    if (!has_permission(operator_id, Permission::Lock)) {
        set_error(error, "operator lacks lock permission");
        return false;
    }

    const auto key = std::make_pair(kind, std::move(resource));
    const auto existing = locks_.find(key);
    if (existing != locks_.end()) {
        if (existing->second.owner == operator_id) {
            return true;
        }
        set_error(error, "lock is owned by another operator");
        return false;
    }
    if (next_lock_generation_ ==
        std::numeric_limits<std::uint64_t>::max()) {
        set_error(error, "lock generation exhausted");
        return false;
    }

    locks_.emplace(key,
                   Lock{std::string(operator_id), next_lock_generation_});
    ++next_lock_generation_;
    return true;
}

bool Session::release_lock(std::string_view operator_id, LockKind kind,
                           std::string resource, std::string* error) {
    if (!valid_lock_resource(kind, resource)) {
        set_error(error, "invalid lock resource");
        return false;
    }

    const auto member = members_.find(std::string(operator_id));
    if (member == members_.end()) {
        set_error(error, "operator is not a member");
        return false;
    }

    const auto key = std::make_pair(kind, std::move(resource));
    const auto lock = locks_.find(key);
    if (lock == locks_.end()) {
        set_error(error, "lock does not exist");
        return false;
    }

    const bool manages = has_permission(operator_id, Permission::Manage);
    if (lock->second.owner != operator_id && !manages) {
        set_error(error, "only the owner or a manager can release the lock");
        return false;
    }
    locks_.erase(lock);
    return true;
}

std::optional<std::string> Session::lock_owner(LockKind kind,
                                               std::string resource) const {
    if (!valid_lock_resource(kind, resource)) {
        return std::nullopt;
    }
    const auto lock = locks_.find(std::make_pair(kind, std::move(resource)));
    if (lock == locks_.end()) {
        return std::nullopt;
    }
    return lock->second.owner;
}

std::optional<VersionVector> Session::next_version(
    std::string_view operator_id, std::string_view key) const {
    if (!has_permission(operator_id, Permission::Write)) {
        return std::nullopt;
    }

    VersionVector version;
    const auto current = values_.find(std::string(key));
    if (current != values_.end()) {
        version = current->second.version;
    }

    const std::string writer(operator_id);
    auto& counter = version[writer];
    if (counter == std::numeric_limits<std::uint64_t>::max()) {
        return std::nullopt;
    }
    ++counter;
    return version;
}

ApplyResult Session::apply_value(std::string_view operator_id,
                                 std::string key, std::string value,
                                 VersionVector version,
                                 std::string* error) {
    if (!has_permission(operator_id, Permission::Write)) {
        set_error(error, "operator lacks write permission");
        return ApplyResult::Rejected;
    }
    if (key.empty()) {
        set_error(error, "value key must not be empty");
        return ApplyResult::Rejected;
    }

    const std::string writer(operator_id);
    const auto own_counter = version.find(writer);
    if (own_counter == version.end() || own_counter->second == 0U) {
        set_error(error, "version vector must include the writer");
        return ApplyResult::Rejected;
    }
    for (const auto& [id, counter] : version) {
        if (id.empty() || counter == 0U) {
            set_error(error, "version vector entries must be nonzero");
            return ApplyResult::Rejected;
        }
    }

    const auto current = values_.find(key);
    if (current == values_.end()) {
        values_.emplace(std::move(key),
                        VersionedValue{std::move(value), std::move(version),
                                       writer});
        return ApplyResult::Applied;
    }

    const VersionedValue& previous = current->second;
    const VectorOrder order = compare_vectors(version, previous.version);
    bool incoming_wins = order == VectorOrder::After;

    if (order == VectorOrder::Equal || order == VectorOrder::Concurrent) {
        const std::uint64_t incoming_counter = own_counter->second;
        const std::uint64_t previous_counter =
            previous.version.at(previous.writer);
        if (incoming_counter != previous_counter) {
            incoming_wins = incoming_counter > previous_counter;
        } else if (writer != previous.writer) {
            incoming_wins = writer > previous.writer;
        } else {
            incoming_wins = value > previous.value;
        }
    }

    if (!incoming_wins) {
        return ApplyResult::Ignored;
    }

    current->second =
        VersionedValue{std::move(value), std::move(version), writer};
    return ApplyResult::Applied;
}

std::optional<std::string> Session::value(std::string_view key) const {
    const auto found = values_.find(std::string(key));
    if (found == values_.end()) {
        return std::nullopt;
    }
    return found->second.value;
}

std::optional<VersionVector> Session::value_version(
    std::string_view key) const {
    const auto found = values_.find(std::string(key));
    if (found == values_.end()) {
        return std::nullopt;
    }
    return found->second.version;
}

std::string Session::encode() const {
    std::ostringstream output;
    output << "LUMEN_MULTI_OP 1\n";
    output << "S " << encode_text(id_) << ' ' << next_join_sequence_ << ' '
           << next_lock_generation_ << '\n';

    output << "M " << members_.size() << '\n';
    for (const auto& [operator_id, member] : members_) {
        output << "m " << encode_text(operator_id) << ' '
               << static_cast<unsigned int>(member.role) << ' '
               << member.permissions << ' ' << member.join_sequence << ' '
               << member.last_heartbeat << '\n';
    }

    output << "L " << locks_.size() << '\n';
    for (const auto& [key, lock] : locks_) {
        output << "l " << static_cast<unsigned int>(key.first) << ' '
               << encode_text(key.second) << ' ' << encode_text(lock.owner)
               << ' ' << lock.generation << '\n';
    }

    output << "V " << values_.size() << '\n';
    for (const auto& [key, versioned] : values_) {
        output << "v " << encode_text(key) << ' '
               << encode_text(versioned.value) << ' '
               << encode_text(versioned.writer) << ' '
               << versioned.version.size();
        for (const auto& [operator_id, counter] : versioned.version) {
            output << ' ' << encode_text(operator_id) << ':' << counter;
        }
        output << '\n';
    }
    return output.str();
}

std::optional<Session> Session::decode(std::string_view bytes,
                                       std::string* error) {
    auto fail = [error](std::string message)
        -> std::optional<Session> {
        set_error(error, std::move(message));
        return std::nullopt;
    };

    std::istringstream input{std::string(bytes)};
    std::string header;
    if (!std::getline(input, header) || header != "LUMEN_MULTI_OP 1") {
        return fail("invalid session header");
    }

    Tokens tokens;
    std::uint64_t next_join = 0;
    std::uint64_t next_lock = 0;
    if (!read_tokens(input, tokens) || tokens.size() != 4U ||
        tokens[0] != "S" || !parse_unsigned(tokens[2], next_join) ||
        !parse_unsigned(tokens[3], next_lock) || next_join == 0U ||
        next_lock == 0U) {
        return fail("invalid session record");
    }
    const auto session_id = decode_text(tokens[1]);
    if (!session_id || session_id->empty()) {
        return fail("invalid session id");
    }

    Session session(*session_id);
    session.next_join_sequence_ = next_join;
    session.next_lock_generation_ = next_lock;

    std::size_t member_count = 0;
    if (!read_count(input, "M", member_count)) {
        return fail("invalid member count");
    }
    std::uint64_t largest_join_sequence = 0;
    std::map<std::uint64_t, bool> join_sequences;
    for (std::size_t i = 0; i < member_count; ++i) {
        tokens.clear();
        std::uint64_t role_value = 0;
        std::uint64_t permissions = 0;
        std::uint64_t join_sequence = 0;
        std::uint64_t heartbeat_tick = 0;
        if (!read_tokens(input, tokens) || tokens.size() != 6U ||
            tokens[0] != "m" || !parse_unsigned(tokens[2], role_value) ||
            !parse_unsigned(tokens[3], permissions) ||
            !parse_unsigned(tokens[4], join_sequence) ||
            !parse_unsigned(tokens[5], heartbeat_tick) ||
            role_value > static_cast<std::uint64_t>(Role::Admin) ||
            permissions > std::numeric_limits<PermissionMask>::max() ||
            join_sequence == 0U || join_sequence >= next_join) {
            return fail("invalid member record");
        }

        const auto operator_id = decode_text(tokens[1]);
        if (!operator_id || operator_id->empty()) {
            return fail("invalid member id");
        }
        const Role role = static_cast<Role>(role_value);
        const auto mask = static_cast<PermissionMask>(permissions);
        if ((mask & ~permissions_for(role)) != 0U ||
            !join_sequences.emplace(join_sequence, true).second) {
            return fail("invalid member permissions or sequence");
        }

        Member member{role, mask, join_sequence, heartbeat_tick};
        if (!session.members_.emplace(*operator_id, member).second) {
            return fail("duplicate member id");
        }
        if (join_sequence > largest_join_sequence) {
            largest_join_sequence = join_sequence;
        }
    }
    if (largest_join_sequence >= next_join) {
        return fail("join sequence counter is inconsistent");
    }

    std::size_t lock_count = 0;
    if (!read_count(input, "L", lock_count)) {
        return fail("invalid lock count");
    }
    std::uint64_t largest_lock_generation = 0;
    std::map<std::uint64_t, bool> lock_generations;
    for (std::size_t i = 0; i < lock_count; ++i) {
        tokens.clear();
        std::uint64_t kind_value = 0;
        std::uint64_t generation = 0;
        if (!read_tokens(input, tokens) || tokens.size() != 5U ||
            tokens[0] != "l" || !parse_unsigned(tokens[1], kind_value) ||
            !parse_unsigned(tokens[4], generation) || kind_value > 1U ||
            generation == 0U || generation >= next_lock) {
            return fail("invalid lock record");
        }

        const auto resource = decode_text(tokens[2]);
        const auto owner = decode_text(tokens[3]);
        if (!resource || !owner || owner->empty()) {
            return fail("invalid lock resource or owner");
        }
        const auto kind = static_cast<LockKind>(kind_value);
        if (!valid_lock_resource(kind, *resource) ||
            session.members_.find(*owner) == session.members_.end() ||
            !lock_generations.emplace(generation, true).second) {
            return fail("invalid lock ownership or generation");
        }

        const auto key = std::make_pair(kind, *resource);
        if (!session.locks_.emplace(key, Lock{*owner, generation}).second) {
            return fail("duplicate lock");
        }
        if (generation > largest_lock_generation) {
            largest_lock_generation = generation;
        }
    }
    if (largest_lock_generation >= next_lock) {
        return fail("lock generation counter is inconsistent");
    }

    std::size_t value_count = 0;
    if (!read_count(input, "V", value_count)) {
        return fail("invalid value count");
    }
    for (std::size_t i = 0; i < value_count; ++i) {
        tokens.clear();
        std::size_t vector_size = 0;
        std::uint64_t parsed_size = 0;
        if (!read_tokens(input, tokens) || tokens.size() < 5U ||
            tokens[0] != "v" ||
            !parse_unsigned(tokens[4], parsed_size) ||
            parsed_size == 0U || parsed_size > kMaximumRecords) {
            return fail("invalid value record");
        }
        vector_size = static_cast<std::size_t>(parsed_size);
        if (tokens.size() != 5U + vector_size) {
            return fail("invalid version vector length");
        }

        const auto key = decode_text(tokens[1]);
        const auto value = decode_text(tokens[2]);
        const auto writer = decode_text(tokens[3]);
        if (!key || key->empty() || !value || !writer || writer->empty()) {
            return fail("invalid value fields");
        }

        VersionVector version;
        for (std::size_t entry = 0; entry < vector_size; ++entry) {
            std::string operator_id;
            std::uint64_t counter = 0;
            if (!read_vector_entry(tokens[5U + entry], operator_id,
                                   counter) ||
                !version.emplace(std::move(operator_id), counter).second) {
                return fail("invalid version vector entry");
            }
        }
        if (version.find(*writer) == version.end()) {
            return fail("version vector omits its writer");
        }

        VersionedValue versioned{*value, std::move(version), *writer};
        if (!session.values_.emplace(*key, std::move(versioned)).second) {
            return fail("duplicate value key");
        }
    }

    std::string trailing;
    if (std::getline(input, trailing)) {
        return fail("unexpected trailing session data");
    }
    return session;
}

} // namespace lumen::multiop
