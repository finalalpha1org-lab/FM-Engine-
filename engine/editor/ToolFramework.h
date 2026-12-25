#pragma once
// FM Engine — Composable tool framework.
//
// Mirrors Esoterica's tool framework (BobbyAnguelov/Esoterica, MIT):
// "a tool framework allowing people to rapidly build their own tool/
// editors". Esoterica deliberately ships the boring boilerplate — this
// framework is the editor-side counterpart: tools register commands and
// panels, and a host (Studio) enumerates and drives them.
//
// FM Engine adaptation:
//   - A registry of named tools, each owning commands (named, described,
//     executable) and panels (named, titled). The host engine queries the
//     framework to build menus, command palettes and dock panels.

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fm {

struct ToolCommand {
    std::string name;
    std::string description;
    std::function<bool()> execute;
};

struct ToolPanel {
    std::string name;
    std::string title;
};

class ToolFramework {
public:
    // Registers a tool. Returns false on duplicate name.
    bool registerTool(const std::string& p_name) {
        if (tools_.find(p_name) != tools_.end()) {
            return false;
        }
        tools_[p_name] = Tool{};
        return true;
    }

    bool hasTool(const std::string& p_name) const {
        return tools_.find(p_name) != tools_.end();
    }

    // Adds a command to a tool. Returns false when the tool or command
    // name is unknown/duplicate.
    bool addCommand(const std::string& p_tool, const ToolCommand& p_command) {
        auto it = tools_.find(p_tool);
        if (it == tools_.end()) return false;
        for (const auto& cmd : it->second.commands) {
            if (cmd.name == p_command.name) return false;
        }
        it->second.commands.push_back(p_command);
        return true;
    }

    // Adds a panel to a tool. Returns false when the tool or panel name
    // is unknown/duplicate.
    bool addPanel(const std::string& p_tool, const std::string& p_name,
                  const std::string& p_title) {
        auto it = tools_.find(p_tool);
        if (it == tools_.end()) return false;
        for (const auto& panel : it->second.panels) {
            if (panel.name == p_name) return false;
        }
        it->second.panels.push_back(ToolPanel{p_name, p_title});
        return true;
    }

    // Executes a command. Returns false when the tool/command is unknown
    // or the command itself fails.
    bool executeCommand(const std::string& p_tool,
                        const std::string& p_commandName) {
        auto it = tools_.find(p_tool);
        if (it == tools_.end()) return false;
        for (const auto& cmd : it->second.commands) {
            if (cmd.name == p_commandName) {
                return cmd.execute();
            }
        }
        return false;
    }

    std::vector<std::string> tools() const {
        std::vector<std::string> names;
        for (const auto& [name, tool] : tools_) {
            names.push_back(name);
        }
        return names;
    }

    std::vector<ToolCommand> commands(const std::string& p_tool) const {
        auto it = tools_.find(p_tool);
        return it == tools_.end() ? std::vector<ToolCommand>{}
                                  : it->second.commands;
    }

    std::vector<ToolPanel> panels(const std::string& p_tool) const {
        auto it = tools_.find(p_tool);
        return it == tools_.end() ? std::vector<ToolPanel>{}
                                  : it->second.panels;
    }

private:
    struct Tool {
        std::vector<ToolCommand> commands;
        std::vector<ToolPanel> panels;
    };

    std::map<std::string, Tool> tools_;
};

} // namespace fm
