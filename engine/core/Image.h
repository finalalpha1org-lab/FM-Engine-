// ============================================================================
// FM Engine — Image (ported from Godot's core/io/image.h)
// ----------------------------------------------------------------------------
// A 2D pixel image with format conversion, filtering, and basic
// manipulation. Ported from Godot's `Image` class (MIT licensed).
//
// Features:
//   * Multiple formats: L8, LA8, RGB8, RGBA8, RGBAH8
//   * Create from dimensions, fill, copy, blend
//   * Pixel access (get/put)
//   * Filters: nearest, linear
//   * Resize (nearest + linear)
//   * Flip (horizontal/vertical)
//   * Convert between formats
//   * Save/load placeholder (interface for platform backends)
// ============================================================================
#pragma once

#include <cstdint>
#include <cmath>
#include <cstring>
#include <vector>

namespace fm {

enum class ImageFormat {
    L8,      // 1 channel, 8-bit
    LA8,     // 2 channels, 8-bit
    RGB8,    // 3 channels, 8-bit
    RGBA8,   // 4 channels, 8-bit
    RGBAH8,  // 4 channels, 8-bit (premultiplied alpha)
};

inline int format_channels(ImageFormat f) {
    switch (f) {
        case ImageFormat::L8:    return 1;
        case ImageFormat::LA8:   return 2;
        case ImageFormat::RGB8:  return 3;
        case ImageFormat::RGBA8:
        case ImageFormat::RGBAH8: return 4;
    }
    return 4;
}

inline int format_bytes_per_pixel(ImageFormat f) {
    return format_channels(f);
}

class Image {
public:
    Image() = default;

    // ---- Construction ----
    Image(int width, int height, ImageFormat format = ImageFormat::RGBA8)
        : width_(width), height_(height), format_(format) {
        resize_data();
    }

    // ---- Dimensions ----
    int width() const { return width_; }
    int height() const { return height_; }
    ImageFormat format() const { return format_; }
    int channels() const { return format_channels(format_); }

    // ---- Data access ----
    std::uint8_t* data() { return data_.data(); }
    const std::uint8_t* data() const { return data_.data(); }
    std::size_t data_size() const { return data_.size(); }

    // ---- Pixel access ----
    // Get a pixel at (x, y) as a float array (channels elements).
    void get_pixel(int x, int y, float* out) const {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) {
            for (int i = 0; i < channels(); ++i) out[i] = 0.0f;
            return;
        }
        std::size_t idx = (static_cast<std::size_t>(y) * width_ + x) *
                          channels();
        for (int i = 0; i < channels(); ++i)
            out[i] = data_[idx + i] / 255.0f;
    }

    std::uint8_t get_pixel_r(int x, int y) const {
        std::size_t idx = pixel_index(x, y);
        return data_[idx];
    }
    std::uint8_t get_pixel_g(int x, int y) const {
        std::size_t idx = pixel_index(x, y);
        return channels() > 1 ? data_[idx + 1] : data_[idx];
    }
    std::uint8_t get_pixel_b(int x, int y) const {
        std::size_t idx = pixel_index(x, y);
        return channels() > 2 ? data_[idx + 2] : data_[idx];
    }
    std::uint8_t get_pixel_a(int x, int y) const {
        std::size_t idx = pixel_index(x, y);
        return channels() > 3 ? data_[idx + 3] : 255;
    }

    void put_pixel(int x, int y, std::uint8_t r, std::uint8_t g,
                   std::uint8_t b, std::uint8_t a = 255) {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
        std::size_t idx = pixel_index(x, y);
        data_[idx] = r;
        if (channels() > 1) data_[idx + 1] = g;
        if (channels() > 2) data_[idx + 2] = b;
        if (channels() > 3) data_[idx + 3] = a;
    }

    void put_pixel(int x, int y, const std::uint8_t* pixel) {
        if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
        std::size_t idx = pixel_index(x, y);
        for (int i = 0; i < channels(); ++i)
            data_[idx + i] = pixel[i];
    }

    // ---- Fill ----
    void fill(std::uint8_t r, std::uint8_t g, std::uint8_t b,
              std::uint8_t a = 255) {
        for (std::size_t i = 0; i < data_.size(); i += channels()) {
            data_[i] = r;
            if (channels() > 1) data_[i + 1] = g;
            if (channels() > 2) data_[i + 2] = b;
            if (channels() > 3) data_[i + 3] = a;
        }
    }

    void fill_black() { std::memset(data_.data(), 0, data_.size()); }
    void fill_white() {
        for (std::size_t i = 0; i < data_.size(); i += channels()) {
            data_[i] = 255;
            if (channels() > 1) data_[i + 1] = 255;
            if (channels() > 2) data_[i + 2] = 255;
            if (channels() > 3) data_[i + 3] = 255;
        }
    }

    // ---- Copy / blend ----
    void blend(const Image& other, int x, int y) {
        // Alpha-blend `other` into this image at (x, y).
        for (int py = 0; py < other.height_; ++py) {
            for (int px = 0; px < other.width_; ++px) {
                int tx = x + px;
                int ty = y + py;
                if (tx < 0 || tx >= width_ || ty < 0 || ty >= height_)
                    continue;

                std::uint8_t orValue = other.get_pixel_r(px, py);
                std::uint8_t og = other.get_pixel_g(px, py);
                std::uint8_t ob = other.get_pixel_b(px, py);
                std::uint8_t oa = other.get_pixel_a(px, py);

                std::uint8_t dr = get_pixel_r(tx, ty);
                std::uint8_t dg = get_pixel_g(tx, ty);
                std::uint8_t db = get_pixel_b(tx, ty);
                std::uint8_t da = get_pixel_a(tx, ty);

                float af = oa / 255.0f;
                float df = da / 255.0f;
                float outA = af + df * (1.0f - af);
                if (outA > 0.0f) {
                    put_pixel(tx, ty,
                        static_cast<std::uint8_t>((orValue * af + dr * df * (1.0f - af)) / outA),
                        static_cast<std::uint8_t>((og * af + dg * df * (1.0f - af)) / outA),
                        static_cast<std::uint8_t>((ob * af + db * df * (1.0f - af)) / outA),
                        static_cast<std::uint8_t>(outA * 255.0f));
                }
            }
        }
    }

    // ---- Flip ----
    void flip_x() {
        for (int y = 0; y < height_; ++y) {
            for (int x = 0; x < width_ / 2; ++x) {
                std::size_t i1 = pixel_index(x, y);
                std::size_t i2 = pixel_index(width_ - 1 - x, y);
                for (int c = 0; c < channels(); ++c) {
                    std::swap(data_[i1 + c], data_[i2 + c]);
                }
            }
        }
    }

    void flip_y() {
        for (int y = 0; y < height_ / 2; ++y) {
            for (int x = 0; x < width_; ++x) {
                std::size_t i1 = pixel_index(x, y);
                std::size_t i2 = pixel_index(x, height_ - 1 - y);
                for (int c = 0; c < channels(); ++c) {
                    std::swap(data_[i1 + c], data_[i2 + c]);
                }
            }
        }
    }

    // ---- Resize ----
    void resize(int newWidth, int newHeight, bool linear = true) {
        Image resized(newWidth, newHeight, format_);
        if (linear) {
            // Bilinear interpolation.
            for (int y = 0; y < newHeight; ++y) {
                float sy = (y + 0.5f) * height_ / newHeight - 0.5f;
                int y0 = static_cast<int>(std::floor(sy));
                float fy = sy - y0;
                y0 = std::max(0, std::min(height_ - 2, y0));

                for (int x = 0; x < newWidth; ++x) {
                    float sx = (x + 0.5f) * width_ / newWidth - 0.5f;
                    int x0 = static_cast<int>(std::floor(sx));
                    float fx = sx - x0;
                    x0 = std::max(0, std::min(width_ - 2, x0));

                    for (int c = 0; c < channels(); ++c) {
                        float v00 = data_[pixel_index(x0, y0) + c];
                        float v10 = data_[pixel_index(x0 + 1, y0) + c];
                        float v01 = data_[pixel_index(x0, y0 + 1) + c];
                        float v11 = data_[pixel_index(x0 + 1, y0 + 1) + c];

                        float v0 = v00 * (1.0f - fx) + v10 * fx;
                        float v1 = v01 * (1.0f - fx) + v11 * fx;
                        float v = v0 * (1.0f - fy) + v1 * fy;
                        resized.data_[resized.pixel_index(x, y) + c] =
                            static_cast<std::uint8_t>(v);
                    }
                }
            }
        } else {
            // Nearest neighbor.
            for (int y = 0; y < newHeight; ++y) {
                int sy = y * height_ / newHeight;
                for (int x = 0; x < newWidth; ++x) {
                    int sx = x * width_ / newWidth;
                    std::size_t si = pixel_index(sx, sy);
                    std::size_t di = resized.pixel_index(x, y);
                    for (int c = 0; c < channels(); ++c)
                        resized.data_[di + c] = data_[si + c];
                }
            }
        }
        *this = std::move(resized);
    }

    // ---- Format conversion ----
    void convert(ImageFormat newFormat) {
        if (newFormat == format_) return;
        Image converted(width_, height_, newFormat);
        float pixel[4];
        for (int y = 0; y < height_; ++y) {
            for (int x = 0; x < width_; ++x) {
                get_pixel(x, y, pixel);
                std::uint8_t r = static_cast<std::uint8_t>(pixel[0] * 255.0f);
                std::uint8_t g = static_cast<std::uint8_t>(pixel[1] * 255.0f);
                std::uint8_t b = static_cast<std::uint8_t>(pixel[2] * 255.0f);
                std::uint8_t a = static_cast<std::uint8_t>(pixel[3] * 255.0f);
                if (newFormat == ImageFormat::L8) {
                    // Rec. 601 luma.
                    int l = static_cast<int>(0.299f * r + 0.587f * g + 0.114f * b);
                    converted.put_pixel(x, y, static_cast<std::uint8_t>(l), 0, 0, 255);
                } else {
                    converted.put_pixel(x, y, r, g, b, a);
                }
            }
        }
        *this = std::move(converted);
    }

    // ---- Scale (multiply all channels by a factor) ----
    void scale_channels(float scale) {
        for (std::size_t i = 0; i < data_.size(); ++i) {
            float v = data_[i] * scale;
            data_[i] = static_cast<std::uint8_t>(
                std::max(0.0f, std::min(255.0f, v)));
        }
    }

private:
    int width_ = 0;
    int height_ = 0;
    ImageFormat format_ = ImageFormat::RGBA8;
    std::vector<std::uint8_t> data_;

    std::size_t pixel_index(int x, int y) const {
        return (static_cast<std::size_t>(y) * width_ + x) * channels();
    }

    void resize_data() {
        data_.resize(static_cast<std::size_t>(width_) * height_ *
                     channels());
    }
};

} // namespace fm
