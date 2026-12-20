// vehicle_physics_test.cpp — Tests for Step 28i:
// Vehicle Physics System: chassis, wheels, suspension, differential,
// transmission, engine, drive/brake forces, rolling resistance.

#include "physics/VehiclePhysics.h"

#include <cmath>
#include <cstdio>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(v1, v2, eps) \
    do { \
        float _va = (v1), _vb = (v2); \
        if (std::fabs(_va - _vb) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #v1, #v2, _va, _vb, __LINE__); } \
    } while (0)

// Create a ground plane (large box) at y=0.
static uint32_t createGround(fm::PhysicsWorld& world) {
    fm::Collider ground;
    ground.type = fm::Collider::Type::Box;
    ground.halfExtents = fm::Vec3(100.0f, 1.0f, 100.0f);
    return world.createBody(ground, fm::Vec3(0, -1, 0), 0.0f, true);
}

int main() {
    std::printf("=== Step 28i: Vehicle Physics ===\n");

    // ===== Transmission =====
    std::printf("\n-- Transmission --\n");
    {
        fm::Transmission trans = fm::Transmission::makeDefault();
        CHECK(trans.forwardGearCount() == 5);
        CHECK(trans.currentGear == 1);

        // 1st gear effective ratio = 3.5 * 3.5 = 12.25
        CHECK_NEAR(trans.effectiveRatio(), 12.25f, 0.001f);

        // Shift to 3rd gear
        trans.shift(3);
        CHECK(trans.currentGear == 3);
        // 3rd gear: 1.8 * 3.5 = 6.3
        CHECK_NEAR(trans.effectiveRatio(), 6.3f, 0.001f);

        // Shift to 5th gear
        trans.shift(5);
        CHECK(trans.currentGear == 5);
        CHECK_NEAR(trans.effectiveRatio(), 3.5f, 0.001f);

        // Shift to reverse (-1)
        trans.shift(-1);
        // Reverse: not in forward gears, returns final drive
        CHECK(trans.currentGear == -1);

        // Neutral (0) doesn't change
        trans.shift(0);
        CHECK(trans.currentGear == -1);

        // Out of range
        trans.shift(100);
        CHECK(trans.currentGear == -1);
    }

    // ===== Engine =====
    std::printf("\n-- Engine --\n");
    {
        fm::Engine engine;
        engine.maxTorque = 200.0f;
        engine.maxRpm = 7500.0f;
        engine.minRpm = 800.0f;
        engine.idleTorque = 20.0f;
        engine.currentRpm = 800.0f;

        // Torque at idle
        CHECK_NEAR(engine.torqueAt(800.0f), 20.0f, 1.0f);

        // Torque at peak (midpoint)
        float midTorque = engine.torqueAt((800.0f + 7500.0f) / 2.0f);
        CHECK(midTorque > 20.0f);
        CHECK(midTorque < 200.0f);

        // Torque at max RPM
        float maxTorque = engine.torqueAt(7500.0f);
        CHECK_NEAR(maxTorque, 200.0f, 1.0f);

        // Torque past redline drops off
        float overTorque = engine.torqueAt(8000.0f);
        CHECK(overTorque < 200.0f);
        CHECK(overTorque > 0.0f);

        // Output torque with throttle
        engine.throttle = 0.5f;
        engine.currentRpm = 4000.0f;
        float outTorque = engine.outputTorque();
        CHECK(outTorque > 0.0f);
        CHECK(outTorque < 200.0f);

        // Full throttle at peak
        engine.throttle = 1.0f;
        engine.currentRpm = 7500.0f;
        CHECK_NEAR(engine.outputTorque(), 200.0f, 1.0f);

        // RPM update: clutch engaged, follows wheel
        fm::Transmission trans = fm::Transmission::makeDefault();
        engine.currentRpm = 800.0f;
        engine.update(0.1f, 100.0f, trans);
        // wheelRpm=100, effectiveRatio=12.25, engine RPM = 100 * 12.25 = 1225
        CHECK_NEAR(engine.currentRpm, 1225.0f, 5.0f);

        // Clutch disengaged: RPM decays toward idle
        engine.currentRpm = 6000.0f;
        trans.clutchEngaged = false;
        engine.update(0.1f, 100.0f, trans);
        CHECK(engine.currentRpm < 6000.0f);
        CHECK(engine.currentRpm > 800.0f);
    }

    // ===== Vehicle creation =====
    std::printf("\n-- Vehicle Creation --\n");
    {
        fm::PhysicsWorld world;
        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        CHECK(vehicle.wheelCount() == 4);
        CHECK(vehicle.chassisId() != 0);

        // Chassis properties
        fm::RigidBody* chassis = vehicle.chassis();
        CHECK(chassis != nullptr);
        CHECK_NEAR(chassis->mass, 150.0f, 0.001f);

        // Wheel properties
        CHECK_NEAR(vehicle.wheel(0).radius, 0.4f, 0.001f);
        CHECK_NEAR(vehicle.wheel(0).suspensionStiffness, 2000.0f, 0.001f);

        // Default gear
        CHECK(vehicle.currentGear() == 1);
    }

    // ===== Vehicle: falls onto ground =====
    std::printf("\n-- Vehicle: Fall to Ground --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it fall for several steps.
        for (int i = 0; i < 100; ++i) {
            vehicle.update(0.016f);
        }

        fm::RigidBody* chassis = vehicle.chassis();
        CHECK(chassis != nullptr);

        // Chassis should be near the ground (resting on wheels).
        // Chassis center height should be above ground (wheels + suspension).
        CHECK(chassis->position.y > 0.5f);
        CHECK(chassis->position.y < 2.5f);

        // At least some wheels should be in contact.
        int contacts = 0;
        for (std::size_t i = 0; i < vehicle.wheelCount(); ++i) {
            if (vehicle.wheel(i).inContact) ++contacts;
        }
        CHECK(contacts > 0);
    }

    // ===== Vehicle: drive forward =====
    std::printf("\n-- Vehicle: Drive Forward --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        config.differential = fm::DifferentialType::RearWheel;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it settle.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        // Apply throttle and update.
        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        // The vehicle should have moved forward (positive Z).
        float speed = vehicle.speed();
        CHECK(speed > 0.0f);
        fm::RigidBody* chassis = vehicle.chassis();
        CHECK(chassis->position.z > 0.5f);

        // Engine RPM should have increased.
        CHECK(vehicle.rpm() > 800.0f);
    }

    // ===== Vehicle: brake =====
    std::printf("\n-- Vehicle: Brake --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it settle.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        // Accelerate.
        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        float speedBefore = vehicle.speed();
        CHECK(speedBefore > 0.0f);

        // Brake hard.
        vehicle.setThrottle(0.0f);
        vehicle.setBrake(1.0f);
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        float speedAfter = vehicle.speed();
        CHECK(speedAfter < speedBefore);
        CHECK(speedAfter >= -0.5f);  // shouldn't go backwards significantly

        // Release brake.
        vehicle.setBrake(0.0f);
    }

    // ===== Vehicle: steering =====
    std::printf("\n-- Vehicle: Steering --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it settle.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        // Set steer angle and drive.
        vehicle.setSteer(0.3f);  // turn left
        vehicle.setThrottle(0.8f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        // Front wheels should have steer angle.
        CHECK_NEAR(vehicle.wheel(0).steerAngle, 0.3f, 0.001f);
        CHECK_NEAR(vehicle.wheel(1).steerAngle, 0.3f, 0.001f);

        // Rear wheels should not be steered.
        CHECK_NEAR(vehicle.wheel(2).steerAngle, 0.0f, 0.001f);
        CHECK_NEAR(vehicle.wheel(3).steerAngle, 0.0f, 0.001f);

        // Vehicle should have moved.
        fm::RigidBody* chassis = vehicle.chassis();
        CHECK(chassis->position.z > 0.0f);
    }

    // ===== Vehicle: gear shifting =====
    std::printf("\n-- Vehicle: Gear Shifting --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it settle.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        // Start in 1st gear.
        CHECK(vehicle.currentGear() == 1);

        // Shift to 3rd.
        vehicle.shiftGear(3);
        CHECK(vehicle.currentGear() == 3);

        // Shift to 5th.
        vehicle.shiftGear(5);
        CHECK(vehicle.currentGear() == 5);

        // Shift to reverse.
        vehicle.shiftGear(-1);
        CHECK(vehicle.currentGear() == -1);
    }

    // ===== Vehicle: reset =====
    std::printf("\n-- Vehicle: Reset --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it settle and move.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);
        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        fm::Vec3 movedPos = vehicle.chassis()->position;

        // Reset.
        vehicle.reset(fm::Vec3(0, 5, 0));

        fm::RigidBody* chassis = vehicle.chassis();
        CHECK_NEAR(chassis->position.x, 0.0f, 0.001f);
        CHECK_NEAR(chassis->position.y, 5.0f, 0.001f);
        CHECK_NEAR(chassis->position.z, 0.0f, 0.001f);
        CHECK_NEAR(chassis->velocity.x, 0.0f, 0.001f);
        CHECK_NEAR(chassis->velocity.z, 0.0f, 0.001f);

        // Wheels should be reset.
        for (std::size_t i = 0; i < vehicle.wheelCount(); ++i) {
            CHECK(!vehicle.wheel(i).inContact);
            CHECK_NEAR(vehicle.wheel(i).wheelRpm, 0.0f, 0.001f);
        }

        // Engine should be at idle.
        CHECK_NEAR(vehicle.rpm(), 800.0f, 1.0f);
        CHECK_NEAR(vehicle.engine().throttle, 0.0f, 0.001f);
    }

    // ===== Vehicle: four-wheel drive =====
    std::printf("\n-- Vehicle: Four-Wheel Drive --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        config.differential = fm::DifferentialType::FourWheel;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Let it settle.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        // All wheels should be driven (no direct way to check, but
        // the vehicle should accelerate well).
        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        CHECK(vehicle.speed() > 0.0f);
    }

    // ===== Vehicle: front-wheel drive =====
    std::printf("\n-- Vehicle: Front-Wheel Drive --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        config.differential = fm::DifferentialType::FrontWheel;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        CHECK(vehicle.speed() > 0.0f);
    }

    // ===== Vehicle: no wheel colliders =====
    std::printf("\n-- Vehicle: No Wheel Colliders --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        config.createWheelColliders = false;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        CHECK(vehicle.wheelCount() == 4);
        CHECK(!vehicle.wheel(0).hasCollider);

        // Should still work (raycast suspension only).
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);

        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        CHECK(vehicle.speed() > 0.0f);
    }

    // ===== Vehicle: custom config =====
    std::printf("\n-- Vehicle: Custom Config --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        config.chassisMass = 200.0f;
        config.chassisHalfExtents = fm::Vec3(2.0f, 0.6f, 4.0f);
        config.wheelRadius = 0.5f;
        config.suspensionStiffness = 3000.0f;
        config.suspensionDamping = 6.0f;
        config.engineMaxTorque = 300.0f;
        config.brakeStrength = 150.0f;
        config.rollingResistance = 1.0f;

        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        CHECK_NEAR(vehicle.chassis()->mass, 200.0f, 0.001f);
        CHECK_NEAR(vehicle.wheel(0).radius, 0.5f, 0.001f);
        CHECK_NEAR(vehicle.wheel(0).suspensionStiffness, 3000.0f, 0.001f);
        CHECK_NEAR(vehicle.engine().maxTorque, 300.0f, 0.001f);

        // Settle and drive.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);
        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        CHECK(vehicle.speed() > 0.0f);
    }

    // ===== Vehicle: throttle clamping =====
    std::printf("\n-- Vehicle: Throttle Clamping --\n");
    {
        fm::PhysicsWorld world;
        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        vehicle.setThrottle(2.0f);
        CHECK_NEAR(vehicle.engine().throttle, 1.0f, 0.001f);

        vehicle.setThrottle(-1.0f);
        CHECK_NEAR(vehicle.engine().throttle, 0.0f, 0.001f);

        vehicle.setThrottle(0.5f);
        CHECK_NEAR(vehicle.engine().throttle, 0.5f, 0.001f);
    }

    // ===== Vehicle: brake clamping =====
    std::printf("\n-- Vehicle: Brake Clamping --\n");
    {
        fm::PhysicsWorld world;
        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        vehicle.setBrake(2.0f);
        CHECK_NEAR(vehicle.wheel(0).brakeForce, 1.0f, 0.001f);

        vehicle.setBrake(-1.0f);
        CHECK_NEAR(vehicle.wheel(0).brakeForce, 0.0f, 0.001f);
    }

    // ===== Vehicle: wheel RPM =====
    std::printf("\n-- Vehicle: Wheel RPM --\n");
    {
        fm::PhysicsWorld world;
        createGround(world);

        fm::VehicleConfig config;
        fm::Vehicle vehicle(world, config, fm::Vec3(0, 2, 0));

        // Initially zero.
        CHECK_NEAR(vehicle.wheelRpm(0), 0.0f, 0.001f);

        // Settle and drive.
        for (int i = 0; i < 50; ++i)
            vehicle.update(0.016f);
        vehicle.setThrottle(1.0f);
        for (int i = 0; i < 100; ++i)
            vehicle.update(0.016f);

        // Wheel RPM should be positive (wheels spinning forward).
        CHECK(vehicle.wheelRpm(0) > 0.0f);

        // Out of range wheel.
        CHECK_NEAR(vehicle.wheelRpm(999), 0.0f, 0.001f);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
