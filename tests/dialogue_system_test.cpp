// ============================================================================
// FM Engine — Dialogue System Tests (Step 31m)
// ----------------------------------------------------------------------------
// Tests for DialogueVariable, DialogueCondition, DialogueNode,
// DialogueTree, DialogueSession, and DialogueManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/DialogueSystem.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s (%.4f) vs %s (%.4f)\n", __FILE__, __LINE__, #a, _a, #b, _b); } \
} while(0)

// ============================================================================
// DialogueVariable
// ============================================================================
static void test_variable_basic() {
    std::printf("-- DialogueVariable: Basic --\n");

    fm::DialogueVariable var;
    var.name = "health";
    var.setNumber(75.0f);

    CHECK(var.name == "health");
    CHECK(var.isNumber());
    CHECK(!var.isString());
    CHECK(!var.isBool());
    CHECK_NEAR(var.asNumber(), 75.0f, 0.001f);

    // Change to string.
    var.setString("alive");
    CHECK(var.isString());
    CHECK(!var.isNumber());
    CHECK(var.asString() == "alive");

    // Change to bool.
    var.setBool(true);
    CHECK(var.isBool());
    CHECK(!var.isString());
    CHECK(var.asBool());
    CHECK_NEAR(var.asNumber(), 1.0f, 0.001f);

    var.setBool(false);
    CHECK(!var.asBool());
    CHECK_NEAR(var.asNumber(), 0.0f, 0.001f);
}

// ============================================================================
// DialogueCondition: evaluate
// ============================================================================
static void test_condition_evaluate() {
    std::printf("-- DialogueCondition: Evaluate --\n");

    std::unordered_map<std::string, fm::DialogueVariable> vars;

    fm::DialogueVariable health;
    health.name = "health";
    health.setNumber(75.0f);
    vars["health"] = health;

    fm::DialogueVariable name;
    name.name = "name";
    name.setString("hero");
    vars["name"] = name;

    fm::DialogueVariable met;
    met.name = "met_king";
    met.setBool(true);
    vars["met_king"] = met;

    // Equal (numeric).
    auto c1 = fm::DialogueCondition::make("health",
        fm::DialogueCondition::Operator::Equal, 75.0f);
    CHECK(c1.evaluate(vars));

    // Not equal (numeric).
    auto c2 = fm::DialogueCondition::make("health",
        fm::DialogueCondition::Operator::NotEqual, 50.0f);
    CHECK(c2.evaluate(vars));

    // Less.
    auto c3 = fm::DialogueCondition::make("health",
        fm::DialogueCondition::Operator::Less, 100.0f);
    CHECK(c3.evaluate(vars));

    // Greater.
    auto c4 = fm::DialogueCondition::make("health",
        fm::DialogueCondition::Operator::Greater, 50.0f);
    CHECK(c4.evaluate(vars));

    // Less or equal.
    auto c5 = fm::DialogueCondition::make("health",
        fm::DialogueCondition::Operator::LessOrEqual, 75.0f);
    CHECK(c5.evaluate(vars));

    // Greater or equal.
    auto c6 = fm::DialogueCondition::make("health",
        fm::DialogueCondition::Operator::GreaterOrEqual, 75.0f);
    CHECK(c6.evaluate(vars));

    // Equal (string).
    auto c7 = fm::DialogueCondition::make("name",
        fm::DialogueCondition::Operator::Equal, 0.0f, "hero");
    CHECK(c7.evaluate(vars));

    // Not equal (string).
    auto c8 = fm::DialogueCondition::make("name",
        fm::DialogueCondition::Operator::NotEqual, 0.0f, "villain");
    CHECK(c8.evaluate(vars));

    // Boolean condition.
    auto c9 = fm::DialogueCondition::makeBool("met_king", true);
    CHECK(c9.evaluate(vars));

    auto c10 = fm::DialogueCondition::makeBool("met_king", false);
    CHECK(!c10.evaluate(vars));

    // Variable not set → fails.
    auto c11 = fm::DialogueCondition::make("unknown",
        fm::DialogueCondition::Operator::Equal, 5.0f);
    CHECK(!c11.evaluate(vars));

    // Always true.
    auto c12 = fm::DialogueCondition::make("", fm::DialogueCondition::Operator::True);
    CHECK(c12.evaluate(vars));

    // Always false.
    auto c13 = fm::DialogueCondition::make("", fm::DialogueCondition::Operator::False);
    CHECK(!c13.evaluate(vars));
}

// ============================================================================
// DialogueNode: resolveText
// ============================================================================
static void test_node_resolve_text() {
    std::printf("-- DialogueNode: Resolve Text --\n");

    fm::DialogueNode node;
    node.id = "test";
    node.speaker = "King";
    node.text = "Hello {name}, your health is {health}.";

    std::unordered_map<std::string, fm::DialogueVariable> vars;

    fm::DialogueVariable name;
    name.setString("hero");
    vars["name"] = name;

    fm::DialogueVariable health;
    health.setNumber(75.0f);
    vars["health"] = health;

    std::string resolved = node.resolveText(vars);
    CHECK(resolved == "Hello hero, your health is 75.");

    // Test with boolean variable.
    fm::DialogueVariable alive;
    alive.setBool(true);
    vars["alive"] = alive;

    node.text = "Status: {alive}";
    resolved = node.resolveText(vars);
    CHECK(resolved == "Status: true");

    // Test with no variables — text stays as-is.
    node.text = "No variables here.";
    std::unordered_map<std::string, fm::DialogueVariable> emptyVars;
    resolved = node.resolveText(emptyVars);
    CHECK(resolved == "No variables here.");
}

// ============================================================================
// DialogueNode: branch availability
// ============================================================================
static void test_node_branches() {
    std::printf("-- DialogueNode: Branch Availability --\n");

    fm::DialogueNode node;
    node.id = "choice";
    node.speaker = "King";
    node.text = "What do you do?";

    // Branch 1: always available.
    fm::DialogueNode::Branch b1;
    b1.label = "Yes";
    b1.targetId = "yes_node";
    node.branches.push_back(b1);

    // Branch 2: requires health > 50.
    fm::DialogueNode::Branch b2;
    b2.label = "Fight";
    b2.targetId = "fight_node";
    b2.conditions.push_back(
        fm::DialogueCondition::make("health",
            fm::DialogueCondition::Operator::Greater, 50.0f));
    node.branches.push_back(b2);

    // Branch 3: requires health < 50.
    fm::DialogueNode::Branch b3;
    b3.label = "Flee";
    b3.targetId = "flee_node";
    b3.conditions.push_back(
        fm::DialogueCondition::make("health",
            fm::DialogueCondition::Operator::Less, 50.0f));
    node.branches.push_back(b3);

    std::unordered_map<std::string, fm::DialogueVariable> vars;
    fm::DialogueVariable health;
    health.setNumber(75.0f);
    vars["health"] = health;

    // With health=75: "Yes" and "Fight" available, "Flee" not.
    auto available = node.getAvailableBranches(vars);
    CHECK(available.size() == 2);

    // Check labels.
    bool hasYes = false, hasFight = false, hasFlee = false;
    for (const auto* branch : available) {
        if (branch->label == "Yes") hasYes = true;
        if (branch->label == "Fight") hasFight = true;
        if (branch->label == "Flee") hasFlee = true;
    }
    CHECK(hasYes);
    CHECK(hasFight);
    CHECK(!hasFlee);

    // With health=25: "Yes" and "Flee" available, "Fight" not.
    health.setNumber(25.0f);
    vars["health"] = health;
    available = node.getAvailableBranches(vars);
    CHECK(available.size() == 2);
    hasYes = hasFight = hasFlee = false;
    for (const auto* branch : available) {
        if (branch->label == "Yes") hasYes = true;
        if (branch->label == "Fight") hasFight = true;
        if (branch->label == "Flee") hasFlee = true;
    }
    CHECK(hasYes);
    CHECK(!hasFight);
    CHECK(hasFlee);
}

// ============================================================================
// DialogueTree: basic
// ============================================================================
static void test_tree_basic() {
    std::printf("-- DialogueTree: Basic --\n");

    fm::DialogueTree tree;
    tree.name = "intro";

    auto id1 = tree.addNode("King", "Welcome, traveler.");
    auto id2 = tree.addNode("King", "How may I help you?");
    auto id3 = tree.addNode("King", "Farewell.");

    tree.addBranch(id1, "I need help.", id2);
    tree.addBranch(id1, "Goodbye.", id3);

    tree.setStartNode(id1);

    CHECK(tree.nodeCount() == 3);
    CHECK(!tree.empty());
    CHECK(tree.hasNode(id1));
    CHECK(tree.hasNode(id2));
    CHECK(tree.hasNode(id3));
    CHECK(!tree.hasNode("nonexistent"));

    // Get node.
    const auto* node = tree.getNode(id1);
    CHECK(node != nullptr);
    if (node) {
        CHECK(node->speaker == "King");
        CHECK(node->branches.size() == 2);
    }

    // Get mutable node.
    auto* mutNode = tree.getNode(id3);
    CHECK(mutNode != nullptr);
    if (mutNode) {
        mutNode->isEnd = true;
        CHECK(mutNode->isEnd);
    }
}

// ============================================================================
// DialogueTree: variables
// ============================================================================
static void test_tree_variables() {
    std::printf("-- DialogueTree: Variables --\n");

    fm::DialogueTree tree;
    tree.setVariable("health", 75.0f);
    tree.setVariable("name", std::string("hero"));
    tree.setVariable("met_king", true);

    CHECK(tree.initialVariables.size() == 3);
    CHECK_NEAR(tree.initialVariables["health"].asNumber(), 75.0f, 0.001f);
    CHECK(tree.initialVariables["name"].asString() == "hero");
    CHECK(tree.initialVariables["met_king"].asBool());
}

// ============================================================================
// DialogueSession: start and text
// ============================================================================
static void test_session_start() {
    std::printf("-- DialogueSession: Start --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("King", "Welcome, {name}.");
    tree.addNode("King", "How are you?");
    tree.setStartNode(id1);
    tree.setVariable("name", std::string("hero"));

    fm::DialogueSession session;
    session.start(tree);

    CHECK(session.active);
    CHECK(!session.completed);
    CHECK(session.tree == &tree);
    CHECK(session.currentNodeId == id1);

    // Text should be resolved.
    std::string text = session.getCurrentText();
    CHECK(text == "Welcome, hero.");

    // Speaker.
    CHECK(session.getCurrentSpeaker() == "King");
}

// ============================================================================
// DialogueSession: select branch
// ============================================================================
static void test_session_select_branch() {
    std::printf("-- DialogueSession: Select Branch --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("King", "What do you want?");
    auto id2 = tree.addNode("King", "I will help you.");
    auto id3 = tree.addNode("King", "Leave now.");
    id3 = tree.addNode("King", "Leave now.");

    tree.addBranch(id1, "Help", id2);
    tree.addBranch(id1, "Leave", id3);

    // Mark end nodes.
    tree.getNode(id2)->isEnd = true;
    tree.getNode(id3)->isEnd = true;

    tree.setStartNode(id1);

    fm::DialogueSession session;
    session.start(tree);

    // Two branches available.
    auto branches = session.getAvailableBranches();
    CHECK(branches.size() == 2);

    // Select branch 0 (Help).
    bool ok = session.selectBranch(0);
    CHECK(ok);
    CHECK(session.currentNodeId == id2);
    CHECK(session.completed);
    CHECK(!session.active);

    // Text should be from id2.
    CHECK(session.getCurrentText() == "I will help you.");
}

// ============================================================================
// DialogueSession: select by label
// ============================================================================
static void test_session_select_by_label() {
    std::printf("-- DialogueSession: Select By Label --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("NPC", "Choose:");
    auto id2 = tree.addNode("NPC", "Option A selected.");
    auto id3 = tree.addNode("NPC", "Option B selected.");

    tree.addBranch(id1, "Option A", id2);
    tree.addBranch(id1, "Option B", id3);
    tree.getNode(id2)->isEnd = true;
    tree.getNode(id3)->isEnd = true;
    tree.setStartNode(id1);

    fm::DialogueSession session;
    session.start(tree);

    // Select by label.
    bool ok = session.selectBranchByLabel("Option B");
    CHECK(ok);
    CHECK(session.currentNodeId == id3);
    CHECK(session.completed);

    // Invalid label.
    session.reset();
    session.start(tree);
    ok = session.selectBranchByLabel("Nonexistent");
    CHECK(!ok);
    CHECK(session.currentNodeId == id1);  // still at start
}

// ============================================================================
// DialogueSession: variables during session
// ============================================================================
static void test_session_variables() {
    std::printf("-- DialogueSession: Session Variables --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("King", "Health is {health}.");
    tree.setStartNode(id1);
    tree.setVariable("health", 50.0f);

    fm::DialogueSession session;
    session.start(tree);

    // Initial text.
    CHECK(session.getCurrentText() == "Health is 50.");

    // Change variable.
    session.setVariable("health", 100.0f);
    CHECK(session.getCurrentText() == "Health is 100.");

    // Get variable values.
    CHECK_NEAR(session.getNumber("health"), 100.0f, 0.001f);
    CHECK(session.hasVariable("health"));

    // Set string variable.
    session.setVariable("name", std::string("hero"));
    CHECK(session.getString("name") == "hero");

    // Set bool variable.
    session.setVariable("active", true);
    CHECK(session.getBool("active"));

    // Non-existent variable.
    CHECK_NEAR(session.getNumber("unknown"), 0.0f, 0.001f);
    CHECK(!session.hasVariable("unknown"));
}

// ============================================================================
// DialogueSession: callbacks
// ============================================================================
static void test_session_callbacks() {
    std::printf("-- DialogueSession: Callbacks --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("NPC", "Hello.");
    auto id2 = tree.addNode("NPC", "Bye.");
    tree.addBranch(id1, "Bye", id2);
    tree.getNode(id2)->isEnd = true;
    tree.setStartNode(id1);

    int startCount = 0;
    int endCount = 0;
    int textCount = 0;
    std::string lastText;
    std::string lastLabel;

    fm::DialogueSession session;
    session.onDialogueStart = [&]() { startCount++; };
    session.onDialogueEnd = [&]() { endCount++; };
    session.onTextChanged = [&](const std::string& s, const std::string& t) {
        textCount++;
        lastText = t;
    };
    session.onBranchSelected = [&](const std::string& label) {
        lastLabel = label;
    };

    session.start(tree);
    CHECK(startCount == 1);
    CHECK(textCount == 1);
    CHECK(lastText == "Hello.");

    session.selectBranch(0);
    CHECK(endCount == 1);
    CHECK(textCount == 2);
    CHECK(lastText == "Bye.");
    CHECK(lastLabel == "Bye");
}

// ============================================================================
// DialogueSession: end
// ============================================================================
static void test_session_end() {
    std::printf("-- DialogueSession: End --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("NPC", "Talking.");
    tree.setStartNode(id1);

    fm::DialogueSession session;
    session.start(tree);

    CHECK(session.active);
    session.end();
    CHECK(!session.active);
    CHECK(session.completed);

    // Node persists after end (for final text display).
    CHECK(session.getCurrentNode() != nullptr);
    CHECK(session.getCurrentText() == "Talking.");
}

// ============================================================================
// DialogueSession: reset
// ============================================================================
static void test_session_reset() {
    std::printf("-- DialogueSession: Reset --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("NPC", "Test.");
    tree.setStartNode(id1);

    fm::DialogueSession session;
    session.start(tree);
    CHECK(session.active);

    session.reset();
    CHECK(!session.active);
    CHECK(!session.completed);
    CHECK(session.tree == nullptr);
    CHECK(session.currentNodeId.empty());
    CHECK(session.variables.empty());
}

// ============================================================================
// DialogueManager: basic
// ============================================================================
static void test_manager_basic() {
    std::printf("-- DialogueManager: Basic --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("King", "Welcome.");
    auto id2 = tree.addNode("King", "Goodbye.");
    tree.addBranch(id1, "Leave", id2);
    tree.getNode(id2)->isEnd = true;
    tree.setStartNode(id1);

    fm::DialogueManager mgr;
    mgr.onTextChanged = [](const std::string& s, const std::string& t) {};

    mgr.startDialogue(tree);
    CHECK(mgr.isDialogueActive());
    CHECK(mgr.getCurrentSpeaker() == "King");
    CHECK(mgr.getCurrentText() == "Welcome.");

    // Get branch labels.
    auto labels = mgr.getBranchLabels();
    CHECK(labels.size() == 1);
    CHECK(labels[0] == "Leave");

    // Select branch.
    mgr.selectBranch(0);
    CHECK(!mgr.isDialogueActive());
    CHECK(mgr.getCurrentText() == "Goodbye.");
}

// ============================================================================
// DialogueManager: variable setting
// ============================================================================
static void test_manager_variables() {
    std::printf("-- DialogueManager: Variables --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("NPC", "Health: {health}");
    tree.setStartNode(id1);
    tree.setVariable("health", 0.0f);

    fm::DialogueManager mgr;
    mgr.startDialogue(tree);

    CHECK(mgr.getCurrentText() == "Health: 0");

    mgr.setVariable("health", 99.0f);
    CHECK(mgr.getCurrentText() == "Health: 99");

    mgr.setVariable("name", std::string("hero"));
    mgr.setVariable("active", true);
}

// ============================================================================
// DialogueManager: end and clear
// ============================================================================
static void test_manager_end_clear() {
    std::printf("-- DialogueManager: End & Clear --\n");

    fm::DialogueTree tree;
    auto id1 = tree.addNode("NPC", "Test.");
    tree.setStartNode(id1);

    fm::DialogueManager mgr;
    mgr.startDialogue(tree);
    CHECK(mgr.isDialogueActive());

    mgr.endDialogue();
    CHECK(!mgr.isDialogueActive());
    CHECK(mgr.currentSession == nullptr);

    mgr.clear();
    CHECK(mgr.sessions.empty());
    CHECK(mgr.currentSession == nullptr);
}

// ============================================================================
// Integration: branching quest dialogue
// ============================================================================
static void test_integration_quest() {
    std::printf("-- Integration: Quest Dialogue --\n");

    fm::DialogueTree tree;
    tree.name = "quest_intro";

    // Node 1: Quest offer.
    auto intro = tree.addNode("Elder", "The dragon threatens our village.");
    auto accept = tree.addNode("Elder", "Blessings on your quest.");
    auto decline = tree.addNode("Elder", "Then we must face our fate.");
    auto questDone = tree.addNode("Elder", "You have saved us!");

    tree.addBranch(intro, "I will slay the dragon.", accept);
    tree.addBranch(intro, "I cannot help.", decline);
    tree.getNode(decline)->isEnd = true;

    // Branch to quest done requires quest_completed = true.
    // The accept node is NOT an end node — it has a branch to questDone.
    tree.getNode(accept)->branches.clear();
    fm::DialogueNode::Branch b;
    b.label = "I have returned.";
    b.targetId = questDone;
    b.conditions.push_back(
        fm::DialogueCondition::make("quest_completed",
            fm::DialogueCondition::Operator::Equal, 1.0f));
    tree.getNode(accept)->branches.push_back(b);

    tree.getNode(questDone)->isEnd = true;
    tree.setStartNode(intro);
    tree.setVariable("quest_completed", 0.0f);

    fm::DialogueManager mgr;
    int endCount = 0;
    mgr.onDialogueEnd = [&]() { endCount++; };

    mgr.startDialogue(tree);
    CHECK(mgr.getCurrentText() == "The dragon threatens our village.");

    // Two branches available.
    auto labels = mgr.getBranchLabels();
    CHECK(labels.size() == 2);

    // Accept the quest.
    mgr.selectBranchByLabel("I will slay the dragon.");
    CHECK(mgr.getCurrentText() == "Blessings on your quest.");

    // Quest not completed yet — the "returned" branch is NOT available.
    labels = mgr.getBranchLabels();
    CHECK(labels.size() == 0);

    // No branches to select — dialogue is stuck at accept node.
    CHECK(mgr.isDialogueActive());

    // Start again, complete the quest, then return.
    mgr.clear();
    tree.setVariable("quest_completed", 1.0f);
    mgr.startDialogue(tree);
    mgr.selectBranchByLabel("I will slay the dragon.");
    labels = mgr.getBranchLabels();
    CHECK(labels.size() == 1);
    mgr.selectBranch(0);
    CHECK(mgr.getCurrentText() == "You have saved us!");
    CHECK(!mgr.isDialogueActive());
    CHECK(endCount == 1);
}

int main() {
    std::printf("=== Dialogue System Tests (Step 31m) ===\n\n");

    test_variable_basic();
    test_condition_evaluate();
    test_node_resolve_text();
    test_node_branches();
    test_tree_basic();
    test_tree_variables();
    test_session_start();
    test_session_select_branch();
    test_session_select_by_label();
    test_session_variables();
    test_session_callbacks();
    test_session_end();
    test_session_reset();
    test_manager_basic();
    test_manager_variables();
    test_manager_end_clear();
    test_integration_quest();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
