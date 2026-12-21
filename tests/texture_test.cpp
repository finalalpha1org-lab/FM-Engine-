// ============================================================================
// FM Engine — Texture Resource Manager Test (Step 27a)
// ----------------------------------------------------------------------------
// Tests the Texture/TextureManager resource abstraction: creation from
// raw dimensions, loading from images, caching, sampler creation,
// resize, unload, and stats. Uses the NullBackend RHIDevice (no GPU
// required — it creates null resources that still track metadata).
// ============================================================================

#include "rhi/null/NullBackend.h"
#include "rendering/Texture.h"
#include "asset/ImageLoader.h"
#include "core/Image.h"

#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

static void test_texture_create_raw() {
    SECTION("Texture: Create Raw");
    fm::nullrhi::NullBackend device;
    fm::Texture tex = fm::Texture::create(device, 64, 128,
                                          fm::RHITextureFormat::RGBA8,
                                          fm::TextureFilter::Linear,
                                          fm::TextureWrap::Clamp);
    CHECK(tex.isValid(), "Texture created and valid");
    CHECK(tex.width() == 64, "Texture width = 64");
    CHECK(tex.height() == 128, "Texture height = 128");
    CHECK(tex.format() == fm::RHITextureFormat::RGBA8, "Texture format = RGBA8");
    CHECK(tex.filter() == fm::TextureFilter::Linear, "Texture filter = Linear");
    CHECK(tex.wrap() == fm::TextureWrap::Clamp, "Texture wrap = Clamp");
    CHECK(tex.texture() != nullptr, "Texture has RHITexture");
    CHECK(tex.sampler() != nullptr, "Texture has RHISampler");
}

static void test_texture_upload() {
    SECTION("Texture: Upload");
    fm::nullrhi::NullBackend device;
    fm::Texture tex = fm::Texture::create(device, 2, 2,
                                          fm::RHITextureFormat::RGBA8);
    CHECK(tex.isValid(), "Texture created for upload");

    // Upload 16 bytes (2x2 RGBA).
    std::uint8_t pixels[16] = {255, 0, 0, 255, 0, 255, 0, 255,
                               0, 0, 255, 255, 255, 255, 0, 255};
    tex.upload(pixels, 16);
    CHECK(true, "Upload does not crash");
}

static void test_texture_from_image() {
    SECTION("Texture: From Image");
    fm::nullrhi::NullBackend device;

    // Create a 4x4 RGBA image.
    fm::Image image(4, 4, fm::ImageFormat::RGBA8);
    std::uint8_t* pixels = image.data();
    for (int i = 0; i < 4 * 4 * 4; ++i) {
        pixels[i] = static_cast<std::uint8_t>(i);
    }

    fm::Texture tex = fm::Texture::fromImage(device, image);
    CHECK(tex.isValid(), "Texture from image is valid");
    CHECK(tex.width() == 4, "Texture width matches image (4)");
    CHECK(tex.height() == 4, "Texture height matches image (4)");
}

static void test_texture_resize() {
    SECTION("Texture: Resize");
    fm::nullrhi::NullBackend device;
    fm::Texture tex = fm::Texture::create(device, 16, 16,
                                          fm::RHITextureFormat::RGBA8);
    CHECK(tex.isValid(), "Texture created for resize");

    tex.resize(device, 32, 64);
    CHECK(tex.isValid(), "Texture still valid after resize");
    CHECK(tex.width() == 32, "Resized width = 32");
    CHECK(tex.height() == 64, "Resized height = 64");
}

static void test_texture_default_values() {
    SECTION("Texture: Default Values");
    fm::Texture tex;
    CHECK(!tex.isValid(), "Default texture is invalid");
    CHECK(tex.width() == 0, "Default width = 0");
    CHECK(tex.height() == 0, "Default height = 0");
    CHECK(tex.texture() == nullptr, "Default texture has no RHITexture");
    CHECK(tex.sampler() == nullptr, "Default texture has no sampler");
}

// ---- TextureManager ----

static void test_manager_create_raw() {
    SECTION("TextureManager: Create Raw");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    fm::Texture tex = mgr.createRaw("raw1", 64, 64);
    CHECK(tex.isValid(), "Manager createRaw returns valid texture");
    CHECK(mgr.has("raw1"), "Manager has raw1 in cache");
    CHECK(mgr.count() == 1, "Manager count = 1");
}

static void test_manager_create_from_image() {
    SECTION("TextureManager: Create From Image");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    fm::Image image(8, 8, fm::ImageFormat::RGBA8);
    std::uint8_t* pixels = image.data();
    for (int i = 0; i < 8 * 8 * 4; ++i) pixels[i] = 255;

    fm::Texture tex = mgr.createFromImage("img1", image);
    CHECK(tex.isValid(), "Manager createFromImage returns valid texture");
    CHECK(mgr.has("img1"), "Manager has img1 in cache");
    CHECK(tex.width() == 8, "Texture width = 8");
    CHECK(tex.height() == 8, "Texture height = 8");
}

static void test_manager_cache_hit() {
    SECTION("TextureManager: Cache Hit");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    mgr.createRaw("cached", 10, 10);
    CHECK(mgr.count() == 1, "Count = 1 after first create");

    // Creating the same name again should return the cached texture.
    fm::Texture tex = mgr.createRaw("cached", 20, 20);
    CHECK(mgr.count() == 1, "Count still = 1 (cache hit, no new entry)");
    CHECK(tex.isValid(), "Cached texture is valid");
    CHECK(tex.width() == 10, "Cached texture has original dimensions (10)");
}

static void test_manager_get() {
    SECTION("TextureManager: Get");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    mgr.createRaw("get1", 12, 12);

    fm::Texture tex = mgr.get("get1");
    CHECK(tex.isValid(), "get returns valid texture");
    CHECK(tex.width() == 12, "get texture width = 12");

    fm::Texture missing = mgr.get("nonexistent");
    CHECK(!missing.isValid(), "get nonexistent returns invalid texture");
}

static void test_manager_get_mutable() {
    SECTION("TextureManager: Get Mutable");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    mgr.createRaw("mut1", 8, 8);
    fm::Texture& tex = mgr.getMutable("mut1");
    CHECK(tex.isValid(), "getMutable returns valid texture");

    // Resize via mutable reference.
    tex.resize(device, 16, 16);
    CHECK(tex.width() == 16, "Resized via getMutable: width = 16");
}

static void test_manager_unload() {
    SECTION("TextureManager: Unload");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    mgr.createRaw("del1", 8, 8);
    mgr.createRaw("del2", 8, 8);
    CHECK(mgr.count() == 2, "Count = 2 before unload");

    mgr.unload("del1");
    CHECK(mgr.count() == 1, "Count = 1 after unload");
    CHECK(!mgr.has("del1"), "del1 no longer cached");
    CHECK(mgr.has("del2"), "del2 still cached");

    // Unloading nonexistent is safe.
    mgr.unload("nonexistent");
    CHECK(mgr.count() == 1, "Unloading nonexistent does nothing");
}

static void test_manager_clear() {
    SECTION("TextureManager: Clear");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    mgr.createRaw("a", 8, 8);
    mgr.createRaw("b", 8, 8);
    mgr.createRaw("c", 8, 8);
    CHECK(mgr.count() == 3, "Count = 3 before clear");

    mgr.clear();
    CHECK(mgr.count() == 0, "Count = 0 after clear");
}

static void test_manager_list_names() {
    SECTION("TextureManager: List Names");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    mgr.createRaw("zeta", 8, 8);
    mgr.createRaw("alpha", 8, 8);
    mgr.createRaw("mid", 8, 8);

    auto names = mgr.listNames();
    CHECK(names.size() == 3, "List names returns 3 names");
    // Sorted alphabetically.
    CHECK(names[0] == "alpha", "First name is alpha (sorted)");
    CHECK(names[2] == "zeta", "Last name is zeta (sorted)");
}

static void test_manager_create_sampler() {
    SECTION("TextureManager: Create Sampler");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    auto sampler = mgr.createSampler(fm::TextureFilter::Nearest,
                                     fm::TextureWrap::Repeat);
    CHECK(sampler != nullptr, "createSampler returns non-null");
    CHECK(sampler->isValid(), "Sampler is valid");
}

static void test_manager_stats() {
    SECTION("TextureManager: Stats");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    CHECK(mgr.stats().textureCount == 0, "Stats: 0 textures initially");

    mgr.createRaw("s1", 64, 64);
    mgr.createRaw("s2", 128, 128);

    auto s = mgr.stats();
    CHECK(s.textureCount == 2, "Stats: 2 textures");
    CHECK(s.totalPixels == 64 * 64 + 128 * 128, "Stats: total pixels correct");
}

static void test_manager_load_from_memory() {
    SECTION("TextureManager: Load From Memory");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    // Create a minimal PNG in memory (just test the path).
    // We'll use a raw RGBA buffer with a fake name.
    std::uint8_t rawData[4 * 4 * 4] = {0};
    fm::Texture tex = mgr.loadFromMemory("mem1", rawData, sizeof(rawData));
    // The image loader will try to decode — if it fails, texture is invalid.
    // That's fine; we're testing the path doesn't crash.
    // (With valid PNG data it would succeed; with garbage it returns empty.)
    CHECK(true, "loadFromMemory path executes without crash");
}

static void test_manager_load_from_file() {
    SECTION("TextureManager: Load From File");
    fm::nullrhi::NullBackend device;
    fm::TextureManager mgr(device);

    // Loading a nonexistent file should return invalid texture.
    fm::Texture tex = mgr.loadFromFile("/nonexistent/path.png");
    CHECK(!tex.isValid(), "Loading nonexistent file returns invalid texture");
    CHECK(mgr.count() == 0, "Count = 0 after failed file load");
}

static void test_texture_filter_wrap_modes() {
    SECTION("Texture: Filter/Wrap Modes");
    fm::nullrhi::NullBackend device;

    fm::Texture linear = fm::Texture::create(device, 8, 8,
        fm::RHITextureFormat::RGBA8, fm::TextureFilter::Linear,
        fm::TextureWrap::Repeat);
    CHECK(linear.filter() == fm::TextureFilter::Linear, "Linear filter set");
    CHECK(linear.wrap() == fm::TextureWrap::Repeat, "Repeat wrap set");

    fm::Texture nearest = fm::Texture::create(device, 8, 8,
        fm::RHITextureFormat::RGBA8, fm::TextureFilter::Nearest,
        fm::TextureWrap::Mirror);
    CHECK(nearest.filter() == fm::TextureFilter::Nearest, "Nearest filter set");
    CHECK(nearest.wrap() == fm::TextureWrap::Mirror, "Mirror wrap set");
}

int main() {
    std::printf("=== Texture Resource Manager Step 27a ===\n");

    test_texture_create_raw();
    test_texture_upload();
    test_texture_from_image();
    test_texture_resize();
    test_texture_default_values();
    test_manager_create_raw();
    test_manager_create_from_image();
    test_manager_cache_hit();
    test_manager_get();
    test_manager_get_mutable();
    test_manager_unload();
    test_manager_clear();
    test_manager_list_names();
    test_manager_create_sampler();
    test_manager_stats();
    test_manager_load_from_memory();
    test_manager_load_from_file();
    test_texture_filter_wrap_modes();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
