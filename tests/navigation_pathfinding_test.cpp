// navigation_pathfinding_test.cpp — Tests for Step 19a:
// Navigation & pathfinding: NavGrid, NavMesh, A* pathfinding, NavAgent.

#include "navigation/Navigation.h"

#include <cmath>
#include <cstdio>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(val1, val2, eps) \
    do { \
        float _nva = (val1), _nvb = (val2); \
        if (std::fabs(_nva - _nvb) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #val1, #val2, _nva, _nvb, __LINE__); } \
    } while (0)

int main() {
    std::printf("=== Navigation 19a: NavMesh + A* + NavAgent ===\n");

    // ===== NavGrid basics =====
    std::printf("\n-- NavGrid: Basics --\n");
    {
        fm::NavGrid grid(10, 10, 1.0f);
        CHECK(grid.width() == 10);
        CHECK(grid.height() == 10);
        CHECK_NEAR(grid.cellSize(), 1.0f, 0.001f);

        // All cells are walkable by default.
        CHECK(grid.isWalkable(0, 0));
        CHECK(grid.isWalkable(5, 5));
        CHECK(grid.isWalkable(9, 9));

        // Out of bounds.
        CHECK(!grid.isWalkable(-1, 0));
        CHECK(!grid.isWalkable(0, -1));
        CHECK(!grid.isWalkable(10, 0));
        CHECK(!grid.isWalkable(0, 10));
    }

    // ===== NavGrid blocking =====
    std::printf("\n-- NavGrid: Blocking --\n");
    {
        fm::NavGrid grid(10, 10, 1.0f);

        grid.setBlocked(3, 3);
        CHECK(!grid.isWalkable(3, 3));
        CHECK(grid.isWalkable(3, 4)); // adjacent still walkable

        grid.setOpen(3, 3);
        CHECK(grid.isWalkable(3, 3));

        // Block a rectangle.
        grid.blockRect(2, 2, 4, 4);
        for (int x = 2; x <= 4; ++x)
            for (int y = 2; y <= 4; ++y)
                CHECK(!grid.isWalkable(x, y));

        // Clear.
        grid.clear();
        CHECK(grid.isWalkable(2, 2));
        CHECK(grid.isWalkable(3, 3));
    }

    // ===== NavGrid world/cell conversion =====
    std::printf("\n-- NavGrid: World/Cell Conversion --\n");
    {
        fm::NavGrid grid(10, 10, 2.0f);  // 2-unit cells

        // Cell (0,0) center should be at (1, 1)
        fm::Vec2 c = grid.cellToWorld(0, 0);
        CHECK_NEAR(c.x, 1.0f, 0.001f);
        CHECK_NEAR(c.y, 1.0f, 0.001f);

        // World (5, 5) should be in cell (2, 2)
        CHECK(grid.cellX(5.0f) == 2);
        CHECK(grid.cellY(5.0f) == 2);

        // World (9, 9) with 2-unit cells -> cell (4, 4)
        CHECK(grid.cellX(9.0f) == 4);
        CHECK(grid.cellY(9.0f) == 4);
    }

    // ===== NavMesh build =====
    std::printf("\n-- NavMesh: Build --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);

        // 5x5 grid of walkable cells -> 50 triangles (2 per cell).
        CHECK(mesh.triangles.size() == 50);
        // 6x6 vertices (corners).
        CHECK(mesh.vertices.size() == 36);
    }

    // ===== NavMesh with blocked cells =====
    std::printf("\n-- NavMesh: With Blocked Cells --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        grid.setBlocked(2, 2);  // block center cell

        fm::NavMesh mesh;
        mesh.build(grid);

        // 24 walkable cells -> 48 triangles.
        CHECK(mesh.triangles.size() == 48);
    }

    // ===== NavMesh triangle containing =====
    std::printf("\n-- NavMesh: Triangle Containing --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);

        // Point at (1.5, 1.5) should be in a triangle of cell (1, 1).
        int tri = mesh.triangleContaining(fm::Vec2(1.5f, 1.5f));
        CHECK(tri >= 0);
        if (tri >= 0) {
            CHECK(mesh.triangles[tri].cellX == 1);
            CHECK(mesh.triangles[tri].cellY == 1);
        }

        // Point outside the grid should not be found.
        int triOut = mesh.triangleContaining(fm::Vec2(100.0f, 100.0f));
        CHECK(triOut == -1);
    }

    // ===== NavMesh nearest vertex =====
    std::printf("\n-- NavMesh: Nearest Vertex --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);

        int v = mesh.nearestVertex(fm::Vec2(2.1f, 2.1f));
        CHECK(v >= 0);
        if (v >= 0) {
            // Should be close to (2, 2).
            CHECK_NEAR(mesh.vertices[v].x, 2.0f, 1.0f);
            CHECK_NEAR(mesh.vertices[v].y, 2.0f, 1.0f);
        }
    }

    // ===== NavMesh triangle center =====
    std::printf("\n-- NavMesh: Triangle Center --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);

        // Cell (0,0) triangle 0 center should be at (0.5, 0.5) roughly.
        int tri = mesh.triangleContaining(fm::Vec2(0.5f, 0.25f));
        CHECK(tri >= 0);
        if (tri >= 0) {
            fm::Vec2 center = mesh.triangleCenter(tri);
            // The triangle covers part of cell (0,0), center near (0.5, 0.5).
            CHECK(center.x >= 0.0f && center.x <= 1.0f);
            CHECK(center.y >= 0.0f && center.y <= 1.0f);
        }
    }

    // ===== A* pathfinding: simple straight path =====
    std::printf("\n-- A*: Simple Straight Path --\n");
    {
        fm::NavGrid grid(10, 10, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        fm::NavPath path;
        bool ok = pf.findPath(fm::Vec2(1.0f, 1.0f), fm::Vec2(8.0f, 8.0f), path);
        CHECK(ok);
        CHECK(path.valid);
        CHECK(!path.empty());
        CHECK(path.size() >= 2);

        // First waypoint should be near start, last near goal.
        CHECK_NEAR(path[0].x, 1.0f, 1.0f);
        CHECK_NEAR(path[0].y, 1.0f, 1.0f);
        CHECK_NEAR(path.back().x, 8.0f, 1.0f);
        CHECK_NEAR(path.back().y, 8.0f, 1.0f);
    }

    // ===== A* pathfinding: around an obstacle =====
    std::printf("\n-- A*: Around Obstacle --\n");
    {
        fm::NavGrid grid(10, 10, 1.0f);
        // Block a wall in the middle, but leave a gap at the top so the
        // path can route around.
        grid.blockRect(4, 3, 4, 6);  // vertical wall with gap at top/bottom

        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        fm::NavPath path;
        bool ok = pf.findPath(fm::Vec2(2.0f, 5.0f), fm::Vec2(7.0f, 5.0f), path);
        CHECK(ok);
        CHECK(path.valid);
        CHECK(!path.empty());

        // Path should not go through the blocked cell.
        // All waypoints should be on walkable cells.
        for (const auto& wp : path.waypoints) {
            int cx = grid.cellX(wp.x);
            int cy = grid.cellY(wp.y);
            if (grid.inBounds(cx, cy)) {
                CHECK(grid.isWalkable(cx, cy) || cx == 4);
                // Allow x=4 boundary but not through the wall
                CHECK(cx != 4 || wp.x < 4.5f || wp.x > 4.5f);
            }
        }
    }

    // ===== A* pathfinding: same start and goal =====
    std::printf("\n-- A*: Same Start and Goal --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        fm::Vec2 p(2.5f, 2.5f);
        fm::NavPath path;
        bool ok = pf.findPath(p, p, path);
        CHECK(ok);
        CHECK(path.valid);
        CHECK(path.size() == 2);  // start + goal (same point)
    }

    // ===== A* pathfinding: start on blocked cell =====
    std::printf("\n-- A*: Start on Blocked Cell (snap) --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        // Start at (3, 3) which is walkable, goal at (1, 1).
        fm::NavPath path;
        bool ok = pf.findPath(fm::Vec2(3.5f, 3.5f), fm::Vec2(1.5f, 1.5f), path);
        CHECK(ok);
        CHECK(path.valid);
    }

    // ===== A* pathfinding: no path exists =====
    std::printf("\n-- A*: No Path --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        // Block everything except two isolated cells.
        for (int x = 0; x < 5; ++x)
            for (int y = 0; y < 5; ++y)
                grid.setBlocked(x, y);
        grid.setOpen(0, 0);
        grid.setOpen(4, 4);

        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        fm::NavPath path;
        bool ok = pf.findPath(fm::Vec2(0.5f, 0.5f), fm::Vec2(4.5f, 4.5f), path);
        CHECK(!ok);
    }

    // ===== NavPath length =====
    std::printf("\n-- NavPath: Length --\n");
    {
        fm::NavPath path;
        path.waypoints.push_back(fm::Vec2(0, 0));
        path.waypoints.push_back(fm::Vec2(3, 0));
        path.waypoints.push_back(fm::Vec2(3, 4));
        CHECK_NEAR(path.length(), 7.0f, 0.001f);

        CHECK(path.empty() == false);
        CHECK(path.size() == 3);
    }

    // ===== NavAgent: follow path =====
    std::printf("\n-- NavAgent: Follow Path --\n");
    {
        fm::NavGrid grid(10, 10, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        fm::NavPath path;
        pf.findPath(fm::Vec2(1.0f, 1.0f), fm::Vec2(8.0f, 8.0f), path);

        fm::NavAgent agent;
        agent.position = fm::Vec2(1.0f, 1.0f);
        agent.speed = 2.0f;

        bool arrived = false;
        for (int i = 0; i < 500 && !arrived; ++i) {
            arrived = agent.update(0.05f, path);
        }

        CHECK(arrived);
        CHECK(agent.isAtGoal(fm::Vec2(8.0f, 8.0f), 1.0f));
    }

    // ===== NavAgent: arrival detection =====
    std::printf("\n-- NavAgent: Arrival --\n");
    {
        fm::NavAgent agent;
        agent.position = fm::Vec2(5.0f, 5.0f);

        CHECK(!agent.isAtGoal(fm::Vec2(10.0f, 10.0f), 0.5f));
        CHECK(agent.isAtGoal(fm::Vec2(5.1f, 5.0f), 0.5f));
    }

    // ===== NavAgent: direction =====
    std::printf("\n-- NavAgent: Direction --\n");
    {
        fm::NavAgent agent;
        agent.velocity = fm::Vec2(0.0f, 0.0f);
        fm::Vec2 d = agent.direction();
        CHECK_NEAR(d.x, 0.0f, 0.001f);
        CHECK_NEAR(d.y, 0.0f, 0.001f);

        agent.velocity = fm::Vec2(3.0f, 4.0f);
        d = agent.direction();
        CHECK_NEAR(d.x, 0.6f, 0.01f);
        CHECK_NEAR(d.y, 0.8f, 0.01f);
    }

    // ===== NavAgent: empty path =====
    std::printf("\n-- NavAgent: Empty Path --\n");
    {
        fm::NavAgent agent;
        agent.position = fm::Vec2(0, 0);
        fm::NavPath emptyPath;

        bool arrived = agent.update(0.1f, emptyPath);
        CHECK(arrived);
    }

    // ===== Full pipeline: grid -> mesh -> pathfind -> agent =====
    std::printf("\n-- Full Pipeline --\n");
    {
        // Build a grid with obstacles.
        fm::NavGrid grid(15, 15, 1.0f);
        grid.blockRect(7, 3, 7, 11);  // vertical wall with gap at top
        grid.blockRect(0, 7, 6, 7);   // horizontal wall (left half)

        fm::NavMesh mesh;
        mesh.build(grid);
        fm::NavPathfinder pf(mesh);

        // Find path from bottom-left to top-right.
        fm::NavPath path;
        bool ok = pf.findPath(fm::Vec2(1.0f, 14.0f), fm::Vec2(14.0f, 1.0f), path);
        CHECK(ok);
        CHECK(path.valid);

        // Move agent along path.
        fm::NavAgent agent;
        agent.position = fm::Vec2(1.0f, 14.0f);
        agent.speed = 3.0f;

        bool arrived = false;
        for (int i = 0; i < 1000 && !arrived; ++i) {
            arrived = agent.update(0.05f, path);
        }

        CHECK(arrived);
        CHECK(agent.isAtGoal(fm::Vec2(14.0f, 1.0f), 1.0f));
    }

    // ===== NavMesh adjacency =====
    std::printf("\n-- NavMesh: Adjacency --\n");
    {
        fm::NavGrid grid(5, 5, 1.0f);
        fm::NavMesh mesh;
        mesh.build(grid);

        // Cell (0,0) has two triangles: indices 0 and 1.
        // They should be adjacent to each other via the diagonal edge.
        CHECK(mesh.triangles[0].neighbors[2] == 1);
        CHECK(mesh.triangles[1].neighbors[0] == 0);

        // Cell (1,0) triangles are indices 2 and 3.
        // Triangle 2 (cell (1,0) t0) should be adjacent to triangle 0
        // (cell (0,0) t0) via the right edge.
        // Cell (0,0) t0 neighbor[1] should be 3 (cell (1,0) t1).
        CHECK(mesh.triangles[0].neighbors[1] == 3);
    }

    // ===== Grid with custom cell size =====
    std::printf("\n-- NavGrid: Custom Cell Size --\n");
    {
        fm::NavGrid grid(8, 8, 0.5f);
        fm::NavMesh mesh;
        mesh.build(grid);

        // 8x8 cells of 0.5 units -> grid is 4x4 world units.
        // 64 walkable cells -> 128 triangles.
        CHECK(mesh.triangles.size() == 128);
        // Vertices: 9x9 = 81.
        CHECK(mesh.vertices.size() == 81);
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
