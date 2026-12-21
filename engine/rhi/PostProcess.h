// ============================================================================
// FM Engine — Post-Processing Types (Step 18c)
// ----------------------------------------------------------------------------
// Shared types for the post-processing pass chain. The engine-side
// PostProcessor (rendering/PostProcessing.h) composes an ordered chain of
// fullscreen passes; each pass applies one effect to the previous result.
// Backends receive the effect + parameters through
// RHIPipeline::setPostProcessParams() and render the corresponding
// fullscreen-quad shader.
//
// The Null backend simulates each effect on the CPU (mirroring the
// G-buffer fill simulation) so the full chain is exercisable and
// verifiable headless.
//
// Effect chain order is engine-side: the caller decides the order in
// PostProcessParams::chain. A typical order is:
//   ToneMapping → Gamma → ColorGrading → Bloom → MotionBlur → DOF →
//   ChromaticAberration → Vignette → Dithering → TemporalAA
// ============================================================================
#pragma once

#include <vector>

namespace fm {

// One post-process effect. Each fullscreen pass applies exactly one
// effect to the input texture and writes the result to the output
// target. PostEffect::None is a passthrough (copy input → output),
// used for empty chains and history-buffer copies.
enum class PostEffect {
    None = 0,
    ToneMapping,        // HDR → LDR (Reinhard or ACES)
    Gamma,              // gamma correction
    ColorGrading,       // 3x3 color matrix
    Bloom,              // bright-pass + blur
    SSAO,               // ambient occlusion from depth
    MotionBlur,         // directional blur
    DepthOfField,       // focus-based blur
    ChromaticAberration,// radial R/B channel offset
    Vignette,           // radial darkening
    Dithering,          // ordered Bayer dither
    TemporalAA,         // blend with previous frame (history)
    Scanlines,          // CRT-style horizontal scanlines
    EdgeDetection,      // Sobel/Laplacian edge map
};

// Parameters for a post-processing chain. `chain` holds the ordered
// list of enabled effects; every other field holds the per-effect
// parameters used by the backend shader (and the Null CPU simulation).
struct PostProcessParams {
    // Ordered chain of effects. Empty chain = single passthrough.
    std::vector<PostEffect> chain;

    // ---- ToneMapping ----
    float exposure = 1.0f;       // pre-exposure multiplier
    int   toneMappingMode = 0;   // 0 = Reinhard, 1 = ACES

    // ---- Gamma ----
    float gamma = 2.2f;

    // ---- ColorGrading ----
    // Row-major 3x3 matrix applied to RGB: out = M * in.
    float gradingMatrix[9] = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f,
    };

    // ---- Bloom ----
    float bloomThreshold = 0.8f;
    float bloomIntensity = 0.5f;
    float bloomRadius = 2.0f;    // blur radius in pixels

    // ---- SSAO ----
    float ssaoRadius = 0.5f;     // sampling radius (normalized)
    float ssaoIntensity = 1.0f;

    // ---- MotionBlur ----
    float motionBlurStrength = 0.5f;

    // ---- DepthOfField ----
    float dofFocus = 0.5f;       // focus depth value in [0, 1]
    float dofNear = 0.0f;        // coc near bound
    float dofFar = 1.0f;         // coc far bound

    // ---- ChromaticAberration ----
    float chromaticAberration = 0.0f;

    // ---- Vignette ----
    float vignetteIntensity = 0.0f;

    // ---- Dithering ----
    float ditherStrength = 0.0f;

    // ---- TemporalAA ----
    float taaBlend = 0.9f;       // blend factor toward history
};

} // namespace fm
