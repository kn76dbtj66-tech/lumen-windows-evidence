#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lumen::scripting {

struct SourceLocation {
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Diagnostic {
    std::string message;
    SourceLocation location;
};

enum class TokenKind {
    End,
    Invalid,
    Identifier,
    Integer,
    String,
    Let,
    Repeat,
    Intent,
    Equal,
    Plus,
    Minus,
    Star,
    Slash,
    LeftParen,
    RightParen,
    LeftBrace,
    RightBrace,
    Comma,
    Semicolon
};

struct Token {
    TokenKind kind = TokenKind::Invalid;
    std::string text;
    std::int64_t integer = 0;
    SourceLocation location;
};

struct LexResult {
    std::vector<Token> tokens;
    std::vector<Diagnostic> errors;

    bool ok() const noexcept { return errors.empty(); }
};

using Value = std::variant<std::int64_t, std::string>;

enum class ExpressionKind { Integer, String, Variable, Unary, Binary };
enum class UnaryOp { Plus, Negate };
enum class BinaryOp { Add, Subtract, Multiply, Divide };

struct Expression;
using ExpressionPtr = std::shared_ptr<Expression>;

struct Expression {
    ExpressionKind kind = ExpressionKind::Integer;
    SourceLocation location;
    Value literal = std::int64_t{0};
    std::string name;
    UnaryOp unary_op = UnaryOp::Plus;
    BinaryOp binary_op = BinaryOp::Add;
    ExpressionPtr left;
    ExpressionPtr right;
};

enum class StatementKind { Let, Assign, Repeat, Intent };

struct Statement {
    StatementKind kind = StatementKind::Let;
    SourceLocation location;
    std::string name;
    ExpressionPtr first;
    ExpressionPtr second;
    std::vector<Statement> body;
};

struct Program {
    std::vector<Statement> statements;
};

struct ParseResult {
    Program program;
    std::vector<Diagnostic> errors;

    bool ok() const noexcept { return errors.empty(); }
};

LexResult lex(std::string_view source);
ParseResult parse_script(std::string_view source);

enum class Capability : std::uint8_t {
    CreateIntent,
    Suggest,
    Preview,
    Transmit,
    Laser,
    File,
    Network
};

class Permissions {
public:
    Permissions() = default;

    static Permissions demo_safe();
    bool grant(Capability capability) noexcept;
    void revoke(Capability capability) noexcept;
    bool permits(Capability capability) const noexcept;

private:
    std::uint32_t mask_ = 0;
};

struct Intent {
    std::string kind;
    Value payload;
};

struct RunOptions {
    std::size_t step_budget = 10000;
    Permissions permissions = Permissions::demo_safe();
};

struct ExecutionResult {
    bool ok = false;
    std::size_t steps = 0;
    std::map<std::string, Value> variables;
    std::vector<Intent> intents;
    std::vector<Diagnostic> errors;
};

ExecutionResult run(const Program& program, const RunOptions& options = {});

struct CodecResult {
    bool ok = false;
    std::string source;
    std::string error;
};

std::string encode_script(std::string_view source);
CodecResult decode_script(std::string_view encoded);

} // namespace lumen::scripting
