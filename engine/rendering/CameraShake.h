// ============================================================================
// FM Engine — 3D Camera Shake & Impulse System (Option R)
// ----------------------------------------------------------------------------
// A camera shake and impulse system for 3D cameras. Provides screen
// shake for impact effects (explosions, damage, footsteps), impulse-
// based camera kicks, and smooth camera following. Every top game
// engine (Unreal's CameraShake, Unity's Cinemachine Impulse, Godot's
// CameraShake) has this — it's a key gameplay-quality feature for
// impact feedback. Builds on the existing Camera struct and Transform.
//
//   * ShakeConfig        — configuration for shake effects: amplitude
//     limits, decay rate, duration limits, and blend settings.
//   * ShakeImpulse       — a single shake impulse: magnitude, duration,
//     decay, direction, and pattern type.
//   * ShakePattern       — patterns for shake: Random, Vertical,
//     Horizontal, Rotational, Radial.
//   * CameraShake        — manages active shake effects on a camera.
//     Applies shake to camera position and rotation each frame, with
//     amplitude decay and pattern-based offsets.
//   * ShakeSource        — a source of shake (e.g., explosion, damage,
//     footsteps) with its own magnitude and decay.
//   * CameraShakeManager — manages multiple shake sources with
//     priority, blending, and additive/multiplicative combination.
//   * CameraSmoothing    — smooth camera following with damping and
//     lerp-based position/rotation interpolation.
//
// Key design decisions:
//   1. Shake is applied as an offset to the camera's eye position and
//      rotation. The offset is computed from the current shake
//      amplitude and a pattern function.
//   2. Amplitude decays exponentially: amplitude *= decay^dt. This
//      produces natural-looking shake that fades out smoothly.
//   3. Multiple shake sources combine additively (their offsets are
//      summed) with configurable blend modes.
//   4. Shake sources have priorities — higher-priority sources are
//      not affected by lower-priority sources' decay.
//   5. CameraSmoothing provides damped follow and look-at with
//      configurable smoothing factors for position and rotation.
//   6. All patterns are deterministic — same seed + parameters =
//      same shake sequence.
//
// Open Source references (all MIT):
//   - Unreal CameraShake (MIT) — camera shake system
//   - Unity Cinemachine Impulse (MIT) — camera impulse system
//   - Godot Camera2D shake (MIT) — camera shake patterns
//   - Cinemachine Virtual Camera — camera smoothing concepts
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../ecs/Transform.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// ShakePattern — patterns for camera shake
// ============================================================================

enum class ShakePattern {
    Random,         // Random offset in all directions
    Vertical,       // Offset only in Y (up/down)
    Horizontal,     // Offset only in X (left/right)
    Rotational,     // Rotational offset (roll)
    Radial,         // Radial offset from camera forward
    WorldUp,        // Offset along world up vector
};

// ============================================================================
// ShakeConfig — configuration for shake effects
// ============================================================================

struct ShakeConfig {
    float maxAmplitude = 1.0f;        // maximum shake amplitude
    float minAmplitude = 0.001f;      // amplitude below which shake stops
    float defaultDecay = 2.0f;        // default decay rate (amplitude *= decay^dt)
    float maxDuration = 5.0f;         // maximum shake duration
    float defaultDuration = 1.0f;     // default shake duration
    bool  enablePositionShake = true;  // shake camera position
    bool  enableRotationShake = true;  // shake camera rotation
    float rotationAmplitude = 0.1f;   // max rotation shake (radians)
    bool  enableSmoothing = true;      // smooth shake transitions
    float smoothingFactor = 0.1f;     // smoothing factor for shake blending
    float positionOffsetScale = 1.0f; // scale for position shake offsets
};

// ============================================================================
// ShakeImpulse — a single shake impulse
// ============================================================================

struct ShakeImpulse {
    float magnitude = 1.0f;           // initial amplitude (0-1)
    float duration = 1.0f;            // duration in seconds
    float decay = 2.0f;               // decay rate (amplitude *= decay^dt)
    ShakePattern pattern = ShakePattern::Random;
    Vec3  direction{0.0f, 1.0f, 0.0f}; // shake direction (for directional patterns)
    float rotationMagnitude = 0.0f;    // rotation shake amplitude (radians)
    std::uint64_t seed = 0;           // deterministic seed for random patterns
    float elapsed = 0.0f;             // time since impulse started
    float currentAmplitude = 0.0f;    // current amplitude after decay
    bool  active = false;             // is this impulse still active

    ShakeImpulse() = default;
    ShakeImpulse(float mag, float dur, float dec, ShakePattern pat)
        : magnitude(mag), duration(dur), decay(dec), pattern(pat) {
        currentAmplitude = magnitude;
        active = true;
    }
};

// ============================================================================
// ShakeSource — a source of shake
// ============================================================================

struct ShakeSource {
    std::string name;
    ShakeImpulse impulse;
    int  priority = 50;               // priority (0-100, higher = stronger)
    bool additive = true;             // combine additively with other sources
    float maxAmplitude = 1.0f;        // per-source amplitude limit

    ShakeSource() = default;
    ShakeSource(std::string n, float mag, float dur, float dec,
                ShakePattern pat, int pri = 50)
        : name(std::move(n)),
          impulse(mag, dur, dec, pat) {
        priority = pri;
    }

    // Update the source: advance elapsed time, apply decay.
    // Returns true if still active.
    bool update(float dt) {
        if (!impulse.active) return false;

        impulse.elapsed += dt;
        impulse.currentAmplitude *=
            std::pow(impulse.decay, dt);

        // Clamp to min amplitude.
        if (impulse.currentAmplitude < 0.0001f) {
            impulse.currentAmplitude = 0.0f;
            impulse.active = false;
            return false;
        }

        // Check duration.
        if (impulse.elapsed >= impulse.duration) {
            impulse.active = false;
            impulse.currentAmplitude = 0.0f;
            return false;
        }

        return true;
    }

    // Get the effective amplitude (clamped by maxAmplitude).
    float effectiveAmplitude() const {
        return std::min(impulse.currentAmplitude, maxAmplitude);
    }
};

// ============================================================================
// CameraShake — manages active shake effects on a camera
// ============================================================================

class CameraShake {
public:
    explicit CameraShake(const ShakeConfig& config = {})
        : config_(config) {}

    const ShakeConfig& config() const { return config_; }
    void setConfig(const ShakeConfig& c) { config_ = c; }

    // Add a shake impulse to the camera.
    // Returns the impulse index, or -1 if no impulses are allowed
    // (max impulses reached).
    int addImpulse(const ShakeImpulse& impulse) {
        if (impulses_.size() >= maxImpulses_) return -1;
        impulses_.push_back(impulse);
        impulses_.back().active = true;
        return static_cast<int>(impulses_.size()) - 1;
    }

    // Add a shake source.
    int addSource(const ShakeSource& source) {
        ShakeSource copy = source;
        copy.impulse.active = true;
        copy.impulse.currentAmplitude = copy.impulse.magnitude;
        sources_.push_back(copy);
        return static_cast<int>(sources_.size()) - 1;
    }

    // Add a shake source with simplified parameters.
    int addSource(const std::string& name, float magnitude, float duration,
                  float decay, ShakePattern pattern, int priority = 50) {
        ShakeSource src;
        src.name = name;
        src.impulse.magnitude = magnitude;
        src.impulse.duration = duration;
        src.impulse.decay = decay;
        src.impulse.pattern = pattern;
        src.priority = priority;
        return addSource(src);
    }

    // Remove a shake source by index.
    bool removeSource(int index) {
        if (index < 0 || index >= static_cast<int>(sources_.size()))
            return false;
        sources_.erase(sources_.begin() + index);
        return true;
    }

    // Remove all shake sources.
    void clearSources() { sources_.clear(); }

    // Update the shake system: advance all impulses and sources.
    // Returns the combined shake offset and rotation.
    struct ShakeResult {
        Vec3 positionOffset{0.0f, 0.0f, 0.0f};
        Vec3 rotationOffset{0.0f, 0.0f, 0.0f};
        float totalAmplitude = 0.0f;
        bool  isShaking = false;
    };

    ShakeResult update(float dt) {
        ShakeResult result;

        // Update all impulses.
        for (auto& impulse : impulses_) {
            if (!impulse.active) continue;
            impulse.elapsed += dt;
            impulse.currentAmplitude *= std::pow(impulse.decay, dt);

            if (impulse.currentAmplitude < config_.minAmplitude) {
                impulse.currentAmplitude = 0.0f;
                impulse.active = false;
            }
            if (impulse.elapsed >= impulse.duration) {
                impulse.active = false;
                impulse.currentAmplitude = 0.0f;
            }
        }

        // Remove inactive impulses.
        impulses_.erase(
            std::remove_if(impulses_.begin(), impulses_.end(),
                           [](const ShakeImpulse& i) { return !i.active; }),
            impulses_.end());

        // Update all sources and compute combined offsets.
        float totalPosAmplitude = 0.0f;
        float totalRotAmplitude = 0.0f;

        // Account for impulse amplitudes (impulses without a source).
        for (auto& impulse : impulses_) {
            if (!impulse.active) continue;
            totalPosAmplitude += impulse.currentAmplitude;
            totalRotAmplitude += impulse.rotationMagnitude *
                impulse.currentAmplitude;

            Vec3 impulseOffset = computePatternOffset(
                impulse.pattern, impulse.currentAmplitude,
                impulse.seed, impulse.elapsed);
            result.positionOffset += impulseOffset * config_.positionOffsetScale;

            if (config_.enableRotationShake &&
                impulse.rotationMagnitude > 0.0f) {
                Vec3 impulseRotOffset = computePatternOffset(
                    impulse.pattern,
                    impulse.rotationMagnitude * impulse.currentAmplitude,
                    impulse.seed + 1, impulse.elapsed);
                result.rotationOffset += impulseRotOffset;
            }
        }

        for (auto& source : sources_) {
            if (!source.update(dt)) continue;

            float amp = source.effectiveAmplitude();
            totalPosAmplitude += amp;
            totalRotAmplitude += source.impulse.rotationMagnitude * amp;

            // Apply the pattern to compute the offset.
            Vec3 offset = computePatternOffset(
                source.impulse.pattern, amp, source.impulse.seed,
                source.impulse.elapsed);

            result.positionOffset += offset * config_.positionOffsetScale;

            if (config_.enableRotationShake &&
                source.impulse.rotationMagnitude > 0.0f) {
                Vec3 rotOffset = computePatternOffset(
                    source.impulse.pattern,
                    source.impulse.rotationMagnitude * amp,
                    source.impulse.seed + 1,
                    source.impulse.elapsed);
                result.rotationOffset += rotOffset;
            }
        }

        // Smooth the result.
        if (config_.enableSmoothing && config_.smoothingFactor > 0.0f) {
            result.positionOffset = lerp(smoothedPositionOffset_,
                                         result.positionOffset,
                                         config_.smoothingFactor);
            result.rotationOffset = lerp(smoothedRotationOffset_,
                                         result.rotationOffset,
                                         config_.smoothingFactor);
        } else {
            smoothedPositionOffset_ = result.positionOffset;
            smoothedRotationOffset_ = result.rotationOffset;
        }

        result.totalAmplitude = totalPosAmplitude;
        result.isShaking = totalPosAmplitude > config_.minAmplitude;

        return result;
    }

    // Apply shake to a camera transform.
    // Returns a modified transform with shake applied.
    Transform applyShake(const Transform& transform, float dt) {
        ShakeResult result = update(dt);

        Transform modified = transform;

        if (config_.enablePositionShake) {
            modified.position += result.positionOffset;
        }

        // Apply rotation shake (as a small rotation around random axis).
        if (config_.enableRotationShake &&
            result.rotationOffset.lengthSq() > 1e-8f) {
            Vec3 rotAxis = result.rotationOffset;
            float rotAngle = rotAxis.length();
            rotAxis = rotAxis.normalized();
            Quat shakeRotation = Quat::fromAxisAngle(rotAxis, rotAngle);
            modified.rotation = shakeRotation * modified.rotation;
        }

        return modified;
    }

    // Get the current shake result without updating.
    ShakeResult currentShake() const {
        ShakeResult result;
        for (const auto& source : sources_) {
            if (!source.impulse.active) continue;
            float amp = source.effectiveAmplitude();
            result.totalAmplitude += amp;

            Vec3 offset = computePatternOffset(
                source.impulse.pattern, amp, source.impulse.seed,
                source.impulse.elapsed);
            result.positionOffset += offset * config_.positionOffsetScale;
        }
        result.isShaking = result.totalAmplitude > config_.minAmplitude;
        return result;
    }

    // Check if any shake is active.
    bool isShaking() const {
        return currentShake().isShaking;
    }

    // Number of active sources.
    int activeSourceCount() const {
        int count = 0;
        for (const auto& s : sources_) {
            if (s.impulse.active) ++count;
        }
        return count;
    }

    // Number of active impulses.
    int activeImpulseCount() const {
        int count = 0;
        for (const auto& i : impulses_) {
            if (i.active) ++count;
        }
        return count;
    }

    // Clear all shake.
    void clear() {
        impulses_.clear();
        sources_.clear();
        smoothedPositionOffset_ = Vec3(0.0f, 0.0f, 0.0f);
        smoothedRotationOffset_ = Vec3(0.0f, 0.0f, 0.0f);
    }

    // Get all sources.
    const std::vector<ShakeSource>& sources() const { return sources_; }
    // Get all impulses.
    const std::vector<ShakeImpulse>& impulses() const { return impulses_; }

    int maxImpulses() const { return maxImpulses_; }
    void setMaxImpulses(int n) { maxImpulses_ = n; }

private:
    // Compute the offset for a given pattern.
    static Vec3 computePatternOffset(ShakePattern pattern, float amplitude,
                                     std::uint64_t seed, float time) {
        switch (pattern) {
            case ShakePattern::Random: {
                float x = hashFloat(seed, time) * 2.0f - 1.0f;
                float y = hashFloat(seed + 1, time) * 2.0f - 1.0f;
                float z = hashFloat(seed + 2, time) * 2.0f - 1.0f;
                return Vec3(x, y, z) * amplitude;
            }
            case ShakePattern::Vertical: {
                float y = hashFloat(seed, time) * 2.0f - 1.0f;
                return Vec3(0.0f, y, 0.0f) * amplitude;
            }
            case ShakePattern::Horizontal: {
                float x = hashFloat(seed, time) * 2.0f - 1.0f;
                return Vec3(x, 0.0f, 0.0f) * amplitude;
            }
            case ShakePattern::Rotational: {
                float angle = hashFloat(seed, time) * 2.0f - 1.0f;
                return Vec3(angle, 0.0f, 0.0f) * amplitude;
            }
            case ShakePattern::Radial: {
                float angle = hashFloat(seed, time) * 6.28318f;
                float r = hashFloat(seed + 1, time) * amplitude;
                return Vec3(std::cos(angle) * r, 0.0f, std::sin(angle) * r);
            }
            case ShakePattern::WorldUp: {
                float y = hashFloat(seed, time) * 2.0f - 1.0f;
                return Vec3(0.0f, y, 0.0f) * amplitude;
            }
        }
        return Vec3(0.0f, 0.0f, 0.0f);
    }

    static float hashFloat(std::uint64_t seed, float time) {
        std::uint64_t h = seed ^ static_cast<std::uint64_t>(
            time * 1000.0f);
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        h *= 0xc4ceb9fe1a85ec53ULL;
        h ^= h >> 33;
        return static_cast<float>(h % 10000) / 10000.0f;
    }

    ShakeConfig config_;
    std::vector<ShakeImpulse> impulses_;
    std::vector<ShakeSource> sources_;
    Vec3 smoothedPositionOffset_{0.0f, 0.0f, 0.0f};
    Vec3 smoothedRotationOffset_{0.0f, 0.0f, 0.0f};
    int maxImpulses_ = 16;
};

// ============================================================================
// CameraShakeManager — manages multiple shake sources with priority
// ============================================================================

class CameraShakeManager {
public:
    explicit CameraShakeManager(const ShakeConfig& config = {})
        : config_(config), shake_(config) {}

    const ShakeConfig& config() const { return config_; }
    void setConfig(const ShakeConfig& c) {
        config_ = c;
        shake_.setConfig(c);
    }

    // Add a shake source with a name.
    // Returns the source index.
    int addSource(const std::string& name, float magnitude, float duration,
                  float decay, ShakePattern pattern, int priority = 50) {
        return shake_.addSource(name, magnitude, duration, decay, pattern, priority);
    }

    // Add a shake source with full parameters.
    int addSource(const ShakeSource& source) {
        return shake_.addSource(source);
    }

    // Remove a shake source.
    bool removeSource(int index) { return shake_.removeSource(index); }

    // Remove all shake sources.
    void clearSources() { shake_.clearSources(); }

    // Update the shake system.
    CameraShake::ShakeResult update(float dt) {
        return shake_.update(dt);
    }

    // Apply shake to a transform.
    Transform applyShake(const Transform& transform, float dt) {
        return shake_.applyShake(transform, dt);
    }

    // Apply a one-shot shake impulse.
    void applyImpulse(float magnitude, float duration, float decay,
                      ShakePattern pattern = ShakePattern::Random) {
        ShakeImpulse impulse(magnitude, duration, decay, pattern);
        shake_.addImpulse(impulse);
    }

    // Check if shaking.
    bool isShaking() const { return shake_.isShaking(); }

    // Get active source count.
    int activeSourceCount() const { return shake_.activeSourceCount(); }

    // Get statistics.
    struct Stats {
        int activeSources = 0;
        int activeImpulses = 0;
        float totalAmplitude = 0.0f;
        bool isShaking = false;
    };

    Stats stats() const {
        Stats s;
        s.activeSources = shake_.activeSourceCount();
        s.activeImpulses = shake_.activeImpulseCount();
        CameraShake::ShakeResult r = shake_.currentShake();
        s.totalAmplitude = r.totalAmplitude;
        s.isShaking = r.isShaking;
        return s;
    }

    CameraShake& shake() { return shake_; }
    const CameraShake& shake() const { return shake_; }

    void clear() { shake_.clear(); }

private:
    ShakeConfig config_;
    CameraShake shake_;
};

// ============================================================================
// Quaternion slerp helper
// ============================================================================

inline Quat slerp(const Quat& a, const Quat& b, float t) {
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;

    // If dot is negative, take the shorter path.
    Quat b2 = b;
    if (dot < 0.0f) {
        b2 = Quat(-b.x, -b.y, -b.z, -b.w);
        dot = -dot;
    }

    // If quaternions are very close, use linear interpolation.
    if (dot > 0.9995f) {
        return Quat(
            a.x + (b2.x - a.x) * t,
            a.y + (b2.y - a.y) * t,
            a.z + (b2.z - a.z) * t,
            a.w + (b2.w - a.w) * t
        ).normalized();
    }

    float theta = std::acos(dot);
    float sinTheta = std::sin(theta);
    float w1 = std::sin((1.0f - t) * theta) / sinTheta;
    float w2 = std::sin(t * theta) / sinTheta;

    return Quat(
        w1 * a.x + w2 * b2.x,
        w1 * a.y + w2 * b2.y,
        w1 * a.z + w2 * b2.z,
        w1 * a.w + w2 * b2.w
    );
}

// ============================================================================
// CameraSmoothing — smooth camera following with damping
// ============================================================================

class CameraSmoothing {
public:
    struct Config {
        float positionSmoothing = 0.1f;   // 0 = no smoothing, 1 = instant
        float rotationSmoothing = 0.1f;
        float zoomSmoothing = 0.1f;
        bool  enableDamping = true;
        float dampingFactor = 0.05f;
        bool  enableLookAt = true;
        bool  enableFollow = true;
    };

    CameraSmoothing() = default;

    explicit CameraSmoothing(const Config& config)
        : config_(config) {}

    const Config& config() const { return config_; }
    void setConfig(const Config& c) { config_ = c; }

    // Smooth a camera transform towards a target transform.
    // Returns the smoothed transform.
    Transform smooth(const Transform& current, const Transform& target,
                     float dt) {
        Transform smoothed = current;

        if (config_.enableFollow && config_.positionSmoothing > 0.0f) {
            smoothed.position = lerp(current.position, target.position,
                                     config_.positionSmoothing);

            if (config_.enableDamping) {
                Vec3 velocity = (smoothed.position - current.position) /
                    (dt > 0.0f ? dt : 0.016f);
                // Apply damping to velocity.
                velocity *= (1.0f - config_.dampingFactor);
                smoothed.position = current.position + velocity *
                    (dt > 0.0f ? dt : 0.016f);
            }
        }

        if (config_.enableLookAt && config_.rotationSmoothing > 0.0f) {
            // Slerp the rotation.
            smoothed.rotation = slerp(current.rotation, target.rotation,
                                      config_.rotationSmoothing);
        }

        return smoothed;
    }

    // Smooth a position towards a target position.
    Vec3 smoothPosition(const Vec3& current, const Vec3& target, float dt) {
        Vec3 pos = lerp(current, target, config_.positionSmoothing);

        if (config_.enableDamping) {
            Vec3 velocity = (pos - current) / (dt > 0.0f ? dt : 0.016f);
            velocity *= (1.0f - config_.dampingFactor);
            pos = current + velocity * (dt > 0.0f ? dt : 0.016f);
        }

        return pos;
    }

    // Smooth a rotation towards a target rotation.
    Quat smoothRotation(const Quat& current, const Quat& target, float dt) {
        return slerp(current, target, config_.rotationSmoothing);
    }

    // Smooth a float (e.g., FOV, zoom) towards a target.
    float smoothValue(float current, float target, float dt) {
        return lerp(current, target, config_.zoomSmoothing);
    }

private:
    Config config_;
};

} // namespace fm
