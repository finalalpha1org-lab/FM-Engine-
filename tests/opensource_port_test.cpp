// opensource_port_test.cpp — Tests for open-source ports:
// ImageLoader (stb_image, MIT) and JSON (nlohmann/json concepts, MIT).

#include "asset/ImageLoader.h"
#include "core/Image.h"
#include "core/JSON.h"

#include <cstdio>
#include <cmath>
#include <vector>

static int g_pass = 0, g_fail = 0;

#define CHECK(cond) \
    do { \
        if (cond) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s (line %d)\n", #cond, __LINE__); } \
    } while (0)

#define CHECK_NEAR(a, b, eps) \
    do { \
        float _a = (a), _b = (b); \
        if (std::fabs(_a - _b) < (eps)) { ++g_pass; } \
        else { ++g_fail; \
            std::printf("  FAIL: %s ~= %s (got %f, expected %f, line %d)\n", \
                        #a, #b, _a, _b, __LINE__); } \
    } while (0)

// ---- Helper: build a minimal BMP file in memory ----
static std::vector<std::uint8_t> makeBMP(int width, int height, int bpp) {
    int bytesPerPixel = bpp / 8;
    int rowSize = ((width * bytesPerPixel + 3) / 4) * 4;
    int dataSize = rowSize * height;
    int fileSize = 54 + dataSize;

    std::vector<std::uint8_t> bmp(fileSize, 0);

    // BMP header.
    bmp[0] = 'B'; bmp[1] = 'M';
    // file size (LE)
    bmp[2] = fileSize & 0xFF; bmp[3] = (fileSize >> 8) & 0xFF;
    bmp[4] = (fileSize >> 16) & 0xFF; bmp[5] = (fileSize >> 24) & 0xFF;
    // reserved
    // data offset = 54
    bmp[10] = 54;
    // DIB header size = 40
    bmp[14] = 40;
    // width
    bmp[18] = width & 0xFF; bmp[19] = (width >> 8) & 0xFF;
    bmp[20] = (width >> 16) & 0xFF; bmp[21] = (width >> 24) & 0xFF;
    // height
    bmp[22] = height & 0xFF; bmp[23] = (height >> 8) & 0xFF;
    bmp[24] = (height >> 16) & 0xFF; bmp[25] = (height >> 24) & 0xFF;
    // planes = 1
    bmp[26] = 1;
    // bpp
    bmp[28] = bpp & 0xFF; bmp[29] = (bpp >> 8) & 0xFF;

    // Fill with a gradient (bottom-up in BMP).
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::size_t px = 54 + static_cast<std::size_t>(y) * rowSize +
                             static_cast<std::size_t>(x) * bytesPerPixel;
            // B, G, R (bottom-up, so y goes top to bottom in the file)
            // Use a red gradient.
            int srcY = height - 1 - y;  // BMP is bottom-up
            bmp[px] = 0;                 // B
            bmp[px + 1] = 0;             // G
            bmp[px + 2] = static_cast<std::uint8_t>((srcY * 255) / height);  // R
            if (bpp == 32) bmp[px + 3] = 255;  // A
        }
    }
    return bmp;
}

// ---- Helper: build a minimal TGA file in memory ----
static std::vector<std::uint8_t> makeTGA(int width, int height, int bpp) {
    int bytesPerPixel = bpp / 8;
    std::size_t dataSize = static_cast<std::size_t>(width) * height * bytesPerPixel;
    std::size_t fileSize = 18 + dataSize;

    std::vector<std::uint8_t> tga(fileSize, 0);

    tga[0] = 0;      // id length
    tga[1] = 0;      // color map type
    tga[2] = 2;      // image type (uncompressed color)
    // color map specs (unused)
    tga[8] = 0; tga[9] = 0;   // x origin
    tga[10] = 0; tga[11] = 0;  // y origin
    tga[12] = width & 0xFF; tga[13] = (width >> 8) & 0xFF;
    tga[14] = height & 0xFF; tga[15] = (height >> 8) & 0xFF;
    tga[16] = bpp;  // bpp
    tga[17] = 0x20; // top-down

    // Fill with a green gradient.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::size_t px = 18 + (static_cast<std::size_t>(y) * width + x) * bytesPerPixel;
            tga[px] = 0;       // B
            tga[px + 1] = static_cast<std::uint8_t>((x * 255) / width);  // G
            tga[px + 2] = 0;   // R
            if (bpp == 32) tga[px + 3] = 255;
        }
    }
    // TGA footer for format detection.
    const char footer[] = "TRUEVISION-XFILE.";
    tga.insert(tga.end(), footer, footer + 18);
    return tga;
}

// ---- Helper: build a minimal PNG file in memory ----
// Creates a 4x4 RGBA PNG with a simple pattern.
static std::vector<std::uint8_t> makePNG(int width, int height) {
    // We'll construct a minimal PNG with IDAT data.
    // First, build the uncompressed scanline data (with filter byte 0 = None).
    // Each scanline: 1 filter byte + width * 4 (RGBA) data.
    std::vector<std::uint8_t> raw;
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);  // filter: None
        for (int x = 0; x < width; ++x) {
            raw.push_back(static_cast<std::uint8_t>(x * 255 / width));  // R
            raw.push_back(static_cast<std::uint8_t>(y * 255 / height));  // G
            raw.push_back(128);  // B
            raw.push_back(255);  // A
        }
    }

    // Now we need to zlib-compress the raw data.
    // We'll use a very simple "stored" (uncompressed) deflate block.
    std::vector<std::uint8_t> zlib;
    // zlib header: CMF=0x78, CML=0x01 (deflate, 32K window, no dict)
    zlib.push_back(0x78);
    zlib.push_back(0x01);

    // Stored deflate blocks (max 65535 bytes each).
    std::size_t pos = 0;
    while (pos < raw.size()) {
        std::size_t chunk = std::min<std::size_t>(raw.size() - pos, 65535);
        // Block header: BFINAL=1 (last block), BTYPE=00 (stored).
        zlib.push_back((chunk == raw.size() - pos) ? 1 : 0);  // BFINAL + BTYPE=00
        // LEN (LE) — starts at byte 1 (byte 0 holds BFINAL+BTYPE bits)
        zlib.push_back(chunk & 0xFF);
        zlib.push_back((chunk >> 8) & 0xFF);
        // NLEN (LE) = ~LEN
        zlib.push_back((~chunk) & 0xFF);
        zlib.push_back(((~chunk) >> 8) & 0xFF);
        // Data
        for (std::size_t i = 0; i < chunk; ++i)
            zlib.push_back(raw[pos + i]);
        pos += chunk;
    }

    // Adler-32 checksum of the uncompressed data (RFC 1950).
    std::uint32_t a = 1, b = 0;
    for (std::uint8_t c : raw) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    std::uint32_t adler = (b << 16) | a;
    zlib.push_back((adler >> 24) & 0xFF);
    zlib.push_back((adler >> 16) & 0xFF);
    zlib.push_back((adler >> 8) & 0xFF);
    zlib.push_back(adler & 0xFF);

    // Now build the PNG file.
    std::vector<std::uint8_t> png;
    // Signature.
    const std::uint8_t sig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};
    png.insert(png.end(), sig, sig + 8);

    // Helper to add a chunk.
    auto addChunk = [&](const char* type, const std::uint8_t* data,
                        std::size_t len) {
        // Length (BE).
        png.push_back((len >> 24) & 0xFF);
        png.push_back((len >> 16) & 0xFF);
        png.push_back((len >> 8) & 0xFF);
        png.push_back(len & 0xFF);
        // Type.
        for (int i = 0; i < 4; ++i) png.push_back(static_cast<std::uint8_t>(type[i]));
        // Data.
        png.insert(png.end(), data, data + len);
        // CRC32 of type+data. The PNG driver verifies critical-chunk CRCs
        // (libpng behaviour), so the test file must carry real ones.
        std::uint32_t crc = fm::png::crc32(reinterpret_cast<const std::uint8_t*>(type), 4);
        if (len) crc = fm::png::crc32(data, len, crc);
        png.push_back((crc >> 24) & 0xFF); png.push_back((crc >> 16) & 0xFF);
        png.push_back((crc >> 8) & 0xFF); png.push_back(crc & 0xFF);
    };

    // IHDR.
    std::uint8_t ihdr[13];
    ihdr[0] = (width >> 24) & 0xFF; ihdr[1] = (width >> 16) & 0xFF;
    ihdr[2] = (width >> 8) & 0xFF; ihdr[3] = width & 0xFF;
    ihdr[4] = (height >> 24) & 0xFF; ihdr[5] = (height >> 16) & 0xFF;
    ihdr[6] = (height >> 8) & 0xFF; ihdr[7] = height & 0xFF;
    ihdr[8] = 8;   // bit depth
    ihdr[9] = 6;   // color type: RGBA
    ihdr[10] = 0;  // compression
    ihdr[11] = 0;  // filter
    ihdr[12] = 0;  // interlace
    addChunk("IHDR", ihdr, 13);

    // IDAT.
    addChunk("IDAT", zlib.data(), zlib.size());

    // IEND.
    addChunk("IEND", nullptr, 0);

    return png;
}

int main() {
    std::printf("=== Open Source Port Tests ===\n");

    // ===== ImageLoader — BMP =====
    std::printf("\n-- ImageLoader: BMP --\n");
    {
        auto bmp = makeBMP(4, 4, 24);
        fm::Image img;
        bool ok = fm::ImageLoader::loadMemory(bmp.data(), bmp.size(), img);
        CHECK(ok);
        CHECK(img.width() == 4);
        CHECK(img.height() == 4);
        CHECK(img.channels() == 3);
        // BMP is bottom-up. Image y=0 (top) reads file row 3 (R=0),
        // y=3 (bottom) reads file row 0 (R=191).
        CHECK_NEAR(img.get_pixel_r(0, 0), 0.0f, 1.0f);
        CHECK_NEAR(img.get_pixel_r(0, 3), 191.0f, 1.0f);
    }

    {
        auto bmp = makeBMP(2, 2, 32);
        fm::Image img;
        bool ok = fm::ImageLoader::loadMemory(bmp.data(), bmp.size(), img);
        CHECK(ok);
        CHECK(img.width() == 2);
        CHECK(img.height() == 2);
        CHECK(img.channels() == 4);
        CHECK(img.get_pixel_a(0, 0) == 255);
    }

    // ===== ImageLoader — TGA =====
    std::printf("\n-- ImageLoader: TGA --\n");
    {
        auto tga = makeTGA(4, 4, 24);
        fm::Image img;
        bool ok = fm::ImageLoader::loadMemory(tga.data(), tga.size(), img);
        CHECK(ok);
        CHECK(img.width() == 4);
        CHECK(img.height() == 4);
        CHECK(img.channels() == 3);
        // TGA is top-down (descriptor 0x20). G = x*255/width.
        CHECK_NEAR(img.get_pixel_g(0, 0), 0.0f, 1.0f);
        CHECK_NEAR(img.get_pixel_g(3, 0), 191.0f, 1.0f);
    }

    {
        auto tga = makeTGA(2, 2, 32);
        fm::Image img;
        bool ok = fm::ImageLoader::loadMemory(tga.data(), tga.size(), img);
        CHECK(ok);
        CHECK(img.channels() == 4);
        CHECK(img.get_pixel_a(0, 0) == 255);
    }

    // ===== ImageLoader — PNG =====
    std::printf("\n-- ImageLoader: PNG --\n");
    {
        auto png = makePNG(4, 4);
        fm::Image img;
        bool ok = fm::ImageLoader::loadMemory(png.data(), png.size(), img);
        CHECK(ok);
        CHECK(img.width() == 4);
        CHECK(img.height() == 4);
        CHECK(img.channels() == 4);
        // R = x*255/width, G = y*255/height, B=128, A=255.
        CHECK_NEAR(img.get_pixel_r(0, 0), 0.0f, 1.0f);
        CHECK_NEAR(img.get_pixel_r(3, 0), 191.0f, 1.0f);
        CHECK_NEAR(img.get_pixel_g(0, 0), 0.0f, 1.0f);
        CHECK_NEAR(img.get_pixel_g(0, 3), 191.0f, 1.0f);
        CHECK(img.get_pixel_b(0, 0) == 128);
        CHECK(img.get_pixel_a(0, 0) == 255);
    }

    {
        auto png = makePNG(8, 2);
        fm::Image img;
        bool ok = fm::ImageLoader::loadMemory(png.data(), png.size(), img);
        CHECK(ok);
        CHECK(img.width() == 8);
        CHECK(img.height() == 2);
        CHECK_NEAR(img.get_pixel_r(7, 0), 223.0f, 1.0f);
        CHECK_NEAR(img.get_pixel_g(0, 1), 127.0f, 1.0f);
    }

    // ===== ImageLoader — format detection =====
    std::printf("\n-- ImageLoader: Format Detection --\n");
    {
        // Unknown format.
        std::vector<std::uint8_t> fake = {0x00, 0x01, 0x02, 0x03, 0x04};
        fm::Image img;
        CHECK(!fm::ImageLoader::loadMemory(fake.data(), fake.size(), img));
    }
    {
        // Too small.
        std::vector<std::uint8_t> tiny = {0x00};
        fm::Image img;
        CHECK(!fm::ImageLoader::loadMemory(tiny.data(), tiny.size(), img));
    }
    {
        // Null data.
        fm::Image img;
        CHECK(!fm::ImageLoader::loadMemory(nullptr, 100, img));
    }

    // ===== JSON — Parsing =====
    std::printf("\n-- JSON: Parsing --\n");
    {
        fm::JSONValue v;
        std::string err;
        bool ok = fm::JSONValue::parse("null", v, &err);
        CHECK(ok);
        CHECK(v.is_null());
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("true", v);
        CHECK(ok);
        CHECK(v.is_bool());
        CHECK(v.as_bool() == true);
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("false", v);
        CHECK(ok);
        CHECK(v.is_bool());
        CHECK(v.as_bool() == false);
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("42", v);
        CHECK(ok);
        CHECK(v.is_number());
        CHECK(v.as_int() == 42);
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("-123", v);
        CHECK(ok);
        CHECK(v.as_int() == -123);
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("3.14", v);
        CHECK(ok);
        CHECK(v.is_number());
        CHECK_NEAR(v.as_double(), 3.14, 0.001);
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("1e5", v);
        CHECK(ok);
        CHECK_NEAR(v.as_double(), 100000.0, 1.0);
    }
    {
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("\"hello world\"", v);
        CHECK(ok);
        CHECK(v.is_string());
        CHECK(v.as_string() == "hello world");
    }
    {
        // Escaped string.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("\"line\\nbreak\"", v);
        CHECK(ok);
        CHECK(v.as_string() == "line\nbreak");
    }
    {
        // Unicode escape.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("\"\\u0041\\u0042\"", v);
        CHECK(ok);
        CHECK(v.as_string() == "AB");
    }
    {
        // Array.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("[1, 2, 3]", v);
        CHECK(ok);
        CHECK(v.is_array());
        CHECK(v.size() == 3);
        CHECK(v.as_array()[0].as_int() == 1);
        CHECK(v.as_array()[1].as_int() == 2);
        CHECK(v.as_array()[2].as_int() == 3);
    }
    {
        // Nested array.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("[[1,2],[3,4]]", v);
        CHECK(ok);
        CHECK(v.is_array());
        CHECK(v.as_array()[0].as_array()[1].as_int() == 2);
        CHECK(v.as_array()[1].as_array()[0].as_int() == 3);
    }
    {
        // Object.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("{\"name\":\"FM\",\"version\":1}", v);
        CHECK(ok);
        CHECK(v.is_object());
        CHECK(v.find("name") != nullptr);
        CHECK(v.find("name")->as_string() == "FM");
        CHECK(v.find("version")->as_int() == 1);
        CHECK(v.find("nonexistent") == nullptr);
    }
    {
        // Complex nested.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse(
            "{\"engine\":{\"name\":\"FM\",\"features\":[\"render\",\"physics\"]}}",
            v);
        CHECK(ok);
        CHECK(v.find("engine") != nullptr);
        CHECK(v.find("engine")->find("name")->as_string() == "FM");
        CHECK(v.find("engine")->find("features")->as_array()[1].as_string() == "physics");
    }
    {
        // Empty array and object.
        fm::JSONValue v;
        bool ok = fm::JSONValue::parse("[]", v);
        CHECK(ok);
        CHECK(v.is_array());
        CHECK(v.size() == 0);

        ok = fm::JSONValue::parse("{}", v);
        CHECK(ok);
        CHECK(v.is_object());
        CHECK(v.size() == 0);
    }

    // ===== JSON — Error handling =====
    std::printf("\n-- JSON: Error Handling --\n");
    {
        fm::JSONValue v;
        std::string err;
        CHECK(!fm::JSONValue::parse("{", v, &err));
        CHECK(!err.empty());
    }
    {
        fm::JSONValue v;
        std::string err;
        CHECK(!fm::JSONValue::parse("[1, 2", v, &err));
    }
    {
        fm::JSONValue v;
        std::string err;
        CHECK(!fm::JSONValue::parse("{\"key\":}", v, &err));
    }
    {
        fm::JSONValue v;
        std::string err;
        CHECK(!fm::JSONValue::parse("", v, &err));
    }

    // ===== JSON — Serialization =====
    std::printf("\n-- JSON: Serialization --\n");
    {
        fm::JSONValue v(42);
        CHECK(v.dump() == "42");
    }
    {
        fm::JSONValue v(true);
        CHECK(v.dump() == "true");
    }
    {
        fm::JSONValue v("hello");
        CHECK(v.dump() == "\"hello\"");
    }
    {
        fm::JSONValue v(fm::JSONValue(std::vector<fm::JSONValue>{}));
        v.push_back(fm::JSONValue(1));
        v.push_back(fm::JSONValue(2));
        v.push_back(fm::JSONValue(3));
        CHECK(v.dump() == "[1,2,3]");
    }
    {
        fm::JSONValue v;
        v.set("name", fm::JSONValue("FM"));
        v.set("version", fm::JSONValue(2));
        CHECK(v.dump() == "{\"name\":\"FM\",\"version\":2}");
    }
    {
        // Round-trip: parse then dump.
        fm::JSONValue v;
        fm::JSONValue::parse("{\"a\":[1,2,3],\"b\":\"test\"}", v);
        std::string dumped = v.dump();
        fm::JSONValue v2;
        bool ok = fm::JSONValue::parse(dumped, v2);
        CHECK(ok);
        CHECK(v2.find("a")->as_array()[2].as_int() == 3);
        CHECK(v2.find("b")->as_string() == "test");
    }
    {
        // Pretty print.
        fm::JSONValue v;
        fm::JSONValue::parse("{\"a\":1}", v);
        std::string pretty = v.dump(2);
        CHECK(pretty == "{\n  \"a\": 1\n}");
    }
    {
        // Set replaces existing key.
        fm::JSONValue v;
        v.set("x", fm::JSONValue(1));
        v.set("x", fm::JSONValue(99));
        CHECK(v.dump() == "{\"x\":99}");
    }
    {
        // Object member access with default.
        fm::JSONValue v;
        fm::JSONValue::parse("{\"a\":1}", v);
        CHECK(v.get<int>("a", 0) == 1);
        CHECK(v.get<int>("nonexistent", 42) == 42);
        CHECK(v.get<std::string>("a", "default") == "default");
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
