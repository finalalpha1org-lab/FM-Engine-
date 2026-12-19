// ============================================================================
// FM Engine — Compute Shaders (Step 18o)
// ----------------------------------------------------------------------------
// A GPU compute pipeline over the RHI, plus a headless CPU execution
// path so compute kernels are testable without a real GPU.
//
//   * ComputePipeline — wraps an RHI compute pipeline (created via
//     RHIDevice::createComputePipeline) with a work-group size and
//     kernel metadata.
//   * ComputeBuffer — describes a storage buffer bound to a compute
//     slot (element size + element count).
//   * ComputeKernel — a compute workload: a work-group size and a CPU
//     function that maps a work-item index to its output. The same
//     kernel can be dispatched on the GPU (via the RHI) or executed
//     CPU-side for deterministic, headless testing.
//   * ComputePass — records a dispatch: binds compute buffers and
//     textures, then issues the RHI dispatch over a 3D group grid.
//     For the CPU path it runs the kernel function over every work
//     item, writing into the bound output buffer.
//
// This mirrors the engine's renderer pattern: the RHI records the
// dispatch (real backends execute the GPU kernel); the CPU path
// mirrors the same computation so the system is fully testable with
// the Null backend.
// ============================================================================
#pragma once

#include "../core/Math.h"
#include "../rhi/RHI.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace fm {

// A storage buffer bound to a compute slot.
struct ComputeBuffer {
    RHIBuffer* buffer = nullptr;
    std::size_t elementSize = 4;  // bytes per element (default float)
    std::size_t elementCount = 0;

    std::size_t byteSize() const {
        return elementSize * elementCount;
    }
};

    // A compute workload: a work-group size (threads per group) and a CPU
    // kernel function. The function receives the global work-item index
    // (0 .. workItemCount-1), a pointer to this work item's output slot
    // in the output buffer, and the mapped input buffers. This is the
    // headless execution path; on a real GPU the same kernel is
    // expressed as a WGSL/SPIR-V compute shader launched by the RHI
    // dispatch.
    struct ComputeKernel {
        // Threads per work group in each dimension.
        std::uint32_t groupSizeX = 8;
        std::uint32_t groupSizeY = 1;
        std::uint32_t groupSizeZ = 1;

        // Total work items the kernel covers (groupsX*groupSizeX × ...).
        // Computed by computeGroupCount() when dispatching.
        std::uint32_t workItemCount = 0;

        // CPU kernel: maps a work-item index to its output. `out` is the
        // mapped output buffer; `outStride` is the element stride between
        // consecutive work items (in floats). `inputs` are the mapped
        // input buffers (slot 1..N); `inputStrides` gives each buffer's
        // float-element count. Returns the number of floats written.
        std::function<std::uint32_t(std::uint32_t workItem,
                                    float* out, std::size_t outStride,
                                    const float* const* inputs,
                                    const std::vector<std::size_t>& inputStrides)>
            fn;

    // Number of groups needed to cover `count` work items along X.
    std::uint32_t groupsForCount(std::uint32_t count) const {
        std::uint32_t gs = groupSizeX > 0 ? groupSizeX : 1;
        return (count + gs - 1) / gs;
    }
};

// Wraps an RHI compute pipeline with kernel metadata.
class ComputePipeline {
public:
    ComputePipeline(RHIDevice& device, const ComputeKernel& kernel)
        : device_(device), kernel_(kernel) {
        pipeline_ = device_.createComputePipeline();
    }

    bool valid() const { return pipeline_ != nullptr; }
    RHIPipeline* pipeline() const {
        return pipeline_ ? pipeline_.get() : nullptr;
    }
    const ComputeKernel& kernel() const { return kernel_; }

private:
    RHIDevice& device_;
    ComputeKernel kernel_;
    std::unique_ptr<RHIPipeline> pipeline_;
};

// Records a compute dispatch: binds compute buffers/textures and
// issues the RHI dispatch (GPU path) or runs the kernel CPU-side
// (headless path).
class ComputePass {
public:
    // Binds a storage buffer to a compute slot.
    void bindBuffer(const ComputeBuffer& buffer, std::uint32_t slot = 0) {
        buffers_.resize(std::max<std::size_t>(buffers_.size(), slot + 1));
        buffers_[slot] = buffer;
    }

    // Binds a read-only storage texture to a compute slot.
    void bindTexture(RHITexture* texture, std::uint32_t slot = 0) {
        textures_.resize(std::max<std::size_t>(textures_.size(), slot + 1));
        textures_[slot] = texture;
    }

    // Issues the dispatch on the GPU via the RHI. Binds the compute
    // pipeline and all bound buffers/textures, then records the
    // dispatch over the group grid. Returns the group counts used.
    std::uint32_t dispatchGpu(RHICommandList& cmd,
                              RHIPipeline* computePipeline,
                              std::uint32_t groupsX,
                              std::uint32_t groupsY = 1,
                              std::uint32_t groupsZ = 1) {
        cmd.setPipeline(computePipeline);
        for (std::size_t i = 0; i < buffers_.size(); ++i) {
            if (buffers_[i].buffer)
                cmd.setComputeBuffer(buffers_[i].buffer,
                                     static_cast<std::uint32_t>(i));
        }
        for (std::size_t i = 0; i < textures_.size(); ++i) {
            if (textures_[i])
                cmd.setComputeTexture(
                    textures_[i], static_cast<std::uint32_t>(i));
        }
        cmd.dispatch(groupsX, groupsY, groupsZ);
        return groupsX * groupsY * groupsZ;
    }

    // Runs the kernel CPU-side over `workItemCount` items, writing
    // into the bound output buffer (slot 0). This mirrors the GPU
    // dispatch so the computation is deterministic and testable
    // headless. Returns the number of work items executed.
    std::uint32_t dispatchCpu(const ComputeKernel& kernel,
                              std::uint32_t workItemCount) {
        if (!kernel.fn || workItemCount == 0)
            return 0;

        // Output buffer is slot 0.
        if (buffers_.empty() || !buffers_[0].buffer)
            return 0;
        ComputeBuffer& out = buffers_[0];
        if (out.elementCount == 0)
            return 0;

        float* outData = static_cast<float*>(out.buffer->map());
        if (!outData)
            return 0;

        // Map the input buffers (slots 1..N) and collect their
        // pointers + element counts.
        std::vector<float*> inputPtrs;
        std::vector<std::size_t> inputStrides;
        std::vector<void*> mappedRaw;  // keep mapped until after kernel
        for (std::size_t i = 1; i < buffers_.size(); ++i) {
            if (!buffers_[i].buffer || buffers_[i].elementCount == 0)
                continue;
            float* inData = static_cast<float*>(buffers_[i].buffer->map());
            if (!inData)
                continue;
            inputPtrs.push_back(inData);
            inputStrides.push_back(buffers_[i].elementCount);
            mappedRaw.push_back(buffers_[i].buffer);
        }

        // Element stride between consecutive work items (in floats).
        std::size_t outStride = out.elementSize / sizeof(float);
        if (outStride == 0)
            outStride = 1;

        // Run the kernel over every work item.
        for (std::uint32_t i = 0; i < workItemCount; ++i) {
            kernel.fn(i, outData + static_cast<std::size_t>(i) * outStride,
                      outStride, inputPtrs.data(), inputStrides);
        }

        out.buffer->unmap();
        for (void* b : mappedRaw)
            static_cast<RHIBuffer*>(b)->unmap();
        return workItemCount;
    }

    const std::vector<ComputeBuffer>& buffers() const { return buffers_; }

private:
    std::vector<ComputeBuffer> buffers_;
    std::vector<RHITexture*> textures_;
};

} // namespace fm
