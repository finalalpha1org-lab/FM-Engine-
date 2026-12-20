// ============================================================================
// FM Engine — Cutscene System (Step 28a)
// ----------------------------------------------------------------------------
// A cinematic sequencing system for orchestrating animations, scene
// transitions, camera movements, and timed events in a timeline.
// Ported from Godot's Cutscene2 (MIT licensed).
//
//   CutsceneTrack    — a single track on the timeline: animation,
//                      scene, camera, event, or audio
//   CutsceneClip     — a named timeline of tracks with duration,
//                      loop support, and playback control
//   CutscenePlayer   — plays a clip: advances time, fires track
//                      actions at their scheduled times, manages
//                      AnimationPlayer/SceneManager integration
//   CutsceneManager  — manages multiple clips with load/save
//
// Cutscenes enable cinematic storytelling, demo reels, intro/outro
// sequences, and gameplay showcases by combining animated properties,
// scene switches, camera moves, and events on a single timeline.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include "animation/AnimationPlayer.h"
#include "core/Math.h"
#include "ecs/SceneManager.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// CutsceneTrack — a single track on the timeline
// ============================================================================

// The type of a cutscene track.
enum class TrackType {
    Animation,   // play/stop an animation on an AnimationPlayer
    Scene,       // switch to a scene via SceneManager
    Camera,      // set camera position/rotation
    Event,       // fire a custom callback at a time
    Audio,       // play/stop audio on an AudioStreamPlayer
    Wait,        // wait marker (no action, just a time point)
};

// Action to take when a track fires.
enum class TrackAction {
    Start,       // begin the action (play animation, switch scene, etc.)
    Stop,        // end the action (stop animation, etc.)
    Set,         // set a value (camera position, etc.)
};

// A single track on the cutscene timeline. Tracks are identified
// by name and fire at a specific time with an action.
struct CutsceneTrack {
    std::string name;
    TrackType   type = TrackType::Event;
    TrackAction action = TrackAction::Start;
    float       time = 0.0f;          // time on the timeline (seconds)
    float       duration = 0.0f;      // for timed actions (camera moves)

    // Animation track: animation name to play/stop.
    std::string animationName;
    // Scene track: target scene name.
    std::string sceneName;
    // Camera track: target position/rotation.
    Vec3 cameraPosition{0.0f, 0.0f, 0.0f};
    Vec3 cameraRotation{0.0f, 0.0f, 0.0f};
    // Audio track: clip name.
    std::string audioName;
    // Event track: callback to fire.
    std::function<void()> eventCallback;

    bool operator==(const CutsceneTrack& o) const {
        return name == o.name && type == o.type && action == o.action &&
               std::fabs(time - o.time) < 1e-6f;
    }
};

// ============================================================================
// CutsceneClip — a named timeline of tracks
// ============================================================================

// Playback state of a cutscene clip.
enum class ClipState {
    Idle,        // not playing
    Playing,     // actively playing
    Paused,      // paused at current time
    Finished,    // reached the end
};

// A cutscene clip: a named timeline of tracks with duration,
// loop support, and playback control.
class CutsceneClip {
public:
    CutsceneClip() = default;

    // ---- Metadata ----

    std::string name = "clip";

    // ---- Tracks ----

    // Adds a track to the clip. Returns a pointer to the added track.
    CutsceneTrack* addTrack(CutsceneTrack track) {
        tracks_.push_back(std::move(track));
        // Sort by time for efficient playback.
        std::sort(tracks_.begin(), tracks_.end(),
                  [](const CutsceneTrack& a, const CutsceneTrack& b) {
                      return a.time < b.time;
                  });
        return &tracks_.back();
    }

    // Adds a track with simplified parameters.
    CutsceneTrack* addAnimationTrack(const std::string& trackName,
                                     const std::string& animName,
                                     float time, TrackAction action = TrackAction::Start) {
        CutsceneTrack t;
        t.name = trackName;
        t.type = TrackType::Animation;
        t.action = action;
        t.time = time;
        t.animationName = animName;
        return addTrack(std::move(t));
    }

    CutsceneTrack* addSceneTrack(const std::string& trackName,
                                 const std::string& sceneName,
                                 float time, TrackAction action = TrackAction::Start) {
        CutsceneTrack t;
        t.name = trackName;
        t.type = TrackType::Scene;
        t.action = action;
        t.time = time;
        t.sceneName = sceneName;
        return addTrack(std::move(t));
    }

    CutsceneTrack* addCameraTrack(const std::string& trackName,
                                  const Vec3& position, const Vec3& rotation,
                                  float time, float duration = 0.0f) {
        CutsceneTrack t;
        t.name = trackName;
        t.type = TrackType::Camera;
        t.action = TrackAction::Set;
        t.time = time;
        t.duration = duration;
        t.cameraPosition = position;
        t.cameraRotation = rotation;
        return addTrack(std::move(t));
    }

    CutsceneTrack* addEventTrack(const std::string& trackName,
                                 float time,
                                 std::function<void()> callback) {
        CutsceneTrack t;
        t.name = trackName;
        t.type = TrackType::Event;
        t.action = TrackAction::Start;
        t.time = time;
        t.eventCallback = std::move(callback);
        return addTrack(std::move(t));
    }

    CutsceneTrack* addWaitTrack(const std::string& trackName, float time) {
        CutsceneTrack t;
        t.name = trackName;
        t.type = TrackType::Wait;
        t.action = TrackAction::Start;
        t.time = time;
        return addTrack(std::move(t));
    }

    // Removes a track by name.
    bool removeTrack(const std::string& trackName) {
        for (auto it = tracks_.begin(); it != tracks_.end(); ++it) {
            if (it->name == trackName) {
                tracks_.erase(it);
                return true;
            }
        }
        return false;
    }

    // Removes all tracks.
    void clear() { tracks_.clear(); }

    // ---- Access ----

    const std::vector<CutsceneTrack>& tracks() const { return tracks_; }
    const CutsceneTrack* trackAt(size_t index) const {
        if (index >= tracks_.size()) return nullptr;
        return &tracks_[index];
    }
    CutsceneTrack* trackAt(size_t index) {
        if (index >= tracks_.size()) return nullptr;
        return &tracks_[index];
    }

    size_t trackCount() const { return tracks_.size(); }
    bool empty() const { return tracks_.empty(); }

    // Duration of the clip (max track time + optional tail).
    float duration() const;

    // First track time.
    float startTime() const {
        if (tracks_.empty()) return 0.0f;
        return tracks_.front().time;
    }

    // Last track time.
    float endTime() const {
        if (tracks_.empty()) return 0.0f;
        return tracks_.back().time;
    }

    // Finds the index of the next track at or after the given time.
    // Returns tracks_.size() if no track is found.
    size_t findNextTrackIndex(float time) const;

    // ---- Loop ----

    void setLoop(bool loop) { loop_ = loop; }
    bool loop() const { return loop_; }

    void setLoopCount(int count) { loopCount_ = count; }
    int loopCount() const { return loopCount_; }

    void setTailDuration(float sec) { tailDuration_ = sec; }
    float tailDuration() const { return tailDuration_; }

private:
    std::vector<CutsceneTrack> tracks_;
    bool loop_ = false;
    int loopCount_ = 0;          // 0 = loop forever
    float tailDuration_ = 0.0f;  // extra time after last track
};

// ============================================================================
// CutscenePlayer — plays a clip
// ============================================================================

// Events fired by the cutscene player.
struct CutsceneEvents {
    std::function<void()> onStarted;
    std::function<void()> onStopped;
    std::function<void()> onPaused;
    std::function<void()> onResumed;
    std::function<void()> onFinished;
    std::function<void(const std::string&)> onTrackFired;
    std::function<void(float)> onTimeChanged;
};

// Plays a CutsceneClip: advances time, fires track actions at their
// scheduled times, and manages AnimationPlayer/SceneManager integration.
class CutscenePlayer {
public:
    CutscenePlayer() = default;

    // ---- Clip management ----

    // Sets the clip to play. If currently playing, restarts.
    void setClip(const CutsceneClip* clip) {
        clip_ = clip;
        if (isPlaying()) {
            play();
        } else {
            reset();
        }
    }

    // Gets the current clip.
    const CutsceneClip* clip() const { return clip_; }

    // Checks if a clip is set.
    bool hasClip() const { return clip_ != nullptr; }

    // ---- Playback control ----

    // Starts playback from the beginning (or resumes if paused).
    void play();

    // Plays from a specific time in seconds.
    void playFrom(float time);

    // Pauses playback at the current time.
    void pause();

    // Resumes playback from the paused time.
    void resume();

    // Stops playback and resets to the beginning.
    void stop();

    // Resets playback position to the start (without firing events).
    void reset();

    // Restarts playback from the beginning.
    void restart();

    // ---- State ----

    ClipState state() const { return state_; }
    bool isPlaying() const { return state_ == ClipState::Playing; }
    bool isPaused() const { return state_ == ClipState::Paused; }
    bool isIdle() const { return state_ == ClipState::Idle; }
    bool isFinished() const { return state_ == ClipState::Finished; }

    // Current playback time in seconds.
    float currentTime() const { return currentTime_; }

    // Clip duration in seconds.
    float duration() const { return clip_ ? clip_->duration() : 0.0f; }

    // Progress in [0, 1].
    float progress() const;

    // ---- Integration ----

    // Attaches an AnimationPlayer for animation track integration.
    void setAnimationPlayer(AnimationPlayer* player) { animPlayer_ = player; }
    AnimationPlayer* animationPlayer() const { return animPlayer_; }

    // Attaches a SceneManager for scene track integration.
    void setSceneManager(SceneManager* manager) { sceneManager_ = manager; }
    SceneManager* sceneManager() const { return sceneManager_; }

    // Sets camera position/rotation (for camera track integration).
    void setCameraPosition(const Vec3& pos) { cameraPosition_ = pos; }
    Vec3 cameraPosition() const { return cameraPosition_; }
    void setCameraRotation(const Vec3& rot) { cameraRotation_ = rot; }
    Vec3 cameraRotation() const { return cameraRotation_; }

    // ---- Events ----

    void setEvents(CutsceneEvents events) { events_ = events; }
    const CutsceneEvents& events() const { return events_; }

    // ---- Update ----

    // Advances playback by dt seconds. Must be called each frame/tick.
    void update(float dt);

    // ---- Serialization ----

    // Serializes the clip to a JSON-like string.
    std::string serialize() const;

    // Deserializes a clip from a JSON-like string.
    bool deserialize(const std::string& data, CutsceneClip& out);

private:
    const CutsceneClip* clip_ = nullptr;
    ClipState state_ = ClipState::Idle;
    float currentTime_ = 0.0f;
    int loopsPlayed_ = 0;

    // Integration.
    AnimationPlayer* animPlayer_ = nullptr;
    SceneManager* sceneManager_ = nullptr;

    // Camera state.
    Vec3 cameraPosition_{0.0f, 0.0f, 0.0f};
    Vec3 cameraRotation_{0.0f, 0.0f, 0.0f};

    // Events.
    CutsceneEvents events_;

    // Next track index to fire.
    size_t nextTrackIndex_ = 0;

    // Fires a track action.
    void fireTrack(const CutsceneTrack& track);

    // Checks if the clip has finished.
    bool checkFinished();
};

// ============================================================================
// CutsceneManager — manages multiple clips
// ============================================================================

// Manages a collection of CutsceneClips. Handles creation, lookup,
// and persistence.
class CutsceneManager {
public:
    CutsceneManager() = default;

    // ---- Clip management ----

    // Adds a clip. Returns true on success, false if name exists.
    bool addClip(const CutsceneClip& clip) {
        if (clips_.find(clip.name) != clips_.end()) return false;
        clips_[clip.name] = clip;
        return true;
    }

    // Adds a clip (moves ownership).
    CutsceneClip* addClip(CutsceneClip&& clip) {
        auto it = clips_.find(clip.name);
        if (it != clips_.end()) return nullptr;
        auto [newIt, _] = clips_.emplace(clip.name, std::move(clip));
        return &newIt->second;
    }

    // Removes a clip by name.
    bool removeClip(const std::string& name) {
        return clips_.erase(name) > 0;
    }

    // Gets a clip by name. Returns nullptr if not found.
    const CutsceneClip* getClip(const std::string& name) const {
        auto it = clips_.find(name);
        return it != clips_.end() ? &it->second : nullptr;
    }

    CutsceneClip* getClip(const std::string& name) {
        auto it = clips_.find(name);
        return it != clips_.end() ? &it->second : nullptr;
    }

    bool hasClip(const std::string& name) const {
        return clips_.find(name) != clips_.end();
    }

    size_t clipCount() const { return clips_.size(); }

    // Removes all clips.
    void clear() { clips_.clear(); }

    // All clip names (sorted).
    std::vector<std::string> clipNames() const {
        std::vector<std::string> names;
        for (const auto& [name, _] : clips_) names.push_back(name);
        std::sort(names.begin(), names.end());
        return names;
    }

private:
    std::map<std::string, CutsceneClip> clips_;
};

} // namespace fm
