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
    // Build a lit pipeline around the default shader: float3 position at
    // vertex slot 0, RGBA8Unorm color target, view-projection + lighting
    // + shadow-map uniforms. Bindings: 0 = uniforms, 1 = shadow texture,
    // 2 = sampler.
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

    // Uniform buffer: 2 mat4x4 (vp + shadowMat) + 7 vec4 (baseColor,
    // ambient, dirDir, dirColor, pointPos, pointColor, pointParams).
    // = 32 + 28 = 60 floats = 240 bytes.
    constexpr std::size_t kUniformSize = 240;
    WGPUBufferDescriptor ubDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
    ubDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    ubDesc.size = kUniformSize;
    WGPUBuffer uniformBuffer = wgpuDeviceCreateBuffer(device_, &ubDesc);

    // Shadow-map depth texture.
    WGPUTextureDescriptor shadowTexDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    shadowTexDesc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    shadowTexDesc.dimension = WGPUTextureDimension_2D;
    shadowTexDesc.size.width = 512;
    shadowTexDesc.size.height = 512;
    shadowTexDesc.size.depthOrArrayLayers = 1;
    shadowTexDesc.format = WGPUTextureFormat_Depth24Plus;
    shadowTexDesc.sampleCount = 1;
    shadowTexDesc.mipLevelCount = 1;
    WGPUTexture shadowTexture = wgpuDeviceCreateTexture(device_, &shadowTexDesc);
    WGPUTextureView shadowView = wgpuTextureCreateView(shadowTexture, nullptr);

    // Sampler for shadow-map sampling.
    WGPUSamplerDescriptor samplerDesc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    samplerDesc.addressModeU = WGPUAddressMode_ClampToEdge;
    samplerDesc.addressModeV = WGPUAddressMode_ClampToEdge;
    samplerDesc.magFilter = WGPUFilterMode_Linear;
    samplerDesc.minFilter = WGPUFilterMode_Linear;
    WGPUSampler sampler = wgpuDeviceCreateSampler(device_, &samplerDesc);

    // Bind group layout: 3 entries (uniform buffer, depth texture, sampler).
    WGPUBufferBindingLayout ubLayout = WGPU_BUFFER_BINDING_LAYOUT_INIT;
    ubLayout.type = WGPUBufferBindingType_Uniform;
    ubLayout.hasDynamicOffset = WGPU_FALSE;

    WGPUTextureBindingLayout texLayout = WGPU_TEXTURE_BINDING_LAYOUT_INIT;
    texLayout.sampleType = WGPUTextureSampleType_Float;
    texLayout.viewDimension = WGPUTextureViewDimension_2D;
    texLayout.multisampled = WGPU_FALSE;

    WGPUSamplerBindingLayout samplerLayout = WGPU_SAMPLER_BINDING_LAYOUT_INIT;
    samplerLayout.type = WGPUSamplerBindingType_Filtering;

    WGPUBindGroupLayoutEntry entries[3] = {
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
    };
    entries[0].binding = 0;
    entries[0].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    entries[0].buffer = ubLayout;
    entries[1].binding = 1;
    entries[1].visibility = WGPUShaderStage_Fragment;
    entries[1].texture = texLayout;
    entries[2].binding = 2;
    entries[2].visibility = WGPUShaderStage_Fragment;
    entries[2].sampler = samplerLayout;

    WGPUBindGroupLayoutDescriptor bgLayoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgLayoutDesc.entryCount = 3;
    bgLayoutDesc.entries = entries;
    WGPUBindGroupLayout bgLayout = wgpuDeviceCreateBindGroupLayout(device_, &bgLayoutDesc);

    WGPUPipelineLayoutDescriptor plDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    plDesc.bindGroupLayoutCount = 1;
    plDesc.bindGroupLayouts = &bgLayout;
    WGPUPipelineLayout pipelineLayout = wgpuDeviceCreatePipelineLayout(device_, &plDesc);

    WGPUBindGroupEntry bgEntries[3] = {
        WGPU_BIND_GROUP_ENTRY_INIT,
        WGPU_BIND_GROUP_ENTRY_INIT,
        WGPU_BIND_GROUP_ENTRY_INIT,
    };
    bgEntries[0].binding = 0;
    bgEntries[0].buffer = uniformBuffer;
    bgEntries[0].offset = 0;
    bgEntries[0].size = kUniformSize;
    bgEntries[1].binding = 1;
    bgEntries[1].textureView = shadowView;
    bgEntries[2].binding = 2;
    bgEntries[2].sampler = sampler;

    WGPUBindGroupDescriptor bgDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgDesc.layout = bgLayout;
    bgDesc.entryCount = 3;
    bgDesc.entries = bgEntries;
    WGPUBindGroup bindGroup = wgpuDeviceCreateBindGroup(device_, &bgDesc);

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

    // Main (lit, color-output) pipeline.
    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = pipelineLayout;
    pipelineDesc.vertex = vertex;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);

    // Depth-only pipeline for the shadow pass (no color target, depth
    // write enabled). Uses the same vertex shader; the fragment stage is
    // skipped because there are no color targets.
    WGPUDepthStencilState depthState = WGPU_DEPTH_STENCIL_STATE_INIT;
    depthState.format = WGPUTextureFormat_Depth24Plus;
    depthState.depthWriteEnabled = WGPUOptionalBool_True;
    depthState.depthCompare = WGPUCompareFunction_LessEqual;

    WGPURenderPipelineDescriptor shadowPipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    shadowPipelineDesc.layout = pipelineLayout;
    shadowPipelineDesc.vertex = vertex;
    shadowPipelineDesc.primitive = primitive;
    shadowPipelineDesc.depthStencil = &depthState;
    WGPURenderPipeline shadowPipeline = wgpuDeviceCreateRenderPipeline(device_, &shadowPipelineDesc);

    return std::make_unique<WebGPUPipeline>(device_, pipeline, shadowPipeline,
                                             uniformBuffer, bindGroup,
                                             shadowTexture, shadowView, sampler);
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createMeshPipeline(
    const VertexFormat& format) {
    if (!format.isValid())
        return nullptr;

    std::string src = webgpu::defaultShaderSource();

    WGPUShaderModuleDescriptor smDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code.data = src.c_str();
    wgsl.code.length = src.size();
    smDesc.nextInChain = &wgsl.chain;
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device_, &smDesc);

    // Build vertex attributes from the VertexFormat descriptor.
    std::vector<WGPUVertexAttribute> attrs(format.attributes.size());
    for (std::size_t i = 0; i < format.attributes.size(); ++i) {
        const auto& a = format.attributes[i];
        attrs[i] = WGPU_VERTEX_ATTRIBUTE_INIT;
        switch (a.semantic) {
            case VertexAttribute::Position:
                attrs[i].format = WGPUVertexFormat_Float32x3;
                break;
            case VertexAttribute::Normal:
                attrs[i].format = WGPUVertexFormat_Float32x3;
                break;
            case VertexAttribute::UV:
                attrs[i].format = WGPUVertexFormat_Float32x2;
                break;
        }
        attrs[i].offset = a.offset;
        attrs[i].shaderLocation = a.shaderLocation;
    }

    WGPUVertexBufferLayout vbl = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    vbl.stepMode = WGPUVertexStepMode_Vertex;
    vbl.arrayStride = format.stride;
    vbl.attributeCount = static_cast<std::uint32_t>(format.attributes.size());
    vbl.attributes = attrs.data();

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

    // Uniform buffer (same layout as createPipeline).
    constexpr std::size_t kUniformSize = 240;
    WGPUBufferDescriptor ubDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
    ubDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    ubDesc.size = kUniformSize;
    WGPUBuffer uniformBuffer = wgpuDeviceCreateBuffer(device_, &ubDesc);

    // Shadow-map depth texture.
    WGPUTextureDescriptor shadowTexDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    shadowTexDesc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    shadowTexDesc.dimension = WGPUTextureDimension_2D;
    shadowTexDesc.size.width = 512;
    shadowTexDesc.size.height = 512;
    shadowTexDesc.size.depthOrArrayLayers = 1;
    shadowTexDesc.format = WGPUTextureFormat_Depth24Plus;
    shadowTexDesc.sampleCount = 1;
    shadowTexDesc.mipLevelCount = 1;
    WGPUTexture shadowTexture = wgpuDeviceCreateTexture(device_, &shadowTexDesc);
    WGPUTextureView shadowView = wgpuTextureCreateView(shadowTexture, nullptr);

    // Sampler.
    WGPUSamplerDescriptor samplerDesc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    samplerDesc.addressModeU = WGPUAddressMode_ClampToEdge;
    samplerDesc.addressModeV = WGPUAddressMode_ClampToEdge;
    samplerDesc.magFilter = WGPUFilterMode_Linear;
    samplerDesc.minFilter = WGPUFilterMode_Linear;
    WGPUSampler sampler = wgpuDeviceCreateSampler(device_, &samplerDesc);

    // Bind group layout (3 entries: uniforms, depth texture, sampler).
    WGPUBufferBindingLayout ubLayout = WGPU_BUFFER_BINDING_LAYOUT_INIT;
    ubLayout.type = WGPUBufferBindingType_Uniform;

    WGPUTextureBindingLayout texLayout = WGPU_TEXTURE_BINDING_LAYOUT_INIT;
    texLayout.sampleType = WGPUTextureSampleType_Float;
    texLayout.viewDimension = WGPUTextureViewDimension_2D;

    WGPUSamplerBindingLayout samplerLayout = WGPU_SAMPLER_BINDING_LAYOUT_INIT;
    samplerLayout.type = WGPUSamplerBindingType_Filtering;

    WGPUBindGroupLayoutEntry entries[3] = {
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
        WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT,
    };
    entries[0].binding = 0;
    entries[0].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    entries[0].buffer = ubLayout;
    entries[1].binding = 1;
    entries[1].visibility = WGPUShaderStage_Fragment;
    entries[1].texture = texLayout;
    entries[2].binding = 2;
    entries[2].visibility = WGPUShaderStage_Fragment;
    entries[2].sampler = samplerLayout;

    WGPUBindGroupLayoutDescriptor bgLayoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgLayoutDesc.entryCount = 3;
    bgLayoutDesc.entries = entries;
    WGPUBindGroupLayout bgLayout = wgpuDeviceCreateBindGroupLayout(device_, &bgLayoutDesc);

    WGPUPipelineLayoutDescriptor plDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    plDesc.bindGroupLayoutCount = 1;
    plDesc.bindGroupLayouts = &bgLayout;
    WGPUPipelineLayout pipelineLayout = wgpuDeviceCreatePipelineLayout(device_, &plDesc);

    WGPUBindGroupEntry bgEntries[3] = {
        WGPU_BIND_GROUP_ENTRY_INIT,
        WGPU_BIND_GROUP_ENTRY_INIT,
        WGPU_BIND_GROUP_ENTRY_INIT,
    };
    bgEntries[0].binding = 0;
    bgEntries[0].buffer = uniformBuffer;
    bgEntries[0].offset = 0;
    bgEntries[0].size = kUniformSize;
    bgEntries[1].binding = 1;
    bgEntries[1].textureView = shadowView;
    bgEntries[2].binding = 2;
    bgEntries[2].sampler = sampler;

    WGPUBindGroupDescriptor bgDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgDesc.layout = bgLayout;
    bgDesc.entryCount = 3;
    bgDesc.entries = bgEntries;
    WGPUBindGroup bindGroup = wgpuDeviceCreateBindGroup(device_, &bgDesc);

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

    WGPUDepthStencilState depthState = WGPU_DEPTH_STENCIL_STATE_INIT;
    depthState.format = WGPUTextureFormat_Depth24Plus;
    depthState.depthWriteEnabled = WGPU_TRUE;
    depthState.depthCompare = WGPUCompareFunction_LessEqual;

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = pipelineLayout;
    pipelineDesc.vertex = vertex;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;
    pipelineDesc.depthStencil = &depthState;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);

    WGPURenderPipelineDescriptor shadowPipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    shadowPipelineDesc.layout = pipelineLayout;
    shadowPipelineDesc.vertex = vertex;
    shadowPipelineDesc.primitive = primitive;
    shadowPipelineDesc.depthStencil = &depthState;
    WGPURenderPipeline shadowPipeline = wgpuDeviceCreateRenderPipeline(device_, &shadowPipelineDesc);

    return std::make_unique<WebGPUPipeline>(device_, pipeline, shadowPipeline,
                                             uniformBuffer, bindGroup,
                                             shadowTexture, shadowView, sampler);
}

std::unique_ptr<RHICommandList> WebGPUBackend::createCommandList() {
    WGPUCommandEncoderDescriptor encDesc = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device_, &encDesc);
    return std::make_unique<WebGPUCommandList>(device_, encoder, renderTargetView_);
}

std::unique_ptr<RHITexture> WebGPUBackend::createTexture(
    int width, int height, RHITextureFormat format) {

    WGPUTextureFormat wgpuFormat;
    switch (format) {
        case RHITextureFormat::RGBA8:
            wgpuFormat = WGPUTextureFormat_RGBA8Unorm;
            break;
        case RHITextureFormat::RGB8:
            wgpuFormat = WGPUTextureFormat_RGBA8Unorm;  // expanded to RGBA
            break;
        case RHITextureFormat::R8:
            wgpuFormat = WGPUTextureFormat_R8Unorm;
            break;
        case RHITextureFormat::Depth24Plus:
            wgpuFormat = WGPUTextureFormat_Depth24Plus;
            break;
        default:
            return nullptr;
    }

    WGPUTextureDescriptor texDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    texDesc.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    texDesc.dimension = WGPUTextureDimension_2D;
    texDesc.size.width = static_cast<std::uint32_t>(width);
    texDesc.size.height = static_cast<std::uint32_t>(height);
    texDesc.size.depthOrArrayLayers = 1;
    texDesc.format = wgpuFormat;
    texDesc.sampleCount = 1;
    texDesc.mipLevelCount = 1;

    WGPUTexture texture = wgpuDeviceCreateTexture(device_, &texDesc);
    if (!texture)
        return nullptr;

    return std::make_unique<WebGPUTexture>(device_, texture, width, height, format);
}

std::unique_ptr<RHISampler> WebGPUBackend::createSampler() {
    WGPUSamplerDescriptor sampDesc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sampDesc.addressModeU = WGPUAddressMode_ClampToEdge;
    sampDesc.addressModeV = WGPUAddressMode_ClampToEdge;
    sampDesc.magFilter = WGPUFilterMode_Linear;
    sampDesc.minFilter = WGPUFilterMode_Linear;

    WGPUSampler sampler = wgpuDeviceCreateSampler(device_, &sampDesc);
    if (!sampler)
        return nullptr;

    return std::make_unique<WebGPUSampler>(device_, sampler);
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

void WebGPUBuffer::upload(const void* data, std::size_t size,
                          std::size_t offset) {
    if (!buffer_ || !data || size == 0)
        return;
    if (offset + size > size_)
        return;  // don't overflow the buffer
    WGPUQueue queue = wgpuDeviceGetQueue(device_);
    wgpuQueueWriteBuffer(queue, buffer_, offset, data, size);
}

// ---------------------------------------------------------------------------
// WebGPUTexture
// ---------------------------------------------------------------------------

WebGPUTexture::~WebGPUTexture() {
    if (texture_)
        wgpuTextureRelease(texture_);
}

void WebGPUTexture::upload(const void* data, std::size_t size,
                           std::size_t offset) {
    if (!texture_ || !data || size == 0)
        return;
    WGPUQueue queue = wgpuDeviceGetQueue(device_);
    wgpuQueueWriteTexture(queue, texture_, offset, data, size);
}

// ---------------------------------------------------------------------------
// WebGPUSampler
// ---------------------------------------------------------------------------

WebGPUSampler::~WebGPUSampler() {
    if (sampler_)
        wgpuSamplerRelease(sampler_);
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
                               WGPURenderPipeline shadowPipeline,
                               WGPUBuffer uniformBuffer, WGPUBindGroup bindGroup,
                               WGPUTexture shadowTexture, WGPUTextureView shadowView,
                               WGPUSampler sampler)
    : device_(device), pipeline_(pipeline), shadowPipeline_(shadowPipeline),
      uniformBuffer_(uniformBuffer), bindGroup_(bindGroup),
      shadowTexture_(shadowTexture), shadowView_(shadowView), sampler_(sampler) {}

WebGPUPipeline::~WebGPUPipeline() {
    if (sampler_)
        wgpuSamplerRelease(sampler_);
    if (shadowView_)
        wgpuTextureViewRelease(shadowView_);
    if (shadowTexture_)
        wgpuTextureRelease(shadowTexture_);
    if (bindGroup_)
        wgpuBindGroupRelease(bindGroup_);
    if (uniformBuffer_)
        wgpuBufferRelease(uniformBuffer_);
    if (shadowPipeline_)
        wgpuRenderPipelineRelease(shadowPipeline_);
    if (pipeline_)
        wgpuRenderPipelineRelease(pipeline_);
}

void WebGPUPipeline::setViewProjection(const Mat4& viewProjection) {
    viewProjection_ = viewProjection;
    writeUniforms();
}

void WebGPUPipeline::setMaterial(const Material& material) {
    material_ = material;
    writeUniforms();
}

void WebGPUPipeline::setLighting(const SceneLights& lights) {
    lights_ = lights;
    writeUniforms();
}

void WebGPUPipeline::setShadowMatrix(const Mat4& shadowMatrix) {
    shadowMatrix_ = shadowMatrix;
    writeUniforms();
}

void WebGPUPipeline::writeUniforms() {
    if (!uniformBuffer_)
        return;
    // Pack the uniform block to match the WGSL Globals struct:
    //   [0..63]   vp (mat4x4, column-major)
    //   [64..127] shadowMat (mat4x4, column-major)
    //   [128..143] baseColor (vec4)
    //   [144..159] ambient (vec4)
    //   [160..175] dirDir (vec4)
    //   [176..191] dirColor (vec4)
    //   [192..207] pointPos (vec4)
    //   [208..223] pointColor (vec4)
    //   [224..239] pointParams (vec4)
    float data[60] = {};
    int idx = 0;
    auto putMat = [&](const Mat4& m) {
        for (int col = 0; col < 4; ++col)
            for (int row = 0; row < 4; ++row)
                data[idx++] = m.m[col][row];
    };
    auto putVec = [&](const Vec4& v) {
        data[idx++] = v.x; data[idx++] = v.y; data[idx++] = v.z; data[idx++] = v.w;
    };

    putMat(viewProjection_);
    putMat(shadowMatrix_);
    putVec(material_.baseColor);
    putVec(lights_.ambient);
    putVec(Vec4(lights_.directional.direction.x,
                lights_.directional.direction.y,
                lights_.directional.direction.z, 0.0f));
    putVec(lights_.directional.color);
    putVec(Vec4(lights_.point.position.x,
                lights_.point.position.y,
                lights_.point.position.z, 0.0f));
    putVec(lights_.point.color);
    putVec(Vec4(lights_.point.range, lights_.point.attenuation, 0.0f, 0.0f));

    WGPUQueue queue = wgpuDeviceGetQueue(device_);
    wgpuQueueWriteBuffer(queue, uniformBuffer_, 0, data, sizeof(data));
}

void WebGPUPipeline::renderShadowMap(RHIBuffer* geometry, std::uint32_t vertexCount) {
    if (!device_ || !shadowPipeline_ || !shadowView_ || !geometry)
        return;

    // Render geometry depth into the shadow map using the shadow matrix
    // as the view-projection (so fragments land in light space).
    Mat4 savedVP = viewProjection_;
    viewProjection_ = shadowMatrix_;
    writeUniforms();

    WGPUCommandEncoderDescriptor encDesc = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
    WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device_, &encDesc);

    WGPURenderPassDepthStencilAttachment depthAtt =
        WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    depthAtt.view = shadowView_;
    depthAtt.depthLoadOp = WGPULoadOp_Clear;
    depthAtt.depthStoreOp = WGPUStoreOp_Store;
    depthAtt.depthClearValue = 1.0f;

    WGPURenderPassDescriptor passDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    passDesc.depthStencilAttachment = &depthAtt;

    WGPURenderPassEncoder pass =
        wgpuCommandEncoderBeginRenderPass(encoder, &passDesc);
    wgpuRenderPassEncoderSetPipeline(pass, shadowPipeline_);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, bindGroup_, 0, nullptr);

    auto* wbuf = dynamic_cast<WebGPUBuffer*>(geometry);
    if (wbuf)
        wgpuRenderPassEncoderSetVertexBuffer(pass, 0, wbuf->wgpuHandle(), 0, wbuf->size());
    wgpuRenderPassEncoderDraw(pass, vertexCount, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
    wgpuCommandEncoderRelease(encoder);

    viewProjection_ = savedVP;
    writeUniforms();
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

void WebGPUCommandList::setIndexBuffer(RHIBuffer* buffer, std::uint32_t slot) {
    if (!pass_ || !buffer)
        return;
    auto* wbuf = dynamic_cast<WebGPUBuffer*>(buffer);
    if (wbuf)
        wgpuRenderPassEncoderSetIndexBuffer(pass_, wbuf->wgpuHandle(),
                                            WGPUIndexFormat_Uint32, 0, wbuf->size());
}

void WebGPUCommandList::setTexture(RHITexture* texture, std::uint32_t slot) {
    if (!pass_ || !texture)
        return;
    auto* wtex = dynamic_cast<WebGPUTexture*>(texture);
    if (wtex)
        wgpuRenderPassEncoderSetTexture(pass_, wtex->wgpuHandle(),
                                        wtex->width(), wtex->height(), slot);
}

void WebGPUCommandList::setSampler(RHISampler* sampler, std::uint32_t slot) {
    if (!pass_ || !sampler)
        return;
    auto* wsamp = dynamic_cast<WebGPUSampler*>(sampler);
    if (wsamp)
        wgpuRenderPassEncoderSetSampler(pass_, wsamp->wgpuHandle(), slot);
}

void WebGPUCommandList::drawIndexed(std::uint32_t indexCount,
                                    std::uint32_t instanceCount,
                                    std::uint32_t firstIndex,
                                    std::int32_t baseVertex) {
    if (!pass_)
        return;
    wgpuRenderPassEncoderDrawIndexed(pass_, indexCount, instanceCount,
                                     firstIndex, baseVertex, 0);
}

} // namespace fm
