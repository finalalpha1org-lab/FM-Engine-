// ============================================================================
// FM Engine — Procedural World & Level Generation Tests (Option W)
// ============================================================================
#include "gameplay/ProceduralWorld.h"

#include <cstdio>
#include <cmath>
#include <vector>

using namespace fm;

static int passCount = 0;
static int failCount = 0;

#define CHECK(cond) do { \
    if (cond) { ++passCount; } \
    else { ++failCount; printf("FAIL: %s (line %d)\n", #cond, __LINE__); } \
} while(0)

// --- SeededRNG ---

void testRNG() {
    SeededRNG rng1(42);
    SeededRNG rng2(42);

    // Same seed → same sequence
    for (int i = 0; i < 100; ++i) {
        CHECK(rng1.next() == rng2.next());
    }

    // Different seeds → different sequences
    SeededRNG rng3(99);
    CHECK(rng1.next() != rng3.next());

    // nextFloat in [0, 1)
    SeededRNG rng4(1);
    for (int i = 0; i < 100; ++i) {
        float f = rng4.nextFloat();
        CHECK(f >= 0.0f && f < 1.0f);
    }

    // nextInt in range
    SeededRNG rng5(7);
    for (int i = 0; i < 100; ++i) {
        int v = rng5.nextInt(5, 10);
        CHECK(v >= 5 && v <= 10);
    }

    // nextInt with min == max
    CHECK(rng5.nextInt(3, 3) == 3);

    // pick from vector
    std::vector<int> vec = {10, 20, 30};
    int picked = rng5.pick(vec);
    CHECK(picked == 10 || picked == 20 || picked == 30);

    // shuffle is deterministic
    std::vector<int> a = {1, 2, 3, 4, 5};
    std::vector<int> b = {1, 2, 3, 4, 5};
    SeededRNG s1(100), s2(100);
    s1.shuffle(a);
    s2.shuffle(b);
    CHECK(a == b);

    // shuffle changes order (usually)
    std::vector<int> c = {1, 2, 3, 4, 5, 6, 7, 8};
    SeededRNG s3(200);
    s3.shuffle(c);
    // At least check it's the same elements
    std::vector<int> sorted_c = c;
    std::sort(sorted_c.begin(), sorted_c.end());
    CHECK(sorted_c == std::vector<int>({1,2,3,4,5,6,7,8}));
}

// --- TileGrid ---

void testTileGrid() {
    TileGrid grid(10, 20);
    CHECK(grid.width == 10);
    CHECK(grid.height == 20);
    CHECK(grid.isValid());

    // All None by default
    CHECK(grid.get(0, 0) == TileType::None);
    CHECK(grid.count(TileType::None) == 200);

    // Set and get
    grid.set(5, 5, TileType::Floor);
    CHECK(grid.get(5, 5) == TileType::Floor);
    CHECK(grid.count(TileType::Floor) == 1);

    // Out of bounds
    CHECK(grid.get(-1, 0) == TileType::None);
    CHECK(grid.get(100, 0) == TileType::None);
    CHECK(grid.get(0, -1) == TileType::None);
    CHECK(grid.get(0, 100) == TileType::None);

    // Out of bounds set is ignored
    grid.set(-1, 0, TileType::Wall);
    CHECK(grid.get(-1, 0) == TileType::None);

    // isFloor
    grid.set(3, 3, TileType::Wall);
    CHECK(grid.isFloor(3, 3) == false);
    CHECK(grid.isFloor(5, 5) == true);

    grid.set(4, 4, TileType::Corridor);
    CHECK(grid.isFloor(4, 4) == true);

    grid.set(6, 6, TileType::Start);
    CHECK(grid.isFloor(6, 6) == true);

    grid.set(7, 7, TileType::Exit);
    CHECK(grid.isFloor(7, 7) == true);

    grid.set(8, 8, TileType::Door);
    CHECK(grid.isFloor(8, 8) == true);

    // isWall
    grid.set(1, 1, TileType::Wall);
    CHECK(grid.isWall(1, 1) == true);
    CHECK(grid.isWall(5, 5) == false);

    // findAll
    grid.set(0, 0, TileType::Water);
    grid.set(9, 9, TileType::Water);
    auto waters = grid.findAll(TileType::Water);
    CHECK(waters.size() == 2);

    // Empty grid
    TileGrid empty;
    CHECK(empty.isValid() == false);
}

// --- BSP Dungeon Generator ---

void testBSP() {
    BSPGenerator gen;
    TileGrid grid = gen.generate(40, 30, 12345);

    CHECK(grid.isValid());
    CHECK(grid.width == 40);
    CHECK(grid.height == 30);

    // Should have walls and floors
    CHECK(grid.count(TileType::Wall) > 0);
    CHECK(grid.count(TileType::Floor) > 0);

    // Should have start and exit
    CHECK(grid.count(TileType::Start) == 1);
    CHECK(grid.count(TileType::Exit) == 1);

    // Should have corridors
    CHECK(grid.count(TileType::Corridor) > 0);

    // Determinism: same seed → same grid
    BSPGenerator gen2;
    TileGrid grid2 = gen2.generate(40, 30, 12345);
    CHECK(grid.tiles == grid2.tiles);

    // Different seed → different grid (usually)
    BSPGenerator gen3;
    TileGrid grid3 = gen3.generate(40, 30, 99999);
    CHECK(grid.tiles != grid3.tiles);

    // Check connectivity
    auto start = WorldGenerator::findStart(grid);
    CHECK(WorldGenerator::isConnected(grid, start.first, start.second));

    // Stats
    auto stats = WorldGenerator::computeStats(grid);
    CHECK(stats.width == 40);
    CHECK(stats.height == 30);
    CHECK(stats.floorCount > 0);
    CHECK(stats.wallCount > 0);
    CHECK(stats.hasStart == true);
    CHECK(stats.hasExit == true);
    CHECK(stats.connected == true);

    // Generate multiple dungeons
    for (int seed = 0; seed < 10; ++seed) {
        BSPGenerator g;
        TileGrid dg = g.generate(30, 30, seed);
        CHECK(dg.isValid());
        CHECK(dg.count(TileType::Floor) > 0);
        auto st = WorldGenerator::findStart(dg);
        CHECK(WorldGenerator::isConnected(dg, st.first, st.second));
    }

    // Small dungeon
    BSPGenerator smallGen;
    TileGrid small = smallGen.generate(10, 10, 42);
    CHECK(small.isValid());
    // Small grids may not produce rooms
    // Just check no crash
}

// --- WFC Generator ---

void testWFC() {
    WFCGenerator gen;

    // Define a simple tileset: 2 tile types with matching edges
    // Grass: all edges = A
    gen.addTile(TileType::Grass, EdgeSocket::A, EdgeSocket::A,
                EdgeSocket::A, EdgeSocket::A, 1.0f);
    // Path: N=A, S=A, E=B, W=B
    gen.addTile(TileType::Floor, EdgeSocket::A, EdgeSocket::B,
                EdgeSocket::A, EdgeSocket::B, 0.5f);

    gen.config.width = 15;
    gen.config.height = 15;

    TileGrid grid = gen.generate(42);
    CHECK(grid.isValid());
    CHECK(grid.width == 15);
    CHECK(grid.height == 15);

    // Should have tiles (not all None)
    int nonNone = 0;
    for (int y = 0; y < grid.height; ++y)
        for (int x = 0; x < grid.width; ++x)
            if (grid.get(x, y) != TileType::None)
                ++nonNone;
    CHECK(nonNone == 15 * 15);

    // Determinism
    WFCGenerator gen2;
    gen2.addTile(TileType::Grass, EdgeSocket::A, EdgeSocket::A,
                 EdgeSocket::A, EdgeSocket::A, 1.0f);
    gen2.addTile(TileType::Floor, EdgeSocket::A, EdgeSocket::B,
                 EdgeSocket::A, EdgeSocket::B, 0.5f);
    gen2.config.width = 15;
    gen2.config.height = 15;
    TileGrid grid2 = gen2.generate(42);
    CHECK(grid.tiles == grid2.tiles);

    // Verify adjacency rules: no two Grass tiles should be adjacent
    // to Floor tiles with mismatched edges
    // Actually with this tileset, Grass can connect to Grass (A-A),
    // and Floor connects to Grass on N/S (A-A) but not E/W (B vs A)
    // So check: Floor's east neighbor should not be Grass (B != A)
    for (int y = 0; y < grid.height; ++y) {
        for (int x = 0; x < grid.width; ++x) {
            if (grid.get(x, y) == TileType::Floor) {
                // East neighbor should not be Grass
                if (x + 1 < grid.width) {
                    CHECK(grid.get(x + 1, y) != TileType::Grass);
                }
            }
        }
    }

    // Empty tileset → empty grid
    WFCGenerator emptyGen;
    TileGrid empty = emptyGen.generate(42);
    CHECK(empty.isValid() == false);

    // Tileset with single tile
    WFCGenerator singleGen;
    singleGen.addTile(TileType::Rock, EdgeSocket::A, EdgeSocket::A,
                      EdgeSocket::A, EdgeSocket::A, 1.0f);
    singleGen.config.width = 10;
    singleGen.config.height = 10;
    TileGrid singleGrid = singleGen.generate(42);
    CHECK(singleGrid.isValid());
    CHECK(singleGrid.count(TileType::Rock) == 100);

    // Larger WFC
    WFCGenerator bigGen;
    bigGen.addTile(TileType::Grass, EdgeSocket::A, EdgeSocket::A,
                   EdgeSocket::A, EdgeSocket::A, 1.0f);
    bigGen.addTile(TileType::Floor, EdgeSocket::A, EdgeSocket::B,
                   EdgeSocket::A, EdgeSocket::B, 0.5f);
    bigGen.config.width = 30;
    bigGen.config.height = 30;
    TileGrid bigGrid = bigGen.generate(77);
    CHECK(bigGrid.isValid());
}

// --- WorldGenerator ---

void testWorldGenerator() {
    WorldGenerator gen;
    gen.seed = 12345;

    // Dungeon
    TileGrid dungeon = gen.generateDungeon(50, 40);
    CHECK(dungeon.isValid());
    CHECK(dungeon.count(TileType::Start) == 1);
    CHECK(dungeon.count(TileType::Exit) == 1);

    auto start = WorldGenerator::findStart(dungeon);
    auto exit = WorldGenerator::findExit(dungeon);
    CHECK(start.first >= 0);
    CHECK(exit.first >= 0);

    // Connectivity
    CHECK(WorldGenerator::isConnected(dungeon, start.first, start.second));

    // Stats
    auto stats = WorldGenerator::computeStats(dungeon);
    CHECK(stats.hasStart == true);
    CHECK(stats.hasExit == true);
    CHECK(stats.connected == true);
    CHECK(stats.floorCount > 0);

    // Biome world
    TileGrid biome = gen.generateBiomeWorld(30, 30);
    CHECK(biome.isValid());
    CHECK(biome.width == 30);
    CHECK(biome.height == 30);

    // Biome world should have water, grass, sand, or rock
    int biomeTiles = biome.count(TileType::Water) + biome.count(TileType::Grass) +
                     biome.count(TileType::Sand) + biome.count(TileType::Rock);
    CHECK(biomeTiles == 900);

    // Biome determinism
    WorldGenerator gen2;
    gen2.seed = 12345;
    TileGrid biome2 = gen2.generateBiomeWorld(30, 30);
    CHECK(biome.tiles == biome2.tiles);

    // Biome variation with different seeds
    WorldGenerator gen3;
    gen3.seed = 99999;
    TileGrid biome3 = gen3.generateBiomeWorld(30, 30);
    CHECK(biome3.tiles != biome.tiles);

    // Reachable computation
    TileGrid testGrid(5, 5);
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 5; ++x)
            testGrid.set(x, y, TileType::Floor);
    testGrid.set(0, 0, TileType::Start);
    testGrid.set(2, 2, TileType::Wall);

    auto reachable = WorldGenerator::computeReachable(testGrid, 0, 0);
    // 24 of 25 tiles should be reachable (one is wall)
    int reachCount = 0;
    for (bool r : reachable)
        if (r) ++reachCount;
    CHECK(reachCount == 24);

    // isConnected with wall barrier: horizontal wall across the grid
    // Row 2 is all walls, disconnecting row 0-1 from row 3-4
    for (int x = 0; x < 5; ++x)
        testGrid.set(x, 2, TileType::Wall);
    CHECK(WorldGenerator::isConnected(testGrid, 0, 0) == false);
}

// --- Edge Cases ---

void testEdgeCases() {
    // Empty BSP
    BSPGenerator emptyBSP;
    TileGrid grid = emptyBSP.generate(5, 5, 42);
    CHECK(grid.isValid());

    // Very small grid
    BSPGenerator tinyBSP;
    TileGrid tiny = tinyBSP.generate(4, 4, 42);
    CHECK(tiny.isValid());

    // WFC with contradiction-prone tileset
    WFCGenerator contraGen;
    // Tile A only connects to A on north, but Tile B only connects to B on north
    contraGen.addTile(TileType::Wall, EdgeSocket::A, EdgeSocket::A,
                      EdgeSocket::A, EdgeSocket::A, 1.0f);
    contraGen.addTile(TileType::Floor, EdgeSocket::B, EdgeSocket::B,
                      EdgeSocket::B, EdgeSocket::B, 1.0f);
    contraGen.config.width = 5;
    contraGen.config.height = 5;
    contraGen.config.allowContradiction = false;
    TileGrid contra = contraGen.generate(42);
    // May or may not generate depending on the seed
    // Just check it doesn't crash
    CHECK(true);

    // WFC with allowContradiction
    WFCGenerator contraGen2;
    contraGen2.addTile(TileType::Wall, EdgeSocket::A, EdgeSocket::A,
                       EdgeSocket::A, EdgeSocket::A, 1.0f);
    contraGen2.addTile(TileType::Floor, EdgeSocket::B, EdgeSocket::B,
                       EdgeSocket::B, EdgeSocket::B, 1.0f);
    contraGen2.config.width = 5;
    contraGen2.config.height = 5;
    contraGen2.config.allowContradiction = true;
    TileGrid contra2 = contraGen2.generate(42);
    CHECK(true);

    // Stats on empty grid
    TileGrid empty;
    auto stats = WorldGenerator::computeStats(empty);
    CHECK(stats.width == 0);
    CHECK(stats.floorCount == 0);
    CHECK(stats.connected == false);

    // findStart/findExit on grid without them
    TileGrid noStart(5, 5);
    auto [sx, sy] = WorldGenerator::findStart(noStart);
    CHECK(sx == 0 && sy == 0);
    auto [ex, ey] = WorldGenerator::findExit(noStart);
    CHECK(ex == 0 && ey == 0);

    // computeReachable with invalid start
    TileGrid grid2(5, 5);
    auto unreachable = WorldGenerator::computeReachable(grid2, 0, 0);
    bool anyReachable = false;
    for (bool r : unreachable)
        if (r) anyReachable = true;
    CHECK(anyReachable == false);

    // BSP with custom config
    BSPGenerator customBSP;
    customBSP.config.minLeafSize = 4;
    customBSP.config.maxLeafSize = 8;
    customBSP.config.minRoomSize = 2;
    customBSP.config.maxRoomSize = 4;
    TileGrid custom = customBSP.generate(20, 20, 42);
    CHECK(custom.isValid());
    CHECK(custom.count(TileType::Floor) > 0);
}

int main() {
    printf("=== Option W: Procedural World & Level Generation ===\n");

    testRNG();
    testTileGrid();
    testBSP();
    testWFC();
    testWorldGenerator();
    testEdgeCases();

    printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount > 0 ? 1 : 0;
}
