// FM Engine — asset loader hardening + fuzz test (Phase 1, finding A-01).
//
// fm_engine_load_image / fm_engine_load_gltf hand untrusted bytes (a file the
// user dropped, a project asset) to engine/asset/{ImageLoader,PNGDriver,
// GLTFLoader}.h. The Wasm module has no C++ exceptions, so an out-of-bounds
// access, an absurd allocation (std::bad_alloc) or a std::length_error there
// does not fail the load — it kills the page. This test pins:
//
//   1. JPEG decoding works (stb_image: 4:2:0, 4:4:4, grayscale, progressive —
//      the previous in-tree decoder rejected all four and had no bounds checks).
//   2. Every case found while fixing A-01 is rejected cleanly:
//        BMP width*bpp int overflow (UBSan), TGA / BMP / JPEG dimension bombs,
//        inflate bombs inside one block, zlib FDICT, glTF negative offsets,
//        huge / negative accessor counts, zero strides, short attributes,
//        GLB chunk lengths, JSON as_int on 1e300 / NaN.
//   3. A seeded mutation fuzz of all formats (run under ASan + UBSan by
//      tools/ci/web_cpp_tests.sh) finds nothing.
//
//   FM_FUZZ_ITERS (default 3000 per format)  FM_FUZZ_SEED (default 20261231)

#include "asset/GLTFLoader.h"
#include "asset/ImageLoader.h"
#include "asset/PNGDriver.h"
#include "core/JSON.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "image_jpeg_fixtures.inc"

namespace {

int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg)                                              \
    do {                                                              \
        if (cond) { ++g_pass; }                                       \
        else { ++g_fail; std::printf("  FAIL: %s  (%s:%d)\n", msg, __FILE__, __LINE__); } \
    } while (0)

using Bytes = std::vector<std::uint8_t>;

template <std::size_t N>
Bytes bytesOf(const std::uint8_t (&a)[N]) { return Bytes(a, a + N); }

bool loadImage(const Bytes& b, fm::Image& img) { return fm::ImageLoader::loadMemory(b.data(), b.size(), img); }
bool loadImage(const Bytes& b) { fm::Image img; return loadImage(b, img); }
bool loadGltf(const std::string& s, fm::GLTFModel& m) {
    return fm::GLTFLoader::loadMemory(reinterpret_cast<const std::uint8_t*>(s.data()), s.size(), "", m);
}

void putLE16(Bytes& b, std::size_t at, std::uint32_t v) { b[at] = std::uint8_t(v); b[at + 1] = std::uint8_t(v >> 8); }
void putLE32(Bytes& b, std::size_t at, std::uint32_t v) { for (int i = 0; i < 4; ++i) b[at + i] = std::uint8_t(v >> (8 * i)); }

// Mean absolute error of a decoded 16x16 fixture against pixel (x, y) = (x*16, y*16, 128).
double fixtureError(const fm::Image& img, bool gray) {
    if (img.width() != 16 || img.height() != 16) return 1e9;
    const int ch = img.channels();
    double err = 0;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const std::uint8_t* p = img.data() + (std::size_t(y) * 16 + x) * ch;
            const int ref[3] = {x * 16, y * 16, 128};
            const int lum = int(std::lround(0.299 * ref[0] + 0.587 * ref[1] + 0.114 * ref[2]));
            for (int c = 0; c < 3; ++c) err += std::abs(int(p[c]) - (gray ? lum : ref[c]));
        }
    return err / (16.0 * 16.0 * 3.0);
}

// ---- BMP / TGA builders ------------------------------------------------------
Bytes bmp(std::int32_t w, std::int32_t h, int bpp, std::size_t pixelBytes) {
    Bytes b(54 + pixelBytes, 0);
    b[0] = 'B'; b[1] = 'M';
    putLE32(b, 2, std::uint32_t(b.size()));
    putLE32(b, 10, 54);
    putLE32(b, 14, 40);
    putLE32(b, 18, std::uint32_t(w));
    putLE32(b, 22, std::uint32_t(h));
    putLE16(b, 26, 1);
    putLE16(b, 28, std::uint32_t(bpp));
    return b;
}
Bytes tga(int w, int h, int type, int bpp, std::size_t pixelBytes, std::uint8_t descriptor = 0) {
    Bytes t(18 + pixelBytes, 0);
    t[2] = std::uint8_t(type);
    putLE16(t, 12, std::uint32_t(w));
    putLE16(t, 14, std::uint32_t(h));
    t[16] = std::uint8_t(bpp);
    t[17] = descriptor;
    // TGA 2.0 footer: ImageLoader::loadMemory only recognises TGA by it.
    const char footer[26] = {0, 0, 0, 0, 0, 0, 0, 0, 'T', 'R', 'U', 'E', 'V', 'I', 'S', 'I', 'O', 'N', '-', 'X', 'F', 'I', 'L', 'E', '.', 0};
    t.insert(t.end(), footer, footer + 26);
    return t;
}

// ---- deflate builder: fixed-Huffman block of (length 258, distance 1) copies ----
struct BitWriter {
    Bytes out; std::uint32_t acc = 0; int n = 0;
    void bits(std::uint32_t v, int count) { for (int i = 0; i < count; ++i) { acc |= ((v >> i) & 1u) << n; if (++n == 8) { out.push_back(std::uint8_t(acc)); acc = 0; n = 0; } } }
    void huff(std::uint32_t code, int len) { for (int i = len - 1; i >= 0; --i) bits((code >> i) & 1u, 1); }  // Huffman codes go MSB-first
    void flush() { if (n) { out.push_back(std::uint8_t(acc)); acc = 0; n = 0; } }
};
// zlib stream that inflates to 1 + 258*copies zero bytes, all in ONE block.
Bytes zlibBomb(int copies, bool fdict = false) {
    BitWriter w;
    w.out = {0x78, std::uint8_t(fdict ? 0xBB : 0x9C)};  // CMF/FLG (0x78BB is a valid FCHECK with FDICT set)
    if (fdict) { w.out.push_back(0); w.out.push_back(0); w.out.push_back(0); w.out.push_back(1); }
    w.bits(1, 1);  // BFINAL
    w.bits(1, 2);  // BTYPE = 01 fixed
    w.huff(0x30, 8);  // literal 0  (0x30 + 0, 8 bits)
    for (int i = 0; i < copies; ++i) {
        w.huff(0xC5, 8);  // symbol 285 = length 258 (11000101)
        w.huff(0, 5);     // distance code 0 = 1
    }
    w.huff(0, 7);  // end of block (symbol 256 = 0000000)
    w.flush();
    w.out.push_back(0); w.out.push_back(0); w.out.push_back(0); w.out.push_back(0);  // Adler (not verified here)
    return w.out;
}

// ---- glTF builders -------------------------------------------------------------
const char* kBuf12 = R"("buffers":[{"uri":"data:application/octet-stream;base64,AAAAAAAAgD8AAABA","byteLength":12}])";  // 0, 1, 2 floats
std::string gltfWith(const std::string& bufferView, const std::string& accessor, const std::string& attributes = R"({"POSITION":0})") {
    return std::string(R"({"asset":{"version":"2.0"},"meshes":[{"primitives":[{"attributes":)") + attributes + "}]}]," + kBuf12 +
           R"(,"bufferViews":[)" + bufferView + R"(],"accessors":[)" + accessor + "]}";
}
// The FM GLB reader uses big-endian header / chunk lengths (see the finding in
// the commit message; the glTF spec says little-endian). `be` builds what the
// loader reads today; !be builds a spec file — both are fuzz seeds.
std::string glb(const std::string& json, const std::string& bin, bool be) {
    auto u32 = [be](std::string& s, std::uint32_t x) {
        for (int i = 0; i < 4; ++i) s += char((x >> (be ? 8 * (3 - i) : 8 * i)) & 0xFF);
    };
    std::string j = json; while (j.size() % 4) j += ' ';
    std::string b = bin; while (b.size() % 4) b += '\0';
    std::string g = "glTF";
    u32(g, 2);
    u32(g, std::uint32_t(12 + 8 + j.size() + 8 + b.size()));
    u32(g, std::uint32_t(j.size())); g += "JSON"; g += j;
    u32(g, std::uint32_t(b.size())); g += std::string("BIN\0", 4); g += b;
    return g;
}
std::string triangleGlb(bool be) {
    const std::string json =
        R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":42}],)"
        R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],)"
        R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
        R"("meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":0,"TEXCOORD_0":0},"indices":1}]}],"nodes":[{"mesh":0}],)"
        R"("animations":[{"samplers":[{"input":1,"output":0}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})";
    std::string bin(42, '\0');
    const float v[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const std::uint16_t idx[3] = {0, 1, 2};
    std::memcpy(&bin[0], v, 36);
    std::memcpy(&bin[36], idx, 6);
    return glb(json, bin, be);
}

// ---- fuzz ----------------------------------------------------------------------
struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 1) {}
    std::uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    int range(int n) { return n <= 0 ? 0 : int(next() % std::uint64_t(n)); }
    bool chance(int pct) { return range(100) < pct; }
};
Bytes mutate(Rng& r, Bytes b) {
    static const std::uint32_t kInteresting[] = {0, 1, 0x7F, 0x80, 0xFF, 0x100, 0x7FFF, 0x8000, 0xFFFF, 0x10000,
                                                 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFFu, 16384, 16385, 65535};
    const int n = 1 + r.range(8);
    for (int k = 0; k < n && !b.empty(); ++k) {
        const std::size_t p = std::size_t(r.range(int(b.size())));
        switch (r.range(7)) {
            case 0: b[p] ^= std::uint8_t(1u << r.range(8)); break;
            case 1: b[p] = std::uint8_t(r.range(256)); break;
            case 2: b.resize(p); break;
            case 3: b.erase(b.begin() + long(p), b.begin() + long(std::min(b.size(), p + 1 + std::size_t(r.range(32))))); break;
            case 4: b.insert(b.begin() + long(p), std::size_t(1 + r.range(64)), std::uint8_t(r.range(256))); break;
            case 5: {  // interesting 16/32-bit value, either endianness (sizes, offsets, lengths)
                const std::uint32_t v = kInteresting[r.range(int(sizeof kInteresting / sizeof *kInteresting))];
                const int w = r.chance(50) ? 2 : 4;
                const bool be = r.chance(50);
                for (int i = 0; i < w && p + std::size_t(i) < b.size(); ++i)
                    b[p + std::size_t(i)] = std::uint8_t(v >> (be ? 8 * (w - 1 - i) : 8 * i));
                break;
            }
            default: {  // duplicate a slice (repeats JPEG segments / PNG chunks)
                const std::size_t len = std::min(b.size() - p, std::size_t(r.range(128)));
                Bytes slice(b.begin() + long(p), b.begin() + long(p + len));
                b.insert(b.begin() + long(std::size_t(r.range(int(b.size())))), slice.begin(), slice.end());
                break;
            }
        }
    }
    return b;
}
// JSON-aware mutation for glTF: replace a number with an interesting one.
std::string mutateJson(Rng& r, std::string s) {
    static const char* kNums[] = {"-1", "0", "-4", "1e300", "-1e300", "2147483647", "2147483648", "-2147483648", "4294967296",
                                  "65536", "9e18", "0.5", "1e-300", "999999999999"};
    const int n = 1 + r.range(4);
    for (int k = 0; k < n; ++k) {
        std::vector<std::size_t> starts;
        for (std::size_t i = 0; i < s.size(); ++i)
            if ((s[i] >= '0' && s[i] <= '9') && (i == 0 || !(s[i - 1] >= '0' && s[i - 1] <= '9'))) starts.push_back(i);
        if (starts.empty()) break;
        const std::size_t a = starts[std::size_t(r.range(int(starts.size())))];
        std::size_t e = a; while (e < s.size() && s[e] >= '0' && s[e] <= '9') ++e;
        s.replace(a, e - a, kNums[r.range(int(sizeof kNums / sizeof *kNums))]);
    }
    return s;
}

}  // namespace

int main() {
    std::printf("=== asset loader hardening / fuzz (A-01) ===\n");

    // ------------------------------------------------------------------ JPEG
    std::printf("-- JPEG (stb_image) --\n");
    {
        struct Case { const char* name; Bytes data; bool gray; double tol; };
        const Case cases[] = {{"4:2:0", bytesOf(k_jpg420), false, 6.0}, {"4:4:4", bytesOf(k_jpg444), false, 4.0},
                              {"grayscale", bytesOf(k_jpggray), true, 4.0}, {"progressive", bytesOf(k_jpgprog), false, 6.0}};
        for (const Case& c : cases) {
            fm::Image img;
            const bool ok = loadImage(c.data, img);
            const double err = ok ? fixtureError(img, c.gray) : -1;
            std::printf("  %-12s ok=%d %dx%d ch=%d mean|err|=%.2f\n", c.name, ok, img.width(), img.height(), img.channels(), err);
            CHECK(ok && img.channels() == 3 && err >= 0 && err < c.tol, c.name);
        }
        // Truncated at every length: never crashes, never "succeeds" on the SOI alone.
        const Bytes j = bytesOf(k_jpg420);
        bool anyBad = false;
        for (std::size_t n = 0; n < j.size(); ++n) {
            Bytes t(j.begin(), j.begin() + long(n));
            fm::Image img;
            if (loadImage(t, img) && (img.width() != 16 || img.height() != 16)) anyBad = true;
        }
        CHECK(!anyBad, "truncated JPEG never yields a wrong-size image");
        // SOF0 dimension bomb: 65500 x 65500 in a 700-byte file is rejected before allocating.
        Bytes bomb = j;
        for (std::size_t i = 0; i + 8 < bomb.size(); ++i)
            if (bomb[i] == 0xFF && bomb[i + 1] == 0xC0) { bomb[i + 5] = 0xFF; bomb[i + 6] = 0xDC; bomb[i + 7] = 0xFF; bomb[i + 8] = 0xDC; break; }
        CHECK(!loadImage(bomb), "JPEG 65500x65500 rejected (kMaxDimension)");
    }

    // ------------------------------------------------------------------- BMP
    std::printf("-- BMP --\n");
    {
        // The UBSan finding: 1375731713 * 3 overflowed int in the row-size math.
        CHECK(!loadImage(bmp(1375731713, 1, 24, 16)), "BMP width 1375731713 rejected (was signed overflow)");
        CHECK(!loadImage(bmp(-5, 2, 24, 64)), "BMP negative width rejected");
        CHECK(!loadImage(bmp(70000, 70000, 32, 16)), "BMP 70000x70000 rejected");
        CHECK(!loadImage(bmp(2, 2, 24, 8)), "BMP with truncated pixel data rejected");
        Bytes b = bmp(2, 2, 24, 16);  // rows padded to 8 bytes; bottom-up: row 0 in file = bottom
        b[54 + 0] = 10; b[54 + 1] = 20; b[54 + 2] = 30;       // file row 0, x 0 (BGR)
        b[54 + 8] = 40; b[54 + 9] = 50; b[54 + 10] = 60;      // file row 1, x 0
        fm::Image img;
        CHECK(loadImage(b, img) && img.width() == 2 && img.height() == 2, "BMP 2x2 24-bit loads");
        CHECK(img.data() && img.data()[0] == 60 && img.data()[2] == 40, "BMP bottom-up: top-left pixel is the last file row");
        Bytes td = b;
        putLE32(td, 22, std::uint32_t(-2));  // negative height = top-down
        fm::Image img2;
        CHECK(loadImage(td, img2) && img2.height() == 2 && img2.data()[0] == 30 && img2.data()[2] == 10,
              "BMP top-down (negative height) loads with the first file row on top");
    }

    // ------------------------------------------------------------------- TGA
    std::printf("-- TGA --\n");
    {
        CHECK(!loadImage(tga(65535, 65535, 2, 32, 64)), "TGA 65535x65535 rejected (kMaxDimension)");
        CHECK(!loadImage(tga(4, 4, 2, 32, 15)), "TGA with truncated pixel data rejected (64 needed, 15 + 26-byte footer present)");
        Bytes g = tga(2, 1, 3, 8, 2, 0x20);
        g[18] = 77; g[19] = 200;
        fm::Image img;
        CHECK(loadImage(g, img) && img.width() == 2 && img.data()[0] == 77 && img.data()[4] == 200, "TGA 8-bit grayscale loads");
        CHECK(loadImage(tga(1, 1, 2, 24, 3)), "TGA 24-bit true colour still loads");
    }

    // --------------------------------------------------------------- inflate
    std::printf("-- inflate --\n");
    {
        const Bytes bomb = zlibBomb(4000);  // ~6.5 KB -> 1,032,001 bytes in a single block
        std::vector<std::uint8_t> out;
        const bool ok = fm::img_inflate::inflateZlib(bomb.data(), bomb.size(), out, 10000, false);
        std::printf("  bomb %zu bytes -> ok=%d out=%zu (limit 10000)\n", bomb.size(), ok, out.size());
        CHECK(!ok, "inflate bomb rejected at maxOut");
        CHECK(out.size() <= 10000 + 258, "inflate stops inside the block (output stays at the limit)");
        out.clear();
        CHECK(fm::img_inflate::inflateZlib(bomb.data(), bomb.size(), out, 0, false) && out.size() == 1 + 258u * 4000,
              "same stream inflates fully without a limit (builder is valid)");
        out.clear();
        const Bytes fd = zlibBomb(1, true);
        CHECK(!fm::img_inflate::inflateZlib(fd.data(), fd.size(), out, 0, false), "zlib FDICT (preset dictionary) rejected");

        // The PNG path: IHDR says 1x1, IDAT inflates to 1 MB -> rejected, not decoded.
        fm::Image px(1, 1, fm::ImageFormat::RGBA8);
        std::vector<std::uint8_t> png;
        CHECK(fm::png::encode(px, png) == fm::png::Error::OK, "encode 1x1 PNG");
        const std::uint8_t idat[4] = {'I', 'D', 'A', 'T'};
        std::size_t at = 8;
        while (at + 8 <= png.size() && std::memcmp(&png[at + 4], idat, 4) != 0)
            at += 12 + ((std::size_t(png[at]) << 24) | (std::size_t(png[at + 1]) << 16) | (std::size_t(png[at + 2]) << 8) | png[at + 3]);
        if (at + 8 <= png.size()) {
            const std::size_t oldLen = (std::size_t(png[at]) << 24) | (std::size_t(png[at + 1]) << 16) | (std::size_t(png[at + 2]) << 8) | png[at + 3];
            Bytes chunk;
            const std::uint32_t len = std::uint32_t(bomb.size());
            for (int i = 3; i >= 0; --i) chunk.push_back(std::uint8_t(len >> (8 * i)));
            chunk.insert(chunk.end(), idat, idat + 4);
            chunk.insert(chunk.end(), bomb.begin(), bomb.end());
            chunk.insert(chunk.end(), 4, 0);  // bad CRC: decode with verifyCrc off below
            png.erase(png.begin() + long(at), png.begin() + long(at + 12 + oldLen));
            png.insert(png.begin() + long(at), chunk.begin(), chunk.end());
            fm::Image out2;
            fm::png::DecodeOptions opt;
            opt.verifyCrc = false;
            opt.verifyAdler = false;
            const fm::png::Result res = fm::png::decode(png.data(), png.size(), out2, opt);
            CHECK(res.error != fm::png::Error::OK, "PNG 1x1 with a 1 MB IDAT bomb rejected");
        } else {
            CHECK(false, "found IDAT in the encoded PNG");
        }
    }

    // ------------------------------------------------------------------ JSON
    std::printf("-- JSON number edge cases --\n");
    {
        fm::JSONValue v;
        CHECK(fm::JSONValue::parse(std::string("[1e300,-1e300,4294967296,-0.5]"), v) && v.as_array().size() == 4, "parse");
        if (v.as_array().size() == 4) {
            CHECK(v.as_array()[0].as_int() == std::numeric_limits<int>::max(), "as_int(1e300) saturates to INT_MAX");
            CHECK(v.as_array()[1].as_int() == std::numeric_limits<int>::min(), "as_int(-1e300) saturates to INT_MIN");
            CHECK(v.as_array()[2].as_int() == std::numeric_limits<int>::max(), "as_int(2^32) saturates");
            CHECK(v.as_array()[2].as_int64() == 4294967296ll, "as_int64(2^32) exact");
            CHECK(v.as_array()[0].as_int64() == std::numeric_limits<std::int64_t>::max(), "as_int64(1e300) saturates");
            CHECK(v.as_array()[3].as_int() == 0, "as_int(-0.5) truncates to 0");
        }
        fm::JSONValue arr(std::vector<fm::JSONValue>{});
        arr.push_back(fm::JSONValue(std::numeric_limits<double>::quiet_NaN()));
        arr.push_back(fm::JSONValue(std::numeric_limits<double>::infinity()));
        arr.push_back(fm::JSONValue(1e300));
        const std::string dumped = arr.dump();
        fm::JSONValue back;
        CHECK(dumped.rfind("[null,null,", 0) == 0, ("NaN / inf dump as null: " + dumped).c_str());
        CHECK(fm::JSONValue::parse(dumped, back), "dumped JSON re-parses");
    }

    // ------------------------------------------------------------------ glTF
    std::printf("-- glTF / GLB --\n");
    {
        fm::GLTFModel m;
        CHECK(loadGltf(gltfWith(R"({"buffer":0,"byteLength":12})", R"({"bufferView":0,"componentType":5126,"count":1,"type":"VEC3"})"), m) &&
              m.meshes.size() == 1 && m.meshes[0].vertices.size() == 1 && m.meshes[0].vertices[0].position[2] == 2.0f,
              "valid: bufferView without byteOffset (spec default 0) reads 1 vertex");

        struct Bad { const char* name; std::string view, acc, attrs; };
        const Bad bad[] = {
            {"negative bufferView.byteOffset (was heap overflow)", R"({"buffer":0,"byteOffset":-4,"byteLength":12})", R"({"bufferView":0,"componentType":5126,"count":2,"type":"VEC3"})", R"({"POSITION":0})"},
            {"huge count (was 24 GB allocation)", R"({"buffer":0,"byteOffset":0,"byteLength":12})", R"({"bufferView":0,"componentType":5126,"count":2000000000,"type":"VEC3"})", R"({"POSITION":0})"},
            {"negative count (was std::length_error)", R"({"buffer":0,"byteOffset":0,"byteLength":12})", R"({"bufferView":0,"componentType":5126,"count":-1,"type":"VEC3"})", R"({"POSITION":0})"},
            {"byteStride 0 with huge count", R"({"buffer":0,"byteOffset":0,"byteLength":12,"byteStride":0})", R"({"bufferView":0,"componentType":5126,"count":100000000,"type":"VEC3"})", R"({"POSITION":0})"},
            {"accessor byteOffset 1e300", R"({"buffer":0,"byteOffset":0,"byteLength":12})", R"({"bufferView":0,"byteOffset":1e300,"componentType":5126,"count":1,"type":"VEC3"})", R"({"POSITION":0})"},
            {"negative index accessor offset", R"({"buffer":0,"byteOffset":-2,"byteLength":12})", R"({"bufferView":0,"componentType":5123,"count":3,"type":"SCALAR"})", R"({"POSITION":0})"},
        };
        for (const Bad& b : bad) {
            fm::GLTFModel bm;
            loadGltf(gltfWith(b.view, b.acc, b.attrs), bm);  // must return without crashing; geometry must be empty
            std::size_t verts = 0;
            for (const auto& mesh : bm.meshes) verts += mesh.vertices.size() + mesh.indices.size();
            CHECK(verts == 0, b.name);
        }
        // Short NORMAL accessor (1 element) next to a 1-vertex POSITION is fine; with
        // POSITION of 2 it used to read normals[3..5] past the vector.
        const std::string shortNormals = std::string(R"({"asset":{"version":"2.0"},"meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":1,"COLOR_0":1}}]}],)") +
            R"("buffers":[{"uri":"data:application/octet-stream;base64,AAAAAAAAgD8AAABAAABAQAAAgEAAAKBA","byteLength":24}],)"
            R"("bufferViews":[{"buffer":0,"byteLength":24},{"buffer":0,"byteLength":12}],)"
            R"("accessors":[{"bufferView":0,"componentType":5126,"count":2,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":1,"type":"VEC3"}]})";
        fm::GLTFModel sm;
        CHECK(loadGltf(shortNormals, sm) && sm.meshes.size() == 1 && sm.meshes[0].vertices.size() == 2 &&
              sm.meshes[0].vertices[1].normal[0] == 0.0f,
              "short NORMAL / TEXCOORD / COLOR accessors are dropped, not over-read");

        fm::GLTFModel gm;
        const std::string g = triangleGlb(true);
        CHECK(loadGltf(g, gm) && gm.meshes.size() == 1 && gm.meshes[0].vertices.size() == 3 && gm.meshes[0].indices.size() == 3,
              "GLB triangle (big-endian header, as the loader reads today) loads");
        std::string hugeChunk = g;
        hugeChunk[12] = char(0xFF); hugeChunk[13] = char(0xFF); hugeChunk[14] = char(0xFF); hugeChunk[15] = char(0xF0);
        fm::GLTFModel hm;
        CHECK(!loadGltf(hugeChunk, hm), "GLB chunk length 0xFFFFFFF0 rejected");
    }

    // ------------------------------------------------------------------ fuzz
    const char* itersEnv = std::getenv("FM_FUZZ_ITERS");
    const char* seedEnv = std::getenv("FM_FUZZ_SEED");
    const int iters = itersEnv ? std::max(1, std::atoi(itersEnv)) : 3000;
    const std::uint64_t seed = seedEnv ? std::strtoull(seedEnv, nullptr, 10) : 20261231ull;
    std::printf("-- fuzz: seed %llu, %d iterations per format --\n", static_cast<unsigned long long>(seed), iters);
    {
        Rng r(seed);
        std::vector<std::uint8_t> pngSeed;
        {
            fm::Image src(5, 3, fm::ImageFormat::RGBA8);
            for (int i = 0; i < 5 * 3 * 4; ++i) src.data()[i] = std::uint8_t(i * 17);
            fm::png::encode(src, pngSeed);
        }
        Bytes bmpSeed = bmp(3, 2, 24, 24);
        for (std::size_t i = 54; i < bmpSeed.size(); ++i) bmpSeed[i] = std::uint8_t(i);
        Bytes tgaSeed = tga(3, 2, 2, 32, 24);
        const std::vector<Bytes> imageSeeds = {bytesOf(k_jpg420), bytesOf(k_jpg444), bytesOf(k_jpggray), bytesOf(k_jpgprog),
                                               pngSeed, bmpSeed, tgaSeed};
        const char* imageNames[] = {"jpg420", "jpg444", "jpggray", "jpgprog", "png", "bmp", "tga"};
        const auto t0 = std::chrono::steady_clock::now();
        long decoded = 0, slowest = 0;
        for (std::size_t s = 0; s < imageSeeds.size(); ++s)
            for (int i = 0; i < iters; ++i) {
                const Bytes in = mutate(r, imageSeeds[s]);
                const auto a = std::chrono::steady_clock::now();
                fm::Image img;
                if (loadImage(in, img)) {
                    ++decoded;
                    if (img.width() <= 0 || img.height() <= 0 || !img.data()) { CHECK(false, imageNames[s]); break; }
                    volatile std::uint8_t sink = img.data()[std::size_t(img.width()) * img.height() * img.channels() - 1];
                    (void)sink;
                }
                const long ms = long(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - a).count());
                slowest = std::max(slowest, ms);
            }
        const std::vector<std::string> gltfSeeds = {triangleGlb(true), triangleGlb(false),
            gltfWith(R"({"buffer":0,"byteOffset":0,"byteLength":12})", R"({"bufferView":0,"componentType":5126,"count":1,"type":"VEC3"})",
                     R"({"POSITION":0,"NORMAL":0,"TEXCOORD_0":0,"COLOR_0":0})")};
        long gltfOk = 0;
        for (const std::string& sd : gltfSeeds)
            for (int i = 0; i < iters; ++i) {
                std::string in = sd;
                if (sd[0] == '{' || r.chance(50)) in = mutateJson(r, in);
                if (r.chance(60)) { Bytes b(in.begin(), in.end()); b = mutate(r, b); in.assign(b.begin(), b.end()); }
                fm::GLTFModel gm;
                if (loadGltf(in, gm)) ++gltfOk;
                for (const auto& mesh : gm.meshes)
                    for (const auto& v : mesh.vertices) { volatile float f = v.position[0] + v.normal[0] + v.uv[0] + v.color[0]; (void)f; }
            }
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("  images: %d inputs, %ld decoded, slowest %ld ms; glTF: %d inputs, %ld loaded; %.1f s\n",
                    int(imageSeeds.size()) * iters, decoded, slowest, int(gltfSeeds.size()) * iters, gltfOk, secs);
        CHECK(slowest < 5000, "no image input takes 5 s or more to decode");
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
