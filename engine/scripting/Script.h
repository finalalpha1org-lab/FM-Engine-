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
#include <core/NumberParse.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <cctype>
#include <cctype>
#include <cstdio>
#include <cstring>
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
    std::size_t line = 0;       // source line (for analyzer diagnostics)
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
    // Unary: op is "-" or "!", operand in `left` (ported from GDScript's
    // UnaryOpNode; PREC_SIGN / PREC_LOGIC_NOT). Bool: true/false literal.
    enum class Kind { Number, Variable, Binary, Call, String, Unary, Bool };
    Kind kind;
    float number = 0.0f;          // for Kind::Number
    bool boolValue = false;       // for Kind::Bool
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
    std::size_t line = 0;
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

    // Lexical errors (unterminated string, unexpected character, malformed
    // number). Mirrors GDScriptTokenizer's ERROR tokens.
    const std::vector<ScriptError>& errors() const { return errors_; }

private:
    std::string src_;
    std::vector<ScriptError> errors_;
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
    // Value of a Number token. The lexer already reported out-of-range
    // literals, so an unparsable token only needs a harmless placeholder.
    static float numberValue(const Token& t) {
        float v = 0.0f;
        return fm::parseFloat(t.text, v) == fm::NumberParseResult::Ok ? v : 0.0f;
    }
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

    // Errors found inside nested constructs (blocks, functions, classes);
    // parse() merges them into Script::errors. Previously these constructs
    // silently accepted a missing `end` / `)` and dropped bad statements.
    std::vector<ScriptError> deferred_;
    void deferError(std::size_t line, std::string msg) { deferred_.push_back({line, std::move(msg)}); }
    void expectEnd(const std::string& what, std::size_t openLine) {
        if (acceptKeyword("end")) return;
        deferError(peek().line, std::string("missing 'end' for ") + what + " opened at line " + std::to_string(openLine));
    }
    // Skip a statement that failed to parse, reporting it once.
    void skipBadStatement() {
        deferError(peek().line, peek().type == TokenType::Eof || peek().type == TokenType::Newline
                                    ? std::string("incomplete statement")
                                    : "expected statement, got " + peek().text);
        while (!atEnd() && peek().type != TokenType::Newline &&
               peek().type != TokenType::Eof && !checkKeyword("end")) advance();
    }

    std::unique_ptr<Stmt> parseStatement();
    std::unique_ptr<Stmt> parseStatementImpl();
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

    // Expression parsing. Precedence (lowest -> highest) follows GDScript's
    // GDScriptParser::Precedence table:
    //   PREC_LOGIC_OR   (|| or)        parseLogicalOr
    //   PREC_LOGIC_AND  (&& and)       parseLogicalAnd
    //   PREC_LOGIC_NOT  (! not)        parseNot
    //   PREC_COMPARISON (< > <= >= == !=) parseComparison
    //   PREC_ADDITION_SUBTRACTION (+ -) parseAdditive
    //   PREC_FACTOR     (* / %)        parseTerm
    //   PREC_SIGN       (unary -)      parseUnary
    //   PREC_PRIMARY    literals, names, calls, a[i], ( expr )  parseFactor
    std::unique_ptr<Expr> parseExpression();
    std::unique_ptr<Expr> parseLogicalOr();
    std::unique_ptr<Expr> parseLogicalAnd();
    std::unique_ptr<Expr> parseNot();
    std::unique_ptr<Expr> parseComparison();
    std::unique_ptr<Expr> parseAdditive();
    std::unique_ptr<Expr> parseTerm();
    std::unique_ptr<Expr> parseUnary();
    std::unique_ptr<Expr> parseFactor();
    // Legacy condition form `if <identifier> <number> then` (meaning
    // var > number). Also accepts `if x -5 then`, where the '-' is glued to
    // the number but separated from the identifier by whitespace.
    bool parseLegacyCondition(std::string& var, float& value) {
        if (peek().type != TokenType::Identifier) return false;
        if (peek(1).type == TokenType::Number) {
            var = advance().text;
            value = numberValue(advance());
            return true;
        }
        const Token& name = peek();
        const Token& minus = peek(1);
        const Token& num = peek(2);
        if (minus.type == TokenType::Operator && minus.text == "-" &&
            num.type == TokenType::Number && minus.line == num.line &&
            num.column == minus.column + 1 &&
            minus.column > name.column + name.text.size()) {
            var = advance().text;
            advance();
            value = -numberValue(advance());
            return true;
        }
        return false;
    }
    bool checkOp(const char* op) const {
        return peek().type == TokenType::Operator && peek().text == op;
    }
    bool checkPunct(const char* p) const {
        return peek().type == TokenType::Punctuation && peek().text == p;
    }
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

    std::unordered_set<std::string> stringVars_;  // vars declared std::string

    void genStmt(const Stmt& stmt, std::string& out);
    void genFunc(const FuncDef& func, std::string& out);
    void genClass(const Stmt& classStmt, std::string& out);
    std::string genVec3(const std::vector<float>& nums) const;
    std::string genExpr(const Expr& expr) const;
    bool isStringExpr(const Expr& expr) const;
    // Declares (once) every variable assigned anywhere inside `stmt`,
    // recursing into all nested bodies (if/elif/else, loops, switch cases).
    void collectDecls(const Stmt& stmt, std::unordered_set<std::string>& declared,
                      std::string& out, const std::string& indent);

public:
    // Escape a string for a C++ string literal.
    static std::string cppEscape(const std::string& s) {
        std::string r;
        for (char c : s) {
            switch (c) {
                case '"':  r += "\\\""; break;
                case '\\': r += "\\\\"; break;
                case '\n': r += "\\n"; break;
                case '\t': r += "\\t"; break;
                case '\r': r += "\\r"; break;
                default:   r += c; break;
            }
        }
        return r;
    }
    // Turn a node name such as "my box" or "1st" into a valid C++ identifier.
    static std::string cppIdent(const std::string& s) {
        std::string r;
        for (char c : s)
            r += (std::isalnum(static_cast<unsigned char>(c)) || c == '_') ? c : '_';
        if (r.empty() || std::isdigit(static_cast<unsigned char>(r[0]))) r = "_" + r;
        return r;
    }
    // FM Script builtin -> generated helper (abs(x) -> fm_abs(x)).
    static std::string builtinName(const std::string& name) {
        static const char* builtins[] = {"abs", "min", "max", "clamp", "sqrt",
                                         "len", "contains", "upper", "lower"};
        for (const char* b : builtins) if (name == b) return std::string("fm_") + b;
        return name;
    }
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

    // Non-fatal diagnostics from the semantic pass (unreachable code,
    // constant division by zero). Compilation still succeeds.
    const std::vector<ScriptError>& warnings() const { return warnings_; }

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
    std::vector<ScriptError> warnings_;
};

// ============================================================================
// ScriptSemanticChecker — post-parse analysis, ported from the checks in
// Godot's GDScriptAnalyzer (modules/gdscript/gdscript_analyzer.cpp):
//   errors:   "break"/"continue" outside a loop, duplicate function name,
//             wrong number of arguments to a user function
//   warnings: UNREACHABLE_CODE (statements after return/break/continue),
//             constant division / modulo by zero
// The FM Script generator emits C++, so each of these errors would otherwise
// surface later as a confusing C++ compiler error (or not at all).
// ============================================================================
class ScriptSemanticChecker {
public:
    std::vector<ScriptError> errors;
    std::vector<ScriptError> warnings;

    void check(const Script& script) {
        errors.clear();
        warnings.clear();
        arity_.clear();
        for (const auto& f : script.functions) {
            if (arity_.count(f->name))
                errors.push_back({f->line, "function '" + f->name + "' is already defined"});
            arity_[f->name] = f->params.size();
        }
        for (const auto& f : script.functions) checkBlock(f->body, 0, 0);
        for (const auto& st : script.statements) {
            if (st->type == Stmt::Type::Class) {
                for (const auto& m : st->classMethods) checkBlock(m->body, 0, 0);
            }
        }
        checkBlock(script.statements, 0, 0);
    }

private:
    std::unordered_map<std::string, std::size_t> arity_;

    void checkBlock(const std::vector<std::unique_ptr<Stmt>>& block,
                    int loopDepth, int switchDepth) {
        bool terminated = false;
        bool reported = false;
        for (const auto& st : block) {
            if (!st) continue;
            if (terminated && !reported) {
                warnings.push_back({st->line, "unreachable code (statement after return/break/continue)"});
                reported = true;
            }
            checkStmt(*st, loopDepth, switchDepth);
            if (st->type == Stmt::Type::Return || st->type == Stmt::Type::Break ||
                st->type == Stmt::Type::Continue)
                terminated = true;
        }
    }

    void checkStmt(const Stmt& st, int loopDepth, int switchDepth) {
        switch (st.type) {
        case Stmt::Type::Break:
            if (loopDepth == 0 && switchDepth == 0)
                errors.push_back({st.line, "'break' can only be used inside a loop or switch"});
            break;
        case Stmt::Type::Continue:
            if (loopDepth == 0)
                errors.push_back({st.line, "'continue' can only be used inside a loop"});
            break;
        default: break;
        }
        for (const Expr* e : {st.conditionExpr.get(), st.expr.get(), st.whileCond.get(),
                              st.switchExpr.get(), st.forStart.get(), st.forEnd.get(),
                              st.returnExpr.get(), st.printExpr.get(),
                              st.arrayIndex.get(), st.arrayValue.get()})
            if (e) checkExpr(*e, st.line);
        if (st.type == Stmt::Type::SetVar && (st.compoundOp == "/=") && st.expr &&
            st.expr->kind == Expr::Kind::Number && st.expr->number == 0.0f)
            warnings.push_back({st.line, "division by zero"});

        const bool loop = st.type == Stmt::Type::Repeat || st.type == Stmt::Type::While ||
                          st.type == Stmt::Type::For;
        const int ld = loopDepth + (loop ? 1 : 0);
        const int sd = switchDepth + (st.type == Stmt::Type::Switch ? 1 : 0);
        checkBlock(st.thenBody, ld, sd);
        for (const auto& e : st.elseBody) {
            if (e) {
                if (e->conditionExpr) checkExpr(*e->conditionExpr, e->line);
                checkBlock(e->thenBody, ld, sd);
            }
        }
        checkBlock(st.repeatBody, ld, sd);
        checkBlock(st.whileBody, ld, sd);
        checkBlock(st.forBody, ld, sd);
        for (const auto& c : st.switchBody)
            if (c) checkBlock(c->thenBody, ld, sd);
    }

    void checkExpr(const Expr& e, std::size_t line) {
        if (e.kind == Expr::Kind::Call) {
            auto it = arity_.find(e.callName);
            if (it != arity_.end() && it->second != e.callArgs.size()) {
                errors.push_back({line, "function '" + e.callName + "' expects " +
                                            std::to_string(it->second) + " argument(s), got " +
                                            std::to_string(e.callArgs.size())});
            }
            for (const auto& a : e.callArgs) if (a) checkExpr(*a, line);
        }
        if (e.kind == Expr::Kind::Binary && (e.op == "/" || e.op == "%") && e.right &&
            e.right->kind == Expr::Kind::Number && e.right->number == 0.0f) {
            warnings.push_back({line, e.op == "/" ? "division by zero" : "modulo by zero"});
        }
        if (e.left) checkExpr(*e.left, line);
        if (e.right) checkExpr(*e.right, line);
    }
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
        "for", "from", "to",
        "and", "or", "not", "true", "false"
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

        // String literal. Escapes follow GDScriptTokenizer::string():
        // \n \t \r \" \\ \'. A newline or EOF before the closing quote is an
        // "Unterminated string" error (the token is still emitted so the
        // parser can recover).
        if (c == '"') {
            std::size_t startLine = line_, startCol = col_;
            advance(); // skip opening quote
            std::string value;
            bool closed = false;
            while (!atEnd()) {
                char ch = peek();
                if (ch == '"') { advance(); closed = true; break; }
                if (ch == '\n') break;
                if (ch == '\\') {
                    advance();
                    if (atEnd()) break;
                    char esc = peek();
                    switch (esc) {
                        case 'n':  value.push_back('\n'); break;
                        case 't':  value.push_back('\t'); break;
                        case 'r':  value.push_back('\r'); break;
                        case '"':  value.push_back('"');  break;
                        case '\'': value.push_back('\''); break;
                        case '\\': value.push_back('\\'); break;
                        default:
                            errors_.push_back({line_, std::string("invalid escape sequence '\\") + esc + "'"});
                            value.push_back(esc);
                            break;
                    }
                    advance();
                    continue;
                }
                value.push_back(ch);
                advance();
            }
            if (!closed)
                errors_.push_back({startLine, "unterminated string"});
            tokens.push_back(Token(TokenType::String, value, startLine, startCol));
            continue;
        }

        // Number. A leading '-' is part of the literal only when the previous
        // token cannot end an operand (start of line, after an operator, '(',
        // ',', '[' or a keyword other than `delta`). So `x-1` and `x - 1` lex
        // as a subtraction, while `set position 0 -5 0` / `fm_abs(-5)` keep
        // their negative literals. (GDScript always lexes '-' as an operator
        // and folds unary minus in the parser; FM keeps literal folding for
        // the English-style number lists.)
        auto prevEndsOperand = [&tokens]() {
            if (tokens.empty()) return false;
            const Token& t = tokens.back();
            if (t.type == TokenType::Number || t.type == TokenType::String ||
                t.type == TokenType::Identifier) return true;
            if (t.type == TokenType::Keyword)
                return t.text == "delta" || t.text == "true" || t.text == "false";
            if (t.type == TokenType::Punctuation)
                return t.text == ")" || t.text == "]";
            return false;
        };
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '-' && std::isdigit(static_cast<unsigned char>(peek(1))) &&
             !prevEndsOperand())) {
            std::size_t startLine = line_, startCol = col_;
            std::string value;
            if (c == '-') { value.push_back(c); advance(); }
            bool seenDot = false;
            while (!atEnd() &&
                   (std::isdigit(static_cast<unsigned char>(peek())) ||
                    peek() == '.')) {
                if (peek() == '.') {
                    if (seenDot) {
                        errors_.push_back({line_, "malformed number (multiple decimal points)"});
                        advance();
                        continue;
                    }
                    seenDot = true;
                }
                value.push_back(peek());
                advance();
            }
            // Validate the literal here so the parser never sees a value
            // that cannot be represented (A-01: std::stof threw on a
            // 400-digit literal and, with exceptions disabled, trapped Wasm).
            float parsed = 0.0f;
            if (fm::parseFloat(value, parsed) == fm::NumberParseResult::OutOfRange)
                errors_.push_back({startLine, "number literal out of range (largest allowed is about 3.4e38): " +
                                                  fm::numberExcerpt(value)});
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

        // Single-char operators: + - * / % < > = !
        // ('=' is an optional separator: `set x = 5`, `array a[0] = 1`;
        //  '!' is logical not, same as the `not` keyword.)
        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '%' ||
            c == '<' || c == '>' || c == '=' || c == '!') {
            tokens.push_back(Token(TokenType::Operator, std::string(1, c),
                                   line_, col_));
            advance();
            continue;
        }

        // Unknown character: report it (previously skipped silently, which
        // hid typos such as `set x 5;` or `print x.y`).
        errors_.push_back({line_, std::string("unexpected character '") + c + "'"});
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
    if (!deferred_.empty()) {
        script.errors.insert(script.errors.end(), deferred_.begin(), deferred_.end());
        std::stable_sort(script.errors.begin(), script.errors.end(),
                         [](const ScriptError& a, const ScriptError& b) { return a.line < b.line; });
        deferred_.clear();
    }
    return script;
}

inline std::unique_ptr<Stmt> Parser::parseStatement() {
    const std::size_t line = peek().line;
    auto stmt = parseStatementImpl();
    if (stmt) stmt->line = line;
    return stmt;
}

inline std::unique_ptr<Stmt> Parser::parseStatementImpl() {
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
    const std::size_t openLine = peek().line;
    auto stmt = std::make_unique<Stmt>(Stmt::Type::If);
    acceptKeyword("if");

    // Legacy: if <identifier> <number>  →  if (var > value)
    if (parseLegacyCondition(stmt->conditionVar, stmt->conditionValue)) {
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
        if (parseLegacyCondition(elifStmt->conditionVar, elifStmt->conditionValue)) {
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
    expectEnd("'if'", openLine);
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
        if (!stmt) { skipBadStatement(); continue; }
        block.push_back(std::move(stmt));
        match(TokenType::Newline);
    }
    return block;
}

inline std::unique_ptr<Stmt> Parser::parseLoop() {
    const std::size_t openLine = peek().line;
    if (acceptKeyword("repeat")) {
        // repeat <count> <body> end
        auto stmt = std::make_unique<Stmt>(Stmt::Type::Repeat);
        if (peek().type != TokenType::Number) return nullptr;
        {
            // float -> int is undefined outside int's range; reject instead.
            const Token& countTok = peek();
            const float count = numberValue(advance());
            if (count >= -2147483648.0f && count < 2147483648.0f) {
                stmt->repeatCount = static_cast<int>(count);
            } else {
                deferError(countTok.line, "repeat count out of range: " + fm::numberExcerpt(countTok.text));
                stmt->repeatCount = 0;
            }
        }
        while (match(TokenType::Newline)) {}
        stmt->repeatBody = parseBlock();
        while (match(TokenType::Newline)) {}
        expectEnd("'repeat'", openLine);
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
        expectEnd("'while'", openLine);
        return stmt;
    }

    return nullptr;
}

inline std::unique_ptr<Stmt> Parser::parseSwitch() {
    // switch <expr> then <case>: <body> ... <default>: <body> end
    const std::size_t openLine = peek().line;
    acceptKeyword("switch");
    auto stmt = std::make_unique<Stmt>(Stmt::Type::Switch);
    stmt->switchExpr = parseExpression();
    if (!stmt->switchExpr) return nullptr;

    while (match(TokenType::Newline)) {}
    // `then` is optional when the block starts directly with case/default.
    if (!acceptKeyword("then") && !checkKeyword("case") && !checkKeyword("default"))
        return nullptr;
    while (match(TokenType::Newline)) {}

    stmt->switchBody = parseSwitchBlock();
    while (match(TokenType::Newline)) {}
    expectEnd("'switch'", openLine);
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
            caseStmt->conditionValue = numberValue(advance());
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
    const std::size_t openLine = peek().line;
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
    expectEnd("'for'", openLine);
    return stmt;
}

inline std::unique_ptr<Stmt> Parser::parseClass() {
    // class <Name> [extends <Parent>] then <methods> end
    const std::size_t openLine = peek().line;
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
                deferError(peek().line, "expected function definition");
                while (!atEnd() && peek().type != TokenType::Newline &&
                       peek().type != TokenType::Eof && !checkKeyword("end")) advance();
                continue;
            }
            stmt->classMethods.push_back(std::move(func));
        } else {
            // Field declaration or other statement — store in classBody
            auto s = parseStatement();
            if (s) stmt->classBody.push_back(std::move(s));
            else skipBadStatement();
        }
        match(TokenType::Newline);
    }
    expectEnd("class '" + stmt->className + "'", openLine);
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
        if (peek().type != TokenType::Identifier) {
            deferError(peek().line, "expected parameter name, got " +
                                        (peek().type == TokenType::Newline || peek().type == TokenType::Eof ? std::string("end of line") : peek().text));
            return params;
        }
        params.push_back(advance().text);
        if (peek().type == TokenType::Punctuation && peek().text == ",") {
            advance();
            continue;
        }
        break;
    }
    if (peek().type != TokenType::Punctuation || peek().text != ")") {
        deferError(peek().line, "expected ')' to close the parameter list");
        return params;
    }
    advance(); // skip ")"
    return params;
}

inline std::unique_ptr<FuncDef> Parser::parseFuncDef() {
    const std::size_t funcLine = peek().line;
    acceptKeyword("func");
    auto func = std::make_unique<FuncDef>();
    func->line = funcLine;
    if (peek().type != TokenType::Identifier) return nullptr;
    func->name = advance().text;
    func->params = parseParams();
    while (match(TokenType::Newline)) {}

    // Parse body statements until "end"
    while (!atEnd() && !checkKeyword("end")) {
        if (match(TokenType::Newline)) continue;
        if (atEnd()) break;

        auto stmt = parseStatement();
        if (!stmt) { skipBadStatement(); continue; }
        func->body.push_back(std::move(stmt));
        match(TokenType::Newline);
    }
    expectEnd("func '" + func->name + "'", funcLine);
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
        if (peek().type == TokenType::String &&
            (peek(1).type == TokenType::Newline || peek(1).type == TokenType::Eof)) {
            // String literal — store as a variable for codegen
            auto e = std::make_unique<Expr>(Expr::Kind::Variable);
            e->variable = "\"" + CodeGen::cppEscape(advance().text) + "\"";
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
        if (checkOp("=")) advance();  // optional: set x = 5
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
    while (true) {
        if (peek().type == TokenType::Number) {
            nums.push_back(numberValue(advance()));
        } else if (peek().type == TokenType::Operator && peek().text == "-" &&
                   peek(1).type == TokenType::Number) {
            // `set position 10 -5 0`: after a number the lexer emits '-' as an
            // operator; in a number list it is a sign.
            advance();
            nums.push_back(-numberValue(advance()));
        } else {
            break;
        }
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
        e->number = numberValue(advance());
        return e;
    }
    if (peek().type == TokenType::String) {
        auto e = std::make_unique<Expr>(Expr::Kind::String);
        e->strValue = advance().text;
        return e;
    }
    if (peek().type == TokenType::Keyword &&
        (peek().text == "true" || peek().text == "false")) {
        auto e = std::make_unique<Expr>(Expr::Kind::Bool);
        e->boolValue = advance().text == "true";
        return e;
    }
    if (peek().type == TokenType::Keyword && peek().text == "delta") {
        auto e = std::make_unique<Expr>(Expr::Kind::Variable);
        e->variable = "delta";
        advance();
        return e;
    }
    // Grouping: ( expr )   (GDScriptParser::parse_grouping)
    if (checkPunct("(")) {
        advance();
        auto inner = parseExpression();
        if (!inner || !checkPunct(")")) return nullptr;
        advance();
        return inner;
    }
    if (peek().type == TokenType::Identifier) {
        // Check for function call: name ( ... )
        if (peek(1).type == TokenType::Punctuation && peek(1).text == "(") {
            auto e = std::make_unique<Expr>(Expr::Kind::Call);
            e->callName = advance().text;
            advance(); // skip "("
            if (!checkPunct(")")) {
                while (true) {
                    auto arg = parseExpression();
                    if (!arg) return nullptr;
                    e->callArgs.push_back(std::move(arg));
                    if (checkPunct(",")) { advance(); continue; }
                    break;
                }
            }
            if (!checkPunct(")")) return nullptr;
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
            if (!checkPunct("]")) return nullptr;
            advance(); // skip "]"
            return e;
        }
        auto e = std::make_unique<Expr>(Expr::Kind::Variable);
        e->variable = advance().text;
        return e;
    }
    return nullptr;
}

inline std::unique_ptr<Expr> Parser::parseUnary() {
    if (checkOp("-")) {
        advance();
        auto operand = parseUnary();
        if (!operand) return nullptr;
        // Fold -<number> into a literal (GDScript reduces constant unary ops).
        if (operand->kind == Expr::Kind::Number) {
            operand->number = -operand->number;
            return operand;
        }
        auto e = std::make_unique<Expr>(Expr::Kind::Unary, "-");
        e->left = std::move(operand);
        return e;
    }
    return parseFactor();
}

namespace detail {
template <typename Next>
inline std::unique_ptr<Expr> parseBinaryLevel(
    Next next, const std::function<const char*()>& matchOp,
    const std::function<void()>& consume) {
    auto left = next();
    if (!left) return nullptr;
    while (const char* op = matchOp()) {
        consume();
        auto right = next();
        if (!right) return nullptr;
        auto bin = std::make_unique<Expr>(Expr::Kind::Binary, op);
        bin->left = std::move(left);
        bin->right = std::move(right);
        left = std::move(bin);
    }
    return left;
}
} // namespace detail

inline std::unique_ptr<Expr> Parser::parseTerm() {
    return detail::parseBinaryLevel(
        [this] { return parseUnary(); },
        [this]() -> const char* {
            if (checkOp("*")) return "*";
            if (checkOp("/")) return "/";
            if (checkOp("%")) return "%";
            return nullptr;
        },
        [this] { advance(); });
}

inline std::unique_ptr<Expr> Parser::parseAdditive() {
    return detail::parseBinaryLevel(
        [this] { return parseTerm(); },
        [this]() -> const char* {
            if (checkOp("+")) return "+";
            if (checkOp("-")) return "-";
            return nullptr;
        },
        [this] { advance(); });
}

inline std::unique_ptr<Expr> Parser::parseComparison() {
    return detail::parseBinaryLevel(
        [this] { return parseAdditive(); },
        [this]() -> const char* {
            static const char* ops[] = {"<=", ">=", "==", "!=", "<", ">"};
            for (const char* op : ops) if (checkOp(op)) return op;
            return nullptr;
        },
        [this] { advance(); });
}

inline std::unique_ptr<Expr> Parser::parseNot() {
    if (checkOp("!") || checkKeyword("not")) {
        advance();
        auto operand = parseNot();
        if (!operand) return nullptr;
        auto e = std::make_unique<Expr>(Expr::Kind::Unary, "!");
        e->left = std::move(operand);
        return e;
    }
    return parseComparison();
}

inline std::unique_ptr<Expr> Parser::parseLogicalAnd() {
    return detail::parseBinaryLevel(
        [this] { return parseNot(); },
        [this]() -> const char* {
            return (checkOp("&&") || checkKeyword("and")) ? "&&" : nullptr;
        },
        [this] { advance(); });
}

inline std::unique_ptr<Expr> Parser::parseLogicalOr() {
    return detail::parseBinaryLevel(
        [this] { return parseLogicalAnd(); },
        [this]() -> const char* {
            return (checkOp("||") || checkKeyword("or")) ? "||" : nullptr;
        },
        [this] { advance(); });
}

inline std::unique_ptr<Expr> Parser::parseExpression() {
    return parseLogicalOr();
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
        return "\"" + cppEscape(expr.strValue) + "\"";
    case Expr::Kind::Bool:
        return expr.boolValue ? "true" : "false";
    case Expr::Kind::Unary:
        return "(" + expr.op + genExpr(*expr.left) + ")";
    case Expr::Kind::Variable:
        if (expr.variable == "delta") return "static_cast<float>(deltaTime)";
        return expr.variable;
    case Expr::Kind::Binary:
        if (expr.op == "INDEX") {
            return expr.variable + "[" + genExpr(*expr.left) + "]";
        }
        // String concatenation: if either side is a string, use +
        if (expr.op == "+") {
            // "a" + "b" / "a" + x would be pointer arithmetic in C++: promote a
            // string-literal left operand to std::string.
            std::string lhs = genExpr(*expr.left);
            if (expr.left->kind == Expr::Kind::String) lhs = "std::string(" + lhs + ")";
            return "(" + lhs + " + " + genExpr(*expr.right) + ")";
        }
        if (expr.op == "%") {
            return "std::fmod(" + genExpr(*expr.left) + ", " +
                   genExpr(*expr.right) + ")";
        }
        return "(" + genExpr(*expr.left) + " " + expr.op + " " +
               genExpr(*expr.right) + ")";
    case Expr::Kind::Call: {
        std::string args;
        for (std::size_t i = 0; i < expr.callArgs.size(); ++i) {
            if (i > 0) args += ", ";
            args += genExpr(*expr.callArgs[i]);
        }
        return builtinName(expr.callName) + "(" + args + ")";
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
        std::string var = cppIdent(name);
        out += "    auto* " + var + " = scene.createGameObject(\"" + cppEscape(name) + "\");\n";
        currentVar_ = var;
        break;
    }
    case Stmt::Type::Get: {
        std::string name = stmt.args.empty() ? "node" : stmt.args[0];
        std::string var = cppIdent(name);
        out += "    auto* " + var + " = scene.getNode(\"" + cppEscape(name) + "\");\n";
        currentVar_ = var;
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
            // GameObject::setRotation takes a Quat; FM Script gives Euler
            // degrees (Godot rotation_degrees convention, YXZ order).
            std::string args = vec.substr(vec.find('(') + 1);
            args.pop_back();
            out += "    " + var + "->setRotation(fm_euler_deg(" + args + "));\n";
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
        } else if (stmt.printExpr && isStringExpr(*stmt.printExpr)) {
            out += "    std::printf(\"%s\\n\", std::string(" + val + ").c_str());\n";
        } else if (stmt.printExpr && stmt.printExpr->kind == Expr::Kind::Bool) {
            out += "    std::printf(\"%s\\n\", " + val + " ? \"true\" : \"false\");\n";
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
        out += "    {\n";
        for (const auto& caseStmt : stmt.switchBody) {
            if (caseStmt->type == Stmt::Type::Elif &&
                caseStmt->conditionValue < -900000.0f) {
                // Default case
                out += "    default:\n    {\n";
                for (const auto& b : caseStmt->thenBody) genStmt(*b, out);
                out += "    }\n";
            } else {
                auto fmtF = [](float v) {
                    std::string s = std::to_string(v);
                    if (s.find('.') != std::string::npos) {
                        while (!s.empty() && s.back() == '0') s.pop_back();
                        if (!s.empty() && s.back() == '.') s.pop_back();
                    }
                    return s;
                };
                out += "    case " + fmtF(caseStmt->conditionValue) + ":\n    {\n";
                for (const auto& b : caseStmt->thenBody) genStmt(*b, out);
                out += "    }\n";
                out += "    break;\n";
            }
        }
        out += "    }\n";
        break;
    }
    case Stmt::Type::For: {
        out += "    for (float " + stmt.forVar + " = " + genExpr(*stmt.forStart) +
               "; " + stmt.forVar + " <= " + genExpr(*stmt.forEnd) + "; ++" +
               stmt.forVar + ")\n    {\n";
        for (const auto& b : stmt.forBody) genStmt(*b, out);
        out += "    }\n";
        break;
    }
    case Stmt::Type::New: {
        if (!stmt.newVarName.empty()) {
            out += "    auto* " + stmt.newVarName + " = new " + stmt.newClassName + "();\n";
            currentVar_ = stmt.newVarName;
        } else {
            // Anonymous instantiation — just allocate and discard
            out += "    new " + stmt.newClassName + "();\n";
        }
        break;
    }
    }
}

inline bool CodeGen::isStringExpr(const Expr& e) const {
    switch (e.kind) {
    case Expr::Kind::String: return true;
    case Expr::Kind::Variable: return stringVars_.count(e.variable) > 0;
    case Expr::Kind::Binary:
        if (e.op != "+") return false;
        return (e.left && isStringExpr(*e.left)) || (e.right && isStringExpr(*e.right));
    case Expr::Kind::Call:
        return e.callName == "upper" || e.callName == "lower" ||
               e.callName == "fm_upper" || e.callName == "fm_lower";
    default: return false;
    }
}

inline void CodeGen::collectDecls(const Stmt& stmt,
                                  std::unordered_set<std::string>& declared,
                                  std::string& out, const std::string& indent) {
    if (stmt.type == Stmt::Type::SetVar && !stmt.varName.empty() &&
        stmt.varName != "delta" && declared.insert(stmt.varName).second) {
        if (stmt.expr && isStringExpr(*stmt.expr)) {
            stringVars_.insert(stmt.varName);
            out += indent + "std::string " + stmt.varName + " = \"\";\n";
        } else {
            out += indent + "float " + stmt.varName + " = 0.0f;\n";
        }
    }
    if (stmt.type == Stmt::Type::Array && !stmt.arrayName.empty() &&
        declared.insert(stmt.arrayName).second) {
        out += indent + "std::vector<float> " + stmt.arrayName + "(10);\n";
    }
    if ((stmt.type == Stmt::Type::If || stmt.type == Stmt::Type::Elif) &&
        !stmt.conditionVar.empty() && declared.insert(stmt.conditionVar).second) {
        out += indent + "float " + stmt.conditionVar + " = 0.0f;\n";
    }
    if (stmt.type == Stmt::Type::Class) return;  // members live in the class
    for (const auto& b : stmt.thenBody) collectDecls(*b, declared, out, indent);
    for (const auto& b : stmt.elseBody) collectDecls(*b, declared, out, indent);
    for (const auto& b : stmt.repeatBody) collectDecls(*b, declared, out, indent);
    for (const auto& b : stmt.whileBody) collectDecls(*b, declared, out, indent);
    for (const auto& b : stmt.forBody) collectDecls(*b, declared, out, indent);
    for (const auto& b : stmt.switchBody) collectDecls(*b, declared, out, indent);
}

inline void CodeGen::genFunc(const FuncDef& func, std::string& out) {
    out += "float " + func.name + "(";
    std::unordered_set<std::string> declared;
    for (std::size_t i = 0; i < func.params.size(); ++i) {
        if (i > 0) out += ", ";
        out += "float " + func.params[i];
        declared.insert(func.params[i]);
    }
    out += ")\n{\n";
    // Locals assigned in the body (previously undeclared -> C++ error).
    for (const auto& stmt : func.body) collectDecls(*stmt, declared, out, "    ");
    for (const auto& stmt : func.body) {
        genStmt(*stmt, out);
    }
    out += "    return 0;\n}\n";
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
        std::unordered_set<std::string> declared(method->params.begin(),
                                                 method->params.end());
        for (const auto& stmt : method->body)
            collectDecls(*stmt, declared, out, "        ");
        for (const auto& stmt : method->body) {
            genStmt(*stmt, out);
        }
        out += "        return 0;\n";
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
    out += "#include <string>\n";
    out += "#include <vector>\n";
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
    out += "static fm::Quat fm_euler_deg(float x, float y, float z) { const float k = 3.14159265f / 180.0f; return fm::Quat::fromAxisAngle(fm::Vec3(0, 1, 0), y * k) * fm::Quat::fromAxisAngle(fm::Vec3(1, 0, 0), x * k) * fm::Quat::fromAxisAngle(fm::Vec3(0, 0, 1), z * k); }\n";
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
    // Declare every variable assigned anywhere in main() up front
    // (recurses into if/elif/else, loops and switch cases).
    std::unordered_set<std::string> declared;
    for (const auto& stmt : script_.statements)
        collectDecls(*stmt, declared, out, "    ");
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

// English-like FM Script preprocessor (keeps 100% compatibility with classic syntax).
// Transforms readable English event headers, statements, and comparisons into
// canonical FM Script lines while leaving string literals and classic syntax intact.
inline std::string fmScriptEnglishRewriteOutsideStrings(const std::string& line) {
    struct Rule { const char* from; const char* to; };
    static const Rule kRules[] = {
        {" is greater than or equal to ", " >= "},
        {" is less than or equal to ", " <= "},
        {" is not equal to ", " != "},
        {" is equal to ", " == "},
        {" is greater than ", " > "},
        {" is less than ", " < "},
        {" is at least ", " >= "},
        {" is at most ", " <= "},
        {" is above ", " > "},
        {" is below ", " < "},
        {" is over ", " > "},
        {" is under ", " < "},
        {" is not ", " != "},
        {" equals ", " == "},
        {" is ", " == "},
        {" and ", " && "},
        {" or ", " || "},
    };
    std::string out;
    std::size_t i = 0;
    while (i < line.size()) {
        if (line[i] == '"' || line[i] == '\'') {
            char q = line[i];
            out += line[i++];
            while (i < line.size()) {
                out += line[i];
                if (line[i] == '\\' && i + 1 < line.size()) { out += line[++i]; ++i; continue; }
                if (line[i++] == q) break;
            }
            continue;
        }
        bool matched = false;
        for (const auto& r : kRules) {
            std::size_t n = std::strlen(r.from);
            if (i + n <= line.size() && line.compare(i, n, r.from) == 0) {
                out += r.to;
                i += n;
                matched = true;
                break;
            }
        }
        if (!matched) out += line[i++];
    }
    return out;
}

inline std::string preprocessEnglishFMScript(const std::string& source) {
    std::string result;
    std::size_t pos = 0;
    auto trim = [](const std::string& s) {
        std::size_t a = s.find_first_not_of(" \t\r");
        if (a == std::string::npos) return std::string();
        std::size_t b = s.find_last_not_of(" \t\r");
        return s.substr(a, b - a + 1);
    };
    auto stripQuotes = [](const std::string& s) {
        if (s.size() >= 2 && ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')))
            return s.substr(1, s.size() - 2);
        return s;
    };
    auto sanitizeId = [](const std::string& s) {
        std::string out;
        for (char c : s) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') out += c;
            else if (c == ' ' || c == '-') out += '_';
        }
        return out.empty() ? std::string("event") : out;
    };

    while (pos <= source.size()) {
        std::size_t nl = source.find('\n', pos);
        std::string raw = (nl == std::string::npos) ? source.substr(pos) : source.substr(pos, nl - pos);
        std::string s = trim(raw);
        std::string outLine = raw;

        if (s == "when ready" || s == "on ready") {
            outLine = "func ready()";
        } else if (s == "when updated" || s == "when update" || s == "every frame") {
            outLine = "func update(dt)";
        } else if (s == "when clicked" || s == "on click") {
            outLine = "func on_click()";
        } else if (s.rfind("when key ", 0) == 0) {
            std::string rest = trim(s.substr(9));
            if (rest.size() > 8 && rest.substr(rest.size() - 8) == " pressed")
                rest = trim(rest.substr(0, rest.size() - 8));
            outLine = "func on_key_" + sanitizeId(stripQuotes(rest)) + "()";
        } else if (s.rfind("when timer ", 0) == 0) {
            std::string rest = trim(s.substr(11));
            for (const char* suf : {" finishes", " finished", " timeout"}) {
                std::size_t sl = std::strlen(suf);
                if (rest.size() > sl && rest.substr(rest.size() - sl) == suf)
                    rest = trim(rest.substr(0, rest.size() - sl));
            }
            outLine = "func on_timer_" + sanitizeId(stripQuotes(rest)) + "()";
        } else if (s.rfind("when collides with ", 0) == 0) {
            outLine = "func on_collide_" + sanitizeId(stripQuotes(trim(s.substr(19)))) + "()";
        } else if (s.rfind("remember ", 0) == 0) {
            outLine = "set " + fmScriptEnglishRewriteOutsideStrings(trim(s.substr(9)));
        } else if (s.rfind("let ", 0) == 0) {
            outLine = "set " + fmScriptEnglishRewriteOutsideStrings(trim(s.substr(4)));
        } else if (s.rfind("say ", 0) == 0) {
            outLine = "print " + trim(s.substr(4));
        } else if (s.rfind("show ", 0) == 0 && s != "show self") {
            outLine = "print " + trim(s.substr(5));
        } else if (s.rfind("repeat ", 0) == 0 && s.size() > 6 && s.substr(s.size() - 6) == " times") {
            outLine = "repeat " + trim(s.substr(7, s.size() - 13));
        } else if (s.rfind("change ", 0) == 0 || s.rfind("increase ", 0) == 0 || s.rfind("decrease ", 0) == 0) {
            bool dec = s.rfind("decrease ", 0) == 0;
            std::size_t pfx = s.find(' ');
            std::string rest = trim(s.substr(pfx + 1));
            std::size_t byPos = rest.find(" by ");
            if (byPos != std::string::npos) {
                std::string v = trim(rest.substr(0, byPos));
                std::string amt = trim(rest.substr(byPos + 4));
                outLine = "set " + v + (dec ? " -= " : " += ") + amt;
            }
        } else if (s.rfind("if ", 0) == 0 || s.rfind("elif ", 0) == 0 || s.rfind("while ", 0) == 0) {
            outLine = fmScriptEnglishRewriteOutsideStrings(raw);
        }

        result += outLine;
        if (nl == std::string::npos) break;
        result += '\n';
        pos = nl + 1;
    }
    return result;
}

inline bool ScriptCompiler::compile(const std::string& source) {
    ast_ = Script{};
    cppSource_.clear();
    errors_.clear();

    warnings_.clear();
    const std::string normalized = preprocessEnglishFMScript(source);
    Lexer lexer(normalized);
    std::vector<Token> tokens = lexer.tokenize();

    Parser parser(tokens);
    ast_ = parser.parse();
    errors_ = lexer.errors();
    errors_.insert(errors_.end(), ast_.errors.begin(), ast_.errors.end());

    if (errors_.empty()) {
        ScriptSemanticChecker checker;
        checker.check(ast_);
        errors_.insert(errors_.end(), checker.errors.begin(), checker.errors.end());
        warnings_ = checker.warnings;
    }
    ast_.errors = errors_;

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
