// FM Engine — Step 26a: Mesh + Texture Loading tests.
//
// Covers:
//   Mesh data model: Vertex, Mesh, MeshInfo, bounds computation
//   OBJ loader: positions, UVs, normals, faces, n-gon triangulation,
//               negative indices, vertex deduplication, normal computation
//   Texture data model: Texture, TextureFormat, validity
//   BMP loader: 24-bit and 32-bit uncompressed BMP parsing
//   File loading: loadObjFile, loadBmpFile from disk

#include "shared/Mesh.h"
#include "shared/Texture.h"
#include "platform/FileSystem.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace fm;

// ============================================================
// Mesh data model
// ============================================================

static void test_mesh_bounds() {
    Mesh mesh;
    mesh.vertices = {
        {Vec3(-1, -2, -3), Vec3(0, 0, 1), Vec2(0, 0)},
        {Vec3(1, 2, 3),   Vec3(0, 0, 1), Vec2(1, 1)},
        {Vec3(0, 0, 0),   Vec3(0, 0, 1), Vec2(0.5, 0.5)},
    };
    mesh.indices = {0, 1, 2};
    mesh.computeBounds();

    assert(mesh.info.boundsMin.x == -1.0f);
    assert(mesh.info.boundsMin.y == -2.0f);
    assert(mesh.info.boundsMin.z == -3.0f);
    assert(mesh.info.boundsMax.x == 1.0f);
    assert(mesh.info.boundsMax.y == 2.0f);
    assert(mesh.info.boundsMax.z == 3.0f);
    assert(mesh.info.boundsRadius == 3.0f);
    assert(mesh.isValid());
}

static void test_mesh_empty_invalid() {
    Mesh mesh;
    assert(!mesh.isValid());
    assert(mesh.vertexCount() == 0);
    assert(mesh.triangleCount() == 0);
}

// ============================================================
// OBJ Loader
// ============================================================

// --- Simple triangle with positions, UVs, normals ---
static void test_obj_triangle() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "vt 0 0\n"
        "vt 1 0\n"
        "vt 0 1\n"
        "vn 0 0 1\n"
        "f 1/1/1 2/2/1 3/3/1\n";

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.isValid());
    assert(mesh.vertexCount() == 3);
    assert(mesh.triangleCount() == 1);

    // Check vertex positions.
    assert(mesh.vertices[0].position.x == 0.0f);
    assert(mesh.vertices[1].position.x == 1.0f);
    assert(mesh.vertices[2].position.y == 1.0f);

    // Check UVs.
    assert(mesh.vertices[0].uv.x == 0.0f);
    assert(mesh.vertices[1].uv.x == 1.0f);

    // Check normals.
    assert(mesh.vertices[0].normal.z > 0.9f);
}

// --- Quad face (n-gon triangulation) ---
static void test_obj_quad_triangulation() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 1 1 0\n"
        "v 0 1 0\n"
        "f 1 2 3 4\n";

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.vertexCount() == 4);
    assert(mesh.triangleCount() == 2);  // quad → 2 triangles
}

// --- Pentagon face (n-gon triangulation) ---
static void test_obj_pentagon_triangulation() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 1.5 0.5 0\n"
        "v 1 1 0\n"
        "v 0 1 0\n"
        "f 1 2 3 4 5\n";

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.vertexCount() == 5);
    assert(mesh.triangleCount() == 3);  // pentagon → 3 triangles
}

// --- Negative (relative) indices ---
static void test_obj_negative_indices() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f -3 -2 -1\n";  // references last 3 vertices

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.vertexCount() == 3);
    assert(mesh.triangleCount() == 1);
    // Negative index -3 should map to vertex 0 (first vertex).
    assert(mesh.vertices[mesh.indices[0]].position.x == 0.0f);
}

// --- Vertex deduplication (shared vertices with different UV/normal) ---
static void test_obj_vertex_dedup() {
    // Two faces share position 1 but have different UVs → 2 unique vertices.
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "vt 0 0\n"
        "vt 1 0\n"
        "vt 0 1\n"
        "vt 1 1\n"
        "vn 0 0 1\n"
        "f 1/1/1 2/2/1 3/3/1\n"
        "f 1/4/1 2/2/1 3/3/1\n";  // vertex 1 reused with different UV

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    // Vertex 1 is shared but has different UVs → deduplicated.
    // Total unique vertices: 3 (pos 1) + 1 (pos 1 with new UV) = 4
    // Wait: vertex 1 with UV 2 and vertex 1 with UV 4 are different keys.
    // So we get: (0,0,1), (1,1,1), (1,2,1), (2,3,1) = 4 vertices.
    assert(mesh.vertexCount() == 4);
    assert(mesh.triangleCount() == 2);
}

// --- Normals computed when not specified ---
static void test_obj_compute_normals() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";  // no normals specified

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.vertexCount() == 3);

    // All normals should be computed and pointing in +Z (face is in XY plane).
    for (const auto& v : mesh.vertices) {
        assert(v.normal.z > 0.9f);
    }
}

// --- Position-only faces (no UV, no normal) ---
static void test_obj_position_only() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1 2 3\n";

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.vertexCount() == 3);
    assert(mesh.vertices[0].uv.x == 0.0f);  // default UV
    // Normals should be computed.
    assert(mesh.vertices[0].normal.lengthSq() > 0.9f);
}

// --- v//vn format (position + normal, no UV) ---
static void test_obj_position_normal() {
    std::string obj =
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "vn 0 0 1\n"
        "f 1//1 2//1 3//1\n";

    Mesh mesh;
    assert(mesh::parseObj(obj, mesh));
    assert(mesh.vertexCount() == 3);
    assert(mesh.vertices[0].normal.z > 0.9f);
    assert(mesh.vertices[0].uv.x == 0.0f);  // default UV
}

// --- Empty OBJ returns false ---
static void test_obj_empty_fails() {
    std::string obj = "# just a comment\n";
    Mesh mesh;
    assert(!mesh::parseObj(obj, mesh));
}

// --- loadObjFile from disk ---
static void test_obj_load_file() {
    std::string path = "/tmp/fm_test_triangle.obj";
    std::remove(path.c_str());

    // Write a simple OBJ file.
    std::string obj =
        "# Test triangle\n"
        "v 0 0 0\n"
        "v 2 0 0\n"
        "v 1 2 0\n"
        "f 1 2 3\n";
    assert(FileSystem::writeFile(path, obj));

    Mesh mesh;
    assert(mesh::loadObjFile(path, mesh));
    assert(mesh.isValid());
    assert(mesh.vertexCount() == 3);
    assert(mesh.triangleCount() == 1);
    assert(mesh.info.sourcePath == path);
    assert(mesh.info.name == "fm_test_triangle");

    std::remove(path.c_str());
}

// ============================================================
// Texture data model
// ============================================================

static void test_texture_validity() {
    Texture tex;
    assert(!tex.isValid());

    tex.width = 64;
    tex.height = 64;
    tex.format = TextureFormat::RGBA8;
    tex.pixels.resize(64 * 64 * 4);
    assert(tex.isValid());
    assert(tex.pixelCount() == 4096);
    assert(tex.bytesPerPixel() == 4);
}

static void test_texture_format_sizes() {
    assert(Texture().bytesPerPixel() == 4);  // default RGBA8

    Texture tex;
    tex.format = TextureFormat::RGB8;
    assert(tex.bytesPerPixel() == 3);

    tex.format = TextureFormat::R8;
    assert(tex.bytesPerPixel() == 1);
}

// ============================================================
// BMP Loader
// ============================================================

// --- Generate a minimal 2x2 32-bit BMP in memory ---
static std::vector<std::uint8_t> makeBmp32(int w, int h,
                                           const std::uint8_t* pixels) {
    std::vector<std::uint8_t> bmp;
    int rowSize = w * 4;
    int paddedRowSize = (rowSize + 3) & ~3;
    int pixelDataSize = paddedRowSize * h;
    int fileSize = 54 + pixelDataSize;

    bmp.resize(fileSize);
    // File header
    bmp[0] = 'B'; bmp[1] = 'M';
    // file size at offset 2
    bmp[2] = fileSize & 0xFF;
    bmp[3] = (fileSize >> 8) & 0xFF;
    bmp[4] = (fileSize >> 16) & 0xFF;
    bmp[5] = (fileSize >> 24) & 0xFF;
    // offset 10: pixel data offset = 54
    bmp[10] = 54; bmp[11] = 0; bmp[12] = 0; bmp[13] = 0;

    // DIB header (BITMAPINFOHEADER, 40 bytes)
    bmp[14] = 40; bmp[15] = 0; bmp[16] = 0; bmp[17] = 0;  // header size
    // width at offset 18
    bmp[18] = w & 0xFF;
    bmp[19] = (w >> 8) & 0xFF;
    bmp[20] = (w >> 16) & 0xFF;
    bmp[21] = (w >> 24) & 0xFF;
    // height at offset 22 (positive = bottom-up)
    bmp[22] = h & 0xFF;
    bmp[23] = (h >> 8) & 0xFF;
    bmp[24] = (h >> 16) & 0xFF;
    bmp[25] = (h >> 24) & 0xFF;
    // planes at offset 26 = 1
    bmp[26] = 1; bmp[27] = 0;
    // bits per pixel at offset 28 = 32
    bmp[28] = 32; bmp[29] = 0;
    // compression at offset 30 = 0 (BI_RGB)
    bmp[30] = 0; bmp[31] = 0; bmp[32] = 0; bmp[33] = 0;

    // Pixel data: bottom-up, row-padded to 4 bytes.
    // For each row (bottom to top), write pixels + padding.
    int pixelIdx = 0;
    for (int y = 0; y < h; ++y) {
        int srcRow = h - 1 - y;  // bottom-up → top-down in source
        for (int x = 0; x < w; ++x) {
            std::size_t dst = 54 + y * paddedRowSize + x * 4;
            bmp[dst]     = pixels[(srcRow * w + x) * 4 + 0];
            bmp[dst + 1] = pixels[(srcRow * w + x) * 4 + 1];
            bmp[dst + 2] = pixels[(srcRow * w + x) * 4 + 2];
            bmp[dst + 3] = pixels[(srcRow * w + x) * 4 + 3];
        }
        // Padding bytes (already zero from resize).
    }

    return bmp;
}

// --- Parse 32-bit BMP ---
static void test_bmp_32bit() {
    // 2x2 RGBA image: red, green, blue, white pixels.
    std::uint8_t pixels[2 * 2 * 4] = {
        255, 0, 0, 255,   // red
        0, 255, 0, 255,   // green
        0, 0, 255, 255,   // blue
        255, 255, 255, 255 // white
    };
    auto bmp = makeBmp32(2, 2, pixels);

    Texture tex;
    assert(tex::parseBmp(bmp, tex));
    assert(tex.isValid());
    assert(tex.width == 2);
    assert(tex.height == 2);
    assert(tex.format == TextureFormat::RGBA8);
    assert(tex.pixelCount() == 4);

    // Top-left pixel (row 0, col 0) should be red (from bottom-up flip).
    // In BMP, row 0 in file is the bottom row. After flip, row 0 is top.
    // Source pixel at (row 1, col 0) = red → top-left after flip.
    assert(tex.pixels[0] == 255);  // R
    assert(tex.pixels[1] == 0);    // G
    assert(tex.pixels[2] == 0);    // B
    assert(tex.pixels[3] == 255);  // A
}

// --- Generate a minimal 24-bit BMP ---
static std::vector<std::uint8_t> makeBmp24(int w, int h,
                                           const std::uint8_t* pixels) {
    std::vector<std::uint8_t> bmp;
    int rowSize = w * 3;
    int paddedRowSize = (rowSize + 3) & ~3;
    int pixelDataSize = paddedRowSize * h;
    int fileSize = 54 + pixelDataSize;

    bmp.resize(fileSize);
    bmp[0] = 'B'; bmp[1] = 'M';
    bmp[2] = fileSize & 0xFF;
    bmp[3] = (fileSize >> 8) & 0xFF;
    bmp[4] = (fileSize >> 16) & 0xFF;
    bmp[5] = (fileSize >> 24) & 0xFF;
    bmp[10] = 54; bmp[11] = 0; bmp[12] = 0; bmp[13] = 0;

    bmp[14] = 40; bmp[15] = 0; bmp[16] = 0; bmp[17] = 0;
    bmp[18] = w & 0xFF;
    bmp[19] = (w >> 8) & 0xFF;
    bmp[20] = (w >> 16) & 0xFF;
    bmp[21] = (w >> 24) & 0xFF;
    bmp[22] = h & 0xFF;
    bmp[23] = (h >> 8) & 0xFF;
    bmp[24] = (h >> 16) & 0xFF;
    bmp[25] = (h >> 24) & 0xFF;
    bmp[26] = 1; bmp[27] = 0;
    bmp[28] = 24; bmp[29] = 0;  // 24 bits per pixel
    bmp[30] = 0; bmp[31] = 0; bmp[32] = 0; bmp[33] = 0;

    int pixelIdx = 0;
    for (int y = 0; y < h; ++y) {
        int srcRow = h - 1 - y;
        for (int x = 0; x < w; ++x) {
            std::size_t dst = 54 + y * paddedRowSize + x * 3;
            // BMP stores BGR, so swap R and B.
            bmp[dst]     = pixels[(srcRow * w + x) * 3 + 2];  // B
            bmp[dst + 1] = pixels[(srcRow * w + x) * 3 + 1];  // G
            bmp[dst + 2] = pixels[(srcRow * w + x) * 3 + 0];  // R
        }
    }

    return bmp;
}

// --- Parse 24-bit BMP (BGR → RGB conversion) ---
static void test_bmp_24bit() {
    // 2x1 RGB image: red, green.
    std::uint8_t pixels[2 * 3] = {
        255, 0, 0,   // red
        0, 255, 0    // green
    };
    auto bmp = makeBmp24(2, 1, pixels);

    Texture tex;
    assert(tex::parseBmp(bmp, tex));
    assert(tex.isValid());
    assert(tex.width == 2);
    assert(tex.height == 1);
    assert(tex.format == TextureFormat::RGB8);

    // BGR → RGB conversion: first pixel should be red (R=255, G=0, B=0).
    assert(tex.pixels[0] == 255);  // R
    assert(tex.pixels[1] == 0);    // G
    assert(tex.pixels[2] == 0);    // B

    // Second pixel should be green.
    assert(tex.pixels[3] == 0);    // R
    assert(tex.pixels[4] == 255);  // G
    assert(tex.pixels[5] == 0);    // B
}

// --- Invalid BMP data ---
static void test_bmp_invalid() {
    std::vector<std::uint8_t> bad;
    Texture tex;
    assert(!tex::parseBmp(bad, tex));

    // Not a BMP (wrong signature).
    bad = std::vector<std::uint8_t>(100, 0);
    bad[0] = 'X';
    assert(!tex::parseBmp(bad, tex));
}

// --- loadBmpFile from disk ---
static void test_bmp_load_file() {
    // Generate a 1x1 32-bit BMP.
    std::uint8_t pixel[4] = {255, 0, 0, 255};
    auto bmp = makeBmp32(1, 1, pixel);

    std::string path = "/tmp/fm_test_texture.bmp";
    std::remove(path.c_str());

    // Write BMP to disk.
    std::string content(reinterpret_cast<const char*>(bmp.data()), bmp.size());
    assert(FileSystem::writeFile(path, content));

    Texture tex;
    assert(tex::loadBmpFile(path, tex));
    assert(tex.isValid());
    assert(tex.width == 1);
    assert(tex.height == 1);
    assert(tex.sourcePath == path);
    assert(tex.name == "fm_test_texture");

    std::remove(path.c_str());
}

// ============================================================
// Runner
// ============================================================

int main() {
    std::cout << "=== Step 26a: Mesh + Texture Loading Tests ===\n";
    std::cout << "Running tests...\n\n";

    struct TestEntry {
        const char* name;
        void (*fn)();
    };

    TestEntry tests[] = {
        {"mesh_bounds", test_mesh_bounds},
        {"mesh_empty_invalid", test_mesh_empty_invalid},
        {"obj_triangle", test_obj_triangle},
        {"obj_quad_triangulation", test_obj_quad_triangulation},
        {"obj_pentagon_triangulation", test_obj_pentagon_triangulation},
        {"obj_negative_indices", test_obj_negative_indices},
        {"obj_vertex_dedup", test_obj_vertex_dedup},
        {"obj_compute_normals", test_obj_compute_normals},
        {"obj_position_only", test_obj_position_only},
        {"obj_position_normal", test_obj_position_normal},
        {"obj_empty_fails", test_obj_empty_fails},
        {"obj_load_file", test_obj_load_file},
        {"texture_validity", test_texture_validity},
        {"texture_format_sizes", test_texture_format_sizes},
        {"bmp_32bit", test_bmp_32bit},
        {"bmp_24bit", test_bmp_24bit},
        {"bmp_invalid", test_bmp_invalid},
        {"bmp_load_file", test_bmp_load_file},
    };

    int total = static_cast<int>(sizeof(tests) / sizeof(tests[0]));
    int passed = 0;

    for (int i = 0; i < total; ++i) {
        tests[i].fn();
        ++passed;
        std::cout << "  [PASS] " << tests[i].name << "\n";
    }

    std::cout << "\n" << passed << "/" << total << " tests passed.\n";
    if (passed == total) {
        std::cout << "ALL TESTS PASSED.\n";
        return 0;
    } else {
        std::cout << "SOME TESTS FAILED.\n";
        return 1;
    }
}
