// ============================================================================
// FM Engine — Audio Music & Mixer System (Step 31x)
// ----------------------------------------------------------------------------
// A complete music system for game engines: music tracks, crossfade
// transitions, state-based dynamic music, and audio fades. Builds on
// the existing AudioMixer (Step 27j), AudioStreamPlayer (Step 27z),
// and AudioDSP (Step 27q).
//
//   * MusicTrack — a music track definition: clip, volume, loop,
//     fade in/out times, and metadata.
//   * MusicState — a gameplay state that triggers music (e.g.
//     "Menu", "Battle", "Exploration", "Victory", "Defeat").
//   * MusicTransition — a crossfade between two tracks: duration,
//     easing, and the fade curves.
//   * MusicSystem — manages music tracks, current state, transitions,
//     and dynamic music switching. Supports:
//       - Crossfade between tracks
//       - State-based music (gameplay state triggers music)
//       - Priority-based transitions (higher priority interrupts)
//       - Fade in/out on track start/stop
//       - Music ducking (lower volume during dialogue/effects)
//       - Loop points for seamless playback
//   * AudioFade — a standalone audio fade utility for any bus.
//
// Ported from FMOD, Godot AudioStreamPlayer, Unity AudioMixer
// (MIT licensed open-source patterns).
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AudioMixer.h"
#include "AudioStreamPlayer.h"
#include "AudioDSP.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// MusicTrack
// ============================================================================
// A music track definition.
struct MusicTrack {
    std::string id;
    std::string name;

    // Audio clip (PCM data).
    std::shared_ptr<AudioClip> clip;

    // Playback properties.
    float volume = 0.8f;        // 0–1
    bool loop = true;           // loop the track
    float fadeInTime = 1.0f;    // seconds to fade in
    float fadeOutTime = 1.0f;   // seconds to fade out

    // Loop points (seconds). If set, loops between these times.
    float loopStart = 0.0f;
    float loopEnd = 0.0f;

    // Metadata.
    std::string category;       // "menu", "battle", "exploration", etc.
    int priority = 0;           // higher priority can interrupt lower
    bool isMusic = true;        // true = music, false = ambient

    // Whether this track is currently playing.
    bool isPlaying = false;

    // Current playback position (seconds).
    float position = 0.0f;

    // Gets the duration of the track.
    float getDuration() const {
        if (!clip) return 0.0f;
        return clip->duration();
    }
};

// ============================================================================
// MusicState
// ============================================================================
// A gameplay state that triggers music.
struct MusicState {
    std::string id;             // "menu", "battle", "exploration"
    std::string name;
    int priority = 0;           // higher priority interrupts lower
    float transitionTime = 2.0f;  // crossfade duration when switching

    // The track to play when this state is entered.
    std::string trackId;

    MusicState() = default;
    MusicState(const std::string& id, const std::string& name,
               const std::string& track, int prio = 0,
               float trans = 2.0f)
        : id(id), name(name), priority(prio),
          transitionTime(trans), trackId(track) {}
};

// ============================================================================
// MusicTransition
// ============================================================================
// A crossfade between two tracks.
struct MusicTransition {
    std::string fromTrackId;
    std::string toTrackId;
    float duration = 2.0f;      // crossfade duration (seconds)
    float elapsed = 0.0f;       // time elapsed in transition
    bool active = false;
    bool completed = false;

    // Easing: linear or smoothstep.
    enum class Easing { Linear, SmoothStep };
    Easing easing = Easing::SmoothStep;

    void start(const std::string& from, const std::string& to, float dur) {
        fromTrackId = from;
        toTrackId = to;
        duration = dur;
        elapsed = 0.0f;
        active = true;
        completed = false;
    }

    bool update(float dt) {
        if (!active) return true;
        elapsed += dt;
        if (elapsed >= duration) {
            active = false;
            completed = true;
            return true;
        }
        return false;
    }

    float getFactor() const {
        if (duration <= 0.0f) return 1.0f;
        return std::min(1.0f, elapsed / duration);
    }

    float getEasedFactor() const {
        float t = getFactor();
        if (easing == Easing::SmoothStep) {
            return t * t * (3.0f - 2.0f * t);
        }
        return t;
    }

    void reset() {
        active = false;
        completed = false;
        elapsed = 0.0f;
    }
};

// ============================================================================
// AudioFade
// ============================================================================
// A standalone audio fade utility for any audio bus.
struct AudioFade {
    enum class Direction { In, Out };

    Direction direction = Direction::In;
    float targetVolume = 1.0f;
    float startVolume = 0.0f;
    float currentVolume = 0.0f;
    float duration = 1.0f;
    float elapsed = 0.0f;
    bool active = false;
    bool completed = false;

    void start(float from, float to, float dur, Direction dir = Direction::In) {
        startVolume = from;
        targetVolume = to;
        currentVolume = from;
        duration = dur > 0.0f ? dur : 0.001f;
        elapsed = 0.0f;
        direction = dir;
        active = true;
        completed = false;
    }

    bool update(float dt) {
        if (!active) return true;
        elapsed += dt;
        float t = std::min(1.0f, elapsed / duration);
        currentVolume = startVolume + (targetVolume - startVolume) * t;
        if (elapsed >= duration) {
            currentVolume = targetVolume;
            active = false;
            completed = true;
            return true;
        }
        return false;
    }

    void reset() {
        active = false;
        completed = false;
        elapsed = 0.0f;
    }
};

// ============================================================================
// MusicSystem
// ============================================================================
// Manages music tracks, current state, transitions, and dynamic
// music switching.
class MusicSystem {
public:
    // All registered music tracks.
    std::unordered_map<std::string, MusicTrack> tracks;

    // All registered music states.
    std::unordered_map<std::string, MusicState> states;

    // The currently active state.
    std::string currentState;

    // The currently playing track ID.
    std::string currentTrackId;

    // The active transition (if any).
    MusicTransition transition;
    // Whether the last transition just completed (for progress reporting).
    bool transitionCompleted_ = false;

    // The music bus volume (0–1).
    float busVolume = 1.0f;

    // Music ducking: lowers music volume during dialogue/effects.
    float duckVolume = 0.3f;        // target volume when ducked
    bool isDucked = false;
    float duckTransitionTime = 0.3f;

    // Callback when the music state changes.
    std::function<void(const std::string& fromState, const std::string& toState)>
        onStateChanged;

    // Callback when a track starts playing.
    std::function<void(const std::string& trackId)> onTrackStarted;

    // Callback when a track stops.
    std::function<void(const std::string& trackId)> onTrackStopped;

    // Callback when a transition completes.
    std::function<void(const std::string& fromTrack, const std::string& toTrack)>
        onTransitionComplete;

    // Adds a music track. Returns true if successful.
    bool addTrack(const MusicTrack& track) {
        if (track.id.empty() || !track.clip) return false;
        tracks[track.id] = track;
        return true;
    }

    // Gets a track by ID. Returns nullptr if not found.
    MusicTrack* getTrack(const std::string& id) {
        auto it = tracks.find(id);
        return it != tracks.end() ? &it->second : nullptr;
    }
    const MusicTrack* getTrack(const std::string& id) const {
        auto it = tracks.find(id);
        return it != tracks.end() ? &it->second : nullptr;
    }

    // Adds a music state. Returns true if successful.
    bool addState(const MusicState& state) {
        if (state.id.empty() || state.trackId.empty()) return false;
        states[state.id] = state;
        return true;
    }

    // Gets a state by ID. Returns nullptr if not found.
    MusicState* getState(const std::string& id) {
        auto it = states.find(id);
        return it != states.end() ? &it->second : nullptr;
    }

    // Switches to a state. If the state has a track, starts playing it
    // with a crossfade from the current track. Returns true if the
    // state was found and the transition started.
    bool switchToState(const std::string& stateId) {
        auto* state = getState(stateId);
        if (!state) return false;

        std::string prevState = currentState;
        std::string prevTrack = currentTrackId;

        // Check priority: if the current state has higher priority,
        // don't switch (unless same track).
        auto* prevStateObj = getState(prevState);
        if (prevStateObj && prevStateObj->priority > state->priority &&
            state->trackId != prevStateObj->trackId) {
            // Current state has higher priority — don't interrupt.
            return false;
        }

        currentState = stateId;

        // Check if the target track is different from current.
        if (state->trackId == currentTrackId && !currentTrackId.empty()) {
            // Same track — no transition needed.
            if (onStateChanged)
                onStateChanged(prevState, stateId);
            return true;
        }

        // Start a crossfade transition.
        std::string fromTrack = currentTrackId.empty() ? "__silence__" : currentTrackId;
        transitionCompleted_ = false;
        transition.start(fromTrack, state->trackId, state->transitionTime);

        // Stop the old track immediately (the transition handles the
        // fade-out visually; the track itself is no longer "playing").
        if (fromTrack != "__silence__") {
            auto* oldTrack = getTrack(fromTrack);
            if (oldTrack) {
                oldTrack->isPlaying = false;
            }
        }

        if (onStateChanged)
            onStateChanged(prevState, stateId);

        return true;
    }

    // Plays a track directly (no state). Starts with fade-in.
    void playTrack(const std::string& trackId) {
        auto* track = getTrack(trackId);
        if (!track) return;

        std::string prevTrack = currentTrackId;
        currentTrackId = trackId;
        track->isPlaying = true;
        track->position = 0.0f;

        // Start a fade-in (multiplier 0→1).
        if (track->fadeInTime > 0.0f) {
            fadeIn_.start(0.0f, 1.0f,
                          track->fadeInTime, AudioFade::Direction::In);
        } else {
            fadeIn_.reset();
        }

        if (onTrackStarted)
            onTrackStarted(trackId);
    }

    // Stops the current track with fade-out.
    void stopTrack(float fadeOutTime = -1.0f) {
        if (currentTrackId.empty()) return;

        auto* track = getTrack(currentTrackId);
        if (track) {
            float fade = (fadeOutTime < 0.0f) ? track->fadeOutTime : fadeOutTime;
            track->isPlaying = false;
            if (fade > 0.0f) {
                fadeOut_.start(1.0f, 0.0f, fade,
                               AudioFade::Direction::Out);
            } else {
                fadeOut_.reset();
            }
        }

        if (onTrackStopped)
            onTrackStopped(currentTrackId);
    }

    // Duck the music (lower volume for dialogue/effects).
    void duck() {
        if (!isDucked) {
            isDucked = true;
            duckFade_.start(1.0f, duckVolume,
                            duckTransitionTime, AudioFade::Direction::Out);
        }
    }

    // Unduck the music (restore volume).
    void unduck() {
        if (isDucked) {
            isDucked = false;
            duckFade_.start(duckVolume, 1.0f,
                            duckTransitionTime, AudioFade::Direction::In);
        }
    }

    // Gets the current effective music volume (after track volume,
    // ducking, and fading).
    float getEffectiveVolume() const {
        auto* track = getCurrentTrack();
        // If a fade-out is active, apply it regardless of isPlaying
        // (the audio is still audible during the fade-out).
        if (!track || (!track->isPlaying && !fadeOut_.active)) return 0.0f;
        if (!track) return 0.0f;

        float vol = track->volume * busVolume;

        // Apply fade multipliers.
        if (fadeIn_.active) {
            vol *= fadeIn_.currentVolume;
        } else if (fadeOut_.active) {
            vol *= fadeOut_.currentVolume;
        }

        // Apply ducking multiplier.
        if (isDucked) {
            if (duckFade_.active) {
                vol *= duckFade_.currentVolume;
            } else {
                vol *= duckVolume;
            }
        }
        return vol;
    }

    // Updates the music system. Call once per frame.
    void update(float dt) {
        if (dt <= 0.0f) return;

        // Update transition.
        if (transition.active) {
            bool completed = transition.update(dt);
            if (completed) {
                // Transition complete — ensure new track is playing.
                // (Old track was already stopped when transition started.)
                if (!transition.toTrackId.empty()) {
                    auto* newTrack = getTrack(transition.toTrackId);
                    if (newTrack) {
                        newTrack->isPlaying = true;
                        currentTrackId = transition.toTrackId;
                        if (onTrackStarted)
                            onTrackStarted(transition.toTrackId);
                    }
                }
                if (onTransitionComplete) {
                    onTransitionComplete(transition.fromTrackId,
                                         transition.toTrackId);
                }
                transitionCompleted_ = true;
                transition.reset();
            }
        }

        // Update fade in/out.
        fadeIn_.update(dt);
        fadeOut_.update(dt);
        duckFade_.update(dt);

        // Update track positions.
        for (auto& [id, track] : tracks) {
            if (track.isPlaying && track.clip) {
                float clipDur = track.getDuration();
                if (clipDur > 0.0f) {
                    track.position += dt;
                    // Loop handling.
                    if (track.loop) {
                        if (track.loopEnd > track.loopStart && track.loopEnd > 0.0f) {
                            if (track.position >= track.loopEnd) {
                                track.position = track.loopStart;
                            }
                        } else if (track.position >= clipDur) {
                            track.position = 0.0f;
                        }
                    } else if (track.position >= clipDur) {
                        track.isPlaying = false;
                        track.position = clipDur;
                        if (onTrackStopped)
                            onTrackStopped(id);
                    }
                }
            }
        }
    }

    // Gets the current playing track. Returns nullptr if none.
    MusicTrack* getCurrentTrack() {
        if (currentTrackId.empty()) return nullptr;
        return getTrack(currentTrackId);
    }
    const MusicTrack* getCurrentTrack() const {
        if (currentTrackId.empty()) return nullptr;
        return getTrack(currentTrackId);
    }

    // Checks if a specific track is playing.
    bool isTrackPlaying(const std::string& trackId) const {
        auto it = tracks.find(trackId);
        return it != tracks.end() && it->second.isPlaying;
    }

    // Checks if any transition is in progress.
    bool isTransitioning() const { return transition.active; }

    // Gets the transition progress (0 = just started, 1 = complete).
    float getTransitionProgress() const {
        if (!transition.active) {
            return transitionCompleted_ ? 1.0f : 0.0f;
        }
        return transition.getEasedFactor();
    }

    // Clears all tracks and states.
    void clear() {
        for (auto& [id, track] : tracks) {
            track.isPlaying = false;
        }
        tracks.clear();
        states.clear();
        currentState.clear();
        currentTrackId.clear();
        transitionCompleted_ = false;
        transition.reset();
        fadeIn_.reset();
        fadeOut_.reset();
        duckFade_.reset();
        isDucked = false;
    }

private:
    AudioFade fadeIn_;
    AudioFade fadeOut_;
    AudioFade duckFade_;
};

} // namespace fm
