// ============================================================================
// FM Engine — FM Script: English-like Scripting Language (Step 22)
// ----------------------------------------------------------------------------
// A lightweight, English-like scripting language that compiles to C++ source
// code. The user writes simple imperative statements in English; the backend
// lexes, parses, and generates C++ that calls the FM Native (GameScene) API.
//
//   Lexer  -> tokens (keywords, identifiers, numbers, strings, punctuation)
//   Parser -> AST (statements)
//   CodeGen -> C++ source string (compiled by the normal build system)
//
// Example FM Script:
//   start engine
//   create node "player"
//   set position 10 0 0
//   set velocity 0 5 0
//   start run
//
// Generates C++:
//   scene.start();
//   auto* player = scene.createGameObject("player");
//   player->setPosition(fm::Vec3(10, 0, 0));
//   player->setVelocity(fm::Vec3(0, 5, 0));
//   scene.start();
//
// Design notes:
//   * The AST is owned by a ScriptCompiler (unique_ptr) — no leaks.
//   * Generated C++ is returned as a std::string (the caller writes it to
//     a file and the build system compiles it).
//   * Autocomplete: lex partial input, parse with error recovery, and
//     suggest the next valid tokens from the grammar.
//   * No runtime interpreter — the output is C++ that the compiler builds.
//     This gives full performance and type safety at the cost of requiring
//     a recompile after script changes (matching the "export" workflow).
// ============================================================================
#pragma once

#include <core/Logger.h>

#include <memory>
#include <string>
#include <vector>
#include <unordered_set>
#include <cctype>
#include <cctype>
#include <cstdio>
#include <string>

namespace fm {

// ============================================================================
// Token types
// ============================================================================
enum class TokenType {
    Keyword,      // start, stop, create, set, get, run, if, then, end...
    Identifier,   // player, node, position...
    Number,       // 10, 0, 3.14
    String,       // "player", "level_1"
    Punctuation,  // ( ) , :
    Operator,     // + - * /
    Newline,
    Eof,
};

struct Token {
    TokenType type;
    std::string text;
    std::size_t line = 0;
    std::size_t column = 0;

    Token(TokenType t, std::string txt, std::size_t ln, std::size_t col)
        : type(t), text(std::move(txt)), line(ln), column(col) {}
};

// ============================================================================
// AST
// ============================================================================
struct ScriptError {
    std::size_t line = 0;
    std::string message;
};

struct FuncDef;

// Statement types
struct Stmt {
    enum class Type { Start, Stop, Create, Set, Get, Run, If, SetVar,
                      Repeat, While, Return, Print, Array,
                      Break, Continue, Elif,
                      Class, Switch, For, New };
    Type type;
    // Common fields
    std::string identifier;     // node name, object name, property, or var name
    std::vector<std::string> args; // string arguments (node names)
    std::vector<float> numbers;    // numeric arguments
    // If statement: condition identifier + value (legacy) or expression
    std::string conditionVar;
    float conditionValue = 0.0f;
    std::unique_ptr<struct Expr> conditionExpr;
    std::vector<std::unique_ptr<Stmt>> thenBody;
    std::vector<std::unique_ptr<Stmt>> elseBody;
    // SetVar statement: variable name + assignment expression
    std::string varName;
    std::unique_ptr<struct Expr> expr;
    // Compound assignment: "+=", "-=", "*=", "/="
    std::string compoundOp;
    // Repeat loop: repeat count + body statement
    int repeatCount = 0;
    std::vector<std::unique_ptr<Stmt>> repeatBody;
    // While loop: condition expression + body statement
    std::unique_ptr<struct Expr> whileCond;
    std::vector<std::unique_ptr<Stmt>> whileBody;
    // Class statement: class name, parent class (extends), body statements
    std::string className;
    std::string parentClass;
    std::vector<std::unique_ptr<Stmt>> classBody;
    std::vector<std::unique_ptr<FuncDef>> classMethods;
    // Switch statement: switch expression + case list
    std::unique_ptr<struct Expr> switchExpr;
    std::vector<std::unique_ptr<Stmt>> switchBody;  // case/default blocks
    // For loop: loop variable name, start/end expressions, body
    std::string forVar;
    std::unique_ptr<struct Expr> forStart;
    std::unique_ptr<struct Expr> forEnd;
    std::vector<std::unique_ptr<Stmt>> forBody;
    // New statement: instantiate a class
    std::string newClassName;
    std::string newVarName;
    // Return statement: optional expression
    std::unique_ptr<struct Expr> returnExpr;
    // Print statement: expression to print
    std::unique_ptr<struct Expr> printExpr;
    // Array statement: array name + optional index + value/expression
    std::string arrayName;
    std::unique_ptr<struct Expr> arrayIndex;
    std::unique_ptr<struct Expr> arrayValue;

    Stmt(Type t) : type(t) {}
};

// Expression: a number, a variable reference, or a binary operation.
struct Expr {
    enum class Kind { Number, Variable, Binary, Call, String };
    Kind kind;
    float number = 0.0f;          // for Kind::Number
    std::string strValue;         // for Kind::String
    std::string variable;         // for Kind::Variable
    std::string op;               // for Kind::Binary: + - * / < > <= >= == != && ||
    std::unique_ptr<Expr> left;   // for Kind::Binary
    std::unique_ptr<Expr> right;  // for Kind::Binary
    std::string callName;               // for Kind::Call
    std::vector<std::unique_ptr<Expr>> callArgs;  // for Kind::Call

    Expr() = default;
    explicit Expr(Kind k) : kind(k) {}
    Expr(Kind k, std::string o) : kind(k), op(std::move(o)) {}

    bool isString() const { return kind == Kind::String; }
};

struct FuncDef {
    std::string name;
    std::vector<std::string> params;
    std::vector<std::unique_ptr<Stmt>> body;
};

struct ClassDef {
    std::string name;
    std::string parent;
    std::vector<std::unique_ptr<FuncDef>> methods;
};

struct Script {
    std::vector<std::unique_ptr<FuncDef>> functions;
    std::vector<std::unique_ptr<ClassDef>> classes;
    std::vector<std::unique_ptr<Stmt>> statements;
    std::vector<ScriptError> errors;
};

// ============================================================================
// Lexer
// ============================================================================
class Lexer {
public:
    explicit Lexer(std::string source) : src_(std::move(source)) {}

    std::vector<Token> tokenize();

private:
    std::string src_;
    std::size_t pos_ = 0;
    std::size_t line_ = 1;
    std::size_t col_ = 1;

    bool atEnd() const { return pos_ >= src_.size(); }
    char peek(std::size_t ahead = 0) const {
        if (pos_ + ahead >= src_.size()) return '\0';
        return src_[pos_ + ahead];
    }
    void advance() {
        if (src_[pos_] == '\n') { ++line_; col_ = 1; }
        else { ++col_; }
        ++pos_;
    }
    bool isKeyword(const std::string& w) const {
        // Check if the word at pos_ matches a keyword
        return w == src_.substr(pos_, w.size());
    }
    // Check that the char after the word is not an identifier char
    bool wordBoundary(std::size_t after) const {
        std::size_t p = pos_ + after;
        if (p >= src_.size()) return true;
        char c = src_[p];
        return !(std::isalnum(static_cast<unsigned char>(c)) || c == '_');
    }
};

// ============================================================================
// Parser
// ============================================================================
class Parser {
public:
    explicit Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

    Script parse();

private:
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;

    const Token& peek() const { return tokens_[pos_]; }
    const Token& peek(std::size_t ahead) const {
        std::size_t i = pos_ + ahead;
        return i < tokens_.size() ? tokens_[i] : tokens_.back();
    }
    Token advance() {
        Token t = tokens_[pos_];
        if (pos_ + 1 < tokens_.size()) ++pos_;
        return t;
    }
    bool atEnd() const { return peek().type == TokenType::Eof; }
    bool match(TokenType type) {
        if (peek().type == type) { advance(); return true; }
        return false;
    }
    bool checkKeyword(const std::string& kw) {
        return peek().type == TokenType::Keyword && peek().text == kw;
    }
    bool acceptKeyword(const std::string& kw) {
        if (checkKeyword(kw)) { advance(); return true; }
        return false;
    }

    std::unique_ptr<Stmt> parseStatement();
    std::unique_ptr<Stmt> parseIf();
    std::unique_ptr<Stmt> parseLoop();
    std::unique_ptr<Stmt> parseSwitch();
    std::unique_ptr<Stmt> parseFor();
    std::unique_ptr<Stmt> parseClass();
    std::vector<std::unique_ptr<Stmt>> parseBlock();
    std::vector<std::unique_ptr<Stmt>> parseSwitchBlock();
    std::unique_ptr<FuncDef> parseFuncDef();
    std::unique_ptr<Stmt> parseSimple();
    std::vector<std::string> parseStringArgs();
    std::vector<float> parseNumbers();
    std::vector<std::string> parseParams();

    // Expression parsing (full precedence: || && comparison + - * /)
    std::unique_ptr<Expr> parseExpression();
    std::unique_ptr<Expr> parseLogicalOr();
    std::unique_ptr<Expr> parseLogicalAnd();
    std::unique_ptr<Expr> parseComparison();
    std::unique_ptr<Expr> parseTerm();
    std::unique_ptr<Expr> parseFactor();
};

// ============================================================================
// Code Generator — AST -> C++ source
// ============================================================================
class CodeGen {
public:
    explicit CodeGen(const Script& script) : script_(script) {}

    std::string generate();

private:
    const Script& script_;
    std::string currentVar_;  // most recently created/got node variable

    void genStmt(const Stmt& stmt, std::string& out);
    void genFunc(const FuncDef& func, std::string& out);
    void genClass(const Stmt& classStmt, std::string& out);
    std::string genVec3(const std::vector<float>& nums) const;
    std::string genExpr(const Expr& expr) const;
};

// ============================================================================
// ScriptCompiler — orchestrates lex -> parse -> generate
// ============================================================================
class ScriptCompiler {
public:
    // Compile FM Script source to C++ source. Returns true on success.
    // On failure, errors are populated.
    bool compile(const std::string& source);

    // The generated C++ source (valid after a successful compile).
    const std::string& cppSource() const { return cppSource_; }

    // Errors from the last compile attempt.
    const std::vector<ScriptError>& errors() const { return errors_; }

    // The parsed AST (owned; valid after compile).
    const Script& ast() const { return ast_; }

    // Suggest next tokens for autocomplete. Takes partial input and a
    // cursor position, returns candidate completions.
    std::vector<std::string> suggest(const std::string& partial,
                                     std::size_t cursorPos);

private:
    Script ast_;
    std::string cppSource_;
    std::vector<ScriptError> errors_;
};

// ============================================================================
// Implementation
// ============================================================================

inline std::vector<Token> Lexer::tokenize() {
    static const std::vector<std::string> keywords = {
        "start", "stop", "create", "set", "get", "run",
        "if", "then", "else", "end",
        "repeat", "while", "func", "return",
        "print", "array", "length",
        "break", "continue", "elif", "delta",
        "class", "extends", "new",
        "switch", "case", "default",
        "for", "from", "to"
    };
    std::vector<Token> tokens;

    while (!atEnd()) {
        char c = peek();

        // Whitespace
        if (c == ' ' || c == '\t' || c == '\r') { advance(); continue; }

        // Newline
        if (c == '\n') {
            tokens.push_back(Token(TokenType::Newline, "\n", line_, col_));
            advance();
            continue;
        }

        // Comments (// to end of line)
        if (c == '/' && peek(1) == '/') {
            while (!atEnd() && peek() != '\n') advance();
            continue;
        }

        // String literal
        if (c == '"') {
            std::size_t startLine = line_, startCol = col_;
            advance(); // skip opening quote
            std::string value;
            while (!atEnd() && peek() != '"') {
                value.push_back(peek());
                advance();
            }
            if (!atEnd()) advance(); // skip closing quote
            tokens.push_back(Token(TokenType::String, value, startLine, startCol));
            continue;
        }

        // Number
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '-' && std::isdigit(static_cast<unsigned char>(peek(1))))) {
            std::size_t startLine = line_, startCol = col_;
            std::string value;
            if (c == '-') { value.push_back(c); advance(); }
            while (!atEnd() &&
                   (std::isdigit(static_cast<unsigned char>(peek())) ||
                    peek() == '.')) {
                value.push_back(peek());
                advance();
            }
            tokens.push_back(Token(TokenType::Number, value, startLine, startCol));
            continue;
        }

        // Identifier or keyword
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::size_t startLine = line_, startCol = col_;
            std::string word;
            while (!atEnd() &&
                   (std::isalnum(static_cast<unsigned char>(peek())) ||
                    peek() == '_')) {
                word.push_back(peek());
                advance();
            }
            // Check if keyword
            bool isKw = false;
            for (const auto& kw : keywords) {
                if (word == kw) { isKw = true; break; }
            }
            tokens.push_back(Token(isKw ? TokenType::Keyword : TokenType::Identifier,
                                   word, startLine, startCol));
            continue;
        }

        // Punctuation
        if (c == '(' || c == ')' || c == ',' || c == ':' ||
            c == '[' || c == ']') {
            tokens.push_back(Token(TokenType::Punctuation, std::string(1, c),
                                   line_, col_));
            advance();
            continue;
        }

        // Multi-char operators: <= >= == != && ||
        if (c == '<' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "<=", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '>' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, ">=", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '=' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "==", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '!' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "!=", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '&' && peek(1) == '&') {
            tokens.push_back(Token(TokenType::Operator, "&&", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '|' && peek(1) == '|') {
            tokens.push_back(Token(TokenType::Operator, "||", line_, col_));
            advance(); advance();
            continue;
        }

        // Compound assignment operators: += -= *= /=
        if (c == '+' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "+=", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '-' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "-=", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '*' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "*=", line_, col_));
            advance(); advance();
            continue;
        }
        if (c == '/' && peek(1) == '=') {
            tokens.push_back(Token(TokenType::Operator, "/=", line_, col_));
            advance(); advance();
            continue;
        }

        // Single-char operators: + - * / < >
        if (c == '+' || c == '-' || c == '*' || c == '/' ||
            c == '<' || c == '>') {
            tokens.push_back(Token(TokenType::Operator, std::string(1, c),
                                   line_, col_));
            advance();
            continue;
        }

        // Unknown character — skip with a warning
        advance();
    }

    tokens.push_back(Token(TokenType::Eof, "", line_, col_));
    return tokens;
}

inline Script Parser::parse() {
    Script script;
    // Skip leading newlines
    while (match(TokenType::Newline)) {}

    while (!atEnd()) {
        // Skip blank lines between statements
        while (match(TokenType::Newline)) {}
        if (atEnd()) break;

        // Function definition at top level
        if (checkKeyword("func")) {
            auto func = parseFuncDef();
            if (!func) {
                script.errors.push_back({peek().line, "expected function definition"});
                while (!atEnd() && peek().type != TokenType::Newline &&
                       peek().type != TokenType::Eof) advance();
                continue;
            }
            script.functions.push_back(std::move(func));
            match(TokenType::Newline);
            continue;
        }

        // Class definition at top level
        if (checkKeyword("class")) {
            auto classStmt = parseClass();
            if (!classStmt) {
                script.errors.push_back({peek().line, "expected class definition"});
                while (!atEnd() && peek().type != TokenType::Newline &&
                       peek().type != TokenType::Eof) advance();
                continue;
            }
            // Extract ClassDef from the Stmt
            auto classDef = std::make_unique<ClassDef>();
            classDef->name = classStmt->className;
            classDef->parent = classStmt->parentClass;
            for (const auto& bodyStmt : classStmt->classBody) {
                if (bodyStmt->type == Stmt::Type::Class && bodyStmt->className.size() > 0 &&
                    bodyStmt->classBody.size() == 1 &&
                    bodyStmt->classBody[0]->identifier.empty() &&
                    bodyStmt->classBody[0]->varName.empty()) {
                    // This is a method wrapper — extract the FuncDef
                    // The FuncDef is stored as a statement in classBody[0]
                    // Actually, we stored FuncDef as classBody[0] directly.
                    // Let me check: in parseClass, methodStmt->classBody.push_back(std::move(func))
                    // So classBody[0] is a FuncDef (unique_ptr<FuncDef>).
                    // But classBody is vector<unique_ptr<Stmt>>...
                    // We need to handle this differently.
                }
            }
            // For now, keep the class Stmt in the statement list and let
            // CodeGen handle it directly. We also register a ClassDef for
            // variable collection purposes.
            classDef->name = classStmt->className;
            classDef->parent = classStmt->parentClass;
            script.classes.push_back(std::move(classDef));
            script.statements.push_back(std::move(classStmt));
            match(TokenType::Newline);
            continue;
        }

        auto stmt = parseStatement();
        if (!stmt) {
            script.errors.push_back({peek().line, "expected statement, got " + peek().text});
            // Skip to next newline to recover
            while (!atEnd() && peek().type != TokenType::Newline &&
                   peek().type != TokenType::Eof) advance();
            continue;
        }
        script.statements.push_back(std::move(stmt));

        // Skip trailing newline
        match(TokenType::Newline);
    }
    return script;
}

inline std::unique_ptr<Stmt> Parser::parseStatement() {
    if (checkKeyword("if")) return parseIf();
    if (checkKeyword("repeat") || checkKeyword("while")) return parseLoop();
    if (checkKeyword("switch")) return parseSwitch();
    if (checkKeyword("for")) return parseFor();
    if (checkKeyword("class")) return parseClass();
    if (acceptKeyword("break")) {
        return std::make_unique<Stmt>(Stmt::Type::Break);
    }
    if (acceptKeyword("continue")) {
        return std::make_unique<Stmt>(Stmt::Type::Continue);
    }
    return parseSimple();
}

inline std::unique_ptr<Stmt> Parser::parseIf() {
    auto stmt = std::make_unique<Stmt>(Stmt::Type::If);
    acceptKeyword("if");

    // Legacy: if <identifier> <number>  →  if (var > value)
    if (peek().type == TokenType::Identifier &&
        peek(1).type == TokenType::Number) {
        stmt->conditionVar = advance().text;
        stmt->conditionValue = std::stof(advance().text);
    } else {
        // if <expr> then ...  — expression can be a comparison
        stmt->conditionExpr = parseExpression();
        if (!stmt->conditionExpr) {
            return nullptr;
        }
    }

    // "then" may be on the same line or the next line.
    while (match(TokenType::Newline)) {}
    if (!acceptKeyword("then")) {
        return nullptr;
    }
    while (match(TokenType::Newline)) {}

    stmt->thenBody = parseBlock();

    // Handle elif chain (elif comes before final else)
    while (match(TokenType::Newline)) {}
    while (checkKeyword("elif")) {
        auto elifStmt = std::make_unique<Stmt>(Stmt::Type::Elif);
        advance(); // skip "elif"
        // Legacy: elif var value, or expression
        if (peek().type == TokenType::Identifier &&
            peek(1).type == TokenType::Number) {
            elifStmt->conditionVar = advance().text;
            elifStmt->conditionValue = std::stof(advance().text);
        } else {
            elifStmt->conditionExpr = parseExpression();
            if (!elifStmt->conditionExpr) return nullptr;
        }
        while (match(TokenType::Newline)) {}
        if (!acceptKeyword("then")) {
            return nullptr;
        }
        while (match(TokenType::Newline)) {}
        elifStmt->thenBody = parseBlock();
        stmt->elseBody.push_back(std::move(elifStmt));
        while (match(TokenType::Newline)) {}
    }

    // Final else (after all elifs)
    while (match(TokenType::Newline)) {}
    if (acceptKeyword("else")) {
        while (match(TokenType::Newline)) {}
        // Use a separate container for the final else body
        // Store as a regular statement in elseBody (non-Elif type)
        auto elseStmt = std::make_unique<Stmt>(Stmt::Type::If);
        elseStmt->type = Stmt::Type::If; // marker for final else
        elseStmt->thenBody = parseBlock();
        stmt->elseBody.push_back(std::move(elseStmt));
    }

    while (match(TokenType::Newline)) {}
    acceptKeyword("end");
    return stmt;
}

inline std::vector<std::unique_ptr<Stmt>> Parser::parseBlock() {
    // Parse statements until "end", "elif", "else", "case", or "default" keyword
    std::vector<std::unique_ptr<Stmt>> block;
    while (!atEnd() && !checkKeyword("end") && !checkKeyword("elif") &&
           !checkKeyword("else") && !checkKeyword("case") && !checkKeyword("default")) {
        if (match(TokenType::Newline)) continue;
        if (atEnd()) break;
        auto stmt = parseStatement();
        if (!stmt) {
            while (!atEnd() && peek().type != TokenType::Newline &&
                   peek().type != TokenType::Eof && !checkKeyword("end")) advance();
            continue;
        }
        block.push_back(std::move(stmt));
        match(TokenType::Newline);
    }
    return block;
}

inline std::unique_ptr<Stmt> Parser::parseLoop() {
    if (acceptKeyword("repeat")) {
        // repeat <count> <body> end
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Repeat);
        if (peek().type != TokenType::Number) return nullptr;
        stmt->repeatCount = static_cast<int>(std::stof(advance().text));
        while (match(TokenType::Newline)) {}
        stmt->repeatBody = parseBlock();
        while (match(TokenType::Newline)) {}
        acceptKeyword("end");
        return stmt;
    }

    if (acceptKeyword("while")) {
        // while <expr> <body> end  — expr is a comparison or logical expression
        auto stmt = std::make_unique<Stmt>(Stmt::Type::While);
        stmt->whileCond = parseExpression();
        if (!stmt->whileCond) return nullptr;

        while (match(TokenType::Newline)) {}
        stmt->whileBody = parseBlock();
        while (match(TokenType::Newline)) {}
        acceptKeyword("end");
        return stmt;
    }

    return nullptr;
}

inline std::unique_ptr<Stmt> Parser::parseSwitch() {
    // switch <expr> then <case>: <body> ... <default>: <body> end
    acceptKeyword("switch");
    auto stmt = std::make_unique<Stmt>(Stmt::Type::Switch);
    stmt->switchExpr = parseExpression();
    if (!stmt->switchExpr) return nullptr;

    while (match(TokenType::Newline)) {}
    if (!acceptKeyword("then")) return nullptr;
    while (match(TokenType::Newline)) {}

    stmt->switchBody = parseSwitchBlock();
    while (match(TokenType::Newline)) {}
    acceptKeyword("end");
    return stmt;
}

inline std::vector<std::unique_ptr<Stmt>> Parser::parseSwitchBlock() {
    // Parse case/default blocks until "end"
    std::vector<std::unique_ptr<Stmt>> blocks;
    while (!atEnd() && !checkKeyword("end")) {
        if (match(TokenType::Newline)) continue;
        if (atEnd()) break;

        if (acceptKeyword("case")) {
            // case <number> : <body>
            auto caseStmt = std::make_unique<Stmt>(Stmt::Type::If);
            if (peek().type != TokenType::Number) return blocks;
            caseStmt->conditionValue = std::stof(advance().text);
            if (peek().type != TokenType::Punctuation || peek().text != ":") {
                return blocks;
            }
            advance(); // skip ":"
            while (match(TokenType::Newline)) {}
            caseStmt->thenBody = parseBlock();
            blocks.push_back(std::move(caseStmt));
        } else if (acceptKeyword("default")) {
            // default : <body>
            auto defaultStmt = std::make_unique<Stmt>(Stmt::Type::If);
            defaultStmt->type = Stmt::Type::Elif; // marker: this is the default case
            defaultStmt->conditionValue = -999999.0f; // sentinel
            if (peek().type != TokenType::Punctuation || peek().text != ":") {
                return blocks;
            }
            advance(); // skip ":"
            while (match(TokenType::Newline)) {}
            defaultStmt->thenBody = parseBlock();
            blocks.push_back(std::move(defaultStmt));
        } else {
            break;
        }
        while (match(TokenType::Newline)) {}
    }
    return blocks;
}

inline std::unique_ptr<Stmt> Parser::parseFor() {
    // for <var> from <start> to <end> <body> end
    acceptKeyword("for");
    auto stmt = std::make_unique<Stmt>(Stmt::Type::For);
    if (peek().type != TokenType::Identifier) return nullptr;
    stmt->forVar = advance().text;
    if (!acceptKeyword("from")) return nullptr;
    stmt->forStart = parseExpression();
    if (!stmt->forStart) return nullptr;
    if (!acceptKeyword("to")) return nullptr;
    stmt->forEnd = parseExpression();
    if (!stmt->forEnd) return nullptr;

    while (match(TokenType::Newline)) {}
    stmt->forBody = parseBlock();
    while (match(TokenType::Newline)) {}
    acceptKeyword("end");
    return stmt;
}

inline std::unique_ptr<Stmt> Parser::parseClass() {
    // class <Name> [extends <Parent>] then <methods> end
    acceptKeyword("class");
    auto stmt = std::make_unique<Stmt>(Stmt::Type::Class);
    if (peek().type != TokenType::Identifier) return nullptr;
    stmt->className = advance().text;

    if (acceptKeyword("extends")) {
        if (peek().type != TokenType::Identifier) return nullptr;
        stmt->parentClass = advance().text;
    }

    while (match(TokenType::Newline)) {}
    if (!acceptKeyword("then")) return nullptr;
    while (match(TokenType::Newline)) {}

    // Parse methods (func definitions) until "end"
    while (!atEnd() && !checkKeyword("end")) {
        if (match(TokenType::Newline)) continue;
        if (atEnd()) break;
        if (checkKeyword("func")) {
            auto func = parseFuncDef();
            if (!func) {
                while (!atEnd() && peek().type != TokenType::Newline &&
                       peek().type != TokenType::Eof && !checkKeyword("end")) advance();
                continue;
            }
            stmt->classMethods.push_back(std::move(func));
        } else {
            // Field declaration or other statement — store in classBody
            auto s = parseStatement();
            if (s) stmt->classBody.push_back(std::move(s));
            else {
                while (!atEnd() && peek().type != TokenType::Newline &&
                       peek().type != TokenType::Eof && !checkKeyword("end")) advance();
            }
        }
        match(TokenType::Newline);
    }
    acceptKeyword("end");
    return stmt;
}

inline std::vector<std::string> Parser::parseParams() {
    // Parse: ( a, b, c )  →  returns ["a", "b", "c"]
    std::vector<std::string> params;
    if (peek().type != TokenType::Punctuation || peek().text != "(") return params;
    advance(); // skip "("
    if (peek().type == TokenType::Punctuation && peek().text == ")") {
        advance(); // empty param list
        return params;
    }
    while (true) {
        if (peek().type != TokenType::Identifier) return params;
        params.push_back(advance().text);
        if (peek().type == TokenType::Punctuation && peek().text == ",") {
            advance();
            continue;
        }
        break;
    }
    if (peek().type != TokenType::Punctuation || peek().text != ")") return params;
    advance(); // skip ")"
    return params;
}

inline std::unique_ptr<FuncDef> Parser::parseFuncDef() {
    acceptKeyword("func");
    auto func = std::make_unique<FuncDef>();
    if (peek().type != TokenType::Identifier) return nullptr;
    func->name = advance().text;
    func->params = parseParams();
    while (match(TokenType::Newline)) {}

    // Parse body statements until "end"
    while (!atEnd() && !checkKeyword("end")) {
        if (match(TokenType::Newline)) continue;
        if (atEnd()) break;

        auto stmt = parseStatement();
        if (!stmt) {
            while (!atEnd() && peek().type != TokenType::Newline &&
                   peek().type != TokenType::Eof && !checkKeyword("end")) advance();
            continue;
        }
        func->body.push_back(std::move(stmt));
        match(TokenType::Newline);
    }
    acceptKeyword("end");
    return func;
}

inline std::unique_ptr<Stmt> Parser::parseSimple() {
    if (peek().type != TokenType::Keyword) return nullptr;

    if (acceptKeyword("start")) {
        // start engine | start run
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Start);
        if (peek().type == TokenType::Identifier) {
            stmt->identifier = advance().text;
        }
        return stmt;
    }
    if (acceptKeyword("stop")) {
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Stop);
        return stmt;
    }
    if (acceptKeyword("run")) {
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Run);
        return stmt;
    }
    if (acceptKeyword("create")) {
        // create node "name"
        if (peek().type != TokenType::Identifier || peek().text != "node")
            return nullptr;
        advance(); // skip "node"
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Create);
        if (peek().type == TokenType::String) {
            stmt->args.push_back(advance().text);
        } else {
            return nullptr;
        }
        return stmt;
    }
    if (acceptKeyword("new")) {
        // new <ClassName> [as <varName>]
        if (peek().type != TokenType::Identifier) return nullptr;
        auto stmt = std::make_unique<Stmt>(Stmt::Type::New);
        stmt->newClassName = advance().text;
        // Optional "as" clause: new Foo as myObj
        if (peek().type == TokenType::Identifier && peek().text == "as") {
            advance(); // skip "as"
            if (peek().type != TokenType::Identifier) return nullptr;
            stmt->newVarName = advance().text;
        }
        return stmt;
    }
    if (acceptKeyword("get")) {
        // get node "name"
        if (peek().type != TokenType::Identifier || peek().text != "node")
            return nullptr;
        advance();
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Get);
        if (peek().type == TokenType::String) {
            stmt->args.push_back(advance().text);
        } else {
            return nullptr;
        }
        return stmt;
    }
    if (acceptKeyword("print")) {
        // print <expr>  or  print "text"
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Print);
        if (peek().type == TokenType::String) {
            // String literal — store as a variable for codegen
            auto e = std::make_unique<Expr>(Expr::Kind::Variable);
            e->variable = "\"" + advance().text + "\"";
            stmt->printExpr = std::move(e);
        } else {
            stmt->printExpr = parseExpression();
            if (!stmt->printExpr) return nullptr;
        }
        return stmt;
    }
    if (acceptKeyword("array")) {
        // array <name> [index] = <expr>   or   array <name> <expr> (set)
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Array);
        if (peek().type != TokenType::Identifier) return nullptr;
        stmt->arrayName = advance().text;
        // Check for index: array name [ expr ] value
        if (peek().type == TokenType::Punctuation && peek().text == "[") {
            advance(); // skip "["
            stmt->arrayIndex = parseExpression();
            if (!stmt->arrayIndex) return nullptr;
            if (peek().type != TokenType::Punctuation || peek().text != "]") {
                return nullptr;
            }
            advance(); // skip "]"
            // Expect "=" then value (or just value)
            if (peek().type == TokenType::Operator && peek().text == "=") {
                advance();
            }
            stmt->arrayValue = parseExpression();
            if (!stmt->arrayValue) return nullptr;
        } else if (peek().type == TokenType::Operator && peek().text == "=") {
            // array <name> = <expr> — set index 0
            advance();
            stmt->arrayIndex = std::make_unique<Expr>(Expr::Kind::Number);
            stmt->arrayIndex->number = 0.0f;
            stmt->arrayValue = parseExpression();
            if (!stmt->arrayValue) return nullptr;
        }
        // else: bare declaration "array scores" — no value, just declare
        return stmt;
    }
    if (acceptKeyword("return")) {
        // return <expr>
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Return);
        stmt->returnExpr = parseExpression();
        return stmt;
    }
    if (acceptKeyword("set")) {
        // set <identifier> <value...>
        if (peek().type != TokenType::Identifier) return nullptr;
        std::string id = advance().text;

        // Node property set: set position/velocity/rotation/scale <nums>
        if (id == "position" || id == "velocity" ||
            id == "rotation" || id == "scale") {
            auto stmt = std::make_unique<Stmt>(Stmt::Type::Set);
            stmt->identifier = id;
            stmt->numbers = parseNumbers();
            return stmt;
        }

        // Variable assignment: set <varname> <expression>
        // Compound assignment: set <varname> += <expr>  (or -= *= /=)
        auto stmt = std::make_unique<Stmt>(Stmt::Type::SetVar);
        stmt->varName = id;
        if (peek().type == TokenType::Operator &&
            (peek().text == "+=" || peek().text == "-=" ||
             peek().text == "*=" || peek().text == "/=")) {
            stmt->compoundOp = advance().text;
        }
        stmt->expr = parseExpression();
        if (!stmt->expr) return nullptr;
        return stmt;
    }

    return nullptr;
}

inline std::vector<float> Parser::parseNumbers() {
    std::vector<float> nums;
    while (peek().type == TokenType::Number) {
        nums.push_back(std::stof(advance().text));
    }
    return nums;
}

// Expression parsing with precedence: * / bind tighter than + -
// parseExpression  -> handles + and -
// parseTerm        -> handles * and /
// parseFactor      -> number or variable

inline std::unique_ptr<Expr> Parser::parseFactor() {
    if (peek().type == TokenType::Number) {
        auto e = std::make_unique<Expr>(Expr::Kind::Number);
        e->number = std::stof(advance().text);
        return e;
    }
    if (peek().type == TokenType::String) {
        auto e = std::make_unique<Expr>(Expr::Kind::String);
        e->strValue = advance().text;
        return e;
    }
    if (peek().type == TokenType::Keyword && peek().text == "delta") {
        auto e = std::make_unique<Expr>(Expr::Kind::Variable);
        e->variable = "delta";
        advance();
        return e;
    }
    if (peek().type == TokenType::Identifier) {
        // Check for function call: name ( ... )
        if (peek(1).type == TokenType::Punctuation && peek(1).text == "(") {
            auto e = std::make_unique<Expr>(Expr::Kind::Call);
            e->callName = advance().text;
            advance(); // skip "("
            // Parse argument expressions
            if (peek().type != TokenType::Punctuation || peek().text != ")") {
                while (true) {
                    auto arg = parseExpression();
                    if (!arg) return nullptr;
                    e->callArgs.push_back(std::move(arg));
                    if (peek().type == TokenType::Punctuation && peek().text == ",") {
                        advance();
                        continue;
                    }
                    break;
                }
            }
            if (peek().type != TokenType::Punctuation || peek().text != ")") {
                return nullptr;
            }
            advance(); // skip ")"
            return e;
        }
        // Check for array access: name [ expr ]
        if (peek(1).type == TokenType::Punctuation && peek(1).text == "[") {
            auto e = std::make_unique<Expr>(Expr::Kind::Binary);
            e->op = "INDEX";
            e->variable = advance().text;
            advance(); // skip "["
            auto idx = parseExpression();
            if (!idx) return nullptr;
            e->left = std::move(idx);
            if (peek().type != TokenType::Punctuation || peek().text != "]") {
                return nullptr;
            }
            advance(); // skip "]"
            return e;
        }
        auto e = std::make_unique<Expr>(Expr::Kind::Variable);
        e->variable = advance().text;
        return e;
    }
    return nullptr;
}

inline std::unique_ptr<Expr> Parser::parseTerm() {
    auto left = parseFactor();
    if (!left) return nullptr;

    while (peek().type == TokenType::Operator &&
           (peek().text == "*" || peek().text == "/")) {
        std::string op = advance().text;
        auto right = parseFactor();
        if (!right) return nullptr;
        auto bin = std::make_unique<Expr>(Expr::Kind::Binary, op);
        bin->left = std::move(left);
        bin->right = std::move(right);
        left = std::move(bin);
    }
    return left;
}

inline std::unique_ptr<Expr> Parser::parseComparison() {
    auto left = parseTerm();
    if (!left) return nullptr;

    while (peek().type == TokenType::Operator &&
           (peek().text == "<" || peek().text == ">" ||
            peek().text == "<=" || peek().text == ">=" ||
            peek().text == "==" || peek().text == "!=")) {
        std::string op = advance().text;
        auto right = parseTerm();
        if (!right) return nullptr;
        auto bin = std::make_unique<Expr>(Expr::Kind::Binary, op);
        bin->left = std::move(left);
        bin->right = std::move(right);
        left = std::move(bin);
    }
    return left;
}

inline std::unique_ptr<Expr> Parser::parseLogicalAnd() {
    auto left = parseComparison();
    if (!left) return nullptr;

    while (peek().type == TokenType::Operator && peek().text == "&&") {
        std::string op = advance().text;
        auto right = parseComparison();
        if (!right) return nullptr;
        auto bin = std::make_unique<Expr>(Expr::Kind::Binary, op);
        bin->left = std::move(left);
        bin->right = std::move(right);
        left = std::move(bin);
    }
    return left;
}

inline std::unique_ptr<Expr> Parser::parseExpression() {
    auto left = parseLogicalOr();
    if (!left) return nullptr;

    while (peek().type == TokenType::Operator &&
           (peek().text == "+" || peek().text == "-")) {
        std::string op = advance().text;
        auto right = parseLogicalOr();
        if (!right) return nullptr;
        auto bin = std::make_unique<Expr>(Expr::Kind::Binary, op);
        bin->left = std::move(left);
        bin->right = std::move(right);
        left = std::move(bin);
    }
    return left;
}

inline std::unique_ptr<Expr> Parser::parseLogicalOr() {
    auto left = parseLogicalAnd();
    if (!left) return nullptr;

    while (peek().type == TokenType::Operator && peek().text == "||") {
        std::string op = advance().text;
        auto right = parseLogicalAnd();
        if (!right) return nullptr;
        auto bin = std::make_unique<Expr>(Expr::Kind::Binary, op);
        bin->left = std::move(left);
        bin->right = std::move(right);
        left = std::move(bin);
    }
    return left;
}

inline std::string CodeGen::genVec3(const std::vector<float>& nums) const {
    // Format floats cleanly (no trailing zeros).
    auto fmt = [](float v) {
        std::string s = std::to_string(v);
        // Remove trailing zeros and decimal point if whole.
        if (s.find('.') != std::string::npos) {
            while (!s.empty() && s.back() == '0') s.pop_back();
            if (!s.empty() && s.back() == '.') s.pop_back();
        }
        return s;
    };
    if (nums.size() >= 3) {
        return "fm::Vec3(" + fmt(nums[0]) + ", " + fmt(nums[1]) + ", " + fmt(nums[2]) + ")";
    }
    if (nums.size() == 2) {
        return "fm::Vec3(" + fmt(nums[0]) + ", " + fmt(nums[1]) + ", 0)";
    }
    if (nums.size() == 1) {
        return "fm::Vec3(" + fmt(nums[0]) + ", 0, 0)";
    }
    return "fm::Vec3(0, 0, 0)";
}

inline std::string CodeGen::genExpr(const Expr& expr) const {
    switch (expr.kind) {
    case Expr::Kind::Number: {
        auto fmt = [](float v) {
            std::string s = std::to_string(v);
            if (s.find('.') != std::string::npos) {
                while (!s.empty() && s.back() == '0') s.pop_back();
                if (!s.empty() && s.back() == '.') s.pop_back();
            }
            return s;
        };
        return fmt(expr.number);
    }
    case Expr::Kind::String:
        return "\"" + expr.strValue + "\"";
    case Expr::Kind::Variable:
        if (expr.variable == "delta") return "static_cast<float>(deltaTime)";
        return expr.variable;
    case Expr::Kind::Binary:
        if (expr.op == "INDEX") {
            return expr.variable + "[" + genExpr(*expr.left) + "]";
        }
        // String concatenation: if either side is a string, use +
        if (expr.op == "+") {
            return "(" + genExpr(*expr.left) + " + " + genExpr(*expr.right) + ")";
        }
        return "(" + genExpr(*expr.left) + " " + expr.op + " " +
               genExpr(*expr.right) + ")";
    case Expr::Kind::Call: {
        std::string args;
        for (std::size_t i = 0; i < expr.callArgs.size(); ++i) {
            if (i > 0) args += ", ";
            args += genExpr(*expr.callArgs[i]);
        }
        return expr.callName + "(" + args + ")";
    }
    }
    return "0";
}

inline void CodeGen::genStmt(const Stmt& stmt, std::string& out) {
    switch (stmt.type) {
    case Stmt::Type::Start: {
        if (stmt.identifier == "engine") {
            out += "    scene.start();\n";
        } else if (stmt.identifier == "run") {
            out += "    scene.start();\n";
        } else if (stmt.identifier.empty()) {
            out += "    scene.start();\n";
        } else {
            out += "    scene.start();\n";
        }
        break;
    }
    case Stmt::Type::Stop: {
        out += "    scene.stop();\n";
        break;
    }
    case Stmt::Type::Run: {
        out += "    scene.start();\n";
        break;
    }
    case Stmt::Type::Create: {
        std::string name = stmt.args.empty() ? "node" : stmt.args[0];
        out += "    auto* " + name + " = scene.createGameObject(\"" + name + "\");\n";
        currentVar_ = name;
        break;
    }
    case Stmt::Type::Get: {
        std::string name = stmt.args.empty() ? "node" : stmt.args[0];
        out += "    auto* " + name + " = scene.getNode(\"" + name + "\");\n";
        currentVar_ = name;
        break;
    }
    case Stmt::Type::Set: {
        std::string prop = stmt.identifier;
        std::string vec = genVec3(stmt.numbers);
        std::string var = currentVar_.empty() ? "node" : currentVar_;
        if (prop == "position") {
            out += "    " + var + "->setPosition(" + vec + ");\n";
        } else if (prop == "velocity") {
            out += "    " + var + "->setVelocity(" + vec + ");\n";
        } else if (prop == "rotation") {
            out += "    " + var + "->setRotation(" + vec + ");\n";
        } else if (prop == "scale") {
            out += "    " + var + "->setScale(" + vec + ");\n";
        } else {
            out += "    " + var + "->setPosition(" + vec + ");\n";
        }
        break;
    }
    case Stmt::Type::SetVar: {
        if (!stmt.compoundOp.empty()) {
            out += "    " + stmt.varName + " " + stmt.compoundOp + " " +
                   genExpr(*stmt.expr) + ";\n";
        } else {
            out += "    " + stmt.varName + " = " + genExpr(*stmt.expr) + ";\n";
        }
        break;
    }
    case Stmt::Type::Print: {
        std::string val = stmt.printExpr ? genExpr(*stmt.printExpr) : "0";
        // If it's a string literal (variable contains quoted text), use %s
        if (val.front() == '"') {
            out += "    std::printf(\"%s\\n\", " + val + ");\n";
        } else {
            out += "    std::printf(\"%f\\n\", " + val + ");\n";
        }
        break;
    }
    case Stmt::Type::Array: {
        if (stmt.arrayValue) {
            std::string idx = stmt.arrayIndex ? genExpr(*stmt.arrayIndex) : "0";
            std::string val = genExpr(*stmt.arrayValue);
            out += "    " + stmt.arrayName + "[" + idx + "] = " + val + ";\n";
        }
        // else: bare declaration — already declared at top of main
        break;
    }
    case Stmt::Type::Repeat: {
        out += "    for (int _i = 0; _i < " + std::to_string(stmt.repeatCount) +
               "; ++_i)\n    {\n";
        for (const auto& b : stmt.repeatBody) genStmt(*b, out);
        out += "    }\n";
        break;
    }
    case Stmt::Type::While: {
        out += "    while (" + genExpr(*stmt.whileCond) + ")\n    {\n";
        for (const auto& b : stmt.whileBody) genStmt(*b, out);
        out += "    }\n";
        break;
    }
    case Stmt::Type::Return: {
        if (stmt.returnExpr) {
            out += "    return " + genExpr(*stmt.returnExpr) + ";\n";
        } else {
            out += "    return 0;\n";
        }
        break;
    }
    case Stmt::Type::Break: {
        out += "    break;\n";
        break;
    }
    case Stmt::Type::Continue: {
        out += "    continue;\n";
        break;
    }
    case Stmt::Type::If: {
        std::string cond;
        if (stmt.conditionExpr) {
            cond = genExpr(*stmt.conditionExpr);
        } else {
            auto fmtF = [](float v) {
                std::string s = std::to_string(v);
                if (s.find('.') != std::string::npos) {
                    while (!s.empty() && s.back() == '0') s.pop_back();
                    if (!s.empty() && s.back() == '.') s.pop_back();
                }
                return s;
            };
            cond = stmt.conditionVar + " > " + fmtF(stmt.conditionValue);
        }
        out += "    if (" + cond + ")\n";
        out += "    {\n";
        for (const auto& b : stmt.thenBody) genStmt(*b, out);
        out += "    }\n";
        // Handle elif chain: else if (...) { ... }
        bool hasFinalElse = false;
        for (const auto& elifStmt : stmt.elseBody) {
            if (elifStmt->type == Stmt::Type::Elif) {
                std::string elifCond;
                if (elifStmt->conditionExpr) {
                    elifCond = genExpr(*elifStmt->conditionExpr);
                } else {
                    auto fmtF = [](float v) {
                        std::string s = std::to_string(v);
                        if (s.find('.') != std::string::npos) {
                            while (!s.empty() && s.back() == '0') s.pop_back();
                            if (!s.empty() && s.back() == '.') s.pop_back();
                        }
                        return s;
                    };
                    elifCond = elifStmt->conditionVar + " > " + fmtF(elifStmt->conditionValue);
                }
                out += "    else if (" + elifCond + ")\n    {\n";
                for (const auto& b : elifStmt->thenBody) genStmt(*b, out);
                out += "    }\n";
            } else {
                // Final else body
                out += "    else\n    {\n";
                for (const auto& b : elifStmt->thenBody) genStmt(*b, out);
                out += "    }\n";
                hasFinalElse = true;
            }
        }
        break;
    }
    case Stmt::Type::Class: {
        // Class definitions are emitted at file scope by generate(),
        // not inside main(). Skip in statement generation.
        break;
    }
    case Stmt::Type::Switch: {
        out += "    switch (static_cast<int>(" + genExpr(*stmt.switchExpr) + "))\n";
        out += "    {\\n";
        for (const auto& caseStmt : stmt.switchBody) {
            if (caseStmt->type == Stmt::Type::Elif &&
                caseStmt->conditionValue < -900000.0f) {
                // Default case
                out += "    default:\\n    {\\n";
                for (const auto& b : caseStmt->thenBody) genStmt(*b, out);
                out += "    }\\n";
            } else {
                auto fmtF = [](float v) {
                    std::string s = std::to_string(v);
                    if (s.find('.') != std::string::npos) {
                        while (!s.empty() && s.back() == '0') s.pop_back();
                        if (!s.empty() && s.back() == '.') s.pop_back();
                    }
                    return s;
                };
                out += "    case " + fmtF(caseStmt->conditionValue) + ":\\n    {\\n";
                for (const auto& b : caseStmt->thenBody) genStmt(*b, out);
                out += "    }\\n";
                out += "    break;\\n";
            }
        }
        out += "    }\\n";
        break;
    }
    case Stmt::Type::For: {
        out += "    for (float " + stmt.forVar + " = " + genExpr(*stmt.forStart) +
               "; " + stmt.forVar + " <= " + genExpr(*stmt.forEnd) + "; ++" +
               stmt.forVar + ")\\n    {\\n";
        for (const auto& b : stmt.forBody) genStmt(*b, out);
        out += "    }\\n";
        break;
    }
    case Stmt::Type::New: {
        if (!stmt.newVarName.empty()) {
            out += "    auto* " + stmt.newVarName + " = new " + stmt.newClassName + "();\\n";
            currentVar_ = stmt.newVarName;
        } else {
            // Anonymous instantiation — just allocate and discard
            out += "    new " + stmt.newClassName + "();\\n";
        }
        break;
    }
    }
}

inline void CodeGen::genFunc(const FuncDef& func, std::string& out) {
    out += "float " + func.name + "(";
    for (std::size_t i = 0; i < func.params.size(); ++i) {
        if (i > 0) out += ", ";
        out += "float " + func.params[i];
    }
    out += ")\n{\n";
    for (const auto& stmt : func.body) {
        genStmt(*stmt, out);
    }
    out += "}\n";
}

inline void CodeGen::genClass(const Stmt& classStmt, std::string& out) {
    out += "struct " + classStmt.className;
    if (!classStmt.parentClass.empty()) {
        out += " : public " + classStmt.parentClass;
    }
    out += "\n{\n";
    for (const auto& method : classStmt.classMethods) {
        out += "    float " + method->name + "(";
        for (std::size_t i = 0; i < method->params.size(); ++i) {
            if (i > 0) out += ", ";
            out += "float " + method->params[i];
        }
        out += ")\n";
        out += "    {\n";
        for (const auto& stmt : method->body) {
            genStmt(*stmt, out);
        }
        out += "    }\n";
    }
    out += "};\n";
}

inline std::string CodeGen::generate() {
    std::string out;
    out += "// ============================================================================\n";
    out += "// Auto-generated by FM Script — do not edit manually\n";
    out += "// ============================================================================\n";
    out += "#include <scripting/Native.h>\n";
    out += "#include <core/FMEngine.h>\n";
    out += "#include <cstdio>\n";
    out += "#include <cmath>\n";
    out += "#include <algorithm>\n";
    out += "\n";
    // Math helper functions
    out += "static float fm_abs(float v) { return std::abs(v); }\n";
    out += "static float fm_min(float a, float b) { return std::min(a, b); }\n";
    out += "static float fm_max(float a, float b) { return std::max(a, b); }\n";
    out += "static float fm_clamp(float v, float lo, float hi) { return std::max(lo, std::min(v, hi)); }\n";
    out += "static float fm_sqrt(float v) { return std::sqrt(v); }\n";
    out += "static int fm_len(const std::string& s) { return static_cast<int>(s.size()); }\n";
    out += "static bool fm_contains(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }\n";
    out += "static std::string fm_upper(const std::string& s) { std::string r = s; for (auto& c : r) c = std::toupper(c); return r; }\n";
    out += "static std::string fm_lower(const std::string& s) { std::string r = s; for (auto& c : r) c = std::tolower(c); return r; }\n";
    out += "\n";
    // Emit class definitions before main()
    for (const auto& cls : script_.statements) {
        if (cls->type == Stmt::Type::Class) {
            genClass(*cls, out);
            out += "\n";
        }
    }
    // Emit function definitions before main()
    for (const auto& func : script_.functions) {
        genFunc(*func, out);
    }
    if (!script_.functions.empty()) out += "\n";
    out += "int main() {\n";
    out += "    fm::GameScene scene;\n";
    out += "    FMEngine engine;\n";
    out += "    double deltaTime = 0.0;\n";
    // Declare all variables (SetVar + if-condition variables) up front.
    // Recurse into if-bodies so nested assignments get declarations too.
    std::unordered_set<std::string> declared;
    auto collectVars = [&](const Stmt& stmt, auto&& self) -> void {
        if (stmt.type == Stmt::Type::SetVar && !stmt.varName.empty()) {
            // Check if the expression is a string — declare as std::string
            bool isString = stmt.expr && stmt.expr->kind == Expr::Kind::String;
            if (stmt.expr && stmt.expr->kind == Expr::Kind::Binary &&
                stmt.expr->op == "+") {
                // String concatenation — check if either side is a string
                if (stmt.expr->left && (stmt.expr->left->kind == Expr::Kind::String ||
                    (stmt.expr->left->kind == Expr::Kind::Binary && stmt.expr->left->op == "+"))) {
                    isString = true;
                }
                if (stmt.expr->right && (stmt.expr->right->kind == Expr::Kind::String ||
                    (stmt.expr->right->kind == Expr::Kind::Binary && stmt.expr->right->op == "+"))) {
                    isString = true;
                }
            }
            if (declared.find(stmt.varName) == declared.end()) {
                declared.insert(stmt.varName);
                if (isString) {
                    out += "    std::string " + stmt.varName + " = \"\";\n";
                } else {
                    out += "    float " + stmt.varName + " = 0.0f;\n";
                }
            }
        }
        if (stmt.type == Stmt::Type::Array && !stmt.arrayName.empty()) {
            if (declared.find(stmt.arrayName) == declared.end()) {
                declared.insert(stmt.arrayName);
                out += "    std::vector<float> " + stmt.arrayName + "(10);\n";
            }
        }
        if (stmt.type == Stmt::Type::If) {
            if (!stmt.conditionVar.empty() &&
                declared.find(stmt.conditionVar) == declared.end()) {
                declared.insert(stmt.conditionVar);
                out += "    float " + stmt.conditionVar + " = 0.0f;\n";
            }
            for (const auto& b : stmt.thenBody) self(*b, self);
            for (const auto& b : stmt.elseBody) self(*b, self);
        }
        for (const auto& b : stmt.repeatBody) self(*b, self);
        for (const auto& b : stmt.whileBody) self(*b, self);
        for (const auto& b : stmt.forBody) self(*b, self);
    };
    for (const auto& stmt : script_.statements) {
        collectVars(*stmt, collectVars);
    }
    out += "    engine.setFixedUpdateCallback([&](double dt) {\n";
    out += "        scene.fixedUpdate(static_cast<float>(dt));\n";
    out += "    });\n";
    out += "\n";

    for (const auto& stmt : script_.statements) {
        genStmt(*stmt, out);
    }

    out += "\n    // Main loop\n";
    out += "    while (engine.shouldRun()) {\n";
    out += "        deltaTime = engine.getDeltaTime();\n";
    out += "        engine.tick();\n";
    out += "        scene.update(static_cast<float>(engine.getDeltaTime()));\n";
    out += "    }\n";
    out += "    return 0;\n";
    out += "}\n";
    return out;
}

inline bool ScriptCompiler::compile(const std::string& source) {
    ast_ = Script{};
    cppSource_.clear();
    errors_.clear();

    Lexer lexer(source);
    std::vector<Token> tokens = lexer.tokenize();

    Parser parser(tokens);
    ast_ = parser.parse();
    errors_ = ast_.errors;

    if (!errors_.empty()) return false;

    CodeGen gen(ast_);
    cppSource_ = gen.generate();
    return true;
}

inline std::vector<std::string> ScriptCompiler::suggest(const std::string& partial,
                                                        std::size_t cursorPos) {
    std::vector<std::string> suggestions;

    // Lex up to the cursor position
    Lexer lexer(partial.substr(0, cursorPos));
    std::vector<Token> tokens = lexer.tokenize();

    // Skip the Eof token to find the last real token.
    while (!tokens.empty() && tokens.back().type == TokenType::Eof)
        tokens.pop_back();
    if (!tokens.empty()) {
        const Token& last = tokens.back();
        // If last token is a keyword that expects more, suggest relevant
        // keywords/identifiers.
        static const std::vector<std::string> allKeywords = {
            "start", "stop", "create", "set", "get", "run",
            "if", "then", "else", "elif", "end",
            "repeat", "while", "func", "return",
            "break", "continue", "print", "array", "length", "delta",
            "class", "extends", "new",
            "switch", "case", "default",
            "for", "from", "to"
        };
        if (last.type == TokenType::Keyword || last.type == TokenType::Identifier) {
            // If typing an identifier, suggest all keywords + common props
            suggestions.insert(suggestions.end(), allKeywords.begin(), allKeywords.end());
            suggestions.push_back("position");
            suggestions.push_back("velocity");
            suggestions.push_back("rotation");
            suggestions.push_back("scale");
            suggestions.push_back("node");
        } else {
            suggestions.insert(suggestions.end(), allKeywords.begin(), allKeywords.end());
        }
    } else {
        static const std::vector<std::string> allKeywords = {
            "start", "stop", "create", "set", "get", "run",
            "if", "then", "else", "elif", "end",
            "repeat", "while", "func", "return",
            "break", "continue", "print", "array", "length", "delta",
            "class", "extends", "new",
            "switch", "case", "default",
            "for", "from", "to"
        };
        suggestions.insert(suggestions.end(), allKeywords.begin(), allKeywords.end());
    }
    return suggestions;
}

} // namespace fm
