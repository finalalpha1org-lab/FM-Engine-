// FM Engine — Step 26c: RHI Texture Upload tests.
//
// Covers:
//   RHITextureFormat enum: RGBA8, RGB8, R8, Depth24Plus
//   RHITexture contract: isValid, width, height, format, upload
//   RHISampler contract: isValid
//   RHIDevice: createTexture, createSampler
//   RHICommandList: setTexture, setSampler
//   TextureUpload: mapFormat, rhiBytesPerPixel, uploadTexture,
//                  createSampler helper
//   Format conversion: RGB8 → RGBA8 (alpha=255), R8 direct, RGBA8 direct
//   Mock RHI device: full texture-upload → bind → draw pipeline

#include "rhi/RHI.h"
#include "shared/Texture.h"
#include "shared/TextureUpload.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <vector>

using namespace fm;

// ============================================================
// Mock RHI implementation for contract testing
// ============================================================

struct MockTexture : public RHITexture {
    std::vector<std::uint8_t> pixels;
    int texWidth = 0;
    int texHeight = 0;
    RHITextureFormat texFormat = RHITextureFormat::RGBA8;
    bool uploaded = false;
    std::size_t uploadSize = 0;
    std::size_t uploadOffset = 0;

    MockTexture(int w, int h, RHITextureFormat fmt)
        : texWidth(w), texHeight(h), texFormat(fmt) {
        std::size_t bpp = 4; // default
        switch (fmt) {
            case RHITextureFormat::RGBA8: bpp = 4; break;
            case RHITextureFormat::RGB8:  bpp = 3; break;
            case RHITextureFormat::R8:    bpp = 1; break;
            case RHITextureFormat::Depth24Plus: bpp = 4; break;
        }
        pixels.resize(static_cast<std::size_t>(w) * h * bpp, 0);
    }

    bool isValid() const override { return true; }
    int width() const override { return texWidth; }
    int height() const override { return texHeight; }
    RHITextureFormat format() const override { return texFormat; }
    void upload(const void* data, std::size_t size,
                std::size_t offset = 0) override {
        if (!data || size == 0 || offset + size > pixels.size())
            return;
        std::memcpy(pixels.data() + offset, data, size);
        uploaded = true;
        uploadSize = size;
        uploadOffset = offset;
    }
};

struct MockSampler : public RHISampler {
    bool isValid() const override { return true; }
};

struct MockShader : public RShader {
    bool isValid() const override { return true; }
};

struct MockPipeline : public RHIPipeline {
    bool isValid() const override { return true; }
    bool isComputePipeline() const override { return isComputePipeline_; }
    void setViewProjection(const Mat4&) override {}
    void setMaterial(const Material&) override {}
    void setLighting(const SceneLights&) override {}
    void setPostProcessParams(const PostProcessParams&) override {}
    bool isComputePipeline_ = false;
};

struct MockCommandList : public RHICommandList {
    RHITexture* boundTexture = nullptr;
    std::uint32_t textureSlot = 0;
    RHISampler* boundSampler = nullptr;
    std::uint32_t samplerSlot = 0;

    void begin() override {}
    void end() override {}
    void setClearColor(const Vec4&) override {}
    void setViewport(float, float, float, float) override {}
    void setScissor(int, int, int, int) override {}
    void setRenderTarget(RHIRenderTarget*) override {}
    void setPipeline(RHIPipeline*) override {}
    void setVertexBuffer(RHIBuffer*, std::uint32_t) override {}
    void setIndexBuffer(RHIBuffer*, std::uint32_t) override {}
    void setTexture(RHITexture* texture, std::uint32_t slot = 0) override {
        boundTexture = texture;
        textureSlot = slot;
    }
    void setSampler(RHISampler* sampler, std::uint32_t slot = 0) override {
        boundSampler = sampler;
        samplerSlot = slot;
    }
    void setComputeBuffer(RHIBuffer*, std::uint32_t) override {}
    void setComputeTexture(RHITexture*, std::uint32_t) override {}
    void draw(std::uint32_t, std::uint32_t = 1) override {}
    void drawIndexed(std::uint32_t, std::uint32_t = 1,
                     std::uint32_t = 0, std::int32_t = 0) override {}
    void dispatch(std::uint32_t, std::uint32_t = 1, std::uint32_t = 1) override {}
};

struct MockBuffer : public RHIBuffer {
    std::vector<std::uint8_t> data;
    MockBuffer(std::size_t size) : data(size, 0) {}
    void upload(const void* src, std::size_t size,
                std::size_t offset = 0) override {
        if (!src || size == 0 || offset + size > data.size())
            return;
        std::memcpy(data.data() + offset, src, size);
    }
    std::size_t size() const override { return data.size(); }
    void* map() override { return data.data(); }
    void unmap() override {}
};

struct MockDevice : public RHIDevice {
    std::vector<std::unique_ptr<RHITexture>> textures;
    std::vector<std::unique_ptr<RHISampler>> samplers;
    std::vector<std::unique_ptr<RHIBuffer>> buffers;
    std::vector<std::unique_ptr<RHIPipeline>> pipelines;
    std::vector<std::unique_ptr<RHICommandList>> commandLists;
    std::size_t textureCreateCount = 0;
    std::size_t samplerCreateCount = 0;

    std::unique_ptr<RHIBuffer> createBuffer(std::size_t size) override {
        auto buf = std::make_unique<MockBuffer>(size);
        buffers.push_back(std::move(buf));
        return std::move(buffers.back());
    }

    std::unique_ptr<RShader> createShader() override {
        return std::make_unique<MockShader>();
    }

    std::unique_ptr<RHIPipeline> createPipeline() override {
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createMeshPipeline(
        const VertexFormat&) override {
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIRenderTarget> createRenderTarget(
        int, int, const GBufferLayout&) override {
        return nullptr;
    }

    std::unique_ptr<RHIPipeline> createGBufferPipeline(
        const VertexFormat&) override {
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createLightingPipeline() override {
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createPostProcessPipeline() override {
        auto p = std::make_unique<MockPipeline>();
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIPipeline> createComputePipeline() override {
        auto p = std::make_unique<MockPipeline>();
        p->isComputePipeline_ = true;
        pipelines.push_back(std::move(p));
        return std::move(pipelines.back());
    }

    std::unique_ptr<RHIRenderTarget> createColorRenderTarget(
        int, int, RHITextureFormat, bool) override {
        return nullptr;
    }

    std::unique_ptr<RHICommandList> createCommandList() override {
        auto cmd = std::make_unique<MockCommandList>();
        commandLists.push_back(std::move(cmd));
        return std::move(commandLists.back());
    }

    std::unique_ptr<RHITexture> createTexture(int width, int height,
                                              RHITextureFormat format) override {
        ++textureCreateCount;
        auto tex = std::make_unique<MockTexture>(width, height, format);
        textures.push_back(std::move(tex));
        return std::move(textures.back());
    }

    std::unique_ptr<RHISampler> createSampler() override {
        ++samplerCreateCount;
        auto samp = std::make_unique<MockSampler>();
        samplers.push_back(std::move(samp));
        return std::move(samplers.back());
    }
};

// ============================================================
// RHITextureFormat enum
// ============================================================

static void test_texture_format_values() {
    assert(static_cast<int>(RHITextureFormat::RGBA8) == 0);
    assert(static_cast<int>(RHITextureFormat::RGB8) == 1);
    assert(static_cast<int>(RHITextureFormat::R8) == 2);
    assert(static_cast<int>(RHITextureFormat::Depth24Plus) == 3);
    std::cout << "  [PASS] test_texture_format_values\n";
}

// ============================================================
// TextureUpload: mapFormat
// ============================================================

static void test_map_format_rgba8() {
    assert(texupload::mapFormat(TextureFormat::RGBA8) ==
           RHITextureFormat::RGBA8);
    std::cout << "  [PASS] test_map_format_rgba8\n";
}

static void test_map_format_rgb8() {
    // RGB8 maps to RGBA8 (expanded with alpha=255)
    assert(texupload::mapFormat(TextureFormat::RGB8) ==
           RHITextureFormat::RGBA8);
    std::cout << "  [PASS] test_map_format_rgb8\n";
}

static void test_map_format_r8() {
    assert(texupload::mapFormat(TextureFormat::R8) ==
           RHITextureFormat::R8);
    std::cout << "  [PASS] test_map_format_r8\n";
}

static void test_rhi_bytes_per_pixel() {
    assert(texupload::rhiBytesPerPixel(RHITextureFormat::RGBA8) == 4);
    assert(texupload::rhiBytesPerPixel(RHITextureFormat::RGB8) == 3);
    assert(texupload::rhiBytesPerPixel(RHITextureFormat::R8) == 1);
    assert(texupload::rhiBytesPerPixel(RHITextureFormat::Depth24Plus) == 4);
    std::cout << "  [PASS] test_rhi_bytes_per_pixel\n";
}

// ============================================================
// Mock device: createTexture
// ============================================================

static void test_create_texture_rgba8() {
    MockDevice device;
    auto tex = device.createTexture(256, 256, RHITextureFormat::RGBA8);
    assert(tex != nullptr);
    assert(tex->isValid());
    assert(tex->width() == 256);
    assert(tex->height() == 256);
    assert(tex->format() == RHITextureFormat::RGBA8);
    assert(device.textureCreateCount == 1);
    std::cout << "  [PASS] test_create_texture_rgba8\n";
}

static void test_create_texture_r8() {
    MockDevice device;
    auto tex = device.createTexture(128, 64, RHITextureFormat::R8);
    assert(tex != nullptr);
    assert(tex->isValid());
    assert(tex->width() == 128);
    assert(tex->height() == 64);
    assert(tex->format() == RHITextureFormat::R8);
    std::cout << "  [PASS] test_create_texture_r8\n";
}

static void test_create_texture_depth() {
    MockDevice device;
    auto tex = device.createTexture(1024, 1024, RHITextureFormat::Depth24Plus);
    assert(tex != nullptr);
    assert(tex->isValid());
    assert(tex->width() == 1024);
    assert(tex->height() == 1024);
    assert(tex->format() == RHITextureFormat::Depth24Plus);
    std::cout << "  [PASS] test_create_texture_depth\n";
}

// ============================================================
// Mock device: createSampler
// ============================================================

static void test_create_sampler() {
    MockDevice device;
    auto samp = device.createSampler();
    assert(samp != nullptr);
    assert(samp->isValid());
    assert(device.samplerCreateCount == 1);
    std::cout << "  [PASS] test_create_sampler\n";
}

// ============================================================
// RHITexture::upload (via mock)
// ============================================================

static void test_texture_upload_direct() {
    MockDevice device;
    auto tex = device.createTexture(2, 2, RHITextureFormat::RGBA8);
    assert(tex != nullptr);

    std::uint8_t data[16] = {255, 0, 0, 255,  0, 255, 0, 255,
                              0, 0, 255, 255, 255, 255, 0, 255};
    tex->upload(data, sizeof(data));

    auto* mockTex = dynamic_cast<MockTexture*>(tex.get());
    assert(mockTex != nullptr);
    assert(mockTex->uploaded);
    assert(mockTex->uploadSize == 16);
    assert(mockTex->uploadOffset == 0);
    assert(mockTex->pixels[0] == 255);  // first pixel R

    std::cout << "  [PASS] test_texture_upload_direct\n";
}

static void test_texture_upload_null_data() {
    MockDevice device;
    auto tex = device.createTexture(4, 4, RHITextureFormat::RGBA8);
    tex->upload(nullptr, 64, 0);  // should not crash
    tex->upload(nullptr, 0, 0);   // should not crash
    std::cout << "  [PASS] test_texture_upload_null_data\n";
}

static void test_texture_upload_overflow() {
    MockDevice device;
    auto tex = device.createTexture(2, 2, RHITextureFormat::RGBA8);  // 16 bytes
    std::uint8_t data[32] = {0};
    tex->upload(data, sizeof(data));  // too big, should not crash or overflow
    auto* mockTex = dynamic_cast<MockTexture*>(tex.get());
    assert(!mockTex->uploaded);  // upload was rejected
    std::cout << "  [PASS] test_texture_upload_overflow\n";
}

// ============================================================
// uploadTexture: format conversion paths
// ============================================================

static Texture make_rgba_texture() {
    Texture tex;
    tex.width = 2;
    tex.height = 2;
    tex.format = TextureFormat::RGBA8;
    tex.pixels = {255, 0, 0, 255,   0, 255, 0, 255,
                  0, 0, 255, 255,   255, 255, 0, 255};
    return tex;
}

static Texture make_rgb_texture() {
    Texture tex;
    tex.width = 2;
    tex.height = 2;
    tex.format = TextureFormat::RGB8;
    tex.pixels = {255, 0, 0,   0, 255, 0,   0, 0, 255,   255, 255, 0};
    return tex;
}

static Texture make_r8_texture() {
    Texture tex;
    tex.width = 4;
    tex.height = 1;
    tex.format = TextureFormat::R8;
    tex.pixels = {128, 64, 255, 0};
    return tex;
}

static void test_upload_texture_rgba8_direct() {
    MockDevice device;
    Texture tex = make_rgba_texture();

    RHITexture* rhiTex = texupload::uploadTexture(device, tex);
    assert(rhiTex != nullptr);
    assert(rhiTex->isValid());
    assert(rhiTex->width() == 2);
    assert(rhiTex->height() == 2);
    assert(rhiTex->format() == RHITextureFormat::RGBA8);

    auto* mockTex = dynamic_cast<MockTexture*>(rhiTex);
    assert(mockTex != nullptr);
    assert(mockTex->uploaded);
    assert(mockTex->pixels.size() == 16);
    // First pixel: R=255, G=0, B=0, A=255
    assert(mockTex->pixels[0] == 255);
    assert(mockTex->pixels[3] == 255);

    delete rhiTex;
    std::cout << "  [PASS] test_upload_texture_rgba8_direct\n";
}

static void test_upload_texture_rgb8_to_rgba8() {
    MockDevice device;
    Texture tex = make_rgb_texture();

    RHITexture* rhiTex = texupload::uploadTexture(device, tex);
    assert(rhiTex != nullptr);
    assert(rhiTex->isValid());
    assert(rhiTex->width() == 2);
    assert(rhiTex->height() == 2);
    assert(rhiTex->format() == RHITextureFormat::RGBA8);

    auto* mockTex = dynamic_cast<MockTexture*>(rhiTex);
    assert(mockTex != nullptr);
    assert(mockTex->uploaded);
    // 4 pixels × 4 bytes = 16 bytes uploaded
    assert(mockTex->uploadSize == 16);
    // First pixel: R=255, G=0, B=0, A=255 (alpha was added)
    assert(mockTex->pixels[0] == 255);  // R
    assert(mockTex->pixels[1] == 0);    // G
    assert(mockTex->pixels[2] == 0);    // B
    assert(mockTex->pixels[3] == 255);  // A (added)
    // Second pixel: R=0, G=255, B=0, A=255
    assert(mockTex->pixels[4] == 0);
    assert(mockTex->pixels[5] == 255);
    assert(mockTex->pixels[6] == 0);
    assert(mockTex->pixels[7] == 255);

    delete rhiTex;
    std::cout << "  [PASS] test_upload_texture_rgb8_to_rgba8\n";
}

static void test_upload_texture_r8_direct() {
    MockDevice device;
    Texture tex = make_r8_texture();

    RHITexture* rhiTex = texupload::uploadTexture(device, tex);
    assert(rhiTex != nullptr);
    assert(rhiTex->isValid());
    assert(rhiTex->width() == 4);
    assert(rhiTex->height() == 1);
    assert(rhiTex->format() == RHITextureFormat::R8);

    auto* mockTex = dynamic_cast<MockTexture*>(rhiTex);
    assert(mockTex != nullptr);
    assert(mockTex->uploaded);
    assert(mockTex->pixels.size() == 4);
    assert(mockTex->pixels[0] == 128);
    assert(mockTex->pixels[1] == 64);
    assert(mockTex->pixels[2] == 255);
    assert(mockTex->pixels[3] == 0);

    delete rhiTex;
    std::cout << "  [PASS] test_upload_texture_r8_direct\n";
}

static void test_upload_texture_invalid() {
    MockDevice device;
    Texture tex;  // invalid: no dimensions
    RHITexture* rhiTex = texupload::uploadTexture(device, tex);
    assert(rhiTex == nullptr);
    assert(device.textureCreateCount == 0);
    std::cout << "  [PASS] test_upload_texture_invalid\n";
}

// ============================================================
// createSampler helper
// ============================================================

static void test_create_sampler_helper() {
    MockDevice device;
    RHISampler* samp = texupload::createSampler(device);
    assert(samp != nullptr);
    assert(samp->isValid());
    assert(device.samplerCreateCount == 1);
    delete samp;
    std::cout << "  [PASS] test_create_sampler_helper\n";
}

// ============================================================
// CommandList: setTexture / setSampler
// ============================================================

static void test_set_texture_and_sampler() {
    MockDevice device;
    auto tex = device.createTexture(8, 8, RHITextureFormat::RGBA8);
    auto samp = device.createSampler();
    auto cmd = device.createCommandList();
    assert(tex != nullptr && samp != nullptr && cmd != nullptr);

    auto* mockCmd = dynamic_cast<MockCommandList*>(cmd.get());
    assert(mockCmd != nullptr);

    cmd->setTexture(tex.get(), 0);
    cmd->setSampler(samp.get(), 1);

    assert(mockCmd->boundTexture == tex.get());
    assert(mockCmd->textureSlot == 0);
    assert(mockCmd->boundSampler == samp.get());
    assert(mockCmd->samplerSlot == 1);

    std::cout << "  [PASS] test_set_texture_and_sampler\n";
}

static void test_set_texture_null() {
    MockDevice device;
    auto cmd = device.createCommandList();
    auto* mockCmd = dynamic_cast<MockCommandList*>(cmd.get());
    assert(mockCmd != nullptr);

    cmd->setTexture(nullptr, 0);
    cmd->setSampler(nullptr, 0);
    assert(mockCmd->boundTexture == nullptr);
    assert(mockCmd->boundSampler == nullptr);

    std::cout << "  [PASS] test_set_texture_null\n";
}

// ============================================================
// Integration: full texture → upload → bind pipeline
// ============================================================

static void test_full_texture_upload_pipeline() {
    MockDevice device;

    // 1. Create texture and sampler
    auto tex = device.createTexture(64, 64, RHITextureFormat::RGBA8);
    auto samp = device.createSampler();
    assert(tex != nullptr && samp != nullptr);

    // 2. Upload pixel data
    std::uint8_t pixels[64 * 64 * 4];
    for (std::size_t i = 0; i < sizeof(pixels); ++i)
        pixels[i] = static_cast<std::uint8_t>(i);
    tex->upload(pixels, sizeof(pixels));

    auto* mockTex = dynamic_cast<MockTexture*>(tex.get());
    assert(mockTex != nullptr);
    assert(mockTex->uploaded);
    assert(mockTex->pixels[0] == 0);
    assert(mockTex->pixels[3] == 3);

    // 3. Create command list, bind texture + sampler
    auto cmd = device.createCommandList();
    auto* mockCmd = dynamic_cast<MockCommandList*>(cmd.get());
    assert(mockCmd != nullptr);

    cmd->setTexture(tex.get(), 0);
    cmd->setSampler(samp.get(), 0);
    assert(mockCmd->boundTexture == tex.get());
    assert(mockCmd->boundSampler == samp.get());

    std::cout << "  [PASS] test_full_texture_upload_pipeline\n";
}

static void test_upload_texture_from_bmp_data() {
    // Simulate a texture loaded from BMP (RGBA8, top-down)
    MockDevice device;

    Texture tex;
    tex.width = 3;
    tex.height = 2;
    tex.format = TextureFormat::RGBA8;
    tex.pixels = {
        255, 0, 0, 255,   0, 255, 0, 255,   0, 0, 255, 255,  // row 0
        255, 255, 0, 255, 255, 0, 255, 255,  0, 255, 0, 255   // row 1
    };

    RHITexture* rhiTex = texupload::uploadTexture(device, tex);
    assert(rhiTex != nullptr);
    assert(rhiTex->width() == 3);
    assert(rhiTex->height() == 2);

    auto* mockTex = dynamic_cast<MockTexture*>(rhiTex);
    assert(mockTex != nullptr);
    assert(mockTex->uploaded);
    assert(mockTex->pixels.size() == 24);

    // Check last pixel (0, 255, 0, 255)
    assert(mockTex->pixels[20] == 0);
    assert(mockTex->pixels[21] == 255);
    assert(mockTex->pixels[22] == 0);
    assert(mockTex->pixels[23] == 255);

    delete rhiTex;
    std::cout << "  [PASS] test_upload_texture_from_bmp_data\n";
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 26c: RHI Texture Upload Tests ===\n\n";

    // TextureFormat enum
    test_texture_format_values();

    // mapFormat + rhiBytesPerPixel
    test_map_format_rgba8();
    test_map_format_rgb8();
    test_map_format_r8();
    test_rhi_bytes_per_pixel();

    // createTexture
    test_create_texture_rgba8();
    test_create_texture_r8();
    test_create_texture_depth();

    // createSampler
    test_create_sampler();

    // Texture upload
    test_texture_upload_direct();
    test_texture_upload_null_data();
    test_texture_upload_overflow();

    // uploadTexture format conversion
    test_upload_texture_rgba8_direct();
    test_upload_texture_rgb8_to_rgba8();
    test_upload_texture_r8_direct();
    test_upload_texture_invalid();

    // createSampler helper
    test_create_sampler_helper();

    // CommandList setTexture/setSampler
    test_set_texture_and_sampler();
    test_set_texture_null();

    // Integration
    test_full_texture_upload_pipeline();
    test_upload_texture_from_bmp_data();

    std::cout << "\n=== All RHI Texture Upload tests passed! ===\n";
    return 0;
}
