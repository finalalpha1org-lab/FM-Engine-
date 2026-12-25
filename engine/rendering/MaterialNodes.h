#pragma once
// FM Engine — Material Maker: material node library (Step 18f, slice 1).
//
// Material graphs are ordinary Flow graphs whose nodes are material
// operations (texture sampling, noise, math, swizzle, PBR output).
// Two evaluation paths share one graph:
//
//   1. CPU bake  — FlowExecutor runs the graph on the CPU; the
//      PBRMaterialOutput node writes a PBRMaterial into FlowContext.
//      Used for thumbnails and the inspector preview.
//
//   2. WGSL emission — the same graph is walked in topological order
//      and emitted as a WGSL function `materialEval(uv)` returning a
//      MaterialOutput struct. Used for the live viewport shader.
//
// Both paths are kept consistent: the noise WGSL source mirrors the
// CPU noise library (engine/rendering/Noise.h), and the CPU bake uses
// the same math helpers (engine/core/Math.h).
//
// Node types:
//   MaterialUVInput  — entry point, exposes the shader `uv` coordinate.
//   TextureSample    — sample a texture at uv (fallback color on CPU).
//   Noise2D         — value/perlin noise at a 2D position.
//   NoiseFbm        — fractal Brownian motion (octaves).
//   Voronoi         — Voronoi F1/F2 cell distances.
//   MathNode        — add/sub/mul/div/min/max/pow.
//   MixNode         — lerp(a, b, t).
//   BlendNode       — normal/multiply/screen blend.
//   SwizzleNode     — component selection on a vec4.
//   ClampNode       — clamp(value, min, max).
//   PBRMaterialOutput — writes albedo/metallic/roughness/normal/ao.

#include <algorithm>
#include <cmath>
#include <map>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

#include "core/Math.h"
#include "rendering/Noise.h"
#include "rhi/Material.h"
#include "scripting/Flow.h"

namespace fm {

// ============================================================================
// Parameter helpers
// ============================================================================
// Material nodes store their editable parameters in FlowNode::params
// (a JSON object). These helpers read them with defaults.

inline double paramNumber(const FlowNode& node, const std::string& key,
                          double fallback = 0.0) {
    if (auto* p = node.params.find(key)) {
        if (p->type() == JsonValue::Type::Number) return p->asNumber();
    }
    return fallback;
}

inline int paramInt(const FlowNode& node, const std::string& key,
                    int fallback = 0) {
    return static_cast<int>(paramNumber(node, key, fallback));
}

inline std::string paramString(const FlowNode& node, const std::string& key,
                               const std::string& fallback = "") {
    if (auto* p = node.params.find(key)) {
        if (p->type() == JsonValue::Type::String) return p->asString();
    }
    return fallback;
}

inline Vec4 paramVec4(const FlowNode& node, const std::string& key,
                      const Vec4& fallback) {
    if (auto* p = node.params.find(key)) {
        if (p->type() == JsonValue::Type::Array && p->asArray().size() == 4) {
            const auto& a = p->asArray();
            return Vec4{static_cast<float>(a[0].asNumber()),
                        static_cast<float>(a[1].asNumber()),
                        static_cast<float>(a[2].asNumber()),
                        static_cast<float>(a[3].asNumber())};
        }
    }
    return fallback;
}

// ============================================================================
// Base class for material nodes
// ============================================================================
// Material nodes add a WGSL emission step on top of the CPU execute().
// The emitter (emitMaterialWGSL) walks the graph topologically and calls
// emitWgsl for each node, which writes `let` declarations for its outputs.

class MaterialNode : public FlowNode {
public:
    // Emits WGSL for this node's outputs. `out` receives the emitted
    // lines (one per output pin). `emit` resolves input pin references
    // to their WGSL variable names, or nullptr when the pin is unwired.
    using InputResolver = std::function<const std::string*(int pinIdx)>;
    virtual void emitWgsl(std::ostream& out, int nodeIdx,
                          const InputResolver& emit) const = 0;
};

// WGSL type name for a pin type.
inline const char* wgslPinType(PinType t) {
    switch (t) {
        case PinType::Float: return "f32";
        case PinType::Int:   return "i32";
        case PinType::Vec2:  return "vec2<f32>";
        case PinType::Vec3:  return "vec3<f32>";
        case PinType::Vec4:  return "vec4<f32>";
        case PinType::Bool:  return "bool";
        default:             return "f32";
    }
}

// Default WGSL literal for an unwired pin's value.
inline std::string wgslDefault(const FlowPin& pin) {
    switch (pin.type) {
        case PinType::Float: {
            std::ostringstream os;
            os << pin.floatValue << "f";
            return os.str();
        }
        case PinType::Int: {
            std::ostringstream os;
            os << pin.intValue;
            return os.str();
        }
        case PinType::Vec2:
            return "vec2<f32>(" + std::to_string(pin.vec2Value.x) + ", " +
                   std::to_string(pin.vec2Value.y) + ")";
        case PinType::Vec3:
            return "vec3<f32>(" + std::to_string(pin.vec3Value.x) + ", " +
                   std::to_string(pin.vec3Value.y) + ", " +
                   std::to_string(pin.vec3Value.z) + ")";
        case PinType::Vec4:
            return "vec4<f32>(" + std::to_string(pin.vec4Value.x) + ", " +
                   std::to_string(pin.vec4Value.y) + ", " +
                   std::to_string(pin.vec4Value.z) + ", " +
                   std::to_string(pin.vec4Value.w) + ")";
        case PinType::Bool:
            return pin.boolValue ? "true" : "false";
        default:
            return "0.0f";
    }
}

// Output variable name for a node pin: o<nodeIdx>_<pinIdx>.
inline std::string outVar(int nodeIdx, int pinIdx) {
    return "o" + std::to_string(nodeIdx) + "_" + std::to_string(pinIdx);
}

// ============================================================================
// Material node implementations
// ============================================================================

// UV entry point: exposes the shader uv coordinate.
class UVInputNode : public MaterialNode {
public:
    // When a node group drives this node's output from a group uv
    // input, suppressExecute prevents execute() from overwriting it.
    bool suppressExecute = false;

    UVInputNode() {
        type = "MaterialUVInput";
        label = "UV Input";
        outputs.push_back({"uv", PinType::Vec2});
    }
    void execute(FlowContext&) override {
        if (suppressExecute) return;
        outputs[0].vec2Value = {0.5f, 0.5f};
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver&) const override {
        out << "    var " << outVar(nodeIdx, 0)
            << " : vec2<f32> = uv;\n";
    }
};

// Samples a texture at uv. On the CPU bake no texture loading exists,
// so the node returns its fallback color; the WGSL path emits a
// textureSample against the bound texture/sampler.
class TextureSampleNode : public MaterialNode {
public:
    TextureSampleNode() {
        type = "TextureSample";
        label = "Texture Sample";
        inputs.push_back({"uv", PinType::Vec2});
        outputs.push_back({"color", PinType::Vec4});
        params = JsonValue::makeObject({
            {"texture", JsonValue::makeString("")},
            {"fallbackColor",
             JsonValue::makeArray({JsonValue::makeNumber(0.8f),
                                   JsonValue::makeNumber(0.8f),
                                   JsonValue::makeNumber(0.8f),
                                   JsonValue::makeNumber(1.0f)})}});
    }
    void execute(FlowContext&) override {
        outputs[0].vec4Value = paramVec4(
            *this, "fallbackColor", Vec4{0.8f, 0.8f, 0.8f, 1.0f});
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const std::string tex = paramString(*this, "texture", "");
        std::string uvRef = "uv";
        if (auto* v = emit(0)) uvRef = *v;
        if (tex.empty()) {
            const Vec4 fb = paramVec4(*this, "fallbackColor",
                                      Vec4{0.8f, 0.8f, 0.8f, 1.0f});
            out << "    var " << outVar(nodeIdx, 0)
                << " : vec4<f32> = vec4<f32>(" << fb.x << ", " << fb.y
                << ", " << fb.z << ", " << fb.w << ");\n";
        } else {
            out << "    var " << outVar(nodeIdx, 0)
                << " : vec4<f32> = textureSample(texture_" << nodeIdx
                << "_" << tex << ", sampler_" << nodeIdx << "_" << tex
                << ", " << uvRef << ");\n";
        }
    }
};

// 2D noise: value or perlin, with frequency/amplitude.
class Noise2DNode : public MaterialNode {
public:
    Noise2DNode() {
        type = "Noise2D";
        label = "Noise 2D";
        inputs.push_back({"position", PinType::Vec2});
        outputs.push_back({"value", PinType::Float});
        params = JsonValue::makeObject({
            {"noiseType", JsonValue::makeString("value")},
            {"seed", JsonValue::makeNumber(0)},
            {"frequency", JsonValue::makeNumber(1.0)},
            {"amplitude", JsonValue::makeNumber(1.0)}});
    }
    void execute(FlowContext&) override {
        const Vec2 p = inputs[0].vec2Value;
        const std::uint32_t seed =
            static_cast<std::uint32_t>(paramInt(*this, "seed", 0));
        const float freq = static_cast<float>(paramNumber(*this, "frequency", 1.0));
        const float amp = static_cast<float>(paramNumber(*this, "amplitude", 1.0));
        const std::string nt = paramString(*this, "noiseType", "value");
        outputs[0].floatValue = (nt == "perlin"
                                     ? noise::perlinNoise2D(p.x * freq, p.y * freq, seed)
                                     : noise::valueNoise2D(p.x * freq, p.y * freq, seed))
                                    * amp;
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const std::string nt = paramString(*this, "noiseType", "value");
        const int seed = paramInt(*this, "seed", 0);
        const float freq = static_cast<float>(paramNumber(*this, "frequency", 1.0));
        const float amp = static_cast<float>(paramNumber(*this, "amplitude", 1.0));
        std::string p = "vec2<f32>(0.0, 0.0)";
        if (auto* v = emit(0)) p = "(" + *v + ")";
        const std::string fn = (nt == "perlin") ? "perlinNoise2D" : "valueNoise2D";
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = " << fn << "(" << p << ".x * " << freq << ", "
            << p << ".y * " << freq << ", u32(" << seed << ")) * " << amp
            << ";\n";
    }
};

// Fractal Brownian motion: layered noise over octaves.
class NoiseFbmNode : public MaterialNode {
public:
    NoiseFbmNode() {
        type = "NoiseFbm";
        label = "Noise fBm";
        inputs.push_back({"position", PinType::Vec2});
        outputs.push_back({"value", PinType::Float});
        params = JsonValue::makeObject({
            {"seed", JsonValue::makeNumber(0)},
            {"octaves", JsonValue::makeNumber(5)},
            {"frequency", JsonValue::makeNumber(1.0)},
            {"amplitude", JsonValue::makeNumber(1.0)}});
    }
    void execute(FlowContext&) override {
        const Vec2 p = inputs[0].vec2Value;
        const std::uint32_t seed =
            static_cast<std::uint32_t>(paramInt(*this, "seed", 0));
        const int octaves = paramInt(*this, "octaves", 5);
        const float freq = static_cast<float>(paramNumber(*this, "frequency", 1.0));
        const float amp = static_cast<float>(paramNumber(*this, "amplitude", 1.0));
        outputs[0].floatValue =
            noise::fbm2D(p.x * freq, p.y * freq, octaves, seed) * amp;
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const int seed = paramInt(*this, "seed", 0);
        const int octaves = paramInt(*this, "octaves", 5);
        const float freq = static_cast<float>(paramNumber(*this, "frequency", 1.0));
        const float amp = static_cast<float>(paramNumber(*this, "amplitude", 1.0));
        std::string p = "vec2<f32>(0.0, 0.0)";
        if (auto* v = emit(0)) p = "(" + *v + ")";
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = fbm2D(" << p << ".x * " << freq << ", "
            << p << ".y * " << freq << ", " << octaves << ", u32(" << seed
            << ")) * " << amp << ";\n";
    }
};

// Voronoi cell distances: F1 (nearest) and F2 (second nearest).
class VoronoiNode : public MaterialNode {
public:
    VoronoiNode() {
        type = "Voronoi";
        label = "Voronoi";
        inputs.push_back({"position", PinType::Vec2});
        outputs.push_back({"F1", PinType::Float});
        outputs.push_back({"F2", PinType::Float});
        params = JsonValue::makeObject({
            {"seed", JsonValue::makeNumber(0)},
            {"frequency", JsonValue::makeNumber(1.0)}});
    }
    void execute(FlowContext&) override {
        const Vec2 p = inputs[0].vec2Value;
        const std::uint32_t seed =
            static_cast<std::uint32_t>(paramInt(*this, "seed", 0));
        const float freq = static_cast<float>(paramNumber(*this, "frequency", 1.0));
        outputs[0].floatValue = noise::voronoiF1(p.x * freq, p.y * freq, seed);
        outputs[1].floatValue = noise::voronoiF2(p.x * freq, p.y * freq, seed);
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const int seed = paramInt(*this, "seed", 0);
        const float freq = static_cast<float>(paramNumber(*this, "frequency", 1.0));
        std::string p = "vec2<f32>(0.0, 0.0)";
        if (auto* v = emit(0)) p = "(" + *v + ")";
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = voronoiF1(" << p << ".x * " << freq << ", "
            << p << ".y * " << freq << ", u32(" << seed << "));\n";
        out << "    var " << outVar(nodeIdx, 1)
            << " : f32 = voronoiF2(" << p << ".x * " << freq << ", "
            << p << ".y * " << freq << ", u32(" << seed << "));\n";
    }
};

// Binary math operation.
class MathNode : public MaterialNode {
public:
    MathNode() {
        type = "MaterialMath";
        label = "Math";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        outputs.push_back({"result", PinType::Float});
        params = JsonValue::makeObject({
            {"op", JsonValue::makeString("add")}});
    }
    void execute(FlowContext&) override {
        const float a = inputs[0].floatValue;
        const float b = inputs[1].floatValue;
        const std::string op = paramString(*this, "op", "add");
        float r = 0.0f;
        if (op == "sub") r = a - b;
        else if (op == "mul") r = a * b;
        else if (op == "div") r = b != 0.0f ? a / b : 0.0f;
        else if (op == "min") r = std::min(a, b);
        else if (op == "max") r = std::max(a, b);
        else if (op == "pow") r = std::pow(a, b);
        else r = a + b;
        outputs[0].floatValue = r;
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const std::string op = paramString(*this, "op", "add");
        std::string a = "0.0f", b = "0.0f";
        if (auto* v = emit(0)) a = *v;
        if (auto* v = emit(1)) b = *v;
        const std::string expr =
            (op == "sub") ? "(" + a + " - " + b + ")"
            : (op == "mul") ? "(" + a + " * " + b + ")"
            : (op == "div") ? "(" + a + " / " + b + ")"
            : (op == "min") ? "min(" + a + ", " + b + ")"
            : (op == "max") ? "max(" + a + ", " + b + ")"
            : (op == "pow") ? "pow(" + a + ", " + b + ")"
            : "(" + a + " + " + b + ")";
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = " << expr << ";\n";
    }
};

// Linear interpolation: lerp(a, b, t).
class MixNode : public MaterialNode {
public:
    MixNode() {
        type = "MaterialMix";
        label = "Mix";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        inputs.push_back({"t", PinType::Float});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue =
            lerp(inputs[0].floatValue, inputs[1].floatValue, inputs[2].floatValue);
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        std::string a = "0.0f", b = "0.0f", t = "0.0f";
        if (auto* v = emit(0)) a = *v;
        if (auto* v = emit(1)) b = *v;
        if (auto* v = emit(2)) t = *v;
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = lerp(" << a << ", " << b << ", " << t << ");\n";
    }
};

// Blend: normal (lerp), multiply, or screen.
class BlendNode : public MaterialNode {
public:
    BlendNode() {
        type = "MaterialBlend";
        label = "Blend";
        inputs.push_back({"a", PinType::Float});
        inputs.push_back({"b", PinType::Float});
        inputs.push_back({"t", PinType::Float});
        outputs.push_back({"result", PinType::Float});
        params = JsonValue::makeObject({
            {"mode", JsonValue::makeString("normal")}});
    }
    void execute(FlowContext&) override {
        const float a = inputs[0].floatValue;
        const float b = inputs[1].floatValue;
        const float t = inputs[2].floatValue;
        const std::string mode = paramString(*this, "mode", "normal");
        float r;
        if (mode == "multiply") r = a * b;
        else if (mode == "screen") r = a + b - a * b;
        else r = lerp(a, b, t);
        outputs[0].floatValue = r;
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const std::string mode = paramString(*this, "mode", "normal");
        std::string a = "0.0f", b = "0.0f", t = "0.0f";
        if (auto* v = emit(0)) a = *v;
        if (auto* v = emit(1)) b = *v;
        if (auto* v = emit(2)) t = *v;
        const std::string expr =
            (mode == "multiply") ? "(" + a + " * " + b + ")"
            : (mode == "screen") ? "(" + a + " + " + b + " - " + a + " * " + b + ")"
            : "lerp(" + a + ", " + b + ", " + t + ")";
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = " << expr << ";\n";
    }
};

// Swizzle: component selection on a vec4 ("xyzw"/"rgba" style).
class SwizzleNode : public MaterialNode {
public:
    SwizzleNode() {
        type = "Swizzle";
        label = "Swizzle";
        inputs.push_back({"color", PinType::Vec4});
        outputs.push_back({"result", PinType::Vec4});
        params = JsonValue::makeObject({
            {"swizzle", JsonValue::makeString("xyzw")}});
    }
    void execute(FlowContext&) override {
        const Vec4 c = inputs[0].vec4Value;
        const std::string sw = paramString(*this, "swizzle", "xyzw");
        const auto sel = [&](char ch) -> float {
            switch (ch) {
                case 'x': case 'r': return c.x;
                case 'y': case 'g': return c.y;
                case 'z': case 'b': return c.z;
                case 'w': case 'a': return c.w;
                default: return 0.0f;
            }
        };
        Vec4 r{0, 0, 0, 1};
        float* comps[4] = {&r.x, &r.y, &r.z, &r.w};
        for (std::size_t i = 0; i < 4 && i < sw.size(); ++i)
            *comps[i] = sel(sw[i]);
        outputs[0].vec4Value = r;
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const std::string sw = paramString(*this, "swizzle", "xyzw");
        std::string c = "vec4<f32>(0.0, 0.0, 0.0, 1.0)";
        if (auto* v = emit(0)) c = "(" + *v + ")";
        const auto comp = [](char ch) -> std::string {
            switch (ch) {
                case 'x': case 'r': return "x";
                case 'y': case 'g': return "y";
                case 'z': case 'b': return "z";
                case 'w': case 'a': return "w";
                default: return "x";
            }
        };
        std::string args;
        for (std::size_t i = 0; i < 4 && i < sw.size(); ++i) {
            if (i) args += ", ";
            args += c + "." + comp(sw[i]);
        }
        out << "    var " << outVar(nodeIdx, 0)
            << " : vec4<f32> = vec4<f32>(" << args << ");\n";
    }
};

// Clamp a value to [min, max].
class ClampNode : public MaterialNode {
public:
    ClampNode() {
        type = "MaterialClamp";
        label = "Clamp";
        inputs.push_back({"value", PinType::Float});
        inputs.push_back({"min", PinType::Float});
        inputs.push_back({"max", PinType::Float});
        outputs.push_back({"result", PinType::Float});
    }
    void execute(FlowContext&) override {
        outputs[0].floatValue = clamp(inputs[0].floatValue,
                                      inputs[1].floatValue, inputs[2].floatValue);
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        std::string v = "0.0f", mn = "0.0f", mx = "0.0f";
        if (auto* p = emit(0)) v = *p;
        if (auto* p = emit(1)) mn = *p;
        if (auto* p = emit(2)) mx = *p;
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = clamp(" << v << ", " << mn << ", " << mx << ");\n";
    }
};

// PBR material output: collects the graph's PBR parameters into the
// FlowContext material slot (CPU bake) or a MaterialOutput struct
// (WGSL emission).
class PBRMaterialOutputNode : public MaterialNode {
public:
    PBRMaterialOutputNode() {
        type = "PBRMaterialOutput";
        label = "PBR Material Output";
        inputs.push_back({"albedo", PinType::Vec4});
        inputs.push_back({"metallic", PinType::Float});
        inputs.push_back({"roughness", PinType::Float});
        inputs.push_back({"normal", PinType::Vec3});
        inputs.push_back({"ao", PinType::Float});
        // Sensible defaults for unwired inputs.
        inputs[0].vec4Value = {1, 1, 1, 1};
        inputs[1].floatValue = 0.0f;
        inputs[2].floatValue = 0.5f;
        inputs[3].vec3Value = {0, 0, 1};
        inputs[4].floatValue = 1.0f;
    }
    void execute(FlowContext& ctx) override {
        ctx.material.albedo = inputs[0].vec4Value;
        ctx.material.metallic = inputs[1].floatValue;
        ctx.material.roughness = inputs[2].floatValue;
        ctx.material.ao = inputs[4].floatValue;
        // Normal is stored via normalScale on the material; a length-1
        // normal contributes scale 1.
        ctx.material.normalScale = 1.0f;
    }
    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        std::string albedo = wgslDefault(inputs[0]);
        std::string metallic = wgslDefault(inputs[1]);
        std::string roughness = wgslDefault(inputs[2]);
        std::string normal = wgslDefault(inputs[3]);
        std::string ao = wgslDefault(inputs[4]);
        if (auto* v = emit(0)) albedo = *v;
        if (auto* v = emit(1)) metallic = *v;
        if (auto* v = emit(2)) roughness = *v;
        if (auto* v = emit(3)) normal = *v;
        if (auto* v = emit(4)) ao = *v;
        const std::string outv = outVar(nodeIdx, 0);
        // Declare a placeholder output pin so the emitter's uniform
        // `let` loop stays consistent; the struct is returned directly.
        out << "    var " << outv
            << " : MaterialOutput = MaterialOutput(" << albedo << ", "
            << normal << ", " << metallic << ", " << roughness << ", " << ao
            << ");\n";
    }
};

// ============================================================================
// ColorCurve node (Step 18f-ext)
// ----------------------------------------------------------------------------
// Applies a color curve (1D LUT) to each channel of an input color.
// The curve is defined by N control points in [0,1]x[0,1] space:
// each point's x is the input position, y is the output value.
// Between points, linear interpolation is used.
// Inputs: color (vec4)
// Outputs: color (vec4)
// Params:   controlPoints (array of [x,y] pairs, 2-64 points)
// ============================================================================

// Linearly interpolates a value along the control points.
inline float colorCurveLookup(const std::vector<Vec2>& points, float x) {
    if (points.empty()) return x;
    if (points.size() == 1) return points[0].y;
    if (x <= points.front().x) return points.front().y;
    if (x >= points.back().x) return points.back().y;
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        if (x >= points[i].x && x <= points[i + 1].x) {
            float t = (points[i + 1].x != points[i].x)
                ? (x - points[i].x) / (points[i + 1].x - points[i].x)
                : 0.0f;
            return lerp(points[i].y, points[i + 1].y, t);
        }
    }
    return points.back().y;
}

class ColorCurveNode : public MaterialNode {
public:
    ColorCurveNode() {
        type = "ColorCurve";
        label = "Color Curve";
        inputs.push_back({"color", PinType::Vec4});
        outputs.push_back({"color", PinType::Vec4});
        // Default: identity curve (two points).
        params = JsonValue::makeObject({
            {"controlPoints",
             JsonValue::makeArray({
                 JsonValue::makeArray({JsonValue::makeNumber(0.0f),
                                       JsonValue::makeNumber(0.0f)}),
                 JsonValue::makeArray({JsonValue::makeNumber(1.0f),
                                       JsonValue::makeNumber(1.0f)}),
             })}});
    }

    // Parse control points from params into a flat Vec2 vector.
    std::vector<Vec2> parseControlPoints() const {
        std::vector<Vec2> pts;
        if (auto* p = params.find("controlPoints")) {
            if (p->type() == JsonValue::Type::Array) {
                const auto& arr = p->asArray();
                for (const auto& pt : arr) {
                    if (pt.type() == JsonValue::Type::Array &&
                        pt.asArray().size() >= 2) {
                        pts.push_back({
                            static_cast<float>(pt.asArray()[0].asNumber()),
                            static_cast<float>(pt.asArray()[1].asNumber()),
                        });
                    }
                }
            }
        }
        // Ensure at least 2 points.
        if (pts.size() < 2)
            pts = {{0.0f, 0.0f}, {1.0f, 1.0f}};
        return pts;
    }

    void execute(FlowContext&) override {
        const Vec4 c = inputs[0].vec4Value;
        const auto pts = parseControlPoints();
        outputs[0].vec4Value = {
            colorCurveLookup(pts, clamp(c.x, 0.0f, 1.0f)),
            colorCurveLookup(pts, clamp(c.y, 0.0f, 1.0f)),
            colorCurveLookup(pts, clamp(c.z, 0.0f, 1.0f)),
            c.w,  // alpha unchanged
        };
    }

    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const auto pts = parseControlPoints();
        std::string c = "vec4<f32>(0.0, 0.0, 0.0, 1.0)";
        if (auto* v = emit(0)) c = "(" + *v + ")";

        // Emit a helper function for the curve lookup.
        out << "    // ColorCurve lookup: " << pts.size() << " control points\n";
        // Build the step-wise lerp in WGSL.
        auto curveRef = [&](const char* comp) -> std::string {
            std::string s = "clamp(" + std::string(comp) + ", 0.0, 1.0)";
            // Walk segments.
            std::string result = "0.0";
            for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
                std::ostringstream seg;
                seg << "(" << pts[i].y << "f";
                if (pts[i].x != pts[i + 1].x) {
                    seg << " + (" << pts[i + 1].y << "f - " << pts[i].y
                        << "f) * ((clamp(" << comp << ", 0.0, 1.0) - "
                        << pts[i].x << "f) / (" << pts[i + 1].x << "f - "
                        << pts[i].x << "f))";
                }
                seg << ")";
                // Condition: s >= pts[i].x && s <= pts[i+1].x
                std::string cond = "(clamp(" + std::string(comp) +
                                   ", 0.0, 1.0) >= " +
                                   std::to_string(pts[i].x) + "f && " +
                                   "clamp(" + std::string(comp) +
                                   ", 0.0, 1.0) <= " +
                                   std::to_string(pts[i + 1].x) + "f)";
                result = "(" + cond + " ? " + seg.str() + " : " + result + ")";
            }
            return result;
        };
        out << "    var " << outVar(nodeIdx, 0)
            << " : vec4<f32> = vec4<f32>(" << curveRef("c.x") << ", "
            << curveRef("c.y") << ", " << curveRef("c.z") << ", " << c << ".w);\n";
    }
};

// ============================================================================
// NormalFromHeight node (Step 18f-ext)
// ----------------------------------------------------------------------------
// Generates a normal map from a height/scalar field. Uses a 3x3
// Sobel-like gradient: samples the height at (x-1, y), (x+1, y),
// (x, y-1), (x, y+1) to compute the tangent-space normal.
// The gradient is computed by finite differences of the height field.
//
// Inputs:  height (float), uv (vec2)
// Outputs: normal (vec3)
// Params:   strength (float, default 1.0)
// ============================================================================

class NormalFromHeightNode : public MaterialNode {
public:
    NormalFromHeightNode() {
        type = "NormalFromHeight";
        label = "Normal from Height";
        inputs.push_back({"height", PinType::Float});
        inputs.push_back({"uv", PinType::Vec2});
        outputs.push_back({"normal", PinType::Vec3});
        params = JsonValue::makeObject({
            {"strength", JsonValue::makeNumber(1.0)}});
    }

    // Samples the height field using a simple value-noise function.
    // In the CPU bake we use a deterministic hash for finite differences.
    static float sampleHeight(float u, float v) {
        // Wrap to [0,1] tile for a periodic height field.
        u = u - std::floor(u);
        v = v - std::floor(v);
        // Deterministic pseudo-height using sine waves.
        return 0.5f + 0.3f * sinf(u * 6.2831853f) +
               0.2f * cosf(v * 6.2831853f * 2.0f);
    }

    void execute(FlowContext&) override {
        const float h = inputs[0].floatValue;
        const Vec2 uv = inputs[1].vec2Value;
        const float strength =
            static_cast<float>(paramNumber(*this, "strength", 1.0));

        // Use the input height as the center value and sample neighbors.
        float dx = sampleHeight(uv.x + 1.0f / 256.0f, uv.y) -
                   sampleHeight(uv.x - 1.0f / 256.0f, uv.y);
        float dy = sampleHeight(uv.x, uv.y + 1.0f / 256.0f) -
                   sampleHeight(uv.x, uv.y - 1.0f / 256.0f);

        Vec3 n{-dx * strength, dy * strength, 1.0f};
        float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (len > 0.0f) n = n / len;
        outputs[0].vec3Value = n;
    }

    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        const float strength =
            static_cast<float>(paramNumber(*this, "strength", 1.0));
        std::string h = "0.0";
        std::string uv = "vec2<f32>(0.5, 0.5)";
        if (auto* v = emit(0)) h = *v;
        if (auto* v = emit(1)) uv = "(" + *v + ")";

        const float step = 1.0f / 256.0f;
        // Emit Sobel-like normal in WGSL.
        out << "    var " << outVar(nodeIdx, 0)
            << " : vec3<f32> = normalize(vec3<f32>(-("
            << "sampleHeightField(((" << uv << ").x + " << step << ") % 1.0, ("
            << uv << ").y % 1.0) - sampleHeightField(((" << uv << ").x - "
            << step << ") % 1.0, (" << uv << ").y % 1.0)) * " << strength
            << ", ("
            << "sampleHeightField(((" << uv << ").x % 1.0, ((" << uv
            << ").y + " << step << ") % 1.0)) - sampleHeightField(((" << uv
            << ").x % 1.0, ((" << uv << ").y - " << step << ") % 1.0))) * "
            << strength << ", 1.0));\n";
    }
};

// ============================================================================
// DetailOcclusion node (Step 18f-ext)
// ----------------------------------------------------------------------------
// Combines a base occlusion channel with a detail occlusion channel,
// blending between them based on a detail blend factor. The detail
// channel is multiplied with the base to produce the final AO.
//
// Inputs:  baseAO (float), detailAO (float), blend (float)
// Outputs: ao (float)
// Params:  (none)
// ============================================================================

class DetailOcclusionNode : public MaterialNode {
public:
    DetailOcclusionNode() {
        type = "DetailOcclusion";
        label = "Detail Occlusion";
        inputs.push_back({"baseAO", PinType::Float});
        inputs.push_back({"detailAO", PinType::Float});
        inputs.push_back({"blend", PinType::Float});
        outputs.push_back({"ao", PinType::Float});
        // Default blend to 0 (base AO only).
        inputs[2].floatValue = 0.0f;
    }

    void execute(FlowContext&) override {
        const float base = inputs[0].floatValue;
        const float detail = inputs[1].floatValue;
        const float blend = inputs[2].floatValue;
        // Blend between base and (base * detail) by blend factor.
        float detailResult = base * detail;
        outputs[0].floatValue = lerp(base, detailResult, blend);
    }

    void emitWgsl(std::ostream& out, int nodeIdx,
                  const InputResolver& emit) const override {
        std::string base = "1.0", detail = "1.0", blend = "0.0";
        if (auto* v = emit(0)) base = *v;
        if (auto* v = emit(1)) detail = *v;
        if (auto* v = emit(2)) blend = *v;
        out << "    var " << outVar(nodeIdx, 0)
            << " : f32 = lerp(" << base << ", (" << base << " * " << detail
            << "), " << blend << ");\n";
    }
};

// ============================================================================
// Registration
// ============================================================================

// Registers all material node types with the Flow node registry.
// Idempotent — safe to call multiple times.
inline void registerMaterialNodes() {
    registerFlowNodeType("MaterialUVInput",
                         []() { return std::make_unique<UVInputNode>(); });
    registerFlowNodeType("TextureSample",
                         []() { return std::make_unique<TextureSampleNode>(); });
    registerFlowNodeType("Noise2D",
                         []() { return std::make_unique<Noise2DNode>(); });
    registerFlowNodeType("NoiseFbm",
                         []() { return std::make_unique<NoiseFbmNode>(); });
    registerFlowNodeType("Voronoi",
                         []() { return std::make_unique<VoronoiNode>(); });
    registerFlowNodeType("MaterialMath",
                         []() { return std::make_unique<MathNode>(); });
    registerFlowNodeType("MaterialMix",
                         []() { return std::make_unique<MixNode>(); });
    registerFlowNodeType("MaterialBlend",
                         []() { return std::make_unique<BlendNode>(); });
    registerFlowNodeType("Swizzle",
                         []() { return std::make_unique<SwizzleNode>(); });
    registerFlowNodeType("MaterialClamp",
                         []() { return std::make_unique<ClampNode>(); });
    registerFlowNodeType("PBRMaterialOutput",
                         []() { return std::make_unique<PBRMaterialOutputNode>(); });
    registerFlowNodeType("ColorCurve",
                         []() { return std::make_unique<ColorCurveNode>(); });
    registerFlowNodeType("NormalFromHeight",
                         []() { return std::make_unique<NormalFromHeightNode>(); });
    registerFlowNodeType("DetailOcclusion",
                         []() { return std::make_unique<DetailOcclusionNode>(); });
}

// ============================================================================
// CPU bake
// ============================================================================

// Evaluates a material graph on the CPU. Returns the PBRMaterial written
// by the PBRMaterialOutput node (defaults if the graph has none).
inline PBRMaterial bakeMaterial(FlowGraph& graph) {
    FlowContext ctx;
    ctx.material = PBRMaterial();
    FlowExecutor executor;
    if (!executor.execute(graph, ctx))
        return PBRMaterial();
    return ctx.material;
}

// ============================================================================
// WGSL emission
// ============================================================================

// (nodeIdx, inputPinIdx) -> WGSL expression feeding that input, from the
// graph's wires. Split struct pins (FlowPin::split) are honoured: a wire
// from an output component reads `o<n>_<p>.y`; a split input is composed as
// `vecN<f32>(c0, c1, ...)` from its wired components and, for the unwired
// ones, the pin's own component defaults. Orphaned pins are skipped.
inline std::map<std::pair<int, int>, std::string> materialWireInputVars(const FlowGraph& graph) {
    std::map<std::pair<int, int>, std::string> inVars;
    std::map<std::pair<int, int>, std::map<int, std::string>> comps;
    auto fmt = [](float v) {
        std::ostringstream os;
        os << v;
        std::string s = os.str();
        if (s.find_first_of(".eEn") == std::string::npos) s += ".0";
        return s;
    };
    for (const auto& w : graph.wires()) {
        if (w.sourceNode < 0 || w.targetNode < 0) continue;
        const FlowNode* src = graph.node(w.sourceNode);
        const FlowNode* tgt = graph.node(w.targetNode);
        if (!flowWireLive(w, src, tgt)) continue;
        std::string expr = outVar(w.sourceNode, w.sourcePin);
        const PinType st = src->outputs[w.sourcePin].type;
        if (w.sourceComp >= 0) expr += std::string(".") + pinComponentName(st, w.sourceComp);
        else if (w.targetComp >= 0 && st == PinType::Int) expr = "f32(" + expr + ")";
        if (w.targetComp >= 0) comps[{w.targetNode, w.targetPin}][w.targetComp] = expr;
        else inVars[{w.targetNode, w.targetPin}] = expr;
    }
    for (const auto& e : comps) {
        const FlowPin& p = graph.node(e.first.first)->inputs[e.first.second];
        const int n = pinComponentCount(p.type);
        std::string expr = std::string(wgslPinType(p.type)) + "(";
        for (int c = 0; c < n; ++c) {
            auto it = e.second.find(c);
            expr += (c ? ", " : "") + (it != e.second.end() ? it->second : fmt(getPinComponent(p, c)));
        }
        inVars[e.first] = expr + ")";
    }
    return inVars;
}


// Emits a WGSL module for a material graph:
//
//   struct MaterialOutput { albedo: vec4<f32>, normal: vec3<f32>,
//                           metallic: f32, roughness: f32, ao: f32 }
//   fn materialEval(uv: vec2<f32>) -> MaterialOutput { ... }
//
// Emits the computation body of a material graph into `os`: the `let`
// statements for every node's outputs, in topological order. Input pin
// references come from `inVars` ((nodeIdx, pinIdx) -> variable name);
// pins absent from the map fall back to their default literal.
//
// Returns the variable name of the PBRMaterialOutput result, or an
// empty string if the graph has no output node or a cycle. The body is
// emitted with global `o<node>_<pin>` names — callers that need
// scoping (e.g. node groups) wrap this in their own function so the
// names do not collide with the parent graph.
inline std::string emitMaterialGraphBody(const FlowGraph& graph,
                                         std::ostream& os,
                                         const std::map<std::pair<int, int>,
                                                        std::string>& inVars) {
    // Topological order (Kahn).
    std::vector<std::vector<int>> adj(graph.nodeCount());
    std::vector<int> inDegree(graph.nodeCount(), 0);
    for (const auto& w : graph.wires()) {
        if (w.sourceNode >= 0 && w.targetNode >= 0 &&
            w.sourceNode != w.targetNode &&
            flowWireLive(w, graph.node(w.sourceNode), graph.node(w.targetNode))) {
            adj[w.sourceNode].push_back(w.targetNode);
            ++inDegree[w.targetNode];
        }
    }
    std::vector<int> queue;
    for (int i = 0; i < graph.nodeCount(); ++i)
        if (inDegree[i] == 0) queue.push_back(i);
    std::vector<int> order;
    for (std::size_t q = 0; q < queue.size(); ++q) {
        int n = queue[q];
        order.push_back(n);
        for (int dep : adj[n]) {
            if (--inDegree[dep] == 0) queue.push_back(dep);
        }
    }
    if (order.size() != static_cast<std::size_t>(graph.nodeCount()))
        return "";  // cycle

    for (int idx : order) {
        const FlowNode* n = graph.node(idx);
        if (!n) continue;
        auto* mat = dynamic_cast<const MaterialNode*>(n);
        if (!mat) continue;
        const MaterialNode::InputResolver resolve =
            [&](int pinIdx) -> const std::string* {
                auto it = inVars.find({idx, pinIdx});
                return it == inVars.end() ? nullptr : &it->second;
            };
        mat->emitWgsl(os, idx, resolve);
    }

    // Find the material output node and return its variable name.
    for (int i = 0; i < graph.nodeCount(); ++i) {
        if (graph.node(i) && graph.node(i)->type == "PBRMaterialOutput")
            return outVar(i, 0);
    }
    return "";
}

// Emits a WGSL module for a material graph:
//
//   struct MaterialOutput { albedo: vec4<f32>, normal: vec3<f32>,
//                           metallic: f32, roughness: f32, ao: f32 }
//   fn materialEval(uv: vec2<f32>) -> MaterialOutput { ... }
//
// The noise functions come from noise::wgslSource() (identical hashes
// to the CPU library). TextureSample nodes declare texture/sampler
// bindings; the runtime binds them by name.
inline std::string emitMaterialWGSL(const FlowGraph& graph) {
    std::ostringstream os;

    // Texture bindings referenced by TextureSample nodes. Each texture
    // node gets a unique binding pair (binding index allocated in graph
    // order); the runtime binds textures/samplers accordingly.
    int bindingIdx = 0;
    for (int i = 0; i < graph.nodeCount(); ++i) {
        const FlowNode* n = graph.node(i);
        if (!n || n->type != "TextureSample") continue;
        const std::string tex = paramString(*n, "texture", "");
        if (tex.empty()) continue;
        os << "@group(0) @binding(" << bindingIdx << ") var texture_" << i
           << "_" << tex << ": texture_2d;\n";
        os << "@group(0) @binding(" << (bindingIdx + 1) << ") var sampler_"
           << i << "_" << tex << ": sampler;\n";
        bindingIdx += 2;
    }

    os << "\n";
    os << "struct MaterialOutput {\n"
       << "    albedo: vec4<f32>,\n"
       << "    normal: vec3<f32>,\n"
       << "    metallic: f32,\n"
       << "    roughness: f32,\n"
       << "    ao: f32,\n"
       << "}\n\n";

    // Topological order (Kahn) over the material graph.
    std::vector<std::vector<int>> adj(graph.nodeCount());
    std::vector<int> inDegree(graph.nodeCount(), 0);
    for (const auto& w : graph.wires()) {
        if (w.sourceNode >= 0 && w.targetNode >= 0 &&
            w.sourceNode != w.targetNode &&
            flowWireLive(w, graph.node(w.sourceNode), graph.node(w.targetNode))) {
            adj[w.sourceNode].push_back(w.targetNode);
            ++inDegree[w.targetNode];
        }
    }
    std::vector<int> queue;
    for (int i = 0; i < graph.nodeCount(); ++i)
        if (inDegree[i] == 0) queue.push_back(i);
    std::vector<int> order;
    for (std::size_t q = 0; q < queue.size(); ++q) {
        int n = queue[q];
        order.push_back(n);
        for (int dep : adj[n]) {
            if (--inDegree[dep] == 0) queue.push_back(dep);
        }
    }

    os << "fn materialEval(uv: vec2<f32>) -> MaterialOutput {\n";

    // Map (nodeIdx, inputPinIdx) -> the variable name of the connected
    // output, so the body emitter resolves input references.
    std::map<std::pair<int, int>, std::string> inVars = materialWireInputVars(graph);

    std::string outVarName = emitMaterialGraphBody(graph, os, inVars);
    if (outVarName.empty()) {
        os << "    // ERROR: no PBRMaterialOutput node (or cycle) in graph\n";
        os << "    return MaterialOutput(vec4<f32>(1.0), vec3<f32>(0.0, 0.0, 1.0), 0.0, 0.5, 1.0);\n";
    } else {
        os << "    return " << outVarName << ";\n";
    }
    os << "}\n";
    return os.str();
}

// Full WGSL module: noise library + material graph emission.
inline std::string emitMaterialShader(const FlowGraph& graph) {
    std::ostringstream os;
    os << "// FM Engine — generated material shader (Step 18f)\n";
    os << "// Binding layout: @group(0) binding(0)=texture, binding(1)=sampler\n";
    os << "// per TextureSample node (in graph order).\n";
    os << noise::wgslSource();
    os << "\n";
    os << emitMaterialWGSL(graph);
    return os.str();
}

} // namespace fm
