// ============================================================================
// FM Engine — 2D Skeletal Animation System (Option V)
// ----------------------------------------------------------------------------
// A complete 2D skeletal animation system: bone hierarchies, forward
// kinematics, skinning, keyframe animation playback, and 2D inverse
// kinematics. Ported from the architectural patterns of Godot's Skeleton2D,
// Bone2D, and SkeletonModificationStack2D (MIT licensed), and inspired
// by Spine and DragonBones 2D skeletal animation systems.
//
// Godot's 2D skeletal animation works by:
//   1. A Skeleton2D parents a hierarchy of Bone2D nodes.
//   2. Each Bone2D has a rest (bind) pose relative to its parent.
//   3. Animation clips animate bone local transforms (rotation, position,
//      scale) over time.
//   4. Forward kinematics computes world transforms by walking the bone
//      tree from root to leaves.
//   5. Skinning deforms 2D vertices by blending their rest positions
//      with bone influences (linear blend skinning).
//   6. IK modifies bone poses so an end effector reaches a target.
//
// This module provides all of this on the CPU, fully testable headless.
//
//   - Transform2D     — 2D affine transform (position + rotation + scale)
//   - Bone2D          — a bone in the 2D hierarchy with local/rest/world
//                       transforms
//   - Skeleton2D      — bone hierarchy with FK, rest pose, bone lookup
//   - SkinnedVertex2D — a 2D vertex with bone influence weights
//   - Skin2D          — linear blend skinning for 2D vertices
//   - Animation2DClip — keyframe-based bone animation clip
//   - Animation2DPlayer — plays back 2D animation clips
//   - IK2DChain       — 2D inverse kinematics for bone chains (CCD)
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Transform2D — 2D affine transform
// ============================================================================

struct Transform2D {
    Vec2 position = Vec2(0.0f, 0.0f);
    float rotation = 0.0f;      // radians
    Vec2 scale = Vec2(1.0f, 1.0f);

    Transform2D() = default;
    Transform2D(const Vec2& pos, float rot, const Vec2& sc)
        : position(pos), rotation(rot), scale(sc) {}

    // Identity transform
    static Transform2D identity() {
        return Transform2D(Vec2(0.0f, 0.0f), 0.0f, Vec2(1.0f, 1.0f));
    }

    // Transform a point from local to world space.
    Vec2 transformPoint(const Vec2& local) const {
        Vec2 rotated = rotate2(local, rotation);
        return position + Vec2(rotated.x * scale.x, rotated.y * scale.y);
    }

    // Transform a direction vector (ignores translation).
    Vec2 transformDirection(const Vec2& local) const {
        Vec2 rotated = rotate2(local, rotation);
        return Vec2(rotated.x * scale.x, rotated.y * scale.y);
    }

    // Compute the inverse transform (world → local).
    // T = translate(p) * rotate(r) * scale(s)
    // T^-1 = scale(1/s) * rotate(-r) * translate(-p)
    // Applied to a world point: local = rotate(-r) * ((world - p) / s)
    Transform2D inverse() const {
        Transform2D inv;
        inv.scale = Vec2(1.0f / (scale.x != 0.0f ? scale.x : 1.0f),
                         1.0f / (scale.y != 0.0f ? scale.y : 1.0f));
        inv.rotation = -rotation;
        // inv.position = rotate(-rotation) * (-position / scale)
        Vec2 temp = Vec2(-position.x / scale.x, -position.y / scale.y);
        inv.position = rotate2(temp, -rotation);
        return inv;
    }

    // Compose two transforms: result = a * b (apply b first, then a).
    static Transform2D compose(const Transform2D& a, const Transform2D& b) {
        Transform2D result;
        // b's position in a's space
        Vec2 bPosInA = a.transformPoint(b.position);
        result.position = bPosInA;
        result.rotation = a.rotation + b.rotation;
        result.scale = Vec2(a.scale.x * b.scale.x,
                            a.scale.y * b.scale.y);
        return result;
    }

    bool operator==(const Transform2D& o) const {
        return position == o.position &&
               fabsf(rotation - o.rotation) < 1e-5f &&
               scale == o.scale;
    }
    bool operator!=(const Transform2D& o) const { return !(*this == o); }
};

// ============================================================================
// Bone2D — a bone in the 2D skeleton hierarchy
// ============================================================================

struct Bone2D {
    std::string name;
    std::int32_t parentIndex = -1;  // -1 for root

    // Local transform (relative to parent)
    Transform2D local = Transform2D::identity();

    // Rest (bind) pose — the reference pose used as the base for animation
    Transform2D rest = Transform2D::identity();

    // World transform (computed by forward kinematics)
    Transform2D world = Transform2D::identity();

    // Default bone length for editor visualization
    float defaultLength = 16.0f;

    bool isRoot() const { return parentIndex < 0; }
};

// ============================================================================
// Skeleton2D — hierarchy of Bone2D with forward kinematics
// ============================================================================

struct Skeleton2D {
    std::vector<Bone2D> bones;

    // --- Construction ---

    // Add a bone to the skeleton. Returns the index of the new bone.
    int32_t addBone(const std::string& name, int32_t parentIndex = -1,
                    const Transform2D& rest = Transform2D::identity()) {
        Bone2D bone;
        bone.name = name;
        bone.parentIndex = parentIndex;
        bone.rest = rest;
        bone.local = rest;
        bones.push_back(bone);
        return static_cast<int32_t>(bones.size() - 1);
    }

    int32_t addBone(const std::string& name, int32_t parentIndex,
                    const Vec2& pos, float rotation,
                    const Vec2& scale = Vec2(1.0f, 1.0f)) {
        Transform2D rest(pos, rotation, scale);
        return addBone(name, parentIndex, rest);
    }

    int32_t boneCount() const { return static_cast<int32_t>(bones.size()); }
    bool empty() const { return bones.empty(); }

    Bone2D& bone(int32_t index) { return bones[static_cast<std::size_t>(index)]; }
    const Bone2D& bone(int32_t index) const {
        return bones[static_cast<std::size_t>(index)];
    }

    // Find a bone by name. Returns -1 if not found.
    int32_t findBone(const std::string& name) const {
        for (std::size_t i = 0; i < bones.size(); ++i) {
            if (bones[i].name == name)
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    // --- Forward Kinematics ---

    // Compute world transforms for all bones by walking the hierarchy
    // from root to leaves. Must be called after modifying local transforms.
    void computeWorldTransforms() {
        for (std::size_t i = 0; i < bones.size(); ++i) {
            Bone2D& b = bones[i];
            if (b.isRoot()) {
                b.world = b.local;
            } else {
                const Bone2D& parent = bones[static_cast<std::size_t>(b.parentIndex)];
                b.world = Transform2D::compose(parent.world, b.local);
            }
        }
    }

    // Get the world position of a bone.
    Vec2 getBoneWorldPosition(int32_t index) const {
        if (index < 0 || index >= boneCount()) return Vec2(0.0f, 0.0f);
        return bones[static_cast<std::size_t>(index)].world.position;
    }

    // Get the world rotation of a bone.
    float getBoneWorldRotation(int32_t index) const {
        if (index < 0 || index >= boneCount()) return 0.0f;
        return bones[static_cast<std::size_t>(index)].world.rotation;
    }

    // --- Rest Pose ---

    // Reset all bone local transforms to their rest poses.
    void applyRest() {
        for (auto& b : bones)
            b.local = b.rest;
        computeWorldTransforms();
    }

    // Set the rest pose of a bone (does not change current local transform).
    void setBoneRest(int32_t index, const Transform2D& rest) {
        if (index >= 0 && index < boneCount())
            bones[static_cast<std::size_t>(index)].rest = rest;
    }

    // --- Pose Override ---

    // Override a bone's local pose with a strength factor.
    // strength = 1.0 fully applies the override, 0.0 applies nothing.
    void setBonePoseOverride(int32_t index, const Transform2D& overridePose,
                             float strength = 1.0f) {
        if (index < 0 || index >= boneCount() || strength <= 0.0f)
            return;
        Bone2D& b = bones[static_cast<std::size_t>(index)];
        // Blend between rest and override
        float s = fm::clamp(strength, 0.0f, 1.0f);
        b.local.position = lerp(b.rest.position, overridePose.position, s);
        b.local.rotation = lerp(b.rest.rotation, overridePose.rotation, s);
        b.local.scale = lerp(b.rest.scale, overridePose.scale, s);
    }

    // Clear all pose overrides (reset to rest).
    void clearPoseOverrides() {
        for (auto& b : bones)
            b.local = b.rest;
        computeWorldTransforms();
    }

    // --- Validation ---

    // Check if a bone index is valid.
    bool isValidBone(int32_t index) const {
        return index >= 0 && index < boneCount();
    }

    // Check if the bone hierarchy has no dangling parent references.
    bool isHierarchyValid() const {
        for (const auto& b : bones) {
            if (b.parentIndex >= 0 &&
                b.parentIndex >= boneCount())
                return false;
            // Check for cycles
            if (b.parentIndex >= 0) {
                int32_t p = b.parentIndex;
                std::vector<bool> visited(bones.size(), false);
                while (p >= 0 && p < boneCount()) {
                    if (visited[static_cast<std::size_t>(p)])
                        return false;
                    visited[static_cast<std::size_t>(p)] = true;
                    p = bones[static_cast<std::size_t>(p)].parentIndex;
                }
            }
        }
        return true;
    }
};

// ============================================================================
// SkinnedVertex2D — 2D vertex with bone influence weights
// ============================================================================

struct BoneInfluence {
    int32_t boneIndex = -1;
    float weight = 0.0f;
};

struct SkinnedVertex2D {
    Vec2 restPosition = Vec2(0.0f, 0.0f);  // position in rest pose
    Vec2 position = Vec2(0.0f, 0.0f);      // current (deformed) position
    std::vector<BoneInfluence> influences; // bone weights
};

// ============================================================================
// Skin2D — linear blend skinning for 2D vertices
// ============================================================================

struct Skin2D {
    // Deform a single skinned vertex using the skeleton's current world
    // transforms. Linear blend skinning: the deformed position is the
    // weighted sum of each bone's contribution.
    static void deformVertex(SkinnedVertex2D& vertex,
                             const Skeleton2D& skeleton) {
        if (vertex.influences.empty()) {
            vertex.position = vertex.restPosition;
            return;
        }

        Vec2 result(0.0f, 0.0f);
        float totalWeight = 0.0f;

        for (const auto& influence : vertex.influences) {
            if (!skeleton.isValidBone(influence.boneIndex)) continue;
            if (influence.weight <= 0.0f) continue;

            const Transform2D& boneWorld =
                skeleton.bone(influence.boneIndex).world;
            // Transform the rest position into this bone's space,
            // then back out using the bone's current world transform.
            // This is the standard LBS formula:
            //   deformed = Σ w_i * (boneWorld_i * inverseBoneRest * restPos)

            // We need the inverse rest transform of the bone.
            // For simplicity, we store the bone's rest world transform
            // in the vertex influence. Since we don't have it here,
            // we use the bone's rest local transform composed with the
            // parent rest to get the rest world transform.

            // Compute rest world transform by walking up the hierarchy
            // using rest poses.
            Transform2D restWorld = getBoneRestWorld(skeleton, influence.boneIndex);
            Transform2D restWorldInv = restWorld.inverse();

            // Transform rest position to bone's local rest space
            Vec2 localPos = restWorldInv.transformPoint(vertex.restPosition);

            // Transform back using current world transform
            Vec2 worldPos = boneWorld.transformPoint(localPos);

            result = result + worldPos * influence.weight;
            totalWeight += influence.weight;
        }

        if (totalWeight > 1e-6f)
            result = result / totalWeight;
        else
            result = vertex.restPosition;
        vertex.position = result;
    }

    // Deform all vertices in a skinned mesh.
    static void deformMesh(std::vector<SkinnedVertex2D>& vertices,
                           const Skeleton2D& skeleton) {
        for (auto& v : vertices)
            deformVertex(v, skeleton);
    }

    // Helper: compute the rest world transform of a bone by walking
    // the hierarchy using rest poses.
    static Transform2D getBoneRestWorld(const Skeleton2D& skeleton,
                                        int32_t boneIndex) {
        if (!skeleton.isValidBone(boneIndex))
            return Transform2D::identity();

        // Compute rest world transforms for all bones
        std::vector<Transform2D> restWorlds(skeleton.boneCount(),
                                            Transform2D::identity());
        for (int32_t i = 0; i < skeleton.boneCount(); ++i) {
            const Bone2D& b = skeleton.bone(i);
            if (b.isRoot()) {
                restWorlds[static_cast<std::size_t>(i)] = b.rest;
            } else {
                restWorlds[static_cast<std::size_t>(i)] =
                    Transform2D::compose(
                        restWorlds[static_cast<std::size_t>(b.parentIndex)],
                        b.rest);
            }
        }
        return restWorlds[static_cast<std::size_t>(boneIndex)];
    }
};

// ============================================================================
// Animation2DClip — keyframe-based bone animation
// ============================================================================

// A single keyframe for a bone property.
struct Bone2DKeyframe {
    float time = 0.0f;  // time in seconds
    float value = 0.0f; // the property value at this keyframe
};

// A bone's animated track: a set of keyframes for a single property.
struct Bone2DTrack {
    int32_t boneIndex = -1;
    std::string property;  // "rotation", "positionX", "positionY", "scaleX", "scaleY"
    std::vector<Bone2DKeyframe> keyframes;

    // Interpolate the property value at a given time.
    float sample(float time) const {
        if (keyframes.empty()) return 0.0f;
        if (keyframes.size() == 1) return keyframes[0].value;

        // Find the keyframe interval
        if (time <= keyframes.front().time)
            return keyframes.front().value;
        if (time >= keyframes.back().time)
            return keyframes.back().value;

        for (std::size_t i = 0; i + 1 < keyframes.size(); ++i) {
            const Bone2DKeyframe& k0 = keyframes[i];
            const Bone2DKeyframe& k1 = keyframes[i + 1];
            if (time >= k0.time && time <= k1.time) {
                float t = (time - k0.time) / (k1.time - k0.time);
                return lerp(k0.value, k1.value, t);
            }
        }
        return keyframes.back().value;
    }
};

struct Animation2DClip {
    std::string name;
    float duration = 0.0f;
    bool loop = true;
    std::vector<Bone2DTrack> tracks;

    // Get the duration of the clip.
    float getDuration() const { return duration; }

    // Find a track for a bone and property. Returns nullptr if not found.
    const Bone2DTrack* findTrack(int32_t boneIndex,
                                 const std::string& property) const {
        for (const auto& track : tracks) {
            if (track.boneIndex == boneIndex && track.property == property)
                return &track;
        }
        return nullptr;
    }

    // Check if the clip has any tracks.
    bool hasTracks() const { return !tracks.empty(); }
};

// ============================================================================
// Animation2DPlayer — plays back 2D animation clips
// ============================================================================

struct Animation2DPlayer {
    const Animation2DClip* clip = nullptr;
    float time = 0.0f;
    float speed = 1.0f;
    bool playing = true;
    bool loop = true;

    // Apply the current animation state to a skeleton.
    // Samples all tracks at the current time and writes bone local transforms.
    void apply(Skeleton2D& skeleton) {
        if (!clip || !playing) return;

        // First, reset bones to rest pose
        skeleton.applyRest();

        // Sample each track
        for (const auto& track : clip->tracks) {
            if (!skeleton.isValidBone(track.boneIndex)) continue;

            Bone2D& bone = skeleton.bone(track.boneIndex);
            float value = track.sample(time);

            if (track.property == "rotation") {
                bone.local.rotation = value;
            } else if (track.property == "positionX") {
                bone.local.position.x = value;
            } else if (track.property == "positionY") {
                bone.local.position.y = value;
            } else if (track.property == "scaleX") {
                bone.local.scale.x = value;
            } else if (track.property == "scaleY") {
                bone.local.scale.y = value;
            }
        }

        // Recompute world transforms
        skeleton.computeWorldTransforms();
    }

    // Advance the animation by dt seconds.
    void advance(float dt) {
        if (!playing || !clip) return;
        time += dt * speed;
        if (loop) {
            if (clip->duration > 0.0f && time >= clip->duration)
                time = fmod(time, clip->duration);
        } else {
            if (clip->duration > 0.0f && time >= clip->duration) {
                time = clip->duration;
                playing = false;
            }
        }
    }

    void play() { playing = true; }
    void pause() { playing = false; }
    void stop() { playing = false; time = 0.0f; }

    void setClip(const Animation2DClip* newClip) {
        clip = newClip;
        time = 0.0f;
        playing = true;
    }

    void seek(float newTime) {
        if (clip && clip->duration > 0.0f)
            time = fm::clamp(newTime, 0.0f, clip->duration);
        else
            time = newTime;
    }

    bool isAtEnd() const {
        return clip && clip->duration > 0.0f &&
               time >= clip->duration - 1e-5f;
    }
};

// ============================================================================
// IK2DChain — 2D inverse kinematics for bone chains
// ============================================================================

struct IK2DChain {
    // CCD (Cyclic Coordinate Descent) solver for 2D bone chains.
    // Iteratively adjusts bone rotations so the end effector reaches the
    // target. Works on a chain of bones from `startBone` to `endBone`.

    struct Config {
        int iterations;             // number of CCD iterations
        float tolerance;            // distance tolerance for convergence
        float damping;              // damping factor for rotation steps
        Config() : iterations(10), tolerance(0.01f), damping(0.5f) {}
    };

    // Solve IK for a chain of bones in a skeleton.
    // `chain` is a list of bone indices from root to end effector.
    // Returns the distance from the end effector to the target after solving.
    static float solveCCD(Skeleton2D& skeleton,
                           const std::vector<int32_t>& chain,
                           const Vec2& target,
                           const Config& config = Config()) {
        if (chain.empty()) return 0.0f;

        int endBone = chain.back();
        int numBones = static_cast<int>(chain.size());

        for (int iter = 0; iter < config.iterations; ++iter) {
            // Iterate from second-to-last bone to root. The end bone's
            // rotation doesn't affect the EE position (EE = end bone's
            // world position, which is determined by its parent), so we
            // skip it and start from the bone that actually moves the EE.
            for (int i = numBones - 2; i >= 0; --i) {
                int boneIdx = chain[static_cast<std::size_t>(i)];
                if (!skeleton.isValidBone(boneIdx)) continue;

                Bone2D& bone = skeleton.bone(boneIdx);

                // Get current end effector position
                Vec2 ee = skeleton.getBoneWorldPosition(endBone);
                Vec2 toEE = ee - bone.world.position;
                Vec2 toTarget = target - bone.world.position;

                if (toEE.dot(toEE) < 1e-12f) continue;

                // Compute the angle to rotate
                float angle1 = atan2f(toEE.y, toEE.x);
                float angle2 = atan2f(toTarget.y, toTarget.x);
                float deltaAngle = angle2 - angle1;

                // Normalize angle to [-PI, PI]
                while (deltaAngle > M_PI) deltaAngle -= 2.0f * M_PI;
                while (deltaAngle < -M_PI) deltaAngle += 2.0f * M_PI;

                // Apply with damping
                deltaAngle *= config.damping;
                bone.local.rotation += deltaAngle;

                // Recompute world transforms from this bone down
                recomputeChain(skeleton, chain, i);
                // Update EE after recompute
                ee = skeleton.getBoneWorldPosition(endBone);
            }

            // Check convergence
            Vec2 ee = skeleton.getBoneWorldPosition(endBone);
            float dist = sqrtf((ee - target).dot(ee - target));
            if (dist < config.tolerance)
                return dist;
        }

        // Return final distance
        Vec2 ee = skeleton.getBoneWorldPosition(endBone);
        return sqrtf((ee - target).dot(ee - target));
    }

    // Recompute world transforms for bones from index `from` to the end
    // of the chain. This is an optimization — we only need to recompute
    // the bones affected by the rotation.
    static void recomputeChain(Skeleton2D& skeleton,
                               const std::vector<int32_t>& chain,
                               int from) {
        for (int i = from; i < static_cast<int>(chain.size()); ++i) {
            int boneIdx = chain[static_cast<std::size_t>(i)];
            const Bone2D& b = skeleton.bone(boneIdx);
            if (b.isRoot()) {
                skeleton.bone(boneIdx).world = skeleton.bone(boneIdx).local;
            } else {
                const Bone2D& parent = skeleton.bone(b.parentIndex);
                skeleton.bone(boneIdx).world =
                    Transform2D::compose(parent.world, skeleton.bone(boneIdx).local);
            }
        }
    }

    // Compute the end effector position of a chain without modifying anything.
    static Vec2 getEndEffector(const Skeleton2D& skeleton,
                               const std::vector<int32_t>& chain) {
        if (chain.empty()) return Vec2(0.0f, 0.0f);
        return skeleton.getBoneWorldPosition(chain.back());
    }

    // Build a bone chain from a start bone to an end bone by following
    // parent indices. Returns the chain from start to end (root → leaf).
    static std::vector<int32_t> buildChain(const Skeleton2D& skeleton,
                                           int32_t startBone,
                                           int32_t endBone) {
        std::vector<int32_t> chain;
        if (!skeleton.isValidBone(startBone) || !skeleton.isValidBone(endBone))
            return chain;

        // Build the parent path from endBone up to startBone
        std::vector<int32_t> path;
        int32_t current = endBone;
        while (current >= 0 && current != startBone) {
            path.push_back(current);
            current = skeleton.bone(current).parentIndex;
            if (static_cast<std::size_t>(path.size()) > skeleton.boneCount())
                break; // cycle detected
        }
        if (current != startBone)
            return chain; // startBone not an ancestor of endBone

        // Reverse to get root → leaf order, then prepend startBone
        path.push_back(startBone);
        chain.assign(path.rbegin(), path.rend());
        return chain;
    }
};

} // namespace fm
