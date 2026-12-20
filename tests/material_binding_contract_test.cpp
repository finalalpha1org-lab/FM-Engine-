// ============================================================================
// FM Engine — Material Binding Contract Test (Step 18i)
// ----------------------------------------------------------------------------
// Tests the MaterialBindingContract system for multi-material binding safety.
// Covers:
//   - MaterialBindingLayout: add texture/sampler pairs, slot count,
//     binding assignment, completeness check
//   - PipelineLayoutContract: add slots, capacity, type lookup
//   - MaterialBindingContract: assign bindings, type mismatch detection,
//     out-of-range detection, duplicate detection, coexistence check
// ============================================================================

#include "rendering/MaterialBindingContract.h"

#include <cstdio>
#include <string>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// ---- MaterialBindingLayout ----

static void test_layout_texture_sampler_pair() {
    SECTION("MaterialBindingLayout: Texture Sampler Pair");
    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");

    CHECK(layout.slotCount() == 2, "Layout has 2 slots for texture+sampler");
    CHECK(layout.slot(0) != nullptr, "Slot 0 exists");
    CHECK(layout.slot(0)->name == "albedoTex", "Slot 0 name is albedoTex");
    CHECK(layout.slot(0)->type == fm::BindingType::Texture2D, "Slot 0 is Texture2D");
    CHECK(layout.slot(1) != nullptr, "Slot 1 exists");
    CHECK(layout.slot(1)->name == "albedoTex_sampler", "Slot 1 name is albedoTex_sampler");
    CHECK(layout.slot(1)->type == fm::BindingType::Sampler, "Slot 1 is Sampler");
}

static void test_layout_multiple_pairs() {
    SECTION("MaterialBindingLayout: Multiple Pairs");
    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");
    layout.addTextureSamplePair("normalTex");
    layout.addTextureSamplePair("aoTex");

    CHECK(layout.slotCount() == 6, "Layout has 6 slots for 3 pairs");
    CHECK(layout.slot(2)->name == "normalTex", "Slot 2 name is normalTex");
    CHECK(layout.slot(4)->name == "aoTex", "Slot 4 name is aoTex");
}

static void test_layout_assignment() {
    SECTION("MaterialBindingLayout: Binding Assignment");
    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");

    CHECK(!layout.isComplete(), "Layout not complete before assignment");
    layout.assignBinding(0, 0);
    layout.assignBinding(1, 1);
    CHECK(layout.isComplete(), "Layout complete after assignment");
    CHECK(layout.bindingIndex(0) == 0, "Slot 0 binding index is 0");
    CHECK(layout.bindingIndex(1) == 1, "Slot 1 binding index is 1");

    layout.resetBindings();
    CHECK(!layout.isComplete(), "Layout not complete after reset");
    CHECK(layout.bindingIndex(0) == -1, "Slot 0 binding index is -1 after reset");
}

static void test_layout_add_single_slot() {
    SECTION("MaterialBindingLayout: Add Single Slot");
    fm::MaterialBindingLayout layout;
    layout.addSlot("uniformBuf", fm::BindingType::Texture2D);

    CHECK(layout.slotCount() == 1, "Layout has 1 slot");
    CHECK(layout.slot(0)->type == fm::BindingType::Texture2D, "Slot 0 is Texture2D");
}

// ---- PipelineLayoutContract ----

static void test_pipeline_layout_capacity() {
    SECTION("PipelineLayoutContract: Capacity");
    fm::PipelineLayoutContract pipeline;
    pipeline.addSlot(0, fm::BindingType::Texture2D);
    pipeline.addSlot(1, fm::BindingType::Sampler);
    pipeline.addSlot(2, fm::BindingType::Texture2D);
    pipeline.addSlot(3, fm::BindingType::Sampler);

    CHECK(pipeline.capacity() == 4, "Pipeline capacity is 4");
    CHECK(pipeline.hasSlot(0), "Pipeline has slot 0");
    CHECK(!pipeline.hasSlot(4), "Pipeline does not have slot 4");
    CHECK(!pipeline.hasSlot(-1), "Pipeline does not have slot -1");
}

static void test_pipeline_layout_type_lookup() {
    SECTION("PipelineLayoutContract: Type Lookup");
    fm::PipelineLayoutContract pipeline;
    pipeline.addSlot(0, fm::BindingType::Texture2D);
    pipeline.addSlot(1, fm::BindingType::Sampler);

    CHECK(pipeline.typeAt(0) != nullptr, "Type lookup slot 0 exists");
    CHECK(*pipeline.typeAt(0) == fm::BindingType::Texture2D, "Slot 0 is Texture2D");
    CHECK(*pipeline.typeAt(1) == fm::BindingType::Sampler, "Slot 1 is Sampler");
    CHECK(pipeline.typeAt(5) == nullptr, "Type lookup slot 5 is null");
}

static void test_pipeline_layout_texture_sampler_pair() {
    SECTION("PipelineLayoutContract: Add Texture Sampler Pair");
    fm::PipelineLayoutContract pipeline;
    int start = pipeline.addTextureSamplePair(0);
    CHECK(start == 0, "Texture sampler pair starts at 0");
    CHECK(*pipeline.typeAt(0) == fm::BindingType::Texture2D, "Slot 0 is Texture2D");
    CHECK(*pipeline.typeAt(1) == fm::BindingType::Sampler, "Slot 1 is Sampler");

    int start2 = pipeline.addTextureSamplePair(2);
    CHECK(start2 == 2, "Second pair starts at 2");
    CHECK(*pipeline.typeAt(2) == fm::BindingType::Texture2D, "Slot 2 is Texture2D");
    CHECK(*pipeline.typeAt(3) == fm::BindingType::Sampler, "Slot 3 is Sampler");
    CHECK(pipeline.capacity() == 4, "Pipeline capacity is 4");
}

// ---- MaterialBindingContract: Assignment ----

static void test_contract_assign_valid() {
    SECTION("MaterialBindingContract: Valid Assignment");
    fm::PipelineLayoutContract pipeline;
    pipeline.addTextureSamplePair(0);   // slots 0,1: tex, sampler
    pipeline.addTextureSamplePair(2);   // slots 2,3: tex, sampler

    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");

    fm::MaterialBindingContract contract;
    fm::BindingResult result = contract.assignBindings(layout, pipeline, 0);
    CHECK(result == fm::BindingResult::Ok, "Assignment returns Ok");
    CHECK(std::string(fm::bindingResultName(result)) == "Ok",
          "Binding result name is Ok");
}

static void test_contract_assign_two_materials() {
    SECTION("MaterialBindingContract: Two Materials No Collision");
    fm::PipelineLayoutContract pipeline;
    pipeline.addTextureSamplePair(0);   // slots 0,1
    pipeline.addTextureSamplePair(2);   // slots 2,3
    pipeline.addTextureSamplePair(4);   // slots 4,5

    fm::MaterialBindingLayout mat1;
    mat1.addTextureSamplePair("albedoTex");
    fm::MaterialBindingLayout mat2;
    mat2.addTextureSamplePair("normalTex");

    fm::MaterialBindingContract contract;
    fm::BindingResult r1 = contract.assignBindings(mat1, pipeline, 0);
    CHECK(r1 == fm::BindingResult::Ok, "Material 1 assigned at base 0");
    fm::BindingResult r2 = contract.assignBindings(mat2, pipeline, 2);
    CHECK(r2 == fm::BindingResult::Ok, "Material 2 assigned at base 2");

    // Check coexistence.
    CHECK(fm::MaterialBindingContract::canCoexist(mat1, 0, mat2, 2, pipeline),
          "Two materials can coexist");
}

static void test_contract_type_mismatch() {
    SECTION("MaterialBindingContract: Type Mismatch");
    fm::PipelineLayoutContract pipeline;
    pipeline.addSlot(0, fm::BindingType::Texture2D);
    pipeline.addSlot(1, fm::BindingType::Texture2D);  // wrong: should be Sampler

    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");  // expects tex, sampler

    fm::MaterialBindingContract contract;
    fm::BindingResult result = contract.assignBindings(layout, pipeline, 0);
    CHECK(result == fm::BindingResult::TypeMismatch, "Type mismatch detected");
}

static void test_contract_out_of_range() {
    SECTION("MaterialBindingContract: Out of Range");
    fm::PipelineLayoutContract pipeline;
    pipeline.addSlot(0, fm::BindingType::Texture2D);
    pipeline.addSlot(1, fm::BindingType::Sampler);
    // Only 2 slots — material needs 4 (2 pairs).

    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");
    layout.addTextureSamplePair("normalTex");  // needs slots 2,3

    fm::MaterialBindingContract contract;
    fm::BindingResult result = contract.assignBindings(layout, pipeline, 0);
    CHECK(result == fm::BindingResult::OutOfRange, "Out of range detected");
}

static void test_contract_base_offset() {
    SECTION("MaterialBindingContract: Base Offset");
    fm::PipelineLayoutContract pipeline;
    pipeline.addTextureSamplePair(0);
    pipeline.addTextureSamplePair(2);
    pipeline.addTextureSamplePair(4);

    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");

    fm::MaterialBindingContract contract;
    fm::BindingResult result = contract.assignBindings(layout, pipeline, 4);
    CHECK(result == fm::BindingResult::Ok, "Assignment at base 4 succeeds");

    int b0 = contract.bindingForSlot(layout, 0, 4);
    CHECK(b0 == 4, "Slot 0 binding index at base 4 is 4");
}

static void test_contract_coexistence_overlap() {
    SECTION("MaterialBindingContract: Coexistence Overlap Detection");
    fm::PipelineLayoutContract pipeline;
    pipeline.addTextureSamplePair(0);
    pipeline.addTextureSamplePair(2);

    fm::MaterialBindingLayout mat1;
    mat1.addTextureSamplePair("albedoTex");
    fm::MaterialBindingLayout mat2;
    mat2.addTextureSamplePair("normalTex");

    // Both at base 0 — should collide.
    CHECK(!fm::MaterialBindingContract::canCoexist(mat1, 0, mat2, 0, pipeline),
          "Overlapping bases cannot coexist");

    // Different bases — should coexist.
    CHECK(fm::MaterialBindingContract::canCoexist(mat1, 0, mat2, 2, pipeline),
          "Different bases can coexist");
}

static void test_contract_total_bindings() {
    SECTION("MaterialBindingContract: Total Bindings");
    fm::MaterialBindingLayout layout;
    layout.addTextureSamplePair("albedoTex");
    layout.addTextureSamplePair("normalTex");

    int total = fm::MaterialBindingContract::totalBindings(layout);
    CHECK(total == 4, "Total bindings for 2 pairs is 4");

    fm::MaterialBindingLayout emptyLayout;
    CHECK(fm::MaterialBindingContract::totalBindings(emptyLayout) == 0,
          "Total bindings for empty layout is 0");
}

static void test_contract_coexistence_type_mismatch() {
    SECTION("MaterialBindingContract: Coexistence Type Mismatch");
    fm::PipelineLayoutContract pipeline;
    pipeline.addSlot(0, fm::BindingType::Texture2D);
    pipeline.addSlot(1, fm::BindingType::Texture2D);  // wrong type

    fm::MaterialBindingLayout mat1;
    mat1.addSlot("tex", fm::BindingType::Texture2D);
    fm::MaterialBindingLayout mat2;
    mat2.addSlot("sampler", fm::BindingType::Sampler);

    // mat2 at base 1 expects Sampler but pipeline has Texture2D.
    CHECK(!fm::MaterialBindingContract::canCoexist(mat1, 0, mat2, 1, pipeline),
          "Coexistence fails on type mismatch");
}

int main() {
    std::printf("=== Material Binding Contract 18i ===\n");

    test_layout_texture_sampler_pair();
    test_layout_multiple_pairs();
    test_layout_assignment();
    test_layout_add_single_slot();
    test_pipeline_layout_capacity();
    test_pipeline_layout_type_lookup();
    test_pipeline_layout_texture_sampler_pair();
    test_contract_assign_valid();
    test_contract_assign_two_materials();
    test_contract_type_mismatch();
    test_contract_out_of_range();
    test_contract_base_offset();
    test_contract_coexistence_overlap();
    test_contract_total_bindings();
    test_contract_coexistence_type_mismatch();

    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
