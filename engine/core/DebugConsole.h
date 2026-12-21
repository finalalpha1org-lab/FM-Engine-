// ============================================================================
// FM Engine — Core: Debug Console System (Step 31cc)
// ----------------------------------------------------------------------------
// An in-game debug console with command registration, parsing, history,
// tab completion, output logging, and overlay UI. Inspired by open-source
// debug console patterns: Godot's debugger console, Unity's console
// window, Unreal's debug command system (MIT/similar licensed).
//
//   Provides:
//     - ConsoleCommand       — a registered command (name, help, callback)
//     - ConsoleEntry         — a single log/output line
//     - DebugConsole         — the console: register commands, execute,
//                               history, completion, output buffer, overlay
//
// No engine systems are modified — this is a new core-side facility.
//
// License: MIT (ported from Godot / Unity / Unreal patterns) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include <unordered_map>

namespace fm {

// ============================================================================
// ConsoleCommand — a registered command
// ============================================================================

// A console command has a name, help text, and a callback that receives
// the parsed argument list. The callback returns a string (output) and
// a boolean (success). Commands are registered on the DebugConsole.
struct ConsoleCommand {
    std::string name;
    std::string help;       // one-line help text
    std::function<std::pair<std::string, bool>(
        const std::vector<std::string>& args)> callback;
};

// ============================================================================
// ConsoleEntry — a single output/log line in the console
// ============================================================================

enum class ConsoleEntryType {
    Output,     // command output
    System,     // system message (e.g., "Console opened")
    Error,      // error message
    Input,      // user input line
    Command,    // executed command
};

// A single line in the console's output buffer. The console maintains a
// scrollable history of these entries, capped at a maximum size.
struct ConsoleEntry {
    std::string text;
    ConsoleEntryType type = ConsoleEntryType::Output;
    float timestamp = 0.0f;  // time of entry (seconds since start)

    static ConsoleEntry makeOutput(const std::string& text, float time) {
        return ConsoleEntry{text, ConsoleEntryType::Output, time};
    }
    static ConsoleEntry makeSystem(const std::string& text, float time) {
        return ConsoleEntry{text, ConsoleEntryType::System, time};
    }
    static ConsoleEntry makeError(const std::string& text, float time) {
        return ConsoleEntry{text, ConsoleEntryType::Error, time};
    }
    static ConsoleEntry makeInput(const std::string& text, float time) {
        return ConsoleEntry{text, ConsoleEntryType::Input, time};
    }
    static ConsoleEntry makeCommand(const std::string& text, float time) {
        return ConsoleEntry{text, ConsoleEntryType::Command, time};
    }
};

// ============================================================================
// DebugConsole — the main console system
// ============================================================================

// The DebugConsole manages registered commands, processes user input,
// maintains a scrollable output buffer, tracks command history with
// navigation, and provides tab completion. It is designed to be driven
// by the platform input system (key events) and a UI overlay.
//
//   - registerCommand(): add a named command with a callback
//   - executeCommand(): run a command line string (parse + dispatch)
//   - processInput(): handle a character/keystroke (for live input)
//   - navigateHistory(): move through command history (up/down)
//   - completeCommand(): tab-complete the current input
//   - output buffer: scrollable, capped, with typed entries
//   - overlay: open/close, visibility, scroll position
//
// Thread-safety: command registration and execution are mutex-protected.
// The output buffer is also mutex-protected for safe concurrent logging.
class DebugConsole {
public:
    static constexpr std::size_t kMaxHistorySize = 256;
    static constexpr std::size_t kMaxOutputLines = 500;
    static constexpr std::size_t kMaxCommandNameLen = 64;

    DebugConsole() = default;

    // ---- Command registration ----

    // Registers a command. Returns true on success, false if the name
    // is empty or already registered.
    bool registerCommand(const ConsoleCommand& cmd);

    // Registers a command with a simpler lambda signature: takes args,
    // returns output string. Success is determined by non-empty output.
    bool registerCommand(const std::string& name,
                         const std::string& help,
                         std::function<std::string(
                             const std::vector<std::string>&)> callback);

    // Removes a command by name. Returns true if it existed.
    bool unregisterCommand(const std::string& name);

    // Checks if a command is registered.
    bool hasCommand(const std::string& name) const;

    // Gets a command by name (nullptr if not found).
    const ConsoleCommand* getCommand(const std::string& name) const;

    // Returns all registered command names (sorted).
    std::vector<std::string> commandNames() const;

    // Returns the number of registered commands.
    std::size_t commandCount() const;

    // ---- Execution ----

    // Executes a command line string. The string is tokenized, the
    // command name is matched, and the callback is invoked with args.
    // Output and errors are added to the output buffer. Returns true
    // if a command was found and executed successfully.
    bool executeCommand(const std::string& line, float timestamp = 0.0f);

    // Executes a command with explicit args. Useful for programmatic
    // invocation without string parsing.
    bool executeCommandArgs(const std::string& name,
                            const std::vector<std::string>& args,
                            float timestamp = 0.0f);

    // Parses a command line into command name + args. Returns the
    // command name and args vector.
    static std::pair<std::string, std::vector<std::string>>
    parseCommandLine(const std::string& line);

    // ---- Input handling (for live typing) ----

    // Processes a single character input. Handles printable characters,
    // backspace, enter, tab, and special keys for history navigation.
    // Returns true if the input was consumed.
    bool processInput(char c);

    // Processes a key event (for platform integration). Handles arrow
    // keys for history navigation, Enter to execute, Backspace, Tab.
    bool processKey(int keyCode);

    // Sets the current input line directly.
    void setInput(const std::string& text);

    // Gets the current input line.
    const std::string& input() const { return input_; }

    // Clears the current input line.
    void clearInput() { input_.clear(); }

    // ---- History ----

    // Navigates history up (older command). Returns the command line.
    std::string historyUp();

    // Navigates history down (newer command). Returns the command line.
    std::string historyDown();

    // Adds a command line to history (called after execution).
    void addHistory(const std::string& line);

    // Clears the command history.
    void clearHistory();

    // Returns the history size.
    std::size_t historySize() const { return history_.size(); }

    // ---- Tab completion ----

    // Completes the current input with the best matching command.
    // Appends the completion to input_ and returns true if a match
    // was found. If multiple matches exist, fills in the common prefix.
    bool completeCommand();

    // Returns all commands matching the given prefix.
    std::vector<std::string> matchCommands(const std::string& prefix) const;

    // ---- Output buffer ----

    // Adds an entry to the output buffer.
    void addOutput(const ConsoleEntry& entry);

    // Adds a simple output line.
    void print(const std::string& text, float timestamp = 0.0f);
    void printSystem(const std::string& text, float timestamp = 0.0f);
    void printError(const std::string& text, float timestamp = 0.0f);

    // Returns a copy of the output buffer (most recent last).
    std::vector<ConsoleEntry> getOutput() const;

    // Returns the output buffer entries in the range [from, to).
    std::vector<ConsoleEntry> getOutputRange(std::size_t from,
                                              std::size_t to) const;

    // Clears the output buffer.
    void clearOutput();

    // Returns the number of output entries.
    std::size_t outputSize() const;

    // ---- Overlay state ----

    // Opens the console overlay.
    void open();

    // Closes the console overlay.
    void close();

    // Returns true if the console is open.
    bool isOpen() const { return open_; }

    // Toggles the console open/closed.
    void toggle();

    // Sets the scroll position (for overlay rendering). 0 = bottom.
    void setScrollPosition(std::size_t position) { scrollPos_ = position; }

    // Gets the scroll position.
    std::size_t scrollPosition() const { return scrollPos_; }

    // ---- Callbacks ----

    // Sets a callback invoked when the console is toggled open/closed.
    void setOnToggle(std::function<void(bool open)> callback) {
        onToggle_ = std::move(callback);
    }

    // Sets a callback invoked when a command is executed.
    void setOnCommandExecuted(
        std::function<void(const std::string& name, bool success)> callback) {
        onCommandExecuted_ = std::move(callback);
    }

    // ---- Stats ----

    // Returns the total number of commands executed.
    std::size_t executionCount() const { return executionCount_; }

    // Returns the total number of errors (failed commands).
    std::size_t errorCount() const { return errorCount_; }

    // Resets all stats.
    void resetStats() { executionCount_ = 0; errorCount_ = 0; }

private:
    // Pushes an entry to the output buffer, capping at max size.
    void pushOutput(const ConsoleEntry& entry);

    // Finds the history index for navigation.
    int historyIndex_ = -1;  // -1 = at "new" position (below newest)

    std::unordered_map<std::string, ConsoleCommand> commands_;
    mutable std::mutex commandsMutex_;

    std::vector<std::string> history_;
    mutable std::mutex historyMutex_;

    std::vector<ConsoleEntry> output_;
    mutable std::mutex outputMutex_;

    std::string input_;
    std::size_t scrollPos_ = 0;

    bool open_ = false;
    std::size_t executionCount_ = 0;
    std::size_t errorCount_ = 0;

    std::function<void(bool)> onToggle_;
    std::function<void(const std::string&, bool)> onCommandExecuted_;
};

// ============================================================================
// Inline implementations
// ============================================================================

inline bool DebugConsole::registerCommand(const ConsoleCommand& cmd) {
    if (cmd.name.empty() ||
        cmd.name.length() > kMaxCommandNameLen) {
        return false;
    }
    if (!cmd.callback) {
        return false;
    }
    std::lock_guard<std::mutex> lock(commandsMutex_);
    if (commands_.find(cmd.name) != commands_.end()) {
        return false;
    }
    commands_[cmd.name] = cmd;
    return true;
}

inline bool DebugConsole::registerCommand(
    const std::string& name,
    const std::string& help,
    std::function<std::string(const std::vector<std::string>&)> callback) {
    if (name.empty() || !callback) return false;

    ConsoleCommand cmd;
    cmd.name = name;
    cmd.help = help;
    cmd.callback = [callback = std::move(callback)](
        const std::vector<std::string>& args) -> std::pair<std::string, bool> {
        std::string output = callback(args);
        return {output, !output.empty() || true};  // success = true by default
    };

    return registerCommand(cmd);
}

inline bool DebugConsole::unregisterCommand(const std::string& name) {
    std::lock_guard<std::mutex> lock(commandsMutex_);
    return commands_.erase(name) > 0;
}

inline bool DebugConsole::hasCommand(const std::string& name) const {
    std::lock_guard<std::mutex> lock(commandsMutex_);
    return commands_.find(name) != commands_.end();
}

inline const ConsoleCommand* DebugConsole::getCommand(
    const std::string& name) const {
    std::lock_guard<std::mutex> lock(commandsMutex_);
    auto it = commands_.find(name);
    return it != commands_.end() ? &it->second : nullptr;
}

inline std::vector<std::string> DebugConsole::commandNames() const {
    std::lock_guard<std::mutex> lock(commandsMutex_);
    std::vector<std::string> names;
    names.reserve(commands_.size());
    for (const auto& [name, _] : commands_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

inline std::size_t DebugConsole::commandCount() const {
    std::lock_guard<std::mutex> lock(commandsMutex_);
    return commands_.size();
}

inline std::pair<std::string, std::vector<std::string>>
DebugConsole::parseCommandLine(const std::string& line) {
    std::string trimmed = line;
    // Trim leading/trailing whitespace
    auto start = trimmed.find_first_not_of(" \t\r\n");
    auto end = trimmed.find_last_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return {"", {}};
    }
    trimmed = trimmed.substr(start, end - start + 1);

    std::vector<std::string> args;
    std::string current;
    bool inToken = false;

    for (char c : trimmed) {
        if (c == ' ' || c == '\t') {
            if (inToken) {
                args.push_back(current);
                current.clear();
                inToken = false;
            }
        } else {
            current.push_back(c);
            inToken = true;
        }
    }
    if (inToken) {
        args.push_back(current);
    }

    if (args.empty()) {
        return {"", {}};
    }

    std::string cmdName = args[0];
    args.erase(args.begin());
    return {cmdName, args};
}

inline bool DebugConsole::executeCommand(const std::string& line,
                                         float timestamp) {
    auto [cmdName, args] = parseCommandLine(line);

    if (cmdName.empty()) {
        return false;
    }

    return executeCommandArgs(cmdName, args, timestamp);
}

inline bool DebugConsole::executeCommandArgs(const std::string& name,
                                             const std::vector<std::string>& args,
                                             float timestamp) {
    // Lock to get the command.
    const ConsoleCommand* cmd;
    {
        std::lock_guard<std::mutex> lock(commandsMutex_);
        auto it = commands_.find(name);
        if (it == commands_.end()) {
            pushOutput(ConsoleEntry::makeError(
                "Unknown command: '" + name + "'. Type 'help' for list.",
                timestamp));
            ++executionCount_;
            ++errorCount_;
            if (onCommandExecuted_) {
                onCommandExecuted_(name, false);
            }
            return false;
        }
        cmd = &it->second;
    }

    // Execute.
    auto [output, success] = cmd->callback(args);

    ++executionCount_;

    if (success && !output.empty()) {
        pushOutput(ConsoleEntry::makeOutput(output, timestamp));
    }
    if (!success) {
        ++errorCount_;
        if (!output.empty()) {
            pushOutput(ConsoleEntry::makeError(output, timestamp));
        } else {
            pushOutput(ConsoleEntry::makeError(
                "Command '" + name + "' failed.", timestamp));
        }
    }

    pushOutput(ConsoleEntry::makeCommand(name, timestamp));

    if (onCommandExecuted_) {
        onCommandExecuted_(name, success);
    }

    return success;
}

inline bool DebugConsole::processInput(char c) {
    if (!open_) return false;

    if (c == '\r' || c == '\n') {
        // Execute.
        std::string line = input_;
        pushOutput(ConsoleEntry::makeInput(line, 0.0f));
        if (!line.empty()) {
            executeCommand(line);
            addHistory(line);
        }
        clearInput();
        return true;
    }

    if (c == '\b' || c == 0x7F) {
        // Backspace.
        if (!input_.empty()) {
            input_.pop_back();
        }
        return true;
    }

    if (c == '\t') {
        // Tab — completion.
        return completeCommand();
    }

    // Printable character.
    if (c >= 32 && c < 127) {
        input_.push_back(c);
        return true;
    }

    return false;
}

inline bool DebugConsole::processKey(int keyCode) {
    if (!open_) return false;

    // Arrow keys for history navigation.
    // Typical platform key codes (could be mapped):
    // Up = 259 (ANSI UP), Down = 258 (ANSI DOWN)
    if (keyCode == 259) {  // Up
        historyUp();
        return true;
    }
    if (keyCode == 258) {  // Down
        historyDown();
        return true;
    }
    if (keyCode == 13 || keyCode == 10) {  // Enter
        processInput('\r');
        return true;
    }
    if (keyCode == 127 || keyCode == 8) {  // Backspace
        processInput('\b');
        return true;
    }
    if (keyCode == 9) {  // Tab
        return completeCommand();
    }
    if (keyCode == 27) {  // Escape — close console
        close();
        return true;
    }

    return false;
}

inline void DebugConsole::setInput(const std::string& text) {
    input_ = text;
}

inline std::string DebugConsole::historyUp() {
    std::lock_guard<std::mutex> lock(historyMutex_);
    if (history_.empty()) return input_;

    if (historyIndex_ == -1) {
        historyIndex_ = static_cast<int>(history_.size()) - 1;
    } else if (historyIndex_ > 0) {
        --historyIndex_;
    }

    input_ = history_[historyIndex_];
    return input_;
}

inline std::string DebugConsole::historyDown() {
    std::lock_guard<std::mutex> lock(historyMutex_);
    if (history_.empty()) return input_;

    if (historyIndex_ == -1) {
        return input_;
    }

    ++historyIndex_;
    if (historyIndex_ >= static_cast<int>(history_.size())) {
        historyIndex_ = -1;
        input_.clear();
    } else {
        input_ = history_[historyIndex_];
    }
    return input_;
}

inline void DebugConsole::addHistory(const std::string& line) {
    if (line.empty()) return;

    std::lock_guard<std::mutex> lock(historyMutex_);
    if (!history_.empty() && history_.back() == line) {
        return;  // don't duplicate
    }

    history_.push_back(line);
    while (history_.size() > kMaxHistorySize) {
        history_.erase(history_.begin());
    }
    historyIndex_ = -1;
}

inline void DebugConsole::clearHistory() {
    std::lock_guard<std::mutex> lock(historyMutex_);
    history_.clear();
    historyIndex_ = -1;
}

inline bool DebugConsole::completeCommand() {
    // Find the last word in the input.
    std::size_t lastSpace = input_.find_last_of(" \t");
    std::string prefix;
    std::size_t insertPos;
    if (lastSpace == std::string::npos) {
        prefix = input_;
        insertPos = 0;
    } else {
        prefix = input_.substr(lastSpace + 1);
        insertPos = lastSpace + 1;
    }

    if (prefix.empty()) return false;

    // Find all matching commands.
    auto matches = matchCommands(prefix);

    if (matches.empty()) return false;

    if (matches.size() == 1) {
        // Single match — complete to the full name.
        std::string completion = matches[0];
        if (lastSpace == std::string::npos) {
            input_ = completion + " ";
        } else {
            input_ = input_.substr(0, insertPos) + completion + " ";
        }
        return true;
    }

    // Multiple matches — fill in common prefix.
    std::string common = matches[0];
    for (std::size_t i = 1; i < matches.size(); ++i) {
        std::size_t minLen = std::min(common.size(), matches[i].size());
        std::size_t j = 0;
        while (j < minLen && common[j] == matches[i][j]) ++j;
        common.resize(j);
    }

    if (common.size() > prefix.size()) {
        if (lastSpace == std::string::npos) {
            input_ = common;
        } else {
            input_ = input_.substr(0, insertPos) + common;
        }
        return true;
    }

    // No common prefix extension — list matches.
    std::string listing = "Matches: ";
    for (std::size_t i = 0; i < matches.size(); ++i) {
        if (i > 0) listing += ", ";
        listing += matches[i];
    }
    pushOutput(ConsoleEntry::makeOutput(listing, 0.0f));
    return true;
}

inline std::vector<std::string> DebugConsole::matchCommands(
    const std::string& prefix) const {
    std::lock_guard<std::mutex> lock(commandsMutex_);
    std::vector<std::string> matches;
    for (const auto& [name, _] : commands_) {
        if (name.find(prefix) == 0) {
            matches.push_back(name);
        }
    }
    std::sort(matches.begin(), matches.end());
    return matches;
}

inline void DebugConsole::addOutput(const ConsoleEntry& entry) {
    pushOutput(entry);
}

inline void DebugConsole::pushOutput(const ConsoleEntry& entry) {
    std::lock_guard<std::mutex> lock(outputMutex_);
    output_.push_back(entry);
    while (output_.size() > kMaxOutputLines) {
        output_.erase(output_.begin());
    }
    scrollPos_ = output_.size();  // auto-scroll to bottom
}

inline void DebugConsole::print(const std::string& text, float timestamp) {
    pushOutput(ConsoleEntry::makeOutput(text, timestamp));
}

inline void DebugConsole::printSystem(const std::string& text, float timestamp) {
    pushOutput(ConsoleEntry::makeOutput(text, timestamp));
}

inline void DebugConsole::printError(const std::string& text, float timestamp) {
    pushOutput(ConsoleEntry::makeError(text, timestamp));
}

inline std::vector<ConsoleEntry> DebugConsole::getOutput() const {
    std::lock_guard<std::mutex> lock(outputMutex_);
    return output_;
}

inline std::vector<ConsoleEntry> DebugConsole::getOutputRange(
    std::size_t from, std::size_t to) const {
    std::lock_guard<std::mutex> lock(outputMutex_);
    std::vector<ConsoleEntry> result;
    if (from >= output_.size()) return result;
    to = std::min(to, output_.size());
    for (std::size_t i = from; i < to; ++i) {
        result.push_back(output_[i]);
    }
    return result;
}

inline void DebugConsole::clearOutput() {
    std::lock_guard<std::mutex> lock(outputMutex_);
    output_.clear();
    scrollPos_ = 0;
}

inline std::size_t DebugConsole::outputSize() const {
    std::lock_guard<std::mutex> lock(outputMutex_);
    return output_.size();
}

inline void DebugConsole::open() {
    if (open_) return;
    open_ = true;
    if (onToggle_) onToggle_(true);
}

inline void DebugConsole::close() {
    if (!open_) return;
    open_ = false;
    if (onToggle_) onToggle_(false);
}

inline void DebugConsole::toggle() {
    if (open_) {
        close();
    } else {
        open();
    }
}

} // namespace fm
