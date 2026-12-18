#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::sqlstore {

// Deterministic in-memory storage model. It performs no SQLite I/O.
enum class ColumnType : std::uint8_t {
    Integer,
    Real,
    Text,
    Blob,
    Boolean
};

struct Column {
    std::string name;
    ColumnType type = ColumnType::Text;
    bool nullable = true;
    bool primary_key = false;
    bool unique = false;

    bool operator==(const Column&) const = default;
};

struct Table {
    std::string name;
    std::vector<Column> columns;

    bool operator==(const Table&) const = default;
};

struct Schema {
    std::uint32_t version = 0;
    std::vector<Table> tables;

    bool operator==(const Schema&) const = default;
};

bool validate_schema(const Schema& schema, std::string* error = nullptr);

// Encodes the schema as a deterministic, versioned text format.
bool encode_schema(
    const Schema& schema,
    std::string& encoded,
    std::string* error = nullptr);

// Decodes the format produced by encode_schema.
bool decode_schema(
    std::string_view encoded,
    Schema& schema,
    std::string* error = nullptr);

struct Migration {
    std::uint32_t from_version = 0;
    std::uint32_t to_version = 0;
    Schema target_schema;

    bool operator==(const Migration&) const = default;
};

// Selects a unique, contiguous migration chain. This plans only; it does not
// apply migrations or modify storage.
bool plan_migrations(
    std::uint32_t current_version,
    std::uint32_t target_version,
    const std::vector<Migration>& migrations,
    std::vector<Migration>& plan,
    std::string* error = nullptr);

class TableRegistry {
public:
    bool add(Table table, std::string* error = nullptr);
    const Table* find(std::string_view name) const noexcept;
    const std::vector<Table>& tables() const noexcept;

private:
    std::vector<Table> tables_;
};

enum class TransactionState : std::uint8_t {
    Open,
    Committed,
    RolledBack
};

struct JournalEntry {
    std::uint64_t id = 0;
    TransactionState state = TransactionState::Open;
    std::vector<std::string> intents;

    bool operator==(const JournalEntry&) const = default;
};

class TransactionJournal {
public:
    // Returns 0 if the monotonically increasing ID space is exhausted.
    std::uint64_t begin();
    bool append(
        std::uint64_t id,
        std::string intent,
        std::string* error = nullptr);
    bool commit(std::uint64_t id, std::string* error = nullptr);
    bool rollback(std::uint64_t id, std::string* error = nullptr);

    const std::vector<JournalEntry>& entries() const noexcept;

private:
    bool finish(
        std::uint64_t id,
        TransactionState state,
        std::string* error);

    std::uint64_t next_id_ = 1;
    std::vector<JournalEntry> entries_;
};

enum class QueryKind : std::uint8_t {
    Select,
    Insert,
    Update,
    Delete
};

enum class Comparison : std::uint8_t {
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    IsNull,
    IsNotNull
};

struct QueryFilter {
    std::string column;
    Comparison comparison = Comparison::Equal;
    std::optional<std::uint32_t> parameter_index;
};

struct SortKey {
    std::string column;
    bool ascending = true;
};

struct QueryPlan {
    QueryKind kind = QueryKind::Select;
    std::string table;

    // An empty projection means all columns for SELECT.
    std::vector<std::string> columns;
    std::vector<QueryFilter> filters;
    std::vector<SortKey> order_by;
    std::optional<std::uint64_t> limit;
};

// Validates a declarative query plan. No SQL is generated or executed.
bool validate_query_plan(
    const QueryPlan& query,
    const TableRegistry& registry,
    std::string* error = nullptr);

struct IntegrityReport {
    std::vector<std::string> issues;

    bool ok() const noexcept;
};

IntegrityReport check_integrity(
    const Schema& schema,
    const TableRegistry& registry,
    const TransactionJournal& journal);

} // namespace lumen::sqlstore
