// ============================================================================
// FM Engine — Rendering: Tilemap System (Step 27t)
// ----------------------------------------------------------------------------
// A 2D tilemap system for tile-based level construction, ported from
// Godot's `TileMap` class (MIT licensed). Supports a tileset of
// tiles arranged in a grid, layered tilemaps, and per-cell tile
// selection with optional transformations and frame selection.
//
//   TilemapCell   — a single cell's tile data (tile index, offset,
//                   rotation, flip, frame)
//   TilemapLayer  — a single layer of tile cells with size and
//                   cell data
//   Tilemap       — the tilemap: tileset info, layers, cell queries,
//                   paint/erase, serialization
//
// No engine systems are modified — this is a new rendering-side
// facility.
//
// License: MIT (Godot original) / FM Engine.
// ============================================================================
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/Math.h"

namespace fm {

// ============================================================================
// TilemapCell — a single cell's tile data
// ============================================================================

// Data for one tilemap cell. Stores which tile from the tileset is
// placed, plus optional transformation and frame selection.
struct TilemapCell {
    int tileIndex = -1;     // -1 = empty cell
    Vec2 offset{0.0f, 0.0f};    // pixel offset within the cell
    float rotation = 0.0f;      // rotation in radians
    bool flipX = false;
    bool flipY = false;
    int frame = 0;              // animation frame index (for animated tiles)

    bool isEmpty() const { return tileIndex < 0; }
    bool isValid() const { return tileIndex >= 0; }
};

// ============================================================================
// Tileset — tileset metadata
// ============================================================================

// Describes a tileset: the grid of tiles available for painting.
struct Tileset {
    // Number of tiles in the tileset.
    int tileCount = 0;
    // Size of each tile in pixels.
    Vec2 tileSize{16.0f, 16.0f};
    // Number of columns in the tileset grid.
    int columns = 1;
    // Optional name for the tileset.
    std::string name;

    // Returns the local position of a tile within the tileset grid.
    Vec2 tilePosition(int tileIndex) const {
        if (tileIndex < 0 || tileIndex >= tileCount) return Vec2(0.0f, 0.0f);
        int col = tileIndex % columns;
        int row = tileIndex / columns;
        return Vec2(static_cast<float>(col) * tileSize.x,
                    static_cast<float>(row) * tileSize.y);
    }

    // Returns true if the tile index is valid.
    bool isValidTile(int tileIndex) const {
        return tileIndex >= 0 && tileIndex < tileCount;
    }
};

// ============================================================================
// TilemapLayer — a single layer of tile cells
// ============================================================================

// A single layer in a tilemap. Holds a grid of cells and provides
// cell access, painting, and erasing.
class TilemapLayer {
public:
    TilemapLayer() = default;

    explicit TilemapLayer(int width, int height) {
        resize(width, height);
    }

    // Resizes the layer, preserving existing cells at their (x,y)
    // positions where possible.
    void resize(int w, int h) {
        std::vector<TilemapCell> newCells(static_cast<std::size_t>(w) * h);
        int oldW = width_;
        int oldH = height_;
        for (int y = 0; y < std::min(oldH, h); ++y) {
            for (int x = 0; x < std::min(oldW, w); ++x) {
                newCells[static_cast<std::size_t>(y) * w + x] =
                    cells_[static_cast<std::size_t>(y) * oldW + x];
            }
        }
        width_ = w;
        height_ = h;
        cells_ = std::move(newCells);
    }

    int width() const { return width_; }
    int height() const { return height_; }

    // Gets the cell at (x, y). Returns a default (empty) cell if out
    // of bounds.
    TilemapCell getCell(int x, int y) const {
        if (x < 0 || y < 0 || x >= width_ || y >= height_) {
            return TilemapCell{};
        }
        return cells_[static_cast<std::size_t>(y) * width_ + x];
    }

    // Sets the cell at (x, y).
    void setCell(int x, int y, const TilemapCell& cell) {
        if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
        cells_[static_cast<std::size_t>(y) * width_ + x] = cell;
    }

    // Paints a tile at (x, y).
    void paint(int x, int y, int tileIndex) {
        TilemapCell cell;
        cell.tileIndex = tileIndex;
        setCell(x, y, cell);
    }

    // Erases the tile at (x, y).
    void erase(int x, int y) {
        setCell(x, y, TilemapCell{});
    }

    // Checks if the cell at (x, y) has a tile.
    bool isPainted(int x, int y) const {
        return !getCell(x, y).isEmpty();
    }

    // Returns the count of painted cells.
    std::size_t paintedCellCount() const {
        std::size_t count = 0;
        for (const auto& cell : cells_) {
            if (!cell.isEmpty()) ++count;
        }
        return count;
    }

    // Clears all cells.
    void clear() {
        cells_.assign(static_cast<std::size_t>(width_) * height_, TilemapCell{});
    }

    // Returns the cells as a flat vector.
    const std::vector<TilemapCell>& cells() const { return cells_; }
    std::vector<TilemapCell>& cells() { return cells_; }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<TilemapCell> cells_;
};

// ============================================================================
// Tilemap — the tilemap system
// ============================================================================

// A tilemap with a tileset and multiple layers. Supports painting,
// erasing, querying, and serialization.
class Tilemap {
public:
    Tilemap() = default;

    // ---- Tileset ----

    void setTileset(const Tileset& ts) { tileset_ = ts; }
    const Tileset& tileset() const { return tileset_; }
    Tileset& tileset() { return tileset_; }

    bool hasTileset() const { return tileset_.tileCount > 0; }

    // ---- Layers ----

    // Adds a new layer with the given dimensions.
    TilemapLayer* addLayer(int width, int height) {
        layers_.emplace_back(width, height);
        return &layers_.back();
    }

    // Removes a layer by index.
    void removeLayer(int index) {
        if (index >= 0 && index < static_cast<int>(layers_.size())) {
            layers_.erase(layers_.begin() + index);
        }
    }

    // Gets a layer by index. Returns nullptr if out of bounds.
    TilemapLayer* getLayer(int index) {
        if (index >= 0 && index < static_cast<int>(layers_.size())) {
            return &layers_[index];
        }
        return nullptr;
    }

    const TilemapLayer* getLayer(int index) const {
        if (index >= 0 && index < static_cast<int>(layers_.size())) {
            return &layers_[index];
        }
        return nullptr;
    }

    std::size_t layerCount() const { return layers_.size(); }

    // ---- Painting ----

    // Paints a tile at (x, y) on the specified layer.
    bool paintTile(int layer, int x, int y, int tileIndex) {
        auto* l = getLayer(layer);
        if (!l || !tileset_.isValidTile(tileIndex)) return false;
        l->paint(x, y, tileIndex);
        return true;
    }

    // Erases the tile at (x, y) on the specified layer.
    bool eraseTile(int layer, int x, int y) {
        auto* l = getLayer(layer);
        if (!l) return false;
        l->erase(x, y);
        return true;
    }

    // Paints a tile with full cell data (offset, rotation, flip, frame).
    bool paintCell(int layer, int x, int y, const TilemapCell& cell) {
        auto* l = getLayer(layer);
        if (!l) return false;
        l->setCell(x, y, cell);
        return true;
    }

    // Gets the cell at (x, y) on the specified layer.
    TilemapCell getCell(int layer, int x, int y) const {
        const auto* l = getLayer(layer);
        if (!l) return TilemapCell{};
        return l->getCell(x, y);
    }

    // Checks if the cell at (x, y) on the specified layer is painted.
    bool isPainted(int layer, int x, int y) const {
        const auto* l = getLayer(layer);
        if (!l) return false;
        return l->isPainted(x, y);
    }

    // Paints a rectangular region with a single tile.
    void paintRect(int layer, int x, int y, int w, int h, int tileIndex) {
        for (int j = y; j < y + h; ++j) {
            for (int i = x; i < x + w; ++i) {
                paintTile(layer, i, j, tileIndex);
            }
        }
    }

    // Erases a rectangular region.
    void eraseRect(int layer, int x, int y, int w, int h) {
        for (int j = y; j < y + h; ++j) {
            for (int i = x; i < x + w; ++i) {
                eraseTile(layer, i, j);
            }
        }
    }

    // ---- Queries ----

    // Returns all painted cells on a layer as (x, y, tileIndex) triples.
    std::vector<std::tuple<int, int, int>> getPaintedCells(int layer) const {
        std::vector<std::tuple<int, int, int>> result;
        const auto* l = getLayer(layer);
        if (!l) return result;

        for (int y = 0; y < l->height(); ++y) {
            for (int x = 0; x < l->width(); ++x) {
                auto cell = l->getCell(x, y);
                if (cell.isValid()) {
                    result.emplace_back(x, y, cell.tileIndex);
                }
            }
        }
        return result;
    }

    // Returns the world-space position of a tile at (x, y) on a layer.
    Vec2 tileWorldPosition(int layer, int x, int y) const {
        const auto* l = getLayer(layer);
        if (!l) return Vec2(0.0f, 0.0f);
        return Vec2(static_cast<float>(x) * tileset_.tileSize.x,
                    static_cast<float>(y) * tileset_.tileSize.y);
    }

    // Returns the tileset position (UV) of a tile index.
    Vec2 tileUV(int tileIndex) const {
        return tileset_.tilePosition(tileIndex);
    }

    // ---- Serialization ----

    // Serializes the tilemap to a simple string format.
    std::string serialize() const;

    // Deserializes from a string produced by serialize().
    bool deserialize(const std::string& data);

    // Clears all layers and resets the tileset.
    void clear() {
        layers_.clear();
        tileset_ = Tileset{};
    }

private:
    Tileset tileset_;
    std::vector<TilemapLayer> layers_;
};

} // namespace fm
