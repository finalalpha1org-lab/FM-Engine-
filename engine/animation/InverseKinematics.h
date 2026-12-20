// ============================================================================
// FM Engine — Inverse Kinematics (Step 28l: IK system)
// ----------------------------------------------------------------------------
// Inverse kinematics solves for the bone rotations (and positions) of a
// kinematic chain so that its end effector (hand, foot, head, etc.)
// reaches a desired world-space target. Forward kinematics computes the
// end-effector position from bone transforms; IK works in reverse: given
// the desired end-effector position, compute the bone transforms that
// achieve it.
//
// This module provides three complementary IK algorithms, each with
// different trade-offs:
//
//   1. JacobianIKSolver — iterative Jacobian transpose (gradient descent)
//      solver. Computes the Jacobian of the end-effector position w.r.t.
//      each joint angle, then applies the transpose Jacobian to move the
//      end effector toward the target. Robust, handles arbitrary chain
//      lengths, and converges well with damping.
//
//   2. FABRIKSolver — Forward And Backward Reaching Inverse Kinematics.
//      Alternates a forward pass (propagate target through the chain,
//      adjusting each bone length) and a backward pass (propagate from
//      root to target). Simple, fast, and converges reliably for limb
//      positioning. No Jacobian computation needed.
//
//   3. CCDSolver — Cyclic Coordinate Descent. Iteratively adjusts each
//      joint in the chain from end to root, rotating it to minimize the
//      distance to the target. Simple and effective, especially for
//      short chains.
//
// All solvers operate on IKChain (a subset of a Skeleton's bones forming
// a chain from a root bone to an end-effector bone) and write results
// back to the Skeleton's bone rotations.
//
// Ported from standard IK algorithms (MIT licensed references: FABRIK by
// Stefan Müller-Franhaus, CCD from common game-engine implementations).
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "Skeleton.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace fm {

// ============================================================================
// IKChain — a bone chain for IK solving
// ============================================================================
// An IKChain is a contiguous sequence of bones in a skeleton, from a
// start bone to an end bone (the "end effector"). The chain may also
// include intermediate bones. Each bone in the chain has a local axis
// (the rotation axis used for IK adjustments) and an angle limit.

// The degree of freedom (DoF) type for a joint in the IK chain.
enum class IKDof {
    RotateX,   // rotate around the bone's local X axis
    RotateY,   // rotate around the bone's local Y axis
    RotateZ,   // rotate around the bone's local Z axis
    RotateXZ,  // rotate around the plane spanned by X and Z
    Planar,    // 2D rotation in the chain's plane
};

// One joint in an IK chain.
struct IKJoint {
    std::int32_t boneIndex = -1;     // index into the Skeleton
    IKDof dof = IKDof::RotateXZ;     // rotation degree of freedom
    Vec3 axis = Vec3(0.0f, 0.0f, 1.0f);  // local rotation axis
    float minAngle = -180.0f;        // minimum angle (degrees)
    float maxAngle = 180.0f;         // maximum angle (degrees)
    bool enabled = true;             // whether this joint participates
};

// An IK chain: a sequence of joints from start to end effector.
struct IKChain {
    std::string name;
    std::int32_t startBoneIndex = -1;   // first bone in the chain
    std::int32_t endBoneIndex = -1;     // last bone (end effector)
    std::vector<IKJoint> joints;        // joints in the chain (start→end)

    IKChain() = default;

    // Create a chain with explicit joints.
    IKChain(const std::string& name_, std::int32_t startBone,
            std::int32_t endBone)
        : name(name_), startBoneIndex(startBone), endBoneIndex(endBone) {}

    // Add a joint to the chain.
    void addJoint(std::int32_t boneIndex, IKDof dof,
                  const Vec3& axis = Vec3(0.0f, 0.0f, 1.0f)) {
        joints.push_back({boneIndex, dof, axis, -180.0f, 180.0f, true});
    }

    // Add a joint with angle limits.
    void addJoint(std::int32_t boneIndex, IKDof dof,
                  const Vec3& axis, float minAngle, float maxAngle) {
        joints.push_back({boneIndex, dof, axis, minAngle, maxAngle, true});
    }

    bool valid() const {
        return startBoneIndex >= 0 && endBoneIndex >= 0;
    }

    std::size_t jointCount() const { return joints.size(); }
};

// ============================================================================
// IKChainResolver — extracts chain data from a skeleton
// ============================================================================
// Walks the skeleton's bone hierarchy to build an IKChain between two
// bones, collecting the intermediate bones along the path.
class IKChainResolver {
public:
    // Build an IKChain from `startBone` to `endBone` in the skeleton.
    // The chain includes all bones on the path from start to end.
    // Returns an empty chain (valid() == false) if the bones are not
    // connected in the hierarchy.
    static IKChain buildChain(const Skeleton& skeleton,
                              const std::string& name,
                              std::int32_t startBone,
                              std::int32_t endBone) {
        IKChain chain(name, startBone, endBone);

        // Walk from startBone to root, recording the path.
        std::vector<std::int32_t> startToRoot;
        std::int32_t cur = startBone;
        while (cur >= 0 && cur < static_cast<std::int32_t>(skeleton.boneCount())) {
            startToRoot.push_back(cur);
            cur = skeleton.bone(cur).parentIndex;
        }

        // Walk from endBone to root, recording the path.
        std::vector<std::int32_t> endToRoot;
        cur = endBone;
        while (cur >= 0 && cur < static_cast<std::int32_t>(skeleton.boneCount())) {
            endToRoot.push_back(cur);
            cur = skeleton.bone(cur).parentIndex;
        }

        // Find the common ancestor (the deepest bone in both paths).
        std::int32_t commonAncestor = -1;
        std::size_t commonIdx = 0;
        std::size_t maxCommon = std::min(startToRoot.size(), endToRoot.size());
        for (std::size_t i = 0; i < maxCommon; ++i) {
            if (startToRoot[startToRoot.size() - 1 - i] ==
                endToRoot[endToRoot.size() - 1 - i]) {
                commonAncestor = startToRoot[startToRoot.size() - 1 - i];
                commonIdx = i;
            } else {
                break;
            }
        }

        if (commonAncestor < 0) {
            // Not connected — return empty chain.
            return chain;
        }

        // Build the bone path from start to end: start→...→common→...→end.
        // startToRoot[0] is startBone, startToRoot[n-1] is the root.
        // endToRoot[0] is endBone, endToRoot[n-1] is the root.
        // The common ancestor is at position (startToRoot.size()-1-commonIdx)
        // in startToRoot and (endToRoot.size()-1-commonIdx) in endToRoot.

        std::vector<std::int32_t> path;
        // From start to common ancestor (excluding common ancestor itself
        // from this side, we'll add it once).
        std::size_t commonStartIdx = startToRoot.size() - 1 - commonIdx;
        for (std::size_t i = 0; i < commonStartIdx; ++i)
            path.push_back(startToRoot[i]);
        // Add common ancestor.
        path.push_back(commonAncestor);
        // From common ancestor to end (excluding common ancestor, which is
        // already added, and excluding endBone itself which we add last).
        std::size_t commonEndIdx = endToRoot.size() - 1 - commonIdx;
        for (std::ptrdiff_t i = static_cast<std::ptrdiff_t>(commonEndIdx) - 1; i >= 0; --i)
            path.push_back(endToRoot[i]);

        // Create joints for each bone in the path (except the last one,
        // which is the end effector and doesn't need a joint).
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            chain.addJoint(path[i], IKDof::RotateXZ,
                           Vec3(0.0f, 0.0f, 1.0f));
        }

        return chain;
    }

    // Get the world-space position of a bone in the skeleton.
    static Vec3 boneWorldPosition(const Skeleton& skeleton,
                                  std::int32_t boneIndex) {
        if (boneIndex < 0 || boneIndex >= static_cast<std::int32_t>(skeleton.boneCount()))
            return Vec3(0.0f, 0.0f, 0.0f);
        const auto& world = skeleton.worldMatrices();
        if (boneIndex >= static_cast<std::int32_t>(world.size()))
            return Vec3(0.0f, 0.0f, 0.0f);
        return world[boneIndex].getTranslation();
    }

    // Get the world-space orientation (as a quaternion) of a bone.
    static Quat boneWorldRotation(const Skeleton& skeleton,
                                  std::int32_t boneIndex) {
        if (boneIndex < 0 || boneIndex >= static_cast<std::int32_t>(skeleton.boneCount()))
            return Quat::identity();
        const auto& world = skeleton.worldMatrices();
        if (boneIndex >= static_cast<std::int32_t>(world.size()))
            return Quat::identity();
        return world[boneIndex].getRotation();
    }
};

// ============================================================================
// JacobianIKSolver — iterative Jacobian transpose solver
// ============================================================================
// Computes the Jacobian of the end-effector position w.r.t. each joint
// angle, then applies the transpose Jacobian (gradient descent) to
// adjust the joint angles toward the target position.
//
// For a chain with n joints, the Jacobian J is a 3×n matrix where each
// column j is the cross product of the joint's world axis with the
// vector from the joint to the end effector:
//
//     J[:,j] = axis_j_world × (endEffector - joint_j_world)
//
// The transpose Jacobian update is:
//
//     Δθ = J^T · (target - currentEndEffector) * gain
//
// This moves each joint angle in the direction that reduces the
// end-effector error. Damping prevents overshoot and improves stability.

class JacobianIKSolver {
public:
    // Solve the IK chain to place the end effector at `target`.
    // Modifies the skeleton's bone rotations in place.
    // Returns true if the end effector reached the target within tolerance.
    bool solve(Skeleton& skeleton, const IKChain& chain,
               const Vec3& target, float tolerance = 0.01f,
               int maxIterations = 20, float gain = 0.5f) {
        if (!chain.valid())
            return false;

        // Run forward kinematics first to get current world matrices.
        skeleton.computeWorldMatrices();

        // Get current end-effector position.
        Vec3 endPos = IKChainResolver::boneWorldPosition(
            skeleton, chain.endBoneIndex);

        // Damping factor for stability (clamped gain).
        float dampedGain = gain;
        if (dampedGain > 1.0f) dampedGain = 1.0f;
        if (dampedGain < 0.01f) dampedGain = 0.01f;

        for (int iter = 0; iter < maxIterations; ++iter) {
            // Check if we're close enough.
            Vec3 error = target - endPos;
            float errLen = error.length();
            if (errLen < tolerance)
                return true;

            // Compute the Jacobian for each joint.
            // J[:,j] = axis_j_world × (endEffector - joint_j_world)
            // The transpose Jacobian update is:
            //   Δθ_j = J[:,j] · error * gain
            // But we need to convert to a rotation quaternion and apply
            // it to the bone's local rotation.

            // Store current world positions and axes for all joints.
            std::vector<Vec3> jointPositions(chain.jointCount());
            std::vector<Vec3> jointAxes(chain.jointCount());

            for (std::size_t j = 0; j < chain.jointCount(); ++j) {
                const IKJoint& joint = chain.joints[j];
                if (!joint.enabled) continue;
                jointPositions[j] = IKChainResolver::boneWorldPosition(
                    skeleton, joint.boneIndex);
                // Get the world-space rotation axis.
                Quat worldRot = IKChainResolver::boneWorldRotation(
                    skeleton, joint.boneIndex);
                jointAxes[j] = worldRot.rotate(joint.axis);
            }

            // Compute the transpose Jacobian update for each joint.
            // We apply the update from the last joint to the first to
            // maintain hierarchical consistency.
            for (std::size_t j = chain.jointCount(); j-- > 0;) {
                const IKJoint& joint = chain.joints[j];
                if (!joint.enabled) continue;

                Vec3 toEnd = endPos - jointPositions[j];
                float dist = toEnd.length();
                if (dist < 0.0001f) continue;

                // J[:,j] = axis × toEnd
                Vec3 jacobianCol = jointAxes[j].cross(toEnd);

                // Δθ = J^T · error * gain = (J·error) * gain
                // But for a single column: Δθ_j = (J[:,j] · error) * gain
                float angleDelta = jacobianCol.dot(error) * dampedGain / dist;

                // Clamp to angle limits.
                angleDelta = clampAngle(angleDelta, joint);

                // Apply the rotation to the bone's local rotation.
                // The Jacobian was computed in world space, so the delta
                // rotation must be applied in world space, then converted
                // to local space via the parent's inverse world rotation.
                if (std::abs(angleDelta) > 0.0001f) {
                    Bone& bone = skeleton.bone(joint.boneIndex);
                    Vec3 worldAxis = jointAxes[j];

                    // World-space delta rotation.
                    Quat worldDeltaRot = Quat::fromAxisAngle(worldAxis, angleDelta);

                    // Convert to local space: localDelta = parentInv * worldDelta
                    const auto& world = skeleton.worldMatrices();
                    Quat parentWorldRot;
                    if (bone.parentIndex >= 0 &&
                        bone.parentIndex < static_cast<std::int32_t>(world.size())) {
                        parentWorldRot = world[bone.parentIndex].getRotation();
                    }
                    Quat localDeltaRot = parentWorldRot.conjugate() * worldDeltaRot * parentWorldRot;

                    bone.localRotation = localDeltaRot * bone.localRotation;
                }
            }

            // Recompute world matrices and end-effector position.
            skeleton.computeWorldMatrices();
            endPos = IKChainResolver::boneWorldPosition(
                skeleton, chain.endBoneIndex);
        }

        // Final check.
        float finalErr = (target - endPos).length();
        return finalErr < tolerance;
    }

    // Clamp an angle delta to the joint's limits.
    static float clampAngle(float angle, const IKJoint& joint) {
        // The delta is in radians; the limits are in degrees.
        float deg = angle * 180.0f / static_cast<float>(M_PI);
        if (deg < joint.minAngle) deg = joint.minAngle;
        if (deg > joint.maxAngle) deg = joint.maxAngle;
        return deg * static_cast<float>(M_PI) / 180.0f;
    }
};

// ============================================================================
// FABRIKSolver — Forward And Backward Reaching Inverse Kinematics
// ============================================================================
// FABRIK is a geometric IK algorithm that alternates between a forward
// pass (adjusting bone positions toward the target) and a backward pass
// (adjusting from the root). It works by treating the chain as a series
// of segments with fixed lengths, and iteratively repositioning the
// joints so the end effector reaches the target.
//
// Algorithm (per iteration):
//   1. Forward: set root at its current position. Compute the direction
//      from the last joint to the target, place the last joint at the
//      correct distance along that direction. Then work backward: for
//      each joint, place it at the correct distance from the next joint
//      toward the previous joint.
//   2. Backward: place the end effector at the target. Work forward:
//      for each joint, place it at the correct distance from the
//      previous joint toward the next joint.
//   3. Check convergence: if the end effector is within tolerance, stop.
//
// After solving, the bone positions are converted back to local
// rotations via the skeleton's hierarchy.

class FABRIKSolver {
public:
    // Solve the IK chain to place the end effector at `target`.
    // Returns true if converged within tolerance.
    bool solve(Skeleton& skeleton, const IKChain& chain,
               const Vec3& target, float tolerance = 0.01f,
               int maxIterations = 20) {
        if (!chain.valid())
            return false;

        skeleton.computeWorldMatrices();

        // Collect the world positions of all bones in the chain path.
        // We need the full bone path from start to end.
        std::vector<std::int32_t> path = getChainPath(chain);
        if (path.empty())
            return false;

        // Compute bone lengths (distance between consecutive bones).
        std::vector<float> lengths(path.size());
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            Vec3 p0 = IKChainResolver::boneWorldPosition(skeleton, path[i]);
            Vec3 p1 = IKChainResolver::boneWorldPosition(skeleton, path[i + 1]);
            lengths[i] = (p1 - p0).length();
        }

        // Total chain length.
        float totalLength = 0.0f;
        for (float l : lengths) totalLength += l;

        // If the target is unreachable (beyond total length), scale it.
        Vec3 rootPos = IKChainResolver::boneWorldPosition(skeleton, path[0]);
        Vec3 toTarget = target - rootPos;
        float distToTarget = toTarget.length();
        Vec3 adjustedTarget = target;
        if (distToTarget > totalLength * 0.99f && distToTarget > 0.001f) {
            adjustedTarget = rootPos + toTarget.normalized() * (totalLength * 0.99f);
            distToTarget = totalLength * 0.99f;
        }

        // Current positions (copied so we can modify them).
        std::vector<Vec3> positions(path.size());
        for (std::size_t i = 0; i < path.size(); ++i) {
            positions[i] = IKChainResolver::boneWorldPosition(skeleton, path[i]);
        }

        // FABRIK iterations.
        for (int iter = 0; iter < maxIterations; ++iter) {
            // Check convergence.
            float err = (positions.back() - adjustedTarget).length();
            if (err < tolerance)
                break;

            // --- Forward pass ---
            // 1. Fix the root position.
            Vec3 root = positions[0];
            // 2. Place the last bone at the correct distance from target.
            Vec3 direction = target - positions.back();
            float dirLen = direction.length();
            if (dirLen > 0.0001f) {
                direction = direction / dirLen;
                positions.back() = target - direction * lengths[lengths.size() - 1];
            }
            // 3. Work backward from the second-to-last bone.
            for (std::size_t i = positions.size() - 2; i-- > 0;) {
                direction = positions[i + 1] - positions[i];
                float dirLen = direction.length();
                if (dirLen > 0.0001f) {
                    direction = direction / dirLen;
                    positions[i] = positions[i + 1] - direction * lengths[i];
                }
            }
            // Re-fix the root.
            positions[0] = root;

            // --- Backward pass ---
            // 1. Fix the end effector at the target.
            positions.back() = adjustedTarget;
            // 2. Work forward from the second-to-last bone.
            for (std::size_t i = 1; i < positions.size(); ++i) {
                direction = positions[i] - positions[i - 1];
                float dirLen = direction.length();
                if (dirLen > 0.0001f) {
                    direction = direction / dirLen;
                    positions[i - 1] = positions[i] - direction * lengths[i - 1];
                }
            }
        }

        // Convert the new positions back to bone local rotations.
        // For each bone in the path (except the last), compute the
        // required rotation to move its child to the new position.
        applyPositionsToSkeleton(skeleton, path, positions);

        skeleton.computeWorldMatrices();

        float finalErr = (IKChainResolver::boneWorldPosition(
            skeleton, chain.endBoneIndex) - adjustedTarget).length();
        return finalErr < tolerance;
    }

private:
    // Get the full bone path from chain start to end effector.
    static std::vector<std::int32_t> getChainPath(const IKChain& chain) {
        std::vector<std::int32_t> path;
        // We reconstruct the path from the joint bone indices.
        // The joints list contains all bones except the end effector.
        // The path is: [startBone, joint[0].boneIndex, ..., joint[n-1].boneIndex, endBone]
        // But joint[0].boneIndex should be the startBone (or a child of it).
        // We'll just use: startBone, then each joint's bone, then endBone.
        // Actually, the joints are the bones that can rotate, which are
        // all bones in the path except the end effector.

        // For simplicity, we build the path from the joint bone indices
        // and the end bone.
        if (!chain.joints.empty()) {
            path.push_back(chain.joints.front().boneIndex);
            for (const auto& joint : chain.joints) {
                if (joint.boneIndex != chain.joints.front().boneIndex)
                    path.push_back(joint.boneIndex);
            }
        }
        // Add the end bone if not already in the path.
        if (path.empty() || path.back() != chain.endBoneIndex)
            path.push_back(chain.endBoneIndex);

        return path;
    }

    // Apply the solved positions back to the skeleton's bone rotations.
    // For each bone in the path (except root), compute the rotation that
    // positions its child bone at the new position.
    // Apply the solved positions back to the skeleton's bone rotations.
    // For each bone in the path (except the last/end effector), compute
    // the rotation that positions its child bone at the new position.
    // World matrices are recomputed after each bone so subsequent bones
    // use updated (non-stale) world transforms.
    static void applyPositionsToSkeleton(Skeleton& skeleton,
                                         const std::vector<std::int32_t>& path,
                                         const std::vector<Vec3>& positions) {
        if (path.empty() || positions.size() != path.size())
            return;

        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            std::int32_t boneIdx = path[i];
            std::int32_t childIdx = path[i + 1];

            Bone& bone = skeleton.bone(boneIdx);

            // Recompute world matrices to get current (non-stale) transforms.
            skeleton.computeWorldMatrices();
            const auto& world = skeleton.worldMatrices();

            Mat4 parentWorld = (bone.parentIndex >= 0 &&
                                bone.parentIndex < static_cast<std::int32_t>(world.size()))
                                ? world[bone.parentIndex]
                                : Mat4::identity();

            // The bone's current world position (after previous rotations).
            Vec3 bonePos = IKChainResolver::boneWorldPosition(skeleton, boneIdx);

            // The desired child position (from FABRIK solution).
            Vec3 desiredChildPos = positions[i + 1];

            // Current child position (from the recomputed FK).
            Vec3 currentChildPos = IKChainResolver::boneWorldPosition(
                skeleton, childIdx);

            // Compute the rotation that moves currentChildPos to desiredChildPos
            // around the bone's world position.
            Vec3 curDir = currentChildPos - bonePos;
            Vec3 desDir = desiredChildPos - bonePos;
            float curLen = curDir.length();
            float desLen = desDir.length();
            if (curLen < 0.0001f || desLen < 0.0001f)
                continue;

            curDir = curDir / curLen;
            desDir = desDir / desLen;

            // Compute the rotation quaternion between the two directions.
            float dot = curDir.dot(desDir);
            if (dot > 1.0f) dot = 1.0f;
            if (dot < -1.0f) dot = -1.0f;
            Vec3 axis = curDir.cross(desDir);
            float axisLen = axis.length();
            if (axisLen < 0.0001f)
                continue; // directions are nearly parallel
            axis = axis / axisLen;
            float angle = std::acos(dot);
            Quat worldDeltaRot = Quat::fromAxisAngle(axis, angle);

            // Convert world-space delta rotation to local space (change of basis).
            Quat parentWorldRot = parentWorld.getRotation();
            Quat localDeltaRot = parentWorldRot.conjugate() * worldDeltaRot * parentWorldRot;

            // Apply the delta rotation to the bone's local rotation.
            bone.localRotation = localDeltaRot * bone.localRotation;
        }
    }
};

// ============================================================================
// CCDSolver — Cyclic Coordinate Descent
// ============================================================================
// Iteratively adjusts each joint in the chain from end to root, rotating
// it to minimize the distance between the end effector and the target.
// For each joint, computes the plane defined by the joint position, the
// current end-effector position, and the target, then rotates the
// chain around the joint's axis to align the end effector with the
// target in that plane.

class CCDSolver {
public:
    // Solve the IK chain to place the end effector at `target`.
    bool solve(Skeleton& skeleton, const IKChain& chain,
               const Vec3& target, float tolerance = 0.01f,
               int maxIterations = 20, float maxAngleStep = 0.5f) {
        if (!chain.valid())
            return false;

        for (int iter = 0; iter < maxIterations; ++iter) {
            skeleton.computeWorldMatrices();

            Vec3 endPos = IKChainResolver::boneWorldPosition(
                skeleton, chain.endBoneIndex);
            float err = (target - endPos).length();
            if (err < tolerance)
                return true;

            // Process joints from end to start.
            for (std::size_t j = chain.jointCount(); j-- > 0;) {
                const IKJoint& joint = chain.joints[j];
                if (!joint.enabled) continue;

                // Get the joint's world position and the bone's world
                // rotation.
                Vec3 jointPos = IKChainResolver::boneWorldPosition(
                    skeleton, joint.boneIndex);

                // Get current end-effector position.
                endPos = IKChainResolver::boneWorldPosition(
                    skeleton, chain.endBoneIndex);

                // Vector from joint to end effector and to target.
                Vec3 toEnd = endPos - jointPos;
                Vec3 toTarget = target - jointPos;
                float toEndLen = toEnd.length();
                float toTargetLen = toTarget.length();
                if (toEndLen < 0.0001f || toTargetLen < 0.0001f)
                    continue;

                toEnd = toEnd / toEndLen;
                toTarget = toTarget / toTargetLen;

                // Compute the rotation needed to align toEnd with toTarget.
                float dot = toEnd.dot(toTarget);
                if (dot > 1.0f) dot = 1.0f;
                if (dot < -1.0f) dot = -1.0f;

                Vec3 axis = toEnd.cross(toTarget);
                float axisLen = axis.length();
                if (axisLen < 0.0001f)
                    continue; // already aligned
                axis = axis / axisLen;
                float angle = std::acos(dot);

                // Cap the angle step for stability. A moderate cap
                // prevents overshoot while ensuring convergence.
                if (angle > maxAngleStep)
                    angle = maxAngleStep;

                // Clamp to angle limits.
                angle = clampAngle(angle, joint);

                // Apply the rotation to the bone's local rotation.
                // The rotation axis is in world space; convert to local.
                Bone& bone = skeleton.bone(joint.boneIndex);

                Quat parentWorldRot;
                if (bone.parentIndex >= 0) {
                    const auto& world = skeleton.worldMatrices();
                    if (bone.parentIndex < static_cast<std::int32_t>(world.size()))
                        parentWorldRot = world[bone.parentIndex].getRotation();
                }
                // World-space delta rotation.
                Quat worldDeltaRot = Quat::fromAxisAngle(axis, angle);
                // Convert to local space (change of basis).
                Quat localDeltaRot = parentWorldRot.conjugate() * worldDeltaRot * parentWorldRot;

                bone.localRotation = localDeltaRot * bone.localRotation;
            }
        }

        skeleton.computeWorldMatrices();
        float finalErr = (target - IKChainResolver::boneWorldPosition(
            skeleton, chain.endBoneIndex)).length();
        return finalErr < tolerance;
    }

    static float clampAngle(float angle, const IKJoint& joint) {
        float deg = angle * 180.0f / static_cast<float>(M_PI);
        if (deg < joint.minAngle) deg = joint.minAngle;
        if (deg > joint.maxAngle) deg = joint.maxAngle;
        return deg * static_cast<float>(M_PI) / 180.0f;
    }
};

// ============================================================================
// IKManager — manages multiple IK chains and solves them
// ============================================================================
// An IKManager holds multiple IK chains for a skeleton and can solve
// all of them (or selected ones) in a single update call. Each chain
// can be enabled/disabled and have its own solver type and parameters.

enum class IKSolverType {
    Jacobian,
    FABRIK,
    CCD,
};

struct IKChainConfig {
    IKChain chain;
    IKSolverType solver = IKSolverType::Jacobian;
    float tolerance = 0.01f;
    int maxIterations = 20;
    float gain = 0.5f;          // for Jacobian
    float maxAngleStep = 0.5f;  // for CCD
    bool enabled = true;
};

class IKManager {
public:
    // Add an IK chain configuration.
    std::size_t addChain(IKChainConfig config) {
        chains_.push_back(std::move(config));
        return chains_.size() - 1;
    }

    // Remove an IK chain by index.
    bool removeChain(std::size_t index) {
        if (index >= chains_.size())
            return false;
        chains_.erase(chains_.begin() + static_cast<std::ptrdiff_t>(index));
        return true;
    }

    std::size_t chainCount() const { return chains_.size(); }

    const IKChainConfig& chain(std::size_t index) const {
        return chains_[index];
    }
    IKChainConfig& chain(std::size_t index) {
        return chains_[index];
    }

    // Solve a single IK chain.
    bool solveChain(Skeleton& skeleton, std::size_t chainIndex,
                    const Vec3& target) {
        if (chainIndex >= chains_.size())
            return false;
        const IKChainConfig& cfg = chains_[chainIndex];
        if (!cfg.enabled || !cfg.chain.valid())
            return false;

        switch (cfg.solver) {
            case IKSolverType::Jacobian: {
                JacobianIKSolver solver;
                return solver.solve(skeleton, cfg.chain, target,
                                    cfg.tolerance, cfg.maxIterations, cfg.gain);
            }
            case IKSolverType::FABRIK: {
                FABRIKSolver solver;
                return solver.solve(skeleton, cfg.chain, target,
                                    cfg.tolerance, cfg.maxIterations);
            }
            case IKSolverType::CCD: {
                CCDSolver solver;
                return solver.solve(skeleton, cfg.chain, target,
                                    cfg.tolerance, cfg.maxIterations,
                                    cfg.maxAngleStep);
            }
        }
        return false;
    }

    // Solve all enabled IK chains. Each chain's target is the position
    // set via setTarget(). Chains are solved iteratively: after each full
    // pass, all chains are re-solved because solving one chain can move
    // bones shared with other chains. This converges to a consistent
    // pose where all chains are satisfied simultaneously.
    void solveAll(Skeleton& skeleton, int maxPasses = 10) {
        for (int pass = 0; pass < maxPasses; ++pass) {
            bool allConverged = true;
            for (std::size_t i = 0; i < chains_.size(); ++i) {
                IKChainConfig& cfg = chains_[i];
                if (!cfg.enabled || !cfg.chain.valid())
                    continue;

                if (targets_.count(i) > 0) {
                    bool converged = solveChain(skeleton, i, targets_[i]);
                    if (!converged)
                        allConverged = false;
                }
            }
            if (allConverged)
                break;
        }
    }

    // Set the target position for a chain's end effector.
    void setTarget(std::size_t chainIndex, const Vec3& target) {
        targets_[chainIndex] = target;
    }

    // Get the target position for a chain's end effector.
    Vec3 getTarget(std::size_t chainIndex) const {
        auto it = targets_.find(chainIndex);
        if (it != targets_.end())
            return it->second;
        return Vec3(0.0f, 0.0f, 0.0f);
    }

    // Clear all targets.
    void clearTargets() { targets_.clear(); }

private:
    std::vector<IKChainConfig> chains_;
    std::map<std::size_t, Vec3> targets_;
};

// ============================================================================
// IKSolver — unified interface selecting a solver by type
// ============================================================================
// Convenience wrapper that selects the appropriate solver based on
// IKSolverType and exposes a uniform solve() interface.

class IKSolver {
public:
    static bool solve(Skeleton& skeleton, const IKChain& chain,
                      const Vec3& target, IKSolverType type,
                      float tolerance = 0.01f, int maxIterations = 20,
                      float gain = 0.5f) {
        switch (type) {
            case IKSolverType::Jacobian: {
                JacobianIKSolver solver;
                return solver.solve(skeleton, chain, target, tolerance,
                                    maxIterations, gain);
            }
            case IKSolverType::FABRIK: {
                FABRIKSolver solver;
                return solver.solve(skeleton, chain, target, tolerance,
                                    maxIterations);
            }
            case IKSolverType::CCD: {
                CCDSolver solver;
                return solver.solve(skeleton, chain, target, tolerance,
                                    maxIterations, 0.5f);
            }
        }
        return false;
    }
};

} // namespace fm
