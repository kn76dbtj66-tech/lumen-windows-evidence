#include "lumen/scripting/scripting.hpp"

#include <charconv>
#include <cctype>
#include <limits>
#include <utility>

namespace lumen::scripting {
namespace {

class Lexer {
public:
    explicit Lexer(std::string_view source) : source_(source) {}

    LexResult scan() {
        while (!at_end()) {
            const char c = peek();
            if (std::isspace(static_cast<unsigned char>(c)) != 0) {
                advance();
                continue;
            }
            if (c == '#') {
                while (!at_end() && peek() != '\n') {
                    advance();
                }
                continue;
            }

            const SourceLocation start = location();
            if (is_identifier_start(c)) {
                scan_identifier(start);
            } else if (is_digit(c)) {
                scan_integer(start);
            } else if (c == '"') {
                scan_string(start);
            } else {
                scan_punctuation(start);
            }
        }

        result_.tokens.push_back(Token{TokenKind::End, {}, 0, location()});
        return std::move(result_);
    }

private:
    static bool is_identifier_start(char c) {
        const auto value = static_cast<unsigned char>(c);
        return std::isalpha(value) != 0 || c == '_';
    }

    static bool is_identifier_part(char c) {
        const auto value = static_cast<unsigned char>(c);
        return std::isalnum(value) != 0 || c == '_';
    }

    static bool is_digit(char c) {
        return c >= '0' && c <= '9';
    }

    bool at_end() const { return position_ >= source_.size(); }

    char peek() const { return at_end() ? '\0' : source_[position_]; }

    char advance() {
        const char c = source_[position_++];
        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        return c;
    }

    SourceLocation location() const { return {line_, column_}; }

    void add_error(std::string message, SourceLocation where) {
        result_.errors.push_back({std::move(message), where});
    }

    void add_token(TokenKind kind, std::string text, SourceLocation where,
                   std::int64_t integer = 0) {
        result_.tokens.push_back(
            Token{kind, std::move(text), integer, where});
    }

    void scan_identifier(SourceLocation start) {
        const std::size_t begin = position_;
        while (!at_end() && is_identifier_part(peek())) {
            advance();
        }
        std::string text(source_.substr(begin, position_ - begin));
        TokenKind kind = TokenKind::Identifier;
        if (text == "let") {
            kind = TokenKind::Let;
        } else if (text == "repeat") {
            kind = TokenKind::Repeat;
        } else if (text == "intent") {
            kind = TokenKind::Intent;
        }
        add_token(kind, std::move(text), start);
    }

    void scan_integer(SourceLocation start) {
        const std::size_t begin = position_;
        while (!at_end() && is_digit(peek())) {
            advance();
        }

        const std::string text(source_.substr(begin, position_ - begin));
        std::int64_t value = 0;
        const char* first = source_.data() + begin;
        const char* last = source_.data() + position_;
        const auto parsed = std::from_chars(first, last, value);
        if (parsed.ec != std::errc{} || parsed.ptr != last) {
            add_error("integer literal is out of range", start);
            add_token(TokenKind::Invalid, text, start);
            return;
        }
        add_token(TokenKind::Integer, text, start, value);
    }

    void scan_string(SourceLocation start) {
        advance(); // opening quote
        std::string value;
        bool closed = false;
        bool malformed = false;

        while (!at_end()) {
            const char c = advance();
            if (c == '"') {
                closed = true;
                break;
            }
            if (c == '\n') {
                add_error("newline in string literal", start);
                malformed = true;
                break;
            }
            if (c != '\\') {
                value.push_back(c);
                continue;
            }
            if (at_end()) {
                break;
            }
            const char escaped = advance();
            switch (escaped) {
            case '"':
                value.push_back('"');
                break;
            case '\\':
                value.push_back('\\');
                break;
            case 'n':
                value.push_back('\n');
                break;
            case 't':
                value.push_back('\t');
                break;
            default:
                add_error("unsupported string escape", start);
                malformed = true;
                break;
            }
            if (malformed) {
                break;
            }
        }

        if (!closed && !malformed) {
            add_error("unterminated string literal", start);
            malformed = true;
        }
        add_token(malformed ? TokenKind::Invalid : TokenKind::String,
                  std::move(value), start);
    }

    void scan_punctuation(SourceLocation start) {
        const char c = advance();
        TokenKind kind = TokenKind::Invalid;
        switch (c) {
        case '=':
            kind = TokenKind::Equal;
            break;
        case '+':
            kind = TokenKind::Plus;
            break;
        case '-':
            kind = TokenKind::Minus;
            break;
        case '*':
            kind = TokenKind::Star;
            break;
        case '/':
            kind = TokenKind::Slash;
            break;
        case '(':
            kind = TokenKind::LeftParen;
            break;
        case ')':
            kind = TokenKind::RightParen;
            break;
        case '{':
            kind = TokenKind::LeftBrace;
            break;
        case '}':
            kind = TokenKind::RightBrace;
            break;
        case ',':
            kind = TokenKind::Comma;
            break;
        case ';':
            kind = TokenKind::Semicolon;
            break;
        default:
            add_error("unexpected character", start);
            add_token(TokenKind::Invalid, std::string(1, c), start);
            return;
        }
        add_token(kind, std::string(1, c), start);
    }

    std::string_view source_;
    std::size_t position_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
    LexResult result_;
};

class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

    ParseResult parse() {
        while (!check(TokenKind::End)) {
            Statement statement;
            if (!parse_statement(statement)) {
                break;
            }
            result_.program.statements.push_back(std::move(statement));
        }
        return std::move(result_);
    }

private:
    static constexpr std::size_t max_nesting = 64;
    static constexpr std::size_t max_expression_nodes = 2048;

    const Token& peek() const { return tokens_[current_]; }

    const Token& previous() const { return tokens_[current_ - 1]; }

    bool check(TokenKind kind) const { return peek().kind == kind; }

    bool match(TokenKind kind) {
        if (!check(kind)) {
            return false;
        }
        if (!check(TokenKind::End)) {
            ++current_;
        }
        return true;
    }

    const Token& advance() {
        if (!check(TokenKind::End)) {
            ++current_;
        }
        return previous();
    }

    bool consume(TokenKind kind, const char* message) {
        if (match(kind)) {
            return true;
        }
        add_error(message, peek().location);
        return false;
    }

    void add_error(std::string message, SourceLocation where) {
        result_.errors.push_back({std::move(message), where});
    }

    ExpressionPtr make_expression(ExpressionKind kind, SourceLocation where) {
        ++expression_nodes_;
        if (expression_nodes_ > max_expression_nodes) {
            add_error("expression node limit exceeded", where);
            return {};
        }
        auto expression = std::make_shared<Expression>();
        expression->kind = kind;
        expression->location = where;
        return expression;
    }

    bool parse_statement(Statement& output) {
        if (match(TokenKind::Let)) {
            output.kind = StatementKind::Let;
            output.location = previous().location;
            if (!check(TokenKind::Identifier)) {
                add_error("expected variable name after let", peek().location);
                return false;
            }
            output.name = advance().text;
            if (!consume(TokenKind::Equal, "expected '=' after variable name")) {
                return false;
            }
            output.first = parse_expression();
            return output.first &&
                   consume(TokenKind::Semicolon, "expected ';' after let");
        }

        if (match(TokenKind::Repeat)) {
            output.kind = StatementKind::Repeat;
            output.location = previous().location;
            if (nesting_ >= max_nesting) {
                add_error("script nesting limit exceeded", output.location);
                return false;
            }
            ++nesting_;
            output.first = parse_expression();
            if (!output.first ||
                !consume(TokenKind::LeftBrace, "expected '{' after repeat count")) {
                --nesting_;
                return false;
            }
            while (!check(TokenKind::RightBrace) && !check(TokenKind::End)) {
                Statement nested;
                if (!parse_statement(nested)) {
                    --nesting_;
                    return false;
                }
                output.body.push_back(std::move(nested));
            }
            const bool closed =
                consume(TokenKind::RightBrace, "expected '}' after repeat body");
            --nesting_;
            return closed;
        }

        if (match(TokenKind::Intent)) {
            output.kind = StatementKind::Intent;
            output.location = previous().location;
            if (!consume(TokenKind::LeftParen, "expected '(' after intent")) {
                return false;
            }
            output.first = parse_expression();
            if (!output.first ||
                !consume(TokenKind::Comma, "expected ',' between intent arguments")) {
                return false;
            }
            output.second = parse_expression();
            if (!output.second ||
                !consume(TokenKind::RightParen, "expected ')' after intent arguments")) {
                return false;
            }
            return consume(TokenKind::Semicolon, "expected ';' after intent");
        }

        if (match(TokenKind::Identifier)) {
            const Token variable = previous();
            output.kind = StatementKind::Assign;
            output.location = variable.location;
            output.name = variable.text;
            if (!consume(TokenKind::Equal, "expected '=' after variable name")) {
                return false;
            }
            output.first = parse_expression();
            return output.first &&
                   consume(TokenKind::Semicolon, "expected ';' after assignment");
        }

        add_error("expected let, repeat, intent, or assignment", peek().location);
        return false;
    }

    ExpressionPtr parse_expression() { return parse_additive(); }

    ExpressionPtr parse_additive() {
        ExpressionPtr expression = parse_multiplicative();
        while (expression && (match(TokenKind::Plus) || match(TokenKind::Minus))) {
            const Token operation = previous();
            ExpressionPtr right = parse_multiplicative();
            if (!right) {
                return {};
            }
            ExpressionPtr combined =
                make_expression(ExpressionKind::Binary, operation.location);
            if (!combined) {
                return {};
            }
            combined->binary_op = operation.kind == TokenKind::Plus
                                      ? BinaryOp::Add
                                      : BinaryOp::Subtract;
            combined->left = std::move(expression);
            combined->right = std::move(right);
            expression = std::move(combined);
        }
        return expression;
    }

    ExpressionPtr parse_multiplicative() {
        ExpressionPtr expression = parse_unary();
        while (expression && (match(TokenKind::Star) || match(TokenKind::Slash))) {
            const Token operation = previous();
            ExpressionPtr right = parse_unary();
            if (!right) {
                return {};
            }
            ExpressionPtr combined =
                make_expression(ExpressionKind::Binary, operation.location);
            if (!combined) {
                return {};
            }
            combined->binary_op = operation.kind == TokenKind::Star
                                      ? BinaryOp::Multiply
                                      : BinaryOp::Divide;
            combined->left = std::move(expression);
            combined->right = std::move(right);
            expression = std::move(combined);
        }
        return expression;
    }

    ExpressionPtr parse_unary() {
        if (match(TokenKind::Plus) || match(TokenKind::Minus)) {
            const Token operation = previous();
            ExpressionPtr operand = parse_unary();
            if (!operand) {
                return {};
            }
            ExpressionPtr expression =
                make_expression(ExpressionKind::Unary, operation.location);
            if (!expression) {
                return {};
            }
            expression->unary_op = operation.kind == TokenKind::Plus
                                       ? UnaryOp::Plus
                                       : UnaryOp::Negate;
            expression->left = std::move(operand);
            return expression;
        }
        return parse_primary();
    }

    ExpressionPtr parse_primary() {
        if (match(TokenKind::Integer)) {
            const Token token = previous();
            ExpressionPtr expression =
                make_expression(ExpressionKind::Integer, token.location);
            if (expression) {
                expression->literal = token.integer;
            }
            return expression;
        }
        if (match(TokenKind::String)) {
            const Token token = previous();
            ExpressionPtr expression =
                make_expression(ExpressionKind::String, token.location);
            if (expression) {
                expression->literal = token.text;
            }
            return expression;
        }
        if (match(TokenKind::Identifier)) {
            const Token token = previous();
            ExpressionPtr expression =
                make_expression(ExpressionKind::Variable, token.location);
            if (expression) {
                expression->name = token.text;
            }
            return expression;
        }
        if (match(TokenKind::LeftParen)) {
            const SourceLocation where = previous().location;
            if (nesting_ >= max_nesting) {
                add_error("script nesting limit exceeded", where);
                return {};
            }
            ++nesting_;
            ExpressionPtr expression = parse_expression();
            const bool closed =
                consume(TokenKind::RightParen, "expected ')' after expression");
            --nesting_;
            return closed ? expression : ExpressionPtr{};
        }

        add_error("expected an expression", peek().location);
        return {};
    }

    std::vector<Token> tokens_;
    std::size_t current_ = 0;
    std::size_t nesting_ = 0;
    std::size_t expression_nodes_ = 0;
    ParseResult result_;
};

bool is_forbidden(Capability capability) {
    switch (capability) {
    case Capability::Transmit:
    case Capability::Laser:
    case Capability::File:
    case Capability::Network:
        return true;
    case Capability::CreateIntent:
    case Capability::Suggest:
    case Capability::Preview:
        return false;
    }
    return true;
}

std::uint32_t capability_bit(Capability capability) {
    const auto index = static_cast<unsigned int>(capability);
    if (index >= 32U) {
        return 0;
    }
    return std::uint32_t{1} << index;
}

bool safe_intent_kind(std::string_view kind) {
    return kind == "cue" || kind == "set" || kind == "level" ||
           kind == "color" || kind == "parameter" || kind == "note";
}

bool checked_add(std::int64_t left, std::int64_t right, std::int64_t& output) {
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    if ((right > 0 && left > maximum - right) ||
        (right < 0 && left < minimum - right)) {
        return false;
    }
    output = left + right;
    return true;
}

bool checked_subtract(std::int64_t left, std::int64_t right,
                      std::int64_t& output) {
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    if ((right < 0 && left > maximum + right) ||
        (right > 0 && left < minimum + right)) {
        return false;
    }
    output = left - right;
    return true;
}

bool checked_multiply(std::int64_t left, std::int64_t right,
                      std::int64_t& output) {
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    if (left > 0) {
        if ((right > 0 && left > maximum / right) ||
            (right < 0 && right < minimum / left)) {
            return false;
        }
    } else if (left < 0) {
        if ((right > 0 && left < minimum / right) ||
            (right < 0 && left < maximum / right)) {
            return false;
        }
    }
    output = left * right;
    return true;
}

class Runner {
public:
    explicit Runner(const RunOptions& options) : options_(options) {}

    ExecutionResult execute(const Program& program) {
        bool success = true;
        for (const Statement& statement : program.statements) {
            if (!execute_statement(statement)) {
                success = false;
                break;
            }
        }
        result_.ok = success;
        return std::move(result_);
    }

private:
    void fail(std::string message, SourceLocation where) {
        if (result_.errors.empty()) {
            result_.errors.push_back({std::move(message), where});
        }
    }

    bool tick(SourceLocation where) {
        if (result_.steps >= options_.step_budget) {
            fail("step budget exhausted", where);
            return false;
        }
        ++result_.steps;
        return true;
    }

    bool evaluate(const ExpressionPtr& expression, Value& output) {
        if (!expression) {
            fail("invalid expression", {});
            return false;
        }
        if (!tick(expression->location)) {
            return false;
        }

        switch (expression->kind) {
        case ExpressionKind::Integer:
        case ExpressionKind::String:
            output = expression->literal;
            return true;
        case ExpressionKind::Variable: {
            const auto found = result_.variables.find(expression->name);
            if (found == result_.variables.end()) {
                fail("unknown variable: " + expression->name, expression->location);
                return false;
            }
            output = found->second;
            return true;
        }
        case ExpressionKind::Unary: {
            Value operand;
            if (!evaluate(expression->left, operand)) {
                return false;
            }
            const auto* integer = std::get_if<std::int64_t>(&operand);
            if (integer == nullptr) {
                fail("unary arithmetic requires an integer", expression->location);
                return false;
            }
            if (expression->unary_op == UnaryOp::Plus) {
                output = *integer;
                return true;
            }
            if (*integer == std::numeric_limits<std::int64_t>::min()) {
                fail("integer overflow", expression->location);
                return false;
            }
            output = -*integer;
            return true;
        }
        case ExpressionKind::Binary:
            return evaluate_binary(expression, output);
        }
        fail("unknown expression kind", expression->location);
        return false;
    }

    bool evaluate_binary(const ExpressionPtr& expression, Value& output) {
        Value left_value;
        Value right_value;
        if (!evaluate(expression->left, left_value) ||
            !evaluate(expression->right, right_value)) {
            return false;
        }

        if (expression->binary_op == BinaryOp::Add) {
            const auto* left_string = std::get_if<std::string>(&left_value);
            const auto* right_string = std::get_if<std::string>(&right_value);
            if (left_string != nullptr && right_string != nullptr) {
                output = *left_string + *right_string;
                return true;
            }
        }

        const auto* left = std::get_if<std::int64_t>(&left_value);
        const auto* right = std::get_if<std::int64_t>(&right_value);
        if (left == nullptr || right == nullptr) {
            fail("arithmetic requires integers (except string concatenation)",
                 expression->location);
            return false;
        }

        std::int64_t value = 0;
        bool valid = false;
        switch (expression->binary_op) {
        case BinaryOp::Add:
            valid = checked_add(*left, *right, value);
            break;
        case BinaryOp::Subtract:
            valid = checked_subtract(*left, *right, value);
            break;
        case BinaryOp::Multiply:
            valid = checked_multiply(*left, *right, value);
            break;
        case BinaryOp::Divide:
            if (*right == 0) {
                fail("division by zero", expression->location);
                return false;
            }
            if (*left == std::numeric_limits<std::int64_t>::min() && *right == -1) {
                fail("integer overflow", expression->location);
                return false;
            }
            value = *left / *right;
            valid = true;
            break;
        }
        if (!valid) {
            fail("integer overflow", expression->location);
            return false;
        }
        output = value;
        return true;
    }

    bool execute_statement(const Statement& statement) {
        if (!tick(statement.location)) {
            return false;
        }

        switch (statement.kind) {
        case StatementKind::Let: {
            Value value;
            if (!evaluate(statement.first, value)) {
                return false;
            }
            const auto inserted =
                result_.variables.emplace(statement.name, std::move(value));
            if (!inserted.second) {
                fail("variable already declared: " + statement.name,
                     statement.location);
                return false;
            }
            return true;
        }
        case StatementKind::Assign: {
            auto found = result_.variables.find(statement.name);
            if (found == result_.variables.end()) {
                fail("assignment to unknown variable: " + statement.name,
                     statement.location);
                return false;
            }
            Value value;
            if (!evaluate(statement.first, value)) {
                return false;
            }
            found->second = std::move(value);
            return true;
        }
        case StatementKind::Repeat:
            return execute_repeat(statement);
        case StatementKind::Intent:
            return execute_intent(statement);
        }
        fail("unknown statement kind", statement.location);
        return false;
    }

    bool execute_repeat(const Statement& statement) {
        Value count_value;
        if (!evaluate(statement.first, count_value)) {
            return false;
        }
        const auto* count = std::get_if<std::int64_t>(&count_value);
        if (count == nullptr || *count < 0) {
            fail("repeat count must be a non-negative integer", statement.location);
            return false;
        }

        for (std::int64_t iteration = 0; iteration < *count; ++iteration) {
            if (!tick(statement.location)) {
                return false;
            }
            for (const Statement& nested : statement.body) {
                if (!execute_statement(nested)) {
                    return false;
                }
            }
        }
        return true;
    }

    bool execute_intent(const Statement& statement) {
        if (!options_.permissions.permits(Capability::CreateIntent)) {
            fail("permission denied: create intent", statement.location);
            return false;
        }

        Value kind_value;
        Value payload;
        if (!evaluate(statement.first, kind_value) ||
            !evaluate(statement.second, payload)) {
            return false;
        }
        const auto* kind = std::get_if<std::string>(&kind_value);
        if (kind == nullptr || !safe_intent_kind(*kind)) {
            fail("intent kind is not in the demo-safe host API",
                 statement.location);
            return false;
        }
        result_.intents.push_back({*kind, std::move(payload)});
        return true;
    }

    const RunOptions& options_;
    ExecutionResult result_;
};

constexpr std::string_view script_header = "LUMEN-SCRIPT/1\n";

} // namespace

LexResult lex(std::string_view source) {
    return Lexer(source).scan();
}

ParseResult parse_script(std::string_view source) {
    LexResult lexical = lex(source);
    if (!lexical.ok()) {
        ParseResult result;
        result.errors = std::move(lexical.errors);
        return result;
    }
    return Parser(std::move(lexical.tokens)).parse();
}

Permissions Permissions::demo_safe() {
    Permissions permissions;
    permissions.grant(Capability::CreateIntent);
    permissions.grant(Capability::Suggest);
    permissions.grant(Capability::Preview);
    return permissions;
}

bool Permissions::grant(Capability capability) noexcept {
    if (is_forbidden(capability)) {
        return false;
    }
    const std::uint32_t bit = capability_bit(capability);
    if (bit == 0) {
        return false;
    }
    mask_ |= bit;
    return true;
}

void Permissions::revoke(Capability capability) noexcept {
    const std::uint32_t bit = capability_bit(capability);
    if (bit != 0) {
        mask_ &= ~bit;
    }
}

bool Permissions::permits(Capability capability) const noexcept {
    if (is_forbidden(capability)) {
        return false;
    }
    const std::uint32_t bit = capability_bit(capability);
    return bit != 0 && (mask_ & bit) != 0;
}

ExecutionResult run(const Program& program, const RunOptions& options) {
    return Runner(options).execute(program);
}

std::string encode_script(std::string_view source) {
    std::string encoded(script_header);
    encoded.append(source.data(), source.size());
    return encoded;
}

CodecResult decode_script(std::string_view encoded) {
    CodecResult result;
    if (!encoded.starts_with(script_header)) {
        result.error = "invalid or unsupported script encoding";
        return result;
    }
    result.source.assign(encoded.substr(script_header.size()));
    result.ok = true;
    return result;
}

} // namespace lumen::scripting
