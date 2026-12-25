#pragma once
// FM Engine — Skeletal animation player.
//
// Plays skeletal animation clips on a Skeleton, following the skeletal /
// spine animation pattern of Defold (Apache-2.0) and Cocos2d-x (BSD).
// Each clip holds per-bone tracks of position/rotation/scale keyframes;
// update(dt) advances the playback clock and applies the sampled
// transforms to the skeleton bones.

#include "animation/Skeleton.h"
#include "core/Math.h"

#include <map>
#include <string>
#include <vector>

namespace fm {

struct BoneKeyframe {
    float time = 0.0f;
    fm::Vec3 position{0.0f, 0.0f, 0.0f};
    fm::Quat rotation = fm::Quat::identity();
    fm::Vec3 scale{1.0f, 1.0f, 1.0f};
};

using BoneTrack = std::vector<BoneKeyframe>;

struct SkeletalClip {
    std::string name;
    float duration = 0.0f;
    // Bone name -> animation track.
    std::map<std::string, BoneTrack> boneTracks;
};

class SkeletalAnimationPlayer {
public:
    // Adds a clip. Duplicate names are rejected (returns false).
    bool addClip(const SkeletalClip& p_clip) {
        if (clips_.find(p_clip.name) != clips_.end()) {
            return false;
        }
        clips_.emplace(p_clip.name, p_clip);
        return true;
    }

    bool hasClip(const std::string& p_name) const {
        return clips_.find(p_name) != clips_.end();
    }

    // Starts playback of p_name from the beginning.
    bool play(const std::string& p_name) {
        auto it = clips_.find(p_name);
        if (it == clips_.end()) return false;
        current_ = &it->second;
        time_ = 0.0f;
        playing_ = true;
        return true;
    }

    void pause() { playing_ = false; }
    void stop() {
        playing_ = false;
        time_ = 0.0f;
    }

    bool isPlaying() const { return playing_; }
    float time() const { return time_; }
    const SkeletalClip* current() const { return current_; }

    // Advances playback by p_dt seconds and applies the sampled bone
    // transforms to the skeleton. Wraps to the start when looping.
    void update(Skeleton& p_skeleton, float p_dt, bool p_loop = false) {
        if (!playing_ || !current_) return;
        time_ += p_dt;
        if (time_ >= current_->duration) {
            if (p_loop) {
                time_ = fmodf(time_, current_->duration);
            } else {
                time_ = current_->duration;
                playing_ = false;
            }
        }
        applyToSkeleton(p_skeleton, time_);
    }

    // Applies the current time's sampled transforms to the skeleton.
    void applyToSkeleton(Skeleton& p_skeleton, float p_time) const {
        if (!current_) return;
        for (const auto& [boneName, track] : current_->boneTracks) {
            int idx = p_skeleton.findBone(boneName);
            if (idx < 0) continue;
            BoneKeyframe sampled = sample(track, p_time);
            Bone& bone = p_skeleton.bone(idx);
            bone.localPosition = sampled.position;
            bone.localRotation = sampled.rotation.normalized();
            bone.localScale = sampled.scale;
        }
        p_skeleton.computeWorldTransforms();
    }

private:
    // Samples the track at p_time with linear interpolation (position and
    // scale) and normalized-lerp for rotation.
    static BoneKeyframe sample(const BoneTrack& p_track, float p_time) {
        if (p_track.empty()) {
            return BoneKeyframe{};
        }
        if (p_time <= p_track.front().time) {
            return p_track.front();
        }
        if (p_time >= p_track.back().time) {
            return p_track.back();
        }
        for (size_t i = 0; i + 1 < p_track.size(); ++i) {
            const BoneKeyframe& a = p_track[i];
            const BoneKeyframe& b = p_track[i + 1];
            if (p_time >= a.time && p_time <= b.time) {
                float t = (b.time - a.time) > 0.0f
                              ? (p_time - a.time) / (b.time - a.time)
                              : 0.0f;
                BoneKeyframe out;
                out.time = p_time;
                out.position = a.position.lerp(b.position, t);
                out.scale = a.scale.lerp(b.scale, t);
                // Normalized-lerp for rotation (no slerp in FM Math.h):
                // component-wise lerp, then normalize.
                fm::Quat r(
                    a.rotation.x + (b.rotation.x - a.rotation.x) * t,
                    a.rotation.y + (b.rotation.y - a.rotation.y) * t,
                    a.rotation.z + (b.rotation.z - a.rotation.z) * t,
                    a.rotation.w + (b.rotation.w - a.rotation.w) * t);
                out.rotation = r.normalized();
                return out;
            }
        }
        return p_track.back();
    }

    std::map<std::string, SkeletalClip> clips_;
    const SkeletalClip* current_ = nullptr;
    float time_ = 0.0f;
    bool playing_ = false;
};

} // namespace fm
