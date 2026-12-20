// ============================================================================
// FM Engine — Step 28k: 3D NavMesh & Advanced Pathfinding
// Test: navmesh3d_test.cpp
// ----------------------------------------------------------------------------
// Tests NavHeightField, NavMesh3D, FunnelAlgorithm, CrowdAgent,
// CrowdManager, DynamicObstacle, and NavPathCache.
//
// License: MIT / FM Engine.
// ============================================================================
#include <navigation/NavMesh3D.h>

#include <cstdio>
#include <cmath>
#include <string>
#include <vector>

using fm::Vec2;
using fm::Vec3;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; \
        std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

#define CHECK_NEAR(a, b, eps) do { \
    float _a = (a), _b = (b); \
    if (std::fabs(_a - _b) < (eps)) { ++g_passed; } \
    else { ++g_failed; \
        std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
            #a, #b, _a, _b, __LINE__); } \
} while(0)

// Build a simple flat height field with a wall obstacle.
static fm::NavHeightField makeFlatField(int w, int h, float cellSize) {
    fm::NavHeightField hf(w, h, cellSize);
    for (int cy = 0; cy < h; ++cy) {
        for (int cx = 0; cx < w; ++cx) {
            hf.setHeight(cx, cy, 0.0f);
            hf.setWalkable(cx, cy, true);
        }
    }
    // Add a vertical wall at cx=5, cy=0..h-1
    for (int cy = 0; cy < h; ++cy) {
        hf.setWalkable(5, cy, false);
    }
    return hf;
}

// Build a height field with varying terrain.
static fm::NavHeightField makeTerrainField(int w, int h, float cellSize) {
    fm::NavHeightField hf(w, h, cellSize);
    for (int cy = 0; cy < h; ++cy) {
        for (int cx = 0; cx < w; ++cx) {
            // Simple sinusoidal terrain.
            float y = std::sin(cx * 0.5f) * 2.0f + std::cos(cy * 0.3f) * 1.5f;
            hf.setHeight(cx, cy, y);
            hf.setWalkable(cx, cy, true);
        }
    }
    return hf;
}

int main() {
    std::printf("=== Step 28k: 3D NavMesh & Advanced Pathfinding ===\n");

    // ===== NavHeightField =====
    std::printf("\n-- NavHeightField --\n");
    {
        fm::NavHeightField hf(10, 10, 1.0f);
        CHECK(hf.width() == 10);
        CHECK(hf.height() == 10);
        CHECK_NEAR(hf.cellSize(), 1.0f, 0.001);

        // All heights default to 0
        CHECK_NEAR(hf.height(0, 0), 0.0f, 0.001);

        // Set and get height
        hf.setHeight(3, 4, 5.0f);
        CHECK_NEAR(hf.height(3, 4), 5.0f, 0.001);

        // Walkability
        // walkable_ defaults to false
        CHECK(!hf.isWalkable(0, 0));

        hf.setWalkable(0, 0, true);
        CHECK(hf.isWalkable(0, 0));

        hf.setWalkable(0, 0, false);
        CHECK(!hf.isWalkable(0, 0));

        // Out of bounds
        CHECK(!hf.isWalkable(-1, 0));
        CHECK(!hf.isWalkable(10, 0));
        CHECK_NEAR(hf.height(-1, 0), 0.0f, 0.001);

        // Bilinear interpolation
        hf.setHeight(0, 0, 0.0f);
        hf.setHeight(1, 0, 2.0f);
        hf.setHeight(0, 1, 4.0f);
        hf.setHeight(1, 1, 6.0f);
        // At (0.5, 0.5): bilinear interp = average of 4 corners = 3.0
        CHECK_NEAR(hf.sampleHeight(0.5f, 0.5f), 3.0f, 0.01);
        // At (0, 0): 0
        CHECK_NEAR(hf.sampleHeight(0.0f, 0.0f), 0.0f, 0.001);
        // At (1, 1): 6
        CHECK_NEAR(hf.sampleHeight(1.0f, 1.0f), 6.0f, 0.001);
    }

    // ===== NavMesh3D: build from height field =====
    std::printf("\n-- NavMesh3D: Build --\n");
    {
        // Build a 10x10 grid, all walkable, flat terrain.
        fm::NavHeightField hf(10, 10, 1.0f);
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 0; cx < 10; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        CHECK(mesh.gridWidth() == 10);
        CHECK(mesh.gridHeight() == 10);
        CHECK_NEAR(mesh.cellSize(), 1.0f, 0.001);

        // 10x10 grid → 100 walkable cells → 200 triangles
        CHECK(mesh.triangleCount() == 200);

        // Vertices: (10+1) x (10+1) = 121
        CHECK(mesh.vertexCount() == 121);

        // World position lookup
        Vec3 wp = mesh.worldPosition(5.5f, 5.5f);
        CHECK_NEAR(wp.x, 5.5f, 0.001);
        CHECK_NEAR(wp.z, 5.5f, 0.001);
        CHECK_NEAR(wp.y, 0.0f, 0.001);
    }

    // ===== NavMesh3D: with obstacle =====
    std::printf("\n-- NavMesh3D: With Obstacle --\n");
    {
        fm::NavHeightField hf(10, 10, 1.0f);
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 0; cx < 10; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }
        // Block a wall
        for (int cy = 0; cy < 10; ++cy)
            hf.setWalkable(5, cy, false);

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        // 9 walkable cells per row × 10 rows = 90 cells → 180 triangles
        CHECK(mesh.triangleCount() == 180);
    }

    // ===== NavMesh3D: world position with terrain =====
    std::printf("\n-- NavMesh3D: Terrain Height --\n");
    {
        fm::NavHeightField hf(5, 5, 1.0f);
        for (int cy = 0; cy < 5; ++cy)
            for (int cx = 0; cx < 5; ++cx) {
                hf.setHeight(cx, cy, static_cast<float>(cx + cy));
                hf.setWalkable(cx, cy, true);
            }

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        // At (2.5, 2.5): bilinear interp of (2,2)=4, (3,2)=5, (2,3)=5, (3,3)=6 = 5.0
        Vec3 wp = mesh.worldPosition(2.5f, 2.5f);
        CHECK_NEAR(wp.y, 5.0f, 0.01);
    }

    // ===== NavMesh3D: triangle world positions =====
    std::printf("\n-- NavMesh3D: Triangle World Positions --\n");
    {
        fm::NavHeightField hf(5, 5, 1.0f);
        for (int cy = 0; cy < 5; ++cy)
            for (int cx = 0; cx < 5; ++cx) {
                hf.setHeight(cx, cy, static_cast<float>(cx));
                hf.setWalkable(cx, cy, true);
            }

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        CHECK(mesh.triangleCount() > 0);
        Vec3 verts[3];
        mesh.triangleWorldPositions(0, verts);
        // All vertices should have valid height
        for (int i = 0; i < 3; ++i) {
            CHECK(std::isfinite(verts[i].x));
            CHECK(std::isfinite(verts[i].y));
            CHECK(std::isfinite(verts[i].z));
        }
    }

    // ===== Funnel Algorithm =====
    std::printf("\n-- Funnel Algorithm --\n");
    {
        // Simple straight corridor: portals aligned.
        std::vector<fm::FunnelAlgorithm::Portal> portals = {
            {Vec2(0, -1), Vec2(0, 1)},   // portal 0
            {Vec2(1, -1), Vec2(1, 1)},   // portal 1
            {Vec2(2, -1), Vec2(2, 1)},   // portal 2
        };
        Vec2 start(0, 0);
        Vec2 goal(2, 0);

        std::vector<Vec2> out;
        bool ok = fm::FunnelAlgorithm::compute(portals, start, goal, out);
        CHECK(ok);
        CHECK(!out.empty());
        CHECK_NEAR(out.front().x, 0.0f, 0.001);
        CHECK_NEAR(out.back().x, 2.0f, 0.001);
        CHECK_NEAR(out.front().y, 0.0f, 0.001);
        CHECK_NEAR(out.back().y, 0.0f, 0.001);

        // The straight path should have only start and goal (no intermediate).
        CHECK(out.size() == 2);
    }

    // ===== Funnel Algorithm: turning corridor =====
    std::printf("\n-- Funnel Algorithm: Turning Corridor --\n");
    {
        // Corridor that turns: goes right then up.
        std::vector<fm::FunnelAlgorithm::Portal> portals = {
            {Vec2(0, 0), Vec2(0, 2)},    // portal 0: vertical opening
            {Vec2(1, 0), Vec2(1, 2)},    // portal 1: vertical opening
            {Vec2(1, 2), Vec2(3, 2)},    // portal 2: horizontal opening (turn)
            {Vec2(3, 2), Vec2(3, 4)},    // portal 3: vertical opening
        };
        Vec2 start(0, 1);
        Vec2 goal(3, 3);

        std::vector<Vec2> out;
        bool ok = fm::FunnelAlgorithm::compute(portals, start, goal, out);
        CHECK(ok);
        CHECK(!out.empty());
        CHECK_NEAR(out.front().x, 0.0f, 0.001);
        CHECK_NEAR(out.back().x, 3.0f, 0.001);
        CHECK_NEAR(out.back().y, 3.0f, 0.001);
        // The path should be valid (start and goal present)
        CHECK(out.size() >= 2);
    }

    // ===== Funnel Algorithm: no portals =====
    std::printf("\n-- Funnel Algorithm: No Portals --\n");
    {
        std::vector<fm::FunnelAlgorithm::Portal> portals;
        Vec2 start(0, 0);
        Vec2 goal(1, 1);

        std::vector<Vec2> out;
        bool ok = fm::FunnelAlgorithm::compute(portals, start, goal, out);
        CHECK(ok);
        CHECK(out.size() == 2);
        CHECK_NEAR(out[0].x, 0.0f, 0.001);
        CHECK_NEAR(out[1].x, 1.0f, 0.001);
    }

    // ===== Pathfinding with funnel on NavMesh3D =====
    std::printf("\n-- Pathfinding + Funnel on NavMesh3D --\n");
    {
        // Build a 20x20 grid with a wall.
        fm::NavHeightField hf(20, 20, 1.0f);
        for (int cy = 0; cy < 20; ++cy)
            for (int cx = 0; cx < 20; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }
        // Add a wall at x=10, y=0..14 (agents must go around)
        for (int cy = 0; cy < 15; ++cy)
            hf.setWalkable(10, cy, false);

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        // Find a path from (2, 2) to (18, 18).
        fm::NavPathfinder find(mesh.mesh2d());
        fm::NavPath path;
        bool found = find.findPath(Vec2(2, 2), Vec2(18, 18), path);
        CHECK(found);
        CHECK(path.valid);
        CHECK(!path.empty());
        CHECK(path.size() >= 2);

        // Start should be near (2, 2)
        CHECK_NEAR(path.front().x, 2.0f, 1.0f);
        CHECK_NEAR(path.front().y, 2.0f, 1.0f);

        // Goal should be near (18, 18)
        CHECK_NEAR(path.back().x, 18.0f, 1.0f);
        CHECK_NEAR(path.back().y, 18.0f, 1.0f);

        // Path should be valid (length > 0)
        CHECK(path.length() > 0.0f);
    }

    // ===== Pathfinding: no path (walled off) =====
    std::printf("\n-- Pathfinding: No Path --\n");
    {
        fm::NavHeightField hf(10, 10, 1.0f);
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 0; cx < 10; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }
        // Wall off the right half
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 5; cx < 10; ++cx)
                hf.setWalkable(cx, cy, false);

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        fm::NavPathfinder find(mesh.mesh2d());
        fm::NavPath path;
        bool found = find.findPath(Vec2(1, 1), Vec2(8, 8), path);
        CHECK(!found);
        CHECK(!path.valid);
    }

    // ===== CrowdAgent: basic movement =====
    std::printf("\n-- CrowdAgent: Basic Movement --\n");
    {
        fm::CrowdAgent agent;
        agent.position = Vec2(0, 0);
        agent.velocity = Vec2(0, 0);
        agent.speed = 5.0f;
        agent.radius = 0.5f;

        fm::NavPath path;
        path.waypoints = {Vec2(10, 0), Vec2(10, 10)};
        path.valid = true;

        bool arrived = false;
        for (int i = 0; i < 500 && !arrived; ++i) {
            arrived = agent.update(0.016f, path, {}, {});
        }

        CHECK(arrived);
        CHECK(agent.isAtGoal(Vec2(10, 10), 1.0f));
        CHECK_NEAR(agent.position.x, 10.0f, 1.0f);
        CHECK_NEAR(agent.position.y, 10.0f, 1.0f);
    }

    // ===== CrowdAgent: separation =====
    std::printf("\n-- CrowdAgent: Separation --\n");
    {
        fm::CrowdAgent a1;
        fm::CrowdAgent a2;
        a1.position = Vec2(0, 0);
        a1.velocity = Vec2(0, 0);
        a1.speed = 2.0f;
        a1.radius = 0.5f;

        a2.position = Vec2(0.3f, 0);
        a2.velocity = Vec2(0, 0);
        a2.speed = 2.0f;
        a2.radius = 0.5f;

        fm::NavPath path;
        path.waypoints = {Vec2(5, 0)};
        path.valid = true;

        // After one step, a1 should have moved toward the goal.
        std::vector<fm::CrowdAgent*> neighbors = {&a2};
        a1.update(0.016f, path, neighbors, {});

        // a1 should have moved in +x (toward goal).
        CHECK(a1.position.x > 0.0f);
    }

    // ===== CrowdAgent: obstacle avoidance =====
    std::printf("\n-- CrowdAgent: Obstacle Avoidance --\n");
    {
        fm::CrowdAgent agent;
        agent.position = Vec2(0, 0);
        agent.velocity = Vec2(0, 0);
        agent.speed = 3.0f;
        agent.radius = 0.5f;

        fm::NavPath path;
        path.waypoints = {Vec2(10, 0)};
        path.valid = true;

        // Place an obstacle directly in the path (close enough to affect).
        std::vector<fm::DynamicObstacle> obstacles = {
            fm::DynamicObstacle{Vec2(2, 0), Vec2(0, 0), 0.5f, 2.0f, true}
        };

        agent.update(0.016f, path, {}, obstacles);

        // Agent should still move (avoidance shouldn't block movement entirely).
        CHECK(agent.position.x > 0.0f);
    }

    // ===== CrowdManager =====
    std::printf("\n-- CrowdManager --\n");
    {
        fm::CrowdManager crowd;

        CHECK(crowd.agentCount() == 0);
        CHECK(crowd.obstacleCount() == 0);

        // Add agents
        fm::CrowdAgent a1;
        a1.position = Vec2(0, 0);
        a1.speed = 2.0f;
        fm::CrowdAgent a2;
        a2.position = Vec2(2, 0);
        a2.speed = 2.0f;

        std::size_t idx1 = crowd.addAgent(a1);
        std::size_t idx2 = crowd.addAgent(a2);
        CHECK(idx1 == 0);
        CHECK(idx2 == 1);
        CHECK(crowd.agentCount() == 2);

        // Access agents
        CHECK_NEAR(crowd.agent(0).position.x, 0.0f, 0.001);
        CHECK_NEAR(crowd.agent(1).position.x, 2.0f, 0.001);

        // Add obstacle further along the path
        fm::DynamicObstacle obs;
        obs.position = Vec2(5, 0);
        obs.radius = 0.8f;
        crowd.addObstacle(obs);
        CHECK(crowd.obstacleCount() == 1);

        // Build a path and update
        fm::NavPath path;
        path.waypoints = {Vec2(10, 0)};
        path.valid = true;

        std::vector<fm::NavPath> paths = {path, path};
        for (int step = 0; step < 10; ++step)
            crowd.update(0.016f, paths);

        // Agents should have moved
        CHECK(crowd.agent(0).position.x > 0.0f);
        CHECK(crowd.agent(1).position.x > 2.0f);

        // Clear
        crowd.clear();
        CHECK(crowd.agentCount() == 0);
        CHECK(crowd.obstacleCount() == 0);
    }

    // ===== CrowdManager: updateAll =====
    std::printf("\n-- CrowdManager: Update All --\n");
    {
        fm::CrowdManager crowd;

        fm::CrowdAgent a1;
        a1.position = Vec2(0, 0);
        a1.speed = 2.0f;
        crowd.addAgent(a1);

        fm::CrowdAgent a2;
        a2.position = Vec2(1, 0);
        a2.speed = 2.0f;
        crowd.addAgent(a2);

        fm::NavPath path;
        path.waypoints = {Vec2(5, 5)};
        path.valid = true;

        crowd.updateAll(0.016f, path);

        CHECK(crowd.agent(0).position.x > 0.0f);
        CHECK(crowd.agent(0).position.y > 0.0f);
        CHECK(crowd.agent(1).position.x > 1.0f);
        CHECK(crowd.agent(1).position.y > 0.0f);
    }

    // ===== DynamicObstacle: movement =====
    std::printf("\n-- DynamicObstacle: Movement --\n");
    {
        fm::DynamicObstacle obs;
        obs.position = Vec2(0, 0);
        obs.velocity = Vec2(1, 1);
        obs.radius = 1.0f;
        obs.active = true;

        obs.update(1.0f);
        CHECK_NEAR(obs.position.x, 1.0f, 0.001);
        CHECK_NEAR(obs.position.y, 1.0f, 0.001);

        obs.update(0.5f);
        CHECK_NEAR(obs.position.x, 1.5f, 0.001);
        CHECK_NEAR(obs.position.y, 1.5f, 0.001);
    }

    // ===== NavPathCache =====
    std::printf("\n-- NavPathCache --\n");
    {
        // Build a simple mesh.
        fm::NavHeightField hf(20, 20, 1.0f);
        for (int cy = 0; cy < 20; ++cy)
            for (int cx = 0; cx < 20; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }
        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        fm::NavPathCache cache;
        CHECK(cache.cacheSize() == 0);

        // First call: computes and caches.
        fm::NavPath path1;
        bool ok = cache.getOrCompute(mesh, Vec2(0, 0), Vec2(19, 19), path1, 0.0f);
        CHECK(ok);
        CHECK(cache.cacheSize() == 1);

        // Second call: retrieves from cache.
        fm::NavPath path2;
        ok = cache.getOrCompute(mesh, Vec2(0, 0), Vec2(19, 19), path2, 1.0f);
        CHECK(ok);
        CHECK(cache.cacheSize() == 1);  // still 1 (cached, not duplicated)
        CHECK(path1.size() == path2.size());

        // Different path: new cache entry.
        fm::NavPath path3;
        ok = cache.getOrCompute(mesh, Vec2(0, 0), Vec2(10, 10), path3, 2.0f);
        CHECK(ok);
        CHECK(cache.cacheSize() == 2);

        // Total accesses
        CHECK(cache.totalAccesses() == 3);

        // Remove a cached path.
        cache.remove("0.0,0.0->19.0,19.0");
        CHECK(cache.cacheSize() == 1);

        // Clear all
        cache.clear();
        CHECK(cache.cacheSize() == 0);
    }

    // ===== NavPathCache: no path =====
    std::printf("\n-- NavPathCache: No Path --\n");
    {
        fm::NavHeightField hf(10, 10, 1.0f);
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 0; cx < 10; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }
        // Wall off right half
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 5; cx < 10; ++cx)
                hf.setWalkable(cx, cy, false);

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        fm::NavPathCache cache;
        fm::NavPath path;
        bool ok = cache.getOrCompute(mesh, Vec2(1, 1), Vec2(8, 8), path);
        CHECK(!ok);
        CHECK(cache.cacheSize() == 0);
    }

    // ===== Integration: multi-agent pathfinding =====
    std::printf("\n-- Integration: Multi-Agent Pathfinding --\n");
    {
        // Build a grid with obstacles.
        fm::NavHeightField hf(30, 30, 1.0f);
        for (int cy = 0; cy < 30; ++cy)
            for (int cx = 0; cx < 30; ++cx) {
                hf.setHeight(cx, cy, 0.0f);
                hf.setWalkable(cx, cy, true);
            }
        // Add some obstacles
        for (int cy = 10; cy < 20; ++cy)
            hf.setWalkable(15, cy, false);
        for (int cx = 10; cx < 20; ++cx)
            hf.setWalkable(cx, 15, false);

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        // Create crowd with 5 agents.
        fm::CrowdManager crowd;
        std::vector<fm::NavPath> paths;

        fm::NavPathCache cache;
        std::vector<Vec2> goals = {
            Vec2(28, 5), Vec2(5, 28), Vec2(28, 28),
            Vec2(5, 5), Vec2(15, 28)
        };

        for (int i = 0; i < 5; ++i) {
            fm::CrowdAgent agent;
            agent.position = Vec2(2.0f + i * 4.0f, 2.0f);
            agent.speed = 6.0f;
            agent.radius = 0.5f;
            crowd.addAgent(agent);

            fm::NavPath path;
            bool found = cache.getOrCompute(mesh, agent.position, goals[i], path, 0.0f);
            CHECK(found);
            paths.push_back(path);
        }

        CHECK(crowd.agentCount() == 5);
        CHECK(cache.cacheSize() == 5);

        // Update for 500 steps — agents should arrive at their goals.
        bool allArrived = false;
        for (int step = 0; step < 2000; ++step) {
            crowd.update(0.016f, paths);

            allArrived = true;
            for (std::size_t i = 0; i < 5; ++i) {
                if (!crowd.agent(i).arrived) {
                    allArrived = false;
                    break;
                }
            }
            if (allArrived) break;
        }

        // At least some agents should have arrived.
        int arrivedCount = 0;
        for (std::size_t i = 0; i < 5; ++i) {
            if (crowd.agent(i).arrived) ++arrivedCount;
        }
        CHECK(arrivedCount >= 3);
    }

    // ===== Integration: agent 3D position =====
    std::printf("\n-- Integration: Agent 3D Position --\n");
    {
        fm::NavHeightField hf(10, 10, 1.0f);
        for (int cy = 0; cy < 10; ++cy)
            for (int cx = 0; cx < 10; ++cx) {
                hf.setHeight(cx, cy, static_cast<float>(cx));
                hf.setWalkable(cx, cy, true);
            }

        fm::NavMesh3D mesh;
        mesh.buildFromHeightField(hf);

        fm::CrowdAgent agent;
        agent.setPosition3D(Vec3(5.0f, 0.0f, 5.0f));
        agent.updateHeight(mesh);

        CHECK_NEAR(agent.position3D.x, 5.0f, 0.001);
        CHECK_NEAR(agent.position3D.z, 5.0f, 0.001);
        // Height at x=5, z=5 should be 5.0 (cx=5)
        CHECK_NEAR(agent.position3D.y, 5.0f, 0.5f);
    }

    // ===== Results =====
    std::printf("\n--- Results: %d passed, %d failed ---\n",
                g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
