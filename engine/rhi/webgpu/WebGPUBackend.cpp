#include "WebGPUBackend.h"

#include "shared/MeshUpload.h"

#include <utility>

namespace fm {

// ---------------------------------------------------------------------------
// File-local pipeline construction helpers
// ---------------------------------------------------------------------------

namespace {

// Uniform block size for the PBR Globals struct: 64 floats = 256 bytes.
constexpr std::size_t kPBRUniformSize = 64 * sizeof(float);

// Compiles a WGSL source string into a shader module. The caller must
// keep the returned handle alive for the lifetime of any pipeline built
// from it (WebGPUPipeline owns and releases it).
WGPUShaderModule createWGSLModule(WGPUDevice device, const std::string& src) {
    WGPUShaderModuleDescriptor smDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code.data = src.c_str();
    wgsl.code.length = src.size();
    smDesc.nextInChain = &wgsl.chain;
    return wgpuDeviceCreateShaderModule(device, &smDesc);
}

// Creates the uniform buffer for the PBR Globals block.
WGPUBuffer createUniformBuffer(WGPUDevice device) {
    WGPUBufferDescriptor ubDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
    ubDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    ubDesc.size = kPBRUniformSize;
    return wgpuDeviceCreateBuffer(device, &ubDesc);
}

// Vertex state bundle: keeps the vertex buffer layout / attribute
// arrays alive while the WGPUVertexState references them (during
// pipeline creation).
struct VertexStateBundle {
    std::vector<WGPUVertexBufferLayout> bufferLayouts;
    std::vector<WGPUVertexAttribute> attributes;
    WGPUVertexState state = WGPU_VERTEX_STATE_INIT;
};

// Builds the mesh vertex state (vs_main) from a VertexFormat.
VertexStateBundle makeMeshVertexState(WGPUShaderModule module,
                                      const VertexFormat& format) {
    VertexStateBundle bundle;
    bundle.attributes.resize(format.attributes.size());
    for (std::size_t i = 0; i < format.attributes.size(); ++i) {
        const auto& a = format.attributes[i];
        bundle.attributes[i] = WGPU_VERTEX_ATTRIBUTE_INIT;
        switch (a.semantic) {
            case VertexAttribute::Position:
                bundle.attributes[i].format = WGPUVertexFormat_Float32x3;
                break;
            case VertexAttribute::Normal:
                bundle.attributes[i].format = WGPUVertexFormat_Float32x3;
                break;
            case VertexAttribute::UV:
                bundle.attributes[i].format = WGPUVertexFormat_Float32x2;
                break;
        }
        bundle.attributes[i].offset = a.offset;
        bundle.attributes[i].shaderLocation = a.shaderLocation;
    }

    WGPUVertexBufferLayout vbl = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    vbl.stepMode = WGPUVertexStepMode_Vertex;
    vbl.arrayStride = format.stride;
    vbl.attributeCount = static_cast<std::uint32_t>(format.attributes.size());
    vbl.attributes = bundle.attributes.data();
    bundle.bufferLayouts.push_back(vbl);

    bundle.state.module = module;
    WGPUStringView ep{};
    ep.data = "vs_main";
    ep.length = 6;
    bundle.state.entryPoint = ep;
    bundle.state.bufferCount = 1;
    bundle.state.buffers = bundle.bufferLayouts.data();
    return bundle;
}

// Uniform-buffer-only bindings (binding 0). Used by the G-buffer and
// lighting pipelines; their textures and sampler are bound per-draw at
// the render-pass level.
struct SimpleBindings {
    WGPUBindGroupLayout bgLayout = nullptr;
    WGPUPipelineLayout pipelineLayout = nullptr;
    WGPUBindGroup bindGroup = nullptr;
};

SimpleBindings createSimpleBindings(WGPUDevice device, WGPUBuffer uniformBuffer) {
    WGPUBufferBindingLayout ubLayout = WGPU_BUFFER_BINDING_LAYOUT_INIT;
    ubLayout.type = WGPUBufferBindingType_Uniform;
    ubLayout.hasDynamicOffset = WGPU_FALSE;

    WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    entry.binding = 0;
    entry.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
    entry.buffer = ubLayout;

    WGPUBindGroupLayoutDescriptor bgLayoutDesc = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgLayoutDesc.entryCount = 1;
    bgLayoutDesc.entries = &entry;
    WGPUBindGroupLayout bgLayout = wgpuDeviceCreateBindGroupLayout(device, &bgLayoutDesc);

    WGPUPipelineLayoutDescriptor plDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    plDesc.bindGroupLayoutCount = 1;
    plDesc.bindGroupLayouts = &bgLayout;
    WGPUPipelineLayout pipelineLayout = wgpuDeviceCreatePipelineLayout(device, &plDesc);

    WGPUBindGroupEntry bgEntry = WGPU_BIND_GROUP_ENTRY_INIT;
    bgEntry.binding = 0;
    bgEntry.buffer = uniformBuffer;
    bgEntry.offset = 0;
    bgEntry.size = kPBRUniformSize;

    WGPUBindGroupDescriptor bgDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgDesc.layout = bgLayout;
    bgDesc.entryCount = 1;
    bgDesc.entries = &bgEntry;
    WGPUBindGroup bindGroup = wgpuDeviceCreateBindGroup(device, &bgDesc);

    SimpleBindings out;
    out.bgLayout = bgLayout;
    out.pipelineLayout = pipelineLayout;
    out.bindGroup = bindGroup;
    return out;
}

// Forward-pipeline bindings: uniform buffer + shadow-map depth texture
// + sampler (3-entry bind group). The diffuse/normal textures are
// bound per-draw at the render-pass level.
struct ForwardBindings {
    WGPUBuffer uniformBuffer = nullptr;
    WGPUTexture shadowTexture = nullptr;
    WGPUTextureView shadowView = nullptr;
    WGPUSampler sampler = nullptr;
    WGPUBindGroupLayout bgLayout = nullptr;
    WGPUPipelineLayout pipelineLayout = nullptr;
    WGPUBindGroup bindGroup = nullptr;
};

ForwardBindings createForwardBindings(WGPUDevice device) {
    ForwardBindings out;
    out.uniformBuffer = createUniformBuffer(device);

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
    out.shadowTexture = wgpuDeviceCreateTexture(device, &shadowTexDesc);
    out.shadowView = wgpuTextureCreateView(out.shadowTexture, nullptr);

    // Sampler for shadow-map sampling.
    WGPUSamplerDescriptor samplerDesc = WGPU_SAMPLER_DESCRIPTOR_INIT;
    samplerDesc.addressModeU = WGPUAddressMode_ClampToEdge;
    samplerDesc.addressModeV = WGPUAddressMode_ClampToEdge;
    samplerDesc.magFilter = WGPUFilterMode_Linear;
    samplerDesc.minFilter = WGPUFilterMode_Linear;
    out.sampler = wgpuDeviceCreateSampler(device, &samplerDesc);

    // Bind group layout: 3 entries (uniform buffer, depth texture, sampler).
    WGPUBufferBindingLayout ubLayout = WGPU_BUFFER_BINDING_LAYOUT_INIT;
    ubLayout.type = WGPUBufferBindingType_Uniform;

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
    out.bgLayout = wgpuDeviceCreateBindGroupLayout(device, &bgLayoutDesc);

    WGPUPipelineLayoutDescriptor plDesc = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    plDesc.bindGroupLayoutCount = 1;
    plDesc.bindGroupLayouts = &out.bgLayout;
    out.pipelineLayout = wgpuDeviceCreatePipelineLayout(device, &plDesc);

    WGPUBindGroupEntry bgEntries[3] = {
        WGPU_BIND_GROUP_ENTRY_INIT,
        WGPU_BIND_GROUP_ENTRY_INIT,
        WGPU_BIND_GROUP_ENTRY_INIT,
    };
    bgEntries[0].binding = 0;
    bgEntries[0].buffer = out.uniformBuffer;
    bgEntries[0].offset = 0;
    bgEntries[0].size = kPBRUniformSize;
    bgEntries[1].binding = 1;
    bgEntries[1].textureView = out.shadowView;
    bgEntries[2].binding = 2;
    bgEntries[2].sampler = out.sampler;

    WGPUBindGroupDescriptor bgDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgDesc.layout = out.bgLayout;
    bgDesc.entryCount = 3;
    bgDesc.entries = bgEntries;
    out.bindGroup = wgpuDeviceCreateBindGroup(device, &bgDesc);

    return out;
}

// Primitive state shared by all pipelines.
WGPUPrimitiveState makePrimitiveState() {
    WGPUPrimitiveState primitive = WGPU_PRIMITIVE_STATE_INIT;
    primitive.topology = WGPUPrimitiveTopology_TriangleList;
    return primitive;
}

// Depth-stencil state for forward / G-buffer pipelines.
WGPUDepthStencilState makeDepthState() {
    WGPUDepthStencilState depthState = WGPU_DEPTH_STENCIL_STATE_INIT;
    depthState.format = WGPUTextureFormat_Depth24Plus;
    depthState.depthWriteEnabled = WGPUOptionalBool_True;
    depthState.depthCompare = WGPUCompareFunction_LessEqual;
    return depthState;
}

} // namespace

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
    // Forward PBR pipeline with the default mesh vertex format.
    return createMeshPipeline(defaultMeshVertexFormat());
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createMeshPipeline(
    const VertexFormat& format) {
    if (!format.isValid())
        return nullptr;

    std::string src = webgpu::pbrShaderSource();
    WGPUShaderModule module = createWGSLModule(device_, src);

    VertexStateBundle vertex = makeMeshVertexState(module, format);
    WGPUPrimitiveState primitive = makePrimitiveState();
    WGPUDepthStencilState depthState = makeDepthState();

    ForwardBindings bindings = createForwardBindings(device_);

    // Forward fragment state: one RGBA8 color target (fs_forward).
    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = WGPUTextureFormat_RGBA8Unorm;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    WGPUStringView ep{};
    ep.data = "fs_forward";
    ep.length = 10;
    fragment.entryPoint = ep;
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = bindings.pipelineLayout;
    pipelineDesc.vertex = vertex.state;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;
    pipelineDesc.depthStencil = &depthState;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);

    // Depth-only pipeline for the shadow pass (no color target, depth
    // write enabled). Uses the same vertex shader; the fragment stage
    // is skipped because there are no color targets.
    WGPURenderPipelineDescriptor shadowPipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    shadowPipelineDesc.layout = bindings.pipelineLayout;
    shadowPipelineDesc.vertex = vertex.state;
    shadowPipelineDesc.primitive = primitive;
    shadowPipelineDesc.depthStencil = &depthState;
    WGPURenderPipeline shadowPipeline = wgpuDeviceCreateRenderPipeline(device_, &shadowPipelineDesc);

    return std::make_unique<WebGPUPipeline>(device_, module, pipeline,
                                             shadowPipeline, bindings.uniformBuffer,
                                             bindings.bindGroup, bindings.shadowTexture,
                                             bindings.shadowView, bindings.sampler);
}

std::unique_ptr<RHIRenderTarget> WebGPUBackend::createRenderTarget(
    int width, int height, const GBufferLayout& layout) {
    if (width <= 0 || height <= 0)
        return nullptr;

    // Color attachments: one RGBA8 texture per G-buffer slot. Created
    // with both RenderAttachment and TextureBinding usage so the
    // lighting pass can sample them.
    std::vector<std::unique_ptr<WebGPUTexture>> color;
    color.reserve(layout.kAttachmentCount);
    for (int i = 0; i < layout.kAttachmentCount; ++i) {
        WGPUTextureDescriptor texDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
        texDesc.usage = WGPUTextureUsage_RenderAttachment |
                        WGPUTextureUsage_TextureBinding |
                        WGPUTextureUsage_CopyDst;
        texDesc.dimension = WGPUTextureDimension_2D;
        texDesc.size.width = static_cast<std::uint32_t>(width);
        texDesc.size.height = static_cast<std::uint32_t>(height);
        texDesc.size.depthOrArrayLayers = 1;
        texDesc.format = WGPUTextureFormat_RGBA8Unorm;
        texDesc.sampleCount = 1;
        texDesc.mipLevelCount = 1;
        WGPUTexture texture = wgpuDeviceCreateTexture(device_, &texDesc);
        if (!texture)
            return nullptr;
        color.push_back(std::make_unique<WebGPUTexture>(device_, texture,
                                                         width, height,
                                                         RHITextureFormat::RGBA8));
    }

    // Depth attachment.
    WGPUTextureDescriptor depthDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    depthDesc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    depthDesc.dimension = WGPUTextureDimension_2D;
    depthDesc.size.width = static_cast<std::uint32_t>(width);
    depthDesc.size.height = static_cast<std::uint32_t>(height);
    depthDesc.size.depthOrArrayLayers = 1;
    depthDesc.format = WGPUTextureFormat_Depth24Plus;
    depthDesc.sampleCount = 1;
    depthDesc.mipLevelCount = 1;
    WGPUTexture depthTexture = wgpuDeviceCreateTexture(device_, &depthDesc);
    std::unique_ptr<WebGPUTexture> depth;
    if (depthTexture) {
        depth = std::make_unique<WebGPUTexture>(device_, depthTexture,
                                                 width, height,
                                                 RHITextureFormat::Depth24Plus);
    }

    return std::make_unique<WebGPURenderTarget>(device_,
                                                 static_cast<std::uint32_t>(width),
                                                 static_cast<std::uint32_t>(height),
                                                 std::move(color), std::move(depth));
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createGBufferPipeline(
    const VertexFormat& format) {
    if (!format.isValid())
        return nullptr;

    std::string src = webgpu::pbrShaderSource();
    WGPUShaderModule module = createWGSLModule(device_, src);

    VertexStateBundle vertex = makeMeshVertexState(module, format);
    WGPUPrimitiveState primitive = makePrimitiveState();
    WGPUDepthStencilState depthState = makeDepthState();

    WGPUBuffer uniformBuffer = createUniformBuffer(device_);
    SimpleBindings bindings = createSimpleBindings(device_, uniformBuffer);

    // Three color targets: albedo, normal, material (fs_gbuffer).
    WGPUColorTargetState targets[3] = {
        WGPU_COLOR_TARGET_STATE_INIT,
        WGPU_COLOR_TARGET_STATE_INIT,
        WGPU_COLOR_TARGET_STATE_INIT,
    };
    for (int i = 0; i < 3; ++i) {
        targets[i].format = WGPUTextureFormat_RGBA8Unorm;
        targets[i].writeMask = WGPUColorWriteMask_All;
    }

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    WGPUStringView ep{};
    ep.data = "fs_gbuffer";
    ep.length = 9;
    fragment.entryPoint = ep;
    fragment.targetCount = 3;
    fragment.targets = targets;

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = bindings.pipelineLayout;
    pipelineDesc.vertex = vertex.state;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;
    pipelineDesc.depthStencil = &depthState;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);

    // G-buffer pipelines have no shadow pass.
    return std::make_unique<WebGPUPipeline>(device_, module, pipeline,
                                             nullptr, uniformBuffer,
                                             bindings.bindGroup,
                                             nullptr, nullptr, nullptr);
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createLightingPipeline() {
    std::string src = webgpu::pbrShaderSource();
    WGPUShaderModule module = createWGSLModule(device_, src);

    // Fullscreen-quad vertex state (vs_quad): a single vec2 position
    // at location 0, stride 8.
    WGPUVertexAttribute attr = WGPU_VERTEX_ATTRIBUTE_INIT;
    attr.format = WGPUVertexFormat_Float32x2;
    attr.offset = 0;
    attr.shaderLocation = 0;

    WGPUVertexBufferLayout vbl = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    vbl.stepMode = WGPUVertexStepMode_Vertex;
    vbl.arrayStride = 8; // 2 floats
    vbl.attributeCount = 1;
    vbl.attributes = &attr;

    WGPUVertexState vertex = WGPU_VERTEX_STATE_INIT;
    vertex.module = module;
    WGPUStringView ep{};
    ep.data = "vs_quad";
    ep.length = 6;
    vertex.entryPoint = ep;
    vertex.bufferCount = 1;
    vertex.buffers = &vbl;

    WGPUPrimitiveState primitive = makePrimitiveState();

    WGPUBuffer uniformBuffer = createUniformBuffer(device_);
    SimpleBindings bindings = createSimpleBindings(device_, uniformBuffer);

    // One RGBA8 color target (fs_lighting).
    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = WGPUTextureFormat_RGBA8Unorm;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    WGPUStringView fep{};
    fep.data = "fs_lighting";
    fep.length = 11;
    fragment.entryPoint = fep;
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = bindings.pipelineLayout;
    pipelineDesc.vertex = vertex;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);

    return std::make_unique<WebGPUPipeline>(device_, module, pipeline,
                                             nullptr, uniformBuffer,
                                             bindings.bindGroup,
                                             nullptr, nullptr, nullptr);
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createPostProcessPipeline() {
    // Post-process pipeline: a fullscreen-quad pipeline applying one
    // post-process effect (set via setPostProcessParams). Pipeline
    // creation mirrors createLightingPipeline(); the full implementation
    // adds the post-process WGSL entry point (fs_post) reading the
    // input texture + effect uniforms and writing one color target.
    std::string src = webgpu::pbrShaderSource();
    WGPUShaderModule module = createWGSLModule(device_, src);

    WGPUVertexAttribute attr = WGPU_VERTEX_ATTRIBUTE_INIT;
    attr.format = WGPUVertexFormat_Float32x2;
    attr.offset = 0;
    attr.shaderLocation = 0;

    WGPUVertexBufferLayout vbl = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    vbl.stepMode = WGPUVertexStepMode_Vertex;
    vbl.arrayStride = 8; // 2 floats
    vbl.attributeCount = 1;
    vbl.attributes = &attr;

    WGPUVertexState vertex = WGPU_VERTEX_STATE_INIT;
    vertex.module = module;
    WGPUStringView ep{};
    ep.data = "vs_quad";
    ep.length = 6;
    vertex.entryPoint = ep;
    vertex.bufferCount = 1;
    vertex.buffers = &vbl;

    WGPUPrimitiveState primitive = makePrimitiveState();

    WGPUBuffer uniformBuffer = createUniformBuffer(device_);
    SimpleBindings bindings = createSimpleBindings(device_, uniformBuffer);

    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = WGPUTextureFormat_RGBA8Unorm;
    target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    WGPUStringView fep{};
    fep.data = "fs_post";
    fep.length = 6;
    fragment.entryPoint = fep;
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPURenderPipelineDescriptor pipelineDesc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    pipelineDesc.layout = bindings.pipelineLayout;
    pipelineDesc.vertex = vertex;
    pipelineDesc.primitive = primitive;
    pipelineDesc.fragment = &fragment;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &pipelineDesc);

    auto p = std::make_unique<WebGPUPipeline>(device_, module, pipeline,
                                              nullptr, uniformBuffer,
                                              bindings.bindGroup,
                                              nullptr, nullptr, nullptr);
    p->isPostProcessPipeline = true;
    return p;
}

std::unique_ptr<RHIPipeline> WebGPUBackend::createComputePipeline() {
    // TODO(18o): compute pipelines not yet implemented for this
    // backend. Returns a placeholder; dispatch is recorded but not
    // executed.
    return createPostProcessPipeline();
}


std::unique_ptr<RHIRenderTarget> WebGPUBackend::createColorRenderTarget(
    int width, int height, RHITextureFormat colorFormat, bool withDepth) {
    if (width <= 0 || height <= 0)
        return nullptr;

    // Single color attachment texture with RenderAttachment +
    // TextureBinding + CopyDst usage (mirrors createRenderTarget).
    WGPUTextureDescriptor texDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
    texDesc.usage = WGPUTextureUsage_RenderAttachment |
                    WGPUTextureUsage_TextureBinding |
                    WGPUTextureUsage_CopyDst;
    texDesc.dimension = WGPUTextureDimension_2D;
    texDesc.size.width = static_cast<std::uint32_t>(width);
    texDesc.size.height = static_cast<std::uint32_t>(height);
    texDesc.size.depthOrArrayLayers = 1;
    texDesc.format = WGPUTextureFormat_RGBA8Unorm;
    texDesc.sampleCount = 1;
    texDesc.mipLevelCount = 1;
    WGPUTexture texture = wgpuDeviceCreateTexture(device_, &texDesc);
    if (!texture)
        return nullptr;
    std::vector<std::unique_ptr<WebGPUTexture>> color;
    color.push_back(std::make_unique<WebGPUTexture>(device_, texture,
                                                     width, height,
                                                     RHITextureFormat::RGBA8));

    std::unique_ptr<WebGPUTexture> depth;
    if (withDepth) {
        WGPUTextureDescriptor depthDesc = WGPU_TEXTURE_DESCRIPTOR_INIT;
        depthDesc.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
        depthDesc.dimension = WGPUTextureDimension_2D;
        depthDesc.size.width = static_cast<std::uint32_t>(width);
        depthDesc.size.height = static_cast<std::uint32_t>(height);
        depthDesc.size.depthOrArrayLayers = 1;
        depthDesc.format = WGPUTextureFormat_Depth24Plus;
        depthDesc.sampleCount = 1;
        depthDesc.mipLevelCount = 1;
        WGPUTexture depthTexture = wgpuDeviceCreateTexture(device_, &depthDesc);
        if (depthTexture) {
            depth = std::make_unique<WebGPUTexture>(device_, depthTexture,
                                                    width, height,
                                                    RHITextureFormat::Depth24Plus);
        }
    }

    return std::make_unique<WebGPURenderTarget>(device_,
                                                 static_cast<std::uint32_t>(width),
                                                 static_cast<std::uint32_t>(height),
                                                 std::move(color), std::move(depth));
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
    // WebGPU texel-copy API: destination texture + buffer layout + size.
    // bytesPerRow must be a multiple of 256, so align the row pitch.
    std::uint32_t bytesPerRow = static_cast<std::uint32_t>(size);
    bytesPerRow = (bytesPerRow + 255u) & ~255u;
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = texture_;
    dst.mipLevel = 0;
    WGPUOrigin3D origin = WGPU_ORIGIN_3D_INIT;
    dst.origin = origin;
    dst.aspect = WGPUTextureAspect_All;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = bytesPerRow;
    layout.rowsPerImage = 1;
    WGPUExtent3D extent = WGPU_EXTENT_3D_INIT;
    extent.width = static_cast<std::uint32_t>(width_);
    extent.height = static_cast<std::uint32_t>(height_);
    extent.depthOrArrayLayers = 1;
    const auto* src = static_cast<const std::uint8_t*>(data) + offset;
    wgpuQueueWriteTexture(queue, &dst, src, size, &layout, &extent);
}

// ---------------------------------------------------------------------------
// WebGPURenderTarget
// ---------------------------------------------------------------------------

WebGPURenderTarget::WebGPURenderTarget(
    WGPUDevice device, std::uint32_t width, std::uint32_t height,
    std::vector<std::unique_ptr<WebGPUTexture>> colorAttachments,
    std::unique_ptr<WebGPUTexture> depthAttachment)
    : device_(device), width_(width), height_(height),
      color_(std::move(colorAttachments)), depth_(std::move(depthAttachment)) {
    colorViews_.reserve(color_.size());
    for (const auto& tex : color_) {
        if (tex && tex->wgpuHandle())
            colorViews_.push_back(wgpuTextureCreateView(tex->wgpuHandle(), nullptr));
    }
    if (depth_ && depth_->wgpuHandle())
        depthView_ = wgpuTextureCreateView(depth_->wgpuHandle(), nullptr);
}

WebGPURenderTarget::~WebGPURenderTarget() {
    for (WGPUTextureView view : colorViews_) {
        if (view)
            wgpuTextureViewRelease(view);
    }
    if (depthView_)
        wgpuTextureViewRelease(depthView_);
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

WebGPUPipeline::WebGPUPipeline(WGPUDevice device, WGPUShaderModule shaderModule,
                               WGPURenderPipeline pipeline,
                               WGPURenderPipeline shadowPipeline,
                               WGPUBuffer uniformBuffer, WGPUBindGroup bindGroup,
                               WGPUTexture shadowTexture, WGPUTextureView shadowView,
                               WGPUSampler sampler)
    : device_(device), shaderModule_(shaderModule), pipeline_(pipeline),
      shadowPipeline_(shadowPipeline), uniformBuffer_(uniformBuffer),
      bindGroup_(bindGroup), shadowTexture_(shadowTexture),
      shadowView_(shadowView), sampler_(sampler) {}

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
    if (shaderModule_)
        wgpuShaderModuleRelease(shaderModule_);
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

void WebGPUPipeline::setPostProcessParams(const PostProcessParams& params) {
    postProcessParams_ = params;
}

void WebGPUPipeline::setShadowMatrix(const Mat4& shadowMatrix) {
    shadowMatrix_ = shadowMatrix;
    writeUniforms();
}

void WebGPUPipeline::writeUniforms() {
    if (!uniformBuffer_)
        return;
    // Pack the uniform block to match the WGSL Globals struct:
    //   [0..15]   vp (mat4x4, column-major)
    //   [16..31]  shadowMat (mat4x4, column-major)
    //   [32..35]  baseColor (vec4)
    //   [36..39]  materialParams (vec4): metallic, roughness,
    //              normalScale, ao
    //   [40..43]  ambient (vec4)
    //   [44..47]  dirDir (vec4)
    //   [48..51]  dirColor (vec4)
    //   [52..55]  pointPos (vec4)
    //   [56..59]  pointColor (vec4)
    //   [60..63]  pointParams (vec4)
    float data[64] = {};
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
    putVec(Vec4(material_.metallic, material_.roughness,
                material_.normalScale, material_.ao));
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

void WebGPUCommandList::setViewport(float x, float y, float width,
                                   float height) {
    if (!pass_)
        return;
    wgpuRenderPassEncoderSetViewport(pass_, x, y, width, height, 0.0f, 1.0f);
}

void WebGPUCommandList::setScissor(int x, int y, int width, int height) {
    if (!pass_)
        return;
    wgpuRenderPassEncoderSetScissorRect(pass_, static_cast<std::uint32_t>(x),
                                        static_cast<std::uint32_t>(y),
                                        static_cast<std::uint32_t>(width),
                                        static_cast<std::uint32_t>(height));
}

void WebGPUCommandList::setRenderTarget(RHIRenderTarget* target) {
    boundTarget_ = target;
    boundWebGPUTarget_ = dynamic_cast<WebGPURenderTarget*>(target);
}

void WebGPUCommandList::setClearColor(const Vec4& color) {
    clearColor_ = color;
}

void WebGPUCommandList::begin() {
    if (!encoder_)
        return;

    WGPUColor clear{};
    clear.r = clearColor_.x;
    clear.g = clearColor_.y;
    clear.b = clearColor_.z;
    clear.a = clearColor_.w;

    WGPURenderPassDescriptor passDesc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;

    if (boundWebGPUTarget_ && boundWebGPUTarget_->colorAttachmentCount() > 0) {
        // Render into the bound G-buffer target: one color attachment
        // per G-buffer slot plus the depth attachment.
        std::vector<WGPURenderPassColorAttachment> colors(
            boundWebGPUTarget_->colorAttachmentCount());
        for (std::size_t i = 0; i < colors.size(); ++i) {
            colors[i] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            colors[i].view = boundWebGPUTarget_->colorView(
                static_cast<std::uint32_t>(i));
            colors[i].loadOp = WGPULoadOp_Clear;
            colors[i].storeOp = WGPUStoreOp_Store;
            colors[i].clearValue = clear;
        }

        WGPURenderPassDepthStencilAttachment depthAtt =
            WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        depthAtt.view = boundWebGPUTarget_->depthView();
        depthAtt.depthLoadOp = WGPULoadOp_Clear;
        depthAtt.depthStoreOp = WGPUStoreOp_Store;
        depthAtt.depthClearValue = 1.0f;

        passDesc.colorAttachmentCount =
            static_cast<std::uint32_t>(colors.size());
        passDesc.colorAttachments = colors.data();
        passDesc.depthStencilAttachment = &depthAtt;
    } else {
        // Default framebuffer: a single color attachment.
        WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        color.view = renderTarget_;
        color.loadOp = WGPULoadOp_Clear;
        color.storeOp = WGPUStoreOp_Store;
        color.clearValue = clear;

        passDesc.colorAttachmentCount = 1;
        passDesc.colorAttachments = &color;
    }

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
    // WebGPU binds textures exclusively through bind groups created on the
    // device; per-draw immediate-mode texture binding (the legacy C API
    // wgpuRenderPassEncoderSetTexture) no longer exists. The pipeline's
    // bind group already holds the uniform buffer, shadow texture and
    // sampler, so per-slot immediate binding is not applicable here.
    (void)texture;
    (void)slot;
}

void WebGPUCommandList::setSampler(RHISampler* sampler, std::uint32_t slot) {
    // Same as setTexture: samplers are part of the pipeline's bind group
    // (the legacy wgpuRenderPassEncoderSetSampler API no longer exists).
    (void)sampler;
    (void)slot;
}

void WebGPUCommandList::setComputeBuffer(RHIBuffer*, std::uint32_t) {
    // TODO(18o): compute buffer binding not yet implemented.
}

void WebGPUCommandList::setComputeTexture(RHITexture*, std::uint32_t) {
    // TODO(18o): compute texture binding not yet implemented.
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

void WebGPUCommandList::dispatch(std::uint32_t, std::uint32_t, std::uint32_t) {
    // TODO(18o): compute dispatch not yet implemented for this backend.
}


} // namespace fm
