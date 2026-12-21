// FM Engine — Step 18f, slice 2: Material Inspector & AssetManager
// Material export wiring tests.
//
// Covers:
//   MaterialInspector — node view, param view/edit, preview bake,
//                      WGSL emission, formatPanel
//   MaterialAsset — create from graph, registry integration, find/list,
//                   release
//   AssetManager material export/import — JSON file round-trip with
//                   graph, baked PBR values, and WGSL

#include "editor/MaterialInspector.h"
#include "rhi/RHI.h"
#include "rhi/null/NullBackend.h"
#include "editor/AssetInspector.h"
#include "shared/AssetManager.h"

#include <cmath>
#include <cstdio>
#include <string>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(cond)) {                                                    \
            ++g_failures;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                 \
    } while (0)

// Builds a small material graph for testing.
static void buildGraph(fm::FlowGraph& g) {
    fm::registerMaterialNodes();
    int uv = g.addNode(fm::createFlowNode("MaterialUVInput"));
    int tex = g.addNode(fm::createFlowNode("TextureSample"));
    auto* texNode = g.node(tex);
    texNode->params = fm::JsonValue::makeObject({
        {"texture", fm::JsonValue::makeString("")},
        {"fallbackColor",
         fm::JsonValue::makeArray({fm::JsonValue::makeNumber(0.9),
                                   fm::JsonValue::makeNumber(0.1),
                                   fm::JsonValue::makeNumber(0.2),
                                   fm::JsonValue::makeNumber(1.0)})}});
    int noise = g.addNode(fm::createFlowNode("NoiseFbm"));
    auto* noiseNode = g.node(noise);
    noiseNode->params = fm::JsonValue::makeObject({
        {"seed", fm::JsonValue::makeNumber(5)},
        {"octaves", fm::JsonValue::makeNumber(3)},
        {"frequency", fm::JsonValue::makeNumber(1.5)},
        {"amplitude", fm::JsonValue::makeNumber(1.0)}});
    int out = g.addNode(fm::createFlowNode("PBRMaterialOutput"));

    g.addWire(uv, 0, tex, 0);
    g.addWire(uv, 0, noise, 0);
    g.addWire(tex, 0, out, 0);
    g.addWire(noise, 0, out, 2);
}

// ---- MaterialInspector ----

static void test_inspector_node_view() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildGraph(g);

    fm::MaterialInspector ins(&g);
    auto nodes = ins.listNodes();
    CHECK(nodes.size() == 4);

    bool allMaterial = true;
    for (const auto& n : nodes)
        if (!n.isMaterialNode) allMaterial = false;
    CHECK(allMaterial);

    // PBRMaterialOutput is present and flagged.
    bool foundOut = false;
    for (const auto& n : nodes)
        if (n.type == "PBRMaterialOutput") foundOut = true;
    CHECK(foundOut);

    // getNode on a valid index.
    auto one = ins.getNode(0);
    CHECK(one.index == 0);
    CHECK(one.type == "MaterialUVInput");
}

static void test_inspector_param_edit() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildGraph(g);
    fm::MaterialInspector ins(&g);

    // Find the noise node and edit seed/octaves.
    int noiseIdx = -1;
    for (const auto& n : ins.listNodes())
        if (n.type == "NoiseFbm") noiseIdx = n.index;
    CHECK(noiseIdx >= 0);

    // Initial params.
    auto params = ins.listParams(noiseIdx);
    bool hasSeed = false, hasOctaves = false;
    for (const auto& p : params) {
        if (p.key == "seed") hasSeed = true;
        if (p.key == "octaves") hasOctaves = true;
    }
    CHECK(hasSeed);
    CHECK(hasOctaves);

    // Edit seed + octaves via the param API.
    CHECK(ins.setParamInt(noiseIdx, "seed", 42));
    CHECK(ins.setParamInt(noiseIdx, "octaves", 8));

    // Verify the edit persisted in the graph.
    auto* node = g.node(noiseIdx);
    CHECK(node->params.find("seed") != nullptr);
    CHECK(node->params.find("seed")->asNumber() == 42.0);
    CHECK(node->params.find("octaves")->asNumber() == 8.0);

    // Edit a string param (texture) and a vec4 param.
    int texIdx = -1;
    for (const auto& n : ins.listNodes())
        if (n.type == "TextureSample") texIdx = n.index;
    CHECK(texIdx >= 0);
    CHECK(ins.setParamString(texIdx, "texture", "rock"));
    CHECK(g.node(texIdx)->params.find("texture")->asString() == "rock");

    CHECK(ins.setParamVec4(texIdx, "fallbackColor", fm::Vec4{0.1f, 0.2f, 0.3f, 1.0f}));
    auto* fb = g.node(texIdx)->params.find("fallbackColor");
    CHECK(fb != nullptr);
    CHECK(std::fabs(fb->asArray()[0].asNumber() - 0.1f) < 1e-6f);

    // Editing a missing key on a missing node fails.
    CHECK(!ins.setParamInt(999, "seed", 1));
}

static void test_inspector_preview_bake() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildGraph(g);
    fm::MaterialInspector ins(&g);

    fm::MaterialInspector::Preview pv = ins.bakePreview();
    CHECK(pv.success);
    // fallbackColor = (0.9, 0.1, 0.2, 1.0)
    CHECK(std::fabs(pv.material.albedo.x - 0.9f) < 1e-5f);
    CHECK(std::fabs(pv.material.albedo.y - 0.1f) < 1e-5f);
    CHECK(std::fabs(pv.material.albedo.z - 0.2f) < 1e-5f);
    CHECK(std::fabs(pv.material.albedo.w - 1.0f) < 1e-5f);
    // roughness from fbm in [0,1]
    CHECK(pv.material.roughness >= 0.0f && pv.material.roughness <= 1.0f);
    // summary is populated
    CHECK(pv.summary.find("Albedo") != std::string::npos);
    CHECK(pv.summary.find("Metallic") != std::string::npos);

    // Preview reflects param edits.
    for (const auto& n : ins.listNodes()) {
        if (n.type == "TextureSample") {
            ins.setParamVec4(n.index, "fallbackColor", fm::Vec4{0.5f, 0.5f, 0.5f, 1.0f});
        }
    }
    fm::MaterialInspector::Preview pv2 = ins.bakePreview();
    CHECK(std::fabs(pv2.material.albedo.x - 0.5f) < 1e-5f);
}

static void test_inspector_wgsl_and_panel() {
    fm::registerMaterialNodes();
    fm::FlowGraph g;
    buildGraph(g);
    fm::MaterialInspector ins(&g);

    std::string wgsl = ins.wgslSource();
    CHECK(wgsl.find("fn materialEval") != std::string::npos);
    CHECK(wgsl.find("struct MaterialOutput") != std::string::npos);
    CHECK(wgsl.find("fbm2D") != std::string::npos);

    std::string panel = ins.formatPanel();
    CHECK(panel.find("=== Material Graph ===") != std::string::npos);
    CHECK(panel.find("Nodes:") != std::string::npos);
    CHECK(panel.find("Preview Bake") != std::string::npos);
    CHECK(panel.find("WGSL") != std::string::npos);
    CHECK(panel.find("seed") != std::string::npos);
}

// ---- MaterialAsset lifecycle ----

static void test_material_asset_lifecycle() {
    fm::registerMaterialNodes();
    fm::nullrhi::NullBackend device;
    fm::AssetRegistry registry;
    fm::AssetManager mgr(registry, device);

    fm::FlowGraph g;
    buildGraph(g);

    fm::MaterialAsset asset = mgr.createMaterialAsset("test_mat", g);
    CHECK(asset.isValid());
    CHECK(asset.name == "test_mat");
    CHECK(asset.registryId > 0);
    CHECK(!asset.graphJson.empty());
    CHECK(!asset.wgslSource.empty());
    CHECK(asset.wgslSource.find("fn materialEval") != std::string::npos);
    CHECK(mgr.materialAssetCount() == 1);

    // Registry integration.
    auto* meta = registry.findById(asset.registryId);
    CHECK(meta != nullptr);
    CHECK(meta->name == "test_mat");
    CHECK(meta->type == fm::AssetType::Material);

    // Find by id and name.
    CHECK(mgr.findMaterialAsset(asset.registryId) != nullptr);
    CHECK(mgr.findMaterialAssetByName("test_mat") != nullptr);
    CHECK(mgr.findMaterialAssetByName("missing") == nullptr);

    // toGraph round-trip.
    fm::FlowGraph restored;
    CHECK(asset.toGraph(restored));
    CHECK(restored.nodeCount() == g.nodeCount());

    // Release.
    CHECK(mgr.releaseMaterialAsset(asset.registryId));
    CHECK(mgr.materialAssetCount() == 0);
    CHECK(registry.findById(asset.registryId) == nullptr);
    CHECK(!mgr.releaseMaterialAsset(asset.registryId)); // double release
}

static void test_material_asset_from_json() {
    fm::registerMaterialNodes();
    fm::nullrhi::NullBackend device;
    fm::AssetRegistry registry;
    fm::AssetManager mgr(registry, device);

    fm::FlowGraph g;
    buildGraph(g);
    std::string json = g.serialize();

    fm::MaterialAsset asset = mgr.createMaterialAssetFromJson("from_json", json);
    CHECK(asset.isValid());
    CHECK(asset.name == "from_json");
    CHECK(asset.material.albedo.x > 0.0f);
    CHECK(mgr.materialAssetCount() == 1);
}

// ---- Export / import round-trip ----

static void test_material_export_import() {
    fm::registerMaterialNodes();
    fm::nullrhi::NullBackend device;
    fm::AssetRegistry registry;
    fm::AssetManager mgr(registry, device);

    fm::FlowGraph g;
    buildGraph(g);
    fm::MaterialAsset asset = mgr.createMaterialAsset("export_mat", g);

    const std::string path = "/tmp/fm_material_export_test.json";

    // Export.
    CHECK(mgr.exportMaterialAsset(asset.registryId, path));

    // Release the original, then import from the file.
    CHECK(mgr.releaseMaterialAsset(asset.registryId));
    CHECK(mgr.materialAssetCount() == 0);

    fm::MaterialAsset imported = mgr.importMaterialAsset(path);
    CHECK(imported.isValid());
    CHECK(imported.name == "export_mat");
    CHECK(mgr.materialAssetCount() == 1);

    // The imported graph matches the original.
    fm::FlowGraph g1, g2;
    CHECK(asset.toGraph(g1));
    CHECK(imported.toGraph(g2));
    CHECK(g1.nodeCount() == g2.nodeCount());
    CHECK(g1.serialize() == g2.serialize());

    // Baked material matches.
    CHECK(std::fabs(imported.material.albedo.x - asset.material.albedo.x) < 1e-6f);
    CHECK(std::fabs(imported.material.roughness - asset.material.roughness) < 1e-6f);

    // WGSL matches.
    CHECK(imported.wgslSource == asset.wgslSource);

    // Import of a missing file fails gracefully.
    fm::MaterialAsset bad = mgr.importMaterialAsset("/tmp/fm_no_such_file_xyz.json");
    CHECK(!bad.isValid());
}

static void test_asset_report_includes_materials() {
    fm::registerMaterialNodes();
    fm::nullrhi::NullBackend device;
    fm::AssetRegistry registry;
    fm::AssetManager mgr(registry, device);

    fm::FlowGraph g;
    buildGraph(g);
    mgr.createMaterialAsset("rep_mat", g);

    std::string report = mgr.formatReport();
    CHECK(report.find("Material assets: 1") != std::string::npos);
    CHECK(report.find("Material Assets:") != std::string::npos);
    CHECK(report.find("rep_mat") != std::string::npos);
}

int main() {
    test_inspector_node_view();
    test_inspector_param_edit();
    test_inspector_preview_bake();
    test_inspector_wgsl_and_panel();
    test_material_asset_lifecycle();
    test_material_asset_from_json();
    test_material_export_import();
    test_asset_report_includes_materials();

    if (g_failures == 0) {
        std::printf("material_inspector_test: all %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("material_inspector_test: %d/%d checks FAILED\n", g_failures,
                g_checks);
    return 1;
}
