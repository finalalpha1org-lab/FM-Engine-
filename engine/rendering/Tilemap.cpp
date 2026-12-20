// ============================================================================
// FM Engine — Rendering: Tilemap Implementation (Step 27t)
// ============================================================================

#include "rendering/Tilemap.h"

#include <sstream>

namespace fm {

std::string Tilemap::serialize() const {
    std::ostringstream ss;

    // Tileset info.
    ss << "TILESET " << tileset_.name << " " << tileset_.tileCount << " "
       << tileset_.tileSize.x << " " << tileset_.tileSize.y << " "
       << tileset_.columns << "\n";

    // Layers.
    ss << "LAYERS " << layers_.size() << "\n";
    for (const auto& layer : layers_) {
        ss << "LAYER " << layer.width() << " " << layer.height() << " "
           << layer.paintedCellCount() << "\n";

        // Painted cells: x y tileIndex offsetX offsetY rotation flipX flipY frame
        for (int y = 0; y < layer.height(); ++y) {
            for (int x = 0; x < layer.width(); ++x) {
                auto cell = layer.getCell(x, y);
                if (cell.isValid()) {
                    ss << "CELL " << x << " " << y << " "
                       << cell.tileIndex << " "
                       << cell.offset.x << " " << cell.offset.y << " "
                       << cell.rotation << " "
                       << (cell.flipX ? 1 : 0) << " "
                       << (cell.flipY ? 1 : 0) << " "
                       << cell.frame << "\n";
                }
            }
        }
    }

    ss << "END\n";
    return ss.str();
}

bool Tilemap::deserialize(const std::string& data) {
    std::istringstream ss(data);
    std::string line;

    // Read tileset.
    std::string tilesetName;
    if (!std::getline(ss, line) || line.substr(0, 8) != "TILESET ") {
        return false;
    }
    std::istringstream tsStream(line.substr(8));
    tsStream >> tilesetName >> tileset_.tileCount
             >> tileset_.tileSize.x >> tileset_.tileSize.y
             >> tileset_.columns;
    tileset_.name = tilesetName;

    // Read layers count.
    if (!std::getline(ss, line) || line.substr(0, 7) != "LAYERS ") {
        return false;
    }
    int layerCount = 0;
    std::istringstream lcStream(line.substr(7));
    lcStream >> layerCount;

    for (int l = 0; l < layerCount; ++l) {
        if (!std::getline(ss, line) || line.substr(0, 6) != "LAYER ") {
            return false;
        }
        int w, h, painted;
        std::istringstream lsStream(line.substr(6));
        lsStream >> w >> h >> painted;

        TilemapLayer layer(w, h);

        // Read cells.
        while (std::getline(ss, line)) {
            if (line.substr(0, 5) == "CELL ") {
                int x, y, tileIdx;
                float ox, oy, rot;
                int fx, fy, frame;
                std::istringstream csStream(line.substr(5));
                csStream >> x >> y >> tileIdx >> ox >> oy >> rot
                         >> fx >> fy >> frame;

                TilemapCell cell;
                cell.tileIndex = tileIdx;
                cell.offset = Vec2(ox, oy);
                cell.rotation = rot;
                cell.flipX = (fx != 0);
                cell.flipY = (fy != 0);
                cell.frame = frame;
                layer.setCell(x, y, cell);
            } else if (line.substr(0, 3) == "END") {
                layers_.push_back(std::move(layer));
                return true;
            } else {
                // Layer boundary reached.
                layers_.push_back(std::move(layer));
                break;
            }
        }
    }

    return true;
}

} // namespace fm
