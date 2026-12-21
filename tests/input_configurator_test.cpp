// ============================================================================
// FM Engine — Custom Input Configuration Tests (Step 30a)
// ----------------------------------------------------------------------------
// Unit tests for InputConfigurator: profiles, rebinding, conflict detection,
// interactive capture, persistence, and reset.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/InputConfigurator.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

// ============================================================================
// Default profiles
// ============================================================================
static void test_default_profiles() {
    std::printf("-- Default Profiles --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    auto names = cfg.getProfileNames();
    CHECK(names.size() == 3);

    bool hasKeyboard = false, hasGamepad = false, hasMouse = false;
    for (const auto& n : names) {
        if (n == "Keyboard") hasKeyboard = true;
        if (n == "Gamepad") hasGamepad = true;
        if (n == "Mouse") hasMouse = true;
    }
    CHECK(hasKeyboard);
    CHECK(hasGamepad);
    CHECK(hasMouse);

    CHECK(cfg.getActiveProfile() == "Keyboard");

    // Keyboard profile should have move_forward bound to KeyW.
    CHECK(cfg.isBound("move_forward"));
    auto binds = cfg.getBindings("move_forward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].type == fm::InputAction::Type::Key);
    CHECK(binds[0].key == fm::KeyCode::KeyW);

    // Jump should be Space.
    binds = cfg.getBindings("jump");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::Space);
}

// ============================================================================
// Profile switching
// ============================================================================
static void test_profile_switching() {
    std::printf("-- Profile Switching --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Switch to Gamepad.
    CHECK(cfg.useProfile("Gamepad"));
    CHECK(cfg.getActiveProfile() == "Gamepad");

    // move_forward should now be a gamepad button.
    auto binds = cfg.getBindings("move_forward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].type == fm::InputAction::Type::GamepadButton);
    CHECK(binds[0].gamepadButton == 12);  // D-Pad up

    // Switch to Mouse.
    CHECK(cfg.useProfile("Mouse"));
    binds = cfg.getBindings("jump");
    CHECK(binds.size() == 1);
    CHECK(binds[0].type == fm::InputAction::Type::MouseButton);
    CHECK(binds[0].mouseButton == fm::MouseButton::Left);

    // Switch back to Keyboard.
    CHECK(cfg.useProfile("Keyboard"));
    binds = cfg.getBindings("move_forward");
    CHECK(binds[0].type == fm::InputAction::Type::Key);
    CHECK(binds[0].key == fm::KeyCode::KeyW);
}

// ============================================================================
// Rebinding & conflict detection
// ============================================================================
static void test_rebinding() {
    std::printf("-- Rebinding & Conflicts --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Rebind move_forward to KeyS.
    cfg.bindKey("move_forward", fm::KeyCode::KeyS);
    auto binds = cfg.getBindings("move_forward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyS);

    // Conflict: move_backward is also KeyS. After rebinding move_forward to
    // KeyS, move_backward should have lost that binding.
    binds = cfg.getBindings("move_backward");
    CHECK(binds.empty());

    // Rebind move_backward to KeyW (move_forward is now KeyS, no conflict).
    cfg.bindKey("move_backward", fm::KeyCode::KeyW);
    binds = cfg.getBindings("move_backward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyW);

    // findConflicts: KeyW is used by move_backward now.
    auto conflicts = cfg.findConflicts(
        {fm::InputAction::Type::Key, fm::KeyCode::KeyW,
         fm::MouseButton::Left, 0});
    bool hasMoveBackward = false;
    for (const auto& c : conflicts) {
        if (c == "move_backward") hasMoveBackward = true;
    }
    CHECK(hasMoveBackward);

    // Mouse binding.
    cfg.bindMouse("shoot", fm::MouseButton::Right);
    binds = cfg.getBindings("shoot");
    CHECK(binds.size() == 1);
    CHECK(binds[0].type == fm::InputAction::Type::MouseButton);
    CHECK(binds[0].mouseButton == fm::MouseButton::Right);

    // Gamepad binding.
    cfg.bindGamepad("jump", 0);  // A button
    binds = cfg.getBindings("jump");
    CHECK(binds.size() == 1);
    CHECK(binds[0].type == fm::InputAction::Type::GamepadButton);
    CHECK(binds[0].gamepadButton == 0);
}

// ============================================================================
// Unbind & clear
// ============================================================================
static void test_unbind_clear() {
    std::printf("-- Unbind & Clear --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Unbind jump from Space.
    cfg.unbind("jump", {fm::InputAction::Type::Key, fm::KeyCode::Space,
                        fm::MouseButton::Left, 0});
    CHECK(!cfg.isBound("jump"));

    // Clear all bindings from an action.
    cfg.clearBindings("move_forward");
    CHECK(!cfg.isBound("move_forward"));
}

// ============================================================================
// Interactive capture
// ============================================================================
static void test_capture() {
    std::printf("-- Interactive Capture --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Start capturing for "crouch".
    cfg.startCapture("crouch");
    CHECK(cfg.isCapturing());
    CHECK(cfg.getCapturingAction() == "crouch");

    // No input yet — should not capture.
    CHECK(!cfg.pollCapture());

    // Press KeyQ.
    input.keyDown(fm::KeyCode::KeyQ);
    CHECK(cfg.pollCapture());

    // Capture should be done.
    CHECK(!cfg.isCapturing());

    // Crouch should be bound to KeyQ.
    auto binds = cfg.getBindings("crouch");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyQ);

    // Stop capture without input.
    cfg.startCapture("reload");
    cfg.stopCapture();
    CHECK(!cfg.isCapturing());
}

// ============================================================================
// Serialization
// ============================================================================
static void test_serialization() {
    std::printf("-- Serialization --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Modify a binding.
    cfg.bindKey("move_forward", fm::KeyCode::KeyQ);

    // Serialize the Keyboard profile.
    std::string data = cfg.serializeProfile("Keyboard");
    CHECK(!data.empty());
    CHECK(data.find("profile:Keyboard") == 0);
    CHECK(data.find("move_forward=K") != std::string::npos);

    // Create a new configurator and deserialize.
    fm::InputMap map2;
    fm::InputManager input2;
    fm::InputConfigurator cfg2(map2, input2);

    CHECK(cfg2.deserializeProfile(data));

    // The new configurator should have the modified binding.
    cfg2.useProfile("Keyboard");
    auto binds = cfg2.getBindings("move_forward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyQ);
}

// ============================================================================
// File persistence
// ============================================================================
static void test_file_persistence() {
    std::printf("-- File Persistence --\n");

    const char* testPath = "/tmp/fm_input_config_test.txt";
    std::remove(testPath);

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Modify bindings.
    cfg.bindKey("move_forward", fm::KeyCode::KeyQ);
    cfg.bindKey("jump", fm::KeyCode::KeyR);

    // Save to file.
    CHECK(cfg.saveToFile(testPath));

    // Create a new configurator and load.
    fm::InputMap map2;
    fm::InputManager input2;
    fm::InputConfigurator cfg2(map2, input2);

    CHECK(cfg2.loadFromFile(testPath));

    // Load should have restored the modified bindings.
    cfg2.useProfile("Keyboard");
    auto binds = cfg2.getBindings("move_forward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyQ);

    binds = cfg2.getBindings("jump");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyR);

    std::remove(testPath);
}

// ============================================================================
// Reset
// ============================================================================
static void test_reset() {
    std::printf("-- Reset --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Modify a binding.
    cfg.bindKey("move_forward", fm::KeyCode::KeyQ);
    CHECK(cfg.getBindings("move_forward")[0].key == fm::KeyCode::KeyQ);

    // Reset should restore the default.
    CHECK(cfg.resetActiveProfile());
    auto binds = cfg.getBindings("move_forward");
    CHECK(binds.size() == 1);
    CHECK(binds[0].key == fm::KeyCode::KeyW);
}

// ============================================================================
// Custom profile creation
// ============================================================================
static void test_custom_profile() {
    std::printf("-- Custom Profile --\n");

    fm::InputMap map;
    fm::InputManager input;
    fm::InputConfigurator cfg(map, input);

    // Create a custom profile from Keyboard.
    cfg.createProfile("WASD_Alt", "Keyboard");
    CHECK(cfg.useProfile("WASD_Alt"));

    // Modify it.
    cfg.bindKey("jump", fm::KeyCode::KeyK);

    // Switch back to Keyboard — jump should still be Space there.
    cfg.useProfile("Keyboard");
    auto binds = cfg.getBindings("jump");
    CHECK(binds[0].key == fm::KeyCode::Space);

    // Switch back to custom — jump should be KeyK.
    cfg.useProfile("WASD_Alt");
    binds = cfg.getBindings("jump");
    CHECK(binds[0].key == fm::KeyCode::KeyK);

    // Remove profile (must not be active).
    cfg.useProfile("Keyboard");
    CHECK(cfg.removeProfile("WASD_Alt"));
    // Should not be able to remove active profile.
    CHECK(!cfg.removeProfile("Keyboard"));
}

int main() {
    std::printf("=== Custom Input Configuration Tests (Step 30a) ===\n\n");

    test_default_profiles();
    test_profile_switching();
    test_rebinding();
    test_unbind_clear();
    test_capture();
    test_serialization();
    test_file_persistence();
    test_reset();
    test_custom_profile();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
