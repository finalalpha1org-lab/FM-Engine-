#pragma once
// FM Engine — Custom / Script Nodes (Step 18h).
//
// User-defined blank nodes whose behavior is a script expression
// evaluated at runtime. Built on the Flow node registry (Step 18f
// foundation) so script nodes serialize/deserialize through the same
// createFlowNode() factory as built-in and group nodes.
//
// Design (matches the 18h planning notes):
//
//   Pin Marshaling   — input pins (Float/Vec2/Vec3/Vec4/Bool) are
//                      exposed to the script as variables by name; the
//                      script's scalar result is cast back to the
//                      output FlowPin.
//
//   Dual Evaluation  — CPU execute() evaluates the expression against
//                      input pin values; emitMaterialWGSL() translates
//                      the SAME expression AST to WGSL (dual parity).
//                      If translation is unsupported, a fallback/error
//                      guard is emitted so the shader stays valid.
//
//   Registry         — ScriptNode is registered via registerFlowNodeType
//                      ("ScriptNode"); the expression lives in
//                      FlowNode::params and round-trips through
//                      serialize/deserialize.
//
// The script expression language is a small scalar expression grammar:
//   numbers, input-pin variables, + - * /, comparisons, and a set of
//   math functions (lerp, mix, clamp, abs, sin, cos, min, max, sqrt).

#include "rendering/MaterialNodes.h"
#include "scripting/Flow.h"

#include <cmath>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Script expression AST
// ============================================================================

struct ScriptExpr {
    enum class Kind { Number, Variable, Binary, Call, Paren };
    Kind kind = Kind::Number;
    double number = 0.0;              // Kind::Number
    std::string variable;             // Kind::Variable
    std::string op;                   // Kind::Binary: + - * / < > <= >= == !=
    std::unique_ptr<ScriptExpr> left; // Kind::Binary / Paren
    std::unique_ptr<ScriptExpr> right;
    std::string callName;             // Kind::Call
    std::vector<std::unique_ptr<ScriptExpr>> args;  // Kind::Call
};

// ============================================================================
// Expression parser (recursive descent)
// ============================================================================
// Grammar (lowest to highest precedence):
//   expr    := term (('+' | '-') term)*
//   term    := factor (('*' | '/') factor)*
//   factor  := NUMBER | IDENT | IDENT '(' args ')' | '(' expr ')'
//   args    := expr (',' expr)*
// Comparison operators (< > <= >= == !=) are handled at the expr level
// as a lower-precedence tier than + -.

class ScriptExprParser {
public:
    explicit ScriptExprParser(const std::string& src)
        : src_(src) {}

    // Parses a full expression. Returns nullptr on error.
    std::unique_ptr<ScriptExpr> parse() {
        skipWhitespace();
        auto e = parseComparison();
        skipWhitespace();
        if (pos_ != src_.size()) return nullptr;  // trailing garbage
        return e;
    }

    const std::string& error() const { return error_; }

private:
    const std::string& src_;
    std::size_t pos_ = 0;
    std::string error_;

    bool atEnd() const { return pos_ >= src_.size(); }
    char peek() const { return atEnd() ? '\0' : src_[pos_]; }
    char advance() { return atEnd() ? '\0' : src_[pos_++]; }

    void skipWhitespace() {
        while (!atEnd() && (src_[pos_] == ' ' || src_[pos_] == '\t' ||
                            src_[pos_] == '\n' || src_[pos_] == '\r'))
            ++pos_;
    }

    std::string readNumber() {
        std::size_t start = pos_;
        if (peek() == '-' || peek() == '+') ++pos_;
        while (!atEnd() && (std::isdigit(static_cast<unsigned char>(src_[pos_])) ||
                            src_[pos_] == '.' || src_[pos_] == 'e' ||
                            src_[pos_] == 'E' ||
                            ((src_[pos_] == '-' || src_[pos_] == '+') &&
                             (src_[pos_ - 1] == 'e' || src_[pos_ - 1] == 'E'))))
            ++pos_;
        return src_.substr(start, pos_ - start);
    }

    std::string readIdent() {
        std::size_t start = pos_;
        while (!atEnd() && (std::isalnum(static_cast<unsigned char>(src_[pos_])) ||
                            src_[pos_] == '_' || src_[pos_] == '.'))
            ++pos_;
        return src_.substr(start, pos_ - start);
    }

    std::unique_ptr<ScriptExpr> parseComparison() {
        auto left = parseAddSub();
        if (!left) return nullptr;
        skipWhitespace();
        while (!atEnd() && (src_.compare(pos_, 2, "<=") == 0 ||
                            src_.compare(pos_, 2, ">=") == 0 ||
                            src_.compare(pos_, 2, "==") == 0 ||
                            src_.compare(pos_, 2, "!=") == 0)) {
            std::string op = src_.substr(pos_, 2);
            pos_ += 2;
            auto right = parseAddSub();
            auto be = std::make_unique<ScriptExpr>();
            be->kind = ScriptExpr::Kind::Binary;
            be->op = op;
            be->left = std::move(left);
            be->right = std::move(right);
            left = std::move(be);
            skipWhitespace();
        }
        if (!atEnd() && (peek() == '<' || peek() == '>')) {
            std::string op(1, advance());
            auto right = parseAddSub();
            auto be = std::make_unique<ScriptExpr>();
            be->kind = ScriptExpr::Kind::Binary;
            be->op = op;
            be->left = std::move(left);
            be->right = std::move(right);
            left = std::move(be);
        }
        return left;
    }

    std::unique_ptr<ScriptExpr> parseAddSub() {
        auto left = parseMulDiv();
        if (!left) return nullptr;
        skipWhitespace();
        while (!atEnd() && (peek() == '+' || peek() == '-')) {
            std::string op(1, advance());
            auto right = parseMulDiv();
            if (!right) return nullptr;
            auto be = std::make_unique<ScriptExpr>();
            be->kind = ScriptExpr::Kind::Binary;
            be->op = op;
            be->left = std::move(left);
            be->right = std::move(right);
            left = std::move(be);
            skipWhitespace();
        }
        return left;
    }

    std::unique_ptr<ScriptExpr> parseMulDiv() {
        auto left = parseFactor();
        if (!left) return nullptr;
        skipWhitespace();
        while (!atEnd() && (peek() == '*' || peek() == '/')) {
            std::string op(1, advance());
            auto right = parseFactor();
            if (!right) return nullptr;
            auto be = std::make_unique<ScriptExpr>();
            be->kind = ScriptExpr::Kind::Binary;
            be->op = op;
            be->left = std::move(left);
            be->right = std::move(right);
            left = std::move(be);
            skipWhitespace();
        }
        return left;
    }

    std::unique_ptr<ScriptExpr> parseFactor() {
        skipWhitespace();
        if (atEnd()) {
            error_ = "unexpected end of expression";
            return nullptr;
        }
        // Parenthesized expression.
        if (peek() == '(') {
            advance();
            auto e = parseComparison();
            if (!e) return nullptr;
            skipWhitespace();
            if (peek() != ')') {
                error_ = "expected ')'";
                return nullptr;
            }
            advance();
            auto p = std::make_unique<ScriptExpr>();
            p->kind = ScriptExpr::Kind::Paren;
            p->left = std::move(e);
            return p;
        }
        // Number.
        if (std::isdigit(static_cast<unsigned char>(peek())) ||
            (peek() == '-' && pos_ + 1 < src_.size() &&
             std::isdigit(static_cast<unsigned char>(src_[pos_ + 1]))) ||
            (peek() == '+' && pos_ + 1 < src_.size() &&
             std::isdigit(static_cast<unsigned char>(src_[pos_ + 1])))) {
            auto n = std::make_unique<ScriptExpr>();
            n->kind = ScriptExpr::Kind::Number;
            n->number = std::stod(readNumber());
            return n;
        }
        // Identifier (variable or function call).
        if (std::isalpha(static_cast<unsigned char>(peek())) || peek() == '_') {
            std::string id = readIdent();
            skipWhitespace();
            if (peek() == '(') {
                advance();
                auto call = std::make_unique<ScriptExpr>();
                call->kind = ScriptExpr::Kind::Call;
                call->callName = id;
                skipWhitespace();
                if (peek() != ')') {
                    do {
                        auto a = parseComparison();
                        if (!a) return nullptr;
                        call->args.push_back(std::move(a));
                        skipWhitespace();
                    } while (peek() == ',' && (advance(), skipWhitespace(), true));
                }
                if (peek() != ')') {
                    error_ = "expected ')' in call";
                    return nullptr;
                }
                advance();
                return call;
            }
            auto v = std::make_unique<ScriptExpr>();
            v->kind = ScriptExpr::Kind::Variable;
            v->variable = id;
            return v;
        }
        error_ = "unexpected character in expression";
        return nullptr;
    }
};

// ============================================================================
// CPU evaluation
// ============================================================================
// Evaluates a ScriptExpr against a variable map (input pin name ->
// scalar value). Vector inputs are read component-wise via the
// "name.x" / "name.y" / ... variable convention. Returns NaN on
// error (e.g. unknown variable, division by zero is 0).

inline double evalScriptExpr(const ScriptExpr& e,
                             const std::map<std::string, double>& vars) {
    switch (e.kind) {
        case ScriptExpr::Kind::Number:
            return e.number;
        case ScriptExpr::Kind::Variable: {
            auto it = vars.find(e.variable);
            if (it == vars.end()) return std::nan("");
            return it->second;
        }
        case ScriptExpr::Kind::Paren:
            return evalScriptExpr(*e.left, vars);
        case ScriptExpr::Kind::Binary: {
            double l = evalScriptExpr(*e.left, vars);
            double r = evalScriptExpr(*e.right, vars);
            if (e.op == "+") return l + r;
            if (e.op == "-") return l - r;
            if (e.op == "*") return l * r;
            if (e.op == "/") return r != 0.0 ? l / r : 0.0;
            if (e.op == "<") return (l < r) ? 1.0 : 0.0;
            if (e.op == ">") return (l > r) ? 1.0 : 0.0;
            if (e.op == "<=") return (l <= r) ? 1.0 : 0.0;
            if (e.op == ">=") return (l >= r) ? 1.0 : 0.0;
            if (e.op == "==") return (l == r) ? 1.0 : 0.0;
            if (e.op == "!=") return (l != r) ? 1.0 : 0.0;
            return std::nan("");
        }
        case ScriptExpr::Kind::Call: {
            if (e.args.empty()) return std::nan("");
            double a = evalScriptExpr(*e.args[0], vars);
            double b = e.args.size() > 1 ? evalScriptExpr(*e.args[1], vars) : 0.0;
            double c = e.args.size() > 2 ? evalScriptExpr(*e.args[2], vars) : 0.0;
            if (e.callName == "lerp" || e.callName == "mix")
                return a + (b - a) * c;
            if (e.callName == "clamp")
                return std::max(std::min(a, c), b);  // clamp(x, lo, hi)
            if (e.callName == "abs") return std::abs(a);
            if (e.callName == "sin") return std::sin(a);
            if (e.callName == "cos") return std::cos(a);
            if (e.callName == "sqrt") return std::sqrt(a);
            if (e.callName == "min") return std::min(a, b);
            if (e.callName == "max") return std::max(a, b);
            return std::nan("");
        }
    }
    return std::nan("");
}

// ============================================================================
// WGSL emission (dual parity)
// ============================================================================
// Translates a ScriptExpr to a WGSL expression string. Input pin
// variables become the parent graph's variable references (passed in
// `varMap`). Returns an empty string if the expression cannot be
// translated (the caller emits a fallback guard).

inline std::string emitScriptExprWgsl(const ScriptExpr& e,
                                      const std::map<std::string, std::string>& varMap) {
    switch (e.kind) {
        case ScriptExpr::Kind::Number: {
            std::ostringstream os;
            os << e.number << "f";
            return os.str();
        }
        case ScriptExpr::Kind::Variable: {
            auto it = varMap.find(e.variable);
            if (it == varMap.end()) return "";
            return it->second;
        }
        case ScriptExpr::Kind::Paren: {
            std::string inner = emitScriptExprWgsl(*e.left, varMap);
            if (inner.empty()) return "";
            return "(" + inner + ")";
        }
        case ScriptExpr::Kind::Binary: {
            std::string l = emitScriptExprWgsl(*e.left, varMap);
            std::string r = emitScriptExprWgsl(*e.right, varMap);
            if (l.empty() || r.empty()) return "";
            if (e.op == "+") return "(" + l + " + " + r + ")";
            if (e.op == "-") return "(" + l + " - " + r + ")";
            if (e.op == "*") return "(" + l + " * " + r + ")";
            if (e.op == "/") return "(" + l + " / " + r + ")";
            if (e.op == "<") return "(" + l + " < " + r + ")";
            if (e.op == ">") return "(" + l + " > " + r + ")";
            if (e.op == "<=") return "(" + l + " <= " + r + ")";
            if (e.op == ">=") return "(" + l + " >= " + r + ")";
            if (e.op == "==") return "(" + l + " == " + r + ")";
            if (e.op == "!=") return "(" + l + " != " + r + ")";
            return "";
        }
        case ScriptExpr::Kind::Call: {
            std::vector<std::string> args;
            for (const auto& a : e.args) {
                std::string sa = emitScriptExprWgsl(*a, varMap);
                if (sa.empty()) return "";
                args.push_back(sa);
            }
            std::string joined;
            for (std::size_t i = 0; i < args.size(); ++i) {
                if (i) joined += ", ";
                joined += args[i];
            }
            if (e.callName == "lerp" || e.callName == "mix")
                return "lerp(" + joined + ")";
            if (e.callName == "clamp")
                return "clamp(" + joined + ")";
            if (e.callName == "abs") return "abs(" + joined + ")";
            if (e.callName == "sin") return "sin(" + joined + ")";
            if (e.callName == "cos") return "cos(" + joined + ")";
            if (e.callName == "sqrt") return "sqrt(" + joined + ")";
            if (e.callName == "min") return "min(" + joined + ")";
            if (e.callName == "max") return "max(" + joined + ")";
            return "";  // unknown function -> fallback
        }
    }
    return "";
}

// ============================================================================
// ScriptNode — a custom node driven by a script expression
// ============================================================================

class ScriptNode : public MaterialNode {
public:
    ScriptNode() {
        type = "ScriptNode";
        label = "Script Node";
        outputs.push_back({"result", PinType::Float});
        params = JsonValue::makeObject({
            {"expr", JsonValue::makeString("0.0")},
            {"outputType", JsonValue::makeString("float")}});
    }

    // Builds the variable map from input pin values. Vector pins
    // contribute "name.x/y/z/w" scalar variables plus "name" as the
    // first component. Float/Int/Bool pins contribute "name".
    static std::map<std::string, double> buildVars(const FlowNode& node) {
        std::map<std::string, double> vars;
        for (const auto& pin : node.inputs) {
            switch (pin.type) {
                case PinType::Float:
                    vars[pin.name] = pin.floatValue;
                    break;
                case PinType::Int:
                    vars[pin.name] = static_cast<double>(pin.intValue);
                    break;
                case PinType::Bool:
                    vars[pin.name] = pin.boolValue ? 1.0 : 0.0;
                    break;
                case PinType::Vec2:
                    vars[pin.name] = pin.vec2Value.x;
                    vars[pin.name + ".x"] = pin.vec2Value.x;
                    vars[pin.name + ".y"] = pin.vec2Value.y;
                    break;
                case PinType::Vec3:
                    vars[pin.name] = pin.vec3Value.x;
                    vars[pin.name + ".x"] = pin.vec3Value.x;
                    vars[pin.name + ".y"] = pin.vec3Value.y;
                    vars[pin.name + ".z"] = pin.vec3Value.z;
                    break;
                case PinType::Vec4:
                    vars[pin.name] = pin.vec4Value.x;
                    vars[pin.name + ".x"] = pin.vec4Value.x;
                    vars[pin.name + ".y"] = pin.vec4Value.y;
                    vars[pin.name + ".z"] = pin.vec4Value.z;
                    vars[pin.name + ".w"] = pin.vec4Value.w;
                    break;
                default:
                    break;
            }
        }
        return vars;
    }

    // Parses the expression from params. Returns nullptr on parse error.
    std::unique_ptr<ScriptExpr> parseExpr() const {
        std::string expr = paramString(*this, "expr", "0.0");
        ScriptExprParser parser(expr);
        return parser.parse();
    }

    void execute(FlowContext&) override {
        auto parsed = parseExpr();
        if (!parsed) {
            outputs[0].floatValue = 0.0f;
            return;
        }
        std::map<std::string, double> vars = buildVars(*this);
        double result = evalScriptExpr(*parsed, vars);
        outputs[0].floatValue =
            std::isnan(result) ? 0.0f : static_cast<float>(result);
    }

    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        auto parsed = parseExpr();
        const std::string outv = outVar(nodeIdx, 0);

        if (!parsed) {
            out << "    var " << outv
                << " : f32 = 0.0f; // (script node: parse error)\n";
            return;
        }

        // Build the WGSL variable map: input pin name -> variable ref.
        std::map<std::string, std::string> varMap;
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            if (auto* v = emit(static_cast<int>(i))) {
                const std::string& ref = *v;
                const FlowPin& pin = inputs[i];
                varMap[pin.name] = ref;
                // Component access for vector pins.
                if (pin.type == PinType::Vec2) {
                    varMap[pin.name + ".x"] = ref + ".x";
                    varMap[pin.name + ".y"] = ref + ".y";
                } else if (pin.type == PinType::Vec3) {
                    varMap[pin.name + ".x"] = ref + ".x";
                    varMap[pin.name + ".y"] = ref + ".y";
                    varMap[pin.name + ".z"] = ref + ".z";
                } else if (pin.type == PinType::Vec4) {
                    varMap[pin.name + ".x"] = ref + ".x";
                    varMap[pin.name + ".y"] = ref + ".y";
                    varMap[pin.name + ".z"] = ref + ".z";
                    varMap[pin.name + ".w"] = ref + ".w";
                }
            }
        }

        std::string wgsl = emitScriptExprWgsl(*parsed, varMap);
        if (wgsl.empty()) {
            // Fallback/error guard: the expression could not be
            // translated to WGSL; emit a safe default so the shader
            // remains valid.
            out << "    var " << outv
                << " : f32 = 0.0f; // (script node: WGSL translation"
                << " unsupported)\n";
            return;
        }
        out << "    var " << outv << " : f32 = " << wgsl << ";\n";
    }
};

// ============================================================================
// Registration
// ============================================================================

// Registers the ScriptNode type with the Flow node registry.
inline void registerScriptNodes() {
    registerFlowNodeType("ScriptNode",
                         []() { return std::make_unique<ScriptNode>(); });
}

} // namespace fm
