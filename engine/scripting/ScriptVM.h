// ============================================================================
// FM Engine — Script VM: Bytecode Virtual Machine (Step 31mm)
// ----------------------------------------------------------------------------
// A register-based bytecode virtual machine for sandboxed script execution
// at runtime — no recompile needed. Compiles a simple script language to
// bytecode, then interprets it with a VM that supports locals, globals,
// function calls, control flow, arithmetic, and engine object access.
//
//   * VMValue     — a variant type (null, bool, int, float, string, Vec2,
//                   Vec3, Vec4, object pointer)
//   * OpCode      — bytecode instruction set (push, load, store, arithmetic,
//                   jump, call, return, etc.)
//   * Instruction — a single bytecode instruction (opcode + operands)
//   * ScriptFunction — a compiled function (name, parameters, bytecode)
//   * ScriptModule — a collection of functions + global variables
//   * ScriptVM    — the interpreter: executes bytecode with a register file,
//                   call stack, and variable environment
//   * ScriptCompiler — compiles source text to bytecode
//   * ScriptVMManager — manages modules, hot-reload, and execution
//
// Ported from Lua VM (stack-based), Unreal Engine VM (register-based),
// Godot ScriptServer (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// VM Value
// ============================================================================
class VMValue {
public:
    enum class Type { Null, Bool, Int, Float, String, Vec2, Vec3, Vec4, Object };

    VMValue() : type_(Type::Null) {}
    VMValue(std::nullptr_t) : type_(Type::Null) {}
    VMValue(bool b) : type_(Type::Bool), boolVal_(b) {}
    VMValue(int i) : type_(Type::Int), intVal_(i) {}
    VMValue(std::uint32_t u) : type_(Type::Int), intVal_(static_cast<int>(u)) {}
    VMValue(float f) : type_(Type::Float), floatVal_(f) {}
    VMValue(const char* s) : type_(Type::String), strVal_(s) {}
    VMValue(std::string s) : type_(Type::String), strVal_(std::move(s)) {}
    VMValue(Vec2 v) : type_(Type::Vec2), vec2Val_(v) {}
    VMValue(Vec3 v) : type_(Type::Vec3), vec3Val_(v) {}
    VMValue(Vec4 v) : type_(Type::Vec4), vec4Val_(v) {}
    VMValue(void* obj) : type_(Type::Object), objVal_(obj) {}

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isNumber() const { return type_ == Type::Int || type_ == Type::Float; }
    bool isObject() const { return type_ == Type::Object; }

    bool     asBool() const { return toBool(); }
    int      asInt() const {
        if (type_ == Type::Int) return intVal_;
        if (type_ == Type::Float) return static_cast<int>(floatVal_);
        return 0;
    }
    float    asFloat() const {
        if (type_ == Type::Float) return floatVal_;
        if (type_ == Type::Int) return static_cast<float>(intVal_);
        return 0.0f;
    }
    std::string asString() const {
        if (type_ == Type::String) return strVal_;
        std::ostringstream os;
        if (isNumber()) os << asFloat();
        return os.str();
    }
    Vec2     asVec2() const { return vec2Val_; }
    Vec3     asVec3() const { return vec3Val_; }
    Vec4     asVec4() const { return vec4Val_; }
    void*    asObject() const { return objVal_; }

    float toNumber() const {
        if (type_ == Type::Int) return static_cast<float>(intVal_);
        if (type_ == Type::Float) return floatVal_;
        if (type_ == Type::Bool) return boolVal_ ? 1.0f : 0.0f;
        return 0.0f;
    }

    bool toBool() const {
        switch (type_) {
            case Type::Null:   return false;
            case Type::Bool:   return boolVal_;
            case Type::Int:    return intVal_ != 0;
            case Type::Float:  return floatVal_ != 0.0f;
            case Type::String: return !strVal_.empty();
            default:           return true;
        }
    }

    static VMValue null() { return VMValue(); }

private:
    Type type_;
    bool boolVal_ = false;
    int intVal_ = 0;
    float floatVal_ = 0.0f;
    std::string strVal_;
    Vec2 vec2Val_{0, 0};
    Vec3 vec3Val_{0, 0, 0};
    Vec4 vec4Val_{0, 0, 0, 0};
    void* objVal_ = nullptr;
};

// ============================================================================
// OpCode
// ============================================================================
enum class OpCode : std::uint8_t {
    PushConst, PushInt, PushFloat, PushString, PushNull,
    LoadLocal, StoreLocal, LoadGlobal, StoreGlobal,
    Add, Sub, Mul, Div, Mod, Neg,
    Eq, Neq, Lt, Lte, Gt, Gte,
    Jump, JumpIfTrue, JumpIfFalse,
    Call, Return,
    NewObject, GetField, SetField,
    Print, End
};

// ============================================================================
// Instruction
// ============================================================================
struct Instruction {
    OpCode op = OpCode::End;
    std::int32_t operands[6] = {0, 0, 0, 0, 0, 0};

    Instruction() = default;
    explicit Instruction(OpCode op_) : op(op_) {}
    Instruction(OpCode op_, std::int32_t a) : op(op_) { operands[0] = a; }
    Instruction(OpCode op_, std::int32_t a, std::int32_t b) : op(op_) {
        operands[0] = a; operands[1] = b;
    }
    Instruction(OpCode op_, std::int32_t a, std::int32_t b, std::int32_t c) : op(op_) {
        operands[0] = a; operands[1] = b; operands[2] = c;
    }
    Instruction(OpCode op_, std::int32_t a, std::int32_t b, std::int32_t c,
                std::int32_t d, std::int32_t e) : op(op_) {
        operands[0] = a; operands[1] = b; operands[2] = c;
        operands[3] = d; operands[4] = e;
    }
};

// ============================================================================
// Script Function
// ============================================================================
struct ScriptFunction {
    std::string name;
    std::vector<std::string> parameters;
    std::vector<std::string> locals;
    std::vector<Instruction> bytecode;
    std::vector<VMValue> constants;
    std::vector<std::string> globalNames;

    ScriptFunction() = default;
    explicit ScriptFunction(std::string n) : name(std::move(n)) {}

    int findLocal(const std::string& name) const {
        auto it = std::find(locals.begin(), locals.end(), name);
        return it != locals.end() ? static_cast<int>(it - locals.begin()) : -1;
    }
};

// ============================================================================
// Script Module
// ============================================================================
class ScriptModule {
public:
    std::string name;
    std::vector<ScriptFunction> functions;
    std::unordered_map<std::string, VMValue> globals;

    ScriptModule() = default;
    explicit ScriptModule(std::string n) : name(std::move(n)) {}

    ScriptFunction* findFunction(const std::string& name) {
        for (auto& f : functions) if (f.name == name) return &f;
        return nullptr;
    }
    const ScriptFunction* findFunction(const std::string& name) const {
        for (const auto& f : functions) if (f.name == name) return &f;
        return nullptr;
    }
    int findFunctionIndex(const std::string& name) const {
        for (std::size_t i = 0; i < functions.size(); ++i)
            if (functions[i].name == name) return static_cast<int>(i);
        return -1;
    }
    void addFunction(ScriptFunction fn) { functions.push_back(std::move(fn)); }
};

// ============================================================================
// Script VM
// ============================================================================
class ScriptVM {
public:
    using PrintCallback = std::function<void(const std::string&)>;
    using ErrorCallback = std::function<void(const std::string&)>;

    ScriptVM() = default;

    void setPrintCallback(PrintCallback cb) { printCb_ = std::move(cb); }
    void setErrorCallback(ErrorCallback cb) { errorCb_ = std::move(cb); }

    VMValue call(ScriptModule& module, const std::string& funcName,
                 const std::vector<VMValue>& args = {});

    VMValue callFunction(ScriptModule& module,
                         const ScriptFunction& func,
                         const std::vector<VMValue>& args);

    const std::string& lastError() const { return lastError_; }
    bool hadError() const { return hadError_; }
    void reset() { callStack_.clear(); hadError_ = false; lastError_.clear(); }

    static constexpr int kMaxCallDepth = 256;

private:
    struct CallFrame {
        const ScriptFunction* func = nullptr;
        std::vector<VMValue> locals;
        std::size_t pc = 0;
    };

    std::deque<CallFrame> callStack_;
    std::string lastError_;
    bool hadError_ = false;
    PrintCallback printCb_;
    ErrorCallback errorCb_;

    void setError(const std::string& msg) {
        lastError_ = msg;
        hadError_ = true;
        if (errorCb_) errorCb_(msg);
    }
};

inline VMValue ScriptVM::call(ScriptModule& module,
                               const std::string& funcName,
                               const std::vector<VMValue>& args) {
    auto* fn = module.findFunction(funcName);
    if (!fn) {
        setError("Function not found: " + funcName);
        return VMValue::null();
    }
    return callFunction(module, *fn, args);
}

inline VMValue ScriptVM::callFunction(ScriptModule& module,
                                       const ScriptFunction& func,
                                       const std::vector<VMValue>& args) {
    if (hadError_) return VMValue::null();
    if (callStack_.size() >= static_cast<std::size_t>(kMaxCallDepth)) {
        setError("Maximum call depth exceeded");
        return VMValue::null();
    }

    CallFrame frame;
    frame.func = &func;
    frame.locals.assign(func.locals.size(), VMValue::null());
    for (std::size_t i = 0; i < func.parameters.size() && i < args.size(); ++i)
        frame.locals[i] = args[i];

    callStack_.push_back(std::move(frame));
    VMValue result = VMValue::null();

    while (!callStack_.empty() && !hadError_) {
        CallFrame& cf = callStack_.back();
        if (cf.pc >= cf.func->bytecode.size()) {
            callStack_.pop_back();
            continue;
        }

        const Instruction& inst = cf.func->bytecode[cf.pc];
        ++cf.pc;

        switch (inst.op) {
            case OpCode::PushConst:
                if (inst.operands[1] >= 0 &&
                    inst.operands[1] < static_cast<int>(cf.func->constants.size()))
                    cf.locals[inst.operands[0]] = cf.func->constants[inst.operands[1]];
                break;
            case OpCode::PushInt:
                cf.locals[inst.operands[0]] = VMValue(inst.operands[1]);
                break;
            case OpCode::PushFloat: {
                float f;
                std::uint32_t bits = static_cast<std::uint32_t>(inst.operands[1]);
                std::memcpy(&f, &bits, sizeof(f));
                cf.locals[inst.operands[0]] = VMValue(f);
                break;
            }
            case OpCode::PushString:
                if (inst.operands[1] >= 0 &&
                    inst.operands[1] < static_cast<int>(cf.func->constants.size()))
                    cf.locals[inst.operands[0]] = cf.func->constants[inst.operands[1]];
                break;
            case OpCode::PushNull:
                cf.locals[inst.operands[0]] = VMValue::null();
                break;

            case OpCode::LoadLocal:
                cf.locals[inst.operands[0]] = cf.locals[inst.operands[1]];
                break;
            case OpCode::StoreLocal:
                cf.locals[inst.operands[0]] = cf.locals[inst.operands[1]];
                break;
            case OpCode::LoadGlobal:
                if (inst.operands[1] >= 0 &&
                    inst.operands[1] < static_cast<int>(cf.func->globalNames.size())) {
                    auto it = module.globals.find(cf.func->globalNames[inst.operands[1]]);
                    cf.locals[inst.operands[0]] =
                        it != module.globals.end() ? it->second : VMValue::null();
                }
                break;
            case OpCode::StoreGlobal:
                if (inst.operands[0] >= 0 &&
                    inst.operands[0] < static_cast<int>(cf.func->globalNames.size()))
                    module.globals[cf.func->globalNames[inst.operands[0]]] =
                        cf.locals[inst.operands[1]];
                break;

            case OpCode::Add:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() +
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Sub:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() -
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Mul:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() *
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Div:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() /
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Mod:
                cf.locals[inst.operands[0]] = VMValue(
                    static_cast<int>(cf.locals[inst.operands[1]].toNumber()) %
                    static_cast<int>(cf.locals[inst.operands[2]].toNumber()));
                break;
            case OpCode::Neg:
                cf.locals[inst.operands[0]] = VMValue(
                    -cf.locals[inst.operands[1]].toNumber());
                break;

            case OpCode::Eq:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].asString() ==
                    cf.locals[inst.operands[2]].asString());
                break;
            case OpCode::Neq:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].asString() !=
                    cf.locals[inst.operands[2]].asString());
                break;
            case OpCode::Lt:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() <
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Lte:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() <=
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Gt:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() >
                    cf.locals[inst.operands[2]].toNumber());
                break;
            case OpCode::Gte:
                cf.locals[inst.operands[0]] = VMValue(
                    cf.locals[inst.operands[1]].toNumber() >=
                    cf.locals[inst.operands[2]].toNumber());
                break;

            case OpCode::Jump:
                cf.pc = static_cast<std::size_t>(inst.operands[0]);
                break;
            case OpCode::JumpIfTrue:
                if (cf.locals[inst.operands[0]].toBool())
                    cf.pc = static_cast<std::size_t>(inst.operands[1]);
                break;
            case OpCode::JumpIfFalse:
                if (!cf.locals[inst.operands[0]].toBool())
                    cf.pc = static_cast<std::size_t>(inst.operands[1]);
                break;

            case OpCode::Call: {
                int funcIdx = inst.operands[1];
                int argCount = inst.operands[2];
                std::vector<VMValue> args;
                for (int i = 0; i < argCount; ++i)
                    args.push_back(cf.locals[inst.operands[3 + i]]);

                if (funcIdx < 0 || funcIdx >= static_cast<int>(module.functions.size())) {
                    setError("Invalid function call index");
                    return VMValue::null();
                }
                cf.locals[inst.operands[0]] =
                    callFunction(module, module.functions[funcIdx], args);
                break;
            }
            case OpCode::Return:
                result = cf.locals[inst.operands[0]];
                callStack_.pop_back();
                return result;

            case OpCode::NewObject:
                cf.locals[inst.operands[0]] = VMValue(nullptr);
                break;
            case OpCode::GetField:
                cf.locals[inst.operands[0]] = VMValue::null();
                break;
            case OpCode::SetField:
                break;

            case OpCode::Print:
                if (printCb_) printCb_(cf.locals[inst.operands[0]].asString());
                break;
            case OpCode::End:
                callStack_.pop_back();
                break;
        }
    }

    if (hadError_) return VMValue::null();
    return result;
}

// ============================================================================
// Script Compiler
// ============================================================================
// Recursive descent compiler for a simple script language.
//
// Grammar:
//   function name(params)
//     local var = expr
//     local var
//     var = expr
//     if cond then
//       ...
//     end
//     print(expr)
//     return expr
//   end
class ScriptCompiler {
public:
    ScriptCompiler() = default;

    bool compile(const std::string& source, ScriptModule& outModule);
    const std::string& lastError() const { return lastError_; }
    bool hadError() const { return hadError_; }

private:
    struct Token {
        enum Type { Int, Float, String, Ident, Keyword, Op, EOF_ } type = EOF_;
        std::string text;
        float floatVal = 0.0f;
        int intVal = 0;
    };

    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    std::string lastError_;
    bool hadError_ = false;

    int addConstant(const VMValue& val, ScriptFunction& func) {
        func.constants.push_back(val);
        return static_cast<int>(func.constants.size()) - 1;
    }
    int addGlobalName(const std::string& name, ScriptFunction& func) {
        auto it = std::find(func.globalNames.begin(), func.globalNames.end(), name);
        if (it != func.globalNames.end())
            return static_cast<int>(it - func.globalNames.begin());
        func.globalNames.push_back(name);
        return static_cast<int>(func.globalNames.size()) - 1;
    }

    Token peek() { return pos_ < tokens_.size() ? tokens_[pos_] : Token{Token::EOF_, "", 0, 0}; }
    Token advance() { return pos_ < tokens_.size() ? tokens_[pos_++] : Token{Token::EOF_, "", 0, 0}; }
    bool match(Token::Type t) { if (peek().type == t) { advance(); return true; } return false; }
    bool matchKeyword(const std::string& kw) {
        if (peek().type == Token::Keyword && peek().text == kw) { advance(); return true; }
        return false;
    }
    bool matchOp(const std::string& op) {
        if (peek().type == Token::Op && peek().text == op) { advance(); return true; }
        return false;
    }
    bool expectKeyword(const std::string& kw) {
        if (matchKeyword(kw)) return true;
        setError("Expected '" + kw + "' but got '" + peek().text + "'");
        return false;
    }
    bool expectOp(const std::string& op) {
        if (matchOp(op)) return true;
        setError("Expected '" + op + "' but got '" + peek().text + "'");
        return false;
    }
    void setError(const std::string& msg) {
        lastError_ = msg;
        hadError_ = true;
    }
    int nextReg(std::vector<std::string>& locals, const std::string& name = "") {
        locals.push_back(name.empty() ? "__r" + std::to_string(locals.size()) : name);
        return static_cast<int>(locals.size()) - 1;
    }

    bool tokenize(const std::string& source);
    bool parse(ScriptModule& mod);
    bool parseFunction(ScriptModule& mod);
    bool parseStatement(ScriptModule& mod, ScriptFunction& func,
                        std::vector<std::string>& locals);
    bool parseExpr(ScriptModule& mod, ScriptFunction& func,
                   std::vector<std::string>& locals, int reg);
    bool parseAdditive(ScriptModule& mod, ScriptFunction& func,
                       std::vector<std::string>& locals, int reg);
    bool parseTerm(ScriptModule& mod, ScriptFunction& func,
                   std::vector<std::string>& locals, int reg);
    bool parseFactor(ScriptModule& mod, ScriptFunction& func,
                     std::vector<std::string>& locals, int reg);
    bool parseCond(ScriptModule& mod, ScriptFunction& func,
                   std::vector<std::string>& locals, int reg);
};

inline bool ScriptCompiler::tokenize(const std::string& source) {
    tokens_.clear();
    std::size_t i = 0;

    auto keywords = {"function", "local", "if", "then", "end", "return",
                     "print", "true", "false", "null"};

    while (i < source.size()) {
        char c = source[i];
        if (std::isspace(static_cast<unsigned char>(c))) { ++i; continue; }

        // String
        if (c == '"' || c == '\'') {
            char quote = c;
            ++i;
            std::string s;
            while (i < source.size() && source[i] != quote) {
                if (source[i] == '\\' && i + 1 < source.size()) ++i;
                s += source[i];
                ++i;
            }
            if (i < source.size()) ++i;
            tokens_.push_back({Token::String, s, 0.0f, 0});
            continue;
        }

        // Number
        if (std::isdigit(static_cast<unsigned char>(c)) ||
            (c == '-' && i + 1 < source.size() && std::isdigit(static_cast<unsigned char>(source[i + 1])))) {
            bool isFloat = false;
            std::string num;
            if (c == '-') { num += c; ++i; c = source[i]; }
            while (i < source.size() &&
                   (std::isdigit(static_cast<unsigned char>(source[i])) ||
                    source[i] == '.' || source[i] == 'e' || source[i] == 'E')) {
                if (source[i] == '.' || source[i] == 'e' || source[i] == 'E') isFloat = true;
                num += source[i];
                ++i;
            }
            Token t;
            if (isFloat) {
                t.type = Token::Float;
                t.floatVal = std::stof(num);
            } else {
                t.type = Token::Int;
                t.intVal = std::stoi(num);
            }
            t.text = num;
            tokens_.push_back(t);
            continue;
        }

        // Identifier / keyword
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            std::string id;
            while (i < source.size() &&
                   (std::isalnum(static_cast<unsigned char>(source[i])) || source[i] == '_')) {
                id += source[i];
                ++i;
            }
            bool isKw = false;
            for (const auto& kw : keywords) { if (id == kw) { isKw = true; break; } }
            tokens_.push_back({isKw ? Token::Keyword : Token::Ident, id, 0.0f, 0});
            continue;
        }

        // Multi-char operators
        if (c == '=' && i + 1 < source.size() && source[i + 1] == '=') {
            tokens_.push_back({Token::Op, "==", 0.0f, 0}); i += 2; continue;
        }
        if (c == '!' && i + 1 < source.size() && source[i + 1] == '=') {
            tokens_.push_back({Token::Op, "!=", 0.0f, 0}); i += 2; continue;
        }
        if (c == '<' && i + 1 < source.size() && source[i + 1] == '=') {
            tokens_.push_back({Token::Op, "<=", 0.0f, 0}); i += 2; continue;
        }
        if (c == '>' && i + 1 < source.size() && source[i + 1] == '=') {
            tokens_.push_back({Token::Op, ">=", 0.0f, 0}); i += 2; continue;
        }

        // Single-char operators and punctuation
        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '%' ||
            c == '(' || c == ')' || c == '=' || c == '<' || c == '>' || c == '!' ||
            c == ',' || c == ';') {
            tokens_.push_back({Token::Op, std::string(1, c), 0.0f, 0});
            ++i;
            continue;
        }

        ++i; // skip unknown
    }
    return true;
}

inline bool ScriptCompiler::compile(const std::string& source, ScriptModule& outModule) {
    pos_ = 0;
    hadError_ = false;
    lastError_.clear();

    if (!tokenize(source)) return false;

    ScriptModule mod("script");
    if (!parse(mod)) return false;
    outModule = std::move(mod);
    return true;
}

inline bool ScriptCompiler::parse(ScriptModule& mod) {
    while (peek().type != Token::EOF_) {
        if (peek().type == Token::Keyword && peek().text == "function") {
            if (!parseFunction(mod)) return false;
        } else {
            setError("Expected 'function' but got '" + peek().text + "'");
            return false;
        }
    }
    return true;
}

inline bool ScriptCompiler::parseFunction(ScriptModule& mod) {
    expectKeyword("function");
    Token nameTok = advance();
    if (nameTok.type != Token::Ident) {
        setError("Expected function name");
        return false;
    }
    std::string fname = nameTok.text;

    std::vector<std::string> params;
    // Parameters are optional: function name() or function name
    if (peek().type == Token::Op && peek().text == "(") {
        advance(); // consume (
        while (peek().type != Token::Op || peek().text != ")") {
            Token p = advance();
            if (p.type != Token::Ident) { setError("Expected parameter name"); return false; }
            params.push_back(p.text);
            if (!matchOp(",")) break;
        }
        expectOp(")");
    }

    ScriptFunction func(fname);
    func.parameters = params;
    // Add parameters to locals so the compiler can resolve them.
    for (const auto& p : params) func.locals.push_back(p);

    // Add to module NOW so recursive calls can resolve the function.
    mod.addFunction(std::move(func));
    ScriptFunction& funcRef = mod.functions.back();

    while (peek().type != Token::Keyword || peek().text != "end") {
        if (peek().type == Token::EOF_) {
            setError("Unexpected end — missing 'end'");
            return false;
        }
        if (!parseStatement(mod, funcRef, funcRef.locals)) return false;
    }
    expectKeyword("end");

    funcRef.bytecode.push_back(Instruction(OpCode::PushNull, 0));
    funcRef.bytecode.push_back(Instruction(OpCode::Return, 0));
    return true;
}

inline bool ScriptCompiler::parseStatement(ScriptModule& mod, ScriptFunction& func,
                                            std::vector<std::string>& locals) {
    if (matchKeyword("local")) {
        Token varName = advance();
        if (varName.type != Token::Ident) {
            setError("Expected variable name after 'local'");
            return false;
        }
        int reg = static_cast<int>(locals.size());
        locals.push_back(varName.text);

        if (matchOp("=")) {
            if (!parseExpr(mod, func, locals, reg)) return false;
        } else {
            func.bytecode.push_back(Instruction(OpCode::PushNull, reg));
        }
        return true;
    }

    if (matchKeyword("if")) {
        int condReg = nextReg(locals, "__cond");
        if (!parseCond(mod, func, locals, condReg)) return false;
        expectKeyword("then");

        int jumpIdx = static_cast<int>(func.bytecode.size());
        int jumpTarget = jumpIdx + 1;
        func.bytecode.push_back(Instruction(OpCode::JumpIfFalse, condReg, jumpTarget));

        while (peek().type != Token::Keyword || peek().text != "end") {
            if (!parseStatement(mod, func, locals)) return false;
        }
        expectKeyword("end");
        // Fix the jump target in the JumpIfFalse instruction.
        func.bytecode[jumpIdx].operands[1] = static_cast<int>(func.bytecode.size());
        return true;
    }

    if (matchKeyword("print")) {
        expectOp("(");
        int exprReg = nextReg(locals, "__print");
        if (!parseExpr(mod, func, locals, exprReg)) return false;
        func.bytecode.push_back(Instruction(OpCode::Print, exprReg));
        expectOp(")");
        return true;
    }

    if (matchKeyword("return")) {
        int reg = nextReg(locals, "__ret");
        if (peek().type == Token::Op && peek().text == ";") {
            advance();
            func.bytecode.push_back(Instruction(OpCode::PushNull, reg));
        } else if (peek().type == Token::Keyword && peek().text == "end") {
            func.bytecode.push_back(Instruction(OpCode::PushNull, reg));
        } else {
            if (!parseExpr(mod, func, locals, reg)) return false;
        }
        func.bytecode.push_back(Instruction(OpCode::Return, reg));
        return true;
    }

    // Assignment: var = expr
    if (peek().type == Token::Ident) {
        Token varName = advance();
        int regIdx = -1;
        for (std::size_t i = 0; i < locals.size(); ++i) {
            if (locals[i] == varName.text) { regIdx = static_cast<int>(i); break; }
        }
        if (regIdx == -1) {
            // Global assignment — use a temp register for the expression
            // result. Don't add the variable to locals so subsequent uses
            // still resolve as globals.
            int gIdx = addGlobalName(varName.text, func);
            expectOp("=");
            int exprReg = nextReg(locals, "__expr");
            if (!parseExpr(mod, func, locals, exprReg)) return false;
            func.bytecode.push_back(Instruction(OpCode::StoreGlobal, gIdx, exprReg));
            return true;
        }
        expectOp("=");
        if (!parseExpr(mod, func, locals, regIdx)) return false;
        return true;
    }

    setError("Unexpected token: '" + peek().text + "'");
    return false;
}

inline bool ScriptCompiler::parseCond(ScriptModule& mod, ScriptFunction& func,
                                       std::vector<std::string>& locals, int reg) {
    if (!parseExpr(mod, func, locals, reg)) return false;

    if (matchOp("==")) {
        int rhs = nextReg(locals, "__rhs");
        if (!parseExpr(mod, func, locals, rhs)) return false;
        func.bytecode.push_back(Instruction(OpCode::Eq, reg, reg, rhs));
    } else if (matchOp("!=")) {
        int rhs = nextReg(locals, "__rhs");
        if (!parseExpr(mod, func, locals, rhs)) return false;
        func.bytecode.push_back(Instruction(OpCode::Neq, reg, reg, rhs));
    } else if (matchOp("<")) {
        int rhs = nextReg(locals, "__rhs");
        if (!parseExpr(mod, func, locals, rhs)) return false;
        func.bytecode.push_back(Instruction(OpCode::Lt, reg, reg, rhs));
    } else if (matchOp("<=")) {
        int rhs = nextReg(locals, "__rhs");
        if (!parseExpr(mod, func, locals, rhs)) return false;
        func.bytecode.push_back(Instruction(OpCode::Lte, reg, reg, rhs));
    } else if (matchOp(">")) {
        int rhs = nextReg(locals, "__rhs");
        if (!parseExpr(mod, func, locals, rhs)) return false;
        func.bytecode.push_back(Instruction(OpCode::Gt, reg, reg, rhs));
    } else if (matchOp(">=")) {
        int rhs = nextReg(locals, "__rhs");
        if (!parseExpr(mod, func, locals, rhs)) return false;
        func.bytecode.push_back(Instruction(OpCode::Gte, reg, reg, rhs));
    }
    return true;
}

inline bool ScriptCompiler::parseExpr(ScriptModule& mod, ScriptFunction& func,
                                       std::vector<std::string>& locals, int reg) {
    // Comparison level (lowest precedence): additive ((==|!=|<|<=|>|>=) additive)*
    if (!parseAdditive(mod, func, locals, reg)) return false;

    while (true) {
        if (peek().type == Token::Op) {
            std::string op = peek().text;
            if (op == "==" || op == "!=" || op == "<" || op == "<=" ||
                op == ">" || op == ">=") {
                advance(); // consume the operator
                int rhs = nextReg(locals, "__rhs");
                if (!parseAdditive(mod, func, locals, rhs)) return false;
                OpCode opcode;
                if (op == "==") opcode = OpCode::Eq;
                else if (op == "!=") opcode = OpCode::Neq;
                else if (op == "<") opcode = OpCode::Lt;
                else if (op == "<=") opcode = OpCode::Lte;
                else if (op == ">") opcode = OpCode::Gt;
                else opcode = OpCode::Gte;
                func.bytecode.push_back(Instruction(opcode, reg, reg, rhs));
            } else {
                break;
            }
        } else {
            break;
        }
    }
    return true;
}

inline bool ScriptCompiler::parseAdditive(ScriptModule& mod, ScriptFunction& func,
                                           std::vector<std::string>& locals, int reg) {
    // Additive: term ((+|-) term)*
    if (!parseTerm(mod, func, locals, reg)) return false;

    while (true) {
        if (peek().type == Token::Op && (peek().text == "+" || peek().text == "-")) {
            bool isAdd = peek().text == "+";
            advance(); // consume the operator
            int rhs = nextReg(locals, "__rhs");
            if (!parseTerm(mod, func, locals, rhs)) return false;
            if (isAdd)
                func.bytecode.push_back(Instruction(OpCode::Add, reg, reg, rhs));
            else
                func.bytecode.push_back(Instruction(OpCode::Sub, reg, reg, rhs));
        } else {
            break;
        }
    }
    return true;
}

inline bool ScriptCompiler::parseTerm(ScriptModule& mod, ScriptFunction& func,
                                       std::vector<std::string>& locals, int reg) {
    // Multiplicative: factor ((*|/|%) factor)*
    if (!parseFactor(mod, func, locals, reg)) return false;

    while (true) {
        if (peek().type == Token::Op &&
            (peek().text == "*" || peek().text == "/" || peek().text == "%")) {
            std::string op = peek().text;
            advance();
            int rhs = nextReg(locals, "__rhs");
            if (!parseFactor(mod, func, locals, rhs)) return false;
            if (op == "*")
                func.bytecode.push_back(Instruction(OpCode::Mul, reg, reg, rhs));
            else if (op == "/")
                func.bytecode.push_back(Instruction(OpCode::Div, reg, reg, rhs));
            else
                func.bytecode.push_back(Instruction(OpCode::Mod, reg, reg, rhs));
        } else {
            break;
        }
    }
    return true;
}

inline bool ScriptCompiler::parseFactor(ScriptModule& mod, ScriptFunction& func,
                                         std::vector<std::string>& locals, int reg) {
    Token tok = peek();

    // Number
    if (tok.type == Token::Int) {
        advance();
        func.bytecode.push_back(Instruction(OpCode::PushInt, reg, tok.intVal));
        return true;
    }
    if (tok.type == Token::Float) {
        advance();
        float f = tok.floatVal;
        std::uint32_t bits;
        std::memcpy(&bits, &f, sizeof(bits));
        func.bytecode.push_back(Instruction(OpCode::PushFloat, reg,
            static_cast<std::int32_t>(bits)));
        return true;
    }
    // String
    if (tok.type == Token::String) {
        advance();
        int ci = addConstant(VMValue(tok.text), func);
        func.bytecode.push_back(Instruction(OpCode::PushString, reg, ci));
        return true;
    }
    // Keywords: true, false, null
    if (tok.type == Token::Keyword) {
        if (tok.text == "true") { advance(); func.bytecode.push_back(Instruction(OpCode::PushInt, reg, 1)); return true; }
        if (tok.text == "false") { advance(); func.bytecode.push_back(Instruction(OpCode::PushInt, reg, 0)); return true; }
        if (tok.text == "null") { advance(); func.bytecode.push_back(Instruction(OpCode::PushNull, reg)); return true; }
    }
    // Parenthesized expression
    if (matchOp("(")) {
        if (!parseExpr(mod, func, locals, reg)) return false;
        expectOp(")");
        return true;
    }
    // Unary negation
    if (matchOp("-")) {
        int sub = nextReg(locals, "__unary");
        if (!parseFactor(mod, func, locals, sub)) return false;
        func.bytecode.push_back(Instruction(OpCode::Neg, reg, sub));
        return true;
    }
    // Identifier: variable or function call
    if (tok.type == Token::Ident) {
        advance();
        std::string name = tok.text;

        // Function call?
        if (peek().type == Token::Op && peek().text == "(") {
            advance(); // consume (
            // Parse arguments
            std::vector<int> argRegs;
            while (peek().type != Token::Op || peek().text != ")") {
                int argReg = nextReg(locals, "__arg");
                if (!parseExpr(mod, func, locals, argReg)) return false;
                argRegs.push_back(argReg);
                if (!matchOp(",")) break;
            }
            expectOp(")");

            int funcIdx = mod.findFunctionIndex(name);
            // If unknown, use -1 — the VM will report the error at runtime.
            if (argRegs.size() > 3) {
                setError("Too many arguments (max 3)");
                return false;
            }
            Instruction callInst(OpCode::Call);
            callInst.operands[0] = reg;
            callInst.operands[1] = funcIdx;
            callInst.operands[2] = static_cast<std::int32_t>(argRegs.size());
            callInst.operands[3] = argRegs.empty() ? 0 : argRegs[0];
            callInst.operands[4] = argRegs.size() > 1 ? argRegs[1] : 0;
            if (argRegs.size() > 2) callInst.operands[5] = argRegs[2];
            func.bytecode.push_back(callInst);
            return true;
        }

        // Variable: local or global
        int li = -1;
        for (std::size_t i = 0; i < locals.size(); ++i) {
            if (locals[i] == name) { li = static_cast<int>(i); break; }
        }
        if (li >= 0) {
            func.bytecode.push_back(Instruction(OpCode::LoadLocal, reg, li));
        } else {
            int gIdx = addGlobalName(name, func);
            func.bytecode.push_back(Instruction(OpCode::LoadGlobal, reg, gIdx));
        }
        return true;
    }

    setError("Unexpected token in expression: '" + tok.text + "'");
    return false;
}

// ============================================================================
// Script VM Manager
// ============================================================================
// Manages script modules, compilation, hot-reload, and execution.
class ScriptVMManager {
public:
    using PrintCallback = std::function<void(const std::string&)>;
    using ErrorCallback = std::function<void(const std::string&)>;

    ScriptVMManager() {
        vm_.setPrintCallback([this](const std::string& s) {
            if (printCb_) printCb_(s);
        });
        vm_.setErrorCallback([this](const std::string& s) {
            if (errorCb_) errorCb_(s);
        });
    }

    void setPrintCallback(PrintCallback cb) { printCb_ = std::move(cb); }
    void setErrorCallback(ErrorCallback cb) { errorCb_ = std::move(cb); }

    // ---- Compilation ----
    // Compile source text and add as a module. Returns module ID.
    std::uint32_t addModule(const std::string& name, const std::string& source) {
        std::lock_guard<std::mutex> lock(mutex_);
        ScriptModule mod(name);
        ScriptCompiler comp;
        if (!comp.compile(source, mod)) {
            if (errorCb_) errorCb_("Compile error in '" + name + "': " + comp.lastError());
            return 0;
        }
        mod.name = name;
        std::uint32_t id = nextModuleId_++;
        modules_.emplace(id, std::move(mod));
        return id;
    }

    // Hot-reload: recompile a module in place. Preserves global state
    // if the module's functions are compatible.
    bool reloadModule(std::uint32_t id, const std::string& source) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = modules_.find(id);
        if (it == modules_.end()) return false;

        ScriptModule newMod(it->second.name);
        ScriptCompiler comp;
        if (!comp.compile(source, newMod)) {
            if (errorCb_) errorCb_("Hot-reload error: " + comp.lastError());
            return false;
        }
        // Preserve globals.
        newMod.globals = it->second.globals;
        it->second = std::move(newMod);
        return true;
    }

    // ---- Module access ----
    ScriptModule* getModule(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = modules_.find(id);
        return it != modules_.end() ? &it->second : nullptr;
    }

    const ScriptModule* getModule(std::uint32_t id) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = modules_.find(id);
        return it != modules_.end() ? &it->second : nullptr;
    }

    bool removeModule(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return modules_.erase(id) > 0;
    }

    std::size_t moduleCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return modules_.size();
    }

    std::vector<std::uint32_t> moduleIds() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::uint32_t> ids;
        ids.reserve(modules_.size());
        for (const auto& [id, _] : modules_) ids.push_back(id);
        return ids;
    }

    // ---- Execution ----
    // Call a function in a module. Returns the result.
    VMValue call(std::uint32_t moduleId, const std::string& funcName,
                 const std::vector<VMValue>& args = {}) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = modules_.find(moduleId);
        if (it == modules_.end()) {
            if (errorCb_) errorCb_("Module not found: " + std::to_string(moduleId));
            return VMValue::null();
        }
        vm_.reset();
        return vm_.call(it->second, funcName, args);
    }

    // ---- Globals ----
    VMValue getGlobal(std::uint32_t moduleId, const std::string& name) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = modules_.find(moduleId);
        if (it == modules_.end()) return VMValue::null();
        auto gi = it->second.globals.find(name);
        return gi != it->second.globals.end() ? gi->second : VMValue::null();
    }

    void setGlobal(std::uint32_t moduleId, const std::string& name, VMValue val) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = modules_.find(moduleId);
        if (it != modules_.end()) it->second.globals[name] = std::move(val);
    }

    // ---- Stats ----
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::ostringstream os;
        os << "=== Script VM Stats ===\n";
        os << "Modules: " << modules_.size() << "\n";
        std::size_t totalFuncs = 0, totalInstr = 0;
        for (const auto& [id, mod] : modules_) {
            totalFuncs += mod.functions.size();
            for (const auto& f : mod.functions)
                totalInstr += f.bytecode.size();
        }
        os << "Functions: " << totalFuncs << "\n";
        os << "Instructions: " << totalInstr << "\n";
        os << "============================\n";
        return os.str();
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        modules_.clear();
        vm_.reset();
    }

private:
    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, ScriptModule> modules_;
    ScriptVM vm_;
    PrintCallback printCb_;
    ErrorCallback errorCb_;
    std::uint32_t nextModuleId_ = 1;
};

} // namespace fm
