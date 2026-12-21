// ============================================================================
// FM Engine — Animation: State Machine & Blend Trees Implementation (Step 27k)
// ============================================================================

#include "animation/AnimStateMachine.h"

#include <algorithm>
#include <cmath>

namespace fm {

// ============================================================================
// AnimBlendTree::sampleClip
// ============================================================================

BlendedPose AnimBlendTree::sampleClip(const AnimationClip* clip,
                                        const std::vector<BonePose>& basePose,
                                        float time, bool loop) {
    BlendedPose result;
    if (!clip) {
        result.bones = basePose;
        return result;
    }

    float t = time;
    if (loop && clip->duration > 0.0f) {
        t = fmod(time, clip->duration);
        if (t < 0.0f) t += clip->duration;
    } else {
        t = fmin(time, clip->duration);
    }

    result.bones = basePose;

    // Sample each track in the clip.
    for (const auto& track : clip->tracks) {
        if (track.boneIndex < 0 || track.boneIndex >= static_cast<int>(result.bones.size()))
            continue;

        // Find the two keyframes surrounding t.
        if (track.keyframes.empty()) continue;

        const AnimKeyframe& k0 = track.keyframes.front();
        const AnimKeyframe& k1 = track.keyframes.back();

        if (track.keyframes.size() == 1) {
            result.bones[track.boneIndex] = BonePose{k0.position, k0.rotation, k0.scale, true};
            continue;
        }

        // Binary search or linear scan for the segment.
        std::size_t idx = 0;
        for (std::size_t i = 0; i + 1 < track.keyframes.size(); ++i) {
            if (track.keyframes[i].time <= t && track.keyframes[i + 1].time > t) {
                idx = i;
                break;
            }
        }

        const AnimKeyframe& ka = track.keyframes[idx];
        const AnimKeyframe& kb = track.keyframes[idx + 1];
        float span = kb.time - ka.time;
        float alpha = span > 0.0f ? (t - ka.time) / span : 0.0f;
        alpha = fm::clamp(alpha, 0.0f, 1.0f);

        BonePose& pose = result.bones[track.boneIndex];
        pose.position = fm::lerp(ka.position, kb.position, alpha);
        pose.rotation = Quat::slerp(ka.rotation, kb.rotation, alpha);
        pose.scale = fm::lerp(ka.scale, kb.scale, alpha);
        pose.animated = true;
    }

    return result;
}

// ============================================================================
// AnimBlendTree::sample
// ============================================================================

BlendedPose AnimBlendTree::sample(const std::map<std::string, AnimParameter>& params,
                                   const std::vector<BonePose>& basePose,
                                   float dt, float time, bool loop) const {
    switch (type) {
        case AnimBlendTreeType::Direct:
            return sampleClip(directClip, basePose, time, loop);

        case AnimBlendTreeType::Blend1D: {
            auto it = params.find(parameterName);
            float value = it != params.end() ? it->second.asFloat() : 0.0f;

            if (nodes.empty()) {
                return sampleClip(directClip, basePose, time, loop);
            }
            if (nodes.size() == 1) {
                return sampleClip(nodes[0].clip, basePose, time, loop);
            }

            // Sort nodes by position.
            std::vector<const AnimBlendNode*> sorted;
            for (const auto& n : nodes) sorted.push_back(&n);
            std::sort(sorted.begin(), sorted.end(),
                [](const AnimBlendNode* a, const AnimBlendNode* b) {
                    return a->position1D < b->position1D;
                });

            // Find the two nodes surrounding value.
            const AnimBlendNode* left = sorted.front();
            const AnimBlendNode* right = sorted.back();
            float alpha = 0.0f;

            for (std::size_t i = 0; i + 1 < sorted.size(); ++i) {
                if (sorted[i]->position1D <= value && sorted[i + 1]->position1D >= value) {
                    left = sorted[i];
                    right = sorted[i + 1];
                    float span = right->position1D - left->position1D;
                    alpha = span > 0.0f ? (value - left->position1D) / span : 0.0f;
                    break;
                }
            }

            alpha = fm::clamp(alpha, 0.0f, 1.0f);

            // Sample both clips and blend.
            float t = time;
            if (loop) {
                t = fmod(time, 0.0f); // placeholder; per-clip loop handled below
            }

            BlendedPose poseA = sampleClip(left->clip, basePose, time, loop);
            BlendedPose poseB = sampleClip(right->clip, basePose, time, loop);

            // Blend: poseA * (1-alpha) + poseB * alpha
            for (std::size_t i = 0; i < poseA.bones.size(); ++i) {
                if (i >= poseB.bones.size()) break;
                poseA.bones[i].position = fm::lerp(poseA.bones[i].position,
                                                    poseB.bones[i].position, alpha);
                poseA.bones[i].rotation = Quat::slerp(poseA.bones[i].rotation,
                                                     poseB.bones[i].rotation, alpha);
                poseA.bones[i].scale = fm::lerp(poseA.bones[i].scale,
                                                 poseB.bones[i].scale, alpha);
            }
            return poseA;
        }

        case AnimBlendTreeType::Blend2D: {
            auto itX = params.find(parameterXName);
            auto itY = params.find(parameterYName);
            float x = itX != params.end() ? itX->second.asFloat() : 0.0f;
            float y = itY != params.end() ? itY->second.asFloat() : 0.0f;

            if (nodes.empty()) {
                return sampleClip(directClip, basePose, time, loop);
            }
            if (nodes.size() == 1) {
                return sampleClip(nodes[0].clip, basePose, time, loop);
            }

            // Find the three nearest nodes (triangle blend).
            // For simplicity, find the nearest node and blend with
            // its neighbors based on distance.
            const AnimBlendNode* nearest = &nodes[0];
            float minDist = (x - nearest->positionX) * (x - nearest->positionX) +
                            (y - nearest->positionY) * (y - nearest->positionY);
            for (const auto& n : nodes) {
                float d = (x - n.positionX) * (x - n.positionX) +
                          (y - n.positionY) * (y - n.positionY);
                if (d < minDist) {
                    minDist = d;
                    nearest = &n;
                }
            }

            // Collect weights: nearest gets highest weight, others
            // get weight proportional to inverse distance.
            std::vector<std::pair<const AnimBlendNode*, float>> weighted;
            float totalWeight = 0.0f;
            for (const auto& n : nodes) {
                float dx = x - n.positionX;
                float dy = y - n.positionY;
                float dist = sqrtf(dx * dx + dy * dy + 0.0001f);
                float w = 1.0f / dist;
                weighted.emplace_back(&n, w);
                totalWeight += w;
            }

            if (totalWeight <= 0.0f) {
                return sampleClip(nearest->clip, basePose, time, loop);
            }

            // Normalize weights and accumulate.
            BlendedPose result = sampleClip(weighted[0].first->clip, basePose, time, loop);
            for (std::size_t i = 1; i < weighted.size(); ++i) {
                float norm = weighted[i].second / totalWeight;
                BlendedPose pose = sampleClip(weighted[i].first->clip, basePose, time, loop);
                for (std::size_t j = 0; j < result.bones.size(); ++j) {
                    if (j >= pose.bones.size()) break;
                    result.bones[j].position = fm::lerp(result.bones[j].position,
                                                         pose.bones[j].position, norm);
                    result.bones[j].rotation = Quat::slerp(result.bones[j].rotation,
                                                         pose.bones[j].rotation, norm);
                    result.bones[j].scale = fm::lerp(result.bones[j].scale,
                                                     pose.bones[j].scale, norm);
                }
            }
            return result;
        }
    }

    BlendedPose result;
    result.bones = basePose;
    return result;
}

// ============================================================================
// AnimStateMachine
// ============================================================================

AnimState* AnimStateMachine::addState(AnimState state) {
    auto ptr = std::make_unique<AnimState>(std::move(state));
    AnimState* raw = ptr.get();
    states_[raw->name] = std::move(ptr);
    return raw;
}

AnimState* AnimStateMachine::getState(const std::string& name) {
    auto it = states_.find(name);
    return it != states_.end() ? it->second.get() : nullptr;
}

const AnimState* AnimStateMachine::getState(const std::string& name) const {
    auto it = states_.find(name);
    return it != states_.end() ? it->second.get() : nullptr;
}

bool AnimStateMachine::hasState(const std::string& name) const {
    return states_.find(name) != states_.end();
}

void AnimStateMachine::setInitialState(const std::string& name) {
    if (states_.find(name) != states_.end()) {
        initialStateName_ = name;
        currentStateName_ = name;
        started_ = true;
        transitioning_ = false;
        stateTime_ = 0.0f;
    }
}

AnimParameter* AnimStateMachine::addParameter(AnimParameter param) {
    auto it = parameters_.find(param.name);
    if (it != parameters_.end()) return &it->second;
    auto [newIt, _] = parameters_.emplace(param.name, std::move(param));
    return &newIt->second;
}

AnimParameter* AnimStateMachine::getParameter(const std::string& name) {
    auto it = parameters_.find(name);
    return it != parameters_.end() ? &it->second : nullptr;
}

bool AnimStateMachine::setParameter(const std::string& name, float value) {
    auto it = parameters_.find(name);
    if (it == parameters_.end()) return false;
    if (it->second.isFloat()) {
        it->second.setFloat(value);
        return true;
    }
    return false;
}

bool AnimStateMachine::setParameter(const std::string& name, bool value) {
    auto it = parameters_.find(name);
    if (it == parameters_.end()) return false;
    if (it->second.isBool()) {
        it->second.setBool(value);
        return true;
    }
    return false;
}

void AnimStateMachine::startTransition(const std::string& target, float duration) {
    previousStateName_ = currentStateName_;
    currentStateName_ = target;
    transitioning_ = true;
    transitionElapsed_ = 0.0f;
    transitionDuration_ = duration;  // 0 = instant
    transitionProgress_ = 0.0f;
    stateTime_ = 0.0f;
    previousStateTime_ = 0.0f;
}

void AnimStateMachine::evaluateTransitions() {
    AnimState* current = getState(currentStateName_);
    if (!current) return;

    for (const auto& trans : current->transitions) {
        if (trans.canTransition(parameters_)) {
            startTransition(trans.targetState, trans.fadeDuration);
            return;
        }
    }
}

AnimState* AnimStateMachine::currentState() {
    return getState(currentStateName_);
}

const AnimState* AnimStateMachine::currentState() const {
    return getState(currentStateName_);
}

bool AnimStateMachine::forceTransition(const std::string& targetState, float fadeDuration) {
    if (states_.find(targetState) == states_.end()) return false;
    if (currentStateName_ == targetState) return false;
    startTransition(targetState, fadeDuration);
    return true;
}

BlendedPose AnimStateMachine::update(const std::vector<BonePose>& basePose, float dt) {
    if (!started_) return BlendedPose{basePose};

    // Advance state time.
    stateTime_ += dt;
    if (transitioning_) {
        transitionElapsed_ += dt;
        transitionProgress_ = transitionDuration_ > 0.0f
            ? fm::clamp(transitionElapsed_ / transitionDuration_, 0.0f, 1.0f)
            : 1.0f;

        if (transitionProgress_ >= 1.0f) {
            transitioning_ = false;
            transitionProgress_ = 1.0f;
        }
    }

    // Evaluate transitions (after advancing time, so conditions
    // see the updated state).
    if (!transitioning_) {
        evaluateTransitions();
    }

    AnimState* current = currentState();
    if (!current) return BlendedPose{basePose};

    // If transitioning, blend between previous and current states.
    if (transitioning_ && !previousStateName_.empty()) {
        AnimState* prev = getState(previousStateName_);
        if (prev) {
            BlendedPose posePrev = prev->sample(parameters_, basePose, dt, previousStateTime_);
            BlendedPose poseCur = current->sample(parameters_, basePose, dt, stateTime_);

            float alpha = transitionProgress_;
            for (std::size_t i = 0; i < posePrev.bones.size(); ++i) {
                if (i >= poseCur.bones.size()) break;
                posePrev.bones[i].position = fm::lerp(posePrev.bones[i].position,
                                                        poseCur.bones[i].position, alpha);
                posePrev.bones[i].rotation = Quat::slerp(posePrev.bones[i].rotation,
                                                        poseCur.bones[i].rotation, alpha);
                posePrev.bones[i].scale = fm::lerp(posePrev.bones[i].scale,
                                                    poseCur.bones[i].scale, alpha);
            }
            previousStateTime_ += dt;
            return posePrev;
        }
    }

    // Normal sampling.
    return current->sample(parameters_, basePose, dt, stateTime_);
}

} // namespace fm
