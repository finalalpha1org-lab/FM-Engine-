// ============================================================================
// FM Engine — Hair / Fur Strand System (Step 28u)
// ----------------------------------------------------------------------------
// A hair and fur strand system using Verlet integration and distance
// constraints. Hair strands are modeled as a series of segments (control
// points) bound at the root, simulated with Verlet integration under
// gravity and wind, and constrained to maintain segment lengths and
// optional bending stiffness. The system supports anisotropic shading
// for realistic hair appearance.
//
//   * StrandConfig — system configuration: gravity, wind, damping,
//     constraint iterations, segment count, stiffness.
//   * StrandSegment — a single segment (control point) with position,
//     previous position, and root flag.
//   * Strand — a hair strand: a sequence of segments with rest lengths,
//     bending constraints, and material properties.
//   * HairMaterial — per-strand shading properties: color, anisotropy,
//     roughness, opacity, shadow.
//   * StrandSimulation — Verlet integration + constraint solving for
//     a single strand.
//   * HairSystem — manages multiple strands, root binding, simulation
//     update, and strand access.
//   * HairStats — simulation statistics.
//
// The simulation:
//   1. Verlet integration: pos += (pos - prevPos) * damping + accel * dt^2
//   2. Distance constraints: pull segments toward rest length.
//   3. Bending constraints: resist sharp bends between adjacent segments.
//   4. Root binding: root segments stay fixed.
//
// Ported from standard hair simulation techniques (MIT licensed refs).
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <cstdint>
#include <cstddef>
#include <cmath>
#include <vector>
#include <algorithm>

namespace fm {

// ============================================================================
// StrandConfig — system configuration
// ============================================================================

struct StrandConfig {
    Vec3 gravity{0.0f, -9.81f, 0.0f};  // gravitational acceleration
    Vec3 wind{0.0f, 0.0f, 0.0f};       // wind force
    float damping = 0.98f;             // velocity damping [0, 1]
    int constraintIterations = 3;      // constraint solver iterations
    int defaultSegments = 8;           // default segment count per strand
    float defaultSegmentLength = 0.1f; // default rest length per segment
    float bendingStiffness = 0.5f;     // bending constraint strength [0, 1]
    float gravityStiffness = 1.0f;     // gravity multiplier
    float windStiffness = 1.0f;        // wind multiplier
    bool enableBending = true;         // enable bending constraints
    bool enableWind = true;            // enable wind forces
    bool enableGravity = true;         // enable gravity
};

// ============================================================================
// HairMaterial — per-strand shading properties
// ============================================================================

struct HairMaterial {
    Vec3 color{0.4f, 0.3f, 0.2f};  // hair color (brown)
    float anisotropy = 0.5f;        // anisotropy [0, 1] (0 = isotropic, 1 = strong)
    float roughness = 0.3f;         // surface roughness [0, 1]
    float opacity = 1.0f;           // strand opacity [0, 1]
    float shadowStrength = 0.5f;    // shadow opacity [0, 1]
    float highlightStrength = 0.3f; // highlight intensity [0, 1]
    bool enabled = true;            // enable this strand
};

// ============================================================================
// StrandSegment — a single control point in a strand
// ============================================================================

struct StrandSegment {
    Vec3 position{0.0f, 0.0f, 0.0f};    // current position
    Vec3 prevPosition{0.0f, 0.0f, 0.0f}; // previous position (for Verlet)
    bool isRoot = false;                 // root segment (fixed)
    float restLength = 0.1f;             // rest length to next segment
    float invMass = 1.0f;                // inverse mass (0 = pinned)
};

// ============================================================================
// Strand — a hair strand
// ============================================================================

class Strand {
public:
    explicit Strand(int segmentCount = 8, float segmentLength = 0.1f) {
        resize(segmentCount, segmentLength);
    }

    // Resize the strand to the given number of segments.
    void resize(int segmentCount, float segmentLength) {
        segments_.clear();
        if (segmentCount < 1) segmentCount = 1;
        for (int i = 0; i < segmentCount; ++i) {
            StrandSegment seg;
            seg.position = Vec3(0.0f, -i * segmentLength, 0.0f);
            seg.prevPosition = seg.position;
            seg.isRoot = (i == 0);
            seg.restLength = segmentLength;
            seg.invMass = (i == 0) ? 0.0f : 1.0f;
            segments_.push_back(seg);
        }
    }

    int segmentCount() const { return static_cast<int>(segments_.size()); }
    std::vector<StrandSegment>& segments() { return segments_; }
    const std::vector<StrandSegment>& segments() const { return segments_; }
    StrandSegment& segment(int index) { return segments_[index]; }
    const StrandSegment& segment(int index) const { return segments_[index]; }

    // Get the root position.
    Vec3 rootPosition() const {
        if (segments_.empty()) return Vec3(0, 0, 0);
        return segments_[0].position;
    }

    // Get the end (tip) position.
    Vec3 tipPosition() const {
        if (segments_.empty()) return Vec3(0, 0, 0);
        return segments_.back().position;
    }

    // Set the root position, translating the entire strand.
    void setRootPosition(const Vec3& pos) {
        if (segments_.empty()) return;
        Vec3 delta = pos - segments_[0].position;
        for (auto& seg : segments_) {
            seg.position += delta;
            seg.prevPosition += delta;
        }
    }

    // Set the rest length of all segments.
    void setSegmentLength(float length) {
        for (auto& seg : segments_)
            seg.restLength = length;
    }

    // Get the total strand length.
    float totalLength() const {
        float total = 0.0f;
        for (std::size_t i = 0; i + 1 < segments_.size(); ++i) {
            Vec3 dir = segments_[i + 1].position - segments_[i].position;
            total += dir.length();
        }
        return total;
    }

    // Get the strand direction (from root to tip).
    Vec3 direction() const {
        if (segments_.size() < 2) return Vec3(0, -1, 0);
        Vec3 dir = segments_.back().position - segments_[0].position;
        float len = dir.length();
        if (len > 0.001f)
            return dir / len;
        return Vec3(0, -1, 0);
    }

    // Check if the strand is valid (at least 2 segments).
    bool valid() const { return segments_.size() >= 2; }

    // Material.
    HairMaterial material;

private:
    std::vector<StrandSegment> segments_;
};

// ============================================================================
// HairStats — simulation statistics
// ============================================================================

struct HairStats {
    int strandCount = 0;         // number of strands
    int totalSegments = 0;       // total segments across all strands
    int simulationSteps = 0;     // number of simulation steps
    float maxStrandLength = 0.0f;  // maximum strand length observed
    float minStrandLength = 0.0f;  // minimum strand length observed
};

// ============================================================================
// StrandSimulation — Verlet integration + constraints for a single strand
// ============================================================================

class StrandSimulation {
public:
    explicit StrandSimulation(const StrandConfig& config = {})
        : config_(config) {}

    const StrandConfig& config() const { return config_; }
    void setConfig(const StrandConfig& c) { config_ = c; }

    // Simulate a single strand for one time step.
    // Applies Verlet integration, distance constraints, and bending
    // constraints.
    void simulate(Strand& strand, float dt) {
        auto& segs = strand.segments();
        int n = strand.segmentCount();
        if (n < 2) return;

        // 1. Verlet integration.
        float dt2 = dt * dt;
        Vec3 accel = Vec3(0.0f, 0.0f, 0.0f);

        if (config_.enableGravity) {
            accel = accel + config_.gravity * config_.gravityStiffness;
        }
        if (config_.enableWind) {
            accel = accel + config_.wind * config_.windStiffness;
        }

        for (int i = 0; i < n; ++i) {
            if (segs[i].isRoot) continue;

            Vec3 velocity = segs[i].position - segs[i].prevPosition;
            velocity = velocity * config_.damping;

            Vec3 newPos = segs[i].position + velocity + accel * dt2;
            segs[i].prevPosition = segs[i].position;
            segs[i].position = newPos;
        }

        // 2. Distance constraints (maintain segment lengths).
        for (int iter = 0; iter < config_.constraintIterations; ++iter) {
            for (int i = 0; i + 1 < n; ++i) {
                Vec3 dir = segs[i + 1].position - segs[i].position;
                float currentLen = dir.length();
                if (currentLen < 0.001f) continue;

                float restLen = segs[i].restLength;
                float diff = (currentLen - restLen) / currentLen;

                Vec3 correction = dir * diff * 0.5f;

                if (!segs[i].isRoot && segs[i].invMass > 0.0f) {
                    segs[i].position = segs[i].position + correction;
                }
                if (!segs[i + 1].isRoot && segs[i + 1].invMass > 0.0f) {
                    segs[i + 1].position = segs[i + 1].position - correction;
                }
            }

            // 3. Bending constraints (resist sharp bends).
            //    Pull the middle segment toward the midpoint of its
            //    neighbors — this straightens the strand.
            if (config_.enableBending && config_.bendingStiffness > 0.0f) {
                for (int i = 0; i + 2 < n; ++i) {
                    if (segs[i + 1].isRoot) continue;

                    // Midpoint of the two outer segments.
                    Vec3 mid = (segs[i].position + segs[i + 2].position) * 0.5f;

                    // Direction from middle segment to midpoint.
                    Vec3 correction = mid - segs[i + 1].position;
                    correction = correction * config_.bendingStiffness;

                    segs[i + 1].position += correction;
                }
            }
        }
    }

    // Compute the strand direction at a given segment index.
    static Vec3 segmentDirection(const Strand& strand, int index) {
        const auto& segs = strand.segments();
        if (index + 1 >= static_cast<int>(segs.size()))
            return Vec3(0, -1, 0);
        Vec3 dir = segs[index + 1].position - segs[index].position;
        float len = dir.length();
        if (len > 0.001f)
            return dir / len;
        return Vec3(0, -1, 0);
    }

    // Compute the tangent vector for shading (average of adjacent segments).
    static Vec3 tangentAt(const Strand& strand, int index) {
        int n = strand.segmentCount();
        if (index <= 0)
            return segmentDirection(strand, 0);
        if (index >= n - 1)
            return segmentDirection(strand, n - 2);

        Vec3 dir1 = segmentDirection(strand, index - 1);
        Vec3 dir2 = segmentDirection(strand, index);
        return (dir1 + dir2).normalized();
    }

private:
    StrandConfig config_;
};

// ============================================================================
// HairSystem — manages multiple strands and simulation
// ============================================================================

class HairSystem {
public:
    explicit HairSystem(const StrandConfig& config = {})
        : config_(config), sim_(config) {}

    const StrandConfig& config() const { return config_; }
    void setConfig(const StrandConfig& c) {
        config_ = c;
        sim_.setConfig(c);
    }

    // Add a strand to the system.
    int addStrand(const Strand& strand) {
        strands_.push_back(strand);
        updateStats();
        return static_cast<int>(strands_.size()) - 1;
    }

    // Add a strand with a given root position and segment count.
    int addStrand(const Vec3& rootPos, int segmentCount,
                  float segmentLength = 0.1f,
                  const HairMaterial& material = HairMaterial{}) {
        Strand s(segmentCount, segmentLength);
        s.setRootPosition(rootPos);
        s.material = material;
        strands_.push_back(s);
        updateStats();
        return static_cast<int>(strands_.size()) - 1;
    }

    void removeStrand(int index) {
        if (index >= 0 && index < static_cast<int>(strands_.size())) {
            strands_.erase(strands_.begin() + index);
            updateStats();
        }
    }

    void clearStrands() {
        strands_.clear();
        updateStats();
    }

    int strandCount() const { return static_cast<int>(strands_.size()); }
    Strand& strand(int index) { return strands_[index]; }
    const Strand& strand(int index) const { return strands_[index]; }
    const std::vector<Strand>& strands() const { return strands_; }

    // Simulate all strands for one time step.
    void simulate(float dt) {
        for (auto& s : strands_) {
            sim_.simulate(s, dt);
        }
        stats_.simulationSteps++;
    }

    // Set wind for all strands.
    void setWind(const Vec3& wind) {
        config_.wind = wind;
        sim_.setConfig(config_);
    }

    // Set gravity for all strands.
    void setGravity(const Vec3& gravity) {
        config_.gravity = gravity;
        sim_.setConfig(config_);
    }

    // Get the simulation.
    const StrandSimulation& simulation() const { return sim_; }

    // Compute the tangent at a given strand and segment.
    Vec3 tangentAt(int strandIndex, int segmentIndex) const {
        if (strandIndex < 0 || strandIndex >= strandCount())
            return Vec3(0, -1, 0);
        return StrandSimulation::tangentAt(strands_[strandIndex], segmentIndex);
    }

    // Compute the total length of all strands.
    float totalLength() const {
        float total = 0.0f;
        for (const auto& s : strands_)
            total += s.totalLength();
        return total;
    }

    // Get stats.
    const HairStats& stats() const { return stats_; }

    // Reset stats.
    void resetStats() {
        stats_.strandCount = static_cast<int>(strands_.size());
        stats_.totalSegments = 0;
        for (const auto& s : strands_)
            stats_.totalSegments += s.segmentCount();
        stats_.simulationSteps = 0;
        stats_.maxStrandLength = 0.0f;
        stats_.minStrandLength = 0.0f;
    }

private:
    void updateStats() {
        stats_.strandCount = static_cast<int>(strands_.size());
        stats_.totalSegments = 0;
        stats_.maxStrandLength = 0.0f;
        stats_.minStrandLength = 1e9f;
        for (const auto& s : strands_) {
            stats_.totalSegments += s.segmentCount();
            float len = s.totalLength();
            if (len > stats_.maxStrandLength)
                stats_.maxStrandLength = len;
            if (len < stats_.minStrandLength && len > 0.0f)
                stats_.minStrandLength = len;
        }
        if (stats_.minStrandLength > 1e8f)
            stats_.minStrandLength = 0.0f;
    }

    StrandConfig config_;
    StrandSimulation sim_;
    std::vector<Strand> strands_;
    HairStats stats_;
};

} // namespace fm
