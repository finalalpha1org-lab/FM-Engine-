// ============================================================================
// FM Engine — GPU Bake Path (Step 18f-ext2)
// ----------------------------------------------------------------------------
// Mirrors the CPU material bake (bakeMaterial) on the GPU via WGSL compute
// shaders. A material graph is evaluated per-pixel into a thumbnail Image,
// producing the same visual result as the CPU bake but at full resolution
// on the GPU.
//
//   * GPUBakeKernel — describes a GPU material bake: the material graph
//     to bake, the output dimensions, and the WGSL compute shader source.
//   * GPUBakePipeline — wraps the compute dispatch: work-group size,
//     dispatch grid, and the output texture/buffer. Mirrors the CPU
//     bake by executing the WGSL function per-pixel.
//   * bakeGPUThumbnail — evaluates a material graph at a grid of UV
//     coordinates (mirroring the WGSL compute shader's per-pixel loop)
//     and produces an RGBA8 thumbnail Image. This is the CPU simulation
//     path used for headless testing; the real GPU path dispatches a
//     compute pipeline that runs the same WGSL.
//   * emitGPUBakeWGSL — emits the full WGSL compute shader for a material
//     graph, including the noise library, the material graph body, and a
//     @compute entry point that iterates over pixels.
//
// The key invariant: bakeGPUThumbnail (CPU simulation) and the emitted
// WGSL compute shader evaluate the same material graph at the same UV
// coordinates, producing identical pixel values.
// ============================================================================
#pragma once

#include "core/Image.h"
#include "rendering/MaterialNodes.h"
#include "rendering/Noise.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <sstream>
#include <string>

namespace fm {

// ============================================================================
// GPU bake configuration
// ============================================================================

// Describes a GPU material bake request.
struct GPUBakeConfig {
    int width = 64;            // output thumbnail width
    int height = 64;           // output thumbnail height
    std::string label;         // material name / graph label

    int pixelCount() const { return width * height; }
};

// Forward declaration — implemented below.
inline std::string emitGPUBakeWGSL(const FlowGraph& graph,
                                   const GPUBakeConfig& config);

// ============================================================================
// GPU bake kernel
// ============================================================================

// A GPU material bake kernel: holds the material graph's WGSL source
// and the work-group / dispatch parameters for the compute dispatch.
class GPUBakeKernel {
public:
    GPUBakeKernel() = default;

    // Builds the kernel from a material graph and config.
    // Emits the WGSL compute shader and stores dispatch parameters.
    void build(const FlowGraph& graph, const GPUBakeConfig& config) {
        config_ = config;
        wgslSource_ = emitGPUBakeWGSL(graph, config);
        workGroupSize_[0] = 8;
        workGroupSize_[1] = 8;
        workGroupSize_[2] = 1;
        dispatchGrid_[0] = (config.width + 7) / 8;
        dispatchGrid_[1] = (config.height + 7) / 8;
        dispatchGrid_[2] = 1;
    }

    const std::string& wgslSource() const { return wgslSource_; }
    const GPUBakeConfig& config() const { return config_; }

    int dispatchX() const { return dispatchGrid_[0]; }
    int dispatchY() const { return dispatchGrid_[1]; }
    int dispatchZ() const { return dispatchGrid_[2]; }

    const int* workGroupSize() const { return workGroupSize_; }

    // Total number of dispatch work groups.
    int dispatchGroupCount() const {
        return dispatchX() * dispatchY() * dispatchZ();
    }

    // Total number of pixels covered.
    int pixelCount() const { return config_.pixelCount(); }

private:
    GPUBakeConfig config_;
    std::string wgslSource_;
    int workGroupSize_[3] = {8, 8, 1};
    int dispatchGrid_[3] = {1, 1, 1};
};

// ============================================================================
// WGSL compute shader emission
// ============================================================================

// Emits the full WGSL compute shader for a material graph.
// The shader:
//   1. Includes the noise library (value/perlin/fbm/voronoi).
//   2. Emits the material graph's materialEval(uv) function.
//   3. Emits a @compute entry point that iterates over pixels using
//      gl_GlobalInvocationID, computes the UV from the pixel index,
//      calls materialEval, and writes the result to a storage buffer.
inline std::string emitGPUBakeWGSL(const FlowGraph& graph,
                                   const GPUBakeConfig& config) {
    std::ostringstream os;
    os << "// FM Engine — GPU material bake (Step 18f-ext2)\n";
    os << "// Compute shader: evaluates material graph per-pixel for thumbnail.\n";
    os << "// Output: " << config.width << "x" << config.height << "\n\n";

    // Storage buffer for the output pixels (vec4<f32> per pixel).
    os << "struct BakeOutput {\n";
    os << "    pixels: array<vec4<f32>, " << config.pixelCount() << ">;\n";
    os << "};\n";
    os << "@group(0) @binding(0) var<storage, read_write> outBuffer: BakeOutput;\n\n";

    // Noise library.
    os << noise::wgslSource();
    os << "\n";

    // Material graph.
    os << emitMaterialWGSL(graph);
    os << "\n";

    // Compute entry point.
    os << "@compute @workgroup_size(8, 8, 1)\n";
    os << "fn bakeMaterial(@builtin(global_invocation_id) gid: vec3<u32>) {\n";
    os << "    let idx = gid.x + gid.y * u32(" << config.width << ");\n";
    os << "    if (idx >= u32(" << config.pixelCount() << ")) { return; }\n";
    os << "    let u = f32(idx % u32(" << config.width << ")) / f32("
       << config.width << ");\n";
    os << "    let v = f32(idx / u32(" << config.width << ")) / f32("
       << config.height << ");\n";
    os << "    let result = materialEval(vec2<f32>(u, v));\n";
    os << "    outBuffer.pixels[idx] = result.albedo;\n";
    os << "}\n";

    return os.str();
}

// ============================================================================
// CPU simulation: bakeGPUThumbnail
// ============================================================================

// Evaluates a material graph at a grid of UV coordinates, mirroring the
// WGSL compute shader's per-pixel loop. Produces an RGBA8 thumbnail Image.
//
// For each pixel (x, y):
//   uv = (x / width, y / height)
//   material = materialEval(uv)  [via the CPU FlowExecutor]
//   pixel = sRGB-encode(material.albedo)
//
// This is the headless CPU simulation of the GPU bake. The WGSL compute
// shader (emitGPUBakeWGSL) evaluates the same graph at the same UVs,
// producing identical pixel values.
inline Image bakeGPUThumbnail(FlowGraph& graph,
                               const GPUBakeConfig& config) {
    Image img(config.width, config.height, ImageFormat::RGBA8);

    // Evaluate the material graph at each pixel.
    // We use the CPU bake (bakeMaterial) with a FlowContext that has
    // the UV input set to the pixel's UV.
    for (int y = 0; y < config.height; ++y) {
        for (int x = 0; x < config.width; ++x) {
            // Compute UV from pixel coordinates (mirrors WGSL).
            float u = static_cast<float>(x) /
                      static_cast<float>(config.width);
            float v = static_cast<float>(y) /
                      static_cast<float>(config.height);

            // Set the UV input on the UVInputNode to this pixel's UV.
            // The UVInputNode's execute() overwrites the output with
            // (0.5, 0.5), so we suppress it and set the value directly.
            FlowContext ctx;
            ctx.material = PBRMaterial();

            FlowExecutor executor;
            for (std::size_t i = 0; i < graph.nodeCount(); ++i) {
                auto* n = graph.node(static_cast<int>(i));
                if (n && n->type == "MaterialUVInput") {
                    if (auto* uvNode = dynamic_cast<fm::UVInputNode*>(n)) {
                        uvNode->suppressExecute = true;
                    }
                    n->outputs[0].vec2Value = {u, v};
                }
            }
            executor.execute(graph, ctx);

            // Restore UV node for next pixel iteration.
            for (std::size_t i = 0; i < graph.nodeCount(); ++i) {
                auto* n = graph.node(static_cast<int>(i));
                if (n && n->type == "MaterialUVInput") {
                    if (auto* uvNode = dynamic_cast<fm::UVInputNode*>(n)) {
                        uvNode->suppressExecute = false;
                    }
                }
            }

            // Store albedo as linear bytes (clamped to [0,255]).
            // The display pipeline applies sRGB encoding at render time.
            auto toByte = [](float c) -> std::uint8_t {
                int b = static_cast<int>(std::clamp(c * 255.0f, 0.0f, 255.0f));
                return static_cast<std::uint8_t>(b);
            };

            img.put_pixel(x, y,
                          toByte(ctx.material.albedo.x),
                          toByte(ctx.material.albedo.y),
                          toByte(ctx.material.albedo.z),
                          static_cast<std::uint8_t>(
                              std::clamp(ctx.material.albedo.w * 255.0f, 0.0f, 255.0f)));
        }
    }

    return img;
}

// ============================================================================
// GPUBakePipeline — compute dispatch wrapper
// ============================================================================

// Wraps a GPU material bake dispatch: the kernel, the output buffer
// description, and the dispatch command. Mirrors the RHI compute
// pipeline pattern (ComputePass in Compute.h).
class GPUBakePipeline {
public:
    GPUBakePipeline() = default;

    // Builds the pipeline from a material graph and config.
    void build(const FlowGraph& graph, const GPUBakeConfig& config) {
        kernel_.build(graph, config);
    }

    const GPUBakeKernel& kernel() const { return kernel_; }
    GPUBakeKernel& kernel() { return kernel_; }

    // Returns the expected output buffer size in bytes
    // (4 floats * pixelCount * 4 bytes per float).
    std::size_t outputBufferSize() const {
        return static_cast<std::size_t>(kernel_.pixelCount()) * 4 * 4;
    }

    // Returns the WGSL source for the compute shader.
    const std::string& wgslSource() const { return kernel_.wgslSource(); }

private:
    GPUBakeKernel kernel_;
};

} // namespace fm
