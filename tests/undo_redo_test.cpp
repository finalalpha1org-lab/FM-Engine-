// ============================================================================
// FM Engine — Undo/Redo System Tests (Step 31y)
// ----------------------------------------------------------------------------
// Tests for UndoAction, PropertyChangeAction, UndoRedoStack,
// UndoRedoSystem, and UndoScope.
//
// License: MIT / FM Engine.
// ============================================================================
#include "core/UndoRedoSystem.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

using fm::UndoAction;
using fm::PropertyChangeAction;
using fm::UndoRedoStack;
using fm::UndoRedoSystem;
using fm::UndoScope;

// ============================================================================
// Test fixture: a simple mutable value that actions can modify
// ============================================================================
struct IntValue {
    int value = 0;
};

static int g_onChangeCount = 0;

// ============================================================================
// UndoAction — abstract base
// ============================================================================

// Concrete test action that modifies an IntValue.
class TestAction : public UndoAction {
public:
    TestAction(std::string label, int oldVal, int newVal, IntValue* target)
        : UndoAction(std::move(label)), oldVal_(oldVal), newVal_(newVal), target_(target) {}

    void undo() override {
        target_->value = oldVal_;
    }

    void redo() override {
        target_->value = newVal_;
    }

    int oldValue() const { return oldVal_; }
    int newValue() const { return newVal_; }

private:
    int oldVal_;
    int newVal_;
    IntValue* target_;
};

static void test_undo_action_basic() {
    std::printf("  test_undo_action_basic...\n");

    IntValue v{10};
    TestAction action("Set Value", 10, 20, &v);

    CHECK(action.label() == "Set Value");
    CHECK(action.isValid());

    // redo applies the new value
    action.redo();
    CHECK(v.value == 20);

    // undo reverts to the old value
    action.undo();
    CHECK(v.value == 10);

    // redo again
    action.redo();
    CHECK(v.value == 20);

    action.setValid(false);
    CHECK(!action.isValid());
}

// ============================================================================
// PropertyChangeAction
// ============================================================================

static void test_property_change_action() {
    std::printf("  test_property_change_action...\n");

    IntValue v{5};
    int before = v.value;

    auto action = std::make_shared<PropertyChangeAction>(
        "Set Int",
        std::to_string(before),
        std::to_string(42),
        [&v, before]() { v.value = before; },
        [&v]() { v.value = 42; },
        "int_prop"
    );

    action->redo();
    CHECK(v.value == 42);

    action->undo();
    CHECK(v.value == 5);

    action->redo();
    CHECK(v.value == 42);

    CHECK(action->beforeValue() == "5");
    CHECK(action->afterValue() == "42");
}

static void test_property_change_action_merge() {
    std::printf("  test_property_change_action_merge...\n");

    IntValue v{5};

    // First action: 5 -> 10
    auto action1 = std::make_shared<PropertyChangeAction>(
        "Set Int", "5", "10",
        [&v]() { v.value = 5; },
        [&v]() { v.value = 10; },
        "int_prop"
    );

    CHECK(action1->isMergeable());
    CHECK(action1->coalesceKey() == "int_prop");

    // Second action: 10 -> 20 (same property name, should merge)
    auto action2 = std::make_shared<PropertyChangeAction>(
        "Set Int", "10", "20",
        [&v]() { v.value = 10; },
        [&v]() { v.value = 20; },
        "int_prop"
    );

    // Merge should succeed
    CHECK(action1->mergeWith(action2.get()));

    // After merge: before stays "5", after becomes "20"
    CHECK(action1->beforeValue() == "5");
    CHECK(action1->afterValue() == "20");

    // Undo should go back to 5 (original before value)
    action1->undo();
    CHECK(v.value == 5);

    // Redo should go to 20 (latest after value)
    action1->redo();
    CHECK(v.value == 20);
}

static void test_property_change_action_no_merge() {
    std::printf("  test_property_change_action_no_merge...\n");

    auto action1 = std::make_shared<PropertyChangeAction>(
        "Set Int", "5", "10",
        [](){}, [](){},
        "prop_a"
    );

    auto action2 = std::make_shared<PropertyChangeAction>(
        "Set Int", "10", "20",
        [](){}, [](){},
        "prop_b"  // different property name
    );

    // Different coalesce key — should NOT merge
    CHECK(!action1->mergeWith(action2.get()));
}

static void test_property_change_action_no_property_no_merge() {
    std::printf("  test_property_change_action_no_property_no_merge...\n");

    auto action1 = std::make_shared<PropertyChangeAction>(
        "Set Int", "5", "10",
        [](){}, [](){}
        // no property name
    );

    CHECK(!action1->isMergeable());
    CHECK(action1->coalesceKey().empty());
}

// ============================================================================
// UndoRedoStack
// ============================================================================

static void test_stack_basic_push_undo_redo() {
    std::printf("  test_stack_basic_push_undo_redo...\n");

    UndoRedoStack stack("Test", 50);
    IntValue v{0};

    CHECK(!stack.canUndo());
    CHECK(!stack.canRedo());

    auto a1 = std::make_shared<TestAction>("Set 1", 0, 10, &v);
    auto a2 = std::make_shared<TestAction>("Set 2", 10, 20, &v);
    auto a3 = std::make_shared<TestAction>("Set 3", 20, 30, &v);

    CHECK(stack.push(a1));
    CHECK(v.value == 10);       // redo called on push
    CHECK(stack.canUndo());
    CHECK(!stack.canRedo());

    CHECK(stack.push(a2));
    CHECK(v.value == 20);

    CHECK(stack.push(a3));
    CHECK(v.value == 30);

    CHECK(stack.undoCount() == 3);
    CHECK(stack.redoCount() == 0);

    // Undo three times
    CHECK(stack.undo());
    CHECK(v.value == 20);
    CHECK(stack.undo());
    CHECK(v.value == 10);
    CHECK(stack.undo());
    CHECK(v.value == 0);
    CHECK(!stack.canUndo());
    CHECK(stack.redoCount() == 3);

    // Redo three times
    CHECK(stack.redo());
    CHECK(v.value == 10);
    CHECK(stack.redo());
    CHECK(v.value == 20);
    CHECK(stack.redo());
    CHECK(v.value == 30);
    CHECK(!stack.canRedo());
}

static void test_stack_push_clears_redo() {
    std::printf("  test_stack_push_clears_redo...\n");

    UndoRedoStack stack;
    IntValue v{0};

    stack.push(std::make_shared<TestAction>("A", 0, 10, &v));
    stack.push(std::make_shared<TestAction>("B", 10, 20, &v));

    stack.undo();
    CHECK(v.value == 10);
    CHECK(stack.canRedo());

    // New push should clear redo stack
    stack.push(std::make_shared<TestAction>("C", 10, 30, &v));
    CHECK(v.value == 30);
    CHECK(!stack.canRedo());
}

static void test_stack_undo_at_empty() {
    std::printf("  test_stack_undo_at_empty...\n");

    UndoRedoStack stack;
    CHECK(!stack.undo());
    CHECK(!stack.redo());
}

static void test_stack_undo_label() {
    std::printf("  test_stack_undo_label...\n");

    UndoRedoStack stack;
    IntValue v{0};

    CHECK(stack.undoLabel().empty());
    CHECK(stack.redoLabel().empty());

    stack.push(std::make_shared<TestAction>("First Action", 0, 10, &v));
    CHECK(stack.undoLabel() == "First Action");
    CHECK(stack.redoLabel().empty());

    stack.undo();
    CHECK(stack.undoLabel().empty());
    CHECK(stack.redoLabel() == "First Action");
}

static void test_stack_max_depth() {
    std::printf("  test_stack_max_depth...\n");

    UndoRedoStack stack("Limited", 3);
    IntValue v{0};

    // Push 5 actions, depth limit is 3
    for (int i = 1; i <= 5; ++i) {
        stack.push(std::make_shared<TestAction>(
            "Set " + std::to_string(i), (i - 1) * 10, i * 10, &v));
    }

    CHECK(stack.undoCount() == 3);

    // Undo should give us the last 3 states
    stack.undo();
    CHECK(v.value == 40);  // 4th push
    stack.undo();
    CHECK(v.value == 30);  // 3rd push
    stack.undo();
    CHECK(v.value == 20);  // 2nd push
    CHECK(!stack.canUndo());

    // Set max depth dynamically
    stack.setMaxDepth(5);
    CHECK(stack.maxDepth() == 5);
}

static void test_stack_merge() {
    std::printf("  test_stack_merge...\n");

    UndoRedoStack stack;
    IntValue v{0};

    // Push a mergeable PropertyChangeAction
    auto a1 = std::make_shared<PropertyChangeAction>(
        "Set Int", "0", "10",
        [&v]() { v.value = 0; },
        [&v]() { v.value = 10; },
        "prop"
    );
    stack.push(a1);
    CHECK(v.value == 10);
    CHECK(stack.undoCount() == 1);

    // Push another with same property — should merge
    auto a2 = std::make_shared<PropertyChangeAction>(
        "Set Int", "10", "20",
        [&v]() { v.value = 10; },
        [&v]() { v.value = 20; },
        "prop"
    );
    stack.push(a2);
    CHECK(v.value == 20);
    CHECK(stack.undoCount() == 1);  // merged, not a new entry

    // Undo should go back to 0
    stack.undo();
    CHECK(v.value == 0);

    // Redo should go to 20
    stack.redo();
    CHECK(v.value == 20);

    // Push non-mergeable action — new entry
    stack.push(std::make_shared<TestAction>("Other", 20, 30, &v));
    CHECK(v.value == 30);
    CHECK(stack.undoCount() == 2);
}

static void test_stack_transaction() {
    std::printf("  test_stack_transaction...\n");

    UndoRedoStack stack;
    IntValue v{0};

    // Begin transaction
    stack.beginTransaction("Batch Edit");

    // Push multiple actions during transaction
    stack.push(std::make_shared<TestAction>("Step 1", 0, 10, &v));
    stack.push(std::make_shared<TestAction>("Step 2", 10, 20, &v));
    stack.push(std::make_shared<TestAction>("Step 3", 20, 30, &v));

    // During transaction, no actions are on the stack yet
    CHECK(stack.undoCount() == 0);
    CHECK(v.value == 0);  // redo NOT called during transaction

    // End transaction — composite action pushed
    CHECK(stack.endTransaction());
    CHECK(v.value == 30);  // composite redo called all steps
    CHECK(stack.undoCount() == 1);  // single composite entry
    CHECK(stack.undoLabel() == "Batch Edit");

    // Undo the entire batch
    CHECK(stack.undo());
    CHECK(v.value == 0);  // all steps undone

    // Redo the entire batch
    CHECK(stack.redo());
    CHECK(v.value == 30);
}

static void test_stack_transaction_empty() {
    std::printf("  test_stack_transaction_empty...\n");

    UndoRedoStack stack;
    stack.beginTransaction("Empty Batch");
    // No actions pushed
    CHECK(!stack.endTransaction());  // no composite
    CHECK(stack.undoCount() == 0);
}

static void test_stack_transaction_not_reentrant() {
    std::printf("  test_stack_transaction_not_reentrant...\n");

    UndoRedoStack stack;
    IntValue v{0};

    stack.beginTransaction("First");
    stack.push(std::make_shared<TestAction>("A", 0, 10, &v));

    // Starting a second transaction should be ignored
    stack.beginTransaction("Second");
    stack.push(std::make_shared<TestAction>("B", 10, 20, &v));

    // End the first transaction
    CHECK(stack.endTransaction());
    CHECK(stack.undoCount() == 1);
    CHECK(stack.undoLabel() == "First");

    // B was also recorded in the first transaction
    stack.undo();
    CHECK(v.value == 0);
}

static void test_stack_clear() {
    std::printf("  test_stack_clear...\n");

    UndoRedoStack stack;
    IntValue v{0};

    stack.push(std::make_shared<TestAction>("A", 0, 10, &v));
    stack.push(std::make_shared<TestAction>("B", 10, 20, &v));
    stack.undo();

    CHECK(stack.undoCount() == 1);
    CHECK(stack.redoCount() == 1);

    stack.clear();
    CHECK(stack.undoCount() == 0);
    CHECK(stack.redoCount() == 0);
    CHECK(!stack.canUndo());
    CHECK(!stack.canRedo());
}

static void test_stack_on_change() {
    std::printf("  test_stack_on_change...\n");

    UndoRedoStack stack;
    g_onChangeCount = 0;

    stack.setOnChange([&]() { ++g_onChangeCount; });

    CHECK(g_onChangeCount == 0);

    stack.push(std::make_shared<PropertyChangeAction>(
        "X", "1", "2", [](){}, [](){}));
    CHECK(g_onChangeCount == 1);

    stack.undo();
    CHECK(g_onChangeCount == 2);

    stack.redo();
    CHECK(g_onChangeCount == 3);

    stack.clear();
    CHECK(g_onChangeCount == 4);

    // Merge should also trigger change
    stack.push(std::make_shared<PropertyChangeAction>(
        "Y", "1", "2", [](){}, [](){}, "key"));
    int count = g_onChangeCount;
    stack.push(std::make_shared<PropertyChangeAction>(
        "Y", "2", "3", [](){}, [](){}, "key"));
    CHECK(g_onChangeCount == count + 1);  // merge triggers one change
}

static void test_stack_undo_labels_snapshot() {
    std::printf("  test_stack_undo_labels_snapshot...\n");

    UndoRedoStack stack;
    IntValue v{0};

    stack.push(std::make_shared<TestAction>("A", 0, 10, &v));
    stack.push(std::make_shared<TestAction>("B", 10, 20, &v));
    stack.push(std::make_shared<TestAction>("C", 20, 30, &v));

    auto labels = stack.undoLabels();
    CHECK(labels.size() == 3);
    CHECK(labels[0] == "A");
    CHECK(labels[1] == "B");
    CHECK(labels[2] == "C");

    stack.undo();
    auto redoLabels = stack.redoLabels();
    CHECK(redoLabels.size() == 1);
    CHECK(redoLabels[0] == "C");
}

static void test_stack_invalid_action() {
    std::printf("  test_stack_invalid_action...\n");

    UndoRedoStack stack;
    auto action = std::make_shared<TestAction>("Bad", 0, 10, nullptr);
    action->setValid(false);

    CHECK(!stack.push(action));
    CHECK(!stack.canUndo());
}

static void test_stack_null_action() {
    std::printf("  test_stack_null_action...\n");

    UndoRedoStack stack;
    CHECK(!stack.push(nullptr));
    CHECK(!stack.canUndo());
}

// ============================================================================
// UndoRedoSystem — global manager
// ============================================================================

static void test_system_singleton() {
    std::printf("  test_system_singleton...\n");

    auto& sys1 = UndoRedoSystem::instance();
    auto& sys2 = UndoRedoSystem::instance();
    CHECK(&sys1 == &sys2);
}

static void test_system_named_stacks() {
    std::printf("  test_system_named_stacks...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    // Get named stacks
    auto& stackA = sys.getStack("Scene");
    auto& stackB = sys.getStack("Materials");

    CHECK(&stackA != &stackB);

    // Stack names
    auto names = sys.stackNames();
    bool hasScene = false, hasMaterials = false;
    for (const auto& n : names) {
        if (n == "Scene") hasScene = true;
        if (n == "Materials") hasMaterials = true;
    }
    CHECK(hasScene);
    CHECK(hasMaterials);

    // Stack count
    CHECK(sys.stackCount() >= 2);

    sys.clearAll();
}

static void test_system_push_undo_redo() {
    std::printf("  test_system_push_undo_redo...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};

    // Push to "Scene" stack
    CHECK(sys.push("Scene", std::make_shared<TestAction>("S1", 0, 10, &v)));
    CHECK(v.value == 10);
    CHECK(sys.canUndo("Scene"));
    CHECK(!sys.canRedo("Scene"));

    CHECK(sys.push("Scene", std::make_shared<TestAction>("S2", 10, 20, &v)));
    CHECK(v.value == 20);

    // Undo
    CHECK(sys.undo("Scene"));
    CHECK(v.value == 10);
    CHECK(sys.canRedo("Scene"));

    // Redo
    CHECK(sys.redo("Scene"));
    CHECK(v.value == 20);

    // Push to different stack — independent
    CHECK(sys.push("Materials", std::make_shared<TestAction>("M1", 0, 5, &v)));
    CHECK(v.value == 5);

    // Scene stack should still have 2 actions
    CHECK(sys.canUndo("Scene"));

    sys.clearAll();
}

static void test_system_undo_unknown_stack() {
    std::printf("  test_system_undo_unknown_stack...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    // Undo on a stack that doesn't exist — tryGetStack returns null
    CHECK(!sys.undo("NonExistent"));
    CHECK(!sys.redo("NonExistent"));
    CHECK(!sys.canUndo("NonExistent"));
    CHECK(!sys.canRedo("NonExistent"));

    sys.clearAll();
}

static void test_system_global_stack() {
    std::printf("  test_system_global_stack...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};

    CHECK(sys.pushGlobal(std::make_shared<TestAction>("G1", 0, 100, &v)));
    CHECK(v.value == 100);
    CHECK(sys.canUndoGlobal());
    CHECK(!sys.canRedoGlobal());

    CHECK(sys.undoGlobal());
    CHECK(v.value == 0);
    CHECK(sys.canRedoGlobal());

    CHECK(sys.redoGlobal());
    CHECK(v.value == 100);

    sys.clearAll();
}

static void test_system_clear_stack() {
    std::printf("  test_system_clear_stack...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};
    sys.push("Scene", std::make_shared<TestAction>("S1", 0, 10, &v));
    CHECK(sys.canUndo("Scene"));

    sys.clearStack("Scene");
    CHECK(!sys.canUndo("Scene"));

    sys.clearAll();
}

static void test_system_clear_all() {
    std::printf("  test_system_clear_all...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};
    sys.push("Scene", std::make_shared<TestAction>("S1", 0, 10, &v));
    sys.push("Materials", std::make_shared<TestAction>("M1", 0, 20, &v));
    sys.pushGlobal(std::make_shared<TestAction>("G1", 0, 30, &v));

    CHECK(sys.canUndo("Scene"));
    CHECK(sys.canUndo("Materials"));
    CHECK(sys.canUndoGlobal());

    sys.clearAll();
    CHECK(!sys.canUndo("Scene"));
    CHECK(!sys.canUndo("Materials"));
    CHECK(!sys.canUndoGlobal());
}

static void test_system_try_get_stack() {
    std::printf("  test_system_try_get_stack...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    // Before creation — null
    CHECK(sys.tryGetStack("NonExistent") == nullptr);

    // Create it
    sys.getStack("TestStack");
    auto* stack = sys.tryGetStack("TestStack");
    CHECK(stack != nullptr);
    CHECK(stack->name() == "TestStack");

    sys.clearAll();
}

static void test_system_transactions() {
    std::printf("  test_system_transactions...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};

    sys.beginTransaction("Scene", "Batch Edit");
    sys.push("Scene", std::make_shared<TestAction>("S1", 0, 10, &v));
    sys.push("Scene", std::make_shared<TestAction>("S2", 10, 20, &v));
    CHECK(!sys.canUndo("Scene"));  // no action pushed yet

    CHECK(sys.endTransaction("Scene"));
    CHECK(v.value == 20);
    CHECK(sys.canUndo("Scene"));
    CHECK(sys.undoLabelOf("Scene") == "Batch Edit");

    sys.undo("Scene");
    CHECK(v.value == 0);

    sys.clearAll();
}

static void test_system_scope() {
    std::printf("  test_system_scope...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};

    // RAII scope — transaction auto-commits on destruction
    {
        UndoScope scope(sys, "Scene", "Scoped Batch");
        CHECK(scope.isActive());
        sys.push("Scene", std::make_shared<TestAction>("S1", 0, 10, &v));
        sys.push("Scene", std::make_shared<TestAction>("S2", 10, 20, &v));
        CHECK(!sys.canUndo("Scene"));  // still in transaction
    }

    // After scope destruction, transaction committed
    CHECK(sys.canUndo("Scene"));
    CHECK(sys.undoLabelOf("Scene") == "Scoped Batch");
    CHECK(v.value == 20);

    sys.undo("Scene");
    CHECK(v.value == 0);

    sys.clearAll();
}

static void test_system_scope_move() {
    std::printf("  test_system_scope_move...\n");

    auto& sys = UndoRedoSystem::instance();
    sys.clearAll();

    IntValue v{0};

    // Move constructor
    {
        UndoScope scope1(sys, "Scene", "Move Test");
        sys.push("Scene", std::make_shared<TestAction>("S1", 0, 10, &v));
        UndoScope scope2(std::move(scope1));
        CHECK(!scope1.isActive());
        CHECK(scope2.isActive());
    }
    CHECK(sys.canUndo("Scene"));
    CHECK(v.value == 10);

    sys.clearAll();
}

// ============================================================================
// Edge cases
// ============================================================================

static void test_undo_redo_cycle() {
    std::printf("  test_undo_redo_cycle...\n");

    UndoRedoStack stack;
    IntValue v{0};

    // Push, undo, redo, undo, redo — multiple cycles
    for (int cycle = 0; cycle < 3; ++cycle) {
        stack.push(std::make_shared<TestAction>(
            "Set", cycle * 10, (cycle + 1) * 10, &v));
    }

    CHECK(v.value == 30);

    // Cycle undo/redo
    for (int i = 0; i < 3; ++i) {
        CHECK(stack.undo());
    }
    CHECK(v.value == 0);

    for (int i = 0; i < 3; ++i) {
        CHECK(stack.redo());
    }
    CHECK(v.value == 30);

    // New push after undo clears redo
    stack.undo();
    CHECK(v.value == 20);
    stack.push(std::make_shared<TestAction>("New", 20, 40, &v));
    CHECK(v.value == 40);
    CHECK(!stack.canRedo());
}

static void test_stack_name() {
    std::printf("  test_stack_name...\n");

    UndoRedoStack stack("MyStack", 10);
    CHECK(stack.name() == "MyStack");
    CHECK(stack.maxDepth() == 10);
}

static void test_merge_then_new_action() {
    std::printf("  test_merge_then_new_action...\n");

    UndoRedoStack stack;
    IntValue v{0};

    // Mergeable actions
    stack.push(std::make_shared<PropertyChangeAction>(
        "P", "0", "10", [&v]() { v.value = 0; }, [&v]() { v.value = 10; }, "p"));
    stack.push(std::make_shared<PropertyChangeAction>(
        "P", "10", "20", [&v]() { v.value = 10; }, [&v]() { v.value = 20; }, "p"));
    CHECK(stack.undoCount() == 1);  // merged

    // Non-mergeable action
    stack.push(std::make_shared<TestAction>("Other", 20, 30, &v));
    CHECK(stack.undoCount() == 2);

    // Undo
    stack.undo();
    CHECK(v.value == 20);

    // Undo again (merged action)
    stack.undo();
    CHECK(v.value == 0);
}

static void test_transaction_undo_redo_cycle() {
    std::printf("  test_transaction_undo_redo_cycle...\n");

    UndoRedoStack stack;
    IntValue v{0};

    // Transaction 1
    stack.beginTransaction("T1");
    stack.push(std::make_shared<TestAction>("A", 0, 10, &v));
    stack.push(std::make_shared<TestAction>("B", 10, 20, &v));
    stack.endTransaction();

    // Transaction 2
    stack.beginTransaction("T2");
    stack.push(std::make_shared<TestAction>("C", 20, 30, &v));
    stack.push(std::make_shared<TestAction>("D", 30, 40, &v));
    stack.endTransaction();

    CHECK(v.value == 40);
    CHECK(stack.undoCount() == 2);  // two composites

    // Undo T2
    CHECK(stack.undo());
    CHECK(v.value == 20);

    // Undo T1
    CHECK(stack.undo());
    CHECK(v.value == 0);

    // Redo T1
    CHECK(stack.redo());
    CHECK(v.value == 20);

    // Redo T2
    CHECK(stack.redo());
    CHECK(v.value == 40);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Undo/Redo System Tests (Step 31y) ===\n\n");

    std::printf("-- UndoAction --\n");
    test_undo_action_basic();

    std::printf("\n-- PropertyChangeAction --\n");
    test_property_change_action();
    test_property_change_action_merge();
    test_property_change_action_no_merge();
    test_property_change_action_no_property_no_merge();

    std::printf("\n-- UndoRedoStack --\n");
    test_stack_basic_push_undo_redo();
    test_stack_push_clears_redo();
    test_stack_undo_at_empty();
    test_stack_undo_label();
    test_stack_max_depth();
    test_stack_merge();
    test_stack_transaction();
    test_stack_transaction_empty();
    test_stack_transaction_not_reentrant();
    test_stack_clear();
    test_stack_on_change();
    test_stack_undo_labels_snapshot();
    test_stack_invalid_action();
    test_stack_null_action();

    std::printf("\n-- UndoRedoSystem --\n");
    test_system_singleton();
    test_system_named_stacks();
    test_system_push_undo_redo();
    test_system_undo_unknown_stack();
    test_system_global_stack();
    test_system_clear_stack();
    test_system_clear_all();
    test_system_try_get_stack();
    test_system_transactions();
    test_system_scope();
    test_system_scope_move();

    std::printf("\n-- Edge Cases --\n");
    test_undo_redo_cycle();
    test_stack_name();
    test_merge_then_new_action();
    test_transaction_undo_redo_cycle();

    std::printf("\n=== Results: %d passed, %d failed ===\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
