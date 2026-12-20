// ============================================================================
// FM Engine — Vehicle Physics System (Step 28i)
// ----------------------------------------------------------------------------
// A complete vehicle physics system built on top of PhysicsWorld:
//
//   • VehicleConfig: chassis mass, wheel radius/width, suspension params
//   • Differential: front/rear/4WD with open/limited-slip behavior
//   • Transmission: multi-gear gearbox with gear ratios and clutch
//   • Engine: torque curve (RPM → torque) with throttle input
//   • Vehicle: chassis body + wheel colliders, suspension rays, drive,
//     steering, brakes, rolling resistance, and friction modeling
//
// The Vehicle casts suspension rays from each wheel mount, measures
// compression, applies spring/damper forces, and applies engine torque
// through the differential to driven wheels. Wheel colliders are
// capsule shapes that actually collide with the ground for proper
// friction and stacking.
//
// Ported from Box2D/Jolt vehicle physics concepts (MIT).
// ============================================================================
#pragma once

#include "physics/Physics.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// --------------------------------------------------------------------------
// Differential Types
// --------------------------------------------------------------------------
enum class DifferentialType {
    FrontWheel,   // front-wheel drive
    RearWheel,    // rear-wheel drive
    FourWheel,    // all-wheel drive
    Open,         // open differential (no traction limiting)
    LimitedSlip,  // limited-slip differential (traction limiting)
};

// --------------------------------------------------------------------------
// Transmission
// --------------------------------------------------------------------------
struct GearRatio {
    float ratio = 1.0f;       // gear ratio (engine RPM / wheel RPM)
    float maxRpm = 6000.0f;   // max RPM in this gear
};

struct Transmission {
    std::vector<GearRatio> gears;  // index 0 = reverse (negative ratio),
                                   // 1+ = forward gears
    float finalDrive = 3.5f;       // final drive ratio
    bool clutchEngaged = true;     // when false, engine is disconnected

    // Get the current gear index (-1 = reverse, 0+ = forward)
    int currentGear = 1;

    // Shift to a gear (-1 for reverse, 0 for neutral, 1+ for forward)
    void shift(int gear) {
        if (gear == 0) return;  // neutral: don't change
        if (gear < -1 || gear > static_cast<int>(gears.size())) return;
        currentGear = gear;
    }

    // Compute the effective gear ratio (including final drive)
    float effectiveRatio() const {
        if (currentGear < 1 || currentGear > static_cast<int>(gears.size()))
            return finalDrive;
        return gears[currentGear - 1].ratio * finalDrive;
    }

    // Get the number of forward gears
    int forwardGearCount() const {
        return static_cast<int>(gears.size());
    }

    // Build a default 5-speed transmission
    static Transmission makeDefault() {
        Transmission t;
        t.gears = {
            {3.5f, 4000.0f},   // 1st
            {2.5f, 5500.0f},   // 2nd
            {1.8f, 6500.0f},   // 3rd
            {1.3f, 7000.0f},   // 4th
            {1.0f, 7500.0f},   // 5th
        };
        t.finalDrive = 3.5f;
        t.currentGear = 1;
        return t;
    }
};

// --------------------------------------------------------------------------
// Engine
// --------------------------------------------------------------------------
struct Engine {
    float maxTorque = 200.0f;     // peak torque (N·m)
    float maxRpm = 7500.0f;       // redline RPM
    float minRpm = 800.0f;        // idle RPM
    float idleTorque = 20.0f;     // torque at idle

    float currentRpm = 800.0f;    // current engine RPM
    float throttle = 0.0f;        // 0..1 throttle input

    // Torque at a given RPM: linear interpolation from idle to peak,
    // falling off past peak RPM.
    float torqueAt(float rpm) const {
        if (rpm < minRpm) return idleTorque * 0.5f;
        if (rpm > maxRpm) {
            // Past redline: torque drops off.
            float over = rpm - maxRpm;
            float falloff = 1.0f - std::min(1.0f, over / (maxRpm * 0.3f));
            return maxTorque * falloff;
        }
        // Linear ramp from idle to peak between minRpm and maxRpm.
        float t = (rpm - minRpm) / (maxRpm - minRpm);
        return idleTorque + (maxTorque - idleTorque) * t;
    }

    // Update RPM based on throttle and load (simplified).
    void update(float dt, float wheelRpm, const Transmission& trans) {
        float effectiveWheelRpm = wheelRpm * trans.effectiveRatio();
        if (trans.clutchEngaged) {
            // RPM follows wheel RPM through the gearbox.
            currentRpm = effectiveWheelRpm;
        } else {
            // Clutch disengaged: RPM decays toward idle.
            currentRpm = currentRpm * (1.0f - dt * 0.5f) +
                         minRpm * dt * 0.5f;
        }
        // Clamp to valid range.
        if (currentRpm < 0.0f) currentRpm = 0.0f;
        if (currentRpm > maxRpm * 1.2f) currentRpm = maxRpm * 1.2f;
    }

    // Current output torque (throttle-modulated).
    float outputTorque() const {
        return torqueAt(currentRpm) * throttle;
    }
};

// --------------------------------------------------------------------------
// Vehicle Wheel
// --------------------------------------------------------------------------
struct VehicleWheel {
    Vec3 localPosition{0, 0, 0};   // relative to chassis COM
    float radius = 0.4f;
    float width = 0.3f;
    float suspensionRest = 0.3f;   // rest length of suspension
    float suspensionStiffness = 2000.0f;
    float suspensionDamping = 200.0f;
    float maxSuspensionTravel = 0.3f;

    // Contact state
    bool inContact = false;
    float suspensionCompression = 0.0f;  // 0..maxSuspensionTravel
    Vec3 contactPoint{0, 0, 0};
    Vec3 contactNormal{0, 1, 0};
    float wheelRpm = 0.0f;              // wheel rotation speed

    // Drive / steering inputs
    float driveForce = 0.0f;
    float steerAngle = 0.0f;            // radians
    float brakeForce = 0.0f;            // 0..1

    // Wheel body ID (if a collider was created)
    uint32_t bodyId = 0;
    bool hasCollider = false;
};

// --------------------------------------------------------------------------
// Vehicle Config
// --------------------------------------------------------------------------
struct VehicleConfig {
    float chassisMass = 150.0f;
    Vec3 chassisHalfExtents{1.5f, 0.15f, 3.0f};  // box collider
    float wheelRadius = 0.4f;
    float wheelWidth = 0.3f;
    float suspensionRest = 0.3f;
    float suspensionStiffness = 2000.0f;
    float suspensionDamping = 200.0f;
    float maxSuspensionTravel = 0.3f;
    float engineMaxTorque = 200.0f;
    float brakeStrength = 100.0f;
    float rollingResistance = 0.5f;    // 0 = no resistance
    DifferentialType differential = DifferentialType::RearWheel;
    bool createWheelColliders = false;  // add capsule colliders for wheels (visual only)

    // Default 4-wheel configuration (front-left, front-right,
    // rear-left, rear-right).
    static std::vector<Vec3> defaultWheelPositions() {
        return {
            Vec3(-1.5f, -0.5f,  2.0f),  // front-left
            Vec3( 1.5f, -0.5f,  2.0f),  // front-right
            Vec3(-1.5f, -0.5f, -2.0f),  // rear-left
            Vec3( 1.5f, -0.5f, -2.0f),  // rear-right
        };
    }
};

// --------------------------------------------------------------------------
// Vehicle
// --------------------------------------------------------------------------
// A complete vehicle with chassis body, wheels, suspension, drive,
// steering, and brakes. Drives on top of PhysicsWorld.
class Vehicle {
public:
    Vehicle(PhysicsWorld& world, const VehicleConfig& config,
            const Vec3& position = Vec3(0, 2, 0));

    // ---- Chassis ----
    uint32_t chassisId() const { return chassisId_; }
    RigidBody* chassis() { return world_.body(chassisId_); }
    const RigidBody* chassis() const { return world_.body(chassisId_); }

    // ---- Wheels ----
    void addWheel(const Vec3& localPos);
    VehicleWheel& wheel(std::size_t i) { return wheels_[i]; }
    const VehicleWheel& wheel(std::size_t i) const { return wheels_[i]; }
    std::size_t wheelCount() const { return wheels_.size(); }

    // ---- Inputs ----
    void setThrottle(float t) { engine_.throttle = fm::clamp(t, 0.0f, 1.0f); }
    void setBrake(float b) {
        for (auto& w : wheels_)
            w.brakeForce = fm::clamp(b, 0.0f, 1.0f);
    }
    void setSteer(float angle) {
        // Steer front wheels only (convention).
        for (std::size_t i = 0; i < wheels_.size(); ++i) {
            if (i < frontWheelCount_)
                wheels_[i].steerAngle = angle;
        }
    }
    void shiftGear(int gear) { transmission_.shift(gear); }
    void setClutch(bool engaged) { transmission_.clutchEngaged = engaged; }
    int currentGear() const { return transmission_.currentGear; }

    // ---- Engine / Transmission ----
    Engine& engine() { return engine_; }
    const Engine& engine() const { return engine_; }
    Transmission& transmission() { return transmission_; }
    const Transmission& transmission() const { return transmission_; }

    // ---- Stats ----
    float speed() const;           // forward speed (m/s)
    float wheelRpm(std::size_t wheelIndex) const;
    float rpm() const { return engine_.currentRpm; }

    // ---- Update ----
    // Advance the vehicle: cast suspension rays, apply suspension forces,
    // apply drive/brake forces through the differential, integrate.
    void update(float dt);

    // Reset the vehicle to initial state.
    void reset(const Vec3& position);

    // Destroy wheel colliders (called automatically in destructor).
    void destroyWheelColliders();

private:
    void applySuspensionForce(VehicleWheel& w, const Vec3& chassisPos,
                              const fm::Quat& chassisOrient, float dt);
    void applyDriveForce(VehicleWheel& w, const Vec3& contactPoint,
                         const Vec3& wheelForward, float dt);
    void updateWheelRpm(VehicleWheel& w, const Vec3& chassisVel,
                        const Vec3& wheelForward, float dt);

    PhysicsWorld& world_;
    uint32_t chassisId_;
    VehicleConfig config_;
    Engine engine_;
    Transmission transmission_;
    std::vector<VehicleWheel> wheels_;
    std::size_t frontWheelCount_ = 0;
};

} // namespace fm
