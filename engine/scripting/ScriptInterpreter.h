// ============================================================================
// FM Engine — FM Script runtime interpreter
// ----------------------------------------------------------------------------
// FM Script originally had a single back end: Script.h compiles it to C++,
// which then needs a rebuild after every change. Godot's GDScript is run by a
// VM (modules/gdscript/gdscript_vm.cpp), which is what makes edit-and-run and
// hot reload possible. This header adds the equivalent for FM Script: a
// tree-walking interpreter over the *same* AST the C++ generator uses, so both
// back ends accept exactly the same language.
//
//   ScriptValue        — number / string / bool (FM Script's value types)
//   ScriptHost         — engine bridge for start/stop/create/get/set
//   GameSceneScriptHost— ScriptHost that drives an fm::GameScene (Native.h)
//   ScriptInterpreter  — load(), run(), call(), reload(), globals, output
//
// Semantics deliberately match CodeGen (Script.h):
//   * numbers are float; `for i from a to b` is inclusive, step 1
//   * `if x 5 then` (legacy form) means x > 5
//   * a variable read before assignment is 0 (CodeGen declares every
//     assigned variable up front, initialised to 0)
//   * functions see only their parameters and locals (generated C++ funcs
//     are free functions and cannot see main()'s locals)
//   * arrays start with 10 zeroed slots (CodeGen: std::vector<float>(10))
//   * switch casts the value to int; each case ends with an implicit break
//   * `set rotation x y z` is Euler degrees
//
// Safety, from Godot's VisualScript/GDScript runtime checks:
//   * step budget  — aborts runaway loops ("possible infinite loop")
//   * call depth   — aborts unbounded recursion ("stack overflow")
//   * bounds-checked array access, division by zero is an error
// Runtime errors carry the source line of the failing statement.
//
// License: MIT / FM Engine. Design references: Godot GDScript VM (MIT).
// ============================================================================
#pragma once

#include <scripting/Native.h>
#include <scripting/Script.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ---------------------------------------------------------------------------
// ScriptValue
// ---------------------------------------------------------------------------
class ScriptValue {
public:
    enum class Type { Number, String, Bool };

    ScriptValue() = default;
    ScriptValue(float n) : type_(Type::Number), num_(n) {}            // NOLINT
    ScriptValue(double n) : type_(Type::Number), num_(static_cast<float>(n)) {}  // NOLINT
    ScriptValue(int n) : type_(Type::Number), num_(static_cast<float>(n)) {}     // NOLINT
    ScriptValue(bool b) : type_(Type::Bool), num_(b ? 1.0f : 0.0f) {}  // NOLINT
    ScriptValue(std::string s) : type_(Type::String), str_(std::move(s)) {}  // NOLINT
    ScriptValue(const char* s) : type_(Type::String), str_(s) {}        // NOLINT

    Type type() const { return type_; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isBool() const { return type_ == Type::Bool; }

    float asNumber() const {
        if (type_ == Type::String) {
            char* end = nullptr;
            float v = std::strtof(str_.c_str(), &end);
            return (end && *end == '\0' && !str_.empty()) ? v : 0.0f;
        }
        return num_;
    }
    bool truthy() const {
        if (type_ == Type::String) return !str_.empty();
        return num_ != 0.0f;
    }
    const std::string& asStringRef() const { return str_; }

    // Printable form: integers print without a fraction ("42"), others use
    // the shortest round-trip-ish form ("3.5"), bools print true/false.
    std::string toString() const {
        if (type_ == Type::String) return str_;
        if (type_ == Type::Bool) return num_ != 0.0f ? "true" : "false";
        if (std::isfinite(num_) && num_ == std::floor(num_) && std::fabs(num_) < 1e9f) {
            return std::to_string(static_cast<long long>(num_));
        }
        std::ostringstream os;
        os << num_;
        return os.str();
    }

    bool equals(const ScriptValue& o) const {
        if (type_ == Type::String || o.type_ == Type::String)
            return type_ == o.type_ && str_ == o.str_;
        return num_ == o.num_;
    }

private:
    Type type_ = Type::Number;
    float num_ = 0.0f;
    std::string str_;
};

// ---------------------------------------------------------------------------
// ScriptHost — what the engine-facing statements do at runtime.
// The default implementation records nothing and succeeds (dry run).
// ---------------------------------------------------------------------------
class ScriptHost {
public:
    virtual ~ScriptHost() = default;
    virtual void start() {}
    virtual void stop() {}
    // Returns false if the node could not be created / found.
    virtual bool createNode(const std::string& /*name*/) { return true; }
    virtual bool getNode(const std::string& /*name*/) { return true; }
    // prop is position | velocity | rotation (Euler degrees) | scale.
    virtual void setProperty(const std::string& /*node*/, const std::string& /*prop*/,
                             const Vec3& /*value*/) {}
    virtual void print(const std::string& line) { std::printf("%s\n", line.c_str()); }
};

// Drives a real fm::GameScene (the same calls the generated C++ makes).
class GameSceneScriptHost : public ScriptHost {
public:
    explicit GameSceneScriptHost(GameScene& scene) : scene_(scene) {}
    void start() override { scene_.start(); }
    void stop() override { scene_.stop(); }
    bool createNode(const std::string& name) override {
        return scene_.createGameObject(name) != nullptr;
    }
    bool getNode(const std::string& name) override { return scene_.getNode(name) != nullptr; }
    void setProperty(const std::string& node, const std::string& prop,
                     const Vec3& v) override {
        GameObject* obj = scene_.getNode(node);
        if (!obj) return;
        if (prop == "position") obj->setPosition(v);
        else if (prop == "velocity") obj->setVelocity(v);
        else if (prop == "scale") obj->setScale(v);
        else if (prop == "rotation") {
            const float k = 3.14159265f / 180.0f;
            obj->setRotation(Quat::fromAxisAngle(Vec3(0, 1, 0), v.y * k) *
                             Quat::fromAxisAngle(Vec3(1, 0, 0), v.x * k) *
                             Quat::fromAxisAngle(Vec3(0, 0, 1), v.z * k));
        }
    }

private:
    GameScene& scene_;
};

// ---------------------------------------------------------------------------
// ScriptInterpreter
// ---------------------------------------------------------------------------
class ScriptInterpreter {
public:
    using NativeFunc = std::function<ScriptValue(const std::vector<ScriptValue>&)>;

    ScriptInterpreter() { registerBuiltins(); }

    // --- configuration ------------------------------------------------------
    void setHost(ScriptHost* host) { host_ = host ? host : &nullHost_; }
    void setDelta(float dt) { delta_ = dt; }
    void setMaxSteps(std::size_t n) { maxSteps_ = n; }
    void setMaxCallDepth(int n) { maxDepth_ = n; }
    // Capture print output instead of writing to stdout (for tests/editor).
    void setCaptureOutput(bool capture) { capture_ = capture; }
    // Expose a native C++ function to scripts: name(args...).
    void registerFunction(const std::string& name, NativeFunc fn) {
        natives_[name] = std::move(fn);
    }
    bool hasNative(const std::string& name) const { return natives_.count(name) != 0; }
    // Names of every native function (built-ins + registerFunction), sorted —
    // the doc generator documents these as the @FMScript global scope.
    std::vector<std::string> nativeNames() const {
        std::vector<std::string> out;
        out.reserve(natives_.size());
        for (const auto& [n, f] : natives_) out.push_back(n);
        std::sort(out.begin(), out.end());
        return out;
    }

    // --- loading ------------------------------------------------------------
    // Parses + analyzes the source (same front end as ScriptCompiler).
    // Returns false and fills errors() on lexical/syntax/semantic errors.
    bool load(const std::string& source) {
        errors_.clear();
        warnings_.clear();
        if (!compiler_.compile(source)) {
            errors_ = compiler_.errors();
            loaded_ = false;
            return false;
        }
        warnings_ = compiler_.warnings();
        functions_.clear();
        for (const auto& f : compiler_.ast().functions) functions_[f->name] = f.get();
        loaded_ = true;
        return true;
    }

    // Hot reload: load new source while keeping current global values
    // (GDScript keeps member values across a script reload).
    bool reload(const std::string& source, bool keepGlobals = true) {
        auto saved = globals_;
        auto savedArrays = globalArrays_;
        if (!load(source)) return false;
        if (keepGlobals) { globals_ = saved; globalArrays_ = savedArrays; }
        else { globals_.clear(); globalArrays_.clear(); }
        return true;
    }

    // --- execution ----------------------------------------------------------
    // Runs the top-level statements. Returns false on a runtime error.
    bool run() {
        if (!loaded_) { runtimeError(0, "no script loaded"); return false; }
        resetRun();
        Frame frame{&globals_, &globalArrays_, std::string()};
        exec(compiler_.ast().statements, frame);
        return errors_.empty();
    }

    // Calls a script function (e.g. "update") with arguments.
    // ok (optional) is set to false on error / unknown function.
    ScriptValue call(const std::string& name, const std::vector<ScriptValue>& args,
                     bool* ok = nullptr) {
        resetRun();
        ScriptValue r = callFunction(name, args, 0);
        if (ok) *ok = errors_.empty();
        return r;
    }

    bool hasFunction(const std::string& name) const { return functions_.count(name) > 0; }

    // --- state ---------------------------------------------------------------
    ScriptValue getGlobal(const std::string& name) const {
        auto it = globals_.find(name);
        return it != globals_.end() ? it->second : ScriptValue(0.0f);
    }
    void setGlobal(const std::string& name, const ScriptValue& v) { globals_[name] = v; }
    const std::vector<float>* getArray(const std::string& name) const {
        auto it = globalArrays_.find(name);
        return it != globalArrays_.end() ? &it->second : nullptr;
    }
    const std::vector<std::string>& output() const { return output_; }
    void clearOutput() { output_.clear(); }
    const std::vector<ScriptError>& errors() const { return errors_; }
    const std::vector<ScriptError>& warnings() const { return warnings_; }
    std::size_t stepsExecuted() const { return steps_; }

private:
    using VarMap = std::unordered_map<std::string, ScriptValue>;
    using ArrayMap = std::unordered_map<std::string, std::vector<float>>;

    struct Frame {
        VarMap* vars;
        ArrayMap* arrays;
        std::string currentNode;
    };
    enum class Flow { Normal, Break, Continue, Return, Error };

    ScriptCompiler compiler_;
    bool loaded_ = false;
    std::unordered_map<std::string, const FuncDef*> functions_;
    std::unordered_map<std::string, NativeFunc> natives_;
    VarMap globals_;
    ArrayMap globalArrays_;
    ScriptHost nullHost_;
    ScriptHost* host_ = &nullHost_;
    float delta_ = 0.0f;
    std::size_t maxSteps_ = 1000000;
    int maxDepth_ = 256;
    std::size_t steps_ = 0;
    bool capture_ = false;
    ScriptValue returnValue_;
    std::vector<std::string> output_;
    std::vector<ScriptError> errors_;
    std::vector<ScriptError> warnings_;
    std::size_t currentLine_ = 0;

    void resetRun() {
        errors_.clear();
        steps_ = 0;
        returnValue_ = ScriptValue(0.0f);
    }

    void runtimeError(std::size_t line, const std::string& msg) {
        if (errors_.empty()) errors_.push_back({line, "runtime error: " + msg});
    }

    void emit(const std::string& line) {
        output_.push_back(line);
        if (!capture_) host_->print(line);
    }

    void registerBuiltins() {
        auto num1 = [](float (*f)(float)) {
            return [f](const std::vector<ScriptValue>& a) -> ScriptValue {
                return a.size() == 1 ? ScriptValue(f(a[0].asNumber())) : ScriptValue(0.0f);
            };
        };
        natives_["abs"] = num1([](float v) { return std::fabs(v); });
        natives_["sqrt"] = num1([](float v) { return std::sqrt(v); });
        natives_["floor"] = num1([](float v) { return std::floor(v); });
        natives_["ceil"] = num1([](float v) { return std::ceil(v); });
        natives_["round"] = num1([](float v) { return std::round(v); });
        natives_["sin"] = num1([](float v) { return std::sin(v); });
        natives_["cos"] = num1([](float v) { return std::cos(v); });
        natives_["min"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            return a.size() == 2 ? ScriptValue(std::fmin(a[0].asNumber(), a[1].asNumber())) : ScriptValue(0.0f);
        };
        natives_["max"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            return a.size() == 2 ? ScriptValue(std::fmax(a[0].asNumber(), a[1].asNumber())) : ScriptValue(0.0f);
        };
        natives_["pow"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            return a.size() == 2 ? ScriptValue(std::pow(a[0].asNumber(), a[1].asNumber())) : ScriptValue(0.0f);
        };
        natives_["clamp"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            if (a.size() != 3) return ScriptValue(0.0f);
            return ScriptValue(std::fmax(a[1].asNumber(), std::fmin(a[0].asNumber(), a[2].asNumber())));
        };
        natives_["len"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            return a.size() == 1 ? ScriptValue(static_cast<float>(a[0].toString().size())) : ScriptValue(0.0f);
        };
        natives_["contains"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            return a.size() == 2 ? ScriptValue(a[0].toString().find(a[1].toString()) != std::string::npos)
                                 : ScriptValue(false);
        };
        natives_["upper"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            std::string s = a.empty() ? "" : a[0].toString();
            for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return ScriptValue(s);
        };
        natives_["lower"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            std::string s = a.empty() ? "" : a[0].toString();
            for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return ScriptValue(s);
        };
        natives_["str"] = [](const std::vector<ScriptValue>& a) -> ScriptValue {
            return ScriptValue(a.empty() ? std::string() : a[0].toString());
        };
        // fm_* aliases (the names the C++ generator emits)
        for (const char* n : {"abs", "min", "max", "clamp", "sqrt", "len", "contains", "upper", "lower"})
            natives_[std::string("fm_") + n] = natives_[n];
    }

    // --- statements -----------------------------------------------------------
    Flow exec(const std::vector<std::unique_ptr<Stmt>>& block, Frame& f) {
        for (const auto& st : block) {
            if (!st) continue;
            Flow fl = execStmt(*st, f);
            if (fl != Flow::Normal) return fl;
        }
        return Flow::Normal;
    }

    bool tick(std::size_t line) {
        currentLine_ = line;
        if (++steps_ > maxSteps_) {
            runtimeError(line, "execution step limit (" + std::to_string(maxSteps_) +
                                   ") exceeded — possible infinite loop");
            return false;
        }
        return true;
    }

    static Vec3 vec3From(const std::vector<float>& n) {
        return Vec3(n.size() > 0 ? n[0] : 0.0f, n.size() > 1 ? n[1] : 0.0f,
                    n.size() > 2 ? n[2] : 0.0f);
    }

    Flow execStmt(const Stmt& st, Frame& f) {
        if (!tick(st.line)) return Flow::Error;
        switch (st.type) {
        case Stmt::Type::Start:
        case Stmt::Type::Run:
            host_->start();
            return Flow::Normal;
        case Stmt::Type::Stop:
            host_->stop();
            return Flow::Normal;
        case Stmt::Type::Create: {
            std::string name = st.args.empty() ? "node" : st.args[0];
            if (!host_->createNode(name)) {
                runtimeError(st.line, "could not create node \"" + name + "\"");
                return Flow::Error;
            }
            f.currentNode = name;
            return Flow::Normal;
        }
        case Stmt::Type::Get: {
            std::string name = st.args.empty() ? "node" : st.args[0];
            if (!host_->getNode(name)) {
                runtimeError(st.line, "node \"" + name + "\" not found");
                return Flow::Error;
            }
            f.currentNode = name;
            return Flow::Normal;
        }
        case Stmt::Type::Set:
            if (f.currentNode.empty()) {
                runtimeError(st.line, "'set " + st.identifier + "' with no current node (use create/get node first)");
                return Flow::Error;
            }
            host_->setProperty(f.currentNode, st.identifier, vec3From(st.numbers));
            return Flow::Normal;
        case Stmt::Type::SetVar: {
            ScriptValue v;
            if (!eval(*st.expr, f, v)) return Flow::Error;
            if (!st.compoundOp.empty()) {
                ScriptValue cur = readVar(st.varName, f);
                std::string op(1, st.compoundOp[0]);
                if (!binary(op, cur, v, st.line, v)) return Flow::Error;
            }
            (*f.vars)[st.varName] = v;
            return Flow::Normal;
        }
        case Stmt::Type::Print: {
            ScriptValue v;
            if (st.printExpr && st.printExpr->kind == Expr::Kind::Variable &&
                !st.printExpr->variable.empty() && st.printExpr->variable.front() == '"') {
                // Parser stores `print "literal"` as a pre-quoted, C++-escaped
                // pseudo variable; unescape it back.
                const std::string& q = st.printExpr->variable;
                emit(unescapeCpp(q.substr(1, q.size() - 2)));
                return Flow::Normal;
            }
            if (st.printExpr && !eval(*st.printExpr, f, v)) return Flow::Error;
            emit(v.toString());
            return Flow::Normal;
        }
        case Stmt::Type::Array: {
            auto& arr = arrayFor(st.arrayName, f);
            if (st.arrayValue) {
                ScriptValue idx(0.0f), val;
                if (st.arrayIndex && !eval(*st.arrayIndex, f, idx)) return Flow::Error;
                if (!eval(*st.arrayValue, f, val)) return Flow::Error;
                long i = static_cast<long>(idx.asNumber());
                if (i < 0 || i >= static_cast<long>(arr.size())) {
                    runtimeError(st.line, "array index " + std::to_string(i) + " out of bounds for '" +
                                              st.arrayName + "' (size " + std::to_string(arr.size()) + ")");
                    return Flow::Error;
                }
                arr[static_cast<std::size_t>(i)] = val.asNumber();
            }
            return Flow::Normal;
        }
        case Stmt::Type::If: {
            ScriptValue c;
            if (!cond(st, f, c)) return Flow::Error;
            if (c.truthy()) return exec(st.thenBody, f);
            for (const auto& e : st.elseBody) {
                if (e->type == Stmt::Type::Elif) {
                    ScriptValue ec;
                    if (!cond(*e, f, ec)) return Flow::Error;
                    if (ec.truthy()) return exec(e->thenBody, f);
                } else {
                    return exec(e->thenBody, f);  // final else
                }
            }
            return Flow::Normal;
        }
        case Stmt::Type::Repeat:
            for (int i = 0; i < st.repeatCount; ++i) {
                Flow fl = exec(st.repeatBody, f);
                if (fl == Flow::Break) break;
                if (fl == Flow::Return || fl == Flow::Error) return fl;
                if (!tick(st.line)) return Flow::Error;
            }
            return Flow::Normal;
        case Stmt::Type::While:
            while (true) {
                ScriptValue c;
                if (!eval(*st.whileCond, f, c)) return Flow::Error;
                if (!c.truthy()) break;
                Flow fl = exec(st.whileBody, f);
                if (fl == Flow::Break) break;
                if (fl == Flow::Return || fl == Flow::Error) return fl;
                if (!tick(st.line)) return Flow::Error;
            }
            return Flow::Normal;
        case Stmt::Type::For: {
            ScriptValue a, b;
            if (!eval(*st.forStart, f, a) || !eval(*st.forEnd, f, b)) return Flow::Error;
            for (float i = a.asNumber(); ; i += 1.0f) {
                ScriptValue end;
                if (!eval(*st.forEnd, f, end)) return Flow::Error;  // C++ re-evaluates
                if (!(i <= end.asNumber())) break;
                (*f.vars)[st.forVar] = ScriptValue(i);
                Flow fl = exec(st.forBody, f);
                if (fl == Flow::Break) break;
                if (fl == Flow::Return || fl == Flow::Error) return fl;
                i = readVar(st.forVar, f).asNumber();  // body may modify it
                if (!tick(st.line)) return Flow::Error;
            }
            return Flow::Normal;
        }
        case Stmt::Type::Switch: {
            ScriptValue v;
            if (!eval(*st.switchExpr, f, v)) return Flow::Error;
            int key = static_cast<int>(v.asNumber());
            const Stmt* def = nullptr;
            for (const auto& c : st.switchBody) {
                if (c->conditionValue < -900000.0f) { def = c.get(); continue; }
                if (static_cast<int>(c->conditionValue) == key) {
                    Flow fl = exec(c->thenBody, f);
                    return fl == Flow::Break ? Flow::Normal : fl;
                }
            }
            if (def) {
                Flow fl = exec(def->thenBody, f);
                return fl == Flow::Break ? Flow::Normal : fl;
            }
            return Flow::Normal;
        }
        case Stmt::Type::Return:
            returnValue_ = ScriptValue(0.0f);
            if (st.returnExpr && !eval(*st.returnExpr, f, returnValue_)) return Flow::Error;
            return Flow::Return;
        case Stmt::Type::Break: return Flow::Break;
        case Stmt::Type::Continue: return Flow::Continue;
        case Stmt::Type::Class:   // class bodies are only meaningful in generated C++
        case Stmt::Type::New:
        case Stmt::Type::Elif:
            return Flow::Normal;
        }
        return Flow::Normal;
    }

    bool cond(const Stmt& st, Frame& f, ScriptValue& out) {
        if (st.conditionExpr) return eval(*st.conditionExpr, f, out);
        out = ScriptValue(readVar(st.conditionVar, f).asNumber() > st.conditionValue);
        return true;
    }

    ScriptValue readVar(const std::string& name, Frame& f) const {
        if (name == "delta") return ScriptValue(delta_);
        auto it = f.vars->find(name);
        return it != f.vars->end() ? it->second : ScriptValue(0.0f);
    }

    std::vector<float>& arrayFor(const std::string& name, Frame& f) {
        auto it = f.arrays->find(name);
        if (it == f.arrays->end()) it = f.arrays->emplace(name, std::vector<float>(10, 0.0f)).first;
        return it->second;
    }

    static std::string unescapeCpp(const std::string& s) {
        std::string r;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[++i];
                r += n == 'n' ? '\n' : n == 't' ? '\t' : n == 'r' ? '\r' : n;
            } else {
                r += s[i];
            }
        }
        return r;
    }

    // --- expressions ------------------------------------------------------------
    bool binary(const std::string& op, const ScriptValue& a, const ScriptValue& b,
                std::size_t line, ScriptValue& out) {
        if (op == "+") {
            if (a.isString() || b.isString()) out = ScriptValue(a.toString() + b.toString());
            else out = ScriptValue(a.asNumber() + b.asNumber());
            return true;
        }
        if (op == "==") { out = ScriptValue(a.equals(b)); return true; }
        if (op == "!=") { out = ScriptValue(!a.equals(b)); return true; }
        if ((a.isString() || b.isString()) && (op == "<" || op == ">" || op == "<=" || op == ">=")) {
            const std::string x = a.toString(), y = b.toString();
            out = ScriptValue(op == "<" ? x < y : op == ">" ? x > y : op == "<=" ? x <= y : x >= y);
            return true;
        }
        float x = a.asNumber(), y = b.asNumber();
        if (op == "-") out = ScriptValue(x - y);
        else if (op == "*") out = ScriptValue(x * y);
        else if (op == "/" || op == "%") {
            if (y == 0.0f) {
                runtimeError(line, op == "/" ? "division by zero" : "modulo by zero");
                return false;
            }
            out = ScriptValue(op == "/" ? x / y : std::fmod(x, y));
        }
        else if (op == "<") out = ScriptValue(x < y);
        else if (op == ">") out = ScriptValue(x > y);
        else if (op == "<=") out = ScriptValue(x <= y);
        else if (op == ">=") out = ScriptValue(x >= y);
        else { runtimeError(line, "unknown operator '" + op + "'"); return false; }
        return true;
    }

    bool eval(const Expr& e, Frame& f, ScriptValue& out) {
        switch (e.kind) {
        case Expr::Kind::Number: out = ScriptValue(e.number); return true;
        case Expr::Kind::String: out = ScriptValue(e.strValue); return true;
        case Expr::Kind::Bool: out = ScriptValue(e.boolValue); return true;
        case Expr::Kind::Variable: out = readVar(e.variable, f); return true;
        case Expr::Kind::Unary: {
            ScriptValue v;
            if (!eval(*e.left, f, v)) return false;
            out = e.op == "!" ? ScriptValue(!v.truthy()) : ScriptValue(-v.asNumber());
            return true;
        }
        case Expr::Kind::Binary: {
            if (e.op == "INDEX") {
                ScriptValue idx;
                if (!eval(*e.left, f, idx)) return false;
                auto& arr = arrayFor(e.variable, f);
                long i = static_cast<long>(idx.asNumber());
                if (i < 0 || i >= static_cast<long>(arr.size())) {
                    runtimeError(currentLine_, "array index " + std::to_string(i) + " out of bounds for '" +
                                                   e.variable + "' (size " + std::to_string(arr.size()) + ")");
                    return false;
                }
                out = ScriptValue(arr[static_cast<std::size_t>(i)]);
                return true;
            }
            ScriptValue a;
            if (!eval(*e.left, f, a)) return false;
            // Short-circuit like C++ (generated code) and GDScript.
            if (e.op == "&&") {
                if (!a.truthy()) { out = ScriptValue(false); return true; }
                ScriptValue b;
                if (!eval(*e.right, f, b)) return false;
                out = ScriptValue(b.truthy());
                return true;
            }
            if (e.op == "||") {
                if (a.truthy()) { out = ScriptValue(true); return true; }
                ScriptValue b;
                if (!eval(*e.right, f, b)) return false;
                out = ScriptValue(b.truthy());
                return true;
            }
            ScriptValue b;
            if (!eval(*e.right, f, b)) return false;
            return binary(e.op, a, b, currentLine_, out);
        }
        case Expr::Kind::Call: {
            std::vector<ScriptValue> args;
            args.reserve(e.callArgs.size());
            for (const auto& a : e.callArgs) {
                ScriptValue v;
                if (!eval(*a, f, v)) return false;
                args.push_back(std::move(v));
            }
            depth_++;
            out = callFunction(e.callName, args, depth_);
            depth_--;
            return errors_.empty();
        }
        }
        return false;
    }

    int depth_ = 0;

    ScriptValue callFunction(const std::string& name, const std::vector<ScriptValue>& args,
                             int depth) {
        if (depth > maxDepth_) {
            runtimeError(currentLine_, "stack overflow (call depth > " + std::to_string(maxDepth_) +
                                           ") — check for infinite recursion");
            return ScriptValue(0.0f);
        }
        auto fit = functions_.find(name);
        if (fit != functions_.end()) {
            const FuncDef* fn = fit->second;
            if (args.size() != fn->params.size()) {
                runtimeError(currentLine_, "function '" + name + "' expects " +
                                               std::to_string(fn->params.size()) + " argument(s), got " +
                                               std::to_string(args.size()));
                return ScriptValue(0.0f);
            }
            VarMap locals;
            ArrayMap localArrays;
            for (std::size_t i = 0; i < args.size(); ++i) locals[fn->params[i]] = args[i];
            Frame frame{&locals, &localArrays, std::string()};
            std::size_t savedLine = currentLine_;
            ScriptValue savedRet = returnValue_;
            returnValue_ = ScriptValue(0.0f);
            Flow fl = exec(fn->body, frame);
            ScriptValue result = fl == Flow::Return ? returnValue_ : ScriptValue(0.0f);
            returnValue_ = savedRet;
            currentLine_ = savedLine;
            return result;
        }
        auto nit = natives_.find(name);
        if (nit != natives_.end()) return nit->second(args);
        runtimeError(currentLine_, "unknown function '" + name + "'");
        return ScriptValue(0.0f);
    }
};

} // namespace fm
