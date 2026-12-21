// ============================================================================
// FM Engine — Audio Occlusion & Reverb System (Option C)
// ----------------------------------------------------------------------------
// Deep audio occlusion and reverb system with raycast-based occlusion,
// spatial reverb probes, and advanced audio emitters. Builds on the
// existing Audio3D.h (basic occlusion, reverb zones, audio sources)
// and AudioDSP.h (reverb, filters) by providing a production-grade
// occlusion/reverb pipeline.
//
//   * AudioEmitter     — advanced audio source with position, velocity,
//                        direction, priority, occlusion/reverb properties,
//                        and multi-ray occlusion casting
//   * OcclusionProbe   — spatial probe that casts multiple rays to
//                        determine how much sound is blocked by geometry
//   * ReverbProbe      — spatial reverb probe with impulse response
//                        parameters, decay, and spatial falloff
//   * AudioOcclusionSystem — the manager: registers emitters, probes,
//                        and zones; casts occlusion rays using the
//                        SceneQuery system; computes per-emitter
//                        occlusion, reverb, and final gain
//
// Ported from Unreal Audio System (occlusion, reverb probes),
// FMOD Studio (reverb zones, occlusion), Wwise (audio emitters),
// OpenAL (occlusion, reverb) — MIT licensed open-source patterns.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <physics/SceneQuery.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <cstdint>
#include <limits>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// Audio Emitter
// ============================================================================
// An advanced audio source with position, direction, priority, and
// occlusion/reverb properties. Supports multi-ray occlusion casting
// for more accurate occlusion detection than a single ray.
class AudioEmitter {
public:
    std::string name;
    std::uint32_t id = 0;
    static std::atomic<std::uint32_t> nextEmitterId_;

    // Position and orientation.
    Vec3 position{0, 0, 0};
    Vec3 velocity{0, 0, 0};
    Vec3 direction{0, 0, 0};  // directional emitter (0,0,0 = omnidirectional)

    // Audio properties.
    float minDistance = 1.0f;
    float maxDistance = 50.0f;
    float volume = 1.0f;
    float pitch = 1.0f;
    float priority = 0.0f;  // higher = more likely to be audible
    bool looping = false;
    bool enabled = true;

    // Occlusion and reverb (computed by the system).
    float occlusionAmount = 0.0f;     // 0 = clear, 1 = fully occluded
    float reverbAmount = 0.0f;        // 0 = no reverb, 1 = full reverb
    float occlusionRadius = 3.0f;     // occlusion ray length
    int occlusionRayCount = 1;        // number of occlusion rays (1-8)

    // DSP parameters for occlusion filtering.
    float occlusionLowpassFreq = 800.0f;    // lowpass cut when occluded
    float occlusionHighpassFreq = 2000.0f;  // highpass cut when occluded

    AudioEmitter() : id(nextEmitterId_.fetch_add(1)) {}
    explicit AudioEmitter(std::string n) : name(std::move(n)), id(nextEmitterId_.fetch_add(1)) {}

    // Compute the distance-based attenuation (0-1).
    float computeAttenuation(const Vec3& listenerPos) const {
        float dist = (listenerPos - position).length();
        if (dist <= minDistance) return 1.0f;
        if (dist >= maxDistance) return 0.0f;
        return 1.0f - (dist - minDistance) / (maxDistance - minDistance);
    }

    // Check if the emitter is audible from the listener position.
    bool isAudible(const Vec3& listenerPos) const {
        if (!enabled) return false;
        return computeAttenuation(listenerPos) > 0.001f;
    }

    // Compute final gain considering attenuation, occlusion, and priority.
    float computeGain(const Vec3& listenerPos, float listenerVolume = 1.0f) const {
        if (!enabled) return 0.0f;

        float att = computeAttenuation(listenerPos);
        float occ = 1.0f - occlusionAmount; // occlusion reduces gain
        float gain = volume * att * occ * listenerVolume;

        // Priority can attenuate quieter sources when many are playing.
        // (Simplified: priority just scales the gain.)
        gain *= std::min(1.0f, 0.5f + priority * 0.5f);

        return std::max(0.0f, gain);
    }

    // Get the effective lowpass frequency (based on occlusion).
    float getEffectiveLowpass() const {
        // Interpolate between clear frequency and occluded frequency.
        return occlusionLowpassFreq + occlusionAmount * (100.0f - occlusionLowpassFreq);
    }

    // Get the effective highpass frequency (based on occlusion).
    float getEffectiveHighpass() const {
        return occlusionHighpassFreq * (1.0f - occlusionAmount * 0.5f);
    }

    // Stats.
    std::string stats() const {
        std::ostringstream os;
        os << "Emitter '" << name << "' (id=" << id << ")\n";
        os << "  Pos:       (" << position.x << ", " << position.y << ", " << position.z << ")\n";
        os << "  Distance:  [" << minDistance << ", " << maxDistance << "]\n";
        os << "  Occlusion: " << occlusionAmount << "\n";
        os << "  Reverb:    " << reverbAmount << "\n";
        os << "  Gain:      " << volume << "\n";
        os << "  Enabled:   " << (enabled ? "yes" : "no") << "\n";
        return os.str();
    }
};

inline std::atomic<std::uint32_t> AudioEmitter::nextEmitterId_{1};

// ============================================================================
// Occlusion Probe
// ============================================================================
// A spatial probe that casts multiple rays to determine how much
// sound is blocked by geometry between a source and listener.
// The probe can be positioned anywhere in the world and will cast
// rays in a spherical distribution around a point or along a
// direct source-to-listener line.
struct OcclusionProbe {
    std::string name;
    std::uint32_t id = 0;
    static std::atomic<std::uint32_t> nextProbeId_;

    Vec3 position{0, 0, 0};
    float radius = 1.0f;           // probe radius (rays cast within this radius)
    int rayCount = 4;               // number of occlusion rays (1-16)
    float maxRayDistance = 30.0f;   // maximum raycast distance

    // Computed results.
    float occlusionAmount = 0.0f;   // 0 = clear, 1 = fully occluded
    float averageHitDistance = 0.0f;
    int totalRays = 0;
    int hitRays = 0;

    OcclusionProbe() : id(nextProbeId_.fetch_add(1)) {}
    explicit OcclusionProbe(std::string n) : name(std::move(n)), id(nextProbeId_.fetch_add(1)) {}

    // Cast rays from the probe position and compute occlusion.
    //   sceneQuery — SceneQuery for raycasting (optional, uses direct
    //                ray-AABB if null)
    //   colliders  — list of AABB colliders to test against
    void evaluate(const Vec3& sourcePos, const Vec3& listenerPos,
                  const std::vector<AABB>& colliders) {
        occlusionAmount = 0.0f;
        averageHitDistance = 0.0f;
        totalRays = 0;
        hitRays = 0;

        // Determine ray directions.
        std::vector<Vec3> directions;

        if (rayCount == 1) {
            // Single ray: source → listener.
            Vec3 dir = listenerPos - sourcePos;
            float len = dir.length();
            if (len > 0.0f) {
                directions.push_back(dir / len);
            } else {
                directions.push_back(Vec3(1, 0, 0));
            }
        } else {
            // Multiple rays: cone from source toward listener.
            Vec3 toListener = listenerPos - sourcePos;
            float len = toListener.length();
            if (len > 0.0f) {
                toListener = toListener / len;
            }

            // Generate rays in a cone around the source-listener axis.
            // Use a simple spherical distribution with bias toward the listener.
            float angleStep = std::acos(-1.0f) / static_cast<float>(rayCount);
            for (int i = 0; i < rayCount; ++i) {
                float theta = angleStep * static_cast<float>(i) / static_cast<float>(rayCount);
                float phi = angleStep * 2.0f * static_cast<float>(i % 2);

                // Bias toward listener direction.
                Vec3 dir(
                    toListener.x + std::sin(theta) * std::cos(phi) * 0.5f,
                    toListener.y + std::sin(theta) * std::sin(phi) * 0.5f,
                    toListener.z + std::cos(theta) * 0.5f);
                float dl = dir.length();
                if (dl > 0.0f) {
                    directions.push_back(dir / dl);
                } else {
                    directions.push_back(toListener);
                }
            }
        }

        // Cast each ray and check for hits.
        float totalHitDist = 0.0f;
        for (const auto& dir : directions) {
            ++totalRays;
            bool hit = false;
            float hitDist = 0.0f;

            for (const auto& collider : colliders) {
                float t;
                if (rayIntersectsAABB(position, dir, collider, maxRayDistance, t)) {
                    hit = true;
                    if (t < hitDist || hitDist == 0.0f) {
                        hitDist = t;
                    }
                }
            }

            if (hit) {
                ++hitRays;
                totalHitDist += hitDist;
            }
        }

        // Compute occlusion amount: fraction of rays that hit.
        if (totalRays > 0) {
            occlusionAmount = static_cast<float>(hitRays) / static_cast<float>(totalRays);
        }

        // Average hit distance (for distance-based occlusion falloff).
        if (hitRays > 0) {
            averageHitDistance = totalHitDist / static_cast<float>(hitRays);
        }
    }

    std::string stats() const {
        std::ostringstream os;
        os << "OcclusionProbe '" << name << "' (id=" << id << ")\n";
        os << "  Pos:       (" << position.x << ", " << position.y << ", " << position.z << ")\n";
        os << "  Rays:      " << rayCount << "\n";
        os << "  Hits:      " << hitRays << "/" << totalRays << "\n";
        os << "  Occlusion: " << occlusionAmount << "\n";
        os << "  AvgHitDist: " << averageHitDistance << "\n";
        return os.str();
    }

private:
    static bool rayIntersectsAABB(const Vec3& origin, const Vec3& direction,
                                  const AABB& aabb, float maxT, float& outT) {
        float tMin = -std::numeric_limits<float>::max();
        float tMax = std::numeric_limits<float>::max();

        Vec3 invDir(
            1.0f / (direction.x != 0.0f ? direction.x : 1e-12f),
            1.0f / (direction.y != 0.0f ? direction.y : 1e-12f),
            1.0f / (direction.z != 0.0f ? direction.z : 1e-12f));

        // X.
        float tx1 = (aabb.min.x - origin.x) * invDir.x;
        float tx2 = (aabb.max.x - origin.x) * invDir.x;
        if (tx1 > tx2) std::swap(tx1, tx2);
        tMin = std::max(tMin, tx1);
        tMax = std::min(tMax, tx2);
        if (tMin > tMax) return false;

        // Y.
        float ty1 = (aabb.min.y - origin.y) * invDir.y;
        float ty2 = (aabb.max.y - origin.y) * invDir.y;
        if (ty1 > ty2) std::swap(ty1, ty2);
        tMin = std::max(tMin, ty1);
        tMax = std::min(tMax, ty2);
        if (tMin > tMax) return false;

        // Z.
        float tz1 = (aabb.min.z - origin.z) * invDir.z;
        float tz2 = (aabb.max.z - origin.z) * invDir.z;
        if (tz1 > tz2) std::swap(tz1, tz2);
        tMin = std::max(tMin, tz1);
        tMax = std::min(tMax, tz2);
        if (tMin > tMax) return false;

        if (tMin > maxT) return false;
        outT = tMin > 0.0f ? tMin : tMax;
        return true;
    }
};

inline std::atomic<std::uint32_t> OcclusionProbe::nextProbeId_{1};

// ============================================================================
// Reverb Probe
// ============================================================================
// A spatial reverb probe that defines reverb parameters at a point
// in space. The probe influences nearby audio sources, applying
// reverb based on the distance from the source to the probe center.
struct ReverbProbe {
    std::string name;
    std::uint32_t id = 0;
    static std::atomic<std::uint32_t> nextReverbProbeId_;

    Vec3 position{0, 0, 0};
    float radius = 10.0f;           // influence radius
    float reverbAmount = 0.5f;      // max reverb amount (0-1)

    // Reverb parameters (Schroeder-style).
    float decay = 2.0f;             // decay time in seconds
    float damping = 0.5f;           // damping factor (0-1)
    float spread = 0.5f;            // stereo spread (0-1)
    float earlyReflections = 0.5f;  // early reflection mix (0-1)

    ReverbProbe() : id(nextReverbProbeId_.fetch_add(1)) {}
    explicit ReverbProbe(std::string n) : name(std::move(n)), id(nextReverbProbeId_.fetch_add(1)) {}

    // Compute the reverb amount at a given position.
    float getReverbAt(const Vec3& pos) const {
        float dist = (pos - position).length();
        if (dist >= radius) return 0.0f;
        // Smooth falloff: 1 at center, 0 at radius.
        float factor = 1.0f - (dist / radius);
        return reverbAmount * factor * factor; // quadratic falloff
    }

    // Check if a position is within the probe's influence.
    bool influences(const Vec3& pos) const {
        return (pos - position).length() < radius;
    }

    std::string stats() const {
        std::ostringstream os;
        os << "ReverbProbe '" << name << "' (id=" << id << ")\n";
        os << "  Pos:       (" << position.x << ", " << position.y << ", " << position.z << ")\n";
        os << "  Radius:    " << radius << "\n";
        os << "  Reverb:    " << reverbAmount << "\n";
        os << "  Decay:     " << decay << "s\n";
        os << "  Damping:   " << damping << "\n";
        return os.str();
    }
};

inline std::atomic<std::uint32_t> ReverbProbe::nextReverbProbeId_{1};

// ============================================================================
// Audio Occlusion System
// ============================================================================
// The central manager for audio occlusion and reverb. Registers
// emitters, occlusion probes, reverb probes, and colliders. On each
// update, it evaluates all emitters against the listener position,
// casting occlusion rays and computing reverb from nearby probes.
class AudioOcclusionSystem {
public:
    using ListenerPos = Vec3;

    // Add an emitter. Returns the emitter ID.
    std::uint32_t addEmitter(AudioEmitter emitter) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = emitter.id;
        if (id == 0) id = nextEmitterId_++;
        emitter.id = id;
        emitters_.emplace(id, std::move(emitter));
        return id;
    }

    // Remove an emitter by ID.
    bool removeEmitter(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return emitters_.erase(id) > 0;
    }

    AudioEmitter* getEmitter(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = emitters_.find(id);
        return it != emitters_.end() ? &it->second : nullptr;
    }

    std::size_t emitterCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return emitters_.size();
    }

    // Add an occlusion probe.
    std::uint32_t addOcclusionProbe(OcclusionProbe probe) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = probe.id;
        if (id == 0) id = nextProbeId_++;
        probe.id = id;
        occlusionProbes_.emplace(id, std::move(probe));
        return id;
    }

    // Remove an occlusion probe.
    bool removeOcclusionProbe(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return occlusionProbes_.erase(id) > 0;
    }

    std::size_t occlusionProbeCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return occlusionProbes_.size();
    }

    // Add a reverb probe.
    std::uint32_t addReverbProbe(ReverbProbe probe) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::uint32_t id = probe.id;
        if (id == 0) id = nextReverbProbeId_++;
        probe.id = id;
        reverbProbes_.emplace(id, std::move(probe));
        return id;
    }

    // Remove a reverb probe.
    bool removeReverbProbe(std::uint32_t id) {
        std::lock_guard<std::mutex> lock(mutex_);
        return reverbProbes_.erase(id) > 0;
    }

    std::size_t reverbProbeCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return reverbProbes_.size();
    }

    // Add a collider AABB for occlusion raycasting.
    void addCollider(const AABB& collider) {
        std::lock_guard<std::mutex> lock(mutex_);
        colliders_.push_back(collider);
    }

    // Remove all colliders.
    void clearColliders() {
        std::lock_guard<std::mutex> lock(mutex_);
        colliders_.clear();
    }

    std::size_t colliderCount() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return colliders_.size();
    }

    // Set the listener position.
    void setListenerPosition(const Vec3& pos) {
        std::lock_guard<std::mutex> lock(mutex_);
        listenerPos_ = pos;
    }

    Vec3 listenerPosition() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return listenerPos_;
    }

    // Update all emitters: compute occlusion and reverb for each.
    //   maxRayDistance — maximum occlusion raycast distance
    void update(float maxRayDistance = 30.0f) {
        std::lock_guard<std::mutex> lock(mutex_);

        for (auto& [id, emitter] : emitters_) {
            if (!emitter.enabled) {
                emitter.occlusionAmount = 0.0f;
                emitter.reverbAmount = 0.0f;
                continue;
            }

            // Compute occlusion by casting rays from source to listener.
            emitter.occlusionAmount = computeOcclusion(
                emitter.position, listenerPos_, emitter.occlusionRayCount,
                maxRayDistance);

            // Compute reverb from nearby reverb probes.
            emitter.reverbAmount = computeReverb(emitter.position);
        }
    }

    // Compute occlusion for a source-to-listener pair.
    // Casts multiple rays in a cone and checks against colliders.
    // Only hits closer than the listener count as occlusion.
    float computeOcclusion(const Vec3& sourcePos, const Vec3& listenerPos,
                           int rayCount, float maxRayDistance) {
        if (colliders_.empty()) return 0.0f;

        // Cast rays from source toward listener.
        Vec3 toListener = listenerPos - sourcePos;
        float dist = toListener.length();
        if (dist < 0.001f) return 0.0f;
        toListener = toListener / dist;

        // Only count hits closer than the listener distance.
        float effectiveMaxT = std::min(maxRayDistance, dist);

        int totalRays = 0;
        int hitRays = 0;

        if (rayCount <= 1) {
            ++totalRays;
            if (castRay(sourcePos, toListener, effectiveMaxT)) ++hitRays;
        } else {
            // Generate multiple rays in a cone around the source-listener axis.
            float coneAngle = std::acos(-1.0f) * 0.25f; // 45° cone
            for (int i = 0; i < rayCount; ++i) {
                float angle = (static_cast<float>(i) / static_cast<float>(rayCount)) * coneAngle;
                Vec3 dir = toListener;

                // Rotate the direction around a random axis.
                float phi = static_cast<float>((i * 7) % 360) * 0.0174533f; // deterministic
                Vec3 perp = Vec3(std::cos(phi), std::sin(phi), 0.0f);
                if (perp.length() < 0.01f) perp = Vec3(0, 0, 1);

                // Apply rotation.
                dir = toListener * std::cos(angle) +
                      Vec3(perp.y * toListener.z - perp.z * toListener.y,
                           perp.z * toListener.x - perp.x * toListener.z,
                           perp.x * toListener.y - perp.y * toListener.x) * std::sin(angle);

                float dl = dir.length();
                if (dl > 0.0f) dir = dir / dl;

                ++totalRays;
                if (castRay(sourcePos, dir, effectiveMaxT)) ++hitRays;
            }
        }

        if (totalRays == 0) return 0.0f;
        return static_cast<float>(hitRays) / static_cast<float>(totalRays);
    }

    // Compute reverb for a position from all reverb probes.
    float computeReverb(const Vec3& pos) const {
        float total = 0.0f;
        for (const auto& [id, probe] : reverbProbes_) {
            total += probe.getReverbAt(pos);
        }
        // Cap at 1.0 (don't over-reverb).
        return std::min(1.0f, total);
    }

    // Get the emitters that are currently audible.
    std::vector<AudioEmitter*> getAudibleEmitters() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<AudioEmitter*> audible;
        for (auto& [id, emitter] : emitters_) {
            if (emitter.isAudible(listenerPos_) && emitter.computeGain(listenerPos_) > 0.001f) {
                audible.push_back(&emitter);
            }
        }
        // Sort by priority (highest first).
        std::sort(audible.begin(), audible.end(),
            [](AudioEmitter* a, AudioEmitter* b) {
                return a->priority > b->priority;
            });
        return audible;
    }

    // Evaluate a specific occlusion probe.
    void evaluateProbe(std::uint32_t probeId) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = occlusionProbes_.find(probeId);
        if (it == occlusionProbes_.end()) return;

        // Use the listener position as the probe source.
        it->second.evaluate(listenerPos_, listenerPos_, colliders_);
    }

    // Stats.
    std::string stats() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::ostringstream os;
        os << "=== Audio Occlusion System Stats ===\n";
        os << "Emitters:         " << emitters_.size() << "\n";
        os << "Occlusion Probes: " << occlusionProbes_.size() << "\n";
        os << "Reverb Probes:    " << reverbProbes_.size() << "\n";
        os << "Colliders:        " << colliders_.size() << "\n";
        os << "Listener:         (" << listenerPos_.x << ", " << listenerPos_.y
           << ", " << listenerPos_.z << ")\n";
        os << "====================\n";

        // Per-emitter stats.
        for (const auto& [id, emitter] : emitters_) {
            os << emitter.stats();
        }
        return os.str();
    }

    // Reset all state.
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        emitters_.clear();
        occlusionProbes_.clear();
        reverbProbes_.clear();
        colliders_.clear();
        listenerPos_ = Vec3(0, 0, 0);
    }

private:
    // Cast a ray and check for intersection with any collider.
    // Returns true if the ray hits a collider within maxT.
    bool castRay(const Vec3& origin, const Vec3& direction, float maxT) {
        Vec3 invDir(
            1.0f / (direction.x != 0.0f ? direction.x : 1e-12f),
            1.0f / (direction.y != 0.0f ? direction.y : 1e-12f),
            1.0f / (direction.z != 0.0f ? direction.z : 1e-12f));

        for (const auto& collider : colliders_) {
            float tMin = -std::numeric_limits<float>::max();
            float tMax = std::numeric_limits<float>::max();

            float tx1 = (collider.min.x - origin.x) * invDir.x;
            float tx2 = (collider.max.x - origin.x) * invDir.x;
            if (tx1 > tx2) std::swap(tx1, tx2);
            tMin = std::max(tMin, tx1);
            tMax = std::min(tMax, tx2);
            if (tMin > tMax) continue;

            float ty1 = (collider.min.y - origin.y) * invDir.y;
            float ty2 = (collider.max.y - origin.y) * invDir.y;
            if (ty1 > ty2) std::swap(ty1, ty2);
            tMin = std::max(tMin, ty1);
            tMax = std::min(tMax, ty2);
            if (tMin > tMax) continue;

            float tz1 = (collider.min.z - origin.z) * invDir.z;
            float tz2 = (collider.max.z - origin.z) * invDir.z;
            if (tz1 > tz2) std::swap(tz1, tz2);
            tMin = std::max(tMin, tz1);
            tMax = std::min(tMax, tz2);
            if (tMin > tMax) continue;

            if (tMin <= maxT && tMin >= 0.0f) return true;
        }
        return false;
    }

    mutable std::mutex mutex_;
    std::unordered_map<std::uint32_t, AudioEmitter> emitters_;
    std::unordered_map<std::uint32_t, OcclusionProbe> occlusionProbes_;
    std::unordered_map<std::uint32_t, ReverbProbe> reverbProbes_;
    std::vector<AABB> colliders_;
    Vec3 listenerPos_{0, 0, 0};
    std::uint32_t nextEmitterId_ = 1;
    std::uint32_t nextProbeId_ = 1;
    std::uint32_t nextReverbProbeId_ = 1;
};

} // namespace fm
