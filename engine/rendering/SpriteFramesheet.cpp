// ============================================================================
// FM Engine — Rendering: Sprite Framesheet Implementation (Step 27u)
// ============================================================================

#include "rendering/SpriteFramesheet.h"

#include <sstream>

namespace fm {

// ============================================================================
// SpriteSheet::toAnimClipData
// ============================================================================

SpriteSheet::AnimClipData SpriteSheet::toAnimClipData() const {
    AnimClipData data;
    data.regions = getRegions();
    data.frameRate = defaultFrameRate_;
    data.loop = loop_;
    return data;
}

// ============================================================================
// SpriteSheet::serialize
// ============================================================================

std::string SpriteSheet::serialize() const {
    std::ostringstream ss;

    ss << "SHEET " << name_ << "\n";
    ss << "LAYOUT " << static_cast<int>(layout_) << "\n";
    ss << "ATLAS " << atlasWidth_ << " " << atlasHeight_ << "\n";

    if (layout_ == FrameLayout::Grid) {
        ss << "GRID " << columns_ << " " << tileWidth_ << " " << tileHeight_ << "\n";
    }

    ss << "RATE " << defaultFrameRate_ << "\n";
    ss << "LOOP " << (loop_ ? 1 : 0) << "\n";
    ss << "FRAMES " << frames_.size() << "\n";

    for (const auto& frame : frames_) {
        ss << "FRAME " << frame.region.x << " " << frame.region.y << " "
           << frame.region.w << " " << frame.region.h << " "
           << frame.duration << " " << frame.index << "\n";
    }

    ss << "END\n";
    return ss.str();
}

// ============================================================================
// SpriteSheet::deserialize
// ============================================================================

bool SpriteSheet::deserialize(const std::string& data) {
    std::istringstream ss(data);
    std::string line;

    // Read sheet name.
    if (!std::getline(ss, line) || line.substr(0, 6) != "SHEET ") {
        return false;
    }
    name_ = line.substr(6);

    // Read layout.
    if (!std::getline(ss, line) || line.substr(0, 7) != "LAYOUT ") {
        return false;
    }
    int layoutVal = 0;
    std::istringstream lsStream(line.substr(7));
    lsStream >> layoutVal;
    layout_ = static_cast<FrameLayout>(layoutVal);

    // Read atlas size.
    if (!std::getline(ss, line) || line.substr(0, 6) != "ATLAS ") {
        return false;
    }
    std::istringstream asStream(line.substr(6));
    asStream >> atlasWidth_ >> atlasHeight_;

    // Read grid params if grid layout.
    if (layout_ == FrameLayout::Grid) {
        if (!std::getline(ss, line) || line.substr(0, 5) != "GRID ") {
            return false;
        }
        std::istringstream gsStream(line.substr(5));
        gsStream >> columns_ >> tileWidth_ >> tileHeight_;
    }

    // Read frame rate.
    if (!std::getline(ss, line) || line.substr(0, 5) != "RATE ") {
        return false;
    }
    std::istringstream rsStream(line.substr(5));
    rsStream >> defaultFrameRate_;

    // Read loop.
    if (!std::getline(ss, line) || line.substr(0, 5) != "LOOP ") {
        return false;
    }
    int loopVal = 0;
    std::istringstream lpStream(line.substr(5));
    lpStream >> loopVal;
    loop_ = (loopVal != 0);

    // Read frames.
    if (!std::getline(ss, line) || line.substr(0, 7) != "FRAMES ") {
        return false;
    }
    int frameCount = 0;
    std::istringstream fcStream(line.substr(7));
    fcStream >> frameCount;

    frames_.clear();
    for (int i = 0; i < frameCount; ++i) {
        if (!std::getline(ss, line) || line.substr(0, 6) != "FRAME ") {
            return false;
        }
        int x, y, w, h;
        float duration;
        int index;
        std::istringstream fsStream(line.substr(6));
        fsStream >> x >> y >> w >> h >> duration >> index;

        SheetFrame frame;
        frame.region = SpriteRegion::make(x, y, w, h,
                                          atlasWidth_, atlasHeight_);
        frame.duration = duration;
        frame.index = index;
        frames_.push_back(frame);
    }

    // Verify END marker.
    if (!std::getline(ss, line) || line.substr(0, 3) != "END") {
        return false;
    }

    return true;
}

} // namespace fm
