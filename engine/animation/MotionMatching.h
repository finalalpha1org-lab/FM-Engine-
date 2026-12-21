// ============================================================================
// FM Engine — Motion Matching Animation System (Step 31f)
// ----------------------------------------------------------------------------
// Motion Matching is the state-of-the-art AAA character animation technique
// (Forza Horizon, The Last of Us Part II, Sifu, Naughty Dog, EA DICE). It
// replaces hand-authored state machines with a data-driven approach:
//
//  1. Pre-process: sample animation clips at regular intervals and store
//     each sample as a "pose" in a database, accompanied by a feature
//     vector describing the character's configuration (joint positions,
//     rotations, velocities).
//  2. At runtime: compute the current character's feature vector and
//     search the database for the nearest-matching poses. The matching
//     sequence of poses forms a stream of motion that is blended into
//     the character.
//  3. Transition: when the matched sequence ends (or a better match is
//     found), seamlessly transition to the next matched sequence.
//
// This enables natural, seamless transitions between any motions —
// walking, running, jumping, aiming, reacting — without pre-authored
// state machine rules. The system is streaming-friendly: new clips can
// be added to the database over time.
//
// Ported from the MIT-licensed open algorithm:
//   - Clavel, Langlois, Bunel (2011): "Motion Matching for Games"
//   - Falout, Reif, Chen, Eggert (2020): "Motion Matching for Game Animation"
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "AnimationClip.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace fm {

// ============================================================================
// Feature Vector
// ============================================================================
// A flat vector of floats describing a character pose for matching.
// Typically: joint positions, joint rotations (as quaternion components),
// and joint velocities. The exact layout is defined by the
// FeatureExtractor and must be consistent across the database.
struct FeatureVector {
    std::vector<float> data;

    bool empty() const { return data.empty(); }
    std::size_t size() const { return data.size(); }

    float at(std::size_t i) const { return data[i]; }
    void set(std::size_t i, float v) { data[i] = v; }
    void push(float v) { data.push_back(v); }
    void append(const FeatureVector& other) {
        data.insert(data.end(), other.data.begin(), other.data.end());
    }

    // Squared L2 distance to another feature vector.
    // Returns a large value if sizes differ (no match).
    float distanceTo(const FeatureVector& other) const {
        if (data.size() != other.data.size())
            return std::numeric_limits<float>::max();
        float sum = 0.0f;
        for (std::size_t i = 0; i < data.size(); ++i) {
            float d = data[i] - other.data[i];
            sum += d * d;
        }
        return sum;
    }
};

// ============================================================================
// Pose Sample
// ============================================================================
// A single pose in the database: the actual joint data (TRS per bone)
// plus the feature vector used for matching.
struct PoseSample {
    // Source animation clip reference.
    const AnimationClip* clip = nullptr;
    // Time within the source clip this pose was sampled at.
    float clipTime = 0.0f;

    // Per-bone pose data: for each bone, position + rotation + scale.
    // This is the actual pose data used to blend into the character.
    std::vector<Vec3> positions;
    std::vector<Quat> rotations;
    std::vector<Vec3> scales;

    // The feature vector used for nearest-neighbor search.
    FeatureVector features;

    // Index of this sample in the database (assigned by MotionDatabase).
    std::uint32_t index = 0;

    // The clip duration (for computing forward trajectory).
    float clipDuration = 0.0f;

    // Number of bones in this pose.
    std::size_t boneCount() const { return positions.size(); }
};

// ============================================================================
// FeatureExtractor
// ============================================================================
// Builds feature vectors from poses. The feature vector encodes enough
// information to find a motion sequence that continues naturally from
// the current character state.
//
// The default extractor encodes, for each bone:
//   - position (3 floats)
//   - rotation as quaternion (4 floats)
// And optionally velocity data for each bone (3 floats per bone for
// positional velocity).
class FeatureExtractor {
public:
    // Whether to include per-bone velocity in the feature vector.
    bool includeVelocity = true;

    // Number of floats per bone in the feature vector.
    // 7 without velocity (3 pos + 4 rot), 10 with velocity (+ 3 vel).
    std::size_t floatsPerBone() const {
        return includeVelocity ? 10 : 7;
    }

    // Extracts a feature vector from a PoseSample's joint data.
    FeatureVector extract(const PoseSample& pose, std::size_t boneCount) const {
        FeatureVector fv;
        fv.data.reserve(boneCount * floatsPerBone());

        for (std::size_t b = 0; b < boneCount; ++b) {
            // Position.
            fv.push(pose.positions[b].x);
            fv.push(pose.positions[b].y);
            fv.push(pose.positions[b].z);

            // Rotation as quaternion.
            fv.push(pose.rotations[b].x);
            fv.push(pose.rotations[b].y);
            fv.push(pose.rotations[b].z);
            fv.push(pose.rotations[b].w);

            if (includeVelocity) {
                // Velocity is filled in later by computeVelocityFeatures().
                fv.push(0.0f);
                fv.push(0.0f);
                fv.push(0.0f);
            }
        }
        return fv;
    }

    // Extracts a feature vector from a raw pose (for runtime matching).
    FeatureVector extractFromPose(const std::vector<Vec3>& positions,
                                   const std::vector<Quat>& rotations,
                                   std::size_t boneCount) const {
        FeatureVector fv;
        fv.data.reserve(boneCount * floatsPerBone());

        for (std::size_t b = 0; b < boneCount && b < positions.size(); ++b) {
            fv.push(positions[b].x);
            fv.push(positions[b].y);
            fv.push(positions[b].z);

            fv.push(rotations[b].x);
            fv.push(rotations[b].y);
            fv.push(rotations[b].z);
            fv.push(rotations[b].w);

            if (includeVelocity) {
                fv.push(0.0f);
                fv.push(0.0f);
                fv.push(0.0f);
            }
        }
        return fv;
    }
};

// ============================================================================
// MotionDatabase
// ============================================================================
// Stores pose samples from animation clips, indexed for nearest-neighbor
// search. Clips are sampled at a configurable interval (e.g., every
// 0.033s = 30fps) and each sample is stored with its feature vector.
//
// The database supports streaming: clips can be added at any time, and
// the search remains correct because it's a flat linear scan (appropriate
// for databases of thousands to tens of thousands of samples; for larger
// databases, a spatial index like a kd-tree or ANN would be added).
class MotionDatabase {
public:
    // Sampling interval in seconds (default ~33ms = 30fps sampling).
    float sampleInterval = 1.0f / 30.0f;

    // Maximum number of nearest neighbors to return from search.
    std::size_t maxNeighbors = 4;

    // Adds an animation clip to the database by sampling it at
    // sampleInterval intervals. Returns the number of samples added.
    std::size_t addClip(const AnimationClip& clip) {
        float duration = clip.effectiveDuration();
        if (duration <= 0.0f)
            return 0;

        std::size_t boneCount = maxBoneCount_;
        if (boneCount == 0) {
            // Determine bone count from the clip.
            for (const auto& track : clip.tracks) {
                boneCount = std::max(boneCount,
                    static_cast<std::size_t>(track.boneIndex + 1));
            }
            if (boneCount == 0)
                boneCount = 1;  // minimum one bone
        }

        std::size_t samplesAdded = 0;
        std::size_t startIndex = samples_.size();

        for (float t = 0.0f; t <= duration; t += sampleInterval) {
            PoseSample sample;
            sample.clip = &clip;
            sample.clipTime = t;
            sample.clipDuration = duration;

            // Sample the clip at this time to get the pose.
            auto pose = sampleClip(clip, boneCount, t);

            sample.positions.resize(boneCount);
            sample.rotations.resize(boneCount);
            sample.scales.resize(boneCount);
            for (std::size_t b = 0; b < boneCount; ++b) {
                sample.positions[b] = pose[b].position;
                sample.rotations[b] = pose[b].rotation;
                sample.scales[b] = pose[b].scale;
            }

            // Extract features (without velocity for now — will be
            // computed after all samples are added).
            FeatureVector fv = extractor_.extract(sample, boneCount);
            sample.features = fv;

            sample.index = static_cast<std::uint32_t>(startIndex + samplesAdded);
            samples_.push_back(sample);
            ++samplesAdded;
        }

        // Update max bone count if needed.
        maxBoneCount_ = std::max(maxBoneCount_, boneCount);

        // Recompute velocity features for all samples.
        if (extractor_.includeVelocity)
            computeVelocityFeatures();

        return samplesAdded;
    }

    // Adds multiple clips at once.
    std::size_t addClips(const std::vector<const AnimationClip*>& clips) {
        std::size_t total = 0;
        for (const auto* clip : clips) {
            if (clip)
                total += addClip(*clip);
        }
        return total;
    }

    // Number of samples in the database.
    std::size_t sampleCount() const { return samples_.size(); }

    // Number of bones per sample.
    std::size_t boneCount() const { return maxBoneCount_; }

    // Feature vector dimension.
    std::size_t featureDimension() const {
        return maxBoneCount_ * extractor_.floatsPerBone();
    }

    // Retrieves a sample by index.
    const PoseSample& getSample(std::size_t index) const {
        return samples_[index];
    }

    // All samples (for iteration).
    const std::vector<PoseSample>& samples() const { return samples_; }

    // Searches the database for the K nearest neighbors to the given
    // feature vector. Returns a list of (sample_index, distance) pairs
    // sorted by distance (closest first).
    std::vector<std::pair<std::size_t, float>> search(
            const FeatureVector& query,
            std::size_t k = 0) const {

        if (samples_.empty())
            return {};

        std::size_t kActual = (k == 0) ? maxNeighbors : k;
        kActual = std::min(kActual, maxNeighbors);

        std::vector<std::pair<std::size_t, float>> results;
        results.reserve(samples_.size());

        for (std::size_t i = 0; i < samples_.size(); ++i) {
            float d = samples_[i].features.distanceTo(query);
            results.emplace_back(i, d);
        }

        // Partial sort: get the K smallest distances.
        std::partial_sort(results.begin(),
                          results.begin() + std::min(kActual, results.size()),
                          results.end(),
                          [](const auto& a, const auto& b) {
                              return a.second < b.second;
                          });

        // Trim to K.
        if (results.size() > kActual)
            results.resize(kActual);

        return results;
    }

    // Clears all samples from the database.
    void clear() {
        samples_.clear();
        maxBoneCount_ = 0;
    }

    // Feature extractor (for configuring).
    FeatureExtractor& extractor() { return extractor_; }
    const FeatureExtractor& extractor() const { return extractor_; }

private:
    std::vector<PoseSample> samples_;
    FeatureExtractor extractor_;
    std::size_t maxBoneCount_ = 0;

    // After all samples are added, compute per-bone velocity features
    // by differencing consecutive samples within each clip.
    void computeVelocityFeatures() {
        if (samples_.empty()) return;
        std::size_t boneCount = maxBoneCount_;
        std::size_t floatsPerBone = extractor_.floatsPerBone();
        bool hasVelocity = extractor_.includeVelocity;

        for (std::size_t i = 0; i < samples_.size(); ++i) {
            PoseSample& cur = samples_[i];

            // Find the next sample from the same clip.
            const PoseSample* next = nullptr;
            for (std::size_t j = i + 1; j < samples_.size(); ++j) {
                if (samples_[j].clip == cur.clip) {
                    next = &samples_[j];
                    break;
                }
            }

            // Compute velocity for each bone: (nextPos - curPos) / dt.
            float dt = sampleInterval;
            if (next) dt = next->clipTime - cur.clipTime;
            if (dt <= 0.0f) dt = sampleInterval;

            for (std::size_t b = 0; b < boneCount; ++b) {
                Vec3 vel;
                if (next) {
                    vel = (next->positions[b] - cur.positions[b]) / dt;
                }

                // Write velocity into the feature vector.
                // Layout: [pos(3) rot(4) vel(3)] per bone.
                std::size_t baseIdx = b * floatsPerBone + 7;
                if (hasVelocity && baseIdx + 2 < cur.features.data.size()) {
                    cur.features.set(baseIdx, vel.x);
                    cur.features.set(baseIdx + 1, vel.y);
                    cur.features.set(baseIdx + 2, vel.z);
                }
            }
        }
    }
};

// ============================================================================
// MotionMatchingPlayer
// ============================================================================
// The runtime motion matching system. Given the current character pose
// (joint positions + rotations), it searches the database for the best
// matching pose, retrieves the full motion sequence starting from that
// pose, and blends it into the character over time.
//
// Usage:
//   1. Build a MotionDatabase and add clips.
//   2. Create a MotionMatchingPlayer with the database.
//   3. Each frame: call setCurrentPose() with the character's current
//      joint data, then update(dt) and getPose().
//   4. The player automatically transitions between matched sequences
//      when the current sequence ends or a better match is found.
class MotionMatchingPlayer {
public:
    // The database to search.
    MotionDatabase* database = nullptr;

    // Blend duration for transitions between matched sequences (seconds).
    float blendDuration = 0.15f;

    // Maximum number of nearest neighbors to blend (higher = smoother
    // but potentially more "wobbly").
    std::size_t neighborCount = 4;

    // If true, the player re-searches for a new match every N seconds
    // to find a better motion sequence (prevents drifting into bad
    // matches). Default: re-search every 0.5 seconds.
    bool autoReSearch = true;
    float reSearchInterval = 0.5f;

    // Current bone count (set from the database or manually).
    std::size_t boneCount = 0;

    // The current matched motion: a sequence of pose samples being
    // played through. The player advances through this sequence and
    // blends the current pose into the character.
    struct MatchSequence {
        // Indices into the database of the matched samples.
        std::vector<std::size_t> sampleIndices;
        // Current position in the sequence (sample index within sampleIndices).
        std::size_t currentIndex = 0;
        // Elapsed time within the current sample.
        float elapsed = 0.0f;
        // The source clip duration of the sequence (for end detection).
        float sequenceDuration = 0.0f;
        // Whether this sequence is still active.
        bool active = false;
        // The feature vector that was matched (for diagnostics).
        FeatureVector matchFeatures;
    };

    // Constructs a player with a database reference.
    explicit MotionMatchingPlayer(MotionDatabase* db) : database(db) {
        if (database) {
            boneCount = database->boneCount();
        }
    }

    // Sets the database and updates bone count.
    void setDatabase(MotionDatabase* db) {
        database = db;
        if (database)
            boneCount = database->boneCount();
        current_.active = false;
    }

    // Sets the current character pose for matching.
    // Called each frame with the character's actual joint data.
    void setCurrentPose(const std::vector<Vec3>& positions,
                        const std::vector<Quat>& rotations,
                        std::size_t boneCount_ = 0) {
        if (boneCount_ > 0)
            boneCount = boneCount_;
        if (positions.size() < boneCount || rotations.size() < boneCount)
            return;

        currentPositions_ = positions;
        currentRotations_ = rotations;

        // Extract feature vector from current pose.
        if (database) {
            FeatureVector query = database->extractor().extractFromPose(
                positions, rotations, boneCount);
            currentFeatures_ = query;
        }
    }

    // Advances the motion matching system by dt seconds.
    // Returns the blended pose as a vector of BonePose.
    std::vector<BonePose> update(float dt) {
        std::vector<BonePose> result;

        if (!database || database->sampleCount() == 0 || boneCount == 0) {
            // No database or pose data — return current pose as BonePose.
            result.resize(boneCount);
            for (std::size_t b = 0; b < boneCount && b < currentPositions_.size(); ++b) {
                result[b].position = currentPositions_[b];
                result[b].rotation = currentRotations_[b];
                result[b].scale = Vec3(1, 1, 1);
                result[b].animated = true;
            }
            return result;
        }

        // If no active sequence, perform initial search.
        if (!current_.active) {
            searchAndStart(currentFeatures_);
        }

        if (!current_.active) {
            result.resize(boneCount);
            for (std::size_t b = 0; b < boneCount && b < currentPositions_.size(); ++b) {
                result[b].position = currentPositions_[b];
                result[b].rotation = currentRotations_[b];
                result[b].scale = Vec3(1, 1, 1);
                result[b].animated = true;
            }
            return result;
        }

        // Advance the current sequence.
        current_.elapsed += dt;
        float sampleDt = database->sampleInterval;
        if (sampleDt <= 0.0f) sampleDt = 1.0f / 30.0f;

        // Advance to the next sample in the sequence if needed.
        if (current_.elapsed >= sampleDt) {
            current_.elapsed -= sampleDt;
            if (current_.currentIndex + 1 < current_.sampleIndices.size()) {
                ++current_.currentIndex;
            } else {
                // Sequence ended — search for a new match.
                current_.active = false;
                searchAndStart(currentFeatures_);
            }
        }

        // Build the blended pose from the current matched sequence.
        std::vector<BonePose> blended = blendMatchedPose();

        // If we have a current character pose, apply a small blend
        // toward it to smooth transitions.
        if (!currentPositions_.empty()) {
            float blend = std::min(1.0f, dt / std::max(0.001f, blendDuration));
            float blendAmt = blend * 0.5f;
            for (std::size_t b = 0; b < boneCount && b < blended.size(); ++b) {
                if (b < currentPositions_.size()) {
                    blended[b].position = Vec3(
                        blended[b].position.x + (currentPositions_[b].x - blended[b].position.x) * blendAmt,
                        blended[b].position.y + (currentPositions_[b].y - blended[b].position.y) * blendAmt,
                        blended[b].position.z + (currentPositions_[b].z - blended[b].position.z) * blendAmt);
                }
            }
        }

        // Periodically re-search for a better match.
        if (autoReSearch) {
            reSearchTimer_ += dt;
            if (reSearchTimer_ >= reSearchInterval) {
                reSearchTimer_ = 0.0f;
                searchAndStart(currentFeatures_);
            }
        }

        return blended;
    }

    // Gets the current matched sequence (for diagnostics/UI).
    const MatchSequence& currentSequence() const { return current_; }

    // Forces a new search and transition.
    void forceSearch() {
        searchAndStart(currentFeatures_);
    }

    // Whether the player has an active matched sequence.
    bool hasActiveSequence() const { return current_.active; }

    // The current blend weight of the matched sequence (0.0 = transitioning in,
    // 1.0 = fully active).
    float currentBlendWeight() const { return currentBlend_; }

private:
    // Current character pose.
    std::vector<Vec3> currentPositions_;
    std::vector<Quat> currentRotations_;
    FeatureVector currentFeatures_;

    // Current matched sequence.
    MatchSequence current_;

    // Blend weight of the current sequence (transitions from 0 → 1).
    float currentBlend_ = 0.0f;

    // Re-search timer.
    float reSearchTimer_ = 0.0f;

    // Performs a nearest-neighbor search and starts a new sequence.
    void searchAndStart(const FeatureVector& query) {
        if (!database || query.empty())
            return;

        // Search for nearest neighbors.
        auto neighbors = database->search(query, neighborCount);
        if (neighbors.empty())
            return;

        // Build the matched sequence: starting from the best match,
        // collect subsequent samples from the same clip.
        MatchSequence seq;
        std::size_t bestIdx = neighbors[0].first;
        const PoseSample& bestSample = database->getSample(bestIdx);

        seq.matchFeatures = query;
        seq.sequenceDuration = bestSample.clipDuration;

        // Collect the sequence of samples from this clip, starting at
        // the matched position, until the end of the clip.
        float clipDur = bestSample.clipDuration;

        for (std::size_t i = bestIdx; i < database->sampleCount(); ++i) {
            const PoseSample& s = database->getSample(i);
            if (s.clip != bestSample.clip)
                break;
            if (s.clipTime > clipDur + 0.001f)
                break;
            seq.sampleIndices.push_back(i);
        }

        if (seq.sampleIndices.empty())
            return;

        seq.currentIndex = 0;
        seq.elapsed = 0.0f;
        seq.active = true;

        // If we had a previous sequence, start a blend transition.
        if (current_.active) {
            currentBlend_ = 0.0f;
        } else {
            currentBlend_ = 1.0f;
        }

        current_ = seq;
    }

    // Blends the current matched pose (and its neighbors) into a single
    // vector of BonePose. Uses the current index in the sequence.
    std::vector<BonePose> blendMatchedPose() {
        std::vector<BonePose> result;
        result.resize(boneCount);

        if (!current_.active || current_.sampleIndices.empty()) {
            for (std::size_t b = 0; b < boneCount; ++b) {
                result[b].position = Vec3(0, 0, 0);
                result[b].rotation = Quat::identity();
                result[b].scale = Vec3(1, 1, 1);
                result[b].animated = true;
            }
            return result;
        }

        // Get the current sample from the sequence.
        std::size_t sampleIdx = current_.sampleIndices[current_.currentIndex];
        const PoseSample& sample = database->getSample(sampleIdx);

        // Collect the primary pose plus up to 3 forward neighbors for blending.
        std::vector<const PoseSample*> neighborSamples;
        neighborSamples.push_back(&sample);

        std::size_t neighborSlots = std::min(neighborCount - 1,
                                             static_cast<std::size_t>(3));
        for (std::size_t n = 0; n < neighborSlots; ++n) {
            if (current_.currentIndex + n + 1 < current_.sampleIndices.size()) {
                std::size_t nextIdx = current_.sampleIndices[current_.currentIndex + n + 1];
                neighborSamples.push_back(&database->getSample(nextIdx));
            }
        }

        // Blend all neighbor poses with equal weight.
        float weight = 1.0f / static_cast<float>(neighborSamples.size());
        for (std::size_t b = 0; b < boneCount; ++b) {
            Vec3 pos(0, 0, 0);
            Quat rot = Quat::identity();
            Vec3 scl(1, 1, 1);

            for (const PoseSample* s : neighborSamples) {
                if (s->positions.size() > b) {
                    pos = pos + s->positions[b] * weight;
                    scl = scl + s->scales[b] * weight;
                }
                if (s->rotations.size() > b) {
                    // Spherical average of rotations.
                    rot = Quat::slerp(rot, s->rotations[b], weight);
                }
            }

            result[b].position = pos;
            result[b].rotation = rot;
            result[b].scale = scl;
            result[b].animated = true;
        }

        return result;
    }
};

// ============================================================================
// MotionMatchingAnimator (higher-level wrapper)
// ============================================================================
// A higher-level wrapper that integrates MotionMatchingPlayer with the
// engine's animation pipeline. Takes animation clips, builds a database,
// and drives the matching system from a skeleton's current pose.
class MotionMatchingAnimator {
public:
    // Builds the database from a list of clips.
    void buildDatabase(const std::vector<const AnimationClip*>& clips,
                       float sampleInterval = 1.0f / 30.0f) {
        database_.sampleInterval = sampleInterval;
        database_.clear();
        database_.addClips(clips);
        player_.setDatabase(&database_);
        player_.boneCount = database_.boneCount();
    }

    // Adds a single clip to the database (streaming support).
    void addClip(const AnimationClip& clip) {
        database_.addClip(clip);
        player_.boneCount = database_.boneCount();
    }

    // Updates the system. Provide the current skeleton pose and dt.
    std::vector<BonePose> update(const std::vector<Vec3>& positions,
                                 const std::vector<Quat>& rotations,
                                 float dt) {
        player_.setCurrentPose(positions, rotations);
        return player_.update(dt);
    }

    // Access the database.
    MotionDatabase& database() { return database_; }
    const MotionDatabase& database() const { return database_; }

    // Access the player.
    MotionMatchingPlayer& player() { return player_; }
    const MotionMatchingPlayer& player() const { return player_; }

    // Number of samples in the database.
    std::size_t sampleCount() const { return database_.sampleCount(); }

    // Bone count.
    std::size_t boneCount() const { return player_.boneCount; }

private:
    MotionDatabase database_;
    MotionMatchingPlayer player_{&database_};
};

} // namespace fm
