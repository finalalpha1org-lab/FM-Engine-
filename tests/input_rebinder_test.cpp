// ============================================================================
// FM Engine — Input Rebinder Test (Step 27l)
// ----------------------------------------------------------------------------
// Tests the InputRebinder: rebind sessions, capture input, apply/undo,
// reset to defaults, serialization, and binding queries.
// ============================================================================

#include "platform/InputRebinder.h"

#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// Helper: create a key binding.
static fm::InputAction keyAction(fm::KeyCode key) {
    fm::InputAction a;
    a.type = fm::InputAction::Type::Key;
    a.key = key;
    return a;
}

static fm::InputAction mouseAction(fm::MouseButton btn) {
    fm::InputAction a;
    a.type = fm::InputAction::Type::MouseButton;
    a.mouseButton = btn;
    return a;
}

static fm::InputAction gamepadAction(int btn) {
    fm::InputAction a;
    a.type = fm::InputAction::Type::GamepadButton;
    a.gamepadButton = btn;
    return a;
}

// ---- Setup ----

static fm::InputMap makeDefaultMap(fm::InputRebinder& rebinder) {
    fm::InputMap map;
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});
    rebinder.setDefaultBindings("move_left", {keyAction(fm::KeyCode::KeyA)});
    rebinder.setDefaultBindings("move_right", {keyAction(fm::KeyCode::KeyD)});
    rebinder.setDefaultBindings("shoot", {mouseAction(fm::MouseButton::Left)});
    rebinder.setDefaultBindings("reload", {gamepadAction(0)});
    return map;
}

// ---- Rebind session ----

static void test_start_rebind() {
    SECTION("InputRebinder: Start Rebind");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    bool ok = rebinder.startRebind("jump");
    CHECK(ok, "startRebind succeeds for existing action");
    CHECK(rebinder.isRebinding(), "Is rebinding");
    CHECK(rebinder.rebindingAction() == "jump", "Rebinding action is jump");
}

static void test_start_rebind_nonexistent() {
    SECTION("InputRebinder: Start Rebind Nonexistent");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    bool ok = rebinder.startRebind("nonexistent");
    CHECK(!ok, "startRebind fails for nonexistent action");
    CHECK(!rebinder.isRebinding(), "Not rebinding");
}

static void test_stop_rebind() {
    SECTION("InputRebinder: Stop Rebind");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    rebinder.startRebind("jump");
    CHECK(rebinder.isRebinding(), "Rebinding started");

    rebinder.stopRebind();
    CHECK(!rebinder.isRebinding(), "Rebinding stopped");
    CHECK(rebinder.rebindingAction().empty(), "Action cleared after stop");
}

static void test_capture_key() {
    SECTION("InputRebinder: Capture Key");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    rebinder.startRebind("jump");
    bool ok = rebinder.captureKey(fm::KeyCode::KeyW);
    CHECK(ok, "captureKey succeeds");
    CHECK(!rebinder.isRebinding(), "Rebinding ended after capture");

    // Verify the new binding.
    auto bindings = rebinder.getBindings("jump");
    CHECK(bindings.size() == 1, "1 binding after rebind");
    CHECK(bindings[0].type == fm::InputAction::Type::Key, "Binding is key type");
    CHECK(bindings[0].key == fm::KeyCode::KeyW, "Binding is KeyW");

    // Old binding should be gone.
    CHECK(!rebinder.isBound("jump", keyAction(fm::KeyCode::Space)), "Old Space binding removed");
}

static void test_capture_mouse() {
    SECTION("InputRebinder: Capture Mouse");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("shoot", {mouseAction(fm::MouseButton::Left)});

    rebinder.startRebind("shoot");
    bool ok = rebinder.captureMouseButton(fm::MouseButton::Right);
    CHECK(ok, "captureMouseButton succeeds");

    auto bindings = rebinder.getBindings("shoot");
    CHECK(bindings.size() == 1, "1 binding after rebind");
    CHECK(bindings[0].type == fm::InputAction::Type::MouseButton, "Binding is mouse type");
    CHECK(bindings[0].mouseButton == fm::MouseButton::Right, "Binding is Right");
}

static void test_capture_gamepad() {
    SECTION("InputRebinder: Capture Gamepad");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("reload", {gamepadAction(0)});

    rebinder.startRebind("reload");
    bool ok = rebinder.captureGamepadButton(3);
    CHECK(ok, "captureGamepadButton succeeds");

    auto bindings = rebinder.getBindings("reload");
    CHECK(bindings.size() == 1, "1 binding after rebind");
    CHECK(bindings[0].type == fm::InputAction::Type::GamepadButton, "Binding is gamepad type");
    CHECK(bindings[0].gamepadButton == 3, "Binding is button 3");
}

static void test_capture_without_session() {
    SECTION("InputRebinder: Capture Without Session");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    // No rebind session active.
    bool ok = rebinder.captureKey(fm::KeyCode::KeyW);
    CHECK(!ok, "captureKey without session fails");
}

// ---- Apply / Undo ----

static void test_apply_rebind() {
    SECTION("InputRebinder: Apply Rebind");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    bool ok = rebinder.applyRebind("jump", keyAction(fm::KeyCode::KeyW));
    CHECK(ok, "applyRebind succeeds");

    auto bindings = rebinder.getBindings("jump");
    CHECK(bindings.size() == 1, "1 binding after apply");
    CHECK(bindings[0].key == fm::KeyCode::KeyW, "Binding is KeyW");
}

static void test_apply_rebind_nonexistent() {
    SECTION("InputRebinder: Apply Rebind Nonexistent");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    bool ok = rebinder.applyRebind("nonexistent", keyAction(fm::KeyCode::KeyW));
    CHECK(!ok, "applyRebind fails for nonexistent action");
}

static void test_undo_last_rebind() {
    SECTION("InputRebinder: Undo Last Rebind");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    rebinder.startRebind("jump");
    rebinder.captureKey(fm::KeyCode::KeyW);
    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "Jump bound to KeyW");

    bool undone = rebinder.undoLastRebind();
    CHECK(undone, "undoLastRebind succeeds");
    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::Space)), "Jump restored to Space");
    CHECK(!rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "KeyW removed");
}

static void test_undo_empty_history() {
    SECTION("InputRebinder: Undo Empty History");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    bool undone = rebinder.undoLastRebind();
    CHECK(!undone, "undoLastRebind on empty history fails");
}

static void test_unbind_input() {
    SECTION("InputRebinder: Unbind Input");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    bool ok = rebinder.unbindInput("jump", keyAction(fm::KeyCode::Space));
    CHECK(ok, "unbindInput succeeds");
    CHECK(rebinder.getBindings("jump").empty(), "No bindings after unbind");
}

static void test_reset_to_defaults() {
    SECTION("InputRebinder: Reset To Defaults");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});
    rebinder.setDefaultBindings("move_left", {keyAction(fm::KeyCode::KeyA)});

    // Rebind both.
    rebinder.startRebind("jump");
    rebinder.captureKey(fm::KeyCode::KeyW);
    rebinder.startRebind("move_left");
    rebinder.captureKey(fm::KeyCode::KeyS);

    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "Jump bound to KeyW");
    CHECK(rebinder.isBound("move_left", keyAction(fm::KeyCode::KeyS)), "Move_left bound to KeyS");

    rebinder.resetToDefaults();

    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::Space)), "Jump restored to Space");
    CHECK(rebinder.isBound("move_left", keyAction(fm::KeyCode::KeyA)), "Move_left restored to KeyA");
    CHECK(!rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "KeyW removed after reset");
    CHECK(rebinder.rebindHistory().empty(), "History cleared after reset");
}

// ---- History ----

static void test_history() {
    SECTION("InputRebinder: History");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    // Rebind jump twice.
    rebinder.startRebind("jump");
    rebinder.captureKey(fm::KeyCode::KeyW);
    rebinder.startRebind("jump");
    rebinder.captureKey(fm::KeyCode::KeyJ);

    auto history = rebinder.rebindHistory();
    CHECK(history.size() == 2, "2 entries in history");
    CHECK(history[0].actionName == "jump", "First history entry is jump");
    CHECK(history[0].newBinding.key == fm::KeyCode::KeyW, "First rebind: Space→KeyW");
    CHECK(history[1].newBinding.key == fm::KeyCode::KeyJ, "Second rebind: KeyW→KeyJ");

    // Clear history.
    rebinder.clearHistory();
    CHECK(rebinder.rebindHistory().empty(), "History cleared");
}

// ---- Serialization ----

static void test_save_custom_bindings() {
    SECTION("InputRebinder: Save Custom Bindings");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});
    rebinder.setDefaultBindings("shoot", {mouseAction(fm::MouseButton::Left)});

    // Rebind both.
    rebinder.startRebind("jump");
    rebinder.captureKey(fm::KeyCode::KeyW);
    rebinder.startRebind("shoot");
    rebinder.captureMouseButton(fm::MouseButton::Right);

    std::string json = rebinder.saveCustomBindings();
    CHECK(!json.empty(), "saveCustomBindings produces non-empty string");
}

static void test_load_custom_bindings() {
    SECTION("InputRebinder: Load Custom Bindings");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});
    rebinder.setDefaultBindings("shoot", {mouseAction(fm::MouseButton::Left)});

    // Create a custom bindings JSON.
    // Format: [{name, bindings:[{type, value}]}]
    std::string json = R"([
        {"name":"jump","bindings":[{"type":"key","value":87}]},
        {"name":"shoot","bindings":[{"type":"mouse","value":2}]}
    ])";

    bool ok = rebinder.loadCustomBindings(json);
    CHECK(ok, "loadCustomBindings succeeds");

    auto jumpBindings = rebinder.getBindings("jump");
    CHECK(jumpBindings.size() == 1, "Jump has 1 binding after load");
    CHECK(jumpBindings[0].type == fm::InputAction::Type::Key, "Jump binding is key");
    CHECK(jumpBindings[0].key == static_cast<fm::KeyCode>(87), "Jump binding value 87 (KeyW)");

    auto shootBindings = rebinder.getBindings("shoot");
    CHECK(shootBindings.size() == 1, "Shoot has 1 binding after load");
    CHECK(shootBindings[0].type == fm::InputAction::Type::MouseButton, "Shoot binding is mouse");
    CHECK(shootBindings[0].mouseButton == static_cast<fm::MouseButton>(2), "Shoot binding value 2 (Right)");
}

static void test_load_invalid_json() {
    SECTION("InputRebinder: Load Invalid JSON");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    CHECK(!rebinder.loadCustomBindings("invalid"), "loadCustomBindings invalid JSON fails");

    std::string arrJson = "[1,2,3]";
    CHECK(rebinder.loadCustomBindings(arrJson), "loadCustomBindings on non-object array is lenient");
}

// ---- Defaults ----

static void test_default_bindings() {
    SECTION("InputRebinder: Default Bindings");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    std::vector<fm::InputAction> jumpDefaults = {keyAction(fm::KeyCode::Space)};
    rebinder.setDefaultBindings("jump", jumpDefaults);

    auto defaults = rebinder.getDefaultBindings("jump");
    CHECK(defaults.size() == 1, "1 default binding");
    CHECK(defaults[0].key == fm::KeyCode::Space, "Default is Space");

    auto names = rebinder.defaultActionNames();
    CHECK(names.size() == 1, "1 default action name");
    CHECK(names[0] == "jump", "Default action name is jump");

    // Nonexistent action.
    auto empty = rebinder.getDefaultBindings("nonexistent");
    CHECK(empty.empty(), "Nonexistent action returns empty defaults");
}

static void test_default_bindings_applied() {
    SECTION("InputRebinder: Defaults Applied to InputMap");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});
    rebinder.setDefaultBindings("move_left", {keyAction(fm::KeyCode::KeyA)});

    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::Space)), "Jump default applied");
    CHECK(rebinder.isBound("move_left", keyAction(fm::KeyCode::KeyA)), "Move_left default applied");
}

// ---- Query ----

static void test_is_bound() {
    SECTION("InputRebinder: Is Bound");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});

    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::Space)), "Space is bound to jump");
    CHECK(!rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "KeyW is not bound to jump");
    CHECK(!rebinder.isBound("nonexistent", keyAction(fm::KeyCode::Space)), "Nonexistent action not bound");
}

// ---- Integration ----

static void test_full_rebind_flow() {
    SECTION("InputRebinder: Full Rebind Flow");
    fm::InputMap map;
    fm::InputRebinder rebinder(&map);

    // Set up defaults.
    rebinder.setDefaultBindings("jump", {keyAction(fm::KeyCode::Space)});
    rebinder.setDefaultBindings("move_left", {keyAction(fm::KeyCode::KeyA)});
    rebinder.setDefaultBindings("move_right", {keyAction(fm::KeyCode::KeyD)});
    rebinder.setDefaultBindings("shoot", {mouseAction(fm::MouseButton::Left)});

    // Phase 1: Rebind jump to W.
    rebinder.startRebind("jump");
    rebinder.captureKey(fm::KeyCode::KeyW);
    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "Jump → KeyW");

    // Phase 2: Rebind shoot to Right mouse.
    rebinder.startRebind("shoot");
    rebinder.captureMouseButton(fm::MouseButton::Right);
    CHECK(rebinder.isBound("shoot", mouseAction(fm::MouseButton::Right)), "Shoot → Right");

    // Phase 3: Undo last rebind (shoot: Left→Right).
    rebinder.undoLastRebind();
    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::KeyW)), "Jump still KeyW (not undone)");
    CHECK(rebinder.isBound("shoot", mouseAction(fm::MouseButton::Left)), "Shoot undone → Left");

    // Phase 4: Save and load.
    std::string saved = rebinder.saveCustomBindings();
    CHECK(!saved.empty(), "Saved bindings non-empty");

    // Reset to defaults.
    rebinder.resetToDefaults();
    CHECK(rebinder.isBound("jump", keyAction(fm::KeyCode::Space)), "Jump reset to Space");
    CHECK(rebinder.isBound("shoot", mouseAction(fm::MouseButton::Left)), "Shoot reset to Left");

    // Load saved.
    rebinder.loadCustomBindings(saved);
    CHECK(rebinder.isBound("shoot", mouseAction(fm::MouseButton::Left)), "Shoot restored from saved (Left after undo)");
}

int main() {
    std::printf("=== Input Rebinder Step 27l ===\n");

    test_start_rebind();
    test_start_rebind_nonexistent();
    test_stop_rebind();
    test_capture_key();
    test_capture_mouse();
    test_capture_gamepad();
    test_capture_without_session();
    test_apply_rebind();
    test_apply_rebind_nonexistent();
    test_undo_last_rebind();
    test_undo_empty_history();
    test_unbind_input();
    test_reset_to_defaults();
    test_history();
    test_save_custom_bindings();
    test_load_custom_bindings();
    test_load_invalid_json();
    test_default_bindings();
    test_default_bindings_applied();
    test_is_bound();
    test_full_rebind_flow();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
