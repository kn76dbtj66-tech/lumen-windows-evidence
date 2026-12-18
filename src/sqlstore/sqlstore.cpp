#include "lumen/sqlstore/sqlstore.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <sstream>
#include <system_error>
#include <utility>

namespace lumen::sqlstore {
namespace {

bool fail(std::string* error, const std::string& message)
{
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

bool is_letter(unsigned char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

bool is_digit(unsigned char ch)
{
    return ch >= '0' && ch <= '9';
}

bool is_identifier(std::string_view value)
{
    if (value.empty()) {
        return false;
    }

    const auto first = static_cast<unsigned char>(value.front());
    if (!is_letter(first) && first != '_') {
        return false;
    }

    for (const char raw_ch : value) {
        const auto ch = static_cast<unsigned char>(raw_ch);
        if (!is_letter(ch) && !is_digit(ch) && ch != '_') {
            return false;
        }
    }
    return true;
}

bool is_valid_type(ColumnType type)
{
    switch (type) {
    case ColumnType::Integer:
    case ColumnType::Real:
    case ColumnType::Text:
    case ColumnType::Blob:
    case ColumnType::Boolean:
        return true;
    }
    return false;
}

const char* type_name(ColumnType type)
{
    switch (type) {
    case ColumnType::Integer:
        return "INTEGER";
    case ColumnType::Real:
        return "REAL";
    case ColumnType::Text:
        return "TEXT";
    case ColumnType::Blob:
        return "BLOB";
    case ColumnType::Boolean:
        return "BOOLEAN";
    }
    return nullptr;
}

bool parse_type(std::string_view name, ColumnType& type)
{
    if (name == "INTEGER") {
        type = ColumnType::Integer;
    } else if (name == "REAL") {
        type = ColumnType::Real;
    } else if (name == "TEXT") {
        type = ColumnType::Text;
    } else if (name == "BLOB") {
        type = ColumnType::Blob;
    } else if (name == "BOOLEAN") {
        type = ColumnType::Boolean;
    } else {
        return false;
    }
    return true;
}

bool parse_u32(std::string_view text, std::uint32_t& value)
{
    if (text.empty()) {
        return false;
    }

    std::uint32_t parsed_value = 0;
    const auto result = std::from_chars(
        text.data(),
        text.data() + text.size(),
        parsed_value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }

    value = parsed_value;
    return true;
}

bool parse_flag(std::string_view text, bool& value)
{
    if (text == "0") {
        value = false;
        return true;
    }
    if (text == "1") {
        value = true;
        return true;
    }
    return false;
}

bool has_no_more_tokens(std::istringstream& stream)
{
    std::string extra;
    return !(stream >> extra);
}

bool table_has_column(const Table& table, std::string_view name)
{
    return std::any_of(
        table.columns.begin(),
        table.columns.end(),
        [name](const Column& column) {
            return std::string_view(column.name) == name;
        });
}

template <typename Values>
bool has_duplicates(const Values& values)
{
    for (std::size_t i = 0; i < values.size(); ++i) {
        for (std::size_t j = i + 1; j < values.size(); ++j) {
            if (values[i] == values[j]) {
                return true;
            }
        }
    }
    return false;
}

bool is_valid_comparison(Comparison comparison)
{
    switch (comparison) {
    case Comparison::Equal:
    case Comparison::NotEqual:
    case Comparison::Less:
    case Comparison::LessEqual:
    case Comparison::Greater:
    case Comparison::GreaterEqual:
    case Comparison::IsNull:
    case Comparison::IsNotNull:
        return true;
    }
    return false;
}

bool comparison_needs_parameter(Comparison comparison)
{
    return comparison != Comparison::IsNull &&
           comparison != Comparison::IsNotNull;
}

} // namespace

bool validate_schema(const Schema& schema, std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }

    for (std::size_t table_index = 0;
         table_index < schema.tables.size();
         ++table_index) {
        const Table& table = schema.tables[table_index];

        if (!is_identifier(table.name)) {
            return fail(error, "table name is not a valid identifier");
        }
        for (std::size_t earlier = 0; earlier < table_index; ++earlier) {
            if (schema.tables[earlier].name == table.name) {
                return fail(error, "duplicate table name: " + table.name);
            }
        }
        if (table.columns.empty()) {
            return fail(error, "table has no columns: " + table.name);
        }

        for (std::size_t column_index = 0;
             column_index < table.columns.size();
             ++column_index) {
            const Column& column = table.columns[column_index];

            if (!is_identifier(column.name)) {
                return fail(error, "column name is not a valid identifier");
            }
            if (!is_valid_type(column.type)) {
                return fail(error, "column has an invalid type: " + column.name);
            }
            if (column.primary_key && column.nullable) {
                return fail(error, "primary key column is nullable: " + column.name);
            }
            for (std::size_t earlier = 0; earlier < column_index; ++earlier) {
                if (table.columns[earlier].name == column.name) {
                    return fail(error, "duplicate column name: " + column.name);
                }
            }
        }
    }

    return true;
}

bool encode_schema(
    const Schema& schema,
    std::string& encoded,
    std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }
    if (!validate_schema(schema, error)) {
        return false;
    }

    std::ostringstream output;
    output << "LUMEN_SCHEMA 1\n";
    output << "VERSION " << schema.version << '\n';

    for (const Table& table : schema.tables) {
        output << "TABLE " << table.name << '\n';
        for (const Column& column : table.columns) {
            output << "COLUMN " << column.name << ' '
                   << type_name(column.type) << ' '
                   << (column.nullable ? 1 : 0) << ' '
                   << (column.primary_key ? 1 : 0) << ' '
                   << (column.unique ? 1 : 0) << '\n';
        }
        output << "END_TABLE\n";
    }

    output << "END\n";
    encoded = output.str();
    return true;
}

bool decode_schema(
    std::string_view encoded,
    Schema& schema,
    std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }

    std::istringstream input{std::string(encoded)};
    std::string line;
    if (!std::getline(input, line) || line != "LUMEN_SCHEMA 1") {
        return fail(error, "invalid schema header");
    }

    if (!std::getline(input, line)) {
        return fail(error, "missing schema version");
    }

    std::istringstream version_line(line);
    std::string tag;
    std::string version_text;
    std::uint32_t version = 0;
    if (!(version_line >> tag >> version_text) ||
        tag != "VERSION" ||
        !has_no_more_tokens(version_line) ||
        !parse_u32(version_text, version)) {
        return fail(error, "invalid schema version line");
    }

    Schema decoded;
    decoded.version = version;

    bool in_table = false;
    bool ended = false;
    Table current_table;

    while (std::getline(input, line)) {
        if (ended) {
            return fail(error, "data follows schema terminator");
        }
        if (line.empty()) {
            return fail(error, "blank schema line");
        }

        if (in_table) {
            if (line == "END_TABLE") {
                decoded.tables.push_back(std::move(current_table));
                current_table = Table{};
                in_table = false;
                continue;
            }

            std::istringstream column_line(line);
            std::string column_name;
            std::string column_type_text;
            std::string nullable_text;
            std::string primary_text;
            std::string unique_text;
            if (!(column_line >> tag >> column_name >> column_type_text >>
                  nullable_text >> primary_text >> unique_text) ||
                tag != "COLUMN" ||
                !has_no_more_tokens(column_line)) {
                return fail(error, "invalid column line");
            }

            Column column;
            column.name = column_name;
            if (!parse_type(column_type_text, column.type) ||
                !parse_flag(nullable_text, column.nullable) ||
                !parse_flag(primary_text, column.primary_key) ||
                !parse_flag(unique_text, column.unique)) {
                return fail(error, "invalid column value");
            }
            current_table.columns.push_back(std::move(column));
            continue;
        }

        if (line == "END") {
            ended = true;
            continue;
        }

        std::istringstream table_line(line);
        std::string table_name;
        if (!(table_line >> tag >> table_name) ||
            tag != "TABLE" ||
            !has_no_more_tokens(table_line)) {
            return fail(error, "invalid table line");
        }
        current_table.name = table_name;
        in_table = true;
    }

    if (in_table) {
        return fail(error, "unterminated table");
    }
    if (!ended) {
        return fail(error, "missing schema terminator");
    }
    if (!validate_schema(decoded, error)) {
        return false;
    }

    schema = std::move(decoded);
    return true;
}

bool plan_migrations(
    std::uint32_t current_version,
    std::uint32_t target_version,
    const std::vector<Migration>& migrations,
    std::vector<Migration>& plan,
    std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }
    if (target_version < current_version) {
        return fail(error, "target version precedes current version");
    }

    for (std::size_t i = 0; i < migrations.size(); ++i) {
        const Migration& migration = migrations[i];
        if (migration.from_version >= migration.to_version) {
            return fail(error, "migration versions must increase");
        }
        if (migration.target_schema.version != migration.to_version) {
            return fail(error, "migration schema version does not match target");
        }
        if (!validate_schema(migration.target_schema, error)) {
            return false;
        }
        for (std::size_t earlier = 0; earlier < i; ++earlier) {
            if (migrations[earlier].from_version == migration.from_version) {
                return fail(error, "ambiguous migration source version");
            }
        }
    }

    std::vector<Migration> selected;
    std::uint32_t cursor = current_version;
    while (cursor < target_version) {
        const Migration* next = nullptr;
        for (const Migration& migration : migrations) {
            if (migration.from_version == cursor) {
                next = &migration;
                break;
            }
        }
        if (next == nullptr || next->to_version > target_version) {
            return fail(error, "no contiguous migration path");
        }

        selected.push_back(*next);
        cursor = next->to_version;
    }

    plan = std::move(selected);
    return true;
}

bool TableRegistry::add(Table table, std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }
    if (!validate_schema(Schema{0, {table}}, error)) {
        return false;
    }
    if (find(table.name) != nullptr) {
        return fail(error, "table is already registered: " + table.name);
    }

    tables_.push_back(std::move(table));
    return true;
}

const Table* TableRegistry::find(std::string_view name) const noexcept
{
    const auto found = std::find_if(
        tables_.begin(),
        tables_.end(),
        [name](const Table& table) {
            return std::string_view(table.name) == name;
        });
    return found == tables_.end() ? nullptr : &*found;
}

const std::vector<Table>& TableRegistry::tables() const noexcept
{
    return tables_;
}

std::uint64_t TransactionJournal::begin()
{
    if (next_id_ == 0) {
        return 0;
    }

    const std::uint64_t id = next_id_;
    entries_.push_back(JournalEntry{id, TransactionState::Open, {}});
    ++next_id_;
    return id;
}

bool TransactionJournal::append(
    std::uint64_t id,
    std::string intent,
    std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }
    if (intent.empty()) {
        return fail(error, "journal intent is empty");
    }

    const auto found = std::find_if(
        entries_.begin(),
        entries_.end(),
        [id](const JournalEntry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return fail(error, "journal transaction does not exist");
    }
    if (found->state != TransactionState::Open) {
        return fail(error, "journal transaction is not open");
    }

    found->intents.push_back(std::move(intent));
    return true;
}

bool TransactionJournal::finish(
    std::uint64_t id,
    TransactionState state,
    std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }

    const auto found = std::find_if(
        entries_.begin(),
        entries_.end(),
        [id](const JournalEntry& entry) { return entry.id == id; });
    if (found == entries_.end()) {
        return fail(error, "journal transaction does not exist");
    }
    if (found->state != TransactionState::Open) {
        return fail(error, "journal transaction is not open");
    }

    found->state = state;
    return true;
}

bool TransactionJournal::commit(std::uint64_t id, std::string* error)
{
    return finish(id, TransactionState::Committed, error);
}

bool TransactionJournal::rollback(std::uint64_t id, std::string* error)
{
    return finish(id, TransactionState::RolledBack, error);
}

const std::vector<JournalEntry>& TransactionJournal::entries() const noexcept
{
    return entries_;
}

bool validate_query_plan(
    const QueryPlan& query,
    const TableRegistry& registry,
    std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }

    switch (query.kind) {
    case QueryKind::Select:
    case QueryKind::Insert:
    case QueryKind::Update:
    case QueryKind::Delete:
        break;
    default:
        return fail(error, "invalid query kind");
    }

    const Table* table = registry.find(query.table);
    if (table == nullptr) {
        return fail(error, "query table is not registered");
    }

    if (query.kind == QueryKind::Delete && !query.columns.empty()) {
        return fail(error, "delete query cannot have projected columns");
    }
    if ((query.kind == QueryKind::Insert ||
         query.kind == QueryKind::Update) &&
        query.columns.empty()) {
        return fail(error, "mutation query requires columns");
    }
    if (has_duplicates(query.columns)) {
        return fail(error, "query contains duplicate columns");
    }
    for (const std::string& column : query.columns) {
        if (!is_identifier(column) || !table_has_column(*table, column)) {
            return fail(error, "query column is not in the table: " + column);
        }
    }

    if (query.kind != QueryKind::Select &&
        (!query.order_by.empty() || query.limit.has_value())) {
        return fail(error, "sort and limit are supported only for select");
    }
    if ((query.kind == QueryKind::Update ||
         query.kind == QueryKind::Delete) &&
        query.filters.empty()) {
        return fail(error, "update and delete require at least one filter");
    }
    if (query.kind == QueryKind::Insert && !query.filters.empty()) {
        return fail(error, "insert query cannot have filters");
    }

    std::vector<std::string> sort_columns;
    sort_columns.reserve(query.order_by.size());
    for (const SortKey& key : query.order_by) {
        if (!is_identifier(key.column) ||
            !table_has_column(*table, key.column)) {
            return fail(error, "sort column is not in the table: " + key.column);
        }
        sort_columns.push_back(key.column);
    }
    if (has_duplicates(sort_columns)) {
        return fail(error, "query contains duplicate sort columns");
    }

    std::vector<std::uint32_t> parameter_indices;
    parameter_indices.reserve(query.filters.size());
    for (const QueryFilter& filter : query.filters) {
        if (!is_identifier(filter.column) ||
            !table_has_column(*table, filter.column)) {
            return fail(error, "filter column is not in the table: " +
                                   filter.column);
        }
        if (!is_valid_comparison(filter.comparison)) {
            return fail(error, "filter has an invalid comparison");
        }

        const bool needs_parameter =
            comparison_needs_parameter(filter.comparison);
        if (needs_parameter != filter.parameter_index.has_value()) {
            return fail(error, "filter parameter does not match comparison");
        }
        if (filter.parameter_index.has_value()) {
            parameter_indices.push_back(*filter.parameter_index);
        }
    }

    std::sort(parameter_indices.begin(), parameter_indices.end());
    for (std::size_t i = 0; i < parameter_indices.size(); ++i) {
        if (parameter_indices[i] != i) {
            return fail(error, "filter parameter indexes must be unique and contiguous");
        }
    }

    return true;
}

bool IntegrityReport::ok() const noexcept
{
    return issues.empty();
}

IntegrityReport check_integrity(
    const Schema& schema,
    const TableRegistry& registry,
    const TransactionJournal& journal)
{
    IntegrityReport report;
    std::string schema_error;
    if (!validate_schema(schema, &schema_error)) {
        report.issues.push_back("schema: " + schema_error);
    }

    if (schema.tables.size() != registry.tables().size()) {
        report.issues.push_back("schema and table registry have different sizes");
    }
    for (const Table& table : schema.tables) {
        const Table* registered = registry.find(table.name);
        if (registered == nullptr) {
            report.issues.push_back("schema table is not registered: " + table.name);
        } else if (*registered != table) {
            report.issues.push_back("registered table differs from schema: " +
                                    table.name);
        }
    }
    for (const Table& registered : registry.tables()) {
        const auto found = std::find_if(
            schema.tables.begin(),
            schema.tables.end(),
            [&registered](const Table& table) {
                return table.name == registered.name;
            });
        if (found == schema.tables.end()) {
            report.issues.push_back(
                "registered table is absent from schema: " + registered.name);
        }
    }

    std::uint64_t expected_id = 1;
    for (const JournalEntry& entry : journal.entries()) {
        if (entry.id == 0 || entry.id != expected_id) {
            report.issues.push_back(
                "journal ID sequence is invalid at ID " +
                std::to_string(entry.id));
        }
        if (expected_id != 0 &&
            expected_id != std::numeric_limits<std::uint64_t>::max()) {
            ++expected_id;
        } else {
            expected_id = 0;
        }

        if (entry.state != TransactionState::Open &&
            entry.state != TransactionState::Committed &&
            entry.state != TransactionState::RolledBack) {
            report.issues.push_back(
                "journal state is invalid at ID " + std::to_string(entry.id));
        }
        for (const std::string& intent : entry.intents) {
            if (intent.empty()) {
                report.issues.push_back(
                    "journal contains an empty intent at ID " +
                    std::to_string(entry.id));
            }
        }
    }

    return report;
}

} // namespace lumen::sqlstore
