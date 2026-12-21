// FM Engine — Step 18b: PBR Materials + G-buffer (deferred rendering) tests.
//
// Covers:
//   PBRMaterial / Material PBR parameters: defaults, Material::pbr()
//   factory, Material::toPBR() round-trip
//   GBufferLayout: attachment count + slot constants
//   NullBackend render target contract: createRenderTarget, attachment
//   textures (size/format), depth attachment, invalid sizes
//   NullBackend deferred pipelines: createGBufferPipeline /
//   createLightingPipeline kinds
//   RHICommandList: setRenderTarget binding (target + nullptr reset)
//   Deferred data flow: G-buffer geometry pass fills albedo / normal /
//   material attachments; non-G-buffer pipelines do not write them
//   Lighting pass: fullscreen draw into the default framebuffer with
//   G-buffer attachments bound
//   DeferredRenderer end-to-end: construction, render (geometry +
//   lighting passes), indexed draws, resize, empty item list

#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"
#include "rendering/DeferredRenderer.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

using namespace fm;

// ============================================================
// PBR material data model
// ============================================================

static void test_pbr_material_defaults() {
    Material m;
    assert(m.baseColor == Vec4(1.0f, 1.0f, 1.0f, 1.0f));
    assert(m.metallic == 0.0f);
    assert(m.roughness == 0.5f);
    assert(m.normalScale == 1.0f);
    assert(m.ao == 1.0f);
    assert(!m.isPBR);

    PBRMaterial p;
    assert(p.albedo == Vec4(1.0f, 1.0f, 1.0f, 1.0f));
    assert(p.metallic == 0.0f);
    assert(p.roughness == 0.5f);
    assert(p.normalScale == 1.0f);
    assert(p.ao == 1.0f);
    std::cout << "  [PASS] test_pbr_material_defaults\n";
}

static void test_pbr_material_factory_and_conversion() {
    Material m = Material::pbr(Vec4(0.8f, 0.2f, 0.1f, 1.0f), 0.9f, 0.3f);
    assert(m.isPBR);
    assert(m.baseColor == Vec4(0.8f, 0.2f, 0.1f, 1.0f));
    assert(m.metallic == 0.9f);
    assert(m.roughness == 0.3f);

    // toPBR() round-trip preserves all parameters.
    m.normalScale = 1.5f;
    m.ao = 0.7f;
    PBRMaterial p = m.toPBR();
    assert(p.albedo == m.baseColor);
    assert(p.metallic == m.metallic);
    assert(p.roughness == m.roughness);
    assert(p.normalScale == m.normalScale);
    assert(p.ao == m.ao);

    // PBRMaterial convenience constructors.
    PBRMaterial a(Vec4(1.0f, 0.0f, 0.0f, 1.0f));
    assert(a.albedo.x == 1.0f && a.metallic == 0.0f);
    PBRMaterial b(Vec4(0.0f, 1.0f, 0.0f, 1.0f), 1.0f, 0.2f);
    assert(b.metallic == 1.0f && b.roughness == 0.2f);
    std::cout << "  [PASS] test_pbr_material_factory_and_conversion\n";
}

static void test_gbuffer_layout_constants() {
    assert(GBufferLayout::kAttachmentCount == 3);
    assert(GBufferLayout::kAlbedoSlot == 0);
    assert(GBufferLayout::kNormalSlot == 1);
    assert(GBufferLayout::kMaterialSlot == 2);
    std::cout << "  [PASS] test_gbuffer_layout_constants\n";
}

// ============================================================
// Null render target contract
// ============================================================

static void test_create_render_target() {
    nullrhi::NullBackend device;
    auto target = device.createRenderTarget(8, 4, GBufferLayout{});
    assert(target != nullptr);
    assert(target->width() == 8);
    assert(target->height() == 4);
    assert(target->colorAttachmentCount() == 3);

    // Each color attachment is an RGBA8 texture of the target size.
    for (std::uint32_t i = 0; i < target->colorAttachmentCount(); ++i) {
        RHITexture* tex = target->colorAttachment(i);
        assert(tex != nullptr);
        assert(tex->width() == 8);
        assert(tex->height() == 4);
        assert(tex->format() == RHITextureFormat::RGBA8);
        assert(tex->isValid());
    }

    // Out-of-range attachment index.
    assert(target->colorAttachment(3) == nullptr);

    // Depth attachment.
    RHITexture* depth = target->depthAttachment();
    assert(depth != nullptr);
    assert(depth->format() == RHITextureFormat::Depth24Plus);
    assert(depth->width() == 8 && depth->height() == 4);
    std::cout << "  [PASS] test_create_render_target\n";
}

static void test_create_render_target_invalid_size() {
    nullrhi::NullBackend device;
    assert(device.createRenderTarget(0, 4, GBufferLayout{}) == nullptr);
    assert(device.createRenderTarget(4, 0, GBufferLayout{}) == nullptr);
    assert(device.createRenderTarget(-1, 4, GBufferLayout{}) == nullptr);
    std::cout << "  [PASS] test_create_render_target_invalid_size\n";
}

static void test_deferred_pipeline_kinds() {
    nullrhi::NullBackend device;
    VertexFormat fmt = defaultMeshVertexFormat();

    auto mesh = device.createMeshPipeline(fmt);
    assert(mesh != nullptr && mesh->isValid());
    auto* meshNull = dynamic_cast<nullrhi::NullPipeline*>(mesh.get());
    assert(meshNull != nullptr);
    assert(!meshNull->isGBufferPipeline);
    assert(!meshNull->isLightingPipeline);

    auto gbuf = device.createGBufferPipeline(fmt);
    assert(gbuf != nullptr && gbuf->isValid());
    auto* gbufNull = dynamic_cast<nullrhi::NullPipeline*>(gbuf.get());
    assert(gbufNull != nullptr);
    assert(gbufNull->isGBufferPipeline);
    assert(!gbufNull->isLightingPipeline);

    auto light = device.createLightingPipeline();
    assert(light != nullptr && light->isValid());
    auto* lightNull = dynamic_cast<nullrhi::NullPipeline*>(light.get());
    assert(lightNull != nullptr);
    assert(lightNull->isLightingPipeline);
    assert(!lightNull->isGBufferPipeline);

    // Invalid format rejected.
    VertexFormat bad;
    assert(device.createGBufferPipeline(bad) == nullptr);
    std::cout << "  [PASS] test_deferred_pipeline_kinds\n";
}

static void test_set_render_target_binding() {
    nullrhi::NullBackend device;
    auto target = device.createRenderTarget(4, 4, GBufferLayout{});
    assert(target != nullptr);
    auto cmd = device.createCommandList();
    assert(cmd != nullptr);
    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    // Bind the target; draws record it as the active target.
    cmd->setRenderTarget(target.get());
    assert(nullCmd->boundTarget == target.get());
    cmd->draw(3);
    assert(nullCmd->draws.size() == 1);
    assert(nullCmd->draws[0].target == target.get());

    // Reset to the default framebuffer.
    cmd->setRenderTarget(nullptr);
    assert(nullCmd->boundTarget == nullptr);
    cmd->draw(3);
    assert(nullCmd->draws.size() == 2);
    assert(nullCmd->draws[1].target == nullptr);
    std::cout << "  [PASS] test_set_render_target_binding\n";
}

// ============================================================
// Deferred data flow (Null G-buffer simulation)
// ============================================================

static void test_geometry_pass_fills_gbuffer() {
    nullrhi::NullBackend device;
    auto target = device.createRenderTarget(4, 4, GBufferLayout{});
    assert(target != nullptr);
    auto gbufPipe = device.createGBufferPipeline(defaultMeshVertexFormat());
    assert(gbufPipe != nullptr);

    // PBR material: red albedo, metallic 0.5, roughness 0.25,
    // normalScale 1.0, ao 1.0.
    Material m = Material::pbr(Vec4(1.0f, 0.0f, 0.0f, 1.0f), 0.5f, 0.25f);
    m.normalScale = 1.0f;
    m.ao = 1.0f;
    gbufPipe->setMaterial(m);

    auto cmd = device.createCommandList();
    cmd->setRenderTarget(target.get());
    cmd->setPipeline(gbufPipe.get());
    cmd->draw(3);

    // Attachment 0 (albedo): red.
    auto* albedo = dynamic_cast<nullrhi::NullTexture*>(
        target->colorAttachment(GBufferLayout::kAlbedoSlot));
    assert(albedo != nullptr);
    const auto& apx = albedo->pixelData();
    assert(apx[0] == 255 && apx[1] == 0 && apx[2] == 0 && apx[3] == 255);

    // Attachment 1 (normal): encoded +Z normal (0.5, 0.5, 1.0).
    auto* normal = dynamic_cast<nullrhi::NullTexture*>(
        target->colorAttachment(GBufferLayout::kNormalSlot));
    assert(normal != nullptr);
    const auto& npx = normal->pixelData();
    assert(npx[0] == 128 && npx[1] == 128 && npx[2] == 255 && npx[3] == 255);

    // Attachment 2 (material): metallic 0.5, roughness 0.25,
    // normalScale 1.0, ao 1.0.
    auto* mat = dynamic_cast<nullrhi::NullTexture*>(
        target->colorAttachment(GBufferLayout::kMaterialSlot));
    assert(mat != nullptr);
    const auto& mpx = mat->pixelData();
    assert(mpx[0] == 128 && mpx[1] == 64 && mpx[2] == 255 && mpx[3] == 255);
    std::cout << "  [PASS] test_geometry_pass_fills_gbuffer\n";
}

static void test_non_gbuffer_pipeline_does_not_write() {
    nullrhi::NullBackend device;
    auto target = device.createRenderTarget(4, 4, GBufferLayout{});
    assert(target != nullptr);
    auto meshPipe = device.createMeshPipeline(defaultMeshVertexFormat());
    assert(meshPipe != nullptr);
    meshPipe->setMaterial(Material::pbr(Vec4(1.0f, 0.0f, 0.0f, 1.0f),
                                        0.5f, 0.25f));

    auto cmd = device.createCommandList();
    cmd->setRenderTarget(target.get());
    cmd->setPipeline(meshPipe.get());
    cmd->draw(3);

    // Attachments stay cleared (zero) — only the G-buffer pipeline
    // writes them.
    auto* albedo = dynamic_cast<nullrhi::NullTexture*>(
        target->colorAttachment(GBufferLayout::kAlbedoSlot));
    assert(albedo != nullptr);
    for (std::uint8_t v : albedo->pixelData())
        assert(v == 0);
    std::cout << "  [PASS] test_non_gbuffer_pipeline_does_not_write\n";
}

static void test_lighting_pass_flow() {
    nullrhi::NullBackend device;
    auto target = device.createRenderTarget(4, 4, GBufferLayout{});
    assert(target != nullptr);
    auto lightPipe = device.createLightingPipeline();
    assert(lightPipe != nullptr);
    auto sampler = device.createSampler();
    assert(sampler != nullptr);

    auto cmd = device.createCommandList();
    // Lighting pass renders to the default framebuffer and samples the
    // G-buffer attachments.
    cmd->setRenderTarget(nullptr);
    cmd->setPipeline(lightPipe.get());
    cmd->setTexture(target->colorAttachment(GBufferLayout::kAlbedoSlot), 1);
    cmd->setTexture(target->colorAttachment(GBufferLayout::kNormalSlot), 2);
    cmd->setTexture(target->colorAttachment(GBufferLayout::kMaterialSlot), 3);
    cmd->setSampler(sampler.get(), 4);
    cmd->draw(3);

    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);
    assert(nullCmd->draws.size() == 1);
    assert(nullCmd->draws[0].count == 3);       // fullscreen triangle
    assert(nullCmd->draws[0].target == nullptr); // default framebuffer
    assert(nullCmd->boundTexture ==
           target->colorAttachment(GBufferLayout::kMaterialSlot));
    assert(nullCmd->boundSampler == sampler.get());
    std::cout << "  [PASS] test_lighting_pass_flow\n";
}

// ============================================================
// DeferredRenderer end-to-end
// ============================================================

static void test_deferred_renderer_construction() {
    nullrhi::NullBackend device;
    DeferredRenderer renderer(device, 16, 8);

    assert(renderer.gbuffer() != nullptr);
    assert(renderer.gbuffer()->width() == 16);
    assert(renderer.gbuffer()->height() == 8);
    assert(renderer.gbufferPipeline() != nullptr);
    assert(renderer.lightingPipeline() != nullptr);
    assert(renderer.sampler() != nullptr);
    assert(renderer.width() == 16 && renderer.height() == 8);

    auto* gbufPipe = dynamic_cast<nullrhi::NullPipeline*>(
        renderer.gbufferPipeline());
    assert(gbufPipe != nullptr && gbufPipe->isGBufferPipeline);
    auto* lightPipe = dynamic_cast<nullrhi::NullPipeline*>(
        renderer.lightingPipeline());
    assert(lightPipe != nullptr && lightPipe->isLightingPipeline);
    std::cout << "  [PASS] test_deferred_renderer_construction\n";
}

static void test_deferred_renderer_render() {
    nullrhi::NullBackend device;
    DeferredRenderer renderer(device, 16, 8);

    // Triangle geometry (3 vertices of the default mesh format).
    std::vector<std::uint8_t> verts(3 * 32, 0);
    auto vertexBuffer = device.createBuffer(verts.size());
    vertexBuffer->upload(verts.data(), verts.size());

    DeferredDrawItem item;
    item.geometry = vertexBuffer.get();
    item.vertexCount = 3;
    item.material = Material::pbr(Vec4(0.2f, 0.6f, 0.9f, 1.0f), 0.8f, 0.4f);
    item.material.ao = 0.9f;

    SceneLights lights;
    Mat4 vp;  // identity view-projection

    auto cmd = device.createCommandList();
    renderer.render(*cmd, {item}, lights, vp);

    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);

    // Two passes: geometry into the G-buffer, then lighting to the
    // default framebuffer.
    assert(nullCmd->draws.size() == 2);
    assert(nullCmd->draws[0].target == renderer.gbuffer());
    assert(nullCmd->draws[0].count == 3);
    assert(nullCmd->draws[1].target == nullptr);
    assert(nullCmd->draws[1].count == 3);  // fullscreen triangle

    // G-buffer filled with the item's material values.
    auto* albedo = dynamic_cast<nullrhi::NullTexture*>(
        renderer.gbuffer()->colorAttachment(GBufferLayout::kAlbedoSlot));
    assert(albedo != nullptr);
    const auto& apx = albedo->pixelData();
    // albedo (0.2, 0.6, 0.9) -> (51, 153, 230)
    assert(apx[0] == 51 && apx[1] == 153 && apx[2] == 230 && apx[3] == 255);

    auto* mat = dynamic_cast<nullrhi::NullTexture*>(
        renderer.gbuffer()->colorAttachment(GBufferLayout::kMaterialSlot));
    assert(mat != nullptr);
    const auto& mpx = mat->pixelData();
    // metallic 0.8 -> 204, roughness 0.4 -> 102, normalScale 1.0 -> 255,
    // ao 0.9 -> 230
    assert(mpx[0] == 204 && mpx[1] == 102 && mpx[2] == 255 && mpx[3] == 230);

    // Lighting pass bound the G-buffer attachments + sampler.
    assert(nullCmd->boundTexture ==
           renderer.gbuffer()->colorAttachment(GBufferLayout::kMaterialSlot));
    assert(nullCmd->boundSampler == renderer.sampler());
    std::cout << "  [PASS] test_deferred_renderer_render\n";
}

static void test_deferred_renderer_indexed() {
    nullrhi::NullBackend device;
    DeferredRenderer renderer(device, 8, 8);

    std::vector<std::uint8_t> verts(3 * 32, 0);
    auto vertexBuffer = device.createBuffer(verts.size());
    vertexBuffer->upload(verts.data(), verts.size());

    std::uint32_t indices[3] = {0, 1, 2};
    auto indexBuffer = device.createBuffer(sizeof(indices));
    indexBuffer->upload(indices, sizeof(indices));

    DeferredDrawItem item;
    item.geometry = vertexBuffer.get();
    item.indexBuffer = indexBuffer.get();
    item.vertexCount = 3;
    item.indexCount = 3;
    item.material = Material::pbr(Vec4(1.0f, 1.0f, 1.0f, 1.0f), 0.0f, 0.5f);

    auto cmd = device.createCommandList();
    renderer.render(*cmd, {item}, SceneLights{}, Mat4{});

    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);
    assert(nullCmd->draws.size() == 2);
    assert(nullCmd->draws[0].indexed);
    assert(nullCmd->draws[0].count == 3);       // indexCount
    assert(nullCmd->draws[0].target == renderer.gbuffer());
    assert(nullCmd->draws[1].indexed == false); // lighting pass is not indexed
    std::cout << "  [PASS] test_deferred_renderer_indexed\n";
}

static void test_deferred_renderer_resize() {
    nullrhi::NullBackend device;
    DeferredRenderer renderer(device, 16, 8);
    assert(renderer.gbuffer()->width() == 16);

    renderer.resize(32, 16);
    assert(renderer.width() == 32 && renderer.height() == 16);
    assert(renderer.gbuffer()->width() == 32);
    assert(renderer.gbuffer()->height() == 16);

    // Invalid resize is ignored.
    renderer.resize(0, 0);
    assert(renderer.gbuffer()->width() == 32);
    std::cout << "  [PASS] test_deferred_renderer_resize\n";
}

static void test_deferred_renderer_empty_items() {
    nullrhi::NullBackend device;
    DeferredRenderer renderer(device, 8, 8);

    auto cmd = device.createCommandList();
    renderer.render(*cmd, {}, SceneLights{}, Mat4{});

    auto* nullCmd = dynamic_cast<nullrhi::NullCommandList*>(cmd.get());
    assert(nullCmd != nullptr);
    // No geometry pass, but the lighting pass still runs.
    assert(nullCmd->draws.size() == 1);
    assert(nullCmd->draws[0].count == 3);
    assert(nullCmd->draws[0].target == nullptr);
    std::cout << "  [PASS] test_deferred_renderer_empty_items\n";
}

int main() {
    std::cout << "=== Step 18b: PBR Materials + G-buffer tests ===\n";

    // PBR material data model
    test_pbr_material_defaults();
    test_pbr_material_factory_and_conversion();
    test_gbuffer_layout_constants();

    // Null render target contract
    test_create_render_target();
    test_create_render_target_invalid_size();
    test_deferred_pipeline_kinds();
    test_set_render_target_binding();

    // Deferred data flow
    test_geometry_pass_fills_gbuffer();
    test_non_gbuffer_pipeline_does_not_write();
    test_lighting_pass_flow();

    // DeferredRenderer end-to-end
    test_deferred_renderer_construction();
    test_deferred_renderer_render();
    test_deferred_renderer_indexed();
    test_deferred_renderer_resize();
    test_deferred_renderer_empty_items();

    std::cout << "\n=== All PBR + G-buffer tests passed! ===\n";
    return 0;
}
