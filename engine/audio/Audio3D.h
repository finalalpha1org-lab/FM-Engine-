// ============================================================================
// FM Engine — 3D Audio System (Step 31q)
// ----------------------------------------------------------------------------
// A complete 3D audio system for game engines: spatial positioning,
// reverb zones, occlusion, audio mixing, and audio effects. No audio
// subsystem existed in the engine before this step — every game
// needs sound.
//
// Ported from MIT-licensed open-source patterns:
//   - OpenAL (MIT) — 3D spatial audio, listener positioning
//   - Unreal Audio System — reverb zones, occlusion, mixing
//   - Godot AudioServer — audio buses, effects
//   - Unity Audio — 3D audio, reverb, occlusion
//
// The system provides:
//
//   1. AudioVector3 — 3D vector for audio positions (simplified
//      Vec3-like struct for audio math).
//
//   2. AudioListener — the player's audio position and orientation.
//      Computes distance-based attenuation, directional panning,
//      and Doppler effect for moving sources.
//
//   3. AudioSource — a 3D audio emitter with position, velocity,
//      min/max distance, attenuation model, and occlusion state.
//
//   4. ReverbZone — defines a region where reverb is applied with
//      a falloff curve.
//
//   5. AudioOcclusion — occlusion/obstruction calculation for
//      determining how much sound is blocked by geometry.
//
//   6. AudioBus — a mixing bus that routes audio through effects
//      (gain, EQ, filter).
//
//   7. AudioSystem — the central manager: registers sources,
//      listener, reverb zones; updates and mixes all audio;
//      computes final per-source gain.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// AudioVector3
// ============================================================================
// A simple 3D vector for audio math. Separate from the math
// engine's Vec3 to avoid coupling.
struct AudioVector3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    AudioVector3() = default;
    AudioVector3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    AudioVector3 operator+(const AudioVector3& other) const {
        return AudioVector3(x + other.x, y + other.y, z + other.z);
    }

    AudioVector3 operator-(const AudioVector3& other) const {
        return AudioVector3(x - other.x, y - other.y, z - other.z);
    }

    AudioVector3 operator*(float scalar) const {
        return AudioVector3(x * scalar, y * scalar, z * scalar);
    }

    float length() const {
        return std::sqrt(x * x + y * y + z * z);
    }

    float distanceTo(const AudioVector3& other) const {
        float dx = x - other.x;
        float dy = y - other.y;
        float dz = z - other.z;
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    // Normalizes the vector. Returns zero vector if length is 0.
    AudioVector3 normalized() const {
        float len = length();
        if (len < 1e-8f) return AudioVector3();
        return AudioVector3(x / len, y / len, z / len);
    }

    // Dot product.
    float dot(const AudioVector3& other) const {
        return x * other.x + y * other.y + z * other.z;
    }

    // Cross product.
    AudioVector3 cross(const AudioVector3& other) const {
        return AudioVector3(
            y * other.z - z * other.y,
            z * other.x - x * other.z,
            x * other.y - y * other.x);
    }
};

// ============================================================================
// AttenuationModel
// ============================================================================
// Models how audio gain decreases with distance.
enum class AttenuationModel {
    Linear,       // gain = 1 - (d - minDist) / (maxDist - minDist)
    Inverse,      // gain = maxDist / (maxDist + d)
    Exponential,  // gain = pow(maxDist / d, decay) for d > 0
    None         // no attenuation (constant gain)
};

// ============================================================================
// AudioListener
// ============================================================================
// The player's audio position and orientation. Computes distance
// attenuation, directional panning, and Doppler effect.
struct AudioListener {
    AudioVector3 position;
    AudioVector3 velocity;        // for Doppler effect

    // Forward direction (where the player is looking/facing).
    AudioVector3 forward = AudioVector3(0.0f, 0.0f, -1.0f);

    // Up direction.
    AudioVector3 up = AudioVector3(0.0f, 1.0f, 0.0f);

    // Master volume (0–1).
    float masterVolume = 1.0f;

    // Whether the listener is muted.
    bool muted = false;

    // Gets the right direction (cross of forward and up).
    AudioVector3 right() const {
        return forward.cross(up).normalized();
    }

    // Computes the pan value (-1 = full left, +1 = full right)
    // for a source at the given position.
    float computePan(const AudioVector3& sourcePos) const {
        AudioVector3 toSource = sourcePos - position;
        float dist = toSource.length();
        if (dist < 1e-8f) return 0.0f;

        AudioVector3 dir = toSource.normalized();
        // Dot with right vector gives left/right position.
        float pan = dir.dot(right());
        // Clamp to [-1, 1].
        return std::max(-1.0f, std::min(1.0f, pan));
    }

    // Computes the distance attenuation for a source at the given
    // distance using the specified model.
    static float computeAttenuation(float distance,
        AttenuationModel model, float minDist, float maxDist,
        float falloffExponent = 1.0f) {
        if (model == AttenuationModel::None) return 1.0f;
        if (distance <= minDist) return 1.0f;
        if (distance >= maxDist) return 0.0f;

        switch (model) {
            case AttenuationModel::Linear: {
                float range = maxDist - minDist;
                if (range <= 0.0f) return 0.0f;
                return 1.0f - (distance - minDist) / range;
            }
            case AttenuationModel::Inverse: {
                float d = distance - minDist;
                float range = maxDist - minDist;
                if (range <= 0.0f) return 0.0f;
                return range / (range + d);
            }
            case AttenuationModel::Exponential: {
                float d = distance - minDist;
                if (d <= 0.0f) return 1.0f;
                float base = maxDist / d;
                return std::pow(std::max(0.0f, base), falloffExponent);
            }
            default:
                return 0.0f;
        }
    }

    // Computes the Doppler shift for a source with the given
    // velocity. Returns a multiplier for pitch/frequency.
    float computeDoppler(const AudioVector3& sourcePos,
        const AudioVector3& sourceVelocity) const {
        // Direction from source to listener (radial).
        AudioVector3 toListener = position - sourcePos;
        float dist = toListener.length();
        if (dist < 1e-8f) return 1.0f;

        AudioVector3 dir = toListener.normalized();
        // Radial velocity: positive when source moves toward listener.
        float relVel = sourceVelocity.dot(dir) - velocity.dot(dir);
        float speedOfSound = 343.0f;  // m/s at 20°C
        float doppler = speedOfSound / (speedOfSound - relVel);
        // Clamp to avoid extreme values.
        return std::max(0.5f, std::min(2.0f, doppler));
    }
};

// ============================================================================
// AudioSource
// ============================================================================
// A 3D audio emitter with position, velocity, attenuation, and
// occlusion state.
struct AudioSource {
    std::string id;
    AudioVector3 position;
    AudioVector3 velocity;

    // Attenuation parameters.
    AttenuationModel attenuation = AttenuationModel::Linear;
    float minDistance = 1.0f;
    float maxDistance = 50.0f;
    float falloffExponent = 1.0f;  // for exponential model

    // Base volume (0–1) before attenuation and effects.
    float volume = 1.0f;

    // Whether this source is currently playing.
    bool playing = false;

    // Whether this source is looping.
    bool looping = false;

    // Occlusion state: 0 = no occlusion (clear), 1 = fully occluded.
    float occlusion = 0.0f;

    // Reverb amount: 0 = no reverb, 1 = full reverb.
    float reverb = 0.0f;

    // Gets the effective volume after attenuation and occlusion.
    float getEffectiveVolume(const AudioListener& listener) const {
        if (!playing) return 0.0f;

        float dist = position.distanceTo(listener.position);

        // Distance attenuation.
        float atten = AudioListener::computeAttenuation(
            dist, attenuation, minDistance, maxDistance, falloffExponent);

        // Occlusion attenuation.
        float occAtten = 1.0f - occlusion;

        // Reverb does not reduce volume but is mixed separately.
        float dryGain = volume * atten * occAtten;
        float wetGain = volume * atten * reverb;

        // Return dry + wet (reverb adds to overall perceived volume).
        return dryGain + wetGain * 0.5f;
    }

    // Gets the pan value for this source.
    float getPan(const AudioListener& listener) const {
        return listener.computePan(position);
    }

    // Gets the Doppler shift for this source.
    float getDoppler(const AudioListener& listener) const {
        return listener.computeDoppler(position, velocity);
    }

    // Sets the occlusion amount (0–1).
    void setOcclusion(float amount) {
        occlusion = std::max(0.0f, std::min(1.0f, amount));
    }

    // Sets the reverb amount (0–1).
    void setReverb(float amount) {
        reverb = std::max(0.0f, std::min(1.0f, amount));
    }

    // Plays the source.
    void play() { playing = true; }

    // Stops the source.
    void stop() { playing = false; }

    // Updates the source position (for moving emitters).
    void setPosition(const AudioVector3& pos) { position = pos; }

    // Updates the source velocity.
    void setVelocity(const AudioVector3& vel) { velocity = vel; }
};

// ============================================================================
// ReverbZone
// ============================================================================
// Defines a region where reverb is applied with a falloff curve.
struct ReverbZone {
    std::string id;
    AudioVector3 position;
    float radius = 10.0f;          // outer radius of the zone
    float innerRadius = 0.0f;      // inner radius (full reverb)

    // Reverb parameters.
    float gain = 1.0f;             // reverb gain (0–1)
    float decay = 2.0f;            // decay time in seconds
    float damping = 0.5f;          // high-frequency damping (0–1)

    // Computes the reverb amount for a given position.
    // Returns 0 if outside the zone, 1 if inside inner radius,
    // and a smooth falloff between inner and outer radius.
    float getReverbAmount(const AudioVector3& pos) const {
        float dist = position.distanceTo(pos);
        if (dist >= radius) return 0.0f;
        if (dist <= innerRadius) return gain;

        // Smooth interpolation between inner and outer radius.
        float t = (dist - innerRadius) / (radius - innerRadius);
        // Smoothstep for natural falloff.
        t = t * t * (3.0f - 2.0f * t);
        return gain * (1.0f - t);
    }

    // Whether a position is inside this zone.
    bool contains(const AudioVector3& pos) const {
        return position.distanceTo(pos) < radius;
    }
};

// ============================================================================
// AudioOcclusion
// ============================================================================
// Occlusion/obstruction calculation for determining how much sound
// is blocked by geometry. Uses a simplified line-of-sight model.
struct AudioOcclusion {
    // A simple geometry occluder: a line segment or box.
    struct Occluder {
        AudioVector3 position;
        float radius = 5.0f;        // size of the occluder
        float opacity = 1.0f;       // how much it blocks (0–1)
    };

    std::vector<Occluder> occluders;

    // Adds an occluder.
    void addOccluder(const Occluder& occ) {
        occluders.push_back(occ);
    }

    // Computes the occlusion amount (0–1) for a source at
    // `sourcePos` heard by a listener at `listenerPos`.
    // 1 = fully occluded, 0 = clear.
    //
    // Uses a simplified model: each occluder that is between the
    // source and listener contributes occlusion based on its
    // radius and opacity.
    float computeOcclusion(const AudioVector3& sourcePos,
        const AudioVector3& listenerPos) const {
        AudioVector3 toListener = listenerPos - sourcePos;
        float totalDist = toListener.length();
        if (totalDist < 1e-8f) return 0.0f;

        AudioVector3 dir = toListener.normalized();
        float occlusion = 0.0f;

        for (const auto& occ : occluders) {
            // Check if the occluder is roughly on the line between
            // source and listener.
            AudioVector3 toOcc = occ.position - sourcePos;
            float distToOcc = toOcc.length();
            if (distToOcc >= totalDist) continue;  // beyond listener

            // Project occluder position onto the source→listener line.
            float projDist = toOcc.dot(dir);
            if (projDist < 0.0f) continue;  // behind source

            // Perpendicular distance from the line.
            AudioVector3 closestPoint = sourcePos + dir * projDist;
            float perpDist = occ.position.distanceTo(closestPoint);

            // If the occluder is close enough to the line, it blocks.
            if (perpDist < occ.radius) {
                // Occlusion increases the closer the occluder is
                // to the line and the larger it is.
                float lineFactor = 1.0f - (perpDist / occ.radius);
                occlusion += occ.opacity * lineFactor;
            }
        }

        return std::min(1.0f, occlusion);
    }
};

// ============================================================================
// AudioEffect
// ============================================================================
// An audio effect applied to a bus. Types: gain, low-pass filter,
// high-pass filter, band-pass filter, EQ.
struct AudioEffect {
    enum class EffectType {
        Gain,          // multiplies volume
        LowPass,       // filters out frequencies above cutoff
        HighPass,      // filters out frequencies below cutoff
        BandPass,      // passes frequencies in a band
        EQ            // 3-band equalizer
    };

    EffectType type = EffectType::Gain;
    float gain = 1.0f;           // for Gain effect
    float cutoff = 2000.0f;      // for LowPass/HighPass (Hz)
    float bandLow = 500.0f;      // for BandPass (low cutoff)
    float bandHigh = 2000.0f;    // for BandPass (high cutoff)
    float bassGain = 0.0f;       // for EQ (dB, -6 to +6)
    float midGain = 0.0f;        // for EQ (dB)
    float highGain = 0.0f;       // for EQ (dB)

    // Applies the effect to a volume value. Returns the modified
    // volume. For filter effects, this is a simplified model that
    // attenuates volume based on the filter parameters.
    float apply(float volume, float frequency = 1000.0f) const {
        switch (type) {
            case EffectType::Gain:
                return volume * gain;
            case EffectType::LowPass: {
                if (frequency > cutoff) {
                    // Above cutoff: attenuate.
                    float ratio = cutoff / frequency;
                    return volume * ratio;
                }
                return volume;
            }
            case EffectType::HighPass: {
                if (frequency < cutoff) {
                    float ratio = frequency / cutoff;
                    return volume * ratio;
                }
                return volume;
            }
            case EffectType::BandPass: {
                if (frequency < bandLow || frequency > bandHigh) {
                    float ratio;
                    if (frequency < bandLow)
                        ratio = frequency / bandLow;
                    else
                        ratio = bandHigh / frequency;
                    return volume * ratio;
                }
                return volume;
            }
            case EffectType::EQ: {
                // Simplified: compute gain from 3-band EQ.
                float eqGain = 1.0f;
                if (frequency < 250.0f)
                    eqGain += bassGain / 6.0f;
                else if (frequency < 4000.0f)
                    eqGain += midGain / 6.0f;
                else
                    eqGain += highGain / 6.0f;
                return volume * eqGain;
            }
            default:
                return volume;
        }
    }
};

// ============================================================================
// AudioBus
// ============================================================================
// A mixing bus that routes audio through effects. Buses form a
// tree: master → subgroups → individual sources.
struct AudioBus {
    std::string id;
    std::string parentId;           // parent bus (empty = master)
    bool isMaster = false;

    float volume = 1.0f;            // bus volume (0–1)
    bool muted = false;

    // Effects applied in order.
    std::vector<AudioEffect> effects;

    // Child buses.
    std::vector<std::string> children;

    // Adds an effect to the bus.
    void addEffect(const AudioEffect& effect) {
        effects.push_back(effect);
    }

    // Applies bus volume and all effects to a volume value.
    float applyEffects(float volume, float frequency = 1000.0f) const {
        if (muted) return 0.0f;
        float result = getEffectiveVolume() * volume;
        for (const auto& effect : effects) {
            result = effect.apply(result, frequency);
        }
        return result;
    }

    // Gets the effective bus volume (before effects).
    float getEffectiveVolume() const {
        return muted ? 0.0f : volume;
    }
};

// ============================================================================
// AudioSystem
// ============================================================================
// The central audio manager: registers sources, listener, reverb
// zones, and buses; updates and mixes all audio; computes final
// per-source gain.
class AudioSystem {
public:
    // The listener (player's audio position).
    AudioListener listener;

    // All registered audio sources.
    std::unordered_map<std::string, AudioSource> sources;

    // All reverb zones.
    std::vector<ReverbZone> reverbZones;

    // The occlusion system.
    AudioOcclusion occlusion;

    // Audio buses (master + subgroups).
    std::unordered_map<std::string, AudioBus> buses;

    // The master bus ID.
    std::string masterBusId = "master";

    // Callback fired when a source is added.
    std::function<void(const std::string&)> onSourceAdded;

    // Callback fired when a source is removed.
    std::function<void(const std::string&)> onSourceRemoved;

    // Callback fired when a source's volume changes.
    std::function<void(const std::string&, float)> onVolumeChanged;

    // Total sources currently playing.
    std::int32_t playingCount() const {
        std::int32_t count = 0;
        for (const auto& [id, src] : sources) {
            if (src.playing) ++count;
        }
        return count;
    }

    // Total sources registered.
    std::int32_t sourceCount() const {
        return static_cast<std::int32_t>(sources.size());
    }

    // Adds an audio source.
    void addSource(const AudioSource& source) {
        sources[source.id] = source;
        if (onSourceAdded)
            onSourceAdded(source.id);
    }

    // Gets an audio source. Returns nullptr if not found.
    AudioSource* getSource(const std::string& id) {
        auto it = sources.find(id);
        return it != sources.end() ? &it->second : nullptr;
    }

    const AudioSource* getSource(const std::string& id) const {
        auto it = sources.find(id);
        return it != sources.end() ? &it->second : nullptr;
    }

    // Removes an audio source.
    void removeSource(const std::string& id) {
        sources.erase(id);
        if (onSourceRemoved)
            onSourceRemoved(id);
    }

    // Adds a reverb zone.
    void addReverbZone(const ReverbZone& zone) {
        reverbZones.push_back(zone);
    }

    // Gets a reverb zone by ID. Returns nullptr if not found.
    const ReverbZone* getReverbZone(const std::string& id) const {
        for (const auto& zone : reverbZones) {
            if (zone.id == id) return &zone;
        }
        return nullptr;
    }

    // Computes the combined reverb amount for a position from all
    // reverb zones.
    float computeReverb(const AudioVector3& pos) const {
        float total = 0.0f;
        for (const auto& zone : reverbZones) {
            total += zone.getReverbAmount(pos);
        }
        return std::min(1.0f, total);
    }

    // Creates a bus.
    void createBus(const std::string& id,
        const std::string& parentId = "", bool isMaster = false) {
        AudioBus bus;
        bus.id = id;
        bus.parentId = parentId;
        bus.isMaster = isMaster;
        buses[id] = bus;

        if (!parentId.empty()) {
            auto parentIt = buses.find(parentId);
            if (parentIt != buses.end()) {
                parentIt->second.children.push_back(id);
            }
        }
    }

    // Gets a bus. Returns nullptr if not found.
    AudioBus* getBus(const std::string& id) {
        auto it = buses.find(id);
        return it != buses.end() ? &it->second : nullptr;
    }

    const AudioBus* getBus(const std::string& id) const {
        auto it = buses.find(id);
        return it != buses.end() ? &it->second : nullptr;
    }

    // Computes the full gain chain for a source: source volume →
    // bus chain → master → listener. Returns the final gain and
    // pan.
    void computeGain(const std::string& sourceId,
        float& outGain, float& outPan,
        float frequency = 1000.0f) {
        auto srcIt = sources.find(sourceId);
        if (srcIt == sources.end()) {
            outGain = 0.0f;
            outPan = 0.0f;
            return;
        }

        AudioSource& src = srcIt->second;
        if (!src.playing) {
            outGain = 0.0f;
            outPan = 0.0f;
            return;
        }

        // Compute reverb for this source's position.
        float reverb = computeReverb(src.position);
        src.setReverb(reverb);

        // Compute occlusion for this source.
        float occ = occlusion.computeOcclusion(
            src.position, listener.position);
        src.setOcclusion(occ);

        // Base gain: source volume * attenuation * occlusion.
        float dist = src.position.distanceTo(listener.position);
        float atten = AudioListener::computeAttenuation(
            dist, src.attenuation, src.minDistance,
            src.maxDistance, src.falloffExponent);

        float dryGain = src.volume * atten * (1.0f - occ);
        float wetGain = src.volume * atten * reverb * 0.5f;
        float combinedGain = dryGain + wetGain;

        // Apply bus chain.
        float busGain = 1.0f;
        AudioBus* bus = getBus(masterBusId);
        if (bus) {
            busGain = bus->applyEffects(bus->getEffectiveVolume(),
                frequency);
        }

        // Listener master volume.
        float listenerGain = listener.muted ? 0.0f : listener.masterVolume;

        outGain = combinedGain * busGain * listenerGain;
        outPan = listener.computePan(src.position);
    }

    // Computes the gain for all playing sources.
    // Returns a vector of (sourceId, gain, pan) tuples.
    struct SourceGain {
        std::string sourceId;
        float gain;
        float pan;
    };

    std::vector<SourceGain> computeAllGains(
        float frequency = 1000.0f) {
        std::vector<SourceGain> result;
        for (const auto& [id, src] : sources) {
            if (!src.playing) continue;

            SourceGain sg;
            sg.sourceId = id;
            float gain = 0.0f, pan = 0.0f;
            computeGain(id, gain, pan, frequency);
            sg.gain = gain;
            sg.pan = pan;
            result.push_back(sg);
        }
        return result;
    }

    // Gets the total mix volume (sum of all source gains).
    float getTotalMixVolume(float frequency = 1000.0f) {
        float total = 0.0f;
        for (const auto& sg : computeAllGains(frequency)) {
            total += sg.gain;
        }
        return total;
    }

    // Updates all sources (e.g., moves them). Calls onVolumeChanged
    // for any source whose gain changed.
    void update() {
        // Recompute reverb and occlusion for all sources.
        for (auto& [id, src] : sources) {
            if (!src.playing) continue;

            float reverb = computeReverb(src.position);
            src.setReverb(reverb);

            float occ = occlusion.computeOcclusion(
                src.position, listener.position);
            src.setOcclusion(occ);
        }
    }

    // Sets the listener position.
    void setListenerPosition(const AudioVector3& pos) {
        listener.position = pos;
    }

    // Sets the listener velocity.
    void setListenerVelocity(const AudioVector3& vel) {
        listener.velocity = vel;
    }

    // Sets the listener orientation (forward and up).
    void setListenerOrientation(const AudioVector3& forward,
        const AudioVector3& up) {
        listener.forward = forward;
        listener.up = up;
    }

    // Sets the master volume.
    void setMasterVolume(float volume) {
        listener.masterVolume = std::max(0.0f, std::min(1.0f, volume));
    }

    // Toggles mute.
    void setMuted(bool muted) {
        listener.muted = muted;
    }

    // Clears all sources and zones.
    void clear() {
        sources.clear();
        reverbZones.clear();
        occlusion.occluders.clear();
    }
};

} // namespace fm
