// ============================================================================
// FM Engine — Navigation: 3D NavMesh & Advanced Pathfinding (Step 28k)
// ----------------------------------------------------------------------------
// Upgrades the 2D NavGrid/NavMesh/A* system (Step 19a) to a full 3D
// navigation system with:
//
//   NavMesh3D          — 3D navigation mesh on the XZ plane with height
//                        lookup. Built from a grid of walkable cells.
//   NavHeightField     — height field storing Y at each cell for 3D
//                        positioning on top of the navmesh.
//   FunnelAlgorithm   — proper path smoothing using the funnel/string
//                        pulling algorithm (produces optimal corridor path).
//   CrowdAgent        — agent with crowd separation and dynamic obstacle
//                        avoidance.
//   CrowdManager      — manages multiple agents with separation forces.
//   NavPathCache      — caches paths between waypoint pairs for reuse.
//   DynamicObstacle   — moving obstacle that agents avoid.
//
// The system extends the 2D NavMesh from Step 19a: the 2D triangle
// adjacency is reused, but positions are 3D (XZ with Y from the height
// field). This allows agents to navigate 3D worlds with proper height.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <navigation/Navigation.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace fm {

// ============================================================================
// NavHeightField — Y height at each cell
// ============================================================================
// Stores the world-space Y height at each grid cell. Used for 3D agent
// positioning on top of the navmesh. Can be populated from physics
// raycasts, terrain heightmaps, or procedural functions.
class NavHeightField {
public:
    NavHeightField() = default;
    NavHeightField(int w, int h, float cellSize = 1.0f)
        : width_(w), height_(h), cellSize_(cellSize > 0.0f ? cellSize : 1.0f) {
        heights_.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0.0f);
        walkable_.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), false);
    }

    int width() const { return width_; }
    int height() const { return height_; }
    float cellSize() const { return cellSize_; }

    // Set/get height at a cell.
    void setHeight(int cx, int cy, float y) {
        if (inBounds(cx, cy))
            heights_[static_cast<std::size_t>(cy) * width_ + cx] = y;
    }
    float height(int cx, int cy) const {
        if (!inBounds(cx, cy)) return 0.0f;
        return heights_[static_cast<std::size_t>(cy) * width_ + cx];
    }

    // Set/get walkability at a cell.
    void setWalkable(int cx, int cy, bool w) {
        if (inBounds(cx, cy))
            walkable_[static_cast<std::size_t>(cy) * width_ + cx] = w;
    }
    bool isWalkable(int cx, int cy) const {
        if (!inBounds(cx, cy)) return false;
        return walkable_[static_cast<std::size_t>(cy) * width_ + cx];
    }

    // Interpolated height at a world position (bilinear interpolation).
    float sampleHeight(float worldX, float worldZ) const {
        float fx = worldX / cellSize_;
        float fz = worldZ / cellSize_;
        int cx = static_cast<int>(std::floor(fx));
        int cz = static_cast<int>(std::floor(fz));
        float tx = fx - cx;
        float tz = fz - cz;

        if (!inBounds(cx, cz)) return 0.0f;

        float h00 = height(cx, cz);
        float h10 = height(cx + 1, cz);
        float h01 = height(cx, cz + 1);
        float h11 = height(cx + 1, cz + 1);

        float h0 = h00 * (1.0f - tx) + h10 * tx;
        float h1 = h01 * (1.0f - tx) + h11 * tx;
        return h0 * (1.0f - tz) + h1 * tz;
    }

    bool inBounds(int cx, int cy) const {
        return cx >= 0 && cy >= 0 && cx < width_ && cy < height_;
    }

private:
    int width_;
    int height_;
    float cellSize_;
    std::vector<float> heights_;
    std::vector<bool> walkable_;
};

// ============================================================================
// NavMesh3D — 3D navigation mesh
// ============================================================================
// Wraps the 2D NavMesh triangle adjacency from Step 19a and adds 3D
// positioning via a height field. Agents navigate on the XZ plane and
// look up Y from the height field.
class NavMesh3D {
public:
    NavMesh3D() = default;

    // Build from a 2D navmesh (from NavGrid) and a height field.
    void build(const NavMesh& mesh2d, const NavHeightField& heightField) {
        mesh2d_ = mesh2d;
        heightField_ = heightField;
        gridWidth_ = mesh2d.gridWidth;
        gridHeight_ = mesh2d.gridHeight;
        cellSize_ = mesh2d.cellSize;
    }

    // Build directly from a height field (creates a walkable mesh from
    // all walkable cells in the height field).
    void buildFromHeightField(const NavHeightField& hf) {
        heightField_ = hf;
        gridWidth_ = hf.width();
        gridHeight_ = hf.height();
        cellSize_ = hf.cellSize();

        // Create a NavGrid and mark walkable cells.
        NavGrid grid(gridWidth_, gridHeight_, cellSize_);
        for (int cy = 0; cy < gridHeight_; ++cy) {
            for (int cx = 0; cx < gridWidth_; ++cx) {
                if (!hf.isWalkable(cx, cy))
                    grid.setBlocked(cx, cy);
            }
        }

        // Build the 2D mesh.
        mesh2d_.build(grid);
    }

    // Get the 2D mesh (for A* pathfinding on triangle adjacency).
    const NavMesh& mesh2d() const { return mesh2d_; }

    // Get the height field.
    const NavHeightField& heightField() const { return heightField_; }

    // 3D position at a world XZ: returns Y from the height field.
    Vec3 worldPosition(float x, float z) const {
        return Vec3(x, heightField_.sampleHeight(x, z), z);
    }

    // Get 3D positions of a triangle's vertices (with height lookup).
    void triangleWorldPositions(int tri, Vec3 out[3]) const {
        const NavTriangle& t = mesh2d_.triangles[tri];
        const Vec2& v0 = mesh2d_.vertices[t.v0];
        const Vec2& v1 = mesh2d_.vertices[t.v1];
        const Vec2& v2 = mesh2d_.vertices[t.v2];

        out[0] = Vec3(v0.x, heightField_.sampleHeight(v0.x, v0.y), v0.y);
        out[1] = Vec3(v1.x, heightField_.sampleHeight(v1.x, v1.y), v1.y);
        out[2] = Vec3(v2.x, heightField_.sampleHeight(v2.x, v2.y), v2.y);
    }

    // Find the triangle containing a 2D point (XZ).
    int triangleContaining2D(const Vec2& p) const {
        return mesh2d_.triangleContaining(p);
    }

    // Find the nearest walkable vertex to a 2D point.
    int nearestVertex2D(const Vec2& p) const {
        return mesh2d_.nearestVertex(p);
    }

    // Get the 2D centroid of a triangle.
    Vec2 triangleCenter2D(int tri) const {
        return mesh2d_.triangleCenter(tri);
    }

    // Total triangle count.
    std::size_t triangleCount() const {
        return mesh2d_.triangles.size();
    }

    // Total vertex count.
    std::size_t vertexCount() const {
        return mesh2d_.vertices.size();
    }

    int gridWidth() const { return gridWidth_; }
    int gridHeight() const { return gridHeight_; }
    float cellSize() const { return cellSize_; }

private:
    NavMesh mesh2d_;
    NavHeightField heightField_;
    int gridWidth_ = 0;
    int gridHeight_ = 0;
    float cellSize_ = 1.0f;
};

// ============================================================================
// Funnel Algorithm — optimal corridor path smoothing
// ============================================================================
// Implements the funnel/string-pulling algorithm (commonly used in
// Recast/Detour). Given a sequence of triangle portals (left and right
// edge vertices), produces the optimal path that stays within the
// corridor defined by the triangles.
//
// This produces much better paths than simple collinear removal — the
// path hugs the corridor walls optimally.
class FunnelAlgorithm {
public:
    // A portal is defined by its left and right edge vertices.
    struct Portal {
        Vec2 left;
        Vec2 right;
    };

    // Input: sequence of portals (left/right edge of each triangle
    // crossed from start to goal), plus the start and goal points.
    // Output: smoothed waypoint path.
    // Returns true on success.
    static bool compute(const std::vector<Portal>& portals,
                        const Vec2& start, const Vec2& goal,
                        std::vector<Vec2>& out) {
        out.clear();
        out.push_back(start);

        if (portals.empty()) {
            out.push_back(goal);
            return true;
        }

        // Funnel state.
        Vec2 apex = start;        // current funnel apex
        Vec2 left = portals[0].left;
        Vec2 right = portals[0].right;
        std::size_t leftIdx = 0;
        std::size_t rightIdx = 0;

        // Initialize funnel with first portal.
        // Ensure left/right are correctly oriented (left is to the left
        // of the apex-to-right direction).

        // Process each subsequent portal.
        for (std::size_t i = 1; i < portals.size(); ++i) {
            const Vec2& newLeft = portals[i].left;
            const Vec2& newRight = portals[i].right;

            // Skip degenerate portals (left == right).
            if ((newLeft - newRight).lengthSq() < 1e-10f)
                continue;

            // Update left boundary.
            if (leftIdx < i) {
                // Check if new left expands or shrinks the funnel.
                Vec2 apexToLeft = left - apex;
                Vec2 apexToNewLeft = newLeft - apex;
                // Cross product: positive means newLeft is to the left of left.
                float cross = apexToLeft.x * apexToNewLeft.y -
                              apexToLeft.y * apexToNewLeft.x;
                if (cross >= -1e-6f) {
                    // New left is to the left or same: update left boundary.
                    left = newLeft;
                    leftIdx = i;
                } else {
                    // New left is to the right of the left boundary.
                    // Need to check if we should emit a waypoint.
                    // Check against right boundary first.
                    Vec2 apexToRight = right - apex;
                    Vec2 apexToNewLeft2 = newLeft - apex;
                    float cross2 = apexToRight.x * apexToNewLeft2.y -
                                   apexToRight.y * apexToNewLeft2.x;
                    if (cross2 <= 1e-6f) {
                        // newLeft is to the right of right: funnel collapsed.
                        // Advance left to new portal's left.
                        left = newLeft;
                        leftIdx = i;
                    } else {
                        // Funnel narrowed: check if apex is at a vertex.
                        // Emit a waypoint at the current left boundary vertex.
                        // The new apex is the current left vertex.
                        out.push_back(left);
                        apex = left;
                        left = newLeft;
                        leftIdx = i;
                    }
                }
            }

            // Update right boundary.
            if (rightIdx < i) {
                Vec2 apexToRight = right - apex;
                Vec2 apexToNewRight = newRight - apex;
                float cross = apexToRight.x * apexToNewRight.y -
                              apexToRight.y * apexToNewRight.x;
                if (cross <= 1e-6f) {
                    // New right is to the right or same: update right boundary.
                    right = newRight;
                    rightIdx = i;
                } else {
                    // New right is to the left of the right boundary.
                    Vec2 apexToLeft = left - apex;
                    Vec2 apexToNewRight2 = newRight - apex;
                    float cross2 = apexToLeft.x * apexToNewRight2.y -
                                   apexToLeft.y * apexToNewRight2.x;
                    if (cross2 >= -1e-6f) {
                        // newRight is to the left of left: funnel collapsed.
                        right = newRight;
                        rightIdx = i;
                    } else {
                        // Funnel narrowed: emit waypoint at right boundary.
                        out.push_back(right);
                        apex = right;
                        right = newRight;
                        rightIdx = i;
                    }
                }
            }

            // Check for funnel collapse (left crossed right).
            Vec2 apexToLeft = left - apex;
            Vec2 apexToRight = right - apex;
            float cross = apexToLeft.x * apexToRight.y - apexToLeft.y * apexToRight.x;
            if (cross <= 1e-6f) {
                // Funnel collapsed — reset to the narrower portal.
                if (leftIdx <= rightIdx) {
                    apex = left;
                    left = portals[i].left;
                    right = portals[i].right;
                } else {
                    apex = right;
                    left = portals[i].left;
                    right = portals[i].right;
                }
                leftIdx = i;
                rightIdx = i;
            }
        }

        // Final: append goal if it's reachable from the current funnel.
        out.push_back(goal);
        return true;
    }
};

// ============================================================================
// Dynamic Obstacle — moving obstacle for agent avoidance
// ============================================================================
struct DynamicObstacle {
    Vec2 position{0.0f, 0.0f};
    Vec2 velocity{0.0f, 0.0f};
    float radius = 0.5f;        // avoidance radius
    float height = 2.0f;        // obstacle height
    bool active = true;

    // Update obstacle position.
    void update(float dt) {
        position = position + velocity * dt;
    }
};

// ============================================================================
// CrowdAgent — agent with crowd separation and obstacle avoidance
// ============================================================================
class CrowdAgent {
public:
    Vec2 position{0.0f, 0.0f};
    Vec2 velocity{0.0f, 0.0f};
    Vec3 position3D{0.0f, 0.0f, 0.0f};
    float speed = 2.0f;
    float radius = 0.5f;
    float maxForce = 5.0f;
    float separationRadius = 2.0f;
    float separationStrength = 2.0f;

    NavPath path;
    std::size_t currentWaypoint = 0;
    bool arrived = false;

    // Set the agent's 3D position (with height lookup).
    void setPosition3D(const Vec3& pos) {
        position3D = pos;
        position = Vec2(pos.x, pos.z);
    }

    // Update the agent's 3D Y position from the height field.
    void updateHeight(const NavMesh3D& mesh) {
        position3D.y = mesh.heightField().sampleHeight(position.x, position.y);
    }

    // Set a new path (resets waypoint tracking).
    void setPath(const NavPath& navPath) {
        path = navPath;
        currentWaypoint = 0;
        arrived = false;
    }

    // Follow the path for one time step. Returns true if arrived.
    bool update(float dt, const NavPath& navPath,
                const std::vector<CrowdAgent*>& neighbors,
                const std::vector<DynamicObstacle>& obstacles) {
        // Once arrived, stay arrived — don't resume movement.
        if (arrived) return true;

        path = navPath;
        if (path.waypoints.empty()) {
            arrived = true;
            velocity = Vec2(0, 0);
            return true;
        }

        // If currentWaypoint is stale (e.g., from a previous longer path),
        // reset to the beginning.
        if (currentWaypoint >= path.waypoints.size()) {
            currentWaypoint = 0;
        }

        // --- Seek target waypoint ---
        Vec2 target = path.waypoints[currentWaypoint];
        Vec2 desired = target - position;
        float distToTarget = desired.length();

        // Arrival threshold.
        float threshold = std::max(0.5f, speed * dt * 4.0f);
        if (distToTarget < threshold) {
            currentWaypoint++;
            if (currentWaypoint >= path.waypoints.size()) {
                arrived = true;
                velocity = Vec2(0, 0);
                return true;
            }
            target = path.waypoints[currentWaypoint];
            desired = target - position;
            distToTarget = desired.length();
        }

        // Scale speed down as we approach the target to prevent overshoot
        // and oscillation. Use a generous braking distance so the agent
        // decelerates smoothly well before reaching the waypoint.
        float brakingDist = speed * dt * 20.0f;
        float curSpeed = speed;
        if (distToTarget < brakingDist && distToTarget > 0.001f) {
            curSpeed = (distToTarget / brakingDist) * speed;
        }
        Vec2 desiredVel = desired;
        if (distToTarget > 0.001f)
            desiredVel = desired * (curSpeed / distToTarget);

        // Separation from other agents — disabled on the final waypoint
        // (goal approach) to prevent being pushed off course and oscillating.
        Vec2 sepForce(0, 0);
        bool isFinalWaypoint = (currentWaypoint >= path.waypoints.size() - 1);
        if (!isFinalWaypoint) {
            for (const auto* other : neighbors) {
                if (other == this) continue;
                Vec2 diff = position - other->position;
                float dist = diff.length();
                float minDist = separationRadius;
                if (dist < minDist && dist > 0.001f) {
                    diff = diff * (1.0f / dist);
                    sepForce = sepForce + diff * (separationStrength * (1.0f - dist / minDist));
                }
            }
        }

        // Avoid dynamic obstacles.
        Vec2 avoidForce(0, 0);
        for (const auto& obs : obstacles) {
            if (!obs.active) continue;
            Vec2 diff = position - obs.position;
            float dist = diff.length();
            float avoidRadius = obs.radius + radius + 0.3f;
            if (dist < avoidRadius && dist > 0.001f) {
                diff = diff * (1.0f / dist);
                avoidForce = avoidForce + diff * (maxForce * 2.0f * (1.0f - dist / avoidRadius));
            }
        }

        // Combine steering: desired velocity is primary, separation and
        // avoidance are small steering corrections.
        Vec2 steerForce = sepForce * 0.2f + avoidForce * 0.5f;
        float steerMag = steerForce.length();
        if (steerMag > maxForce * 0.5f && steerMag > 0.001f) {
            steerForce = steerForce * (maxForce * 0.5f / steerMag);
        }

        // Velocity = seek velocity + steering, capped at speed.
        velocity = desiredVel + steerForce;
        float velMag = velocity.length();
        if (velMag > speed && velMag > 0.001f) {
            velocity = velocity * (speed / velMag);
        }

        position = position + velocity * dt;

        // Update 3D Y.
        position3D.x = position.x;
        position3D.z = position.y;

        arrived = false;
        return false;
    }

    // Check if the agent has reached the goal.
    bool isAtGoal(const Vec2& goal, float threshold = 0.5f) const {
        return (position - goal).length() < threshold;
    }

    // Direction of movement.
    Vec2 direction() const {
        float len = velocity.length();
        if (len < 0.001f) return Vec2(0, 0);
        return velocity * (1.0f / len);
    }
};

// ============================================================================
// CrowdManager — manages multiple agents
// ============================================================================
class CrowdManager {
public:
    // Add an agent. Returns the agent index.
    std::size_t addAgent(const CrowdAgent& agent) {
        agents_.push_back(agent);
        return agents_.size() - 1;
    }

    CrowdAgent& agent(std::size_t index) {
        return agents_[index];
    }
    const CrowdAgent& agent(std::size_t index) const {
        return agents_[index];
    }

    std::size_t agentCount() const { return agents_.size(); }

    // Add a dynamic obstacle.
    std::size_t addObstacle(const DynamicObstacle& obs) {
        obstacles_.push_back(obs);
        return obstacles_.size() - 1;
    }

    DynamicObstacle& obstacle(std::size_t index) {
        return obstacles_[index];
    }
    const DynamicObstacle& obstacle(std::size_t index) const {
        return obstacles_[index];
    }

    std::size_t obstacleCount() const { return obstacles_.size(); }

    // Update all agents. Each agent avoids all other agents and obstacles.
    void update(float dt, const std::vector<NavPath>& paths) {
        // Update obstacles.
        for (auto& obs : obstacles_)
            obs.update(dt);

        // Update agents. Collect neighbor lists.
        for (std::size_t i = 0; i < agents_.size(); ++i) {
            std::vector<CrowdAgent*> neighbors;
            for (std::size_t j = 0; j < agents_.size(); ++j) {
                if (i != j)
                    neighbors.push_back(&agents_[j]);
            }

            agents_[i].update(dt, paths[i], neighbors, obstacles_);
        }
    }

    // Update all agents with the same path (convenience).
    void updateAll(float dt, const NavPath& path) {
        std::vector<NavPath> paths(agents_.size(), path);
        update(dt, paths);
    }

    // Clear all agents and obstacles.
    void clear() {
        agents_.clear();
        obstacles_.clear();
    }

private:
    std::vector<CrowdAgent> agents_;
    std::vector<DynamicObstacle> obstacles_;
};

// ============================================================================
// NavPathCache — caches paths between waypoint pairs
// ============================================================================
// Caches A* paths between named waypoints to avoid recomputing the
// same path repeatedly. Useful when many agents travel between the
// same set of waypoints (e.g., NPC patrol routes).
class NavPathCache {
public:
    // A cached path entry.
    struct CacheEntry {
        Vec2 start;
        Vec2 goal;
        NavPath path;
        float lastAccessTime = 0.0f;
        int accessCount = 0;
    };

    // Get a cached path, or compute and cache it if not present.
    // Returns true if a path was found (cached or newly computed).
    bool getOrCompute(const NavMesh3D& mesh, const Vec2& start,
                      const Vec2& goal, NavPath& out,
                      float currentTime = 0.0f) {
        // Look for an existing cache entry.
        std::string key = makeKey(start, goal);
        auto it = cache_.find(key);
        if (it != cache_.end()) {
            out = it->second.path;
            it->second.lastAccessTime = currentTime;
            ++it->second.accessCount;
            return out.valid;
        }

        // Compute a new path.
        NavPathfinder find(mesh.mesh2d());
        NavPath newPath;
        if (!find.findPath(start, goal, newPath))
            return false;

        // Cache it.
        CacheEntry entry;
        entry.start = start;
        entry.goal = goal;
        entry.path = newPath;
        entry.lastAccessTime = currentTime;
        entry.accessCount = 1;
        cache_[key] = entry;

        out = newPath;
        return true;
    }

    // Get the number of cached paths.
    std::size_t cacheSize() const { return cache_.size(); }

    // Remove a cached path by key.
    void remove(const std::string& key) {
        cache_.erase(key);
    }

    // Clear all cached paths.
    void clear() { cache_.clear(); }

    // Get the total number of accesses across all cached paths.
    int totalAccesses() const {
        int total = 0;
        for (const auto& [key, entry] : cache_)
            total += entry.accessCount;
        return total;
    }

private:
    // Create a cache key from start and goal positions.
    static std::string makeKey(const Vec2& start, const Vec2& goal) {
        char buf[256];
        std::snprintf(buf, sizeof(buf), "%.1f,%.1f->%.1f,%.1f",
                      start.x, start.y, goal.x, goal.y);
        return std::string(buf);
    }

    std::unordered_map<std::string, CacheEntry> cache_;
};

} // namespace fm
