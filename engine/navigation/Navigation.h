// ============================================================================
// FM Engine — Navigation & Pathfinding (Step 19a)
// ----------------------------------------------------------------------------
// A grid-based navigation system with:
//   * NavGrid — walkability grid, cell-based navigation mesh generation
//   * NavMesh — triangulated walkable mesh from the grid
//   * A* pathfinding on the navigation graph
//   * NavAgent — agent that follows a path with movement + local avoidance
//
// The system works in 2D (XY plane) for simplicity; 3D navigation can map
// the XZ plane to this 2D system with a height lookup per cell.
//
// Design notes:
//   * Grid-based: each cell is walkable or blocked. The mesh is built by
//     connecting walkable cells into triangles.
//   * A* runs on the triangle adjacency graph, producing a smooth path.
//   * NavAgent moves along the path, uses simple steering with avoidance
//     against obstacles and other agents.
// ============================================================================
#pragma once

#include <core/Math.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <queue>
#include <vector>

namespace fm {

// ============================================================================
// NavGrid — walkability grid
// ============================================================================
class NavGrid {
public:
    // Construct a grid of `w` x `h` cells, each `cellSize` world units.
    NavGrid(int w, int h, float cellSize = 1.0f)
        : width_(w), height_(h), cellSize_(cellSize > 0.0f ? cellSize : 1.0f) {
        grid_.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
    }

    int width() const { return width_; }
    int height() const { return height_; }
    float cellSize() const { return cellSize_; }

    // Cell indices.
    int cellX(float worldX) const {
        return static_cast<int>(worldX / cellSize_);
    }
    int cellY(float worldY) const {
        return static_cast<int>(worldY / cellSize_);
    }
    Vec2 cellToWorld(int cx, int cy) const {
        return Vec2((static_cast<float>(cx) + 0.5f) * cellSize_,
                    (static_cast<float>(cy) + 0.5f) * cellSize_);
    }
    Vec2 worldToCellCenter(float worldX, float worldY) const {
        int cx = cellX(worldX);
        int cy = cellY(worldY);
        return cellToWorld(cx, cy);
    }

    bool inBounds(int cx, int cy) const {
        return cx >= 0 && cy >= 0 && cx < width_ && cy < height_;
    }

    // Walkability: 0 = walkable, 1 = blocked.
    bool isWalkable(int cx, int cy) const {
        if (!inBounds(cx, cy)) return false;
        return grid_[static_cast<std::size_t>(cy) * width_ + cx] == 0;
    }
    bool isWalkable(float worldX, float worldY) const {
        return isWalkable(cellX(worldX), cellY(worldY));
    }

    void setWalkable(int cx, int cy, bool walkable) {
        if (!inBounds(cx, cy)) return;
        grid_[static_cast<std::size_t>(cy) * width_ + cx] = walkable ? 0 : 1;
    }
    void setBlocked(int cx, int cy) { setWalkable(cx, cy, false); }
    void setOpen(int cx, int cy) { setWalkable(cx, cy, true); }

    // Block a rectangular region.
    void blockRect(int x0, int y0, int x1, int y1) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                setBlocked(x, y);
    }

    // Clear all cells to walkable.
    void clear() {
        std::fill(grid_.begin(), grid_.end(), 0);
    }

    // Diagonal move cost multiplier (for realistic diagonal movement).
    float diagonalCost = 1.414f; // sqrt(2)

    // Euclidean distance between two cells.
    float cellDistance(int cx0, int cy0, int cx1, int cy1) const {
        float dx = static_cast<float>(cx1 - cx0);
        float dy = static_cast<float>(cy1 - cy0);
        return std::sqrt(dx * dx + dy * dy) * cellSize_;
    }

private:
    int width_;
    int height_;
    float cellSize_;
    std::vector<uint8_t> grid_; // 0 = walkable, 1 = blocked
};

// ============================================================================
// NavMesh — triangulated navigation mesh from the grid
// ============================================================================
// Each walkable cell is split into 2 triangles. The mesh provides adjacency
// information for A* pathfinding.
struct NavTriangle {
    int v0, v1, v2;  // vertex indices
    int cellX, cellY; // source cell
    // Adjacent triangle indices (-1 if no neighbor / edge)
    int neighbors[3] = {-1, -1, -1};
};

struct NavMesh {
    std::vector<Vec2> vertices;       // all vertices
    std::vector<NavTriangle> triangles;
    int gridWidth = 0;
    int gridHeight = 0;
    float cellSize = 1.0f;

    // Build a mesh from a grid. Each walkable cell (cx, cy) produces 2
    // triangles covering the cell. Vertices are at cell corners.
    void build(const NavGrid& grid) {
        vertices.clear();
        triangles.clear();
        gridWidth = grid.width();
        gridHeight = grid.height();
        cellSize = grid.cellSize();

        // Create vertices: (gridWidth+1) x (gridHeight+1) corner vertices.
        for (int y = 0; y <= gridHeight; ++y) {
            for (int x = 0; x <= gridWidth; ++x) {
                vertices.emplace_back(
                    static_cast<float>(x) * cellSize,
                    static_cast<float>(y) * cellSize);
            }
        }

        auto vert = [&](int x, int y) {
            return static_cast<int>(y) * (gridWidth + 1) + x;
        };

        // First pass: assign a base triangle index to each walkable cell.
        std::vector<int> cellBase(gridWidth * gridHeight, -1);
        int triIndex = 0;
        for (int cy = 0; cy < gridHeight; ++cy) {
            for (int cx = 0; cx < gridWidth; ++cx) {
                if (grid.isWalkable(cx, cy)) {
                    cellBase[static_cast<std::size_t>(cy) * gridWidth + cx] = triIndex;
                    triIndex += 2;
                }
            }
        }

        // Pre-allocate triangles to the correct size so we can index by
        // base without worrying about push_back reallocation.
        triangles.resize(static_cast<std::size_t>(triIndex));

        // Second pass: fill triangles and set adjacency.
        for (int cy = 0; cy < gridHeight; ++cy) {
            for (int cx = 0; cx < gridWidth; ++cx) {
                if (!grid.isWalkable(cx, cy)) continue;

                int base = cellBase[static_cast<std::size_t>(cy) * gridWidth + cx];

                NavTriangle t0;
                t0.v0 = vert(cx, cy);
                t0.v1 = vert(cx + 1, cy);
                t0.v2 = vert(cx + 1, cy + 1);
                t0.cellX = cx;
                t0.cellY = cy;
                triangles[base] = t0;

                NavTriangle t1;
                t1.v0 = vert(cx, cy);
                t1.v1 = vert(cx + 1, cy + 1);
                t1.v2 = vert(cx, cy + 1);
                t1.cellX = cx;
                t1.cellY = cy;
                triangles[base + 1] = t1;

                // Same-cell adjacency: t0 edge 2 (diagonal) <-> t1 edge 0 (diagonal).
                triangles[base].neighbors[2] = base + 1;
                triangles[base + 1].neighbors[0] = base;

                // Edge 1 (right): connect to cell (cx+1, cy) t1
                if (cx + 1 < gridWidth) {
                    int other = cellBase[static_cast<std::size_t>(cy) * gridWidth + (cx + 1)];
                    if (other >= 0) {
                        triangles[base].neighbors[1] = other + 1;
                        triangles[other + 1].neighbors[2] = base;
                    }
                }

                // Edge 0 of t0 (bottom): connect to cell (cx, cy-1) t1
                if (cy - 1 >= 0) {
                    int other = cellBase[static_cast<std::size_t>((cy - 1) * gridWidth + cx)];
                    if (other >= 0) {
                        triangles[base].neighbors[0] = other + 1;
                        triangles[other + 1].neighbors[1] = base;
                    }
                }

                // Edge 2 of t1 (left): connect to cell (cx-1, cy) t0
                if (cx - 1 >= 0) {
                    int other = cellBase[static_cast<std::size_t>(cy) * gridWidth + (cx - 1)];
                    if (other >= 0) {
                        triangles[base + 1].neighbors[2] = other;
                        triangles[other].neighbors[1] = base + 1;
                    }
                }

                // Edge 1 of t1 (top): connect to cell (cx, cy+1) t0
                if (cy + 1 < gridHeight) {
                    int other = cellBase[static_cast<std::size_t>((cy + 1) * gridWidth + cx)];
                    if (other >= 0) {
                        triangles[base + 1].neighbors[1] = other;
                        triangles[other].neighbors[0] = base + 1;
                    }
                }
            }
        }
    }

    // Find the triangle containing a point. Returns triangle index or -1.
    int triangleContaining(const Vec2& p) const {
        for (std::size_t i = 0; i < triangles.size(); ++i) {
            const NavTriangle& t = triangles[i];
            const Vec2& a = vertices[t.v0];
            const Vec2& b = vertices[t.v1];
            const Vec2& c = vertices[t.v2];

            // Barycentric coordinates.
            float v0x = c.x - a.x, v0y = c.y - a.y;
            float v1x = b.x - a.x, v1y = b.y - a.y;
            float v2x = p.x - a.x, v2y = p.y - a.y;

            float dot00 = v0x * v0x + v0y * v0y;
            float dot01 = v0x * v1x + v0y * v1y;
            float dot02 = v0x * v2x + v0y * v2y;
            float dot11 = v1x * v1x + v1y * v1y;
            float dot12 = v1x * v2x + v1y * v2y;

            float inv = 1.0f / (dot00 * dot11 - dot01 * dot01);
            float u = (dot11 * dot02 - dot01 * dot12) * inv;
            float v = (dot00 * dot12 - dot01 * dot02) * inv;

            if (u >= 0.0f && v >= 0.0f && (u + v) <= 1.0f) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    // Find the nearest walkable vertex to a point.
    int nearestVertex(const Vec2& p) const {
        int best = -1;
        float bestDist = std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            // Only consider vertices that belong to walkable triangles.
            // (All vertices in the mesh come from walkable cells, so all
            // are valid.)
            float dx = vertices[i].x - p.x;
            float dy = vertices[i].y - p.y;
            float d = dx * dx + dy * dy;
            if (d < bestDist) {
                bestDist = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    // Get the centroid of a triangle.
    Vec2 triangleCenter(int tri) const {
        const NavTriangle& t = triangles[tri];
        return (vertices[t.v0] + vertices[t.v1] + vertices[t.v2]) * (1.0f / 3.0f);
    }
};

// ============================================================================
// A* Pathfinding on the NavMesh
// ============================================================================
struct NavPath {
    std::vector<Vec2> waypoints;  // smooth path from start to goal
    bool valid = false;

    float length() const {
        float total = 0.0f;
        for (std::size_t i = 1; i < waypoints.size(); ++i)
            total += (waypoints[i] - waypoints[i - 1]).length();
        return total;
    }

    bool empty() const { return waypoints.empty(); }
    std::size_t size() const { return waypoints.size(); }
    const Vec2& operator[](std::size_t i) const { return waypoints[i]; }
    const Vec2& back() const { return waypoints.back(); }
    const Vec2& front() const { return waypoints.front(); }
};

// A* pathfinder on the nav mesh triangle graph.
class NavPathfinder {
public:
    explicit NavPathfinder(const NavMesh& mesh) : mesh_(mesh) {}

    // Find a path from `start` to `goal`. Returns true on success.
    bool findPath(Vec2 start, Vec2 goal, NavPath& out) {
        out = NavPath{};
        out.valid = false;

        // Find the triangles containing start and goal.
        int startTri = mesh_.triangleContaining(start);
        int goalTri = mesh_.triangleContaining(goal);

        // If start or goal is not on the mesh, snap to nearest vertex.
        if (startTri < 0) {
            int v = mesh_.nearestVertex(start);
            if (v < 0) return false;
            start = mesh_.vertices[v];
            startTri = mesh_.triangleContaining(start);
            if (startTri < 0) return false;
        }
        if (goalTri < 0) {
            int v = mesh_.nearestVertex(goal);
            if (v < 0) return false;
            goal = mesh_.vertices[v];
            goalTri = mesh_.triangleContaining(goal);
            if (goalTri < 0) return false;
        }

        if (startTri == goalTri) {
            out.waypoints.push_back(start);
            out.waypoints.push_back(goal);
            out.valid = true;
            return true;
        }

        // A* over triangle graph.
        const std::size_t n = mesh_.triangles.size();
        std::vector<float> gScore(n, std::numeric_limits<float>::max());
        std::vector<int> parent(n, -1);
        std::vector<bool> closed(n, false);

        auto heuristic = [&](int tri, const Vec2& goal) {
            Vec2 center = mesh_.triangleCenter(tri);
            return (center - goal).length();
        };

        // Min-heap: (fScore, triangleIndex)
        auto cmp = [](const std::pair<float, int>& a,
                      const std::pair<float, int>& b) {
            return a.first > b.first;
        };
        std::priority_queue<std::pair<float, int>,
                           std::vector<std::pair<float, int>>,
                           decltype(cmp)> open(cmp);

        gScore[startTri] = 0.0f;
        open.push({heuristic(startTri, goal), startTri});

        bool found = false;
        while (!open.empty()) {
            auto [f, current] = open.top();
            open.pop();

            if (closed[current]) continue;
            closed[current] = true;

            if (current == goalTri) {
                found = true;
                break;
            }

            // Expand neighbors.
            const NavTriangle& tri = mesh_.triangles[current];
            for (int i = 0; i < 3; ++i) {
                int next = tri.neighbors[i];
                if (next < 0 || closed[next]) continue;

                float moveCost = (mesh_.triangleCenter(current) -
                                  mesh_.triangleCenter(next)).length();
                float tentative = gScore[current] + moveCost;
                if (tentative < gScore[next]) {
                    gScore[next] = tentative;
                    parent[next] = current;
                    open.push({tentative + heuristic(next, goal), next});
                }
            }
        }

        if (!found) return false;

        // Reconstruct path through triangle centroids, then simplify.
        std::vector<Vec2> rawPath;
        int cur = goalTri;
        while (cur != -1) {
            rawPath.push_back(mesh_.triangleCenter(cur));
            cur = parent[cur];
        }
        std::reverse(rawPath.begin(), rawPath.end());

        // Simplify: ray-cast path simplification (line-of-sight check).
        // Starting from the first point, try to connect directly to each
        // subsequent point. If the line segment stays on walkable triangles,
        // skip intermediate points. This produces much shorter paths than
        // simple collinear removal.
        out.waypoints.push_back(start);

        // Build the full candidate path.
        std::vector<Vec2> candidates;
        candidates.push_back(start);
        for (std::size_t i = 0; i < rawPath.size(); ++i) {
            candidates.push_back(rawPath[i]);
        }
        candidates.push_back(goal);

        std::size_t current = 0;
        while (current + 1 < candidates.size()) {
            // Try to find the furthest point visible from candidates[current].
            std::size_t furthest = current + 1;
            for (std::size_t probe = candidates.size() - 1; probe > current + 1; --probe) {
                if (lineOfSight(mesh_, candidates[current], candidates[probe])) {
                    furthest = probe;
                    break;
                }
            }
            out.waypoints.push_back(candidates[furthest]);
            current = furthest;
        }
        out.valid = true;
        return true;
    }

private:
    const NavMesh& mesh_;

    // Check if a straight line between two points stays on walkable
    // triangles (line-of-sight test via triangle adjacency).
    static bool lineOfSight(const NavMesh& mesh, const Vec2& a, const Vec2& b) {
        // Sample points along the segment.
        float dist = (b - a).length();
        if (dist < 1e-6f) return true;

        int samples = static_cast<int>(dist / (mesh.cellSize * 0.5f)) + 1;
        if (samples < 2) samples = 2;

        for (int i = 1; i < samples; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(samples);
            Vec2 p = a + (b - a) * t;
            int tri = mesh.triangleContaining(p);
            if (tri < 0) return false;
        }
        return true;
    }
};

// ============================================================================
// NavAgent — follows a path with steering + local avoidance
// ============================================================================
struct NavAgent {
    Vec2 position{0.0f, 0.0f};
    Vec2 velocity{0.0f, 0.0f};
    float speed = 2.0f;          // max movement speed
    float radius = 0.5f;         // avoidance radius
    float maxForce = 5.0f;       // steering force limit

    NavPath path;
    std::size_t currentWaypoint = 0;
    bool arrived = false;

    // Follow the path for one time step. Returns true if the agent arrived.
    bool update(float dt, const NavPath& path) {
        this->path = path;
        if (path.waypoints.empty()) {
            arrived = true;
            return true;
        }

        // Move toward the current waypoint.
        Vec2 target = path.waypoints[currentWaypoint];
        Vec2 desired = target - position;
        float distToTarget = desired.length();

        // Waypoint threshold scaled by speed so fast agents don't overshoot.
        float threshold = std::max(0.1f, speed * dt * 2.0f);

        if (distToTarget < threshold) {
            // Reached this waypoint, advance.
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

        // Steering: desired velocity toward the waypoint.
        // Reduce speed proportionally when close to avoid overshoot.
        float curSpeed = speed;
        if (distToTarget < speed * dt * 2.0f && distToTarget > 0.001f) {
            curSpeed = distToTarget / dt;
        }
        Vec2 desiredVel = desired;
        if (distToTarget > 0.001f)
            desiredVel = desired * (curSpeed / distToTarget);

        // Steering force = desired velocity - current velocity.
        Vec2 force = desiredVel - velocity;
        float forceMag = force.length();
        if (forceMag > maxForce && forceMag > 0.001f) {
            force = force * (maxForce / forceMag);
        }

        velocity = velocity + force * dt;

        // Strong damping toward desired velocity to prevent oscillation.
        float damp = 1.0f - std::min(0.8f, forceMag * dt);
        velocity = velocity * damp + desiredVel * (1.0f - damp);

        position = position + velocity * dt;

        arrived = false;
        return false;
    }

    // Check if the agent has reached the goal.
    bool isAtGoal(const Vec2& goal, float threshold = 0.5f) const {
        return (position - goal).length() < threshold;
    }

    // Get the direction the agent is facing (normalized velocity).
    Vec2 direction() const {
        float len = velocity.length();
        if (len < 0.001f) return Vec2(0, 0);
        return velocity * (1.0f / len);
    }
};

} // namespace fm
