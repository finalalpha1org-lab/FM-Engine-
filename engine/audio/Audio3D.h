// ============================================================================
// FM Engine — Audio 3D Spatialization System (Step 28g)
// ----------------------------------------------------------------------------
// A standalone spatialization engine that sits on top of the AudioDevice /
// AudioSource interfaces and adds advanced 3D audio features beyond the
// basic NullAudioBackend:
//
//   • Listener velocity (for doppler from moving listeners)
//   • Occlusion zones (volumetric attenuation for walls, obstacles)
//   • Reverb zones (volumetric reverb for rooms, caves)
//   • HRTF binaural panning (spatialized stereo for headphones)
//   • Spatial priority / LOD (process only the nearest N sources)
//   • Source distance sorting (for culling and priority)
//   • Smooth spatial gain and pan with configurable smoothing
//
// The Spatializer is renderer-agnostic and backend-agnostic: it computes
// spatial parameters (gain, pan, doppler, filter cutoff) from world-space
// positions and feeds them back to any AudioDevice.
//
// Ported from FMOD / Wwise 3D audio concepts (public domain techniques).
// ============================================================================
#pragma once

#include "audio/Audio.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// --------------------------------------------------------------------------
// Listener
// --------------------------------------------------------------------------
// The spatial listener: position, orientation (forward/right/up), and
// velocity. The velocity is used for doppler from a moving listener.
struct SpatialListener {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};

    Vec3 right() const {
        Vec3 r = up.cross(forward);
        float len = r.length();
        if (len < 1e-6f) return Vec3(1.0f, 0.0f, 0.0f);
        return r / len;
    }

    void setOrientation(const Vec3& fwd, const Vec3& upv) {
        forward = (fwd.lengthSq() > 1e-12f) ? fwd.normalized()
                                            : Vec3(0.0f, 0.0f, 1.0f);
        up = (upv.lengthSq() > 1e-12f) ? upv.normalized()
                                       : Vec3(0.0f, 1.0f, 0.0f);
    }
};

// --------------------------------------------------------------------------
// Occlusion Zone
// --------------------------------------------------------------------------
// A volumetric region that attenuates sound passing through it. Sources
// inside the zone (or between the source and the listener) have reduced
// gain. Uses a simple distance-based attenuation.
struct OcclusionZone {
    std::string name;
    Vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 5.0f;
    float attenuation = 0.5f;  // 0 = no attenuation, 1 = full silence

    bool contains(const Vec3& p) const {
        return (p - center).lengthSq() <= radius * radius;
    }
};

// --------------------------------------------------------------------------
// Reverb Zone
// --------------------------------------------------------------------------
// A volumetric region that applies reverberation. Sources inside the zone
// get a wet/dry mix based on their position.
struct ReverbZone {
    std::string name;
    Vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 10.0f;
    float wetLevel = 0.5f;   // 0 = dry, 1 = fully wet
    float decay = 2.0f;      // reverb decay time in seconds
    float damping = 0.5f;    // 0 = no damping, 1 = full damping

    bool contains(const Vec3& p) const {
        return (p - center).lengthSq() <= radius * radius;
    }
};

// --------------------------------------------------------------------------
// Spatial Source Profile
// --------------------------------------------------------------------------
// Per-source spatial audio settings. Each source can have its own attenuation
// model override, distance, and priority.
struct SpatialSourceProfile {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    Vec3 coneForward{0.0f, 0.0f, 1.0f};
    float coneInnerAngle = 0.0f;
    float coneOuterAngle = 360.0f;
    float minDistance = 1.0f;
    float maxDistance = 100.0f;
    AttenuationModel attenuationModel = AttenuationModel::Linear;
    float priority = 0.5f;        // 0 = low, 1 = high
    bool enabled = true;
    bool useHRTF = false;         // enable binaural panning for this source
    bool occluded = false;        // manually flagged as occluded

    // The resolved spatial parameters (filled by the spatializer).
    float spatialGain = 1.0f;
    float pan = 0.0f;
    float dopplerPitch = 1.0f;
    float lowPassCutoff = 22050.0f;  // occlusion low-pass filter cutoff
};

// --------------------------------------------------------------------------
// Spatialization Config
// --------------------------------------------------------------------------
struct SpatializationConfig {
    AttenuationModel defaultModel = AttenuationModel::Linear;
    float defaultMinDistance = 1.0f;
    float defaultMaxDistance = 100.0f;
    float defaultRolloff = 1.0f;
    bool enableHRTF = false;            // global HRTF binaural panning
    bool enableSmoothing = true;        // smooth gain/pan transitions
    float smoothingTime = 0.05f;        // smoothing time constant (seconds)
    int maxProcessedSources = 64;       // LOD: max sources to process
    float lowPassCutoffMax = 22050.0f;  // max low-pass cutoff (Hz)
    float lowPassCutoffMin = 500.0f;    // min low-pass cutoff (Hz)
    float dopplerEnabled = true;        // enable doppler by default
    float speedOfSound = 343.0f;        // speed of sound (m/s)
};

// --------------------------------------------------------------------------
// Spatialization Result
// --------------------------------------------------------------------------
struct SpatializationResult {
    float gain = 1.0f;           // distance-attenuated gain [0, 1]
    float pan = 0.0f;            // stereo pan [-1, 1]
    float dopplerPitch = 1.0f;   // doppler pitch multiplier
    float lowPassCutoff = 22050.0f;  // occlusion filter cutoff (Hz)
    float reverbWet = 0.0f;      // reverb wet level [0, 1]
    bool isActive = true;        // source passes spatial processing
    float distance = 0.0f;       // source-to-listener distance
};

// --------------------------------------------------------------------------
// Audio3DSpatializer
// --------------------------------------------------------------------------
// Standalone 3D audio spatialization engine. Manages a listener, source
// profiles, occlusion zones, reverb zones, and computes spatial parameters
// for each source. Can be driven independently of any concrete AudioDevice
// backend.
class Audio3DSpatializer {
public:
    Audio3DSpatializer();
    explicit Audio3DSpatializer(const SpatializationConfig& config);

    // ---- Configuration ----
    void setConfig(const SpatializationConfig& config);
    const SpatializationConfig& config() const { return config_; }

    // ---- Listener ----
    void setListener(const SpatialListener& listener);
    const SpatialListener& listener() const { return listener_; }
    SpatialListener& listener() { return listener_; }

    // ---- Source profiles ----
    void addSourceProfile(uint32_t sourceId, const SpatialSourceProfile& profile);
    void updateSourceProfile(uint32_t sourceId, const SpatialSourceProfile& profile);
    bool hasSourceProfile(uint32_t sourceId) const;
    bool removeSourceProfile(uint32_t sourceId);
    const SpatialSourceProfile* getSourceProfile(uint32_t sourceId) const;
    std::vector<uint32_t> getSourceIds() const;
    std::size_t sourceProfileCount() const { return profiles_.size(); }

    // ---- Occlusion zones ----
    void addOcclusionZone(const OcclusionZone& zone);
    bool removeOcclusionZone(const std::string& name);
    const std::vector<OcclusionZone>& occlusionZones() const { return occlusionZones_; }
    std::size_t occlusionZoneCount() const { return occlusionZones_.size(); }

    // ---- Reverb zones ----
    void addReverbZone(const ReverbZone& zone);
    bool removeReverbZone(const std::string& name);
    const std::vector<ReverbZone>& reverbZones() const { return reverbZones_; }
    std::size_t reverbZoneCount() const { return reverbZones_.size(); }

    // ---- Spatial computation ----
    // Compute the full spatialization parameters for a source.
    SpatializationResult compute(const SpatialSourceProfile& profile) const;

    // Compute for a registered source by ID.
    SpatializationResult compute(uint32_t sourceId) const;

    // Compute distance attenuation using the source's attenuation model.
    float attenuation(const Vec3& srcPos, float minDist, float maxDist,
                      AttenuationModel model, float rolloff) const;

    // Compute stereo pan (HRTF or simple pan).
    float panFor(const Vec3& srcPos, bool useHRTF) const;

    // Compute doppler pitch multiplier (source velocity + listener velocity).
    float doppler(const Vec3& srcPos, const Vec3& srcVel) const;

    // Compute cone attenuation (1 within inner, 0 beyond outer).
    float coneAttenuation(const Vec3& srcPos, const Vec3& coneFwd,
                          float innerAngleDeg, float outerAngleDeg) const;

    // Compute occlusion attenuation for a source position.
    float occlusionAttenuation(const Vec3& srcPos) const;

    // Compute reverb wet level for a source position.
    float reverbWetLevel(const Vec3& srcPos) const;

    // Compute low-pass cutoff based on occlusion.
    float lowPassCutoff(const Vec3& srcPos, float distance) const;

    // ---- Smoothing ----
    // Smooth the spatial parameters for a source over time.
    void smoothSource(uint32_t sourceId, float dt);
    // Get the smoothed parameters for a source.
    SpatializationResult smoothedResult(uint32_t sourceId) const;

    // ---- Update ----
    // Update the spatializer (smooth all active sources).
    void update(float dt);

    // ---- LOD / Priority ----
    // Get the sorted list of source IDs by distance (nearest first).
    std::vector<uint32_t> getSourcesByDistance() const;

    // Check if a source should be processed (based on LOD limit).
    bool shouldProcess(uint32_t sourceId) const;

    // Get the number of sources currently being processed.
    std::size_t activeSourceCount() const { return activeSources_.size(); }

private:
    SpatializationConfig config_;
    SpatialListener listener_;

    std::unordered_map<uint32_t, SpatialSourceProfile> profiles_;
    std::unordered_map<uint32_t, SpatializationResult> smoothedResults_;
    std::vector<uint32_t> activeSources_;

    std::vector<OcclusionZone> occlusionZones_;
    std::vector<ReverbZone> reverbZones_;

    // Smoothed parameters for each source (for interpolation).
    std::unordered_map<uint32_t, float> smoothedGain_;
    std::unordered_map<uint32_t, float> smoothedPan_;
};

} // namespace fm
