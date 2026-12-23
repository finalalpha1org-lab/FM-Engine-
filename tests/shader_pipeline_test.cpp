// ============================================================================
// FM Engine — Shader Compilation Pipeline tests
// ----------------------------------------------------------------------------
// Verifies the engine-side shader compilation pipeline (mirrors Godot's
// shader_preprocessor → shader_compiler → rendering_shader_container):
//
//   - ShaderLibrary: register/lookup fragments
//   - ShaderPreprocessor: #include resolution + #define macro expansion
//   - ShaderCache: hash-keyed caching of preprocessed programs
//   - ShaderCompiler: preprocess → cache → compile flow
//   - CompiledShader: validity, cache-hit detection
// ============================================================================

#include "rhi/ShaderPipeline.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>

using namespace fm;

static int g_checks = 0;
#define CHECK(cond) do { ++g_checks; assert(cond); } while (0)

// ============================================================
// Test: ShaderLibrary
// ============================================================
static void test_library() {
    std::cout << "-- ShaderLibrary --\n";
    ShaderLibrary lib;
    CHECK(lib.size() == 0);

    lib.registerFragment("common/lighting", "struct Lighting { ambient: vec4; };");
    lib.registerFragment("common/pbr", "fn pbr(albedo: vec4) -> vec4 { return albedo; }");

    CHECK(lib.size() == 2);
    CHECK(lib.has("common/lighting"));
    CHECK(!lib.has("common/missing"));

    const std::string* light = lib.lookup("common/lighting");
    CHECK(light != nullptr);
    CHECK(light->find("struct Lighting") != std::string::npos);

    CHECK(lib.lookup("common/missing") == nullptr);
    std::cout << "  ok: register/lookup/has\n";
}

// ============================================================
// Test: #define collection + macro expansion
// ============================================================
static void test_macro_expansion() {
    std::cout << "-- ShaderPreprocessor: macro expansion --\n";
    ShaderLibrary lib;
    ShaderPreprocessor pp(lib);

    ShaderSource src;
    src.stage = ShaderStage::Vertex;
    src.source =
        "#define MAX_BONES 64\n"
        "#define FOV 90.0\n"
        "void main() {\n"
        "    int bones = MAX_BONES;\n"
        "    float f = FOV;\n"
        "}\n";

    std::string result = pp.preprocess(src);

    CHECK(result.find("64") != std::string::npos);
    CHECK(result.find("90.0") != std::string::npos);
    CHECK(result.find("#define") == std::string::npos);
    std::cout << "  ok: #define macros expanded\n";
}

// ============================================================
// Test: #include resolution
// ============================================================
static void test_include_resolution() {
    std::cout << "-- ShaderPreprocessor: #include resolution --\n";
    ShaderLibrary lib;
    lib.registerFragment("common/lighting",
        "struct Lighting { ambient: vec4; };\n"
        "fn applyLighting(c: vec4) -> vec4 { return c * ambient; }\n");
    lib.registerFragment("common/pbr",
        "fn pbr(albedo: vec4) -> vec4 { return albedo; }\n");

    ShaderPreprocessor pp(lib);

    ShaderSource src;
    src.stage = ShaderStage::Fragment;
    src.source =
        "#include \"common/lighting\"\n"
        "#include \"common/pbr\"\n"
        "fn shade() {\n"
        "    applyLighting(vec4(1.0));\n"
        "    pbr(vec4(1.0));\n"
        "}\n";

    std::string result = pp.preprocess(src);

    CHECK(result.find("struct Lighting") != std::string::npos);
    CHECK(result.find("fn applyLighting") != std::string::npos);
    CHECK(result.find("fn pbr") != std::string::npos);
    CHECK(result.find("#include") == std::string::npos);
    std::cout << "  ok: #include directives resolved\n";
}

// ============================================================
// Test: unknown include is marked, not fatal
// ============================================================
static void test_unknown_include() {
    std::cout << "-- ShaderPreprocessor: unknown include --\n";
    ShaderLibrary lib;
    ShaderPreprocessor pp(lib);

    ShaderSource src;
    src.stage = ShaderStage::Vertex;
    src.source =
        "void main() {}\n"
        "#include \"missing/fragment\"\n";

    std::string result = pp.preprocess(src);
    CHECK(result.find("[unresolved include: missing/fragment]") != std::string::npos);
    CHECK(result.find("void main()") != std::string::npos);
    std::cout << "  ok: unknown include marked, source preserved\n";
}

// ============================================================
// Test: program-level defines
// ============================================================
static void test_program_defines() {
    std::cout << "-- ShaderPreprocessor: program-level defines --\n";
    ShaderLibrary lib;
    ShaderPreprocessor pp(lib);

    ShaderSource src;
    src.stage = ShaderStage::Vertex;
    src.source = "void main() { int x = ENABLE_PBR; }\n";
    src.defines = {"ENABLE_PBR"};

    std::string result = pp.preprocess(src);
    CHECK(result.find("int x = 1;") != std::string::npos);
    std::cout << "  ok: program-level defines applied\n";
}

// ============================================================
// Test: ShaderCache hash + store/lookup
// ============================================================
static void test_cache() {
    std::cout << "-- ShaderCache --\n";
    ShaderCache cache;
    CHECK(cache.size() == 0);

    ShaderProgram p1;
    p1.addStage(ShaderStage::Vertex, "void main() {}");
    p1.addStage(ShaderStage::Fragment, "fn frag() -> vec4 { return vec4(1.0); }");

    std::uint64_t h1 = ShaderCache::hashProgram(p1);
    CHECK(h1 != 0);

    std::vector<std::string> preprocessed = {"void main() {}", "fn frag() -> vec4 { return vec4(1.0); }"};
    cache.store(h1, preprocessed);
    CHECK(cache.size() == 1);

    const std::vector<std::string>* got = cache.lookup(h1);
    CHECK(got != nullptr);
    CHECK(got->size() == 2);
    CHECK(got->at(0) == "void main() {}");

    ShaderProgram p2;
    p2.addStage(ShaderStage::Vertex, "void main() {}");
    p2.addStage(ShaderStage::Fragment, "fn frag() -> vec4 { return vec4(1.0); }");
    CHECK(ShaderCache::hashProgram(p2) == h1);

    ShaderProgram p3;
    p3.addStage(ShaderStage::Vertex, "void main2() {}");
    CHECK(ShaderCache::hashProgram(p3) != h1);
    CHECK(cache.lookup(ShaderCache::hashProgram(p3)) == nullptr);

    std::cout << "  ok: hash + store/lookup\n";
}

// ============================================================
// Test: ShaderCompiler full flow (compile + cache hit)
// ============================================================
static void test_compiler() {
    std::cout << "-- ShaderCompiler --\n";
    ShaderLibrary lib;
    lib.registerFragment("inc", "fn helper() {}");

    ShaderCompiler compiler;
    compiler.setLibrary(lib);

    ShaderCache cache;
    compiler.setCache(&cache);

    ShaderProgram program;
    program.addStage(ShaderStage::Vertex,
                     "#include \"inc\"\n#define N 4\nvoid main() { int x = N; }");
    program.addStage(ShaderStage::Fragment,
                     "fn frag() -> vec4 { return vec4(1.0); }");

    CompiledShader c1 = compiler.compile(program);
    CHECK(c1.isValid());
    CHECK(!c1.fromCache);
    CHECK(c1.sources.size() == 2);
    CHECK(c1.sources.at(0).find("fn helper()") != std::string::npos);
    CHECK(c1.sources.at(0).find("int x = 4;") != std::string::npos);
    CHECK(cache.size() == 1);

    CompiledShader c2 = compiler.compile(program);
    CHECK(c2.isValid());
    CHECK(c2.fromCache);
    CHECK(c2.hash == c1.hash);
    CHECK(c2.sources == c1.sources);

    std::cout << "  ok: compile + cache hit\n";
}

// ============================================================
// Test: compiler without cache (always preprocesses)
// ============================================================
static void test_compiler_no_cache() {
    std::cout << "-- ShaderCompiler: no cache --\n";
    ShaderCompiler compiler;

    ShaderProgram program;
    program.addStage(ShaderStage::Compute, "fn compute() {}");

    CompiledShader c1 = compiler.compile(program);
    CHECK(c1.isValid());
    CHECK(!c1.fromCache);

    CompiledShader c2 = compiler.compile(program);
    CHECK(c2.isValid());
    CHECK(!c2.fromCache);
    CHECK(c2.hash == c1.hash);

    std::cout << "  ok: no-cache mode preprocesses every time\n";
}

// ============================================================
// Test: ShaderProgram stage management
// ============================================================
static void test_program_stages() {
    std::cout << "-- ShaderProgram stages --\n";
    ShaderProgram p;
    CHECK(!p.hasStage(ShaderStage::Vertex));
    CHECK(p.stage(ShaderStage::Fragment) == nullptr);

    p.addStage(ShaderStage::Vertex, "void main() {}");
    p.addStage(ShaderStage::Fragment, "fn frag() {}");

    CHECK(p.stages.size() == 2);
    CHECK(p.hasStage(ShaderStage::Vertex));
    CHECK(p.hasStage(ShaderStage::Fragment));
    CHECK(!p.hasStage(ShaderStage::Compute));

    const ShaderSource* frag = p.stage(ShaderStage::Fragment);
    CHECK(frag != nullptr);
    CHECK(frag->source == "fn frag() {}");

    std::cout << "  ok: stage management\n";
}

// ============================================================
// Main
// ============================================================
int main() {
    std::cout << "== Shader Pipeline Tests ==\n";
    test_library();
    test_macro_expansion();
    test_include_resolution();
    test_unknown_include();
    test_program_defines();
    test_cache();
    test_compiler();
    test_compiler_no_cache();
    test_program_stages();

    std::cout << "\n--- Results: " << g_checks << " passed, 0 failed ---\n";
    return 0;
}
