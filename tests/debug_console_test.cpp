// ============================================================================
// FM Engine — Debug Console System Tests (Step 31cc)
// ----------------------------------------------------------------------------
// Tests for ConsoleCommand, ConsoleEntry, and DebugConsole.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/DebugConsole.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

using fm::ConsoleCommand;
using fm::ConsoleEntry;
using fm::ConsoleEntryType;
using fm::DebugConsole;

// ============================================================================
// Command registration
// ============================================================================

static void test_register_command() {
    std::printf("  test_register_command...\n");

    DebugConsole console;

    ConsoleCommand cmd;
    cmd.name = "hello";
    cmd.help = "Says hello";
    cmd.callback = [](const std::vector<std::string>& args) {
        return std::make_pair(std::string("Hello!"), true);
    };

    CHECK(console.registerCommand(cmd));
    CHECK(console.hasCommand("hello"));
    CHECK(console.commandCount() == 1);
}

static void test_register_duplicate() {
    std::printf("  test_register_duplicate...\n");

    DebugConsole console;
    console.registerCommand("test", "help", [](const auto&) { return ""; });

    // Duplicate should fail
    CHECK(!console.registerCommand("test", "help", [](const auto&) { return ""; }));
    CHECK(console.commandCount() == 1);
}

static void test_register_empty_name() {
    std::printf("  test_register_empty_name...\n");

    DebugConsole console;
    CHECK(!console.registerCommand("", "help", [](const auto&) { return ""; }));
    CHECK(console.commandCount() == 0);
}

static void test_register_lambda() {
    std::printf("  test_register_lambda...\n");

    DebugConsole console;
    CHECK(console.registerCommand("add", "Adds two numbers",
        [](const std::vector<std::string>& args) {
            if (args.size() < 2) return std::string("Usage: add <a> <b>");
            int a = std::stoi(args[0]);
            int b = std::stoi(args[1]);
            return std::to_string(a + b);
        }));

    CHECK(console.hasCommand("add"));
}

static void test_unregister_command() {
    std::printf("  test_unregister_command...\n");

    DebugConsole console;
    console.registerCommand("temp", "help", [](const auto&) { return ""; });
    CHECK(console.hasCommand("temp"));

    CHECK(console.unregisterCommand("temp"));
    CHECK(!console.hasCommand("temp"));
    CHECK(console.commandCount() == 0);

    CHECK(!console.unregisterCommand("nonexistent"));
}

static void test_get_command() {
    std::printf("  test_get_command...\n");

    DebugConsole console;
    console.registerCommand("mycmd", "My command",
        [](const auto&) { return "output"; });

    auto* cmd = console.getCommand("mycmd");
    CHECK(cmd != nullptr);
    CHECK(cmd->name == "mycmd");
    CHECK(cmd->help == "My command");

    CHECK(console.getCommand("nonexistent") == nullptr);
}

static void test_command_names() {
    std::printf("  test_command_names...\n");

    DebugConsole console;
    console.registerCommand("cmd_c", "help", [](const auto&) { return ""; });
    console.registerCommand("cmd_a", "help", [](const auto&) { return ""; });
    console.registerCommand("cmd_b", "help", [](const auto&) { return ""; });

    auto names = console.commandNames();
    CHECK(names.size() == 3);
    // Should be sorted
    CHECK(names[0] == "cmd_a");
    CHECK(names[1] == "cmd_b");
    CHECK(names[2] == "cmd_c");
}

// ============================================================================
// Command execution
// ============================================================================

static void test_execute_command() {
    std::printf("  test_execute_command...\n");

    DebugConsole console;
    console.registerCommand("echo", "Echoes args",
        [](const std::vector<std::string>& args) {
            std::string result;
            for (size_t i = 0; i < args.size(); ++i) {
                if (i > 0) result += " ";
                result += args[i];
            }
            return result;
        });

    CHECK(console.executeCommand("echo hello world"));
    auto output = console.getOutput();
    CHECK(!output.empty());

    // Find the output entry with "hello world"
    bool found = false;
    for (const auto& e : output) {
        if (e.text.find("hello world") != std::string::npos) {
            found = true;
            break;
        }
    }
    CHECK(found);
}

static void test_execute_unknown_command() {
    std::printf("  test_execute_unknown_command...\n");

    DebugConsole console;
    CHECK(!console.executeCommand("nonexistent_command"));

    auto output = console.getOutput();
    bool foundError = false;
    for (const auto& e : output) {
        if (e.type == ConsoleEntryType::Error &&
            e.text.find("Unknown command") != std::string::npos) {
            foundError = true;
            break;
        }
    }
    CHECK(foundError);
    CHECK(console.errorCount() == 1);
}

static void test_execute_empty_line() {
    std::printf("  test_execute_empty_line...\n");

    DebugConsole console;
    CHECK(!console.executeCommand(""));
    CHECK(!console.executeCommand("   "));
    CHECK(console.outputSize() == 0);
}

static void test_execute_command_args() {
    std::printf("  test_execute_command_args...\n");

    DebugConsole console;
    console.registerCommand("multiply", "Multiplies two numbers",
        [](const std::vector<std::string>& args) {
            if (args.size() < 2) return std::string("Usage: multiply <a> <b>");
            int a = std::stoi(args[0]);
            int b = std::stoi(args[1]);
            return std::to_string(a * b);
        });

    CHECK(console.executeCommandArgs("multiply", {"3", "4"}));
    CHECK(console.executeCommandArgs("multiply", {"5", "6"}));
    CHECK(console.executionCount() == 2);
}

static void test_parse_command_line() {
    std::printf("  test_parse_command_line...\n");

    auto [cmd, args] = DebugConsole::parseCommandLine("command arg1 arg2 arg3");
    CHECK(cmd == "command");
    CHECK(args.size() == 3);
    CHECK(args[0] == "arg1");
    CHECK(args[2] == "arg3");
}

static void test_parse_command_line_extra_spaces() {
    std::printf("  test_parse_command_line_extra_spaces...\n");

    auto [cmd, args] = DebugConsole::parseCommandLine(
        "  command  arg1   arg2  ");
    CHECK(cmd == "command");
    CHECK(args.size() == 2);
    CHECK(args[0] == "arg1");
    CHECK(args[1] == "arg2");
}

static void test_parse_command_line_no_args() {
    std::printf("  test_parse_command_line_no_args...\n");

    auto [cmd, args] = DebugConsole::parseCommandLine("command");
    CHECK(cmd == "command");
    CHECK(args.empty());
}

static void test_parse_command_line_empty() {
    std::printf("  test_parse_command_line_empty...\n");

    auto [cmd, args] = DebugConsole::parseCommandLine("");
    CHECK(cmd.empty());
    CHECK(args.empty());

    auto [cmd2, args2] = DebugConsole::parseCommandLine("   ");
    CHECK(cmd2.empty());
    CHECK(args2.empty());
}

// ============================================================================
// Input handling
// ============================================================================

static void test_process_input_printable() {
    std::printf("  test_process_input_printable...\n");

    DebugConsole console;
    console.open();

    console.processInput('h');
    console.processInput('i');
    CHECK(console.input() == "hi");
}

static void test_process_input_backspace() {
    std::printf("  test_process_input_backspace...\n");

    DebugConsole console;
    console.open();

    console.processInput('h');
    console.processInput('i');
    console.processInput('\b');
    CHECK(console.input() == "h");

    console.processInput('\b');
    console.processInput('\b');
    CHECK(console.input().empty());
}

static void test_process_input_enter() {
    std::printf("  test_process_input_enter...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("testcmd", "help", [](const auto&) { return "result"; });

    console.processInput('t');
    console.processInput('e');
    console.processInput('s');
    console.processInput('t');
    console.processInput('c');
    console.processInput('m');
    console.processInput('d');
    console.processInput('\r');

    CHECK(console.input().empty());  // cleared after enter
    CHECK(console.executionCount() == 1);
    CHECK(console.historySize() == 1);
}

static void test_process_input_not_open() {
    std::printf("  test_process_input_not_open...\n");

    DebugConsole console;
    // Console is closed — input should be ignored
    CHECK(!console.processInput('h'));
    CHECK(console.input().empty());
}

static void test_process_key_enter() {
    std::printf("  test_process_key_enter...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("k", "help", [](const auto&) { return "ok"; });

    console.processInput('k');
    CHECK(console.processKey(13));  // Enter
    CHECK(console.executionCount() == 1);
}

static void test_process_key_escape() {
    std::printf("  test_process_key_escape...\n");

    DebugConsole console;
    console.open();
    CHECK(console.isOpen());

    CHECK(console.processKey(27));  // Escape
    CHECK(!console.isOpen());
}

static void test_process_key_arrows() {
    std::printf("  test_process_key_arrows...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("cmd", "help", [](const auto&) { return ""; });

    // Type and execute
    console.setInput("cmd");
    console.processInput('\r');

    // Press Up — should recall "cmd"
    CHECK(console.processKey(259));  // Up
    CHECK(console.input() == "cmd");

    // Press Down — should go to new line
    CHECK(console.processKey(258));  // Down
    CHECK(console.input().empty());
}

// ============================================================================
// History
// ============================================================================

static void test_history_navigation() {
    std::printf("  test_history_navigation...\n");

    DebugConsole console;
    console.open();

    console.addHistory("first");
    console.addHistory("second");
    console.addHistory("third");
    CHECK(console.historySize() == 3);

    // Up to "third" (newest)
    std::string s = console.historyUp();
    CHECK(s == "third");

    // Up to "second"
    s = console.historyUp();
    CHECK(s == "second");

    // Up to "first"
    s = console.historyUp();
    CHECK(s == "first");

    // Can't go past oldest
    s = console.historyUp();
    CHECK(s == "first");

    // Down to "second"
    s = console.historyDown();
    CHECK(s == "second");

    // Down to "third"
    s = console.historyDown();
    CHECK(s == "third");

    // Down past newest — clears
    s = console.historyDown();
    CHECK(s.empty());
}

static void test_history_no_duplicates() {
    std::printf("  test_history_no_duplicates...\n");

    DebugConsole console;
    console.open();

    console.addHistory("same");
    console.addHistory("same");
    CHECK(console.historySize() == 1);
}

static void test_history_clear() {
    std::printf("  test_history_clear...\n");

    DebugConsole console;
    console.open();
    console.addHistory("a");
    console.addHistory("b");

    console.clearHistory();
    CHECK(console.historySize() == 0);
}

// ============================================================================
// Tab completion
// ============================================================================

static void test_complete_single_match() {
    std::printf("  test_complete_single_match...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("render", "help", [](const auto&) { return ""; });
    console.registerCommand("reload", "help", [](const auto&) { return ""; });

    console.setInput("ren");
    CHECK(console.completeCommand());
    CHECK(console.input() == "render ");
}

static void test_complete_multiple_matches() {
    std::printf("  test_complete_multiple_matches...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("render", "help", [](const auto&) { return ""; });
    console.registerCommand("reload", "help", [](const auto&) { return ""; });
    console.registerCommand("reset", "help", [](const auto&) { return ""; });

    console.setInput("re");
    CHECK(console.completeCommand());
    // Common prefix is "re" — no extension, should list matches
    CHECK(console.input() == "re");
}

static void test_complete_no_match() {
    std::printf("  test_complete_no_match...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("test", "help", [](const auto&) { return ""; });

    console.setInput("xyz");
    CHECK(!console.completeCommand());
}

static void test_complete_empty() {
    std::printf("  test_complete_empty...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("test", "help", [](const auto&) { return ""; });

    console.setInput("");
    CHECK(!console.completeCommand());
}

static void test_complete_after_space() {
    std::printf("  test_complete_after_space...\n");

    DebugConsole console;
    console.open();
    console.registerCommand("render", "help", [](const auto&) { return ""; });
    console.registerCommand("reload", "help", [](const auto&) { return ""; });

    console.setInput("  ren");
    CHECK(console.completeCommand());
    CHECK(console.input() == "  render ");
}

static void test_match_commands() {
    std::printf("  test_match_commands...\n");

    DebugConsole console;
    console.registerCommand("render", "help", [](const auto&) { return ""; });
    console.registerCommand("reload", "help", [](const auto&) { return ""; });
    console.registerCommand("physics", "help", [](const auto&) { return ""; });

    auto matches = console.matchCommands("re");
    CHECK(matches.size() == 2);
    CHECK(matches[0] == "reload");
    CHECK(matches[1] == "render");

    auto noMatches = console.matchCommands("xyz");
    CHECK(noMatches.empty());
}

// ============================================================================
// Output buffer
// ============================================================================

static void test_output_buffer() {
    std::printf("  test_output_buffer...\n");

    DebugConsole console;
    console.print("Line 1");
    console.print("Line 2");
    console.printSystem("System msg");
    console.printError("Error msg");

    auto output = console.getOutput();
    CHECK(output.size() == 4);
    CHECK(output[0].text == "Line 1");
    CHECK(output[0].type == ConsoleEntryType::Output);
    CHECK(output[2].text == "System msg");
    CHECK(output[2].type == ConsoleEntryType::Output);
    CHECK(output[3].text == "Error msg");
    CHECK(output[3].type == ConsoleEntryType::Error);
}

static void test_output_clear() {
    std::printf("  test_output_clear...\n");

    DebugConsole console;
    console.print("test");
    CHECK(console.outputSize() == 1);

    console.clearOutput();
    CHECK(console.outputSize() == 0);
}

static void test_output_range() {
    std::printf("  test_output_range...\n");

    DebugConsole console;
    for (int i = 0; i < 10; ++i) {
        console.print("Line " + std::to_string(i));
    }

    auto range = console.getOutputRange(2, 5);
    CHECK(range.size() == 3);
    CHECK(range[0].text == "Line 2");
    CHECK(range[2].text == "Line 4");
}

// ============================================================================
// Overlay state
// ============================================================================

static void test_open_close() {
    std::printf("  test_open_close...\n");

    DebugConsole console;
    CHECK(!console.isOpen());

    console.open();
    CHECK(console.isOpen());

    console.close();
    CHECK(!console.isOpen());
}

static void test_toggle() {
    std::printf("  test_toggle...\n");

    DebugConsole console;
    console.toggle();
    CHECK(console.isOpen());

    console.toggle();
    CHECK(!console.isOpen());
}

static void test_toggle_callback() {
    std::printf("  test_toggle_callback...\n");

    DebugConsole console;
    int toggles = 0;
    bool lastState = false;
    console.setOnToggle([&](bool open) {
        ++toggles;
        lastState = open;
    });

    console.toggle();
    CHECK(toggles == 1);
    CHECK(lastState == true);

    console.toggle();
    CHECK(toggles == 2);
    CHECK(lastState == false);
}

// ============================================================================
// Stats
// ============================================================================

static void test_execution_stats() {
    std::printf("  test_execution_stats...\n");

    DebugConsole console;
    console.registerCommand("ok", "help", [](const auto&) { return "ok"; });
    ConsoleCommand failCmd;
    failCmd.name = "fail";
    failCmd.help = "help";
    failCmd.callback = [](const auto&) {
        return std::make_pair(std::string("Failed!"), false);
    };
    console.registerCommand(failCmd);

    console.executeCommand("ok");
    console.executeCommand("fail");
    console.executeCommand("nonexistent");

    CHECK(console.executionCount() == 3);
    CHECK(console.errorCount() == 2);  // fail + nonexistent
}

static void test_command_executed_callback() {
    std::printf("  test_command_executed_callback...\n");

    DebugConsole console;
    int execs = 0;
    std::string lastCmd;
    bool lastSuccess = false;
    console.setOnCommandExecuted([&](const std::string& name, bool success) {
        ++execs;
        lastCmd = name;
        lastSuccess = success;
    });

    console.registerCommand("test", "help", [](const auto&) { return ""; });
    console.executeCommand("test");

    CHECK(execs == 1);
    CHECK(lastCmd == "test");
    CHECK(lastSuccess);
}

// ============================================================================
// Edge cases
// ============================================================================

static void test_full_workflow() {
    std::printf("  test_full_workflow...\n");

    DebugConsole console;
    console.registerCommand("fps", "Shows FPS",
        [](const auto&) { return "FPS: 60"; });
    console.registerCommand("clear", "Clears output",
        [](const auto&) { return ""; });

    console.open();

    // Type "fps" and execute
    for (char c : "fps") console.processInput(c);
    console.processInput('\r');

    // Check output
    auto output = console.getOutput();
    bool foundFps = false;
    for (const auto& e : output) {
        if (e.text.find("FPS: 60") != std::string::npos) {
            foundFps = true;
        }
    }
    CHECK(foundFps);

    // Type "cle" and tab-complete
    console.processInput('c');
    console.processInput('l');
    console.processInput('e');
    console.processInput('\t');
    CHECK(console.input() == "clear ");

    // Execute
    console.processInput('\r');
    CHECK(console.executionCount() == 2);
}

static void test_help_command() {
    std::printf("  test_help_command...\n");

    DebugConsole console;
    console.registerCommand("alpha", "help", [](const auto&) { return ""; });
    console.registerCommand("beta", "help", [](const auto&) { return ""; });

    // Manually implement a help command
    console.registerCommand("help", "Lists commands",
        [&console](const std::vector<std::string>&) {
            std::string result = "Commands: ";
            auto names = console.commandNames();
            for (size_t i = 0; i < names.size(); ++i) {
                if (i > 0) result += ", ";
                result += names[i];
            }
            return result;
        });

    console.executeCommand("help");
    auto output = console.getOutput();
    bool foundHelp = false;
    for (const auto& e : output) {
        if (e.text.find("alpha") != std::string::npos &&
            e.text.find("beta") != std::string::npos) {
            foundHelp = true;
            break;
        }
    }
    CHECK(foundHelp);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Debug Console System Tests (Step 31cc) ===\n\n");

    std::printf("-- Command Registration --\n");
    test_register_command();
    test_register_duplicate();
    test_register_empty_name();
    test_register_lambda();
    test_unregister_command();
    test_get_command();
    test_command_names();

    std::printf("\n-- Command Execution --\n");
    test_execute_command();
    test_execute_unknown_command();
    test_execute_empty_line();
    test_execute_command_args();
    test_parse_command_line();
    test_parse_command_line_extra_spaces();
    test_parse_command_line_no_args();
    test_parse_command_line_empty();

    std::printf("\n-- Input Handling --\n");
    test_process_input_printable();
    test_process_input_backspace();
    test_process_input_enter();
    test_process_input_not_open();
    test_process_key_enter();
    test_process_key_escape();
    test_process_key_arrows();

    std::printf("\n-- History --\n");
    test_history_navigation();
    test_history_no_duplicates();
    test_history_clear();

    std::printf("\n-- Tab Completion --\n");
    test_complete_single_match();
    test_complete_multiple_matches();
    test_complete_no_match();
    test_complete_empty();
    test_complete_after_space();
    test_match_commands();

    std::printf("\n-- Output Buffer --\n");
    test_output_buffer();
    test_output_clear();
    test_output_range();

    std::printf("\n-- Overlay State --\n");
    test_open_close();
    test_toggle();
    test_toggle_callback();

    std::printf("\n-- Stats --\n");
    test_execution_stats();
    test_command_executed_callback();

    std::printf("\n-- Edge Cases --\n");
    test_full_workflow();
    test_help_command();

    std::printf("\n=== Results: %d passed, %d failed ===\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
