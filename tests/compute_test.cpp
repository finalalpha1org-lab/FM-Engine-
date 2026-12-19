// FM Engine — Compute Shaders test (Step 18o)
//
// Test groups:
//   1. Compute pipeline creation (Null backend)
//   2. Compute buffer/texture bindings on the command list
//   3. GPU dispatch — groups recorded, pipeline bound
//   4. CPU dispatch — kernel execution writes output
//   5. Real kernels — map (scale), particle-style update
//   6. Error handling — no kernel, null output, empty grid

#include "rendering/Compute.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        if (cond) {                                                         \
            ++gPass;                                                        \
        } else {                                                            \
            ++gFail;                                                        \
            std::printf("FAIL: %s\n", msg);                                 \
        }                                                                   \
    } while (0)

int main() {
    using namespace fm;
    using namespace fm::nullrhi;

    // ==================================================================
    // Group 1: Compute pipeline creation
    // ==================================================================
    {
        NullBackend backend;
        auto pipeline = backend.createComputePipeline();
        CHECK(pipeline != nullptr, "createComputePipeline returns a pipeline");
        CHECK(pipeline && pipeline->isValid(), "compute pipeline is valid");
        CHECK(pipeline && pipeline->isComputePipeline(),
              "pipeline reports as a compute pipeline");

        // A regular pipeline is not a compute pipeline.
        auto mesh = backend.createPipeline();
        CHECK(mesh && !mesh->isComputePipeline(),
              "graphics pipeline is not a compute pipeline");
    }

    // ==================================================================
    // Group 2: Compute buffer/texture bindings
    // ==================================================================
    {
        NullBackend backend;
        auto cmd = backend.createCommandList();
        auto nullCmd = dynamic_cast<NullCommandList*>(cmd.get());
        CHECK(nullCmd != nullptr, "command list created");

        // Create a buffer and bind it as a compute buffer.
        auto buf = backend.createBuffer(256);
        CHECK(buf != nullptr, "compute buffer created");
        cmd->setComputeBuffer(buf.get(), 0);
        CHECK(nullCmd->computeBuffers[0] == buf.get(),
              "compute buffer bound at slot 0");

        // Bind at a higher slot.
        auto buf2 = backend.createBuffer(128);
        cmd->setComputeBuffer(buf2.get(), 2);
        CHECK(nullCmd->computeBuffers[2] == buf2.get(),
              "compute buffer bound at slot 2");
        CHECK(nullCmd->computeBuffers[1] == nullptr,
              "unbound compute slot is null");

        // Bind a compute texture.
        auto tex = backend.createTexture(16, 16, RHITextureFormat::RGBA8);
        CHECK(tex != nullptr, "compute texture created");
        cmd->setComputeTexture(tex.get(), 1);
        CHECK(nullCmd->computeTextures[1] == tex.get(),
              "compute texture bound at slot 1");
    }

    // ==================================================================
    // Group 3: GPU dispatch — groups recorded, pipeline bound
    // ==================================================================
    {
        NullBackend backend;
        auto pipeline = backend.createComputePipeline();
        auto cmd = backend.createCommandList();
        auto nullCmd = dynamic_cast<NullCommandList*>(cmd.get());

        cmd->setPipeline(pipeline.get());
        cmd->dispatch(4, 2, 3);

        CHECK(nullCmd->dispatches.size() == 1, "one dispatch recorded");
        if (!nullCmd->dispatches.empty()) {
            const NullCommandList::DispatchRecord& rec =
                nullCmd->dispatches.back();
            CHECK(rec.groupsX == 4, "dispatch groupsX");
            CHECK(rec.groupsY == 2, "dispatch groupsY");
            CHECK(rec.groupsZ == 3, "dispatch groupsZ");
            CHECK(rec.pipeline == pipeline.get(),
                  "dispatch records the bound compute pipeline");
        }

        // 2D and 1D dispatch forms.
        cmd->dispatch(8);
        CHECK(nullCmd->dispatches.size() == 2, "1D dispatch recorded");
        if (nullCmd->dispatches.size() >= 2) {
            CHECK(nullCmd->dispatches[1].groupsX == 8 &&
                      nullCmd->dispatches[1].groupsY == 1 &&
                      nullCmd->dispatches[1].groupsZ == 1,
                  "1D dispatch defaults Y/Z to 1");
        }
    }

    // ==================================================================
    // Group 4: CPU dispatch — kernel execution writes output
    // ==================================================================
    {
        NullBackend backend;

        // Output buffer: 16 floats.
        ComputeBuffer out;
        out.buffer = backend.createBuffer(16 * sizeof(float)).release();
        out.elementSize = sizeof(float);
        out.elementCount = 16;

        // Kernel: write the work-item index into each element.
        ComputeKernel kernel;
        kernel.groupSizeX = 4;
        kernel.workItemCount = 16;
        kernel.fn = [](std::uint32_t i, float* out, std::size_t,
                       const float* const*, const std::vector<std::size_t>&)
            -> std::uint32_t {
            out[0] = static_cast<float>(i);
            return 1;
        };

        ComputePass pass;
        pass.bindBuffer(out, 0);
        std::uint32_t executed = pass.dispatchCpu(kernel, kernel.workItemCount);
        CHECK(executed == 16, "CPU dispatch executes all work items");

        // Verify the output buffer was written.
        float* data = static_cast<float*>(out.buffer->map());
        bool allCorrect = true;
        for (int i = 0; i < 16; ++i) {
            if (std::abs(data[i] - static_cast<float>(i)) > 1e-5f) {
                allCorrect = false;
                break;
            }
        }
        out.buffer->unmap();
        CHECK(allCorrect, "CPU kernel wrote work-item indices into output");
        delete out.buffer;
    }

    // ==================================================================
    // Group 5: Real kernels — map (scale) and particle-style update
    // ==================================================================
    {
        NullBackend backend;

        // ---- Map kernel: out[i] = in[i] * 2 ----
        // Input buffer: 8 floats.
        auto inBufOwner = backend.createBuffer(8 * sizeof(float));
        RHIBuffer* inBuf = inBufOwner.get();
        float inputs[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        inBuf->upload(inputs, sizeof(inputs));

        ComputeBuffer inCB;
        inCB.buffer = inBuf;
        inCB.elementSize = sizeof(float);
        inCB.elementCount = 8;

        ComputeBuffer outCB;
        outCB.buffer = backend.createBuffer(8 * sizeof(float)).release();
        outCB.elementSize = sizeof(float);
        outCB.elementCount = 8;

        ComputeKernel mapKernel;
        mapKernel.groupSizeX = 4;
        mapKernel.workItemCount = 8;
        mapKernel.fn = [](std::uint32_t i, float* out, std::size_t,
                          const float* const* inputs,
                          const std::vector<std::size_t>&) -> std::uint32_t {
            // inputs[0] is the mapped input buffer; out[0] = in[i] * 2.
            out[0] = inputs[0][i] * 2.0f;
            return 1;
        };

        ComputePass pass;
        pass.bindBuffer(outCB, 0);
        pass.bindBuffer(inCB, 1);
        std::uint32_t executed = pass.dispatchCpu(mapKernel, 8);
        CHECK(executed == 8, "map kernel dispatched");

        float* outData = static_cast<float*>(outCB.buffer->map());
        bool mapOk = true;
        for (int i = 0; i < 8; ++i) {
            // input[i] = i+1, so out[i] = (i+1)*2
            if (std::abs(outData[i] - (static_cast<float>(i) + 1.0f) * 2.0f) >
                1e-5f) {
                mapOk = false;
                break;
            }
        }
        outCB.buffer->unmap();
        CHECK(mapOk, "map kernel wrote input*2 into output");
        delete outCB.buffer;

        // ---- Particle-style update: out[i] = in[i] + gravity ----
        auto pinOwner = backend.createBuffer(4 * sizeof(float));
        RHIBuffer* pinBuf = pinOwner.get();
        float pIn[4] = {10, 20, 30, 40};
        pinBuf->upload(pIn, sizeof(pIn));

        ComputeBuffer pinCB;
        pinCB.buffer = pinBuf;
        pinCB.elementSize = sizeof(float);
        pinCB.elementCount = 4;

        ComputeBuffer poutCB;
        poutCB.buffer = backend.createBuffer(4 * sizeof(float)).release();
        poutCB.elementSize = sizeof(float);
        poutCB.elementCount = 4;

        const float gravity = -9.81f;
        ComputeKernel particleKernel;
        particleKernel.groupSizeX = 2;
        particleKernel.workItemCount = 4;
        particleKernel.fn = [gravity](std::uint32_t i, float* out, std::size_t,
                                      const float* const* inputs,
                                      const std::vector<std::size_t>&)
            -> std::uint32_t {
            // inputs[0] is the mapped input (initial positions); apply
            // one gravity step: out = in + gravity.
            out[0] = inputs[0][i] + gravity;
            return 1;
        };

        ComputePass ppass;
        ppass.bindBuffer(poutCB, 0);
        ppass.bindBuffer(pinCB, 1);
        ppass.dispatchCpu(particleKernel, 4);

        float* pout = static_cast<float*>(poutCB.buffer->map());
        bool particleOk = true;
        for (int i = 0; i < 4; ++i) {
            // pIn = {10,20,30,40}; out[i] = pIn[i] + gravity
            if (std::abs(pout[i] - (pIn[i] + gravity)) > 1e-4f) {
                particleOk = false;
                break;
            }
        }
        poutCB.buffer->unmap();
        CHECK(particleOk, "particle-style kernel applied gravity offset");
        delete poutCB.buffer;
    }

    // ==================================================================
    // Group 6: Error handling
    // ==================================================================
    {
        NullBackend backend;

        // No kernel function → no execution.
        ComputeKernel empty;
        ComputePass pass;
        auto outBuf = backend.createBuffer(4 * sizeof(float));
        ComputeBuffer out;
        out.buffer = outBuf.get();
        out.elementSize = sizeof(float);
        out.elementCount = 4;
        pass.bindBuffer(out, 0);
        CHECK(pass.dispatchCpu(empty, 4) == 0, "no kernel fn → no execution");

        // No output buffer → no execution.
        ComputeKernel kernel;
        kernel.fn = [](std::uint32_t, float*, std::size_t,
                       const float* const*, const std::vector<std::size_t>&)
            -> std::uint32_t { return 0; };
        ComputePass pass2;  // no buffers bound
        CHECK(pass2.dispatchCpu(kernel, 4) == 0, "no output buffer → no exec");

        // Zero work items → no execution.
        ComputePass pass3;
        pass3.bindBuffer(out, 0);
        CHECK(pass3.dispatchCpu(kernel, 0) == 0, "zero work items → no exec");

        // GPU dispatch with no compute pipeline still records the
        // dispatch (the Null backend records unconditionally; a real
        // backend would validate).
        auto cmd = backend.createCommandList();
        cmd->dispatch(2, 1, 1);
        auto nullCmd = dynamic_cast<NullCommandList*>(cmd.get());
        CHECK(nullCmd && nullCmd->dispatches.size() == 1,
              "GPU dispatch records even without explicit pipeline set");
    }

    std::printf("\n==== compute_test: %d checks, %d failed ====\n",
                gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
