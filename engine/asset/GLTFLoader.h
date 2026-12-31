// ============================================================================
// FM Engine — GLTFLoader (ported from tinygltf, MIT licensed)
// ----------------------------------------------------------------------------
// A glTF 2.0 / GLB loader. Ported from tinygltf
// (https://github.com/syoyo/tinygltf, MIT licensed), a compact glTF 2.0
// parser. This port extracts the essential loading logic: JSON parsing of
// the glTF manifest, GLB binary chunk handling, and vertex/index data
// extraction into FM Engine's mesh data structures.
//
// Supported:
//   * .gltf (JSON + external .bin or embedded base64 buffers)
//   * .glb (binary container with JSON + BIN chunks)
//   * Meshes: positions, normals, UVs, colors, indices
//   * Multiple primitives (triangles)
//   * Node hierarchy (transforms)
//   * Materials (basic PBR properties)
//
// Usage:
//   fm::GLTFModel model;
//   if (fm::GLTFLoader::loadFile("model.glb", model)) { ... }
// ============================================================================
#pragma once

#include "core/JSON.h"
#include "../animation/AnimationClip.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>

namespace fm {

// ============================================================================
// glTF data structures
// ============================================================================

struct GLTFVertex {
    float position[3];
    float normal[3];
    float uv[2];
    float color[4];
};

struct GLTFMesh {
    std::vector<GLTFVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::string name;
};

struct GLTFNode {
    float translation[3] = {0, 0, 0};
    float rotation[4] = {0, 0, 0, 1};  // quaternion
    float scale[3] = {1, 1, 1};
    std::string name;
    int mesh = -1;  // index into meshes array
    std::vector<int> children;
};

struct GLTFMaterial {
    std::string name;
    float baseColor[4] = {1, 1, 1, 1};
    float metallic = 0.0f;
    float roughness = 1.0f;
};

// glTF animation structures (Step 26j).
//
// A glTF animation consists of channels (target node + sampler) and
// samplers (input/output accessor pairs with interpolation mode).
// This loader converts glTF animations into FM Engine AnimationClips.

struct GLTFAnimationSampler {
    int inputAccessor = -1;    // accessor index for time values (SCALAR)
    int outputAccessor = -1;   // accessor index for TRS values (VEC3/VEC4)
    std::string interpolation = "LINEAR";  // LINEAR, STEP, CUBICSPLINE
};

struct GLTFAnimationChannel {
    int samplerIndex = -1;
    int targetNode = -1;
    std::string targetPath;  // "translation", "rotation", "scale", "weights"
};

struct GLTFAnimation {
    std::string name;
    std::vector<GLTFAnimationChannel> channels;
    std::vector<GLTFAnimationSampler> samplers;
};

struct GLTFModel {
    std::vector<GLTFMesh> meshes;
    std::vector<GLTFNode> nodes;
    std::vector<GLTFMaterial> materials;
    std::vector<GLTFAnimation> animations;       // raw glTF animation data
    std::vector<AnimationClip> animationClips;   // converted FM Engine clips
    float aabbMin[3] = {0, 0, 0};
    float aabbMax[3] = {0, 0, 0};
};

class GLTFLoader {
public:
    // Load a .gltf or .glb file from disk.
    static bool loadFile(const char* path, GLTFModel& out);

    // Load from memory.
    static bool loadMemory(const std::uint8_t* data, std::size_t size,
                           const std::string& baseDir, GLTFModel& out);

    // Load a GLB binary container.
    static bool loadGLB(const std::uint8_t* data, std::size_t size,
                        GLTFModel& out);

    // Load a .gltf JSON file (with optional base directory for .bin files).
    static bool loadGLTF(const std::uint8_t* data, std::size_t size,
                         const std::string& baseDir, GLTFModel& out);

    // Convert a loaded glTF animation into an FM Engine AnimationClip.
    // `animationIndex` selects which animation from the model to convert.
    // `nodeIndexMap` maps glTF node indices to FM Engine bone indices
    // (typically the node's index in the model's nodes array, or a
    // user-provided mapping). If nullptr, the node index is used directly.
    static AnimationClip convertAnimation(const GLTFModel& model,
                                          int animationIndex,
                                          const std::vector<int>* nodeIndexMap = nullptr);

    // Decode base64 data (for embedded buffers in .gltf).
    static bool decodeBase64(const std::string& b64,
                              std::vector<std::uint8_t>& out);

    // Internal: convert a raw glTF animation into an AnimationClip.
    // Requires the buffer, accessors, and bufferViews from the glTF JSON.
    static AnimationClip convertAnimationInternal(
        const GLTFAnimation& anim,
        const std::vector<std::uint8_t>& buffer,
        const std::vector<fm::JSONValue>& accessors,
        const std::vector<fm::JSONValue>& bufferViews,
        const std::vector<int>* nodeIndexMap);

private:
    // Internal loader with optional preloaded binary data.
    static bool loadGLTF(const std::uint8_t* data, std::size_t size,
                         const std::string& baseDir, GLTFModel& out,
                         const std::vector<std::uint8_t>* preloadedBin);

    // Parse accessor data (positions, normals, UVs, indices).
    static bool parseAccessor(const fm::JSONValue& accessor,
                              const std::vector<std::uint8_t>& buffer,
                              const std::vector<fm::JSONValue>& bufferViews,
                              std::vector<float>& outFloats,
                              std::vector<std::uint32_t>& outInts,
                              int components);

    // Read a float vector from bufferView at the given offset.
    static bool readFloats(const std::vector<std::uint8_t>& buffer,
                           const fm::JSONValue& bufferView,
                           std::size_t byteOffset, int count, int components,
                           std::vector<float>& out);
};

// ============================================================================
// Base64 decoder
// ============================================================================

inline bool GLTFLoader::decodeBase64(const std::string& b64,
                                     std::vector<std::uint8_t>& out) {
    static const int table[256] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 62, -1, -1, -1, 63,
        52, 53, 54, 55, 56, 57, 58, 59, 60, 61, -1, -1, -1, -1, -1, -1,
        -1,  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14,
        15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, -1, -1, -1, -1, -1,
        -1, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40,
        41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, -1, -1, -1, -1, -1,
    };

    out.clear();
    std::uint32_t val = 0; int bits = -8;
    for (char c : b64) {
        if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
        int d = table[static_cast<unsigned char>(c)];
        if (d < 0) return false;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<std::uint8_t>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return true;
}

// ============================================================================
// Float reading from buffer
// ============================================================================

// Validates an accessor's byte range against the buffer *before* anything is
// allocated. All arithmetic is 64-bit (wasm32's size_t is 32-bit and the old
// `start + i * stride` wrapped), offsets / strides / counts come from the
// file and may be negative or absurd, and the element count is bounded by the
// buffer size so a 50-byte file cannot request gigabytes (the Wasm build has
// no exceptions: std::bad_alloc / std::length_error abort the module).
inline bool gltfAccessorRange(std::size_t bufferSize, std::int64_t viewOffset,
                              std::int64_t accessorOffset, std::int64_t count,
                              std::int64_t stride, std::int64_t elementSize,
                              std::uint64_t& startOut) {
    if (viewOffset < 0 || accessorOffset < 0 || count < 0 || elementSize <= 0) return false;
    if (stride < elementSize || stride > (1 << 16)) return false;  // spec: 4..252; be lenient, never < element
    const std::uint64_t size = bufferSize;
    const std::uint64_t start = static_cast<std::uint64_t>(viewOffset) + static_cast<std::uint64_t>(accessorOffset);
    if (start > size) return false;
    if (count == 0) { startOut = start; return true; }
    // last byte = start + (count-1)*stride + elementSize, compared without overflow.
    const std::uint64_t room = size - start;
    if (static_cast<std::uint64_t>(elementSize) > room) return false;
    if (static_cast<std::uint64_t>(count - 1) > (room - static_cast<std::uint64_t>(elementSize)) / static_cast<std::uint64_t>(stride))
        return false;
    startOut = start;
    return true;
}

inline std::int64_t gltfInt(const fm::JSONValue& obj, const char* key, std::int64_t def) {
    const fm::JSONValue* v = obj.find(key);
    return v ? v->as_int64() : def;
}

inline bool GLTFLoader::readFloats(const std::vector<std::uint8_t>& buffer,
                                   const fm::JSONValue& bufferView,
                                   std::size_t byteOffset, int count,
                                   int components, std::vector<float>& out) {
    out.clear();
    if (components < 1 || components > 16) return false;
    const std::int64_t typeSize = 4;  // float32
    const std::int64_t elementSize = typeSize * components;
    const std::int64_t viewOffset = gltfInt(bufferView, "byteOffset", 0);  // spec default 0
    const std::int64_t byteStride = gltfInt(bufferView, "byteStride", elementSize);  // default: tightly packed
    std::uint64_t start = 0;
    if (static_cast<std::uint64_t>(byteOffset) > static_cast<std::uint64_t>(INT64_MAX)) return false;
    if (!gltfAccessorRange(buffer.size(), viewOffset, static_cast<std::int64_t>(byteOffset), count,
                           byteStride, elementSize, start))
        return false;

    out.resize(static_cast<std::size_t>(count) * static_cast<std::size_t>(components));
    for (int i = 0; i < count; ++i) {
        const std::size_t base = static_cast<std::size_t>(start + static_cast<std::uint64_t>(i) * static_cast<std::uint64_t>(byteStride));
        // memcpy: glTF does not guarantee 4-byte alignment of the source.
        std::memcpy(&out[static_cast<std::size_t>(i) * components], buffer.data() + base,
                    static_cast<std::size_t>(elementSize));
    }
    return true;
}

inline bool GLTFLoader::parseAccessor(
    const fm::JSONValue& accessor,
    const std::vector<std::uint8_t>& buffer,
    const std::vector<fm::JSONValue>& bufferViews,
    std::vector<float>& outFloats,
    std::vector<std::uint32_t>& outInts,
    int components) {
    if (accessor.find("bufferView") == nullptr) return false;
    const fm::JSONValue* viewIdx = accessor.find("bufferView");
    int viewIndex = viewIdx->as_int();

    if (viewIndex < 0 || viewIndex >= static_cast<int>(bufferViews.size()))
        return false;
    const fm::JSONValue& bv = bufferViews[viewIndex];

    const int count = accessor.find("count") ? accessor.find("count")->as_int() : 0;
    if (count < 0) return false;
    std::string type = accessor.find("type") ? accessor.find("type")->as_string() : "";

    const std::int64_t accessorOffset = gltfInt(accessor, "byteOffset", 0);
    if (accessorOffset < 0) return false;
    const std::size_t byteOffset = static_cast<std::size_t>(accessorOffset);

    int compType = 0;
    if (accessor.find("componentType") != nullptr)
        compType = accessor.find("componentType")->as_int();

    // Index accessors (unsigned int 5125 / unsigned short 5123) use SCALAR type.
    if (type == "SCALAR" && (compType == 5125 || compType == 5123)) {
        const std::int64_t typeSize = (compType == 5125) ? 4 : 2;
        const std::int64_t viewOffset = gltfInt(bv, "byteOffset", 0);
        const std::int64_t byteStride = gltfInt(bv, "byteStride", typeSize);
        std::uint64_t start = 0;
        outInts.clear();
        if (!gltfAccessorRange(buffer.size(), viewOffset, accessorOffset, count, byteStride, typeSize, start))
            return false;
        outInts.resize(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) {
            const std::size_t pos = static_cast<std::size_t>(start + static_cast<std::uint64_t>(i) * static_cast<std::uint64_t>(byteStride));
            if (compType == 5125) {
                std::uint32_t v;
                std::memcpy(&v, buffer.data() + pos, 4);
                outInts[i] = v;
            } else {
                std::uint16_t v;
                std::memcpy(&v, buffer.data() + pos, 2);
                outInts[i] = v;
            }
        }
        return true;
    }

    // Float attribute accessors.
    if (type == "VEC3" || type == "VEC4" || type == "VEC2" || type == "SCALAR") {
        if (!readFloats(buffer, bv, byteOffset, count, components, outFloats))
            return false;
    }

    return false;
}

// ============================================================================
// Memory loading
// ============================================================================

inline bool GLTFLoader::loadMemory(const std::uint8_t* data, std::size_t size,
                                   const std::string& baseDir, GLTFModel& out) {
    if (!data || size < 4) return false;

    // GLB binary container.
    if (data[0] == 0x67 && data[1] == 0x6C &&
        data[2] == 0x54 && data[3] == 0x46)  // "glTF"
        return loadGLB(data, size, out);

    // .gltf JSON.
    return loadGLTF(data, size, baseDir, out);
}

// ============================================================================
// GLB loader
// =============================================================================

inline bool GLTFLoader::loadGLB(const std::uint8_t* data, std::size_t size,
                                GLTFModel& out) {
    if (size < 12) return false;
    // GLB header: magic (0x46546C67 "glTF"), version (2), total length.
    std::uint32_t magic = (data[0] << 24) | (data[1] << 16) |
                          (data[2] << 8) | data[3];
    if (magic != 0x676C5446) return false;  // "glTF"

    std::uint32_t version = (data[4] << 24) | (data[5] << 16) |
                            (data[6] << 8) | data[7];
    if (version != 2) return false;

    std::size_t pos = 12;
    std::string jsonText;
    std::vector<std::uint8_t> binData;

    // Read chunks.
    while (pos + 8 <= size) {
        std::uint32_t chunkLength = (data[pos] << 24) | (data[pos + 1] << 16) |
                                    (data[pos + 2] << 8) | data[pos + 3];
        std::uint32_t chunkType = (data[pos + 4] << 24) | (data[pos + 5] << 16) |
                                  (data[pos + 6] << 8) | data[pos + 7];
        pos += 8;

        if (static_cast<std::uint64_t>(pos) + chunkLength > size) return false;

        if (chunkType == 0x4A534F4E) {  // "JSON"
            jsonText.assign(reinterpret_cast<const char*>(data + pos),
                           chunkLength);
        } else if (chunkType == 0x42494E00) {  // "BIN"
            binData.insert(binData.end(), data + pos, data + pos + chunkLength);
        }
        pos += chunkLength;
        // Chunks are aligned to 4-byte boundaries.
        pos += (4 - (pos & 3)) & 3;
        if (pos > size) break;
    }

    if (jsonText.empty()) return false;

    return loadGLTF(reinterpret_cast<const std::uint8_t*>(jsonText.data()),
                    jsonText.size(), "", out, &binData);
}

// ============================================================================
// glTF JSON loader
// ============================================================================

inline bool GLTFLoader::loadGLTF(const std::uint8_t* data, std::size_t size,
                                 const std::string& baseDir, GLTFModel& out,
                                 const std::vector<std::uint8_t>* preloadedBin) {
    // Parse JSON.
    fm::JSONValue root;
    std::string err;
    if (!fm::JSONValue::parse(reinterpret_cast<const char*>(data), size,
                              root, &err))
        return false;

    // Resolve buffers.
    std::vector<std::vector<std::uint8_t>> buffers;
    std::vector<fm::JSONValue> bufferViews;
    std::vector<fm::JSONValue> accessors;

    if (root.find("buffers") != nullptr) {
        for (const auto& buf : root.find("buffers")->as_array()) {
            std::vector<std::uint8_t> bin;
            if (buf.find("uri") != nullptr) {
                std::string uri = buf.find("uri")->as_string();
                if (uri.empty() && preloadedBin) {
                    bin = *preloadedBin;
                } else if (uri.size() > 5 && uri.substr(0, 5) == "data:") {
                    // base64 data URI.
                    std::size_t comma = uri.find(',');
                    if (comma != std::string::npos) {
                        std::string dataPart = uri.substr(comma + 1);
                        decodeBase64(dataPart, bin);
                    }
                } else {
                    // External file — read from baseDir.
                    std::string path = baseDir + uri;
                    std::FILE* f = std::fopen(path.c_str(), "rb");
                    if (f) {
                        std::fseek(f, 0, SEEK_END);
                        long sz = std::ftell(f);
                        std::fseek(f, 0, SEEK_SET);
                        // ftell() is -1 on error (resize(SIZE_MAX) would throw).
                        if (sz > 0 && static_cast<unsigned long>(sz) <= (1ul << 30)) {
                            bin.resize(static_cast<std::size_t>(sz));
                            bin.resize(std::fread(bin.data(), 1, static_cast<std::size_t>(sz), f));
                        }
                        std::fclose(f);
                    }
                }
            } else if (preloadedBin) {
                bin = *preloadedBin;
            }
            buffers.push_back(std::move(bin));
        }
    }

    if (root.find("bufferViews") != nullptr)
        bufferViews = root.find("bufferViews")->as_array();
    if (root.find("accessors") != nullptr)
        accessors = root.find("accessors")->as_array();

    // Parse meshes.
    if (root.find("meshes") != nullptr) {
        for (const auto& meshJson : root.find("meshes")->as_array()) {
            GLTFMesh mesh;
            if (meshJson.find("name") != nullptr)
                mesh.name = meshJson.find("name")->as_string();

            if (meshJson.find("primitives") != nullptr) {
                for (const auto& prim : meshJson.find("primitives")->as_array()) {
                    // Get indices.
                    int idxAccessor = prim.find("indices") ?
                        prim.find("indices")->as_int() : -1;
                    if (idxAccessor >= 0 && idxAccessor < static_cast<int>(accessors.size())) {
                        std::vector<float> idxFloats;
                        parseAccessor(accessors[idxAccessor],
                                      buffers.empty() ? std::vector<std::uint8_t>{} : buffers[0],
                                      bufferViews,
                                      idxFloats, mesh.indices, 1);
                    }

                    // Get position accessor.
                    int posAccessor = prim.find("attributes") &&
                                      prim.find("attributes")->find("POSITION") ?
                        prim.find("attributes")->find("POSITION")->as_int() : -1;

                    std::vector<float> positions;
                    if (posAccessor >= 0 && posAccessor < static_cast<int>(accessors.size())) {
                        parseAccessor(accessors[posAccessor],
                                      buffers.empty() ? std::vector<std::uint8_t>{} : buffers[0],
                                      bufferViews,
                                      positions, mesh.indices, 3);
                    }

                    int vertexCount = positions.empty() ? 0 :
                        static_cast<int>(positions.size()) / 3;

                    // Parse normals.
                    std::vector<float> normals;
                    int normAccessor = prim.find("attributes") &&
                                       prim.find("attributes")->find("NORMAL") ?
                        prim.find("attributes")->find("NORMAL")->as_int() : -1;
                    if (normAccessor >= 0 && normAccessor < static_cast<int>(accessors.size())) {
                        parseAccessor(accessors[normAccessor],
                                      buffers.empty() ? std::vector<std::uint8_t>{} : buffers[0],
                                      bufferViews,
                                      normals, mesh.indices, 3);
                    }

                    // Parse UVs.
                    std::vector<float> uvs;
                    int uvAccessor = prim.find("attributes") &&
                                     prim.find("attributes")->find("TEXCOORD_0") ?
                        prim.find("attributes")->find("TEXCOORD_0")->as_int() : -1;
                    if (uvAccessor >= 0 && uvAccessor < static_cast<int>(accessors.size())) {
                        parseAccessor(accessors[uvAccessor],
                                      buffers.empty() ? std::vector<std::uint8_t>{} : buffers[0],
                                      bufferViews,
                                      uvs, mesh.indices, 2);
                    }

                    // Parse colors.
                    std::vector<float> colors;
                    int colorAccessor = prim.find("attributes") &&
                                        prim.find("attributes")->find("COLOR_0") ?
                        prim.find("attributes")->find("COLOR_0")->as_int() : -1;
                    if (colorAccessor >= 0 && colorAccessor < static_cast<int>(accessors.size())) {
                        parseAccessor(accessors[colorAccessor],
                                      buffers.empty() ? std::vector<std::uint8_t>{} : buffers[0],
                                      bufferViews,
                                      colors, mesh.indices, 4);
                    }

                    // An attribute accessor may hold fewer elements than
                    // POSITION (the old code then read past the vector).
                    const std::size_t vc = static_cast<std::size_t>(vertexCount);
                    if (normals.size() < vc * 3) normals.clear();
                    if (uvs.size() < vc * 2) uvs.clear();
                    if (colors.size() < vc * 4) colors.clear();

                    // Build vertices.
                    mesh.vertices.resize(vertexCount);
                    for (int i = 0; i < vertexCount; ++i) {
                        mesh.vertices[i].position[0] =
                            positions[static_cast<std::size_t>(i) * 3 + 0];
                        mesh.vertices[i].position[1] =
                            positions[static_cast<std::size_t>(i) * 3 + 1];
                        mesh.vertices[i].position[2] =
                            positions[static_cast<std::size_t>(i) * 3 + 2];

                        if (!normals.empty()) {
                            mesh.vertices[i].normal[0] =
                                normals[static_cast<std::size_t>(i) * 3 + 0];
                            mesh.vertices[i].normal[1] =
                                normals[static_cast<std::size_t>(i) * 3 + 1];
                            mesh.vertices[i].normal[2] =
                                normals[static_cast<std::size_t>(i) * 3 + 2];
                        }

                        if (!uvs.empty()) {
                            mesh.vertices[i].uv[0] =
                                uvs[static_cast<std::size_t>(i) * 2 + 0];
                            mesh.vertices[i].uv[1] =
                                uvs[static_cast<std::size_t>(i) * 2 + 1];
                        }

                        if (!colors.empty()) {
                            mesh.vertices[i].color[0] =
                                colors[static_cast<std::size_t>(i) * 4 + 0];
                            mesh.vertices[i].color[1] =
                                colors[static_cast<std::size_t>(i) * 4 + 1];
                            mesh.vertices[i].color[2] =
                                colors[static_cast<std::size_t>(i) * 4 + 2];
                            mesh.vertices[i].color[3] =
                                colors[static_cast<std::size_t>(i) * 4 + 3];
                        } else {
                            mesh.vertices[i].color[0] = 1;
                            mesh.vertices[i].color[1] = 1;
                            mesh.vertices[i].color[2] = 1;
                            mesh.vertices[i].color[3] = 1;
                        }
                    }
                }
            }
            out.meshes.push_back(std::move(mesh));
        }
    }

    // Parse nodes.
    if (root.find("nodes") != nullptr) {
        for (const auto& nodeJson : root.find("nodes")->as_array()) {
            GLTFNode node;
            if (nodeJson.find("name") != nullptr)
                node.name = nodeJson.find("name")->as_string();

            if (nodeJson.find("translation") != nullptr) {
                const auto& t = nodeJson.find("translation")->as_array();
                if (t.size() >= 3) {
                    node.translation[0] = t[0].as_double();
                    node.translation[1] = t[1].as_double();
                    node.translation[2] = t[2].as_double();
                }
            }
            if (nodeJson.find("rotation") != nullptr) {
                const auto& r = nodeJson.find("rotation")->as_array();
                if (r.size() >= 4) {
                    node.rotation[0] = r[0].as_double();
                    node.rotation[1] = r[1].as_double();
                    node.rotation[2] = r[2].as_double();
                    node.rotation[3] = r[3].as_double();
                }
            }
            if (nodeJson.find("scale") != nullptr) {
                const auto& s = nodeJson.find("scale")->as_array();
                if (s.size() >= 3) {
                    node.scale[0] = s[0].as_double();
                    node.scale[1] = s[1].as_double();
                    node.scale[2] = s[2].as_double();
                }
            }
            if (nodeJson.find("mesh") != nullptr)
                node.mesh = nodeJson.find("mesh")->as_int();
            if (nodeJson.find("children") != nullptr) {
                for (const auto& c : nodeJson.find("children")->as_array())
                    node.children.push_back(c.as_int());
            }
            out.nodes.push_back(std::move(node));
        }
    }

    // Parse materials.
    if (root.find("materials") != nullptr) {
        for (const auto& matJson : root.find("materials")->as_array()) {
            GLTFMaterial mat;
            if (matJson.find("name") != nullptr)
                mat.name = matJson.find("name")->as_string();

            if (matJson.find("pbrMetallicRoughness") != nullptr) {
                const auto& pbr = matJson.find("pbrMetallicRoughness");
                if (pbr->find("baseColorFactor") != nullptr) {
                    const auto& bc = pbr->find("baseColorFactor")->as_array();
                    if (bc.size() >= 4) {
                        mat.baseColor[0] = bc[0].as_double();
                        mat.baseColor[1] = bc[1].as_double();
                        mat.baseColor[2] = bc[2].as_double();
                        mat.baseColor[3] = bc[3].as_double();
                    }
                }
                if (pbr->find("metallicFactor") != nullptr)
                    mat.metallic = pbr->find("metallicFactor")->as_double();
                if (pbr->find("roughnessFactor") != nullptr)
                    mat.roughness = pbr->find("roughnessFactor")->as_double();
            }
            out.materials.push_back(std::move(mat));
        }
    }

    // Parse animations (Step 26j).
    if (root.find("animations") != nullptr) {
        for (const auto& animJson : root.find("animations")->as_array()) {
            GLTFAnimation anim;
            if (animJson.find("name") != nullptr)
                anim.name = animJson.find("name")->as_string();

            // Parse samplers.
            if (animJson.find("samplers") != nullptr) {
                for (const auto& samplerJson : animJson.find("samplers")->as_array()) {
                    GLTFAnimationSampler sampler;
                    if (samplerJson.find("input") != nullptr)
                        sampler.inputAccessor = samplerJson.find("input")->as_int();
                    if (samplerJson.find("output") != nullptr)
                        sampler.outputAccessor = samplerJson.find("output")->as_int();
                    if (samplerJson.find("interpolation") != nullptr)
                        sampler.interpolation = samplerJson.find("interpolation")->as_string();
                    anim.samplers.push_back(sampler);
                }
            }

            // Parse channels.
            if (animJson.find("channels") != nullptr) {
                for (const auto& channelJson : animJson.find("channels")->as_array()) {
                    GLTFAnimationChannel channel;
                    if (channelJson.find("sampler") != nullptr)
                        channel.samplerIndex = channelJson.find("sampler")->as_int();
                    if (channelJson.find("target") != nullptr) {
                        const auto& target = channelJson.find("target");
                        if (target->find("node") != nullptr)
                            channel.targetNode = target->find("node")->as_int();
                        if (target->find("path") != nullptr)
                            channel.targetPath = target->find("path")->as_string();
                    }
                    anim.channels.push_back(channel);
                }
            }
            out.animations.push_back(std::move(anim));
        }
    }

    // Convert raw glTF animations to FM Engine AnimationClips.
    if (!out.animations.empty() && !buffers.empty()) {
        for (const auto& anim : out.animations) {
            AnimationClip clip = convertAnimationInternal(
                anim, buffers[0], accessors, bufferViews, nullptr);
            out.animationClips.push_back(std::move(clip));
        }
    }

    // Compute AABB from positions.
    bool first = true;
    for (const auto& mesh : out.meshes) {
        for (const auto& v : mesh.vertices) {
            if (first) {
                out.aabbMin[0] = out.aabbMax[0] = v.position[0];
                out.aabbMin[1] = out.aabbMax[1] = v.position[1];
                out.aabbMin[2] = out.aabbMax[2] = v.position[2];
                first = false;
            } else {
                out.aabbMin[0] = std::min(out.aabbMin[0], v.position[0]);
                out.aabbMin[1] = std::min(out.aabbMin[1], v.position[1]);
                out.aabbMin[2] = std::min(out.aabbMin[2], v.position[2]);
                out.aabbMax[0] = std::max(out.aabbMax[0], v.position[0]);
                out.aabbMax[1] = std::max(out.aabbMax[1], v.position[1]);
                out.aabbMax[2] = std::max(out.aabbMax[2], v.position[2]);
            }
        }
    }

    return !out.meshes.empty() || !out.nodes.empty();
}

// Public wrapper with preloadedBin (default nullptr).
inline bool GLTFLoader::loadGLTF(const std::uint8_t* data, std::size_t size,
                                 const std::string& baseDir, GLTFModel& out) {
    return loadGLTF(data, size, baseDir, out, nullptr);
}

// ============================================================================
// File loading
// ============================================================================

inline bool GLTFLoader::loadFile(const char* path, GLTFModel& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) { std::fclose(f); return false; }

    std::vector<std::uint8_t> buf(static_cast<std::size_t>(sz));
    std::size_t read = std::fread(buf.data(), 1, static_cast<std::size_t>(sz), f);
    std::fclose(f);
    if (read != static_cast<std::size_t>(sz)) return false;

    // Determine format by magic bytes.
    if (buf.size() >= 4 && buf[0] == 0x47 && buf[1] == 0x6C &&
        buf[2] == 0x54 && buf[3] == 0x46)  // "glTF"
        return loadGLB(buf.data(), buf.size(), out);

    // .gltf JSON — base directory is the file's directory.
    std::string baseDir;
    std::size_t lastSlash = 0;
    for (std::size_t i = 0; i < strlen(path); ++i) {
        if (path[i] == '/' || path[i] == '\\')
            lastSlash = i + 1;
    }
    baseDir = std::string(path, lastSlash);

    return loadGLTF(buf.data(), buf.size(), baseDir, out);
}

// ============================================================================
// Animation conversion (Step 26j)
// ============================================================================

// Internal: converts a raw glTF animation into an FM Engine AnimationClip.
// Reads time and TRS values from accessors in the binary buffer.
inline AnimationClip GLTFLoader::convertAnimationInternal(
    const GLTFAnimation& anim,
    const std::vector<std::uint8_t>& buffer,
    const std::vector<fm::JSONValue>& accessors,
    const std::vector<fm::JSONValue>& bufferViews,
    const std::vector<int>* nodeIndexMap) {

    AnimationClip clip;
    clip.name = anim.name.empty() ? "animation" : anim.name;

    for (const auto& channel : anim.channels) {
        if (channel.samplerIndex < 0 ||
            channel.samplerIndex >= static_cast<int>(anim.samplers.size()))
            continue;

        const auto& sampler = anim.samplers[channel.samplerIndex];
        if (sampler.inputAccessor < 0 || sampler.outputAccessor < 0)
            continue;

        // Determine bone index.
        int boneIndex = channel.targetNode;
        if (nodeIndexMap && channel.targetNode >= 0 &&
            channel.targetNode < static_cast<int>(nodeIndexMap->size())) {
            boneIndex = nodeIndexMap->at(channel.targetNode);
        }

        // Read time values (SCALAR float32).
        std::vector<float> times;
        std::vector<float> tmpF;
        std::vector<std::uint32_t> tmpI;
        if (sampler.inputAccessor < static_cast<int>(accessors.size())) {
            parseAccessor(accessors[sampler.inputAccessor], buffer,
                          bufferViews, tmpF, tmpI, 1);
            times = tmpF;
        }
        if (times.empty()) continue;

        // Read output values (VEC3 for translation/scale, VEC4 for rotation).
        int components = (channel.targetPath == "rotation") ? 4 : 3;
        std::vector<float> values;
        if (sampler.outputAccessor < static_cast<int>(accessors.size())) {
            parseAccessor(accessors[sampler.outputAccessor], buffer,
                          bufferViews, values, tmpI, components);
        }
        if (values.empty()) continue;

        // Build keyframes.
        AnimationTrack track;
        track.boneIndex = boneIndex;
        int numKeyframes = static_cast<int>(times.size());
        int valuesPerKf = components;

        // Clamp numKeyframes to available values.
        if (static_cast<int>(values.size()) < numKeyframes * valuesPerKf)
            numKeyframes = static_cast<int>(values.size()) / valuesPerKf;

        for (int k = 0; k < numKeyframes; ++k) {
            AnimKeyframe kf;
            kf.time = times[k];
            std::size_t base = static_cast<std::size_t>(k) * valuesPerKf;

            if (channel.targetPath == "translation") {
                kf.position = Vec3(values[base], values[base + 1], values[base + 2]);
            } else if (channel.targetPath == "scale") {
                kf.scale = Vec3(values[base], values[base + 1], values[base + 2]);
            } else if (channel.targetPath == "rotation") {
                kf.rotation = Quat(values[base], values[base + 1],
                                   values[base + 2], values[base + 3]);
            }
            // "weights" path (morph targets) is not supported in AnimationClip.
            track.addKeyframe(kf);
        }

        if (!track.keyframes.empty())
            clip.tracks.push_back(std::move(track));
    }

    clip.computeDuration();
    return clip;
}

// Public: returns a copy of the pre-converted animation clip at the given
// index. If the model was loaded with animations, the clips are already
// converted during loadGLTF.
inline AnimationClip GLTFLoader::convertAnimation(
    const GLTFModel& model, int animationIndex,
    const std::vector<int>* nodeIndexMap) {

    // If pre-converted clips exist, return a copy.
    if (animationIndex >= 0 &&
        animationIndex < static_cast<int>(model.animationClips.size())) {
        return model.animationClips[animationIndex];
    }

    // Fallback: convert from raw animation data (without buffer access,
    // this returns an empty clip — the buffer is not stored in the model).
    AnimationClip clip;
    if (animationIndex >= 0 &&
        animationIndex < static_cast<int>(model.animations.size())) {
        const auto& anim = model.animations[animationIndex];
        clip.name = anim.name.empty() ? "animation" : anim.name;
    }
    return clip;
}

} // namespace fm
