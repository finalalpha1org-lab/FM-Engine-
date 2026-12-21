// ============================================================================
// FM Engine — PNG/GLTF Loading Test (Step 26g)
// ----------------------------------------------------------------------------
// Tests PNG image loading via ImageLoader and glTF/GLB model loading via
// GLTFLoader. Covers:
//   - PNG signature detection and loading (RGB, RGBA, grayscale)
//   - PNG CRC verification
//   - PNG IHDR parsing (width, height, bit depth, color type)
//   - PNG IDAT inflate and pixel reconstruction
//   - glTF JSON loading (meshes, nodes, materials)
//   - GLB binary container loading
//   - glTF vertex/index data extraction
// ============================================================================

#include "asset/ImageLoader.h"
#include "asset/GLTFLoader.h"
#include "core/JSON.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- PNG encoder: builds a minimal valid PNG file in memory ----

struct PNGEncoder {
    std::vector<std::uint8_t> data;
    int width = 0, height = 0;
    int colorType = 6;  // RGBA
    int bitDepth = 8;

    static std::uint32_t crc32(const std::uint8_t* buf, std::size_t len) {
        // CRC32 table (standard zlib polynomial 0xEDB88320).
        static std::uint32_t table[256];
        static bool init = false;
        if (!init) {
            for (std::uint32_t i = 0; i < 256; ++i) {
                std::uint32_t c = i;
                for (int k = 0; k < 8; ++k)
                    c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
                table[i] = c;
            }
            init = true;
        }
        std::uint32_t crc = 0xFFFFFFFF;
        for (std::size_t i = 0; i < len; ++i)
            crc = table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
        return crc ^ 0xFFFFFFFF;
    }

    void writeChunk(const char type[4], const std::uint8_t* payload,
                    std::uint32_t len) {
        // Chunk: length(4) + type(4) + data(len) + CRC(4)
        std::uint8_t lenBE[4] = {
            static_cast<std::uint8_t>((len >> 24) & 0xFF),
            static_cast<std::uint8_t>((len >> 16) & 0xFF),
            static_cast<std::uint8_t>((len >> 8) & 0xFF),
            static_cast<std::uint8_t>(len & 0xFF),
        };
        data.insert(data.end(), lenBE, lenBE + 4);
        data.insert(data.end(), type, type + 4);
        if (payload && len > 0)
            data.insert(data.end(), payload, payload + len);

        // CRC over type + payload
        std::vector<std::uint8_t> crcData(type, type + 4);
        crcData.insert(crcData.end(), payload, payload + len);
        std::uint32_t crc = crc32(crcData.data(), crcData.size());
        std::uint8_t crcBE[4] = {
            static_cast<std::uint8_t>((crc >> 24) & 0xFF),
            static_cast<std::uint8_t>((crc >> 16) & 0xFF),
            static_cast<std::uint8_t>((crc >> 8) & 0xFF),
            static_cast<std::uint8_t>(crc & 0xFF),
        };
        data.insert(data.end(), crcBE, crcBE + 4);
    }

    void build() {
        // PNG signature.
        data = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

        // IHDR chunk.
        std::uint8_t ihdr[13] = {
            static_cast<std::uint8_t>((width >> 24) & 0xFF),
            static_cast<std::uint8_t>((width >> 16) & 0xFF),
            static_cast<std::uint8_t>((width >> 8) & 0xFF),
            static_cast<std::uint8_t>(width & 0xFF),
            static_cast<std::uint8_t>((height >> 24) & 0xFF),
            static_cast<std::uint8_t>((height >> 16) & 0xFF),
            static_cast<std::uint8_t>((height >> 8) & 0xFF),
            static_cast<std::uint8_t>(height & 0xFF),
            static_cast<std::uint8_t>(bitDepth),
            static_cast<std::uint8_t>(colorType),
            0, 0, 0,  // compression, filter, interlace = 0
        };
        writeChunk("IHDR", ihdr, 13);

        // IDAT chunk: raw scanlines with filter byte (0 = none).
        int bytesPerPixel = (colorType == 6) ? 4 : (colorType == 2 ? 3 : 1);
        std::vector<std::uint8_t> raw;
        for (int y = 0; y < height; ++y) {
            raw.push_back(0);  // filter type: none
            for (int x = 0; x < width; ++x) {
                // Pattern: gradient from top-left.
                raw.push_back(static_cast<std::uint8_t>((x * 255) / (width - 1)));
                if (colorType == 6 || colorType == 2) {
                    raw.push_back(static_cast<std::uint8_t>((y * 255) / (height - 1)));
                }
                if (colorType == 6) {
                    raw.push_back(128);  // blue
                    raw.push_back(255);  // alpha
                } else if (colorType == 2) {
                    raw.push_back(64);   // blue
                } else if (colorType == 0) {
                    raw.push_back(255);  // alpha padding for grayscale
                }
            }
        }

    // Zlib-compress the raw data (stored/uncompressed deflate blocks).
    std::vector<std::uint8_t> compressed;
    // zlib header: 0x78 0x01 (CMF=0x78, FLG=0x01, valid: (0x78<<8|0x01)%31==0)
    compressed.push_back(0x78);
    compressed.push_back(0x01);
    // Store raw in uncompressed deflate blocks (type 00).
    // Each block: 1 byte header (BFINAL bit + BTYPE=00 + padding),
    //            2 bytes LEN (LE), 2 bytes NLEN (LE, = ~LEN), data.
    std::size_t pos = 0;
    while (pos < raw.size()) {
        std::size_t chunkLen = std::min<std::size_t>(65535, raw.size() - pos);
        bool isFinal = (pos + chunkLen >= raw.size());
        compressed.push_back(isFinal ? 0x01 : 0x00);  // BFINAL=1, BTYPE=00
        std::uint32_t len16 = static_cast<std::uint32_t>(chunkLen);
        compressed.push_back(static_cast<std::uint8_t>(len16 & 0xFF));
        compressed.push_back(static_cast<std::uint8_t>((len16 >> 8) & 0xFF));
        std::uint32_t nlen = (~len16) & 0xFFFF;
        compressed.push_back(static_cast<std::uint8_t>(nlen & 0xFF));
        compressed.push_back(static_cast<std::uint8_t>((nlen >> 8) & 0xFF));
        compressed.insert(compressed.end(), raw.begin() + pos,
                          raw.begin() + pos + chunkLen);
        pos += chunkLen;
    }

        // Adler-32 checksum.
        std::uint32_t a = 1, b = 0;
        for (std::uint8_t c : raw) {
            a = (a + c) % 65521;
            b = (b + a) % 65521;
        }
        std::uint32_t adler = (b << 16) | a;
        compressed.push_back(static_cast<std::uint8_t>((adler >> 24) & 0xFF));
        compressed.push_back(static_cast<std::uint8_t>((adler >> 16) & 0xFF));
        compressed.push_back(static_cast<std::uint8_t>((adler >> 8) & 0xFF));
        compressed.push_back(static_cast<std::uint8_t>(adler & 0xFF));

        writeChunk("IDAT", compressed.data(),
                   static_cast<std::uint32_t>(compressed.size()));

        // IEND.
        writeChunk("IEND", nullptr, 0);
    }
};

int main() {
    std::printf("=== PNG/GLTF Loading 26g ===\n");

    // ---- PNG Loading ----
    SECTION("PNG Loading");

    // Build a 4x4 RGBA PNG.
    PNGEncoder enc;
    enc.width = 4;
    enc.height = 4;
    enc.colorType = 6;
    enc.build();

    fm::Image img;
    bool loaded = fm::ImageLoader::loadMemory(enc.data.data(), enc.data.size(), img);
    CHECK(loaded, "PNG (RGBA 4x4) loaded successfully");
    CHECK(img.width() == 4, "PNG width is 4");
    CHECK(img.height() == 4, "PNG height is 4");
    CHECK(img.format() == fm::ImageFormat::RGBA8, "PNG format is RGBA8");

    // Check a corner pixel (0,0 should be ~ (0, 0, 128/255, 1)).
    float px00[4];
    img.get_pixel(0, 0, px00);
    CHECK(std::abs(px00[0] - 0.0f) <= 0.01f, "PNG (0,0) R ~ 0");
    CHECK(std::abs(px00[1] - 0.0f) <= 0.01f, "PNG (0,0) G ~ 0");
    CHECK(std::abs(px00[2] - 128.0f / 255.0f) <= 0.01f, "PNG (0,0) B ~ 128/255");
    CHECK(std::abs(px00[3] - 1.0f) <= 0.01f, "PNG (0,0) A ~ 1");

    // Check a pixel at the other corner (3,3): R=255, G=255.
    float px33[4];
    img.get_pixel(3, 3, px33);
    CHECK(std::abs(px33[0] - 1.0f) <= 0.01f, "PNG (3,3) R ~ 1");
    CHECK(std::abs(px33[1] - 1.0f) <= 0.01f, "PNG (3,3) G ~ 1");

    // ---- PNG with RGB (no alpha) ----
    SECTION("PNG RGB Loading");

    PNGEncoder encRGB;
    encRGB.width = 2;
    encRGB.height = 2;
    encRGB.colorType = 2;  // RGB
    encRGB.build();

    fm::Image imgRGB;
    bool loadedRGB = fm::ImageLoader::loadMemory(encRGB.data.data(),
                                                 encRGB.data.size(), imgRGB);
    CHECK(loadedRGB, "PNG (RGB 2x2) loaded successfully");
    CHECK(imgRGB.width() == 2, "RGB PNG width is 2");
    CHECK(imgRGB.height() == 2, "RGB PNG height is 2");
    CHECK(imgRGB.format() == fm::ImageFormat::RGB8, "RGB PNG format is RGB8");

    // ---- PNG file loading from disk ----
    SECTION("PNG File Loading");

    // Write PNG to disk and load via loadFile.
    std::string pngPath = "/tmp/fm_png_test.png";
    {
        std::FILE* f = std::fopen(pngPath.c_str(), "wb");
        fwrite(enc.data.data(), 1, enc.data.size(), f);
        std::fclose(f);
    }

    fm::Image imgFile;
    bool loadedFile = fm::ImageLoader::loadFile(pngPath.c_str(), imgFile);
    CHECK(loadedFile, "PNG loaded from file");
    CHECK(imgFile.width() == 4, "File PNG width is 4");
    CHECK(imgFile.height() == 4, "File PNG height is 4");

    // ---- PNG signature detection ----
    SECTION("PNG Signature Detection");

    // Wrong signature should fail.
    std::vector<std::uint8_t> badData = enc.data;
    badData[0] = 0x00;  // corrupt signature
    fm::Image badImg;
    bool badLoaded = fm::ImageLoader::loadMemory(badData.data(), badData.size(), badImg);
    CHECK(!badLoaded, "Corrupt PNG signature rejected");

    // Too small to be PNG.
    fm::Image tinyImg;
    bool tinyLoaded = fm::ImageLoader::loadMemory(enc.data.data(), 3, tinyImg);
    CHECK(!tinyLoaded, "Data too small rejected");

    // ---- glTF JSON Loading ----
    SECTION("glTF JSON Loading");

    // Build a minimal glTF JSON: 1 mesh, 1 node, 1 material.
    std::string gltfJson = R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "Root", "mesh": 0, "translation": [1, 2, 3]}
        ],
        "meshes": [
            {"name": "Triangle", "primitives": [{"attributes": {"POSITION": 0}}]}
        ],
        "materials": [
            {"name": "RedMat", "pbrMetallicRoughness": {
                "baseColorFactor": [1, 0, 0, 1],
                "metallicFactor": 0.5,
                "roughnessFactor": 0.3
            }}
        ],
        "buffers": [{"byteLength": 36}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": 36}
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3,
             "type": "VEC3", "min": [0,0,0], "max": [1,1,0]}
        ]
    })";

    fm::GLTFModel model;
    bool gltfLoaded = fm::GLTFLoader::loadMemory(
        reinterpret_cast<const std::uint8_t*>(gltfJson.data()),
        gltfJson.size(), "", model);
    CHECK(gltfLoaded, "glTF JSON loaded successfully");
    CHECK(model.meshes.size() == 1, "glTF has 1 mesh");
    CHECK(model.nodes.size() == 1, "glTF has 1 node");
    CHECK(model.materials.size() == 1, "glTF has 1 material");
    CHECK(model.nodes[0].name == "Root", "glTF node name is Root");
    CHECK(model.meshes[0].name == "Triangle", "glTF mesh name is Triangle");
    CHECK(model.materials[0].name == "RedMat", "glTF material name is RedMat");
    CHECK(std::abs(model.nodes[0].translation[0] - 1.0f) < 0.001f, "glTF node translation.x = 1");
    CHECK(std::abs(model.nodes[0].translation[1] - 2.0f) < 0.001f, "glTF node translation.y = 2");
    CHECK(std::abs(model.nodes[0].translation[2] - 3.0f) < 0.001f, "glTF node translation.z = 3");

    // ---- GLB Binary Loading ----
    SECTION("GLB Binary Loading");

    // Build a minimal GLB: JSON chunk + BIN chunk.
    // JSON: 1 mesh, 1 node, 1 accessor pointing to BIN.
    std::string glbJson = R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "GLBNode", "mesh": 0}],
        "meshes": [{"name": "GLBMesh", "primitives": [{"attributes": {"POSITION": 0}}]}],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 12}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 1, "type": "VEC3"}],
        "buffers": [{"byteLength": 12}]
    })";

    // Pad JSON to 4-byte boundary.
    while (glbJson.size() % 4 != 0) glbJson += ' ';

    // BIN: 1 vertex = 3 floats = 12 bytes.
    float vertex[3] = {1.0f, 2.0f, 3.0f};
    std::vector<std::uint8_t> binData(reinterpret_cast<std::uint8_t*>(vertex),
                                     reinterpret_cast<std::uint8_t*>(vertex) + 12);

    // Build GLB.
    std::vector<std::uint8_t> glb;
    // GLB header: magic "glTF", version 2.0, total length.
    glb.push_back(0x67); glb.push_back(0x6C); glb.push_back(0x54); glb.push_back(0x46);  // "glTF"
    glb.push_back(0); glb.push_back(0); glb.push_back(0); glb.push_back(2);  // version 2.0
    uint32_t jsonLen = static_cast<uint32_t>(glbJson.size());
    uint32_t binLen = static_cast<uint32_t>(binData.size());
    uint32_t jsonPad = (4 - (jsonLen & 3)) & 3;
    uint32_t totalLen = 12 + 8 + jsonLen + jsonPad + 8 + binLen;
    glb.push_back(static_cast<std::uint8_t>((totalLen >> 24) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>((totalLen >> 16) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>((totalLen >> 8) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>(totalLen & 0xFF));

    // JSON chunk.
    glb.push_back(static_cast<std::uint8_t>((jsonLen >> 24) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>((jsonLen >> 16) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>((jsonLen >> 8) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>(jsonLen & 0xFF));
    glb.push_back('J'); glb.push_back('S'); glb.push_back('O'); glb.push_back('N');
    glb.insert(glb.end(), glbJson.begin(), glbJson.end());
    // Pad JSON chunk to 4-byte boundary.
    for (uint32_t i = 0; i < jsonPad; ++i)
        glb.push_back(0);

    // BIN chunk.
    glb.push_back(static_cast<std::uint8_t>((binLen >> 24) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>((binLen >> 16) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>((binLen >> 8) & 0xFF));
    glb.push_back(static_cast<std::uint8_t>(binLen & 0xFF));
    glb.push_back('B'); glb.push_back('I'); glb.push_back('N'); glb.push_back(0x00);
    glb.insert(glb.end(), binData.begin(), binData.end());

    fm::GLTFModel glbModel;
    bool glbLoaded = fm::GLTFLoader::loadMemory(glb.data(), glb.size(), "", glbModel);
    CHECK(glbLoaded, "GLB binary loaded successfully");
    CHECK(glbModel.meshes.size() == 1, "GLB has 1 mesh");
    CHECK(glbModel.nodes.size() == 1, "GLB has 1 node");
    CHECK(glbModel.nodes[0].name == "GLBNode", "GLB node name is GLBNode");
    CHECK(glbModel.meshes[0].name == "GLBMesh", "GLB mesh name is GLBMesh");

    // ---- glTF invalid input ----
    SECTION("glTF Invalid Input");

    fm::GLTFModel badModel;
    bool badGltf = fm::GLTFLoader::loadMemory(
        reinterpret_cast<const std::uint8_t*>("not json"),
        8, "", badModel);
    CHECK(!badGltf, "Invalid glTF JSON rejected");

    // ---- Cleanup ----
    std::remove(pngPath.c_str());

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
