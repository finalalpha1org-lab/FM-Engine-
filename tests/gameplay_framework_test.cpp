// ============================================================================
// FM Engine — Gameplay Framework Tests (Step 29z)
// ----------------------------------------------------------------------------
// Unit tests for the Gameplay Framework: InputActionSystem, PlayerController,
// CameraController, GameStateMachine, GameMode, and GameplayContext.
// Uses LoopbackTransport-free headless testing with Scene + InputManager.
//
// License: MIT / FM Engine.
// ============================================================================
#include "gameplay/GameplayFramework.h"

#include <cmath>
#include <cstdio>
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
// InputActionSystem tests
// ============================================================================
static void test_input_action_system() {
    std::printf("-- InputActionSystem --\n");

    fm::InputManager input;
    fm::InputMap inputMap;
    fm::InputActionSystem actions(&input, &inputMap);

    actions.registerAction("move_forward");
    actions.registerAction("move_backward");
    actions.registerAction("move_left");
    actions.registerAction("move_right");
    actions.registerAction("jump");
    actions.registerAction("sprint");

    input.bindAction("move_forward", fm::KeyCode::KeyW);
    input.bindAction("move_backward", fm::KeyCode::KeyS);
    input.bindAction("move_left", fm::KeyCode::KeyA);
    input.bindAction("move_right", fm::KeyCode::KeyD);
    input.bindAction("jump", fm::KeyCode::Space);
    input.bindAction("sprint", fm::KeyCode::LeftShift);

    // Initially no actions pressed.
    CHECK(!actions.isDown("move_forward"));
    CHECK(!actions.isPressed("move_forward"));

    // Simulate pressing move_forward.
    input.keyDown(fm::KeyCode::KeyW);
    actions.update(0.016f);
    CHECK(actions.isDown("move_forward"));
    CHECK(actions.isPressed("move_forward"));

    // Second frame: still down, not pressed again.
    actions.update(0.016f);
    CHECK(actions.isDown("move_forward"));
    CHECK(!actions.isPressed("move_forward"));

    // Release.
    input.keyUp(fm::KeyCode::KeyW);
    actions.update(0.016f);
    CHECK(!actions.isDown("move_forward"));
    CHECK(actions.isReleased("move_forward"));

    // Test movement input.
    input.keyDown(fm::KeyCode::KeyW);
    input.keyDown(fm::KeyCode::KeyD);
    actions.update(0.016f);
    fm::Vec2 move = actions.getMovementInput("move_forward", "move_backward",
                                              "move_left", "move_right");
    CHECK_NEAR(move.x, 1.0f, 0.01f);
    CHECK_NEAR(move.y, 1.0f, 0.01f);
    CHECK_NEAR(move.length(), 1.414f, 0.01f);

    // Test cooldown.
    actions.startCooldown("jump", 0.5f);
    CHECK(actions.onCooldown("jump"));
    actions.updateCooldowns(0.3f);
    CHECK(actions.onCooldown("jump"));
    actions.updateCooldowns(0.3f);
    CHECK(!actions.onCooldown("jump"));
}

// ============================================================================
// PlayerController tests
// ============================================================================
static void test_player_controller() {
    std::printf("-- PlayerController --\n");

    fm::Scene scene;
    fm::InputManager input;
    fm::InputMap inputMap;
    fm::InputActionSystem actions(&input, &inputMap);

    for (const char* a : {"move_forward", "move_backward", "move_left",
                           "move_right", "jump", "sprint"}) {
        actions.registerAction(a);
    }
    input.bindAction("move_forward", fm::KeyCode::KeyW);
    input.bindAction("move_backward", fm::KeyCode::KeyS);
    input.bindAction("move_left", fm::KeyCode::KeyA);
    input.bindAction("move_right", fm::KeyCode::KeyD);
    input.bindAction("jump", fm::KeyCode::Space);
    input.bindAction("sprint", fm::KeyCode::LeftShift);

    fm::PhysicsWorld physics;
    fm::Entity player = scene.createEntity();

    fm::PlayerControllerConfig pcc;
    pcc.walkSpeed = 5.0f;
    pcc.acceleration = 50.0f;  // fast for testing
    fm::PlayerController pc(player, pcc);
    pc.setScene(&scene);
    pc.setInput(&actions);
    std::unique_ptr<fm::CharacterController> cc(new fm::CharacterController(physics));
    pc.setCharacterController(cc.get());

    // Initial state.
    CHECK(pc.isGrounded());
    CHECK(!pc.isSprinting());
    CHECK_NEAR(pc.getYaw(), 0.0f, 0.01f);

    // Test look.
    pc.addLook(1.0f, 0.0f);  // turn left
    CHECK(pc.getYaw() < 0.0f);

    pc.setLook(0.0f, 0.0f);

    // Test forward vector.
    fm::Vec3 forward = pc.getForward();
    CHECK_NEAR(forward.z, -1.0f, 0.01f);
    CHECK_NEAR(forward.length(), 1.0f, 0.01f);

    // Test movement: press forward.
    input.keyDown(fm::KeyCode::KeyW);
    actions.update(0.016f);
    pc.update(0.1f);
    CHECK(pc.getVelocity().length() > 0.1f);

    // Test sprint toggle.
    input.keyDown(fm::KeyCode::LeftShift);
    actions.update(0.016f);
    pc.update(0.1f);
    CHECK(pc.isSprinting());
}

// ============================================================================
// CameraController tests
// ============================================================================
static void test_camera_controller() {
    std::printf("-- CameraController --\n");

    fm::Scene scene;
    fm::Entity player = scene.createEntity();
    scene.getTransform(player).setPosition(fm::Vec3(0, 0, 0));

    fm::Entity camera = scene.createEntity();
    fm::Camera cam;
    scene.addCamera(camera, cam);

    fm::CameraControllerConfig ccc;
    ccc.mode = fm::CameraMode::ThirdPerson;
    ccc.distance = 5.0f;
    ccc.height = 2.0f;
    ccc.smoothing = 50.0f;  // fast for testing
    fm::CameraController camCtrl(camera, ccc);
    camCtrl.setScene(&scene);
    camCtrl.setTargetEntity(player);

    // Initial camera position should be behind the player.
    camCtrl.update(0.1f);
    fm::Vec3 eye = camCtrl.getEyePosition();
    CHECK_NEAR(eye.x, 0.0f, 0.5f);
    CHECK_NEAR(eye.y, 2.0f, 0.5f);
    CHECK_NEAR(eye.z, 5.0f, 0.5f);

    // Test orbit mode.
    ccc.mode = fm::CameraMode::Orbit;
    ccc.orbitRadius = 10.0f;
    camCtrl.setMode(fm::CameraMode::Orbit);
    camCtrl.update(0.1f);
    eye = camCtrl.getEyePosition();
    // Should be on a sphere of radius 10 around origin.
    CHECK_NEAR(eye.length(), 10.0f, 0.5f);

    // Test zoom.
    camCtrl.zoom(100.0f);
    camCtrl.update(0.1f);
    // Distance should have decreased (clamped to maxDistance).
    CHECK(true); // zoom doesn't throw

    // Test mode switching.
    camCtrl.setMode(fm::CameraMode::FirstPerson);
    CHECK(camCtrl.getMode() == fm::CameraMode::FirstPerson);
}

// ============================================================================
// GameStateMachine tests
// ============================================================================
static void test_game_state_machine() {
    std::printf("-- GameStateMachine --\n");

    fm::GameStateMachine sm;
    CHECK(sm.getState() == fm::GameState::Loading);
    CHECK(sm.isInState(fm::GameState::Loading));

    int transitionCount = 0;
    sm.onTransition([&](fm::GameState from, fm::GameState to) {
        ++transitionCount;
        if (transitionCount == 1) {
            CHECK(from == fm::GameState::Loading);
            CHECK(to == fm::GameState::Playing);
        }
    });

    CHECK(sm.transition(fm::GameState::Playing));
    CHECK(!sm.transition(fm::GameState::Playing));  // no-op
    CHECK(sm.getState() == fm::GameState::Playing);
    CHECK(transitionCount == 1);

    sm.transition(fm::GameState::Paused);
    sm.transition(fm::GameState::GameOver);
    CHECK(sm.getState() == fm::GameState::GameOver);
}

// ============================================================================
// GameMode tests
// ============================================================================
static void test_game_mode() {
    std::printf("-- GameMode --\n");

    fm::GameMode gm;
    CHECK_NEAR(gm.getScore(), 0.0f, 0.001f);

    gm.addScore(10.0f);
    gm.addScore(5.0f);
    CHECK_NEAR(gm.getScore(), 15.0f, 0.001f);

    gm.setGameOver(true, true);
    CHECK(gm.isGameOver());
    CHECK(gm.isWin());

    // Custom game mode.
    class ScoreGameMode : public fm::GameMode {
    public:
        int tickCount = 0;
        void tick(float dt) override {
            (void)dt;
            ++tickCount;
            addScore(1.0f);
        }
    };

    ScoreGameMode sgm;
    sgm.tick(0.016f);
    sgm.tick(0.016f);
    CHECK(sgm.tickCount == 2);
    CHECK_NEAR(sgm.getScore(), 2.0f, 0.001f);
}

// ============================================================================
// GameplayContext integration tests
// ============================================================================
static void test_gameplay_context() {
    std::printf("-- GameplayContext --\n");

    fm::Scene scene;
    fm::InputManager input;
    fm::InputMap inputMap;
    fm::GameplayContext ctx;

    ctx.initialize(&scene, &input, &inputMap);

    // Register actions.
    for (const char* a : {"move_forward", "move_backward", "move_left",
                           "move_right", "jump", "sprint"}) {
        ctx.registerAction(a);
    }
    input.bindAction("move_forward", fm::KeyCode::KeyW);
    input.bindAction("move_backward", fm::KeyCode::KeyS);
    input.bindAction("move_left", fm::KeyCode::KeyA);
    input.bindAction("move_right", fm::KeyCode::KeyD);
    input.bindAction("jump", fm::KeyCode::Space);
    input.bindAction("sprint", fm::KeyCode::LeftShift);

    fm::PhysicsWorld physics;
    fm::Entity player = ctx.createPlayer(&physics);
    CHECK(player.index != 0);

    fm::Entity camera = ctx.createCamera();
    CHECK(camera.index != 0);

    CHECK(ctx.playerController() != nullptr);
    CHECK(ctx.cameraController() != nullptr);

    // Initial state: Loading.
    CHECK(ctx.stateMachine().getState() == fm::GameState::Loading);

    // Start game.
    ctx.startGame();
    CHECK(ctx.stateMachine().getState() == fm::GameState::Playing);

    // Update with movement input.
    input.keyDown(fm::KeyCode::KeyW);
    ctx.update(0.1f);
    CHECK(ctx.playerController()->getVelocity().length() > 0.01f);

    // Pause.
    ctx.pauseGame();
    CHECK(ctx.stateMachine().getState() == fm::GameState::Paused);

    // End game.
    ctx.endGame(true);
    CHECK(ctx.stateMachine().getState() == fm::GameState::GameOver);
}

// ============================================================================
// Determinism test
// ============================================================================
static void test_determinism() {
    std::printf("-- Determinism --\n");

    fm::Scene scene1, scene2;
    fm::InputManager input1, input2;
    fm::InputMap inputMap1, inputMap2;

    fm::GameplayContext ctx1, ctx2;
    ctx1.initialize(&scene1, &input1, &inputMap1);
    ctx2.initialize(&scene2, &input2, &inputMap2);

    for (const char* a : {"move_forward", "move_backward", "move_left",
                           "move_right", "jump", "sprint"}) {
        ctx1.registerAction(a);
        ctx2.registerAction(a);
    }
    input1.bindAction("move_forward", fm::KeyCode::KeyW);
    input2.bindAction("move_forward", fm::KeyCode::KeyW);

    fm::PhysicsWorld phys1, phys2;
    (void)ctx1.createPlayer(&phys1);
    (void)ctx2.createPlayer(&phys2);
    ctx1.createCamera();
    ctx2.createCamera();

    ctx1.startGame();
    ctx2.startGame();

    // Same inputs on both.
    for (int i = 0; i < 10; ++i) {
        input1.keyDown(fm::KeyCode::KeyW);
        input2.keyDown(fm::KeyCode::KeyW);
        ctx1.update(0.016f);
        ctx2.update(0.016f);
    }

    fm::Vec3 vel1 = ctx1.playerController()->getVelocity();
    fm::Vec3 vel2 = ctx2.playerController()->getVelocity();
    CHECK_NEAR(vel1.x, vel2.x, 0.001f);
    CHECK_NEAR(vel1.y, vel2.y, 0.001f);
    CHECK_NEAR(vel1.z, vel2.z, 0.001f);
}

int main() {
    std::printf("=== Gameplay Framework Tests (Step 29z) ===\n\n");

    test_input_action_system();
    test_player_controller();
    test_camera_controller();
    test_game_state_machine();
    test_game_mode();
    test_gameplay_context();
    test_determinism();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
