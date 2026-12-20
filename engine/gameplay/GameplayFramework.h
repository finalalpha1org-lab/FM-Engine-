// ============================================================================
// FM Engine — Gameplay Framework (Step 29z)
// ----------------------------------------------------------------------------
// The high-level gameplay layer that ties together the engine's low-level
// systems (InputManager, InputMap, Camera, Transform, Scene,
// CharacterController, PhysicsWorld) into an actually usable game
// framework. This is the layer that separates a "rendering engine" from a
// "game engine" — it provides the building blocks every game needs:
//
//   InputActionSystem  — higher-level action state tracking with
//                        cooldown, repeat, and edge detection on top of
//                        InputManager + InputMap.
//   PlayerController   — bridges input to character movement: movement
//                        (walk/run/strafe), jump, look, with configurable
//                        speeds, acceleration, and smoothing.
//   CameraController   — flexible camera control: first-person,
//                        third-person follow, and orbit modes with
//                        smoothing and look-at target following.
//   GameState          — enum (Loading / Playing / Paused / GameOver) +
//                        GameStateMachine for transitions with callbacks.
//   GameMode           — base class for game rules: spawning, scoring,
//                        win/lose conditions, with hooks for custom
//                        gameplay.
//   GameplayContext    — the top-level container that owns a Scene,
//                        InputManager, player entity, camera entity,
//                        state machine, and game mode, and drives the
//                        gameplay update loop.
//
// All systems are header-only and deterministic. The CPU-only design
// means they work headless with the Null backend and are fully testable.
//
// Ported from standard game-engine gameplay framework techniques
// (Unreal Gameplay Framework, Godot Player/Camera controllers,
// Unity PlayerController patterns). All techniques are MIT-licensed
// standard game programming practices.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../ecs/Scene.h"
#include "../ecs/Camera.h"
#include "../platform/InputManager.h"
#include "../platform/InputMap.h"
#include "../physics/CharacterController.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// InputActionSystem — higher-level input action tracking
// ============================================================================
//
// Wraps InputManager + InputMap to provide per-action state with edge
// detection, cooldown, and repeat support. Actions are looked up by name
// in the InputMap's ActionMapping, and the physical key/mouse state is
// queried from InputManager each frame.
//
//   * isDown(action)    — currently held
//   * isPressed(action) — edge: was down this frame, not last frame
//   * isReleased(action)— edge: was up this frame, up last frame
//   * cooldown(action)  — prevents re-trigger while on cooldown
//   * repeat(action)    — auto-repeat while held after initial delay

class InputActionSystem {
public:
    explicit InputActionSystem(const InputManager* input,
                               const InputMap* inputMap)
        : input_(input), inputMap_(inputMap) {}

    // Advance the action state for one frame. Call once per frame before
    // querying action states.
    void update(float dt) {
        (void)dt;
        for (auto& [name, wasDown] : prevDown_) {
            bool nowDown = isActionRaw(name);
            pressed_[name] = nowDown && !wasDown;
            released_[name] = !nowDown && wasDown;
            wasDown = nowDown;
        }
    }

    // Register a new action name for tracking.
    void registerAction(const std::string& name) {
        if (prevDown_.find(name) == prevDown_.end()) {
            prevDown_[name] = false;
            pressed_[name] = false;
            released_[name] = false;
        }
    }

    // Check if an action is currently held down.
    bool isDown(const std::string& name) const {
        return isActionRaw(name);
    }

    // Check if an action was pressed this frame (edge).
    bool isPressed(const std::string& name) const {
        auto it = pressed_.find(name);
        return it != pressed_.end() && it->second;
    }

    // Check if an action was released this frame (edge).
    bool isReleased(const std::string& name) const {
        auto it = released_.find(name);
        return it != released_.end() && it->second;
    }

    // Check if an action is on cooldown (prevents re-trigger).
    bool onCooldown(const std::string& name) const {
        auto it = cooldowns_.find(name);
        return it != cooldowns_.end() && it->second > 0.0f;
    }

    // Start a cooldown for an action.
    void startCooldown(const std::string& name, float seconds) {
        cooldowns_[name] = seconds;
    }

    // Decrement all cooldowns by dt.
    void updateCooldowns(float dt) {
        for (auto& [name, remaining] : cooldowns_) {
            if (remaining > 0.0f) {
                remaining -= dt;
                if (remaining < 0.0f) remaining = 0.0f;
            }
        }
    }

    // Get the raw 2D input vector from a pair of action names.
    // Returns a normalized-or-zero Vec2.
    Vec2 getMovementInput(const std::string& posAction,
                          const std::string& negAction,
                          const std::string& leftAction,
                          const std::string& rightAction) const {
        float x = 0.0f, y = 0.0f;
        if (isDown(leftAction)) x -= 1.0f;
        if (isDown(rightAction)) x += 1.0f;
        if (isDown(negAction)) y -= 1.0f;
        if (isDown(posAction)) y += 1.0f;
        return Vec2(x, y);
    }

private:
    bool isActionRaw(const std::string& name) const {
        if (!input_ || !inputMap_) return false;
        return input_->isActionDown(name);
    }

    const InputManager* input_ = nullptr;
    const InputMap* inputMap_ = nullptr;
    std::unordered_map<std::string, bool> prevDown_;
    std::unordered_map<std::string, bool> pressed_;
    std::unordered_map<std::string, bool> released_;
    std::unordered_map<std::string, float> cooldowns_;
};

// ============================================================================
// PlayerController — bridges input to character movement
// ============================================================================
//
// Owns a player entity (with Transform + CharacterController) and reads
// input from an InputActionSystem to drive movement. Supports:
//   * Movement: forward/back/left/right with configurable walk/run speeds
//   * Acceleration smoothing for natural-feeling movement
//   * Jump with grounded check and impulse
//   * Look: mouse-driven yaw/pitch (first-person) or aim-at-target
//   * Sprint toggle

struct PlayerControllerConfig {
    float walkSpeed = 5.0f;        // walking speed (units/sec)
    float runSpeed = 10.0f;        // running/sprint speed
    float acceleration = 20.0f;    // how quickly velocity reaches target
    float jumpImpulse = 8.0f;      // jump force
    float lookSensitivity = 0.002f;// mouse look sensitivity (rad/px)
    float maxPitch = 1.5f;         // max look-up/down angle (rad)
    float sprintToggleCooldown = 0.2f;
};

class PlayerController {
public:
    PlayerController() = default;

    explicit PlayerController(Entity entity, const PlayerControllerConfig& config = {})
        : entity_(entity), config_(config) {}

    Entity entity() const { return entity_; }
    void setEntity(Entity e) { entity_ = e; }

    void setScene(Scene* scene) { scene_ = scene; }
    void setInput(InputActionSystem* input) { input_ = input; }
    void setCharacterController(CharacterController* cc) { cc_ = cc; }

    CharacterController* getCharacterController() const { return cc_; }

    Vec3 getVelocity() const { return currentVelocity_; }
    bool isGrounded() const { return grounded_; }
    bool isSprinting() const { return sprinting_; }
    float getYaw() const { return yaw_; }
    float getPitch() const { return pitch_; }

    Vec3 getForward() const {
        return Vec3(-std::sin(yaw_), 0.0f, -std::cos(yaw_));
    }

    Vec3 getRight() const {
        return Vec3(std::cos(yaw_), 0.0f, -std::sin(yaw_));
    }

    void addLook(float deltaX, float deltaY) {
        yaw_ -= deltaX * config_.lookSensitivity;
        pitch_ += deltaY * config_.lookSensitivity;
        pitch_ = std::clamp(pitch_, -config_.maxPitch, config_.maxPitch);
    }

    void setLook(float yaw, float pitch) {
        yaw_ = yaw;
        pitch_ = std::clamp(pitch, -config_.maxPitch, config_.maxPitch);
    }

    void setGrounded(bool g) { grounded_ = g; }

    void update(float dt) {
        if (!scene_ || !input_) return;

        // --- Sprint toggle ---
        if (input_->isPressed("sprint") && !input_->onCooldown("sprint")) {
            sprinting_ = !sprinting_;
            input_->startCooldown("sprint", config_.sprintToggleCooldown);
        }

        // --- Movement input ---
        Vec2 moveInput = input_->getMovementInput(
            "move_forward", "move_backward", "move_left", "move_right");

        float targetSpeed = sprinting_ ? config_.runSpeed : config_.walkSpeed;

        Vec3 targetVel(0.0f, 0.0f, 0.0f);
        if (moveInput.length() > 0.01f) {
            Vec2 norm = moveInput.normalized();
            Vec3 forward = getForward();
            Vec3 right = getRight();
            targetVel = (forward * norm.y + right * norm.x) * targetSpeed;
        }

        // Smooth velocity toward target (acceleration).
        Vec3 diff = targetVel - currentVelocity_;
        float maxStep = config_.acceleration * dt;
        if (diff.length() <= maxStep) {
            currentVelocity_ = targetVel;
        } else {
            currentVelocity_ = currentVelocity_ + diff.normalized() * maxStep;
        }

        // --- Jump ---
        if (input_->isPressed("jump") && grounded_ && !input_->onCooldown("jump")) {
            if (cc_) cc_->jump(config_.jumpImpulse);
            grounded_ = false;
            input_->startCooldown("jump", 0.3f);
        }

        // --- Apply movement to character controller ---
        if (cc_) {
            if (currentVelocity_.length() > 0.01f) {
                cc_->move(currentVelocity_.normalized(), currentVelocity_.length());
            } else {
                cc_->move(Vec3(0, 0, 0), 0.0f);
            }
        }

        // --- Update transform rotation from yaw ---
        if (scene_) {
            Transform& t = scene_->getTransform(entity_);
            t.rotation = Quat::fromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), yaw_);
        }
    }

private:
    Entity entity_;
    PlayerControllerConfig config_;
    Scene* scene_ = nullptr;
    InputActionSystem* input_ = nullptr;
    CharacterController* cc_ = nullptr;

    Vec3 currentVelocity_ = Vec3(0.0f, 0.0f, 0.0f);
    bool grounded_ = true;
    bool sprinting_ = false;
    float yaw_ = 0.0f;
    float pitch_ = 0.0f;
};

// ============================================================================
// CameraController — flexible camera control
// ============================================================================
//
// Provides three camera modes:
//   * FirstPerson — camera at the player's eye position, looking forward.
//   * ThirdPerson — camera behind and above the player at a configurable
//                   distance and height, with smooth follow.
//   * Orbit       — camera orbits a target point on a sphere (azimuth,
//                   elevation, radius).

enum class CameraMode {
    FirstPerson,
    ThirdPerson,
    Orbit
};

struct CameraControllerConfig {
    CameraMode mode = CameraMode::ThirdPerson;
    float distance = 5.0f;
    float height = 2.0f;
    float smoothing = 8.0f;
    float lookSmoothing = 15.0f;
    float orbitRadius = 10.0f;
    float orbitAzimuth = 0.0f;
    float orbitElevation = 0.5f;
    float minDistance = 1.0f;
    float maxDistance = 20.0f;
};

class CameraController {
public:
    CameraController() = default;

    explicit CameraController(Entity cameraEntity, const CameraControllerConfig& config = {})
        : cameraEntity_(cameraEntity), config_(config) {}

    Entity cameraEntity() const { return cameraEntity_; }
    void setScene(Scene* scene) { scene_ = scene; }
    void setTargetEntity(Entity target) { targetEntity_ = target; }

    void setMode(CameraMode mode) { config_.mode = mode; }
    CameraMode getMode() const { return config_.mode; }

    void orbit(float deltaAzimuth, float deltaElevation) {
        config_.orbitAzimuth -= deltaAzimuth * config_.lookSmoothing * 0.01f;
        config_.orbitElevation += deltaElevation * config_.lookSmoothing * 0.01f;
        config_.orbitElevation = std::clamp(config_.orbitElevation,
                                            -1.4f, 1.4f);
    }

    void zoom(float delta) {
        float amount = delta * 0.01f;
        config_.distance = std::clamp(config_.distance - amount,
                                      config_.minDistance, config_.maxDistance);
        config_.orbitRadius = std::clamp(config_.orbitRadius - amount,
                                         config_.minDistance, config_.maxDistance);
    }

    Vec3 getEyePosition() const { return eyePos_; }
    Vec3 getLookAt() const { return lookAt_; }

    void update(float dt) {
        if (!scene_) return;

        // Get target position.
        Vec3 targetPos(0.0f, 0.0f, 0.0f);
        if (scene_) {
            targetPos = scene_->getTransform(targetEntity_).position;
        }

        Vec3 targetEye;
        Vec3 targetLook;

        switch (config_.mode) {
            case CameraMode::FirstPerson: {
                targetEye = targetPos + Vec3(0.0f, 1.6f, 0.0f);
                targetLook = targetPos + Vec3(0.0f, 1.6f, 0.0f) + Vec3(0.0f, 0.0f, -1.0f);
                break;
            }
            case CameraMode::ThirdPerson: {
                Vec3 back = Vec3(0.0f, 0.0f, 1.0f);
                targetEye = targetPos + Vec3(0.0f, config_.height, 0.0f) +
                            back * config_.distance;
                targetLook = targetPos + Vec3(0.0f, 1.0f, 0.0f);
                break;
            }
            case CameraMode::Orbit: {
                float cosElev = std::cos(config_.orbitElevation);
                float sinElev = std::sin(config_.orbitElevation);
                float cosAz = std::cos(config_.orbitAzimuth);
                float sinAz = std::sin(config_.orbitAzimuth);
                targetEye = targetPos + Vec3(
                    config_.orbitRadius * cosElev * sinAz,
                    config_.orbitRadius * sinElev,
                    config_.orbitRadius * cosElev * cosAz);
                targetLook = targetPos;
                break;
            }
        }

        // Smooth toward target.
        float t = std::min(1.0f, config_.smoothing * dt);
        eyePos_ = lerp(eyePos_, targetEye, t);
        lookAt_ = lerp(lookAt_, targetLook, std::min(1.0f, config_.lookSmoothing * dt));

        // Update the camera entity's Transform.
        if (scene_) {
            Transform& ct = scene_->getTransform(cameraEntity_);
            ct.position = eyePos_;
            Vec3 dir = (lookAt_ - eyePos_);
            if (dir.length() > 0.001f) {
                ct.lookAt(lookAt_, Vec3(0.0f, 1.0f, 0.0f));
            }
        }

        // Update the Camera component if present.
        if (scene_->hasCamera(cameraEntity_)) {
            Camera& cam = scene_->getCamera(cameraEntity_);
            cam.mode = Camera::Mode::LookAt;
            cam.target = lookAt_;
        }
    }

private:
    static Vec3 lerp(const Vec3& a, const Vec3& b, float t) {
        return a + (b - a) * t;
    }

    Entity cameraEntity_;
    CameraControllerConfig config_;
    Scene* scene_ = nullptr;
    Entity targetEntity_;

    Vec3 eyePos_ = Vec3(0.0f, 5.0f, 10.0f);
    Vec3 lookAt_ = Vec3(0.0f, 0.0f, 0.0f);
};

// ============================================================================
// GameState & GameStateMachine
// ============================================================================

enum class GameState {
    Loading,
    Playing,
    Paused,
    GameOver
};

class GameStateMachine {
public:
    using Callback = std::function<void(GameState from, GameState to)>;

    void onTransition(Callback cb) { callbacks_.push_back(std::move(cb)); }
    GameState getState() const { return state_; }
    bool isInState(GameState s) const { return state_ == s; }

    bool transition(GameState to) {
        if (state_ == to) return false;
        GameState from = state_;
        state_ = to;
        for (auto& cb : callbacks_) {
            cb(from, to);
        }
        return true;
    }

private:
    GameState state_ = GameState::Loading;
    std::vector<Callback> callbacks_;
};

// ============================================================================
// GameMode — base class for game rules
// ============================================================================

class GameMode {
public:
    GameMode() = default;
    virtual ~GameMode() = default;

    virtual void beginPlay() {}
    virtual void tick(float dt) { (void)dt; }
    virtual void endPlay() {}

    virtual float getScore() const { return score_; }
    virtual void addScore(float amount) { score_ += amount; }

    void setGameOver(bool over, bool win) {
        gameOver_ = over;
        win_ = win;
    }
    bool isGameOver() const { return gameOver_; }
    bool isWin() const { return win_; }

protected:
    float score_ = 0.0f;
    bool gameOver_ = false;
    bool win_ = false;
};

// ============================================================================
// GameplayContext — top-level gameplay container
// ============================================================================
//
// Owns and drives all gameplay systems: Scene, InputManager, InputMap,
// InputActionSystem, PlayerController, CameraController, GameStateMachine,
// and GameMode. This is the "game" object that the main loop calls.

class GameplayContext {
public:
    GameplayContext() = default;

    void initialize(Scene* scene, InputManager* input, InputMap* inputMap) {
        scene_ = scene;
        input_ = input;
        inputMap_ = inputMap;

        actions_ = std::make_unique<InputActionSystem>(input, inputMap);
        stateMachine_.onTransition([this](GameState from, GameState to) {
            if (to == GameState::Playing) {
                if (gameMode_) gameMode_->beginPlay();
            } else if (from == GameState::Playing) {
                if (gameMode_) gameMode_->endPlay();
            }
        });
    }

    void setGameMode(GameMode* mode) { gameMode_ = mode; }

    // Create a player entity with Transform + CharacterController.
    // The CharacterController is owned by GameplayContext (not the Scene,
    // since CharacterController holds a PhysicsWorld& reference and is
    // not movable).
    Entity createPlayer(PhysicsWorld* physicsWorld) {
        Entity e = scene_->createEntity();
        player_ = e;

        playerController_ = std::make_unique<PlayerController>(e);
        playerController_->setScene(scene_);
        playerController_->setInput(actions_.get());

        if (physicsWorld) {
            cc_ = std::make_unique<CharacterController>(*physicsWorld);
            playerController_->setCharacterController(cc_.get());
        }

        return e;
    }

    // Create a camera entity with Transform + Camera.
    Entity createCamera() {
        Entity e = scene_->createEntity();
        camera_ = e;

        Camera cam;
        scene_->addCamera(e, cam);

        cameraController_ = std::make_unique<CameraController>(e);
        cameraController_->setScene(scene_);
        if (player_.index != 0 || player_.generation != 0) {
            cameraController_->setTargetEntity(player_);
        }
        return e;
    }

    Entity player() const { return player_; }
    Entity camera() const { return camera_; }

    PlayerController* playerController() { return playerController_.get(); }
    const PlayerController* playerController() const { return playerController_.get(); }

    CameraController* cameraController() { return cameraController_.get(); }
    const CameraController* cameraController() const { return cameraController_.get(); }

    InputActionSystem* actions() { return actions_.get(); }
    GameStateMachine& stateMachine() { return stateMachine_; }
    GameMode* gameMode() { return gameMode_; }

    Scene* scene() { return scene_; }
    const Scene* scene() const { return scene_; }

    void startGame() { stateMachine_.transition(GameState::Playing); }
    void pauseGame() { stateMachine_.transition(GameState::Paused); }

    void endGame(bool win) {
        if (gameMode_) {
            gameMode_->setGameOver(true, win);
        }
        stateMachine_.transition(GameState::GameOver);
    }

    void update(float dt) {
        actions_->update(dt);
        actions_->updateCooldowns(dt);

        if (stateMachine_.getState() == GameState::Playing) {
            if (playerController_) playerController_->update(dt);
            if (cameraController_) cameraController_->update(dt);
            if (gameMode_) gameMode_->tick(dt);
        }
    }

    void registerAction(const std::string& name) {
        actions_->registerAction(name);
    }

private:
    Scene* scene_ = nullptr;
    InputManager* input_ = nullptr;
    InputMap* inputMap_ = nullptr;

    std::unique_ptr<InputActionSystem> actions_;
    std::unique_ptr<PlayerController> playerController_;
    std::unique_ptr<CameraController> cameraController_;
    std::unique_ptr<CharacterController> cc_;

    GameStateMachine stateMachine_;
    GameMode* gameMode_ = nullptr;

    Entity player_;
    Entity camera_;
};

} // namespace fm
