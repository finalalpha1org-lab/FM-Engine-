// ============================================================================
// FM Engine — Core: ScriptBacktrace (ported from Godot
// core/object/script_backtrace.h, MIT)
// ----------------------------------------------------------------------------
// A call-stack backtrace for script debugging, ported from Godot's
// ScriptBacktrace, adapted to FM Engine.
//
//   ScriptBacktrace  — stores a series of stack frames with function
//                      names, file locations, line numbers, and local/
//                      member/global variables for debugging.
//
// Design notes (from Godot):
//   - Stack frames contain local and member variables.
//   - Global variables are stored at the top level.
//   - format() produces a human-readable string.
//
// FM Engine adaptation:
//   - Uses std::string / std::vector instead of Godot's String/LocalVector.
//   - Uses JSONValue instead of Godot's Variant for variable values.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/JSON.h>

#include <cstdio>
#include <string>
#include <vector>

namespace fm {

class ScriptBacktrace {
public:
    struct StackVariable {
        std::string name;
        JSONValue value;
    };

    struct StackFrame {
        std::vector<StackVariable> localVariables;
        std::vector<StackVariable> memberVariables;
        std::string function;
        std::string file;
        int line = 0;
    };

    ScriptBacktrace() = default;

    ScriptBacktrace(const std::string& pLanguageName, bool pIncludeVariables = false)
        : languageName_(pLanguageName), includeVariables_(pIncludeVariables) {}

    std::string getLanguageName() const { return languageName_; }
    bool isEmpty() const { return stackFrames_.empty(); }
    int getFrameCount() const { return static_cast<int>(stackFrames_.size()); }

    std::string getFrameFunction(int pIndex) const {
        if (pIndex < 0 || pIndex >= static_cast<int>(stackFrames_.size())) return "";
        return stackFrames_[pIndex].function;
    }

    std::string getFrameFile(int pIndex) const {
        if (pIndex < 0 || pIndex >= static_cast<int>(stackFrames_.size())) return "";
        return stackFrames_[pIndex].file;
    }

    int getFrameLine(int pIndex) const {
        if (pIndex < 0 || pIndex >= static_cast<int>(stackFrames_.size())) return 0;
        return stackFrames_[pIndex].line;
    }

    int getGlobalVariableCount() const {
        return static_cast<int>(globalVariables_.size());
    }

    std::string getGlobalVariableName(int pIndex) const {
        if (pIndex < 0 || pIndex >= static_cast<int>(globalVariables_.size())) return "";
        return globalVariables_[pIndex].name;
    }

    JSONValue getGlobalVariableValue(int pIndex) const {
        if (pIndex < 0 || pIndex >= static_cast<int>(globalVariables_.size())) return JSONValue();
        return globalVariables_[pIndex].value;
    }

    int getLocalVariableCount(int pFrameIndex) const {
        if (pFrameIndex < 0 || pFrameIndex >= static_cast<int>(stackFrames_.size())) return 0;
        return static_cast<int>(stackFrames_[pFrameIndex].localVariables.size());
    }

    std::string getLocalVariableName(int pFrameIndex, int pVarIndex) const {
        if (pFrameIndex < 0 || pFrameIndex >= static_cast<int>(stackFrames_.size())) return "";
        const auto& frame = stackFrames_[pFrameIndex];
        if (pVarIndex < 0 || pVarIndex >= static_cast<int>(frame.localVariables.size())) return "";
        return frame.localVariables[pVarIndex].name;
    }

    JSONValue getLocalVariableValue(int pFrameIndex, int pVarIndex) const {
        if (pFrameIndex < 0 || pFrameIndex >= static_cast<int>(stackFrames_.size())) return JSONValue();
        const auto& frame = stackFrames_[pFrameIndex];
        if (pVarIndex < 0 || pVarIndex >= static_cast<int>(frame.localVariables.size())) return JSONValue();
        return frame.localVariables[pVarIndex].value;
    }

    int getMemberVariableCount(int pFrameIndex) const {
        if (pFrameIndex < 0 || pFrameIndex >= static_cast<int>(stackFrames_.size())) return 0;
        return static_cast<int>(stackFrames_[pFrameIndex].memberVariables.size());
    }

    std::string getMemberVariableName(int pFrameIndex, int pVarIndex) const {
        if (pFrameIndex < 0 || pFrameIndex >= static_cast<int>(stackFrames_.size())) return "";
        const auto& frame = stackFrames_[pFrameIndex];
        if (pVarIndex < 0 || pVarIndex >= static_cast<int>(frame.memberVariables.size())) return "";
        return frame.memberVariables[pVarIndex].name;
    }

    JSONValue getMemberVariableValue(int pFrameIndex, int pVarIndex) const {
        if (pFrameIndex < 0 || pFrameIndex >= static_cast<int>(stackFrames_.size())) return JSONValue();
        const auto& frame = stackFrames_[pFrameIndex];
        if (pVarIndex < 0 || pVarIndex >= static_cast<int>(frame.memberVariables.size())) return JSONValue();
        return frame.memberVariables[pVarIndex].value;
    }

    std::string format(int pIndentAll = 0, int pIndentFrames = 4) const {
        std::string result;
        for (int i = 0; i < static_cast<int>(stackFrames_.size()); ++i) {
            const auto& frame = stackFrames_[i];
            std::string indent(static_cast<std::size_t>(pIndentAll + i * pIndentFrames), ' ');
            result += indent + "#" + std::to_string(i) + ": " + frame.function;
            if (!frame.file.empty()) {
                result += " at " + frame.file;
                if (frame.line > 0) result += ":" + std::to_string(frame.line);
            }
            result += "\n";

            if (includeVariables_) {
                for (const auto& lv : frame.localVariables) {
                    result += indent + "  " + lv.name + " = " + lv.value.dump() + "\n";
                }
                for (const auto& mv : frame.memberVariables) {
                    result += indent + "  " + mv.name + " = " + mv.value.dump() + "\n";
                }
            }
        }
        if (includeVariables_) {
            for (const auto& gv : globalVariables_) {
                result += std::string(static_cast<std::size_t>(pIndentAll), ' ') +
                          gv.name + " = " + gv.value.dump() + "\n";
            }
        }
        return result;
    }

    std::string toString() const { return format(); }

    // Builder helpers
    void addFrame(const std::string& pFunction, const std::string& pFile, int pLine) {
        StackFrame frame;
        frame.function = pFunction;
        frame.file = pFile;
        frame.line = pLine;
        stackFrames_.push_back(frame);
    }

    void addLocalVariable(int pFrameIndex, const std::string& pName, const JSONValue& pValue) {
        if (pFrameIndex >= 0 && pFrameIndex < static_cast<int>(stackFrames_.size())) {
            stackFrames_[pFrameIndex].localVariables.push_back({pName, pValue});
        }
    }

    void addMemberVariable(int pFrameIndex, const std::string& pName, const JSONValue& pValue) {
        if (pFrameIndex >= 0 && pFrameIndex < static_cast<int>(stackFrames_.size())) {
            stackFrames_[pFrameIndex].memberVariables.push_back({pName, pValue});
        }
    }

    void addGlobalVariable(const std::string& pName, const JSONValue& pValue) {
        globalVariables_.push_back({pName, pValue});
    }

private:
    std::vector<StackFrame> stackFrames_;
    std::vector<StackVariable> globalVariables_;
    std::string languageName_;
    bool includeVariables_ = false;
};

}  // namespace fm
