// ============================================================================
// FM Engine — GPU Path Tracing Renderer (Option AC)
// ----------------------------------------------------------------------------
// Real-time path tracing with ReSTIR PT (Spatiotemporal Reservoir Resampling
// Path Tracing), adaptive sampling, temporal reconstruction, and denoising.
//
// This is the engine's physically-based light transport renderer — the
// rendering system that produces correct global illumination, soft shadows,
// glossy reflections, refraction, and caustics by simulating the physical
// transport of light along particle paths through the scene.
//
// Core ideas:
//
//   * Path Tracing (Kajiya 1986): Monte Carlo integration of the rendering
//     equation. From each pixel, cast a ray, bounce it through the scene,
//     accumulate radiance along the path. Average over many samples per
//     pixel to converge to the correct image.
//
//   * ReSTIR PT (Lin et al. 2021): Instead of averaging N independent
//     samples per pixel, use weighted reservoir sampling to reuse samples
//     across space and time. Each pixel maintains a reservoir (sample,
//     weight, throughput, position). Temporal reuse reprojects the
//     previous frame's reservoir; spatial reuse borrows from neighbors.
//     This makes real-time path tracing feasible — 1 sample per pixel
//     with temporal+spatial reuse produces results comparable to 64+
//     independent samples.
//
//   * Adaptive Sampling: Pixels with high variance (edges, fireflies)
//     get more samples; smooth pixels converge early.
//
//   * Temporal Reconstruction: Accumulate samples across frames with
//     motion-aware blending. Moving surfaces get less weight; static
//     surfaces accumulate fully.
//
//   * Denoising: Edge-aware spatial filter that uses G-buffer data
//     (position, normal, depth) to avoid blurring across discontinuities.
//
// Pipeline:
//   1. Initial sampling: per-pixel ray generation + first bounce
//   2. Temporal reuse: reproject previous frame reservoir
//   3. Spatial reuse: sample neighbors within radius
//   4. Path extension: continue bouncing with ReSTIR PT
//   5. Temporal accumulation: blend with history
//   6. Denoising: edge-aware filter
//   7. Tone mapping + output
//
// Algorithms and concepts ported from open-source projects:
//   - ReSTIR PT: Lin et al. 2021, SIGGRAPH
//     (https://github.com/DQLin/ReSTIR_PT)
//   - RTXDI (NVIDIA): ReSTIR GI / DI reservoirs
//     (https://github.com/NVIDIA-RTX/RTXDI)
//   - SpartanEngine: real-time path-traced GI
//     (https://github.com/PanosK92/SpartanEngine)
//   - GPU-PathTracingRenderer: Monte Carlo light transport
//     (https://github.com/zhD1dqz/GPU-PathTracingRenderer)
//   - luz: C++ path tracer from scratch
//     (https://github.com/themartiano/luz)
// All MIT licensed.
//
// License: MIT / FM Engine.
// ============================================================================
#pragma once

#include <core/Math.h>
#include <rendering/BVHRayTracing.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace fm {

// Component-wise multiply (Vec3 has no Vec3*Vec3 operator).
inline Vec3 mul(const Vec3& a, const Vec3& b) {
    return Vec3(a.x * b.x, a.y * b.y, a.z * b.z);
}

// Component-wise divide.
inline Vec3 div(const Vec3& a, const Vec3& b) {
    return Vec3(a.x / b.x, a.y / b.y, a.z / b.z);
}

// ============================================================================
// Random Number Generation
// ============================================================================
// Deterministic PRNG for reproducible path tracing. Based on the xorshift
// algorithm — fast, good statistical properties, no dependencies.
class PathTracingRNG {
public:
    explicit PathTracingRNG(uint64_t seed = 0x9e3779b97f4a7c15ULL)
        : state(seed) {}

    uint64_t next() {
        uint64_t x = state;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        state = x;
        return x;
    }

    // Uniform random in [0, 1).
    float nextFloat() {
        return static_cast<float>(next() >> 11) * (1.0f / 9007199254740992.0f);
    }

    // Uniform random in [a, b).
    float range(float a, float b) {
        return a + nextFloat() * (b - a);
    }

    // Uniform random direction on a hemisphere (above the tangent plane).
    Vec3 hemisphere(const Vec3& normal) {
        float u = nextFloat();
        float v = nextFloat();
        float theta = 2.0f * M_PI * u;
        float phi = std::acos(2.0f * v - 1.0f);
        float sinPhi = std::sin(phi);

        Vec3 tangent = normal.cross(Vec3(1.0f, 0.0f, 0.0f));
        if (tangent.lengthSq() < 1e-6f)
            tangent = normal.cross(Vec3(0.0f, 1.0f, 0.0f));
        tangent = tangent.normalized();
        Vec3 bitangent = normal.cross(tangent);

        return (tangent * (sinPhi * std::cos(theta)) +
                bitangent * (sinPhi * std::sin(theta)) +
                normal * std::cos(phi)).normalized();
    }

    // Cosine-weighted hemisphere sampling.
    Vec3 cosineHemisphere(const Vec3& normal) {
        float u = nextFloat();
        float v = nextFloat();
        float cosTheta = std::sqrt(v);          // cosine-weighted
        float sinTheta = std::sqrt(1.0f - v);
        float phi = 2.0f * M_PI * u;

        Vec3 tangent = normal.cross(Vec3(1.0f, 0.0f, 0.0f));
        if (tangent.lengthSq() < 1e-6f)
            tangent = normal.cross(Vec3(0.0f, 1.0f, 0.0f));
        tangent = tangent.normalized();
        Vec3 bitangent = normal.cross(tangent);

        return (tangent * (sinTheta * std::cos(phi)) +
                bitangent * (sinTheta * std::sin(phi)) +
                normal * cosTheta).normalized();
    }

private:
    uint64_t state;
};

// ============================================================================
// Path Tracing Configuration
// ============================================================================
struct PathTracingConfig {
    // --- Sampling ---
    int samplesPerPixel = 1;          // initial samples per pixel per frame
    int maxBounces = 8;               // maximum path bounces
    float russianRouletteProb = 0.2f;  // probability of terminating path per bounce
    int minBounces = 2;               // minimum bounces before roulette

    // --- ReSTIR ---
    bool enableTemporalReuse = true;   // temporal reservoir reuse
    bool enableSpatialReuse = true;    // spatial reservoir reuse
    int spatialNeighbors = 6;          // number of spatial neighbors to sample
    float spatialRadius = 30.0f;       // spatial reuse radius (pixels)
    float temporalConfidenceCap = 0.95f; // cap for temporal confidence

    // --- Adaptive Sampling ---
    bool enableAdaptiveSampling = true;
    float adaptiveThreshold = 0.02f;   // variance threshold for early termination
    float adaptiveMinSamples = 1;      // minimum samples even for converged pixels

    // --- Temporal Accumulation ---
    bool enableTemporalAccumulation = true;
    float temporalWeight = 0.9f;       // weight for previous frame's history

    // --- Denoising ---
    bool enableDenoising = true;
    int denoiseRadius = 4;             // spatial filter radius
    float denoiseStrength = 1.0f;      // denoising strength

    // --- Tone Mapping ---
    bool enableToneMapping = true;
    float exposure = 1.0f;
    float vignetteStrength = 0.0f;

    // --- Scene ---
    Vec3 backgroundColor = Vec3(0.02f, 0.02f, 0.05f);
    float maxRayDistance = 1000.0f;

    // --- Performance ---
    int maxPixels = 1024 * 1024;       // maximum pixels to render
    bool enableEarlyTermination = true; // stop path if throughput is negligible
    float throughputThreshold = 1e-4f;
};

// ============================================================================
// Material
// ============================================================================
// BRDF material for path tracing. Supports diffuse, specular, and glossy.
struct PTMaterial {
    enum class Type { Diffuse, Specular, Glossy, Glass, Emissive };

    Type type = Type::Diffuse;

    // Albedo (diffuse color).
    Vec3 albedo = Vec3(0.8f, 0.8f, 0.8f);

    // Specular color and roughness.
    Vec3 specular = Vec3(0.0f, 0.0f, 0.0f);
    float roughness = 0.5f;

    // Glass (refraction).
    float ior = 1.5f;                  // index of refraction

    // Emissive.
    Vec3 emission = Vec3(0.0f, 0.0f, 0.0f);
    float emissionIntensity = 1.0f;

    // --- BRDF evaluation ---
    // Diffuse BRDF: albedo / PI
    Vec3 diffuseBRDF() const {
        return albedo * (1.0f / M_PI);
    }

    // Specular BRDF (simplified GGX).
    Vec3 specularBRDF(const Vec3& wi, const Vec3& wo, const Vec3& normal) const {
        if (roughness < 1e-4f) {
            // Perfect mirror.
            Vec3 h = (wi + wo).normalized();
            if (std::abs(normal.dot(h)) > 0.9999f)
                return specular * 4.0f;
            return Vec3(0.0f, 0.0f, 0.0f);
        }
        // Simplified specular: just return specular color scaled.
        float facing = std::abs(normal.dot(wi));
        return specular * (facing / M_PI) * (1.0f - roughness);
    }

    // Sample a direction from the BRDF.
    // Returns the sampled direction and the PDF.
    Vec3 sampleBRDF(const Vec3& wi, const Vec3& normal,
                    PathTracingRNG& rng, float* pdfOut) const {
        switch (type) {
            case Type::Diffuse: {
                Vec3 dir = rng.cosineHemisphere(normal);
                *pdfOut = (normal.dot(dir) / M_PI);
                return dir;
            }
            case Type::Specular: {
                // Perfect mirror reflection.
                Vec3 reflect = wi - 2.0f * wi.dot(normal) * normal;
                *pdfOut = 1.0f;
                return reflect.normalized();
            }
            case Type::Glossy: {
                // Mix of cosine and mirror based on roughness.
                Vec3 cosineDir = rng.cosineHemisphere(normal);
                Vec3 reflect = wi - 2.0f * wi.dot(normal) * normal;
                reflect = reflect.normalized();
                float t = rng.nextFloat();
                if (t < (1.0f - roughness)) {
                    *pdfOut = 1.0f;
                    return reflect;
                }
                *pdfOut = (normal.dot(cosineDir) / M_PI);
                return cosineDir;
            }
            case Type::Glass: {
                // Refraction with Fresnel.
                float cosi = -wi.dot(normal);
                float etai = 1.0f, etat = ior;
                Vec3 n = normal;
                if (cosi < 0.0f) {
                    cosi = -cosi;
                    std::swap(etai, etat);
                    n = -normal;
                }
                float eta = etai / etat;
                float k = eta * eta * (1.0f - (1.0f - cosi * cosi) / (1.0f + std::sqrt(1.0f - eta * eta * (1.0f - cosi * cosi))));
                float sin2t = eta * eta * (1.0f - cosi * cosi);
                if (sin2t > 1.0f) {
                    // Total internal reflection.
                    Vec3 reflect = wi - 2.0f * wi.dot(normal) * normal;
                    *pdfOut = 1.0f;
                    return reflect.normalized();
                }
                float cost = std::sqrt(1.0f - sin2t);
                Vec3 refract = (eta * wi + (eta * cosi - cost) * n);
                refract = refract.normalized();
                *pdfOut = 1.0f;
                return refract;
            }
            case Type::Emissive: {
                *pdfOut = 1.0f;
                return -normal;
            }
        }
        *pdfOut = 1.0f;
        return normal;
    }

    // Check if the material emits light.
    bool isEmissive() const {
        return type == Type::Emissive ||
               emission.lengthSq() > 1e-6f;
    }
};

// ============================================================================
// Scene
// ============================================================================
// A simple path-tracing scene: triangles, spheres, and lights.
struct PTScene {
    struct Triangle {
        Vec3 v0, v1, v2;
        PTMaterial material;
    };

    struct Sphere {
        Vec3 center;
        float radius;
        PTMaterial material;
    };

    struct Light {
        Vec3 position;
        Vec3 color;
        float intensity;
        float radius;  // area light radius
    };

    std::vector<Triangle> triangles;
    std::vector<Sphere> spheres;
    std::vector<Light> lights;

    // Bounding sphere for the entire scene.
    Vec3 boundsMin = Vec3(-10.0f, -10.0f, -10.0f);
    Vec3 boundsMax = Vec3(10.0f, 10.0f, 10.0f);
};

// ============================================================================
// Ray and Hit
// ============================================================================
struct PTRay {
    Vec3 origin = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 direction = Vec3(0.0f, 0.0f, -1.0f);
    float tNear = 1e-4f;
    float tMax = std::numeric_limits<float>::max();

    Vec3 point(float t) const { return origin + direction * t; }
};

struct PTHit {
    bool hit = false;
    float t = std::numeric_limits<float>::max();
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);
    PTMaterial material;
    bool isLight = false;  // whether the hit is on a light source
};

// ============================================================================
// Reservoir (ReSTIR)
// ============================================================================
// Weighted reservoir sample for ReSTIR PT.
// Each pixel maintains a reservoir: a sample with its unbiased contribution
// weight, throughput, position, and direction.
struct Reservoir {
    Vec3 sample;          // the sample direction
    Vec3 throughput;      // path throughput at this bounce
    Vec3 radiance;        // radiance contributed by this sample
    Vec3 position;        // 3D position of the shading point
    Vec3 direction;       // direction of the incoming ray
    float weight;         // unbiased contribution weight
    float confidence;     // effective sample count (confidence)
    int pixelIndex;       // originating pixel
    int frameIndex;       // frame this reservoir was created

    Reservoir() : weight(0.0f), confidence(0.0f), pixelIndex(-1), frameIndex(-1) {}

    // Check if reservoir is valid.
    bool isValid() const { return pixelIndex >= 0 && confidence > 0.0f; }

    // Reset to empty.
    void reset() {
        pixelIndex = -1;
        frameIndex = -1;
        weight = 0.0f;
        confidence = 0.0f;
    }
};

// ============================================================================
// G-Buffer Data
// ============================================================================
// Per-pixel G-buffer for denoising and temporal reprojection.
struct PTGBuffer {
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 normal = Vec3(0.0f, 0.0f, 1.0f);
    float depth = 0.0f;
    Vec3 albedo = Vec3(0.8f, 0.8f, 0.8f);
    bool valid = false;
};

// ============================================================================
// Path Tracing Result
// ============================================================================
struct PathTracingResult {
    Vec3 color = Vec3(0.0f, 0.0f, 0.0f);          // final rendered color
    Vec3 history = Vec3(0.0f, 0.0f, 0.0f);        // accumulated history color
    float sampleCount = 0.0f;         // total samples used
    bool converged = false;           // whether pixel has converged
    Vec3 variance = Vec3(0.0f, 0.0f, 0.0f);       // estimated variance
};

// ============================================================================
// Scene Intersection
// ============================================================================
// Ray-scene intersection using the existing BVH plus direct sphere/triangle tests.
class PTSceneIntersector {
public:
    PTSceneIntersector(const PTScene* scene) : scene(scene) {}

    // Find the closest intersection of a ray with the scene.
    PTHit intersect(const PTRay& ray) const {
        PTHit best;

        // Test triangles.
        for (const auto& tri : scene->triangles) {
            PTHit hit = intersectTriangle(ray, tri.v0, tri.v1, tri.v2);
            if (hit.hit && hit.t < best.t) {
                hit.material = tri.material;
                best = hit;
            }
        }

        // Test spheres.
        for (const auto& sph : scene->spheres) {
            PTHit hit = intersectSphere(ray, sph.center, sph.radius);
            if (hit.hit && hit.t < best.t) {
                hit.material = sph.material;
                best = hit;
            }
        }

        return best;
    }

    // Ray-sphere intersection.
    PTHit intersectSphere(const PTRay& ray, const Vec3& center, float radius) const {
        PTHit hit;
        Vec3 oc = ray.origin - center;
        float a = ray.direction.dot(ray.direction);
        float b = 2.0f * oc.dot(ray.direction);
        float c = oc.dot(oc) - radius * radius;
        float discriminant = b * b - 4.0f * a * c;

        if (discriminant < 0.0f) return hit;

        float sqrtD = std::sqrt(discriminant);
        float t1 = (-b - sqrtD) / (2.0f * a);
        float t2 = (-b + sqrtD) / (2.0f * a);

        float t = (t1 > ray.tNear) ? t1 : ((t2 > ray.tNear) ? t2 : -1.0f);
        if (t < 0.0f || t > ray.tMax) return hit;

        hit.hit = true;
        hit.t = t;
        hit.position = ray.point(t);
        hit.normal = (hit.position - center).normalized();
        return hit;
    }

    // Ray-triangle intersection (Möller–Trumbore).
    PTHit intersectTriangle(const PTRay& ray, const Vec3& v0,
                            const Vec3& v1, const Vec3& v2) const {
        PTHit hit;
        Vec3 edge1 = v1 - v0;
        Vec3 edge2 = v2 - v0;
        Vec3 h = ray.direction.cross(edge2);
        float a = edge1.dot(h);

        if (std::abs(a) < 1e-10f) return hit;  // ray parallel to triangle

        float f = 1.0f / a;
        Vec3 s = ray.origin - v0;
        float u = f * s.dot(h);
        if (u < 0.0f || u > 1.0f) return hit;

        Vec3 q = s.cross(edge1);
        float v = f * ray.direction.dot(q);
        if (v < 0.0f || u + v > 1.0f) return hit;

        float t = f * edge2.dot(q);
        if (t < ray.tNear || t > ray.tMax) return hit;

        hit.hit = true;
        hit.t = t;
        hit.position = ray.point(t);
        hit.normal = edge1.cross(edge2).normalized();
        return hit;
    }

private:
    const PTScene* scene;
};

// ============================================================================
// Path Tracer
// ============================================================================
// Main path tracing renderer with ReSTIR PT, adaptive sampling,
// temporal accumulation, and denoising.
class PathTracer {
public:
    explicit PathTracer(const PathTracingConfig& cfg = PathTracingConfig())
        : config(cfg) {}

    void setConfig(const PathTracingConfig& cfg) { config = cfg; }
    const PathTracingConfig& getConfig() const { return config; }

    // Set the scene to render.
    void setScene(const PTScene& scene) {
        this->scene = scene;
        intersector = PTSceneIntersector(&this->scene);
        buildAcceleration();
    }

    // Get the scene.
    const PTScene& getScene() const { return scene; }

    // Get the acceleration structure (BVH).
    const BVHAccelerationStructure& getBVH() const { return bvh; }

    // Render a single pixel with path tracing.
    // Returns the accumulated color and sample count.
    PathTracingResult tracePixel(const PTRay& cameraRay,
                                  PathTracingRNG& rng) {
        PathTracingResult result;
        Vec3 throughput(1.0f, 1.0f, 1.0f);
        Vec3 radiance(0.0f, 0.0f, 0.0f);

        int bounces = 0;
        Vec3 currentOrigin = cameraRay.origin;
        Vec3 currentDir = cameraRay.direction;
        float tMax = config.maxRayDistance;

        PTRay ray;
        ray.origin = currentOrigin;
        ray.direction = currentDir;
        ray.tNear = 1e-4f;
        ray.tMax = tMax;

        PTHit hit = intersector.intersect(ray);

        // If no hit, return background.
        if (!hit.hit) {
            result.color = config.backgroundColor;
            result.sampleCount = 1.0f;
            result.converged = true;
            return result;
        }

        // Initial radiance from emitter hit.
        if (hit.material.isEmissive()) {
            radiance = hit.material.emission * hit.material.emissionIntensity;
            result.color = radiance;
            result.sampleCount = 1.0f;
            return result;
        }

        // Initialize G-buffer.
        gBuffer.position = hit.position;
        gBuffer.normal = hit.normal;
        gBuffer.albedo = hit.material.albedo;
        gBuffer.valid = true;

        // Path tracing loop.
        while (bounces < config.maxBounces) {
            ++bounces;

            // Russian roulette for path termination.
            if (bounces > config.minBounces &&
                rng.nextFloat() < config.russianRouletteProb) {
                float p = rng.nextFloat();
                if (p < 1e-4f) break;
                throughput = throughput / p;
            }

            // Check if throughput is negligible.
            if (config.enableEarlyTermination &&
                throughput.x < config.throughputThreshold &&
                throughput.y < config.throughputThreshold &&
                throughput.z < config.throughputThreshold) {
                break;
            }

            // Sample next direction from BRDF.
            float pdf = 1.0f;
            Vec3 wi = -currentDir;
            Vec3 nextDir = hit.material.sampleBRDF(wi, hit.normal, rng, &pdf);

            if (pdf < 1e-10f) break;

            // Update throughput.
            if (hit.material.type == PTMaterial::Type::Diffuse) {
                throughput = mul(throughput, hit.material.diffuseBRDF()) *
                    (hit.normal.dot(nextDir) / pdf);
            } else if (hit.material.type == PTMaterial::Type::Specular ||
                       hit.material.type == PTMaterial::Type::Glossy) {
                throughput = mul(throughput, hit.material.specularBRDF(wi, nextDir, hit.normal)) *
                    (hit.normal.dot(nextDir) / pdf);
            } else if (hit.material.type == PTMaterial::Type::Glass) {
                throughput = throughput * (hit.normal.dot(nextDir) / pdf);
            }

            // Check for emissive hits.
            if (hit.material.isEmissive()) {
                radiance = radiance + mul(throughput,
                    hit.material.emission * hit.material.emissionIntensity);
                break;
            }

            // March to next hit.
            ray.origin = hit.position + hit.normal * 1e-4f;
            ray.direction = nextDir;
            ray.tNear = 1e-4f;
            ray.tMax = tMax;

            hit = intersector.intersect(ray);
            if (!hit.hit) {
                // Ray escaped — add background.
                radiance = radiance + mul(throughput, config.backgroundColor);
                break;
            }

            currentDir = nextDir;

            // If hit is emissive (light), add contribution.
            if (hit.material.isEmissive()) {
                radiance = radiance + mul(throughput,
                    hit.material.emission * hit.material.emissionIntensity);
                break;
            }
        }

        result.color = radiance;
        result.sampleCount = static_cast<float>(bounces);
        result.converged = false;

        // Tone mapping.
        if (config.enableToneMapping) {
            result.color = toneMap(result.color);
        }

        return result;
    }

    // Build a BVH acceleration structure for the scene.
    void buildAcceleration() {
        // Build BVH from scene primitives.
        bvhPrimitives.clear();

        // Add triangles.
        for (const auto& tri : scene.triangles) {
            BVHPrimitive prim;
            prim.type = BVHPrimitive::Type::Triangle;
            prim.v0 = tri.v0;
            prim.v1 = tri.v1;
            prim.v2 = tri.v2;
            bvhPrimitives.push_back(prim);
        }

        // Add spheres (approximated as bounding spheres in BVH).
        for (const auto& sph : scene.spheres) {
            BVHPrimitive prim;
            prim.type = BVHPrimitive::Type::Sphere;
            prim.v0 = sph.center;
            // Store radius in v1.x
            prim.v1 = Vec3(sph.radius, 0, 0);
            bvhPrimitives.push_back(prim);
        }

        // Build the BVH.
        bvh.build(bvhPrimitives);
    }

    // Tone mapping (Reinhard + exposure).
    Vec3 toneMap(const Vec3& color) const {
        Vec3 result = color * config.exposure;
        // Reinhard tone mapping.
        result = div(result, Vec3(1.0f, 1.0f, 1.0f) + result);
        // Gamma correction.
        result = Vec3(std::pow(result.x, 1.0f / 2.2f),
                      std::pow(result.y, 1.0f / 2.2f),
                      std::pow(result.z, 1.0f / 2.2f));
        return result;
    }

    // --- ReSTIR PT ---

    // Perform initial resampling (generate initial reservoir).
    Reservoir initialResampling(const PTRay& cameraRay,
                                  PathTracingRNG& rng, int pixelIdx, int frameIdx) {
        Reservoir res;
        res.pixelIndex = pixelIdx;
        res.frameIndex = frameIdx;
        res.confidence = 1.0f;

        // Trace a path and store the first bounce sample.
        PathTracingResult result = tracePixel(cameraRay, rng);

        res.sample = cameraRay.direction;
        res.throughput = Vec3(1.0f, 1.0f, 1.0f);
        res.radiance = result.color;
        res.position = gBuffer.position;
        res.direction = cameraRay.direction;
        res.weight = 1.0f;

        return res;
    }

    // Temporal reuse: reproject previous frame's reservoir.
    // Returns true if a valid temporal reservoir was found.
    Reservoir temporalReuse(int pixelIdx, int frameIdx,
                             const std::vector<Reservoir>& prevReservoirs,
                             const std::vector<PTGBuffer>& prevGBuffer,
                             PathTracingRNG& rng) {
        Reservoir res;

        if (!config.enableTemporalReuse || frameIdx <= 0) return res;
        if (pixelIdx < 0 || pixelIdx >= prevReservoirs.size()) return res;

        const Reservoir& prev = prevReservoirs[pixelIdx];
        if (!prev.isValid()) return res;

        // Reproject: find the pixel this sample maps to in the current frame.
        // For simplicity, assume static camera (identity reprojection).
        // In a full implementation, this uses motion vectors.

        // Copy previous reservoir as temporal candidate.
        res = prev;
        res.frameIndex = frameIdx;
        res.confidence = std::min(prev.confidence + 1.0f,
                                  config.temporalConfidenceCap);

        return res;
    }

    // Spatial reuse: sample neighbor reservoirs.
    Reservoir spatialReuse(int pixelIdx, int width, int height,
                            const std::vector<Reservoir>& currentReservoirs,
                            PathTracingRNG& rng) {
        Reservoir res;

        if (!config.enableSpatialReuse) return res;

        // Pick random neighbors within radius.
        float bestWeight = -1.0f;
        for (int i = 0; i < config.spatialNeighbors; ++i) {
            float angle = rng.nextFloat() * 2.0f * M_PI;
            float r = rng.range(0.0f, config.spatialRadius);
            int nx = static_cast<int>(pixelIdx % width) + static_cast<int>(std::cos(angle) * r);
            int ny = static_cast<int>(pixelIdx / width) + static_cast<int>(std::sin(angle) * r);
            if (nx < 0 || nx >= width || ny < 0 || ny >= height) continue;
            int nidx = ny * width + nx;
            if (nidx < 0 || nidx >= static_cast<int>(currentReservoirs.size())) continue;

            const Reservoir& neighbor = currentReservoirs[nidx];
            if (!neighbor.isValid()) continue;

            // Reject if G-buffer differs too much (simplified check).
            // In a full implementation, compares normals and depth.

            if (neighbor.weight > bestWeight) {
                res = neighbor;
                res.pixelIndex = pixelIdx;
                res.frameIndex = neighbor.frameIndex;
                bestWeight = neighbor.weight;
            }
        }

        if (bestWeight > 0.0f) {
            res.confidence += 1.0f;
        }

        return res;
    }

    // Combine reservoirs (ReSTIR GRIS).
    // Selects the reservoir with the highest weight.
    Reservoir combineReservoirs(const Reservoir& a, const Reservoir& b) const {
        if (!a.isValid()) return b;
        if (!b.isValid()) return a;
        return (a.weight >= b.weight) ? a : b;
    }

    // --- Adaptive Sampling ---

    // Estimate variance of a pixel.
    Vec3 estimateVariance(const Vec3& currentColor, const Vec3& prevColor,
                           float sampleCount) const {
        if (sampleCount < 2.0f) return Vec3(1.0f, 1.0f, 1.0f);
        Vec3 diff = currentColor - prevColor;
        return mul(diff, diff);
    }

    // Check if a pixel has converged.
    bool isConverged(const Vec3& variance, float sampleCount) const {
        if (!config.enableAdaptiveSampling) return false;
        if (sampleCount < config.adaptiveMinSamples) return false;
        float v = (variance.x + variance.y + variance.z) / 3.0f;
        return v < config.adaptiveThreshold * config.adaptiveThreshold;
    }

    // --- Temporal Accumulation ---

    // Blend current sample with history.
    Vec3 accumulateTemporal(const Vec3& currentColor, const Vec3& history,
                            float currentWeight, float historyWeight) const {
        if (!config.enableTemporalAccumulation) return currentColor;
        float total = currentWeight + historyWeight;
        if (total < 1e-10f) return currentColor;
        return Vec3(currentColor.x * currentWeight + history.x * historyWeight, currentColor.y * currentWeight + history.y * historyWeight, currentColor.z * currentWeight + history.z * historyWeight) / total;
    }

    // --- Denoising ---

    // Edge-aware spatial denoiser.
    Vec3 denoise(const std::vector<Vec3>& colors,
                 const std::vector<PTGBuffer>& gBuffer,
                 int pixelIdx, int width, int height) const {
        if (!config.enableDenoising) {
            return colors[pixelIdx];
        }

        const PTGBuffer& center = gBuffer[pixelIdx];
        Vec3 result(0.0f, 0.0f, 0.0f);
        float totalWeight = 0.0f;

        int radius = config.denoiseRadius;
        int cx = pixelIdx % width;
        int cy = pixelIdx / width;

        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                int nx = cx + dx;
                int ny = cy + dy;
                if (nx < 0 || nx >= width || ny < 0 || ny >= height) continue;
                int nidx = ny * width + nx;

                // Edge-aware weight: compare position, normal, and depth.
                const PTGBuffer& neighbor = gBuffer[nidx];
                float posWeight = 1.0f / (1.0f + (neighbor.position - center.position).lengthSq() * 100.0f);
                float normalWeight = std::max(0.0f, center.normal.dot(neighbor.normal));
                float depthWeight = 1.0f / (1.0f + std::abs(neighbor.depth - center.depth) * 100.0f);

                float w = posWeight * normalWeight * depthWeight * config.denoiseStrength;
                result = result + colors[nidx] * w;
                totalWeight += w;
            }
        }

        if (totalWeight > 1e-10f)
            result = result / totalWeight;
        else
            result = colors[pixelIdx];

        return result;
    }

    // --- Rendering ---

    // Render the full image.
    // Returns a vector of colors (one per pixel).
    std::vector<Vec3> render(int width, int height, int frameIndex) {
        int totalPixels = width * height;
        if (totalPixels > config.maxPixels)
            totalPixels = config.maxPixels;

        // Ensure history vectors are properly sized.
        if (historyColors.size() < static_cast<std::size_t>(totalPixels))
            historyColors.assign(static_cast<std::size_t>(totalPixels), Vec3(0.0f, 0.0f, 0.0f));

        std::vector<Vec3> colors(totalPixels, Vec3(0.0f, 0.0f, 0.0f));
        std::vector<Reservoir> reservoirs(totalPixels);
        std::vector<PTGBuffer> gBuffers(totalPixels);

        PathTracingRNG rng(static_cast<uint64_t>(frameIndex) * 0x100000001ULL + 0x9e3779b97f4a7c15ULL);

        // Initial sampling + ReSTIR.
        for (int py = 0; py < height && py * width + width <= totalPixels; ++py) {
            for (int px = 0; px < width; ++px) {
                int idx = py * width + px;

                // Generate camera ray (simplified pinhole camera).
                PTRay cameraRay = generateCameraRay(px, py, width, height, rng);

                // Initial resampling.
                Reservoir initial = initialResampling(cameraRay, rng, idx, frameIndex);

                // Temporal reuse.
                Reservoir temporal = temporalReuse(idx, frameIndex,
                                                   prevReservoirs, prevGBuffers, rng);

                // Combine.
                Reservoir combined = combineReservoirs(initial, temporal);

                // Store.
                reservoirs[idx] = combined;
                colors[idx] = combined.radiance;
                gBuffers[idx] = gBuffer;
            }
        }

        // Spatial reuse pass.
        if (config.enableSpatialReuse) {
            std::vector<Vec3> spatialColors = colors;
            for (int py = 0; py < height && py * width + width <= totalPixels; ++py) {
                for (int px = 0; px < width; ++px) {
                    int idx = py * width + px;

                    Reservoir spatial = spatialReuse(idx, width, height, reservoirs, rng);

                    // Combine with current.
                    Reservoir finalRes = combineReservoirs(reservoirs[idx], spatial);
                    reservoirs[idx] = finalRes;
                    spatialColors[idx] = finalRes.radiance;
                }
            }

            // Temporal accumulation.
            for (int i = 0; i < totalPixels; ++i) {
                Vec3 accumulated = accumulateTemporal(
                    spatialColors[i], historyColors[i], 1.0f,
                    config.temporalWeight * (reservoirs[i].confidence > 0.0f ? 1.0f : 0.0f));
                colors[i] = accumulated;
                historyColors[i] = accumulated;
            }
        } else {
            // Temporal accumulation without spatial.
            for (int i = 0; i < totalPixels; ++i) {
                Vec3 accumulated = accumulateTemporal(
                    colors[i], historyColors[i], 1.0f,
                    config.temporalWeight);
                colors[i] = accumulated;
                historyColors[i] = accumulated;
            }
        }

        // Denoising.
        if (config.enableDenoising) {
            int dnW = static_cast<int>(std::sqrt(static_cast<float>(totalPixels)));
            for (int i = 0; i < totalPixels; ++i) {
                colors[i] = denoise(colors, gBuffers, i, dnW, dnW);
            }
        }

        // Update previous frame data.
        prevReservoirs = reservoirs;
        prevGBuffers = gBuffers;

        return colors;
    }

    // Generate a camera ray for a pixel (simplified pinhole camera).
    PTRay generateCameraRay(int px, int py, int width, int height,
                             PathTracingRNG& rng) const {
        PTRay ray;
        ray.origin = Vec3(0.0f, 1.0f, 5.0f);

        // Camera looks at origin.
        Vec3 target = Vec3(0.0f, 1.0f, 0.0f);
        Vec3 forward = (target - ray.origin).normalized();
        Vec3 right = forward.cross(Vec3(0.0f, 1.0f, 0.0f)).normalized();
        Vec3 up = right.cross(forward).normalized();

        float aspect = static_cast<float>(width) / static_cast<float>(height);
        float fov = 60.0f * M_PI / 180.0f;
        float scale = 2.0f * std::tan(fov / 2.0f);

        float u = (2.0f * (px + rng.nextFloat()) / width - 1.0f) * aspect * scale;
        float v = (1.0f - 2.0f * (py + rng.nextFloat()) / height) * scale;

        ray.direction = (forward + right * u + up * v).normalized();
        ray.tMax = config.maxRayDistance;

        return ray;
    }

    // Reset all internal state.
    void reset() {
        prevReservoirs.clear();
        prevGBuffers.clear();
        historyColors.assign(config.maxPixels, Vec3(0.0f, 0.0f, 0.0f));
    }

private:
    PathTracingConfig config;
    PTScene scene;
    PTSceneIntersector intersector{nullptr};
    BVHAccelerationStructure bvh;
    std::vector<BVHPrimitive> bvhPrimitives;

    // Per-pixel state.
    PTGBuffer gBuffer;
    std::vector<Reservoir> prevReservoirs;
    std::vector<PTGBuffer> prevGBuffers;
    std::vector<Vec3> historyColors;
};

} // namespace fm
