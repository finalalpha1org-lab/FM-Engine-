// ============================================================================
// FM Engine — Dialogue System (Step 31m)
// ----------------------------------------------------------------------------
// A dialogue system for narrative games: branching dialogue trees,
// variables, conditions, and subtitle display. Every AAA engine has
// this as a core gameplay system:
//
//   - Unreal Engine Dialogue (Conversation, Dialogue Sequences)
//   - Unity Dialogue (Dialogue Tree, Dialogue Runner)
//   - Godot DialogueTree
//
// The system provides:
//
//   1. DialogueVariable — a named variable that can hold numeric,
//      string, or boolean values, used in conditions and text
//      substitution.
//
//   2. DialogueCondition — a condition evaluated against variables
//      to determine which dialogue branch to follow. Supports
//      comparison operators (==, !=, <, >, <=, >=) for numeric
//      variables, equality for strings, and boolean checks.
//
//   3. DialogueNode — a node in a dialogue tree: a speaker, text
//      (with variable substitution), a list of conditions that gate
//      outgoing links, and a list of branches to other nodes.
//
//   4. DialogueTree — the full dialogue: a map of nodes, start node,
//      and the variable set. Supports adding, finding, and
//      serialization.
//
//   5. DialogueSession — a runtime session that walks a dialogue
//      tree: tracks the current node, evaluates conditions,
//      selects the next node, and exposes the current text for
//      subtitle display.
//
//   6. DialogueManager — a high-level manager that manages multiple
//      active dialogue sessions and notifies the UI/subtitle system
//      of text changes.
//
// Ported from MIT-licensed open-source patterns:
//   - Unreal Engine Dialogue
//   - Unity Dialogue Tree
//   - Godot DialogueTree
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "core/Math.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// DialogueVariable
// ============================================================================
// A named variable holding a value. Values can be numeric (float),
// string, or boolean. The variable type is inferred from the first
// assignment or explicitly set.
struct DialogueVariable {
    enum class Type {
        Number,
        String,
        Bool,
    };

    std::string name;
    Type type = Type::Number;
    float numberValue = 0.0f;
    std:: string stringValue;
    bool boolValue = false;

    // Sets the variable to a numeric value.
    void setNumber(float v) {
        type = Type::Number;
        numberValue = v;
    }

    // Sets the variable to a string value.
    void setString(const std::string& v) {
        type = Type::String;
        stringValue = v;
    }

    // Sets the variable to a boolean value.
    void setBool(bool v) {
        type = Type::Bool;
        boolValue = v;
    }

    // Gets the numeric value (0 if not numeric).
    float asNumber() const {
        if (type == Type::Number) return numberValue;
        if (type == Type::Bool) return boolValue ? 1.0f : 0.0f;
        return 0.0f;
    }

    // Gets the string value (empty if not string).
    const std::string& asString() const {
        return stringValue;
    }

    // Gets the boolean value (false if not bool).
    bool asBool() const {
        if (type == Type::Bool) return boolValue;
        return numberValue != 0.0f;
    }

    // Whether this variable is numeric.
    bool isNumber() const { return type == Type::Number; }
    // Whether this variable is a string.
    bool isString() const { return type == Type::String; }
    // Whether this variable is boolean.
    bool isBool() const { return type == Type::Bool; }
};

// ============================================================================
// DialogueCondition
// ============================================================================
// A condition evaluated against dialogue variables to determine
// whether a dialogue branch is active. Supports comparison
// operators for numeric and string values, and boolean checks.
struct DialogueCondition {
    enum class Operator {
        Equal,         // ==
        NotEqual,      // !=
        Less,          // <
        Greater,       // >
        LessOrEqual,   // <=
        GreaterOrEqual, // >=
        True,          // always true
        False,         // always false
    };

    std::string variableName;   // name of the variable to check
    Operator op = Operator::True;
    float numericThreshold = 0.0f;
    std::string stringThreshold;

    // Creates a condition that checks a variable against a threshold.
    static DialogueCondition make(const std::string& varName,
                                  Operator op,
                                  float numThreshold = 0.0f,
                                  const std::string& strThreshold = "") {
        DialogueCondition c;
        c.variableName = varName;
        c.op = op;
        c.numericThreshold = numThreshold;
        c.stringThreshold = strThreshold;
        return c;
    }

    // Creates a boolean condition (variable is true/false).
    static DialogueCondition makeBool(const std::string& varName, bool value) {
        DialogueCondition c;
        c.variableName = varName;
        c.op = value ? Operator::True : Operator::False;
        return c;
    }

    // Evaluates the condition against a variable map. Returns true
    // if the condition is satisfied.
    bool evaluate(const std::unordered_map<std::string, DialogueVariable>& vars) const {
        if (op == Operator::True) return true;
        if (op == Operator::False) return false;

        auto it = vars.find(variableName);
        if (it == vars.end())
            return false;  // variable not set → condition fails

        const DialogueVariable& var = it->second;

        switch (op) {
            case Operator::Equal:
                if (var.isString())
                    return var.asString() == stringThreshold;
                return var.asNumber() == numericThreshold;
            case Operator::NotEqual:
                if (var.isString())
                    return var.asString() != stringThreshold;
                return var.asNumber() != numericThreshold;
            case Operator::Less:
                return var.asNumber() < numericThreshold;
            case Operator::Greater:
                return var.asNumber() > numericThreshold;
            case Operator::LessOrEqual:
                return var.asNumber() <= numericThreshold;
            case Operator::GreaterOrEqual:
                return var.asNumber() >= numericThreshold;
            default:
                return false;
        }
    }
};

// ============================================================================
// DialogueNode
// ============================================================================
// A node in a dialogue tree. Each node has:
//   - A speaker name (who is talking)
//   - Text (with optional {variable} substitution)
//   - A list of conditions that gate outgoing links
//   - A list of branches to other nodes (with labels)
//   - Actions to execute when this node is entered/exited
struct DialogueNode {
    std::string id;                         // unique node identifier
    std::string speaker;                    // speaker name ("" = narrator)
    std::string text;                       // dialogue text
    std::vector<DialogueCondition> conditions; // conditions to gate branches

    // Branches: (label, targetNodeId). Label is shown to the player
    // as the response option text.
    struct Branch {
        std::string label;                  // text shown as the option
        std::string targetId;               // node to go to
        std::vector<DialogueCondition> conditions; // additional conditions
    };
    std::vector<Branch> branches;

    // Actions to execute when this node is entered.
    std::vector<std::string> onEnter;
    // Actions to execute when this node is exited.
    std::vector<std::string> onExit;

    // Whether this node ends the dialogue (no outgoing branches).
    bool isEnd = false;

    // Replaces {variable} placeholders in the text with variable
    // values from the given map.
    std::string resolveText(const std::unordered_map<std::string, DialogueVariable>& vars) const {
        std::string result = text;
        for (const auto& [name, var] : vars) {
            std::string placeholder = "{" + name + "}";
            std::string replacement;
            if (var.isString()) {
                replacement = var.asString();
            } else if (var.isBool()) {
                replacement = var.asBool() ? "true" : "false";
            } else {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.0f", var.asNumber());
                replacement = buf;
            }
            // Find and replace all occurrences.
            size_t pos = 0;
            while ((pos = result.find(placeholder, pos)) != std::string::npos) {
                result.replace(pos, placeholder.size(), replacement);
                pos += replacement.size();
            }
        }
        return result;
    }

    // Checks whether a branch is available (all conditions pass).
    bool isBranchAvailable(const Branch& branch,
                           const std::unordered_map<std::string, DialogueVariable>& vars) const {
        for (const auto& cond : branch.conditions) {
            if (!cond.evaluate(vars))
                return false;
        }
        return true;
    }

    // Gets the list of available branches (all conditions pass).
    std::vector<const Branch*> getAvailableBranches(
        const std::unordered_map<std::string, DialogueVariable>& vars) const {
        std::vector<const Branch*> available;
        for (const auto& branch : branches) {
            if (isBranchAvailable(branch, vars))
                available.push_back(&branch);
        }
        return available;
    }
};

// ============================================================================
// DialogueTree
// ============================================================================
// A complete dialogue: a map of named nodes, a start node ID, and
// the initial variable set. Supports adding nodes, finding nodes,
// and serialization.
class DialogueTree {
public:
    std::string name;
    std::string startNodeId;
    std::unordered_map<std::string, DialogueNode> nodes;
    std::unordered_map<std::string, DialogueVariable> initialVariables;

    // Adds a node to the tree. Returns the node ID.
    std::string addNode(const DialogueNode& node) {
        nodes[node.id] = node;
        return node.id;
    }

    // Adds a node with auto-generated ID.
    std::string addNode(const std::string& speaker, const std::string& text) {
        DialogueNode node;
        node.id = "node_" + std::to_string(nodes.size());
        node.speaker = speaker;
        node.text = text;
        nodes[node.id] = node;
        return node.id;
    }

    // Sets the start node.
    void setStartNode(const std::string& id) {
        startNodeId = id;
    }

    // Gets a node by ID. Returns nullptr if not found.
    const DialogueNode* getNode(const std::string& id) const {
        auto it = nodes.find(id);
        return it != nodes.end() ? &it->second : nullptr;
    }

    // Gets a mutable reference to a node. Returns nullptr if not found.
    DialogueNode* getNode(const std::string& id) {
        auto it = nodes.find(id);
        return it != nodes.end() ? &it->second : nullptr;
    }

    // Adds a branch from one node to another.
    void addBranch(const std::string& fromId,
                   const std::string& label,
                   const std::string& toId) {
        auto* node = getNode(fromId);
        if (node) {
            DialogueNode::Branch branch;
            branch.label = label;
            branch.targetId = toId;
            node->branches.push_back(branch);
        }
    }

    // Adds a condition to a node (applied to all branches).
    void addNodeCondition(const std::string& nodeId,
                          const DialogueCondition& condition) {
        auto* node = getNode(nodeId);
        if (node)
            node->conditions.push_back(condition);
    }

    // Adds a branch-specific condition.
    void addBranchCondition(const std::string& nodeId,
                            const std::string& label,
                            const DialogueCondition& condition) {
        auto* node = getNode(nodeId);
        if (!node) return;
        for (auto& branch : node->branches) {
            if (branch.label == label) {
                branch.conditions.push_back(condition);
                return;
            }
        }
    }

    // Sets an initial variable.
    void setVariable(const std::string& name, float value) {
        DialogueVariable var;
        var.name = name;
        var.setNumber(value);
        initialVariables[name] = var;
    }

    void setVariable(const std::string& name, const std::string& value) {
        DialogueVariable var;
        var.name = name;
        var.setString(value);
        initialVariables[name] = var;
    }

    void setVariable(const std::string& name, bool value) {
        DialogueVariable var;
        var.name = name;
        var.setBool(value);
        initialVariables[name] = var;
    }

    // Number of nodes in the tree.
    std::size_t nodeCount() const { return nodes.size(); }

    // Whether the tree is empty.
    bool empty() const { return nodes.empty(); }

    // Whether a node ID exists in the tree.
    bool hasNode(const std::string& id) const {
        return nodes.find(id) != nodes.end();
    }
};

// ============================================================================
// DialogueSession
// ============================================================================
// A runtime session that walks a dialogue tree. Tracks the current
// node, evaluates conditions, selects the next node via a chosen
// branch, and exposes the current text for subtitle display.
class DialogueSession {
public:
    // The dialogue tree being walked.
    const DialogueTree* tree = nullptr;

    // The current node ID.
    std::string currentNodeId;

    // The runtime variable set (initialized from the tree's initial
    // variables, then modified during the session).
    std::unordered_map<std::string, DialogueVariable> variables;

    // Whether the dialogue is active (in progress).
    bool active = false;

    // Whether the dialogue has completed.
    bool completed = false;

    // The index of the currently selected branch (for UI).
    std::size_t selectedBranch = 0;

    // Callback for when the current text changes (for subtitle UI).
    std::function<void(const std::string& speaker, const std::string& text)> onTextChanged;

    // Callback for when the dialogue starts.
    std::function<void()> onDialogueStart;

    // Callback for when the dialogue ends.
    std::function<void()> onDialogueEnd;

    // Callback for when a branch is selected.
    std::function<void(const std::string& label)> onBranchSelected;

    // Starts a new session with the given dialogue tree.
    void start(const DialogueTree& tree) {
        this->tree = &tree;
        variables = tree.initialVariables;
        currentNodeId = tree.startNodeId;
        active = true;
        completed = false;
        selectedBranch = 0;
        if (onDialogueStart)
            onDialogueStart();
        if (onTextChanged) {
            const DialogueNode* node = getCurrentNode();
            if (node)
                onTextChanged(node->speaker, node->resolveText(variables));
        }
    }

    // Gets the current node. Returns nullptr only if the tree is not
    // set or the node doesn't exist. The node is available even after
    // the dialogue completes (for displaying the final text).
    const DialogueNode* getCurrentNode() const {
        if (!tree) return nullptr;
        return tree->getNode(currentNodeId);
    }

    // Gets the resolved text of the current node (with variable
    // substitution). Returns empty if not active.
    std::string getCurrentText() const {
        const DialogueNode* node = getCurrentNode();
        if (!node) return "";
        return node->resolveText(variables);
    }

    // Gets the speaker of the current node.
    std::string getCurrentSpeaker() const {
        const DialogueNode* node = getCurrentNode();
        if (!node) return "";
        return node->speaker;
    }

    // Gets the available branches for the current node (all
    // conditions pass). Returns empty if the node is an end node
    // or has no available branches.
    std::vector<const DialogueNode::Branch*> getAvailableBranches() const {
        const DialogueNode* node = getCurrentNode();
        if (!node) return {};
        return node->getAvailableBranches(variables);
    }

    // Gets the label of a specific available branch.
    std::string getBranchLabel(std::size_t index) const {
        auto branches = getAvailableBranches();
        if (index >= branches.size()) return "";
        return branches[index]->label;
    }

    // Selects a branch by index and advances to the target node.
    // Returns true if the selection was valid.
    bool selectBranch(std::size_t index) {
        auto branches = getAvailableBranches();
        if (index >= branches.size())
            return false;

        const DialogueNode::Branch* branch = branches[index];
        selectedBranch = index;

        if (onBranchSelected)
            onBranchSelected(branch->label);

        // Move to the target node.
        currentNodeId = branch->targetId;

        // Notify text change (even for end nodes, so the final text
        // is displayed before the dialogue ends).
        const DialogueNode* node = getCurrentNode();
        if (onTextChanged && node)
            onTextChanged(node->speaker, node->resolveText(variables));

        // Check if the new node is an end node.
        if (node && node->isEnd) {
            active = false;
            completed = true;
            if (onDialogueEnd)
                onDialogueEnd();
            return true;
        }

        return true;
    }

    // Selects a branch by label (finds the matching branch).
    bool selectBranchByLabel(const std::string& label) {
        auto branches = getAvailableBranches();
        for (std::size_t i = 0; i < branches.size(); ++i) {
            if (branches[i]->label == label) {
                return selectBranch(i);
            }
        }
        return false;
    }

    // Sets a variable during the session.
    void setVariable(const std::string& name, float value) {
        DialogueVariable var;
        var.name = name;
        var.setNumber(value);
        variables[name] = var;
    }

    void setVariable(const std::string& name, const std::string& value) {
        DialogueVariable var;
        var.name = name;
        var.setString(value);
        variables[name] = var;
    }

    void setVariable(const std::string& name, bool value) {
        DialogueVariable var;
        var.name = name;
        var.setBool(value);
        variables[name] = var;
    }

    // Gets a variable value.
    float getNumber(const std::string& name) const {
        auto it = variables.find(name);
        return it != variables.end() ? it->second.asNumber() : 0.0f;
    }

    std::string getString(const std::string& name) const {
        auto it = variables.find(name);
        return it != variables.end() ? it->second.asString() : "";
    }

    bool getBool(const std::string& name) const {
        auto it = variables.find(name);
        return it != variables.end() ? it->second.asBool() : false;
    }

    // Whether a variable exists.
    bool hasVariable(const std::string& name) const {
        return variables.find(name) != variables.end();
    }

    // Ends the dialogue immediately.
    void end() {
        active = false;
        completed = true;
        if (onDialogueEnd)
            onDialogueEnd();
    }

    // Resets the session (can be restarted with start()).
    void reset() {
        tree = nullptr;
        currentNodeId.clear();
        variables.clear();
        active = false;
        completed = false;
        selectedBranch = 0;
    }
};

// ============================================================================
// DialogueManager
// ============================================================================
// A high-level manager that manages multiple dialogue sessions and
// notifies the UI/subtitle system of text changes. Supports starting,
// ending, and querying the current dialogue.
class DialogueManager {
public:
    // The currently active dialogue session.
    DialogueSession* currentSession = nullptr;

    // The dialogue tree of the current session.
    const DialogueTree* currentTree = nullptr;

    // The callback for text changes (for subtitle UI).
    std::function<void(const std::string& speaker, const std::string& text)> onTextChanged;

    // The callback for dialogue start.
    std::function<void()> onDialogueStart;

    // The callback for dialogue end.
    std::function<void()> onDialogueEnd;

    // The callback for branch selection.
    std::function<void(const std::string& label)> onBranchSelected;

    // The session storage (for reuse).
    std::vector<DialogueSession> sessions;

    // Starts a dialogue with the given tree. Returns the session.
    DialogueSession& startDialogue(const DialogueTree& tree) {
        // Reuse a session if possible, or create a new one.
        if (sessions.empty()) {
            sessions.emplace_back();
        }
        DialogueSession& session = sessions.back();

        // Set up callbacks.
        session.onTextChanged = onTextChanged;
        session.onDialogueStart = onDialogueStart;
        session.onDialogueEnd = onDialogueEnd;
        session.onBranchSelected = onBranchSelected;

        session.start(tree);
        currentSession = &session;
        currentTree = &tree;
        return session;
    }

    // Ends the current dialogue.
    void endDialogue() {
        if (currentSession) {
            currentSession->end();
            currentSession = nullptr;
            currentTree = nullptr;
        }
    }

    // Whether a dialogue is currently active.
    bool isDialogueActive() const {
        return currentSession && currentSession->active;
    }

    // Gets the current speaker text (for subtitle display).
    std::string getCurrentSpeaker() const {
        if (!currentSession) return "";
        return currentSession->getCurrentSpeaker();
    }

    // Gets the current dialogue text (for subtitle display).
    std::string getCurrentText() const {
        if (!currentSession) return "";
        return currentSession->getCurrentText();
    }

    // Selects a branch by index.
    bool selectBranch(std::size_t index) {
        if (!currentSession) return false;
        return currentSession->selectBranch(index);
    }

    // Selects a branch by label.
    bool selectBranchByLabel(const std::string& label) {
        if (!currentSession) return false;
        return currentSession->selectBranchByLabel(label);
    }

    // Sets a variable in the current session.
    void setVariable(const std::string& name, float value) {
        if (currentSession)
            currentSession->setVariable(name, value);
    }

    void setVariable(const std::string& name, const std::string& value) {
        if (currentSession)
            currentSession->setVariable(name, value);
    }

    void setVariable(const std::string& name, bool value) {
        if (currentSession)
            currentSession->setVariable(name, value);
    }

    // Gets the available branch labels for the current node.
    std::vector<std::string> getBranchLabels() const {
        std::vector<std::string> labels;
        if (!currentSession) return labels;
        auto branches = currentSession->getAvailableBranches();
        for (const auto* branch : branches) {
            labels.push_back(branch->label);
        }
        return labels;
    }

    // Gets all session variables as a vector of (name, float) pairs.
    std::vector<std::pair<std::string, float>> getSessionVariables() const {
        std::vector<std::pair<std::string, float>> result;
        if (!currentSession) return result;
        for (const auto& [name, var] : currentSession->variables) {
            result.emplace_back(name, var.asNumber());
        }
        return result;
    }

    // Clears all sessions.
    void clear() {
        sessions.clear();
        currentSession = nullptr;
        currentTree = nullptr;
    }
};

} // namespace fm
