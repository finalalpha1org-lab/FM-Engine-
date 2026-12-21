// ============================================================================
// FM Engine — Tests: Material Instance System (Step 31ii)
// ============================================================================

#include "../engine/material/MaterialInstance.h"
#include <iostream>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { \
        ++g_failed; \
        std::cerr << "  [FAIL] " << __FILE__ << ":" << __LINE__ \
                  << ": " #cond << "\n"; \
    } \
} while(0)

static void resetMgr() {
    fm::MaterialInstanceManager::instance().reset();
}

// ============================================================================
// Test: parameter creation and types
// ============================================================================

static void test_parameters() {
    fm::MaterialParameter p1("myScalar", fm::MaterialParamType::Scalar);
    CHECK(p1.name == "myScalar");
    CHECK(p1.type == fm::MaterialParamType::Scalar);

    fm::MaterialParameter p2("myVec3", fm::MaterialParamType::Vector3);
    CHECK(p2.type == fm::MaterialParamType::Vector3);

    fm::MaterialParameter p3("myVec4", fm::MaterialParamType::Vector4);
    CHECK(p3.type == fm::MaterialParamType::Vector4);

    fm::MaterialParameter p4("myTex", fm::MaterialParamType::Texture);
    CHECK(p4.type == fm::MaterialParamType::Texture);

    fm::MaterialParameter p5("myMask", fm::MaterialParamType::Mask);
    CHECK(p5.type == fm::MaterialParamType::Mask);

    // Value to string.
    p1.floatValue = 0.5f;
    CHECK(p1.valueToString() == "0.5");

    p2.vec3Value = fm::Vec3(1, 2, 3);
    std::string s2 = p2.valueToString();
    CHECK(s2.find("1") != std::string::npos);
    CHECK(s2.find("2") != std::string::npos);
    CHECK(s2.find("3") != std::string::npos);

    // Bounds.
    p1.setBounds(0.0f, 1.0f);
    CHECK(p1.hasMin);
    CHECK(p1.hasMax);
    CHECK(p1.minValue == 0.0f);
    CHECK(p1.maxValue == 1.0f);
}

// ============================================================================
// Test: material instance basics
// ============================================================================

static void test_instance_basics() {
    fm::MaterialInstance inst("TestInstance");
    CHECK(inst.name() == "TestInstance");

    inst.setName("Renamed");
    CHECK(inst.name() == "Renamed");

    fm::Material base = fm::Material::pbr(
        fm::Vec4(0.8f, 0.6f, 0.4f, 1.0f), 0.5f, 0.7f);
    inst.setBaseMaterial(base);

    CHECK(inst.baseMaterial().isPBR);
    CHECK(inst.baseMaterial().metallic == 0.5f);
    CHECK(inst.baseMaterial().roughness == 0.7f);
}

// ============================================================================
// Test: scalar override
// ============================================================================

static void test_scalar_override() {
    fm::MaterialInstance inst("Test");
    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.0f, 0.5f);
    inst.setBaseMaterial(base);

    inst.setScalarOverride("metallic", 0.9f);
    CHECK(inst.hasOverride("metallic"));
    CHECK(inst.overrideCount() == 1);

    auto* override = inst.getOverride("metallic");
    CHECK(override != nullptr);
    CHECK(override->floatValue == 0.9f);
    CHECK(override->type == fm::MaterialParamType::Scalar);

    // Effective material should use the override.
    auto effective = inst.getEffectiveMaterial();
    CHECK(effective.metallic == 0.9f);

    // Remove override — should fall back to base.
    inst.removeOverride("metallic");
    CHECK(!inst.hasOverride("metallic"));
    effective = inst.getEffectiveMaterial();
    CHECK(effective.metallic == 0.0f);  // base value
}

// ============================================================================
// Test: vector override
// ============================================================================

static void test_vector_override() {
    fm::MaterialInstance inst("Test");
    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.0f, 0.5f);
    inst.setBaseMaterial(base);

    inst.setVector4Override("baseColor", fm::Vec4(0.2f, 0.3f, 0.4f, 1.0f));
    auto effective = inst.getEffectiveMaterial();
    CHECK(effective.baseColor.x == 0.2f);
    CHECK(effective.baseColor.y == 0.3f);
    CHECK(effective.baseColor.z == 0.4f);

    inst.setVector3Override("customVec", fm::Vec3(1, 2, 3));
    auto* override = inst.getOverride("customVec");
    CHECK(override != nullptr);
    CHECK(override->vec3Value.x == 1.0f);
    CHECK(override->vec3Value.y == 2.0f);
    CHECK(override->vec3Value.z == 3.0f);
}

// ============================================================================
// Test: texture override
// ============================================================================

static void test_texture_override() {
    fm::MaterialInstance inst("Test");
    inst.setTextureOverride("albedoTexture", "grass_diffuse");

    auto* override = inst.getOverride("albedoTexture");
    CHECK(override != nullptr);
    CHECK(override->type == fm::MaterialParamType::Texture);
    CHECK(override->textureName == "grass_diffuse");
}

// ============================================================================
// Test: multiple overrides
// ============================================================================

static void test_multiple_overrides() {
    fm::MaterialInstance inst("Test");
    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.0f, 0.5f);
    inst.setBaseMaterial(base);

    inst.setScalarOverride("metallic", 0.8f);
    inst.setScalarOverride("roughness", 0.3f);
    inst.setScalarOverride("ao", 0.7f);
    inst.setVector4Override("baseColor", fm::Vec4(0.1f, 0.2f, 0.3f, 1.0f));

    CHECK(inst.overrideCount() == 4);

    auto names = inst.overrideNames();
    CHECK(names.size() == 4);
    CHECK(names[0] == "ao");
    CHECK(names[1] == "baseColor");
    CHECK(names[2] == "metallic");
    CHECK(names[3] == "roughness");

    auto effective = inst.getEffectiveMaterial();
    CHECK(effective.metallic == 0.8f);
    CHECK(effective.roughness == 0.3f);
    CHECK(effective.ao == 0.7f);
    CHECK(effective.baseColor.x == 0.1f);
}

// ============================================================================
// Test: getEffectiveParameter
// ============================================================================

static void test_effective_parameter() {
    fm::MaterialInstance inst("Test");
    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);
    inst.setBaseMaterial(base);

    fm::MaterialParameter param;

    // Base value.
    CHECK(inst.getEffectiveParameter("metallic", param));
    CHECK(param.floatValue == 0.5f);

    // Override value.
    inst.setScalarOverride("metallic", 0.9f);
    CHECK(inst.getEffectiveParameter("metallic", param));
    CHECK(param.floatValue == 0.9f);

    // Remove override.
    inst.removeOverride("metallic");
    CHECK(inst.getEffectiveParameter("metallic", param));
    CHECK(param.floatValue == 0.5f);

    // Unknown parameter.
    CHECK(!inst.getEffectiveParameter("unknown", param));
}

// ============================================================================
// Test: parameter collection
// ============================================================================

static void test_parameter_collection() {
    fm::ParameterCollection coll("Global");

    fm::MaterialParameter sunDir("sunDirection", fm::MaterialParamType::Vector3);
    sunDir.vec3Value = fm::Vec3(0.5f, 0.8f, 0.3f);
    coll.addParameter(sunDir);

    fm::MaterialParameter time("time", fm::MaterialParamType::Scalar);
    time.floatValue = 0.0f;
    coll.addParameter(time);

    CHECK(coll.size() == 2);

    auto* p = coll.getParameter("sunDirection");
    CHECK(p != nullptr);
    CHECK(p->vec3Value.x == 0.5f);

    CHECK(coll.setParameter("time", 1.5f));
    p = coll.getParameter("time");
    CHECK(p->floatValue == 1.5f);

    CHECK(!coll.setParameter("unknown", 1.0f));
}

// ============================================================================
// Test: binding collection to instance
// ============================================================================

static void test_collection_binding() {
    fm::MaterialInstance inst("Test");
    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);
    inst.setBaseMaterial(base);

    inst.setScalarOverride("metallic", 0.3f);

    fm::ParameterCollection coll("Global");
    fm::MaterialParameter metallic("metallic", fm::MaterialParamType::Scalar);
    metallic.floatValue = 0.9f;
    coll.addParameter(metallic);

    inst.bindParameterCollection(coll, "Global");
    CHECK(inst.collectionCount() == 1);

    // Collection should override the instance override.
    auto* bound = inst.getBoundCollection("Global");
    CHECK(bound != nullptr);

    fm::MaterialParameter param;
    CHECK(inst.getEffectiveParameter("metallic", param));
    CHECK(param.floatValue == 0.9f);  // collection wins

    // Unbind.
    CHECK(inst.unbindParameterCollection("Global"));
    CHECK(inst.collectionCount() == 0);

    // After unbind, instance override applies.
    CHECK(inst.getEffectiveParameter("metallic", param));
    CHECK(param.floatValue == 0.3f);
}

// ============================================================================
// Test: clear
// ============================================================================

static void test_clear() {
    fm::MaterialInstance inst("Test");
    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);
    inst.setBaseMaterial(base);

    inst.setScalarOverride("metallic", 0.9f);
    inst.setScalarOverride("roughness", 0.3f);

    fm::ParameterCollection coll("Global");
    inst.bindParameterCollection(coll, "Global");

    CHECK(inst.overrideCount() == 2);
    CHECK(inst.collectionCount() == 1);

    inst.clear();

    CHECK(inst.overrideCount() == 0);
    CHECK(inst.collectionCount() == 0);
}

// ============================================================================
// Test: manager — instance creation
// ============================================================================

static void test_manager_instances() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);

    auto* inst1 = mgr.createInstance("Red", base);
    CHECK(inst1 != nullptr);
    CHECK(inst1->name() == "Red");

    auto* inst2 = mgr.createInstance("Blue", base);
    CHECK(inst2 != nullptr);
    CHECK(inst2 != inst1);

    CHECK(mgr.instanceCount() == 2);
    CHECK(mgr.hasInstance("Red"));
    CHECK(mgr.hasInstance("Blue"));
    CHECK(!mgr.hasInstance("Green"));

    auto names = mgr.instanceNames();
    CHECK(names.size() == 2);
    CHECK(names[0] == "Blue");
    CHECK(names[1] == "Red");

    // Get.
    auto* got = mgr.getInstance("Red");
    CHECK(got == inst1);

    // Remove.
    CHECK(mgr.removeInstance("Red"));
    CHECK(mgr.instanceCount() == 1);
    CHECK(!mgr.removeInstance("Red"));
}

// ============================================================================
// Test: manager — dynamic instances
// ============================================================================

static void test_manager_dynamic() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);

    auto* dyn = mgr.createDynamicInstance("Water", base);
    CHECK(dyn != nullptr);
    CHECK(dyn->isDirty() == false);

    // Set scalar — should mark dirty.
    dyn->setScalar("roughness", 0.1f);
    CHECK(dyn->isDirty());

    // Clear dirty.
    dyn->clearDirty();
    CHECK(!dyn->isDirty());

    // Get as dynamic.
    auto* got = mgr.getDynamicInstance("Water");
    CHECK(got == dyn);

    // Get as regular instance.
    auto* baseInst = mgr.getInstance("Water");
    CHECK(baseInst == dyn);

    // Non-dynamic instance — getDynamicInstance returns nullptr.
    auto* inst = mgr.createInstance("Static", base);
    CHECK(mgr.getDynamicInstance("Static") == nullptr);
}

// ============================================================================
// Test: manager — collections
// ============================================================================

static void test_manager_collections() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    auto* coll = mgr.createCollection("Global");
    CHECK(coll != nullptr);
    CHECK(coll->name == "Global");

    fm::MaterialParameter param("sunDirection", fm::MaterialParamType::Vector3);
    param.vec3Value = fm::Vec3(0.5f, 1.0f, 0.2f);
    coll->addParameter(param);

    CHECK(mgr.collectionCount() == 1);
    CHECK(mgr.hasCollection("Global"));
    CHECK(mgr.getCollection("Global") == coll);

    auto names = mgr.collectionNames();
    CHECK(names.size() == 1);
    CHECK(names[0] == "Global");

    // Remove.
    CHECK(mgr.removeCollection("Global"));
    CHECK(mgr.collectionCount() == 0);
    CHECK(!mgr.removeCollection("Global"));
}

// ============================================================================
// Test: manager — collection applied to instances
// ============================================================================

static void test_manager_apply_collection() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);

    auto* inst1 = mgr.createInstance("A", base);
    auto* inst2 = mgr.createInstance("B", base);
    auto* inst3 = mgr.createInstance("C", base);

    auto* coll = mgr.createCollection("Global");
    fm::MaterialParameter metallic("metallic", fm::MaterialParamType::Scalar);
    metallic.floatValue = 0.9f;
    coll->addParameter(metallic);

    // Bind to inst1 and inst2 only.
    inst1->bindParameterCollection(*coll, "Global");
    inst2->bindParameterCollection(*coll, "Global");

    // Apply to all — should update inst1 and inst2.
    auto count = mgr.applyCollectionToAll("Global");
    CHECK(count == 2);

    // inst3 has no collection bound.
    CHECK(inst3->getBoundCollection("Global") == nullptr);
}

// ============================================================================
// Test: manager — remove collection unbinds
// ============================================================================

static void test_remove_collection_unbinds() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);
    auto* inst = mgr.createInstance("A", base);

    auto* coll = mgr.createCollection("Global");
    inst->bindParameterCollection(*coll, "Global");
    CHECK(inst->collectionCount() == 1);

    mgr.removeCollection("Global");
    CHECK(inst->collectionCount() == 0);
}

// ============================================================================
// Test: manager reset
// ============================================================================

static void test_manager_reset() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);
    mgr.createInstance("A", base);
    mgr.createDynamicInstance("B", base);
    mgr.createCollection("Global");

    CHECK(mgr.instanceCount() == 2);
    CHECK(mgr.collectionCount() == 1);

    mgr.reset();

    CHECK(mgr.instanceCount() == 0);
    CHECK(mgr.collectionCount() == 0);
}

// ============================================================================
// Test: full pipeline
// ============================================================================

static void test_full_pipeline() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    // Base material.
    fm::Material base = fm::Material::pbr(
        fm::Vec4(0.8f, 0.7f, 0.6f, 1.0f), 0.3f, 0.6f);

    // Create instances.
    auto* red = mgr.createInstance("RedMetal", base);
    red->setScalarOverride("metallic", 1.0f);
    red->setScalarOverride("roughness", 0.2f);
    red->setVector4Override("baseColor", fm::Vec4(0.9f, 0.1f, 0.1f, 1.0f));

    auto* blue = mgr.createInstance("BlueRubber", base);
    blue->setScalarOverride("metallic", 0.0f);
    blue->setScalarOverride("roughness", 0.9f);
    blue->setVector4Override("baseColor", fm::Vec4(0.1f, 0.2f, 0.9f, 1.0f));

    auto* water = mgr.createDynamicInstance("Water", base);
    water->setScalarOverride("metallic", 0.0f);
    water->setScalarOverride("roughness", 0.1f);
    water->setScalarOverride("ao", 0.8f);

    // Verify effective materials.
    auto redMat = red->getEffectiveMaterial();
    CHECK(redMat.metallic == 1.0f);
    CHECK(redMat.roughness == 0.2f);
    CHECK(redMat.baseColor.x == 0.9f);

    auto blueMat = blue->getEffectiveMaterial();
    CHECK(blueMat.metallic == 0.0f);
    CHECK(blueMat.roughness == 0.9f);
    CHECK(blueMat.baseColor.z == 0.9f);

    // Dynamic instance update.
    CHECK(!water->isDirty());
    water->setScalar("roughness", 0.15f);
    CHECK(water->isDirty());
    auto waterMat = water->getEffectiveMaterial();
    CHECK(waterMat.roughness == 0.15f);
    water->clearDirty();
    CHECK(!water->isDirty());

    // Global collection.
    auto* coll = mgr.createCollection("Global");
    fm::MaterialParameter sunColor("sunColor", fm::MaterialParamType::Vector4);
    sunColor.vec4Value = fm::Vec4(1.0f, 0.95f, 0.8f, 1.0f);
    coll->addParameter(sunColor);

    red->bindParameterCollection(*coll, "Global");
    CHECK(red->collectionCount() == 1);

    // Apply collection.
    auto count = mgr.applyCollectionToAll("Global");
    CHECK(count == 1);

    // Stats.
    CHECK(mgr.instanceCount() == 3);
    CHECK(mgr.collectionCount() == 1);
}

// ============================================================================
// Test: thread safety
// ============================================================================

#include <thread>

static void test_thread_safety() {
    resetMgr();
    auto& mgr = fm::MaterialInstanceManager::instance();

    fm::Material base = fm::Material::pbr(fm::Vec4(1, 1, 1, 1), 0.5f, 0.5f);

    std::vector<std::thread> threads;
    constexpr int kNumThreads = 8;

    for (int t = 0; t < kNumThreads; ++t) {
        threads.emplace_back([&mgr, t, &base]() {
            for (int i = 0; i < 20; ++i) {
                std::string name = "T" + std::to_string(t) + "_" +
                                   std::to_string(i);
                auto* inst = mgr.createInstance(name, base);
                inst->setScalarOverride("metallic",
                                        static_cast<float>(i) / 20.0f);
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    // 8 threads * 20 instances = 160.
    CHECK(mgr.instanceCount() == 160);
}

// ============================================================================
// Main
// ============================================================================

int main() {
    test_parameters();
    test_instance_basics();
    test_scalar_override();
    test_vector_override();
    test_texture_override();
    test_multiple_overrides();
    test_effective_parameter();
    test_parameter_collection();
    test_collection_binding();
    test_clear();
    test_manager_instances();
    test_manager_dynamic();
    test_manager_collections();
    test_manager_apply_collection();
    test_remove_collection_unbinds();
    test_manager_reset();
    test_full_pipeline();
    test_thread_safety();

    std::cout << "\n=== Results: " << g_passed
              << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
