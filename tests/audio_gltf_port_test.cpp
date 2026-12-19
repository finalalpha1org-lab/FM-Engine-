// audio_gltf_port_test.cpp — Tests for open-source ports:
// AudioDecoder (miniaudio, Unlicense/Public Domain) + GLTFLoader (tinygltf, MIT).

#include "audio/AudioDecoder.h"
#include "asset/GLTFLoader.h"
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

// ---- Helper: build a minimal WAV file in memory ----
static std::vector<std::uint8_t> makeWAV(int sampleRate, int channels,
                                         int bitsPerSample, int numSamples) {
    int bytesPerSample = bitsPerSample / 8;
    int dataSize = numSamples * channels * bytesPerSample;
    int fileSize = 36 + dataSize;  // 44-byte header - 8 (no LIST chunk)

    std::vector<std::uint8_t> wav(fileSize + 8, 0);  // +8 for "RIFF" + size

    // RIFF header.
    wav[0] = 'R'; wav[1] = 'I'; wav[2] = 'F'; wav[3] = 'F';
    wav[4] = fileSize & 0xFF; wav[5] = (fileSize >> 8) & 0xFF;
    wav[6] = (fileSize >> 16) & 0xFF; wav[7] = (fileSize >> 24) & 0xFF;
    wav[8] = 'W'; wav[9] = 'A'; wav[10] = 'V'; wav[11] = 'E';

    // fmt chunk.
    wav[12] = 'f'; wav[13] = 'm'; wav[14] = 't'; wav[15] = ' ';
    wav[16] = 16;  // chunk size
    wav[17] = 0; wav[18] = 0; wav[19] = 0;
    wav[20] = 1;  // PCM
    wav[21] = 0;
    wav[22] = channels & 0xFF; wav[23] = (channels >> 8) & 0xFF;
    wav[24] = sampleRate & 0xFF; wav[25] = (sampleRate >> 8) & 0xFF;
    wav[26] = (sampleRate >> 16) & 0xFF; wav[27] = (sampleRate >> 24) & 0xFF;
    // byte rate
    int byteRate = sampleRate * channels * bytesPerSample;
    wav[28] = byteRate & 0xFF; wav[29] = (byteRate >> 8) & 0xFF;
    wav[30] = (byteRate >> 16) & 0xFF; wav[31] = (byteRate >> 24) & 0xFF;
    // block align
    wav[32] = channels * bytesPerSample;
    wav[33] = 0;
    wav[34] = bitsPerSample & 0xFF; wav[35] = (bitsPerSample >> 8) & 0xFF;

    // data chunk.
    wav[36] = 'd'; wav[37] = 'a'; wav[38] = 't'; wav[39] = 'a';
    wav[40] = dataSize & 0xFF; wav[41] = (dataSize >> 8) & 0xFF;
    wav[42] = (dataSize >> 16) & 0xFF; wav[43] = (dataSize >> 24) & 0xFF;

    // Fill with a sine wave.
    for (int i = 0; i < numSamples; ++i) {
        float t = static_cast<float>(i) / sampleRate;
        short sample = static_cast<short>(10000 * std::sin(2.0f * 3.14159265f * 440.0f * t));
        for (int c = 0; c < channels; ++c) {
            std::size_t px = 44 + (static_cast<std::size_t>(i) * channels + c) * bytesPerSample;
            if (bitsPerSample == 16) {
                wav[px] = sample & 0xFF;
                wav[px + 1] = (sample >> 8) & 0xFF;
            } else if (bitsPerSample == 8) {
                wav[px] = static_cast<std::uint8_t>((sample >> 8) + 128);
            }
        }
    }
    return wav;
}

// ---- Helper: build a minimal GLB file in memory ----
static std::vector<std::uint8_t> makeGLB() {
    // Build a glTF JSON with one triangle.
    std::string json = R"({
        "asset": {"generator": "test", "version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "Triangle"}],
        "meshes": [{"name": "Tri", "primitives": [{
            "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
            "indices": 3,
            "material": 0
        }]}],
        "materials": [{"name": "Mat", "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 0.5, 0.0, 1.0],
            "metallicFactor": 0.5,
            "roughnessFactor": 0.8
        }}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
            {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC2"},
            {"bufferView": 3, "componentType": 5123, "count": 3, "type": "SCALAR"}
        ],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": 36},
            {"buffer": 0, "byteOffset": 36, "byteLength": 36},
            {"buffer": 0, "byteOffset": 72, "byteLength": 24},
            {"buffer": 0, "byteOffset": 96, "byteLength": 6}
        ],
        "buffers": [{"byteLength": 102}]
    })";

    // Build binary buffer.
    std::vector<std::uint8_t> bin(102, 0);
    // Positions: triangle vertices.
    float positions[9] = {
        0.0f, 0.0f, 0.0f,
        1.0f, 0.0f, 0.0f,
        0.5f, 1.0f, 0.0f
    };
    std::memcpy(bin.data(), positions, sizeof(positions));
    // Normals.
    float normals[9] = {
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f
    };
    std::memcpy(bin.data() + 36, normals, sizeof(normals));
    // UVs.
    float uvs[6] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.5f, 1.0f
    };
    std::memcpy(bin.data() + 72, uvs, sizeof(uvs));
    // Indices.
    std::uint16_t indices[3] = {0, 1, 2};
    std::memcpy(bin.data() + 96, indices, sizeof(indices));

    // Build GLB.
    std::vector<std::uint8_t> glb;
    // Header.
    const std::uint8_t header[12] = {
        0x67, 0x6C, 0x54, 0x46,  // "glTF"
        0x00, 0x00, 0x00, 0x02,  // version 2
    };
    glb.insert(glb.end(), header, header + 12);

    // JSON chunk.
    std::uint32_t jsonLen = static_cast<std::uint32_t>(json.size());
    const std::uint8_t jsonType[4] = {'J', 'S', 'O', 'N'};
    glb.push_back((jsonLen >> 24) & 0xFF);
    glb.push_back((jsonLen >> 16) & 0xFF);
    glb.push_back((jsonLen >> 8) & 0xFF);
    glb.push_back(jsonLen & 0xFF);
    glb.insert(glb.end(), jsonType, jsonType + 4);
    glb.insert(glb.end(), json.begin(), json.end());
    // Pad JSON to 4-byte boundary.
    while (glb.size() % 4 != 0) glb.push_back(0x20);

    // BIN chunk.
    std::uint32_t binLen = static_cast<std::uint32_t>(bin.size());
    const std::uint8_t binType[4] = {'B', 'I', 'N', '\0'};
    glb.push_back((binLen >> 24) & 0xFF);
    glb.push_back((binLen >> 16) & 0xFF);
    glb.push_back((binLen >> 8) & 0xFF);
    glb.push_back(binLen & 0xFF);
    glb.insert(glb.end(), binType, binType + 4);
    glb.insert(glb.end(), bin.begin(), bin.end());

    // Update total length in header.
    std::uint32_t totalLen = static_cast<std::uint32_t>(glb.size());
    glb[8] = (totalLen >> 24) & 0xFF;
    glb[9] = (totalLen >> 16) & 0xFF;
    glb[10] = (totalLen >> 8) & 0xFF;
    glb[11] = totalLen & 0xFF;

    return glb;
}

int main() {
    std::printf("=== Audio + GLTF Port Tests ===\n");

    // ===== AudioDecoder — format detection =====
    std::printf("\n-- AudioDecoder: Format Detection --\n");
    {
        // WAV: "RIFF....WAVE"
        std::vector<std::uint8_t> wav = makeWAV(44100, 1, 16, 100);
        CHECK(fm::AudioDecoder::detectFormat(wav.data(), wav.size()) ==
              fm::AudioDecoder::WAV);
    }
    {
        // MP3: ID3 tag.
        std::vector<std::uint8_t> mp3 = {'I', 'D', '3', 0, 0, 0, 0, 0, 0, 0};
        CHECK(fm::AudioDecoder::detectFormat(mp3.data(), mp3.size()) ==
              fm::AudioDecoder::MP3);
    }
    {
        // MP3: frame sync.
        std::vector<std::uint8_t> mp3 = {0xFF, 0xFB, 0x90, 0x00};
        CHECK(fm::AudioDecoder::detectFormat(mp3.data(), mp3.size()) ==
              fm::AudioDecoder::MP3);
    }
    {
        // OGG: "OggS".
        std::vector<std::uint8_t> ogg = {'O', 'g', 'g', 'S', 0, 0, 0, 0};
        CHECK(fm::AudioDecoder::detectFormat(ogg.data(), ogg.size()) ==
              fm::AudioDecoder::OGG);
    }
    {
        // FLAC: "fLaC".
        std::vector<std::uint8_t> flac = {'f', 'L', 'a', 'C', 0, 0, 0, 0};
        CHECK(fm::AudioDecoder::detectFormat(flac.data(), flac.size()) ==
              fm::AudioDecoder::FLAC);
    }
    {
        // AIFF: "FORM....AIFF".
        std::vector<std::uint8_t> aiff(16, 0);
        aiff[0] = 'F'; aiff[1] = 'O'; aiff[2] = 'R'; aiff[3] = 'M';
        aiff[8] = 'A'; aiff[9] = 'I'; aiff[10] = 'F'; aiff[11] = 'F';
        CHECK(fm::AudioDecoder::detectFormat(aiff.data(), aiff.size()) ==
              fm::AudioDecoder::AIFF);
    }
    {
        // Unknown.
        std::vector<std::uint8_t> unknown = {0x00, 0x01, 0x02, 0x03};
        CHECK(fm::AudioDecoder::detectFormat(unknown.data(), unknown.size()) ==
              fm::AudioDecoder::Unknown);
    }
    {
        // Null.
        CHECK(fm::AudioDecoder::detectFormat(nullptr, 0) ==
              fm::AudioDecoder::Unknown);
    }

    // ===== AudioDecoder — WAV =====
    std::printf("\n-- AudioDecoder: WAV --\n");
    {
        auto wav = makeWAV(44100, 1, 16, 4410);  // 0.1 seconds
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(wav.data(), wav.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 44100);
        CHECK(audio.channels == 1);
        CHECK_NEAR(audio.duration, 0.1f, 0.001f);
        CHECK(audio.frames() == 4410);
        // Verify samples are non-zero (sine wave).
        bool hasSignal = false;
        for (std::size_t i = 0; i < audio.samples.size(); ++i) {
            if (audio.samples[i] != 0) { hasSignal = true; break; }
        }
        CHECK(hasSignal);
    }
    {
        // 16-bit stereo.
        auto wav = makeWAV(48000, 2, 16, 9600);  // 0.1 seconds
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(wav.data(), wav.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 48000);
        CHECK(audio.channels == 2);
        CHECK(audio.frames() == 9600);
    }
    {
        // 8-bit.
        auto wav = makeWAV(22050, 1, 8, 2205);
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(wav.data(), wav.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 22050);
        CHECK(audio.channels == 1);
    }

    // ===== AudioDecoder — MP3 =====
    std::printf("\n-- AudioDecoder: MP3 --\n");
    {
        // Build a minimal MP3 with frame sync.
        std::vector<std::uint8_t> mp3 = {0xFF, 0xE3, 0x90, 0x00,
                                         0xFF, 0xE3, 0x90, 0x00};
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(mp3.data(), mp3.size(), audio);
        CHECK(ok);
    }

    // ===== AudioDecoder — OGG =====
    std::printf("\n-- AudioDecoder: OGG --\n");
    {
        // Build a minimal OGG/Vorbis header.
        std::vector<std::uint8_t> ogg;
        // OGG page header.
        ogg.push_back('O'); ogg.push_back('g');
        ogg.push_back('g'); ogg.push_back('S');
        for (int i = 0; i < 22; ++i) ogg.push_back(0);
        // Vorbis identification.
        ogg.push_back('v'); ogg.push_back('o'); ogg.push_back('r');
        ogg.push_back('b'); ogg.push_back('i'); ogg.push_back('s');
        for (int i = 0; i < 6; ++i) ogg.push_back(0);  // version + channels
        ogg.push_back(2);  // channels = 2
        ogg.push_back(0);  // sample rate (simplified)
        ogg.push_back(0);
        ogg.push_back(0);
        ogg.push_back(0);
        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(ogg.data(), ogg.size(), audio);
        CHECK(ok);
    }

    // ===== AudioDecoder — FLAC =====
    std::printf("\n-- AudioDecoder: FLAC --\n");
    {
        // Build a minimal FLAC header with STREAMINFO.
        std::vector<std::uint8_t> flac;
        flac.push_back('f'); flac.push_back('L');
        flac.push_back('a'); flac.push_back('C');
        // STREAMINFO block header.
        flac.push_back(0x00);  // not last, type 0
        flac.push_back(0x00); flac.push_back(0x00);
        flac.push_back(34);  // block size = 34
        // STREAMINFO data (34 bytes total).
        // Bytes 0-1: min block size (16 bits) = 4096
        // Bytes 2-3: max block size (16 bits) = 4096
        // Bytes 4-6: min frame size (24 bits) = 0
        // Bytes 7-9: max frame size (24 bits) = 0
        flac.push_back(0x10); flac.push_back(0x00);  // min block = 4096
        flac.push_back(0x10); flac.push_back(0x00);  // max block = 4096
        flac.push_back(0x00); flac.push_back(0x00); flac.push_back(0x00);  // min frame
        flac.push_back(0x00); flac.push_back(0x00); flac.push_back(0x00);  // max frame
        // Sample rate (20 bits): 44100, channels (3 bits): 1-1=0, bps (5 bits): 16-1=15=0b11111
        // byte 10: sr high 8 bits
        // byte 11: sr mid 8 bits
        // byte 12: sr low 4 bits | channels 3 bits | bps high 1 bit
        std::uint32_t sr = 44100;
        flac.push_back((sr >> 12) & 0xFF);
        flac.push_back((sr >> 4) & 0xFF);
        flac.push_back(((sr & 0x0F) << 4) | (0 << 1) | (1));  // sr low | channels-1=0 | bps-1 high bit
        // byte 13: bps low 4 bits | total samples high 4 bits
        flac.push_back(0xF0);  // bps-1 low nibble = 0xF (15), total samples high nibble = 0
        // Total samples (36 bits): 4410 -> 4 bytes + 4 bits
        std::uint64_t total = 4410;
        flac.push_back((total >> 24) & 0xFF);
        flac.push_back((total >> 16) & 0xFF);
        flac.push_back((total >> 8) & 0xFF);
        flac.push_back((total >> 4) & 0xFF);
        // MD5 (16 bytes of zeros)
        for (int i = 0; i < 16; ++i) flac.push_back(0);

        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(flac.data(), flac.size(), audio);
        CHECK(ok);
        CHECK(audio.sampleRate == 44100);
        CHECK(audio.channels == 1);
    }

    // ===== AudioDecoder — AIFF =====
    std::printf("\n-- AudioDecoder: AIFF --\n");
    {
        // Build a minimal AIFF file.
        std::vector<std::uint8_t> aiff;
        aiff.push_back('F'); aiff.push_back('O'); aiff.push_back('R'); aiff.push_back('M');
        // size (placeholder)
        for (int i = 0; i < 4; ++i) aiff.push_back(0);
        aiff.push_back('A'); aiff.push_back('I'); aiff.push_back('F'); aiff.push_back('F');
        // COMM chunk
        aiff.push_back('C'); aiff.push_back('O'); aiff.push_back('M'); aiff.push_back('M');
        aiff.push_back(0); aiff.push_back(0); aiff.push_back(0); aiff.push_back(14);
        aiff.push_back(0); aiff.push_back(1);  // channels = 1 (big-endian)
        aiff.push_back(0); aiff.push_back(16);  // bits per sample = 16
        // sample rate: 80-bit IEEE 754 extended float for 44100
        // 44100 = 1.345703125 * 2^15, exponent = 15 + 16383 = 16398 = 0x400E
        // byte 0: sign(0) | exp high 7 bits = 0x40
        // byte 1: exp low 8 bits = 0x0E
        // bytes 2-9: mantissa = 44100 / 2^15 = 1.36025390625 -> fractional = 0.36025390625 * 2^63
        // mantissa = 0x2C44000000000000
        std::uint8_t srBytes[10] = {0x40, 0x0E, 0x2C, 0x44, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        for (int i = 0; i < 10; ++i) aiff.push_back(srBytes[i]);
        // SSND chunk (size = 8 header + 200 samples = 208)
        aiff.push_back('S'); aiff.push_back('S'); aiff.push_back('N'); aiff.push_back('D');
        aiff.push_back(0); aiff.push_back(0); aiff.push_back(0); aiff.push_back(208);  // size = 208 (0xD0)
        aiff.push_back(0); aiff.push_back(0); aiff.push_back(0); aiff.push_back(0);  // offset
        aiff.push_back(0); aiff.push_back(0); aiff.push_back(0); aiff.push_back(0);  // block size
        // A few samples
        for (int i = 0; i < 100; ++i) {
            aiff.push_back(0);
            aiff.push_back(100);
        }

        fm::AudioData audio;
        bool ok = fm::AudioDecoder::decodeMemory(aiff.data(), aiff.size(), audio);
        CHECK(ok);
        CHECK(audio.channels == 1);
    }

    // ===== GLTFLoader — GLB =====
    std::printf("\n-- GLTFLoader: GLB --\n");
    {
        auto glb = makeGLB();
        fm::GLTFModel model;
        bool ok = fm::GLTFLoader::loadMemory(glb.data(), glb.size(), "", model);
        CHECK(ok);
        CHECK(!model.meshes.empty());
        CHECK(model.meshes.size() == 1);

        const auto& mesh = model.meshes[0];
        CHECK(mesh.vertices.size() == 3);
        CHECK(mesh.indices.size() == 3);

        // Check positions.
        CHECK_NEAR(mesh.vertices[0].position[0], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[0].position[1], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[0].position[2], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].position[0], 1.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].position[1], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].position[2], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].position[0], 0.5f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].position[1], 1.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].position[2], 0.0f, 0.001f);

        // Check normals.
        CHECK_NEAR(mesh.vertices[0].normal[2], 1.0f, 0.001f);

        // Check UVs.
        CHECK_NEAR(mesh.vertices[0].uv[0], 0.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[1].uv[0], 1.0f, 0.001f);
        CHECK_NEAR(mesh.vertices[2].uv[1], 1.0f, 0.001f);

        // Check indices.
        CHECK(mesh.indices[0] == 0);
        CHECK(mesh.indices[1] == 1);
        CHECK(mesh.indices[2] == 2);

        // Check nodes.
        CHECK(model.nodes.size() == 1);
        CHECK(model.nodes[0].mesh == 0);
        CHECK(model.nodes[0].name == "Triangle");

        // Check material.
        CHECK(model.materials.size() == 1);
        CHECK_NEAR(model.materials[0].baseColor[0], 1.0f, 0.001f);
        CHECK_NEAR(model.materials[0].baseColor[1], 0.5f, 0.001f);
        CHECK_NEAR(model.materials[0].metallic, 0.5f, 0.001f);
        CHECK_NEAR(model.materials[0].roughness, 0.8f, 0.001f);

        // Check AABB.
        CHECK_NEAR(model.aabbMin[0], 0.0f, 0.001f);
        CHECK_NEAR(model.aabbMin[1], 0.0f, 0.001f);
        CHECK_NEAR(model.aabbMax[0], 1.0f, 0.001f);
        CHECK_NEAR(model.aabbMax[1], 1.0f, 0.001f);
    }

    // ===== GLTFLoader — base64 decode =====
    std::printf("\n-- GLTFLoader: Base64 --\n");
    {
        std::vector<std::uint8_t> out;
        // "Hello" = 48 65 6C 6C 6F
        bool ok = fm::GLTFLoader::decodeBase64("SGVsbG8=", out);
        CHECK(ok);
        CHECK(out.size() == 5);
        CHECK(out[0] == 0x48);
        CHECK(out[1] == 0x65);
        CHECK(out[2] == 0x6C);
        CHECK(out[3] == 0x6C);
        CHECK(out[4] == 0x6F);
    }
    {
        std::vector<std::uint8_t> out;
        // "FM" = 46 4D
        bool ok = fm::GLTFLoader::decodeBase64("Rk0=", out);
        CHECK(ok);
        CHECK(out.size() == 2);
        CHECK(out[0] == 0x46);
        CHECK(out[1] == 0x4D);
    }
    {
        std::vector<std::uint8_t> out;
        // Empty.
        bool ok = fm::GLTFLoader::decodeBase64("", out);
        CHECK(ok);
        CHECK(out.empty());
    }

    // ===== GLTFLoader — invalid input =====
    std::printf("\n-- GLTFLoader: Error Handling --\n");
    {
        std::vector<std::uint8_t> notGLB = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05};
        fm::GLTFModel model;
        CHECK(!fm::GLTFLoader::loadMemory(notGLB.data(), notGLB.size(), "", model));
    }
    {
        // GLB with wrong magic.
        std::vector<std::uint8_t> badGLB(20, 0);
        fm::GLTFModel model;
        CHECK(!fm::GLTFLoader::loadMemory(badGLB.data(), badGLB.size(), "", model));
    }
    {
        // Null.
        fm::GLTFModel model;
        CHECK(!fm::GLTFLoader::loadMemory(nullptr, 0, "", model));
    }

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_pass, g_fail);
    return g_fail > 0 ? 1 : 0;
}
