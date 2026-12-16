// ============================================================================
// FM Engine — Soft Bodies & Cloth (Step 20)
// ----------------------------------------------------------------------------
// Position-Based Dynamics (PBD) soft bodies and cloth. PBD is stable and
// simple: particles are predicted with velocity, constrained to satisfy
// distance/shape constraints, then velocity is updated from the position
// change. Gravity and collisions with the physics world are supported.
//
// A Cloth is a grid of particles with distance constraints (a cloth mesh).
// A SoftBody is a set of particles with a volume/shape constraint.
// ============================================================================
#pragma once

#include <physics/Physics.h>

#include <vector>

namespace fm {

struct Particle {
    fm::Vec3 position{0, 0, 0};
    fm::Vec3 prevPosition{0, 0, 0};
    fm::Vec3 velocity{0, 0, 0};
    fm::Vec3 force{0, 0, 0};
    bool pinned = false;
    float mass = 1.0f;
    float invMass = 1.0f;
};

struct DistanceConstraint {
    int a = 0;
    int b = 0;
    float restLength = 0.0f;
};

// A PBD system: a set of particles + distance constraints.
class SoftBody {
public:
    explicit SoftBody(fm::Vec3 gravity = fm::Vec3(0, -9.81f, 0))
        : gravity_(gravity) {}

    void setGravity(fm::Vec3 g) { gravity_ = g; }

    size_t addParticle(const fm::Vec3& pos, float mass = 1.0f,
                       bool pinned = false) {
        Particle p;
        p.position = pos;
        p.prevPosition = pos;
        p.mass = mass;
        p.invMass = mass > 0.0f ? 1.0f / mass : 0.0f;
        p.pinned = pinned;
        particles_.push_back(p);
        return particles_.size() - 1;
    }

    void addConstraint(int a, int b, float restLength) {
        constraints_.push_back(DistanceConstraint{a, b, restLength});
    }

    Particle& particle(size_t i) { return particles_[i]; }
    const Particle& particle(size_t i) const { return particles_[i]; }
    size_t particleCount() const { return particles_.size(); }

    // Advance one PBD step.
    void step(float dt, int iterations = 4) {
        float dt2 = dt * dt;
        // 1. Apply forces + predict positions.
        for (auto& p : particles_) {
            if (p.pinned || p.invMass == 0.0f) continue;
            p.force += gravity_ * p.mass;
            p.velocity += p.force * p.invMass * dt;
            p.velocity *= 0.99f; // mild damping
            p.prevPosition = p.position;
            p.position += p.velocity * dt;
            p.force = fm::Vec3(0, 0, 0);
        }
        // 2. Solve constraints.
        for (int it = 0; it < iterations; ++it) {
            for (const auto& c : constraints_) {
                Particle& pa = particles_[c.a];
                Particle& pb = particles_[c.b];
                fm::Vec3 delta = pb.position - pa.position;
                float dist = delta.length();
                if (dist < 1e-9f) continue;
                float diff = (dist - c.restLength) / dist;
                float wA = pa.pinned ? 0.0f : pa.invMass;
                float wB = pb.pinned ? 0.0f : pb.invMass;
                float wSum = wA + wB;
                if (wSum <= 0.0f) continue;
                fm::Vec3 correction = delta * (diff / wSum);
                if (!pa.pinned) pa.position += correction * wA;
                if (!pb.pinned) pb.position -= correction * wB;
            }
        }
        // 3. Update velocities from position change.
        for (auto& p : particles_) {
            if (p.pinned || p.invMass == 0.0f) continue;
            p.velocity = (p.position - p.prevPosition) / dt;
        }
    }

    // Collide particles against a physics world (treat each as a small
    // sphere). Keeps cloth/soft bodies from sinking through solids.
    void collideWithWorld(PhysicsWorld& world, float particleRadius = 0.05f) {
        for (auto& p : particles_) {
            if (p.pinned) continue;
            RayHit hit = world.raycast(p.position, fm::Vec3(0, -1, 0),
                                       particleRadius + 0.02f);
            if (hit.hit && hit.point.y > p.position.y - particleRadius) {
                p.position.y = hit.point.y + particleRadius;
            }
        }
    }

private:
    std::vector<Particle> particles_;
    std::vector<DistanceConstraint> constraints_;
    fm::Vec3 gravity_;
};

// Build a cloth grid: rows x cols particles, rest-length constraints along
// both axes. Returns the SoftBody. Origin is the top-left corner; the cloth
// extends along +X (width) and -Y (height, downward).
inline SoftBody makeCloth(int rows, int cols, float spacing,
                          const fm::Vec3& origin) {
    SoftBody cloth;
    int index = 0;
    auto idx = [&](int r, int c) { return r * cols + c; };
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            fm::Vec3 pos = origin +
                           fm::Vec3(c * spacing, -r * spacing, 0.0f);
            bool pinned = (r == 0 && (c % (std::max(1, cols / 4)) == 0));
            cloth.addParticle(pos, 1.0f, pinned);
            ++index;
        }
    }
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            if (c + 1 < cols)
                cloth.addConstraint(idx(r, c), idx(r, c + 1), spacing);
            if (r + 1 < rows)
                cloth.addConstraint(idx(r, c), idx(r + 1, c), spacing);
        }
    }
    return cloth;
}

} // namespace fm
