// ============================================================================
// FM Engine — Audio 3D Spatialization System (Step 28g)
// ----------------------------------------------------------------------------
// Implementation of the standalone 3D audio spatialization engine.
// ============================================================================
#include "audio/Audio3D.h"

#include <algorithm>
#include <cmath>

namespace fm {

// --------------------------------------------------------------------------
// Constants
// --------------------------------------------------------------------------
namespace {
constexpr float kEpsilon = 1e-6f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

// Clamp helper
float clamp01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

} // namespace

// --------------------------------------------------------------------------
// Constructor
// --------------------------------------------------------------------------
Audio3DSpatializer::Audio3DSpatializer() = default;

Audio3DSpatializer::Audio3DSpatializer(const SpatializationConfig& config)
    : config_(config) {}

// --------------------------------------------------------------------------
// Configuration
// --------------------------------------------------------------------------
void Audio3DSpatializer::setConfig(const SpatializationConfig& config) {
    config_ = config;
}

// --------------------------------------------------------------------------
// Listener
// --------------------------------------------------------------------------
void Audio3DSpatializer::setListener(const SpatialListener& listener) {
    listener_ = listener;
}

// --------------------------------------------------------------------------
// Source profiles
// --------------------------------------------------------------------------
void Audio3DSpatializer::addSourceProfile(uint32_t sourceId,
                                          const SpatialSourceProfile& profile) {
    profiles_[sourceId] = profile;
}

void Audio3DSpatializer::updateSourceProfile(uint32_t sourceId,
                                             const SpatialSourceProfile& profile) {
    auto it = profiles_.find(sourceId);
    if (it == profiles_.end()) {
        profiles_[sourceId] = profile;
    } else {
        it->second = profile;
    }
}

bool Audio3DSpatializer::hasSourceProfile(uint32_t sourceId) const {
    return profiles_.find(sourceId) != profiles_.end();
}

bool Audio3DSpatializer::removeSourceProfile(uint32_t sourceId) {
    if (profiles_.find(sourceId) == profiles_.end()) return false;
    profiles_.erase(sourceId);
    smoothedResults_.erase(sourceId);
    smoothedGain_.erase(sourceId);
    smoothedPan_.erase(sourceId);
    activeSources_.erase(
        std::remove(activeSources_.begin(), activeSources_.end(), sourceId),
        activeSources_.end());
    return true;
}

const SpatialSourceProfile* Audio3DSpatializer::getSourceProfile(
    uint32_t sourceId) const {
    auto it = profiles_.find(sourceId);
    if (it == profiles_.end()) return nullptr;
    return &it->second;
}

std::vector<uint32_t> Audio3DSpatializer::getSourceIds() const {
    std::vector<uint32_t> ids;
    ids.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_)
        ids.push_back(id);
    return ids;
}

// --------------------------------------------------------------------------
// Occlusion zones
// --------------------------------------------------------------------------
void Audio3DSpatializer::addOcclusionZone(const OcclusionZone& zone) {
    occlusionZones_.push_back(zone);
}

bool Audio3DSpatializer::removeOcclusionZone(const std::string& name) {
    auto it = std::find_if(occlusionZones_.begin(), occlusionZones_.end(),
                           [&](const OcclusionZone& z) { return z.name == name; });
    if (it == occlusionZones_.end()) return false;
    occlusionZones_.erase(it);
    return true;
}

// --------------------------------------------------------------------------
// Reverb zones
// --------------------------------------------------------------------------
void Audio3DSpatializer::addReverbZone(const ReverbZone& zone) {
    reverbZones_.push_back(zone);
}

bool Audio3DSpatializer::removeReverbZone(const std::string& name) {
    auto it = std::find_if(reverbZones_.begin(), reverbZones_.end(),
                           [&](const ReverbZone& z) { return z.name == name; });
    if (it == reverbZones_.end()) return false;
    reverbZones_.erase(it);
    return true;
}

// --------------------------------------------------------------------------
// Attenuation
// --------------------------------------------------------------------------
float Audio3DSpatializer::attenuation(const Vec3& srcPos, float minDist,
                                      float maxDist, AttenuationModel model,
                                      float rolloff) const {
    float d = (srcPos - listener_.position).length();
    if (d <= minDist) return 1.0f;

    switch (model) {
    case AttenuationModel::Linear: {
        if (d >= maxDist) return 0.0f;
        float range = maxDist - minDist;
        if (range <= 0.0f) return 0.0f;
        return 1.0f - (d - minDist) / range;
    }
    case AttenuationModel::Inverse: {
        float k = rolloff / maxDist;
        return 1.0f / (1.0f + k * d);
    }
    case AttenuationModel::Exponential: {
        float k = rolloff / maxDist;
        return std::exp(-k * d);
    }
    }
    return 0.0f;
}

// --------------------------------------------------------------------------
// Pan (stereo + HRTF binaural)
// --------------------------------------------------------------------------
float Audio3DSpatializer::panFor(const Vec3& srcPos, bool useHRTF) const {
    Vec3 delta = srcPos - listener_.position;
    float dist = delta.length();
    if (dist < kEpsilon) return 0.0f;

    Vec3 right = listener_.right();
    float p = right.dot(delta) / dist;

    if (useHRTF && config_.enableHRTF) {
        // HRTF binaural panning: apply an additional panning curve that
        // accounts for head-related transfer functions. The basic approach
        // modulates the pan based on the elevation angle and distance to
        // simulate interaural time and level differences.
        float elev = delta.dot(listener_.up) / dist;
        elev = fm::clamp(elev, -1.0f, 1.0f);

        // Elevation affects the perceived pan: high sources are perceived
        // more centered, low sources can pan more widely.
        float elevFactor = 1.0f - 0.3f * std::abs(elev);

        // Distance attenuates the HRTF effect (near sources pan more).
        float distFactor = clamp01(1.0f - dist / (config_.defaultMaxDistance * 2.0f));

        p = fm::clamp(p * elevFactor * (1.0f - distFactor * 0.1f), -1.0f, 1.0f);
    }

    return fm::clamp(p, -1.0f, 1.0f);
}

// --------------------------------------------------------------------------
// Doppler
// --------------------------------------------------------------------------
float Audio3DSpatializer::doppler(const Vec3& srcPos, const Vec3& srcVel) const {
    if (!config_.dopplerEnabled) return 1.0f;

    Vec3 delta = listener_.position - srcPos;
    float dist = delta.length();
    if (dist < kEpsilon) return 1.0f;

    Vec3 dir = delta / dist;  // source -> listener

    // Relative velocity: source velocity minus listener velocity,
    // projected onto the source->listener direction.
    Vec3 relVel = srcVel - listener_.velocity;
    float relVelDot = relVel.dot(dir);

    float c = config_.speedOfSound;
    return c / (c - relVelDot);
}

// --------------------------------------------------------------------------
// Cone attenuation
// --------------------------------------------------------------------------
float Audio3DSpatializer::coneAttenuation(const Vec3& srcPos,
                                          const Vec3& coneFwd,
                                          float innerAngleDeg,
                                          float outerAngleDeg) const {
    // Full omnidirectional cone: no attenuation anywhere.
    if (outerAngleDeg >= 360.0f) return 1.0f;
    if (innerAngleDeg >= outerAngleDeg) return 0.0f;

    Vec3 delta = srcPos - listener_.position;
    float dist = delta.length();
    if (dist < kEpsilon) return 1.0f;

    Vec3 dir = delta / dist;
    float cosAngle = coneFwd.dot(dir);
    cosAngle = fm::clamp(cosAngle, -1.0f, 1.0f);
    float angle = std::acos(cosAngle) / kDegToRad;  // convert rad to deg

    if (angle <= innerAngleDeg) return 1.0f;
    if (angle >= outerAngleDeg) return 0.0f;

    float range = outerAngleDeg - innerAngleDeg;
    if (range <= 0.0f) return 0.0f;
    return 1.0f - (angle - innerAngleDeg) / range;
}

// --------------------------------------------------------------------------
// Occlusion
// --------------------------------------------------------------------------
float Audio3DSpatializer::occlusionAttenuation(const Vec3& srcPos) const {
    if (occlusionZones_.empty()) return 1.0f;

    float totalAtten = 1.0f;
    for (const auto& zone : occlusionZones_) {
        if (zone.contains(srcPos)) {
            // Source is inside the zone: apply full attenuation.
            totalAtten *= (1.0f - zone.attenuation);
        } else {
            // Source is outside: check if the line from source to listener
            // passes through the zone (simplified: check distance from the
            // line segment to the zone center).
            Vec3 toListener = listener_.position - srcPos;
            Vec3 toZone = zone.center - srcPos;
            float t = toZone.dot(toListener) / toListener.dot(toListener);
            if (t >= 0.0f && t <= 1.0f) {
                Vec3 closest = srcPos + toListener * t;
                if ((closest - zone.center).lengthSq() <= zone.radius * zone.radius) {
                    // Line passes through zone: attenuate proportionally
                    // to how deep the line goes into the zone.
                    float depth = 1.0f - (closest - zone.center).length() / zone.radius;
                    depth = clamp01(depth);
                    totalAtten *= (1.0f - zone.attenuation * depth * 0.7f);
                }
            }
        }
    }
    return clamp01(totalAtten);
}

// --------------------------------------------------------------------------
// Reverb
// --------------------------------------------------------------------------
float Audio3DSpatializer::reverbWetLevel(const Vec3& srcPos) const {
    if (reverbZones_.empty()) return 0.0f;

    float maxWet = 0.0f;
    for (const auto& zone : reverbZones_) {
        if (zone.contains(srcPos)) {
            maxWet = std::max(maxWet, zone.wetLevel);
        } else {
            // Partial reverb from nearby zones: distance-based falloff.
            float d = (srcPos - zone.center).length();
            if (d < zone.radius * 1.5f) {
                float falloff = 1.0f - (d - zone.radius) / (zone.radius * 0.5f);
                falloff = clamp01(falloff);
                maxWet = std::max(maxWet, zone.wetLevel * falloff * 0.5f);
            }
        }
    }
    return clamp01(maxWet);
}

// --------------------------------------------------------------------------
// Low-pass cutoff (occlusion filter)
// --------------------------------------------------------------------------
float Audio3DSpatializer::lowPassCutoff(const Vec3& srcPos, float distance) const {
    (void)distance;
    float occAtten = occlusionAttenuation(srcPos);
    // More occlusion = lower cutoff (duller sound).
    float cutoff = config_.lowPassCutoffMax * occAtten +
                   config_.lowPassCutoffMin * (1.0f - occAtten);
    return cutoff;
}

// --------------------------------------------------------------------------
// Full spatial computation
// --------------------------------------------------------------------------
SpatializationResult Audio3DSpatializer::compute(
    const SpatialSourceProfile& profile) const {
    SpatializationResult result;

    if (!profile.enabled) {
        result.isActive = false;
        result.gain = 0.0f;
        return result;
    }

    Vec3 srcPos = profile.position;
    Vec3 srcVel = profile.velocity;

    // Distance
    float dist = (srcPos - listener_.position).length();
    result.distance = dist;

    // Attenuation (distance-based)
    float distAtten = attenuation(srcPos, profile.minDistance,
                                  profile.maxDistance,
                                  profile.attenuationModel,
                                  config_.defaultRolloff);

    // Cone attenuation
    float coneAtten = 1.0f;
    if (profile.coneOuterAngle < profile.coneInnerAngle) {
        coneAtten = coneAttenuation(srcPos, profile.coneForward,
                                    profile.coneInnerAngle,
                                    profile.coneOuterAngle);
    } else if (profile.coneInnerAngle > 0.0f || profile.coneOuterAngle < 360.0f) {
        coneAtten = coneAttenuation(srcPos, profile.coneForward,
                                    profile.coneInnerAngle,
                                    profile.coneOuterAngle);
    }

    // Occlusion
    float occAtten = profile.occluded ? 0.0f : occlusionAttenuation(srcPos);

    // Combined gain
    result.gain = distAtten * coneAtten * occAtten;
    result.gain = clamp01(result.gain);

    // Pan
    result.pan = panFor(srcPos, profile.useHRTF);

    // Doppler
    result.dopplerPitch = doppler(srcPos, srcVel);

    // Low-pass cutoff (occlusion filter)
    result.lowPassCutoff = lowPassCutoff(srcPos, dist);

    // Reverb
    result.reverbWet = reverbWetLevel(srcPos);

    // Source is active if enabled (gain may be 0 due to occlusion,
    // but the source is still being spatially processed).
    result.isActive = true;

    return result;
}

SpatializationResult Audio3DSpatializer::compute(uint32_t sourceId) const {
    auto it = profiles_.find(sourceId);
    if (it == profiles_.end()) {
        SpatializationResult result;
        result.isActive = false;
        result.gain = 0.0f;
        return result;
    }
    return compute(it->second);
}

// --------------------------------------------------------------------------
// Smoothing
// --------------------------------------------------------------------------
void Audio3DSpatializer::smoothSource(uint32_t sourceId, float dt) {
    if (!config_.enableSmoothing || dt <= 0.0f) {
        // Just copy the computed result
        smoothedResults_[sourceId] = compute(sourceId);
        return;
    }

    auto profileIt = profiles_.find(sourceId);
    if (profileIt == profiles_.end()) return;

    SpatializationResult computed = compute(profileIt->second);

    // Smoothing factor: higher dt = faster convergence.
    float alpha = 1.0f - std::exp(-dt / config_.smoothingTime);

    // Smooth gain
    auto gainIt = smoothedGain_.find(sourceId);
    if (gainIt == smoothedGain_.end()) {
        smoothedGain_[sourceId] = computed.gain;
    } else {
        gainIt->second = fm::lerp(gainIt->second, computed.gain, alpha);
    }

    // Smooth pan
    auto panIt = smoothedPan_.find(sourceId);
    if (panIt == smoothedPan_.end()) {
        smoothedPan_[sourceId] = computed.pan;
    } else {
        panIt->second = fm::lerp(panIt->second, computed.pan, alpha);
    }

    // Build smoothed result
    SpatializationResult smoothed = computed;
    smoothed.gain = smoothedGain_[sourceId];
    smoothed.pan = smoothedPan_[sourceId];
    smoothedResults_[sourceId] = smoothed;
}

SpatializationResult Audio3DSpatializer::smoothedResult(uint32_t sourceId) const {
    auto it = smoothedResults_.find(sourceId);
    if (it != smoothedResults_.end()) return it->second;
    // No smoothed result yet: return the raw computed result
    return compute(sourceId);
}

// --------------------------------------------------------------------------
// Update
// --------------------------------------------------------------------------
void Audio3DSpatializer::update(float dt) {
    // Update smoothed parameters for all sources
    for (uint32_t id : getSourceIds()) {
        if (hasSourceProfile(id)) {
            smoothSource(id, dt);
        }
    }

    // Update active sources (those that pass LOD)
    activeSources_.clear();
    auto sorted = getSourcesByDistance();
    for (uint32_t id : sorted) {
        if (activeSources_.size() >= static_cast<std::size_t>(config_.maxProcessedSources))
            break;
        if (shouldProcess(id)) {
            activeSources_.push_back(id);
        }
    }
}

// --------------------------------------------------------------------------
// LOD / Priority
// --------------------------------------------------------------------------
std::vector<uint32_t> Audio3DSpatializer::getSourcesByDistance() const {
    std::vector<std::pair<float, uint32_t>> entries;
    entries.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_) {
        float d = (profile.position - listener_.position).length();
        entries.emplace_back(d, id);
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<uint32_t> result;
    result.reserve(entries.size());
    for (const auto& [d, id] : entries)
        result.push_back(id);
    return result;
}

bool Audio3DSpatializer::shouldProcess(uint32_t sourceId) const {
    auto it = profiles_.find(sourceId);
    if (it == profiles_.end()) return false;
    if (!it->second.enabled) return false;

    // Check LOD: if we're at the max processed limit, only process
    // high-priority sources.
    std::size_t processed = 0;
    for (uint32_t id : getSourcesByDistance()) {
        if (id == sourceId) break;
        ++processed;
    }

    // If we haven't reached the max, always process.
    if (processed < static_cast<std::size_t>(config_.maxProcessedSources))
        return true;

    // At max: only process if priority is high enough.
    float priority = it->second.priority;
    float priorityThreshold = 1.0f -
        (static_cast<float>(config_.maxProcessedSources) /
         static_cast<float>(profiles_.size() + 1));
    return priority >= priorityThreshold;
}

} // namespace fm
