// ============================================================================
// FM Engine — Editor: FM Script Inspector / Debugger (Step 24k)
// ----------------------------------------------------------------------------
// Read-only inspection over the FM Script system: compile source, inspect
// the parsed AST, view generated C++, analyze variables, get autocomplete
// suggestions, and produce a comprehensive text panel. No existing scripting
// code is modified — this header only reads ScriptCompiler's public API.
//
//   ScriptInspector   — compile, error reporting, AST stats, function/
//                       statement listing, C++ source view, formatPanel.
//   ScriptAnalyzer    — static analysis: variable declarations, unused
//                       variables, undefined references, complexity.
//   ScriptAutocomplete — token-based autocomplete suggestions.
// ============================================================================
#pragma once

#include <scripting/Script.h>

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <cstdio>
#include <algorithm>
#include <functional>

namespace fm {

// ============================================================================
// ScriptAnalyzer — static analysis of FM Script AST
// ============================================================================
class ScriptAnalyzer {
public:
    // Analyze the AST and source.
    void analyze(const Script& ast, const std::string& source) {
        declaredVars_.clear();
        usedVars_.clear();
        unusedVars_.clear();
        undefinedRefs_.clear();
        functionCalls_.clear();
        source_ = source;

        // Collect declared variables and function names.
        std::unordered_set<std::string> funcNames;
        for (const auto& fn : ast.functions) {
            funcNames.insert(fn->name);
            // Function params are variables.
            for (const auto& param : fn->params) {
                declaredVars_.insert(param);
                usedVars_.insert(param); // params are "used" by being params
            }
        }

        // Declare checkExpr first (forward reference).
        std::function<void(const Expr&)> checkExpr = [&](const Expr& e) {
            if (e.kind == Expr::Kind::Variable && !e.variable.empty()) {
                usedVars_.insert(e.variable);
                // If it's not declared and not a built-in, it's undefined.
                if (declaredVars_.find(e.variable) == declaredVars_.end() &&
                    isBuiltin(e.variable)) {
                    // built-in, ignore
                } else if (declaredVars_.find(e.variable) == declaredVars_.end()) {
                    undefinedRefs_.insert(e.variable);
                }
            }
            if (e.kind == Expr::Kind::Call && !e.callName.empty()) {
                if (funcNames.find(e.callName) != funcNames.end()) {
                    functionCalls_[e.callName]++;
                }
            }
            if (e.left) checkExpr(*e.left);
            if (e.right) checkExpr(*e.right);
            for (const auto& arg : e.callArgs) checkExpr(*arg);
        };

        // Walk all statements.
        std::function<void(const Stmt&)> walkStmt = [&](const Stmt& stmt) {
            if (stmt.type == Stmt::Type::SetVar && !stmt.varName.empty()) {
                declaredVars_.insert(stmt.varName);
            }
            if (stmt.type == Stmt::Type::Set && !stmt.varName.empty()) {
                declaredVars_.insert(stmt.varName);
            }
            if (stmt.type == Stmt::Type::Run && !stmt.identifier.empty()) {
                // Could be a function call or a node/method call.
                // Track it as a function call if it matches a known function.
                if (funcNames.find(stmt.identifier) != funcNames.end()) {
                    functionCalls_[stmt.identifier]++;
                }
            }
            if (stmt.expr) checkExpr(*stmt.expr);
            if (stmt.conditionExpr) checkExpr(*stmt.conditionExpr);
            if (stmt.whileCond) checkExpr(*stmt.whileCond);
            if (stmt.returnExpr) checkExpr(*stmt.returnExpr);
            if (stmt.arrayIndex) checkExpr(*stmt.arrayIndex);
            if (stmt.arrayValue) checkExpr(*stmt.arrayValue);
            if (stmt.printExpr) checkExpr(*stmt.printExpr);
            for (const auto& child : stmt.thenBody) walkStmt(*child);
            for (const auto& child : stmt.elseBody) walkStmt(*child);
            for (const auto& child : stmt.repeatBody) walkStmt(*child);
            for (const auto& child : stmt.whileBody) walkStmt(*child);
        };

        for (const auto& stmt : ast.statements) walkStmt(*stmt);
        for (const auto& fn : ast.functions) {
            for (const auto& stmt : fn->body) walkStmt(*stmt);
        }

        // Find unused variables.
        for (const auto& v : declaredVars_) {
            if (usedVars_.find(v) == usedVars_.end()) {
                unusedVars_.insert(v);
            }
        }
    }

    int variableCount() const { return static_cast<int>(declaredVars_.size()); }

    const std::unordered_set<std::string>& declaredVars() const { return declaredVars_; }
    const std::unordered_set<std::string>& unusedVars() const { return unusedVars_; }
    const std::unordered_set<std::string>& undefinedRefs() const { return undefinedRefs_; }

    struct CallInfo {
        std::string name;
        int count;
    };

    std::vector<CallInfo> functionCalls() const {
        std::vector<CallInfo> out;
        for (const auto& [name, count] : functionCalls_) {
            out.push_back({name, count});
        }
        std::sort(out.begin(), out.end(),
                  [](const CallInfo& a, const CallInfo& b) { return a.count > b.count; });
        return out;
    }

    // ---- Text report ----

    std::string formatReport() const {
        std::string out;
        out += "=== Script Analysis ===\n";
        out += "Declared variables: " + std::to_string(declaredVars_.size()) + "\n";
        out += "Unused variables: " + std::to_string(unusedVars_.size()) + "\n";
        out += "Undefined references: " + std::to_string(undefinedRefs_.size()) + "\n";
        out += "Function calls: " + std::to_string(functionCalls_.size()) + "\n";

        if (!unusedVars_.empty()) {
            out += "Unused variables: ";
            for (const auto& v : unusedVars_) {
                out += v + " ";
            }
            out += "\n";
        }
        if (!undefinedRefs_.empty()) {
            out += "Undefined references: ";
            for (const auto& v : undefinedRefs_) {
                out += v + " ";
            }
            out += "\n";
        }
        auto calls = functionCalls();
        if (!calls.empty()) {
            out += "Function call counts:\n";
            for (const auto& c : calls) {
                out += "  " + c.name + ": " + std::to_string(c.count) + "\n";
            }
        }
        return out;
    }

private:
    static bool isBuiltin(const std::string& name) {
        // Common built-in names that aren't user-declared.
        static const std::unordered_set<std::string> builtins = {
            "true", "false", "sin", "cos", "tan", "sqrt", "abs",
            "floor", "ceil", "min", "max", "random", "length", "dot",
            "cross", "normalize", "lerp", "clamp", "pi", "e"
        };
        return builtins.find(name) != builtins.end();
    }

    std::string source_;
    std::unordered_set<std::string> declaredVars_;
    std::unordered_set<std::string> usedVars_;
    std::unordered_set<std::string> unusedVars_;
    std::unordered_set<std::string> undefinedRefs_;
    std::unordered_map<std::string, int> functionCalls_;
};


// ============================================================================
// ScriptInspector — compile-time inspection of FM Script source
// ============================================================================
class ScriptInspector {
public:
    ScriptInspector() = default;

    // Compile FM Script source. Returns true on success.
    bool compile(const std::string& source) {
        return compiler_.compile(source);
    }

    bool hasCompiled() const { return compiled_; }
    bool hasErrors() const { return !compiler_.errors().empty(); }

    // ---- Errors ----
    const std::vector<ScriptError>& errors() const { return compiler_.errors(); }

    struct ErrorInfo {
        std::size_t line = 0;
        std::string message;
    };

    std::vector<ErrorInfo> errorList() const {
        std::vector<ErrorInfo> out;
        for (const auto& e : compiler_.errors()) {
            out.push_back({e.line, e.message});
        }
        return out;
    }

    // ---- Generated C++ ----
    const std::string& cppSource() const { return compiler_.cppSource(); }

    // ---- AST access ----
    const Script& ast() const { return compiler_.ast(); }

    // ---- AST statistics ----

    struct ScriptStats {
        int functionCount = 0;
        int statementCount = 0;
        int totalLines = 0;
        int variableCount = 0;
        int expressionCount = 0;
    };

    ScriptStats stats() const {
        ScriptStats s;
        const Script& ast = compiler_.ast();
        s.functionCount = static_cast<int>(ast.functions.size());
        s.statementCount = static_cast<int>(ast.statements.size());
        for (const auto& fn : ast.functions) {
            s.statementCount += static_cast<int>(fn->body.size());
        }
        // Count expressions by walking the AST.
        // Declare countExpr first (forward reference).
        std::function<void(const Expr&, ScriptStats&)> countExpr =
            [&](const Expr& e, ScriptStats& st) {
                ++st.expressionCount;
                if (e.left) countExpr(*e.left, st);
                if (e.right) countExpr(*e.right, st);
                for (const auto& arg : e.callArgs) countExpr(*arg, st);
            };
        std::function<void(const Stmt&)> countStmt = [&](const Stmt& stmt) {
            ++s.expressionCount;
            if (stmt.expr) {
                countExpr(*stmt.expr, s);
            }
            if (stmt.conditionExpr) countExpr(*stmt.conditionExpr, s);
            if (stmt.whileCond) countExpr(*stmt.whileCond, s);
            if (stmt.returnExpr) countExpr(*stmt.returnExpr, s);
            if (stmt.arrayIndex) countExpr(*stmt.arrayIndex, s);
            if (stmt.arrayValue) countExpr(*stmt.arrayValue, s);
            for (const auto& child : stmt.thenBody) countStmt(*child);
            for (const auto& child : stmt.elseBody) countStmt(*child);
            for (const auto& child : stmt.repeatBody) countStmt(*child);
            for (const auto& child : stmt.whileBody) countStmt(*child);
        };
        for (const auto& stmt : ast.statements) countStmt(*stmt);
        for (const auto& fn : ast.functions) {
            for (const auto& stmt : fn->body) countStmt(*stmt);
        }
        // Variable count from analyzer.
        s.variableCount = analyzer_.variableCount();
        // Total lines: estimate from source.
        s.totalLines = source_.empty() ? 0 :
            static_cast<int>(std::count(source_.begin(), source_.end(), '\n')) + 1;
        if (!source_.empty() && source_.back() == '\n') --s.totalLines;
        return s;
    }

    // ---- Function listing ----

    struct FunctionInfo {
        std::string name;
        std::vector<std::string> params;
        int bodySize = 0;
    };

    std::vector<FunctionInfo> listFunctions() const {
        std::vector<FunctionInfo> out;
        for (const auto& fn : compiler_.ast().functions) {
            FunctionInfo fi;
            fi.name = fn->name;
            fi.params = fn->params;
            fi.bodySize = static_cast<int>(fn->body.size());
            out.push_back(std::move(fi));
        }
        return out;
    }

    // ---- Statement listing ----

    struct StatementInfo {
        std::size_t line = 0;
        std::string type;  // "call", "var", "set", "if", "repeat", "while", "return", "print", "array"
        std::string target; // identifier or var name
    };

    std::vector<StatementInfo> listStatements() const {
        std::vector<StatementInfo> out;
        std::function<void(const Stmt&)> walk = [&](const Stmt& stmt) {
            StatementInfo si;
            si.line = 0;  // Stmt has no line field
            if (stmt.type == Stmt::Type::Run) {
                si.type = "run";
                si.target = stmt.identifier;
            } else if (stmt.type == Stmt::Type::SetVar) {
                si.type = "set";
                si.target = stmt.varName;
            } else if (stmt.type == Stmt::Type::Set) {
                si.type = "set";
                si.target = stmt.varName;
            } else if (stmt.type == Stmt::Type::If) {
                si.type = "if";
                si.target = stmt.conditionVar;
            } else if (stmt.type == Stmt::Type::Repeat) {
                si.type = "repeat";
                si.target = stmt.varName;
            } else if (stmt.type == Stmt::Type::While) {
                si.type = "while";
            } else if (stmt.type == Stmt::Type::Return) {
                si.type = "return";
            } else if (stmt.type == Stmt::Type::Print) {
                si.type = "print";
            } else if (stmt.type == Stmt::Type::Array) {
                si.type = "array";
                si.target = stmt.arrayName;
            } else {
                si.type = "unknown";
            }
            out.push_back(si);
            for (const auto& child : stmt.thenBody) walk(*child);
            for (const auto& child : stmt.elseBody) walk(*child);
            for (const auto& child : stmt.repeatBody) walk(*child);
            for (const auto& child : stmt.whileBody) walk(*child);
        };
        for (const auto& stmt : compiler_.ast().statements) walk(*stmt);
        for (const auto& fn : compiler_.ast().functions) {
            for (const auto& stmt : fn->body) walk(*stmt);
        }
        return out;
    }

    // ---- Autocomplete ----

    std::vector<std::string> suggest(const std::string& partial,
                                     std::size_t cursorPos) const {
        return const_cast<ScriptCompiler&>(compiler_).suggest(partial, cursorPos);
    }

    // ---- Text panel ----

    std::string formatPanel() const {
        std::string out;
        if (!compiled_) {
            out += "=== Script (not compiled) ===\n";
            return out;
        }
        auto s = stats();
        out += "=== FM Script ===\n";
        out += "Lines: " + std::to_string(s.totalLines) + "\n";
        out += "Functions: " + std::to_string(s.functionCount) + "\n";
        out += "Statements: " + std::to_string(s.statementCount) + "\n";
        out += "Expressions: " + std::to_string(s.expressionCount) + "\n";
        out += "Variables: " + std::to_string(s.variableCount) + "\n";

        if (hasErrors()) {
            out += "Errors (" + std::to_string(errors().size()) + "):\n";
            for (const auto& e : errorList()) {
                out += "  line " + std::to_string(e.line) + ": " + e.message + "\n";
            }
        } else {
            out += "Compilation: OK\n";
        }

        auto funcs = listFunctions();
        if (!funcs.empty()) {
            out += "Functions:\n";
            for (const auto& f : funcs) {
                out += "  " + f.name + "(";
                for (size_t i = 0; i < f.params.size(); ++i) {
                    if (i > 0) out += ", ";
                    out += f.params[i];
                }
                out += ") — " + std::to_string(f.bodySize) + " stmts\n";
            }
        }

        auto stmts = listStatements();
        if (!stmts.empty()) {
            out += "Statements (" + std::to_string(stmts.size()) + "):\n";
            for (const auto& si : stmts) {
                out += "  line " + std::to_string(si.line) + ": " +
                       si.type;
                if (!si.target.empty()) {
                    out += " " + si.target;
                }
                out += "\n";
            }
        }

        if (!compiler_.cppSource().empty()) {
            const auto& cpp = compiler_.cppSource();
            out += "Generated C++ (" + std::to_string(cpp.size()) +
                   " bytes):\n";
            // Show first few lines.
            int lines = 0;
            std::size_t pos = 0;
            while (pos < cpp.size() && lines < 5) {
                auto next = cpp.find('\n', pos);
                if (next == std::string::npos) break;
                out += "  " + cpp.substr(pos, next - pos) + "\n";
                pos = next + 1;
                ++lines;
            }
            if (lines >= 5) out += "  ...\n";
        }

        return out;
    }

    // ---- Analyzer access ----

    ScriptAnalyzer& analyzer() { return analyzer_; }
    const ScriptAnalyzer& analyzer() const { return analyzer_; }

    // Re-run analysis on the current AST.
    void analyze() {
        analyzer_.analyze(compiler_.ast(), source_);
    }

private:
    ScriptCompiler compiler_;
    ScriptAnalyzer analyzer_;
    std::string source_;
    bool compiled_ = false;

public:
    // Set the source (for line counting). Call before compile().
    void setSource(const std::string& source) {
        source_ = source;
    }

    // Compile with source tracking.
    bool compileAndTrack(const std::string& source) {
        source_ = source;
        compiled_ = compiler_.compile(source);
        if (compiled_) {
            analyzer_.analyze(compiler_.ast(), source_);
        }
        return compiled_;
    }
};

// ============================================================================
// ScriptAutocomplete — token-based autocomplete wrapper
// ============================================================================
class ScriptAutocomplete {
public:
    explicit ScriptAutocomplete(ScriptCompiler& compiler)
        : compiler_(&compiler) {}

    ScriptAutocomplete() = default;

    void setCompiler(ScriptCompiler& compiler) { compiler_ = &compiler; }

    std::vector<std::string> complete(const std::string& partial,
                                      std::size_t cursorPos) const {
        if (!compiler_) return {};
        return compiler_->suggest(partial, cursorPos);
    }

    // Complete with a set of known keywords/functions added.
    std::vector<std::string> completeWithContext(
        const std::string& partial, std::size_t cursorPos,
        const std::vector<std::string>& extra = {}) const {
        auto base = complete(partial, cursorPos);
        for (const auto& e : extra) {
            if (e.find(partial) == 0) {
                bool found = false;
                for (const auto& b : base) {
                    if (b == e) { found = true; break; }
                }
                if (!found) base.push_back(e);
            }
        }
        return base;
    }

private:
    ScriptCompiler* compiler_ = nullptr;
};

} // namespace fm
