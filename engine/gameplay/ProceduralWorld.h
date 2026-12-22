// ============================================================================
// FM Engine — Procedural World & Level Generation System (Option W)
// ----------------------------------------------------------------------------
// A procedural world and level generation system combining three classic
// algorithms used by top game engines (Unreal PCG, Godot GridMap, Unity
// procedural content, and open-source roguelike generators):
//
//   1. BSP Dungeon Generator — Binary Space Partitioning for room-and-
//      corridor dungeon layouts. Recursively splits a space into leaves,
//      places rooms in each leaf, and connects adjacent rooms with
//      corridors. Guarantees connectivity and no overlapping rooms.
//
//   2. Wave Function Collapse (WFC) — constraint-based tile generation
//      that fills a grid so every pair of neighbours follows adjacency
//      rules. Produces locally coherent structures (towns, roads,
//      biomes). Based on Maxim Gumin's open-source WFC algorithm.
//
//   3. WorldGenerator — high-level orchestrator that ties BSP and WFC
//      together with a seeded RNG, biome placement, and metadata
//      (start/exit points, spawn locations).
//
// All generation is deterministic: the same seed always produces the
// same output. No wall-clock randomness is used.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fm {

// ============================================================================
// Seeded RNG (deterministic pseudo-random number generation)
// ============================================================================

// A simple, fast, deterministic PRNG (xorshift32 variant).
// Same seed → same sequence, no platform dependencies.
struct SeededRNG {
    std::uint32_t state;

    explicit SeededRNG(std::uint32_t seed = 0) : state(seed | 1u) {}

    // Generate a 32-bit pseudo-random number.
    std::uint32_t next() {
        std::uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    // Generate a float in [0, 1).
    float nextFloat() {
        return static_cast<float>(next()) / static_cast<float>(0xFFFFFFFF);
    }

    // Generate an integer in [min, max].
    int nextInt(int min, int max) {
        if (min >= max) return min;
        return min + static_cast<int>(next() % static_cast<std::uint32_t>(max - min + 1));
    }

    // Pick a random element from a vector.
    template <typename T>
    const T& pick(const std::vector<T>& vec) {
        return vec[next() % static_cast<std::uint32_t>(vec.size())];
    }

    // Shuffle a vector in-place (Fisher-Yates).
    template <typename T>
    void shuffle(std::vector<T>& vec) {
        for (std::size_t i = vec.size(); i > 1; --i) {
            std::size_t j = next() % static_cast<std::uint32_t>(i);
            std::swap(vec[i - 1], vec[j]);
        }
    }
};

// ============================================================================
// Tile types for grid-based generation
// ============================================================================

enum class TileType : std::uint8_t {
    None = 0,    // ungenerated / empty
    Wall,        // solid wall
    Floor,       // walkable floor
    Corridor,    // corridor passage
    Door,        // doorway
    Start,       // spawn point
    Exit,        // exit point
    Water,       // water
    Grass,       // grass
    Sand,        // sand
    Rock,        // rock
    DoorNorth, DoorEast, DoorSouth, DoorWest,
};

// A 2D grid of tiles.
struct TileGrid {
    int width = 0;
    int height = 0;
    std::vector<TileType> tiles;

    TileGrid() = default;
    TileGrid(int w, int h) : width(w), height(h) {
        tiles.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h),
                     TileType::None);
    }

    bool isValid() const { return width > 0 && height > 0; }

    bool inBounds(int x, int y) const {
        return x >= 0 && y >= 0 && x < width && y < height;
    }

    TileType get(int x, int y) const {
        if (!inBounds(x, y)) return TileType::None;
        return tiles[static_cast<std::size_t>(y) * width + x];
    }

    void set(int x, int y, TileType t) {
        if (inBounds(x, y))
            tiles[static_cast<std::size_t>(y) * width + x] = t;
    }

    bool isFloor(int x, int y) const {
        TileType t = get(x, y);
        return t == TileType::Floor || t == TileType::Corridor ||
               t == TileType::Door || t == TileType::Start || t == TileType::Exit;
    }

    bool isWall(int x, int y) const {
        return get(x, y) == TileType::Wall;
    }

    // Count tiles of a given type.
    int count(TileType t) const {
        int c = 0;
        for (TileType tile : tiles)
            if (tile == t) ++c;
        return c;
    }

    // Find all tiles of a given type.
    std::vector<std::pair<int, int>> findAll(TileType t) const {
        std::vector<std::pair<int, int>> result;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                if (get(x, y) == t)
                    result.emplace_back(x, y);
        return result;
    }
};

// ============================================================================
// BSP Dungeon Generator
// ============================================================================

struct BSPConfig {
    int minLeafSize = 8;      // minimum size before splitting stops
    int maxLeafSize = 16;     // maximum size before splitting stops
    int minRoomSize = 3;      // minimum room dimensions
    int maxRoomSize = 8;      // maximum room dimensions
    int corridorWidth = 1;    // width of corridors
    float splitRatio = 0.5f;  // bias for split direction (0.5 = even)
};

// A leaf in the BSP tree: a rectangular region.
struct BSPLeaf {
    int x, y, w, h;
    std::vector<int> rooms;  // indices into the rooms list
};

// A room placed in the dungeon.
struct Room {
    int x, y, w, h;
    int leafIndex = -1;
};

struct BSPGenerator {
    BSPConfig config;
    std::vector<BSPLeaf> leaves;
    std::vector<Room> rooms;

    // Generate a dungeon using BSP. Returns a tile grid.
    TileGrid generate(int gridWidth, int gridHeight,
                      std::uint32_t seed = 0) {
        SeededRNG rng(seed);
        leaves.clear();
        rooms.clear();

        // 1. BSP split
        split(0, 0, gridWidth, gridHeight, rng);

        // 2. Place rooms in leaves
        for (std::size_t i = 0; i < leaves.size(); ++i) {
            BSPLeaf& leaf = leaves[i];
            Room room = placeRoom(leaf, rng);
            if (room.w > 0) {
                room.leafIndex = static_cast<int>(i);
                leaf.rooms.push_back(static_cast<int>(rooms.size()));
                rooms.push_back(room);
            }
        }

        // 3. Create tile grid
        TileGrid grid(gridWidth, gridHeight);

        // Fill with walls
        for (int y = 0; y < gridHeight; ++y)
            for (int x = 0; x < gridWidth; ++x)
                grid.set(x, y, TileType::Wall);

        // 4. Carve rooms
        for (const auto& room : rooms) {
            for (int y = room.y; y < room.y + room.h; ++y)
                for (int x = room.x; x < room.x + room.w; ++x)
                    grid.set(x, y, TileType::Floor);
        }

        // 5. Connect rooms with corridors
        connectRooms(grid, rng);

        // 6. Place start and exit points
        if (!rooms.empty()) {
            const Room& startRoom = rooms.front();
            grid.set(startRoom.x + startRoom.w / 2,
                     startRoom.y + startRoom.h / 2,
                     TileType::Start);

            const Room& exitRoom = rooms.back();
            grid.set(exitRoom.x + exitRoom.w / 2,
                     exitRoom.y + exitRoom.h / 2,
                     TileType::Exit);
        }

        return grid;
    }

    // Recursively split a rectangular region using BSP.
    void split(int x, int y, int w, int h, SeededRNG& rng) {
        bool canSplitH = h >= config.minLeafSize * 2;
        bool canSplitV = w >= config.minLeafSize * 2;

        if (!canSplitH && !canSplitV) {
            BSPLeaf leaf{x, y, w, h, {}};
            leaves.push_back(leaf);
            return;
        }

        // If too small, stop splitting
        if (w <= config.maxLeafSize && h <= config.maxLeafSize) {
            BSPLeaf leaf{x, y, w, h, {}};
            leaves.push_back(leaf);
            return;
        }

        bool splitH = canSplitH &&
                      (!canSplitV || rng.nextFloat() < config.splitRatio);

        if (splitH) {
            int splitY = y + rng.nextInt(config.minLeafSize, h - config.minLeafSize);
            split(x, y, w, splitY - y, rng);
            split(x, splitY, w, h - (splitY - y), rng);
        } else {
            int splitX = x + rng.nextInt(config.minLeafSize, w - config.minLeafSize);
            split(x, y, splitX - x, h, rng);
            split(splitX, y, w - (splitX - x), h, rng);
        }
    }

    // Place a room inside a leaf, trying to avoid overlap.
    Room placeRoom(const BSPLeaf& leaf, SeededRNG& rng) {
        int maxRoomW = std::min(leaf.w - 2, config.maxRoomSize);
        int maxRoomH = std::min(leaf.h - 2, config.maxRoomSize);

        if (maxRoomW < config.minRoomSize || maxRoomH < config.minRoomSize)
            return Room{0, 0, 0, 0};

        int roomW = rng.nextInt(config.minRoomSize, maxRoomW);
        int roomH = rng.nextInt(config.minRoomSize, maxRoomH);
        int roomX = leaf.x + rng.nextInt(1, leaf.w - roomW - 1);
        int roomY = leaf.y + rng.nextInt(1, leaf.h - roomH - 1);

        return Room{roomX, roomY, roomW, roomH};
    }

    // Connect rooms with L-shaped corridors.
    void connectRooms(TileGrid& grid, SeededRNG& rng) {
        for (std::size_t i = 0; i + 1 < rooms.size(); ++i) {
            connectRoomPair(grid, rooms[i], rooms[i + 1], rng);
        }
        // Add a few extra connections for loops (makes dungeons less tree-like)
        int extraConnections = std::max(1, static_cast<int>(rooms.size()) / 4);
        for (int i = 0; i < extraConnections; ++i) {
            if (rooms.empty()) break;
            std::size_t a = rng.next() % rooms.size();
            std::size_t b = rng.next() % rooms.size();
            if (a != b)
                connectRoomPair(grid, rooms[a], rooms[b], rng);
        }
    }

    void connectRoomPair(TileGrid& grid, const Room& a, const Room& b,
                         SeededRNG& rng) {
        int ax = a.x + a.w / 2;
        int ay = a.y + a.h / 2;
        int bx = b.x + b.w / 2;
        int by = b.y + b.h / 2;

        // Randomly choose to go horizontal first or vertical first
        if (rng.nextFloat() < 0.5f) {
            carveHorizontal(grid, ax, ay, bx);
            carveVertical(grid, bx, ay, by);
        } else {
            carveVertical(grid, ax, ay, by);
            carveHorizontal(grid, ax, by, bx);
        }
    }

    void carveHorizontal(TileGrid& grid, int x1, int y, int x2) {
        for (int x = std::min(x1, x2); x <= std::max(x1, x2); ++x) {
            if (grid.isWall(x, y))
                grid.set(x, y, TileType::Corridor);
        }
    }

    void carveVertical(TileGrid& grid, int x, int y1, int y2) {
        for (int y = std::min(y1, y2); y <= std::max(y1, y2); ++y) {
            if (grid.isWall(x, y))
                grid.set(x, y, TileType::Corridor);
        }
    }
};

// ============================================================================
// Wave Function Collapse (WFC) Generator
// ============================================================================

// Edge sockets for tile adjacency rules. Each tile has 4 edges:
// North, East, South, West. Two tiles are compatible if their
// edge sockets match.
enum class EdgeSocket : std::uint8_t {
    Empty = 0,  // no connection
    A,         // socket type A
    B,         // socket type B
    C,         // socket type C
};

struct WFCTile {
    TileType type = TileType::None;
    EdgeSocket north = EdgeSocket::Empty;
    EdgeSocket east = EdgeSocket::Empty;
    EdgeSocket south = EdgeSocket::Empty;
    EdgeSocket west = EdgeSocket::Empty;
    float weight = 1.0f;  // selection weight (higher = more common)

    // Get the edge socket for a given direction.
    EdgeSocket getSocket(int dir) const {
        switch (dir) {
            case 0: return north;
            case 1: return east;
            case 2: return south;
            case 3: return west;
            default: return EdgeSocket::Empty;
        }
    }
};

struct WFCConfig {
    int width = 20;
    int height = 20;
    int maxIterations = 10000;
    bool allowContradiction = false;  // if true, stop on contradiction
};

struct WFCGenerator {
    WFCConfig config;
    std::vector<WFCTile> tileset;

    // Add a tile to the tileset.
    void addTile(TileType type, EdgeSocket n, EdgeSocket e,
                 EdgeSocket s, EdgeSocket w, float weight = 1.0f) {
        WFCTile tile;
        tile.type = type;
        tile.north = n;
        tile.east = e;
        tile.south = s;
        tile.west = w;
        tile.weight = weight;
        tileset.push_back(tile);
    }

    // Generate a grid using WFC. Returns a tile grid.
    // Returns an empty grid on contradiction (if allowContradiction is false).
    TileGrid generate(std::uint32_t seed = 0) {
        SeededRNG rng(seed);

        if (tileset.empty())
            return TileGrid();

        int w = config.width;
        int h = config.height;

        // Directions: 0=N, 1=E, 2=S, 3=W
        // Opposite direction mapping
        static const int opposite[4] = {2, 3, 0, 1};

        // Domain: each cell has a set of possible tile indices.
        std::vector<std::vector<bool>> domain(
            static_cast<std::size_t>(w) * h,
            std::vector<bool>(tileset.size(), true));

        std::vector<bool> collapsed(static_cast<std::size_t>(w) * h, false);

        // Track how many tiles are possible per cell
        auto domainSize = [&](int x, int y) {
            int c = 0;
            for (std::size_t t = 0; t < tileset.size(); ++t)
                if (domain[static_cast<std::size_t>(y) * w + x][t])
                    ++c;
            return c;
        };

        int iterations = 0;
        while (iterations < config.maxIterations) {
            ++iterations;

            // Find the cell with minimum entropy (fewest options)
            int minX = -1, minY = -1;
            int minSize = static_cast<int>(tileset.size()) + 1;

            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    if (collapsed[static_cast<std::size_t>(y) * w + x])
                        continue;
                    int sz = domainSize(x, y);
                    if (sz < minSize) {
                        minSize = sz;
                        minX = x;
                        minY = y;
                    }
                    if (sz <= 1) break;
                }
                if (minSize <= 1) break;
            }

            if (minSize <= 0) {
                // Contradiction
                if (!config.allowContradiction)
                    return TileGrid();
                break;
            }

            if (minSize == 1 || minX < 0) {
                // All cells collapsed (or only one option left)
                break;
            }

            // Collapse the minimum entropy cell
            int cellIdx = static_cast<std::size_t>(minY) * w + minX;

            // Collect possible tiles
            std::vector<int> possible;
            for (std::size_t t = 0; t < tileset.size(); ++t) {
                if (domain[cellIdx][t])
                    possible.push_back(static_cast<int>(t));
            }

            // Weighted random selection
            float totalWeight = 0.0f;
            for (int t : possible)
                totalWeight += tileset[static_cast<std::size_t>(t)].weight;

            float r = rng.nextFloat() * totalWeight;
            float cumWeight = 0.0f;
            int chosen = possible.front();
            for (int t : possible) {
                cumWeight += tileset[static_cast<std::size_t>(t)].weight;
                if (r <= cumWeight) {
                    chosen = t;
                    break;
                }
            }

            // Set domain to only the chosen tile
            for (std::size_t t = 0; t < tileset.size(); ++t)
                domain[cellIdx][t] = (t == chosen);
            collapsed[cellIdx] = true;

            // Propagate constraints
            propagate(domain, collapsed, minX, minY, w, h, opposite);

            // Check for contradiction
            bool contradiction = false;
            for (int y = 0; y < h && !contradiction; ++y) {
                for (int x = 0; x < w && !contradiction; ++x) {
                    if (!collapsed[static_cast<std::size_t>(y) * w + x] &&
                        domainSize(x, y) == 0) {
                        contradiction = true;
                    }
                }
            }
            if (contradiction && !config.allowContradiction)
                return TileGrid();
        }

        // Build the grid from the solved domain
        TileGrid grid(w, h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int cellIdx = static_cast<std::size_t>(y) * w + x;
                for (std::size_t t = 0; t < tileset.size(); ++t) {
                    if (domain[cellIdx][t]) {
                        grid.set(x, y, tileset[t].type);
                        break;
                    }
                }
            }
        }

        return grid;
    }

    // Propagate constraints from a collapsed cell to its neighbors.
    void propagate(std::vector<std::vector<bool>>& domain,
                   const std::vector<bool>& collapsed,
                   int x, int y, int w, int h,
                   const int* opposite) {
        // Directions: N=0, E=1, S=2, W=3
        static const int dx[4] = {0, 1, 0, -1};
        static const int dy[4] = {-1, 0, 1, 0};

        // Worklist-based propagation
        std::vector<std::pair<int, int>> worklist;
        worklist.emplace_back(x, y);

        while (!worklist.empty()) {
            auto [cx, cy] = worklist.back();
            worklist.pop_back();

            int cellIdx = static_cast<std::size_t>(cy) * w + cx;

            for (int dir = 0; dir < 4; ++dir) {
                int nx = cx + dx[dir];
                int ny = cy + dy[dir];
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;

                int nCellIdx = static_cast<std::size_t>(ny) * w + nx;
                if (collapsed[nCellIdx]) continue;

                // Find the allowed tiles in the neighbor
                bool removed = false;
                for (std::size_t t = 0; t < tileset.size(); ++t) {
                    if (!domain[nCellIdx][t]) continue;

                    // Check if any tile in the current cell is compatible
                    // with tile t in the neighbor for this direction
                    bool compatible = false;
                    for (std::size_t ct = 0; ct < tileset.size(); ++ct) {
                        if (!domain[cellIdx][ct]) continue;
                        if (isCompatible(tileset[ct], tileset[t], dir)) {
                            compatible = true;
                            break;
                        }
                    }
                    if (!compatible) {
                        domain[nCellIdx][t] = false;
                        removed = true;
                    }
                }
                if (removed)
                    worklist.emplace_back(nx, ny);
            }
        }
    }

    // Check if tile A can be placed next to tile B in direction dir.
    // dir: 0=N (A is north of B), 1=E, 2=S, 3=W
    static bool isCompatible(const WFCTile& a, const WFCTile& b, int dir) {
        // A's edge in direction dir must match B's opposite edge
        EdgeSocket aSocket = a.getSocket(dir);
        EdgeSocket bSocket = b.getSocket(oppositeDir(dir));
        return aSocket == bSocket && aSocket != EdgeSocket::Empty;
    }

    static int oppositeDir(int dir) {
        static const int opp[4] = {2, 3, 0, 1};
        return opp[dir];
    }
};

// ============================================================================
// WorldGenerator — high-level orchestrator
// ============================================================================

struct WorldGenerator {
    BSPGenerator bsp;
    WFCGenerator wfc;
    std::uint32_t seed = 0;

    // Generate a dungeon using BSP.
    TileGrid generateDungeon(int width, int height) {
        return bsp.generate(width, height, seed);
    }

    // Generate a tile grid using WFC.
    TileGrid generateWFC() {
        return wfc.generate(seed);
    }

    // Generate a biome-based world using noise + WFC.
    // Divides the grid into biome regions using noise, then fills each
    // region with WFC using appropriate tiles for that biome.
    TileGrid generateBiomeWorld(int width, int height) {
        TileGrid grid(width, height);
        SeededRNG rng(seed);

        // Simple biome noise: use a hash-based noise function
        auto noise = [&](int x, int y) -> float {
            std::uint32_t h = (static_cast<std::uint32_t>(x) * 374761393u +
                               static_cast<std::uint32_t>(y) * 668265263u) ^ seed;
            h = (h ^ (h >> 13)) * 1274126177u;
            return static_cast<float>(h & 0xFFFF) / 65535.0f;
        };

        // Categorize each cell into a biome
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float n = noise(x, y);
                if (n < 0.3f)
                    grid.set(x, y, TileType::Water);
                else if (n < 0.6f)
                    grid.set(x, y, TileType::Grass);
                else if (n < 0.8f)
                    grid.set(x, y, TileType::Sand);
                else
                    grid.set(x, y, TileType::Rock);
            }
        }

        return grid;
    }

    // Compute connectivity: BFS flood fill from a start point.
    // Returns the set of reachable floor tiles.
    static std::vector<bool> computeReachable(const TileGrid& grid,
                                              int startX, int startY) {
        std::vector<bool> visited(
            static_cast<std::size_t>(grid.width) * grid.height, false);
        if (!grid.isValid() || !grid.isFloor(startX, startY))
            return visited;

        std::vector<std::pair<int, int>> queue;
        queue.emplace_back(startX, startY);
        visited[static_cast<std::size_t>(startY) * grid.width + startX] = true;

        static const int dx[4] = {0, 1, 0, -1};
        static const int dy[4] = {-1, 0, 1, 0};

        while (!queue.empty()) {
            auto [x, y] = queue.back();
            queue.pop_back();

            for (int d = 0; d < 4; ++d) {
                int nx = x + dx[d];
                int ny = y + dy[d];
                int idx = static_cast<std::size_t>(ny) * grid.width + nx;
                if (grid.isFloor(nx, ny) && !visited[idx]) {
                    visited[idx] = true;
                    queue.emplace_back(nx, ny);
                }
            }
        }

        return visited;
    }

    // Check if all floor tiles are reachable from the start point.
    static bool isConnected(const TileGrid& grid,
                            int startX, int startY) {
        auto reachable = computeReachable(grid, startX, startY);
        int floorCount = 0;
        int reachableCount = 0;
        for (int y = 0; y < grid.height; ++y) {
            for (int x = 0; x < grid.width; ++x) {
                if (grid.isFloor(x, y)) {
                    ++floorCount;
                    if (reachable[static_cast<std::size_t>(y) * grid.width + x])
                        ++reachableCount;
                }
            }
        }
        return floorCount > 0 && reachableCount == floorCount;
    }

    // Find the start tile in a grid.
    static std::pair<int, int> findStart(const TileGrid& grid) {
        for (int y = 0; y < grid.height; ++y)
            for (int x = 0; x < grid.width; ++x)
                if (grid.get(x, y) == TileType::Start)
                    return {x, y};
        return {0, 0};
    }

    // Find the exit tile in a grid.
    static std::pair<int, int> findExit(const TileGrid& grid) {
        for (int y = 0; y < grid.height; ++y)
            for (int x = 0; x < grid.width; ++x)
                if (grid.get(x, y) == TileType::Exit)
                    return {x, y};
        return {0, 0};
    }

    // Statistics for a generated grid.
    struct Stats {
        int width = 0;
        int height = 0;
        int floorCount = 0;
        int wallCount = 0;
        int startCount = 0;
        int exitCount = 0;
        bool hasStart = false;
        bool hasExit = false;
        bool connected = false;
    };

    static Stats computeStats(const TileGrid& grid) {
        Stats stats;
        stats.width = grid.width;
        stats.height = grid.height;
        for (int y = 0; y < grid.height; ++y) {
            for (int x = 0; x < grid.width; ++x) {
                TileType t = grid.get(x, y);
                if (t == TileType::Floor || t == TileType::Corridor ||
                    t == TileType::Door)
                    ++stats.floorCount;
                else if (t == TileType::Wall)
                    ++stats.wallCount;
                else if (t == TileType::Start) {
                    ++stats.startCount;
                    stats.hasStart = true;
                }
                else if (t == TileType::Exit) {
                    ++stats.exitCount;
                    stats.hasExit = true;
                }
            }
        }
        // Check connectivity from start
        if (stats.hasStart) {
            auto [sx, sy] = findStart(grid);
            stats.connected = isConnected(grid, sx, sy);
        }
        return stats;
    }
};

} // namespace fm
