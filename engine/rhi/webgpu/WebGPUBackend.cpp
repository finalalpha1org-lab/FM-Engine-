#include "WebGPUBackend.h"

#include <utility>

namespace fm {

// ---------------------------------------------------------------------------
// WebGPUBackend
// ---------------------------------------------------------------------------

WebGPUBackend::WebGPUBackend(WGPUInstance instance, WGPUAdapter adapter,
                             WGPUDevice device, std::uint32_t targetWidth,
                             std::uint32_t targetHeight)
    : instance_(instance), adapter_(adapter), device_(device) {
    createRenderTarget(targetWidth, targetHeight);
}

WebGPUBackend::~WebGPUBackend() {
    if (renderTargetTexture_)
        wgpuTextureRelease(renderTargetTexture_);
    if (renderTargetView_)
        wgpuTextureViewRelease(renderTargetView_);
    if (device_)
        wgpuDeviceRelease(device_);
    if (adapter_)
        wgpuAdapterRelease(adapter_);
    if (instance_)
        wgpuInstanceRelease(instance_);
}

void WebGPUBackend::createRenderTarget(std::uint32_t width, std::uint32_t height) {
    WGPUTextureDescriptor texDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    texDesc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopyDst;
    texDesc.dimension = WGPUTextureDimension_2D;
    texDesc.size.width = width;
    texDesc.size.height = height;
    texDesc.size.depthOrArrayLayers = 1;
    texDesc.format = WGPUTextureFormat_RGBA8Unorm;
    texDesc.sampleCount = 1;
    texDesc.mipLevelCount = 1;
    renderTargetTexture_ = wgpuDeviceCreateTexture(device_, &texDesc);
    renderTargetView_ = wgpuTextureCreateView(renderTargetTexture_, nullptr);
}

std::unique_ptr<RHIBuffer> WebGPUBackend::createBuffer(std::size_t size) {
    WGPUBufferDescriptor desc = WGPU_BUFFER_DESCRIPTOR_INIT;
    // Vertex + copy-destination so it can be both a vertex buffer and
    // filled from the CPU. MapRead/MapWrite let map()/unmap() work.
    desc.usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_CopyDst |
                 WGPUBufferUsage_MapRead | WGPUBufferUsage_MapWrite;
    desc.size = size;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device_, &desc);
    return std::make_unique<WebGPUBuffer>(device_, buffer, size);
}

std::unique_ptr<RShader> WebGPUBackend::createShader() {
    WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;

    std::string src = webgpu::defaultShaderSource();
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code.data = src.c_str();
    wgsl.code.length = src.size();
    desc.nextInChain = &wgsl.chain;

    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device_, &desc);
    return std::make_unique<WebGPUShader>(device_, module);
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createPipeline() {
    // Build a simple pipeline around the default shader: float3 position
    // at vertex slot 0, opaque color output, view-projection uniform.
    std::string src = webgpu::defaultShaderSource();

    WGPUShaderModuleDescriptor smDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code.data = src.c_str();
    wgsl.code.length = src.size();
    smDesc.nextInChain = &wgsl.chain;
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device_, &smDesc);

    WGPUVertexAttribute positionAttr = WGPU_VERTEX_ATTRIBUTE_INIT;
    positionAttr.format = WGPUVertexFormat_Float32x3;
    positionAttr.offset = 0;
    positionAttr.shaderLocation = 0;

    WGPUVertexBufferLayout vbl = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    vbl.stepMode = WGPUVertexStepMode_Vertex;
    vbl.arrayStride = 12; // 3 floats
    vbl.attributeCount = 1;
    vbl.attributes = &positionAttr;

    WGPUVertexState vertex = WGPU_VERTEX_STATE_INIT;
    vertex.module = module;
    {
        WGPUStringView ep{};
        ep.data = "vs_main";
        ep.length = 6;
        vertex.entryPoint = ep;
    }
    vertex.bufferCount = 1;
    vertex.buffers = &vbl;

    WGPUPrimitiveState primitive = WGPU_PRIMITIVE_STATE_INIT;
    primitive.topology = WGPUPrimitiveTopology_TriangleList;

    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = WGPUTextureFormat_RGBA8Unorm;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    {
        WGPUStringView ep{};
        ep.data = "fs_main";
        ep.length = 6;
        fragment.entryPoint = ep;
    }
    fragment.targetCount = 1;
    fragment.targets = &target;

    // Uniform buffer for the view-projection matrix (binding 0).
    // mat4x4 = 64 bytes, padded to 64 (16 floats).
    constexpr std::size_t kUniformSize = 64;
    WGPUBufferDescriptor ubDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
    ubDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    ubDesc.size = kUniformSize;
    WGPUBuffer uniformBuffer = wgpuDeviceCreateBuffer(device_, &ubDesc);

    // Bind group layout: one uniform buffer binding at index 0.
    WGPUBufferBindingLayout ubLayout = WGPU_BUFFER_BINDING_LAYOUT_INIT;
    ubLayout.type = WGPUBufferBindingType_Uniform;
    ubLayout.hasDynamicOffset = WGPU_FALSE;

    WGPUBindGroupLayoutEntry layoutEntry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    layoutEntry.binding = 0;
    layoutEntry.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    layoutEntry.buffer = ubLayout;

    WGPUBindGroupLayoutDescriptor bgLayoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgLayoutDesc.entryCount = 1;
    bgLayoutDesc.entries = &layoutEntry;
    WGPUBindGroupLayout bgLayout = wgpuDeviceCreateBindGroupLayout(device_, &bgLayoutDesc);

    WGPUPipelineLayoutDescriptor plDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    plDesc.bindGroupLayoutCount = 1;
    plDesc.bindGroupLayouts = &bgLayout;
    WGPUPipelineLayout pipelineLayout = wgpuDeviceCreatePipelineLayout(device_, &plDesc);

    WGPUBindGroupEntry bgEntry = WGPU_BIND_GROUP_ENTRY_INIT;
    bgEntry.binding = 0;
    bgEntry.buffer = uniformBuffer;
    bgEntry.offset = 0;
    bgEntry.size = kUniformSize;

    WGPUBindGroupDescriptor bgDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgDesc.layout = bgLayout;
    bgDesc.entryCount = 1;
    bgDesc.entries = &bgEntry;
    WGPUBindGroup bindGroup = wgpuDeviceCreateBindGroup(device_, &bgDesc);

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = pipelineLayout;
    pipelineDesc.vertex = vertex;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;

    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);
    return std::make_unique<WebGPUPipeline>(device_, pipeline, uniformBuffer, bindGroup);
}

std::unique_ptr<RHICommandList> WebGPUBackend::createCommandList() {
    WGPUCommandEncoderDescriptor encDesc = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device_, &encDesc);
    return std::make_unique<WebGPUCommandList>(device_, encoder, renderTargetView_);
}

void WebGPUBackend::createAsync(
    std::function<void(std::unique_ptr<WebGPUBackend>)> onReady,
    std::function<void(std::string)> onError) {

    struct State {
        std::function<void(std::unique_ptr<WebGPUBackend>)> onReady;
        std::function<void(std::string)> onError;
        WGPUInstance instance = nullptr;
        WGPUAdapter adapter = nullptr;
    };

    auto* state = new State{std::move(onReady), std::move(onError)};

    WGPUInstance instance = wgpuCreateInstance(nullptr);
    if (!instance) {
        state->onError("WebGPU: failed to create instance");
        delete state;
        return;
    }
    state->instance = instance;

    WGPURequestAdapterOptions opts = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    WGPURequestAdapterCallbackInfo cbInfo = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    cbInfo.mode = WGPUCallbackMode_AllowSpontaneous;
    cbInfo.callback = [](WGPURequestAdapterStatus status, WGPUAdapter adapter,
                         WGPUStringView message, void* userdata1, void* userdata2) {
        auto* s = static_cast<State*>(userdata1);
        if (status != WGPURequestAdapterStatus_Success || !adapter) {
            std::string msg = "WebGPU: no suitable adapter";
            if (message.data && message.length)
                msg += ": ";
            if (message.data && message.length)
                msg.append(message.data, message.length);
            s->onError(msg);
            wgpuInstanceRelease(s->instance);
            delete s;
            return;
        }
            s->adapter = adapter;

            WGPURequestDeviceCallbackInfo devCb = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
            devCb.mode = WGPUCallbackMode_AllowSpontaneous;
            devCb.userdata1 = s;
        devCb.callback = [](WGPURequestDeviceStatus status, WGPUDevice device,
                            WGPUStringView message, void* userdata1, void* userdata2) {
            auto* s = static_cast<State*>(userdata1);
            if (status != WGPURequestDeviceStatus_Success || !device) {
                std::string msg = "WebGPU: device request failed";
                s->onError(msg);
                wgpuAdapterRelease(s->adapter);
                wgpuInstanceRelease(s->instance);
                delete s;
                return;
            }
            s->onReady(std::make_unique<WebGPUBackend>(s->instance, s->adapter, device));
            delete s;
        };
        wgpuAdapterRequestDevice(adapter, nullptr, devCb);
    };
    cbInfo.userdata1 = state;

    wgpuInstanceRequestAdapter(instance, &opts, cbInfo);
}

// ---------------------------------------------------------------------------
// WebGPUBuffer
// ---------------------------------------------------------------------------

WebGPUBuffer::~WebGPUBuffer() {
    if (buffer_)
        wgpuBufferRelease(buffer_);
}

void* WebGPUBuffer::map() {
    if (!buffer_)
        return nullptr;
    return wgpuBufferGetMappedRange(buffer_, 0, size_);
}

void WebGPUBuffer::unmap() {
    if (buffer_)
        wgpuBufferUnmap(buffer_);
}

// ---------------------------------------------------------------------------
// WebGPUShader
// ---------------------------------------------------------------------------

WebGPUShader::~WebGPUShader() {
    if (module_)
        wgpuShaderModuleRelease(module_);
}

// ---------------------------------------------------------------------------
// WebGPUPipeline
// ---------------------------------------------------------------------------

WebGPUPipeline::WebGPUPipeline(WGPUDevice device, WGPURenderPipeline pipeline,
                               WGPUBuffer uniformBuffer, WGPUBindGroup bindGroup)
    : device_(device), pipeline_(pipeline), uniformBuffer_(uniformBuffer),
      bindGroup_(bindGroup) {}

WebGPUPipeline::~WebGPUPipeline() {
    if (bindGroup_)
        wgpuBindGroupRelease(bindGroup_);
    if (uniformBuffer_)
        wgpuBufferRelease(uniformBuffer_);
    if (pipeline_)
        wgpuRenderPipelineRelease(pipeline_);
}

void WebGPUPipeline::setViewProjection(const Mat4& viewProjection) {
    if (!uniformBuffer_)
        return;
    // Upload the column-major matrix as 16 floats.
    float data[16];
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row)
            data[col * 4 + row] = viewProjection.m[col][row];
    WGPUQueue queue = wgpuDeviceGetQueue(device_);
    wgpuQueueWriteBuffer(queue, uniformBuffer_, 0, data, sizeof(data));
}

// ---------------------------------------------------------------------------
// WebGPUCommandList
// ---------------------------------------------------------------------------

WebGPUCommandList::WebGPUCommandList(WGPUDevice device, WGPUCommandEncoder encoder,
                                     WGPUTextureView renderTarget)
    : device_(device), encoder_(encoder), renderTarget_(renderTarget) {}

WebGPUCommandList::~WebGPUCommandList() {
    if (pass_)
        wgpuRenderPassEncoderRelease(pass_);
    if (encoder_)
        wgpuCommandEncoderRelease(encoder_);
}

void WebGPUCommandList::setClearColor(const Vec4& color) {
    clearColor_ = color;
}

void WebGPUCommandList::begin() {
    if (!encoder_ || !renderTarget_)
        return;

    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = renderTarget_;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    {
        WGPUColor clear{};
        clear.r = clearColor_.x;
        clear.g = clearColor_.y;
        clear.b = clearColor_.z;
        clear.a = clearColor_.w;
        color.clearValue = clear;
    }

    WGPURenderPassDescriptor passDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    passDesc.colorAttachmentCount = 1;
    passDesc.colorAttachments = &color;

    pass_ = wgpuCommandEncoderBeginRenderPass(encoder_, &passDesc);
}

void WebGPUCommandList::end() {
    if (pass_) {
        wgpuRenderPassEncoderEnd(pass_);
        wgpuRenderPassEncoderRelease(pass_);
        pass_ = nullptr;
    }
}

void WebGPUCommandList::setPipeline(RHIPipeline* pipeline) {
    if (!pass_ || !pipeline)
        return;
    auto* wpipe = dynamic_cast<WebGPUPipeline*>(pipeline);
    if (!wpipe)
        return;
    wgpuRenderPassEncoderSetPipeline(pass_, wpipe->wgpuHandle());
    // Bind the pipeline's uniform (view-projection) group.
    wgpuRenderPassEncoderSetBindGroup(pass_, 0, wpipe->bindGroup(), 0, nullptr);
}

void WebGPUCommandList::setVertexBuffer(RHIBuffer* buffer, std::uint32_t slot) {
    if (!pass_ || !buffer)
        return;
    auto* wbuf = dynamic_cast<WebGPUBuffer*>(buffer);
    if (wbuf)
        wgpuRenderPassEncoderSetVertexBuffer(pass_, slot, wbuf->wgpuHandle(), 0, wbuf->size());
}

void WebGPUCommandList::draw(std::uint32_t vertexCount, std::uint32_t instanceCount) {
    if (!pass_)
        return;
    wgpuRenderPassEncoderDraw(pass_, vertexCount, instanceCount, 0, 0);
}

} // namespace fm
