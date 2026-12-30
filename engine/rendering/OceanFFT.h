// ============================================================================
// FM Engine — FFT ocean waves (engine/rendering/OceanFFT.h)
// ----------------------------------------------------------------------------
// Tessendorf-style spectral ocean: a TMA (JONSWAP x Kitaigorodskii depth
// attenuation) energy spectrum with Hasselmann directional spreading plus a
// swell term, animated with the finite-depth dispersion relation, inverse-FFT
// to displacement (choppy x/z + height), slope and Jacobian fields, and
// Jacobian-driven foam that grows and decays over time. Multiple cascades
// (tile sizes) are summed when sampling.
//
// Ported from 2Retr0/GodotOceanWaves (https://github.com/2Retr0/GodotOceanWaves
// @ a171446 — assets/shaders/compute/spectrum_compute.glsl,
// spectrum_modulate.glsl, fft_unpack.glsl and wave_cascade_parameters.gd),
// MIT License, Copyright (c) 2024 Ethan Truong. GLSL compute shaders were
// re-expressed as portable C++20 (radix-2 CPU FFT) so the same ocean runs in
// the native editor/player and in WebAssembly.
//
// FM deviations from the reference (see docs/audit/REFERENCES.md): energy-
// consistent h0 amplitude (surface variance == spectrum m0), disjoint
// per-cascade wavenumber bands, Pierson-Moskowitz peak saturation, and
// whitecap/choppiness defaults calibrated to measured whitecap coverage.
//
// Original licence of the ported code:
//
//   MIT License
//
//   Copyright (c) 2024 Ethan Truong
//
//   Permission is hereby granted, free of charge, to any person obtaining a
//   copy of this software and associated documentation files (the
//   "Software"), to deal in the Software without restriction, including
//   without limitation the rights to use, copy, modify, merge, publish,
//   distribute, sublicense, and/or sell copies of the Software, and to
//   permit persons to whom the Software is furnished to do so, subject to
//   the following conditions:
//
//   The above copyright notice and this permission notice shall be included
//   in all copies or substantial portions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
//   OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
//   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
//   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
//   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
//   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
//   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
// ============================================================================
#pragma once

#include "../core/Math.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace fm {
namespace ocean {

using cplx = std::complex<float>;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kG = 9.81f;

struct CascadeParams {
    float tileLength = 50.0f;        // metres covered by one FFT tile
    float displacementScale = 1.0f;
    float normalScale = 1.0f;
    float windSpeed = 20.0f;         // m/s
    float windDirection = 20.0f;     // degrees
    float fetchLength = 550.0f;      // km
    float swell = 0.8f;
    float spread = 0.2f;
    float detail = 1.0f;
    float whitecap = 0.85f;          // Jacobian threshold (FM: 0.85 calibrated to Monahan whitecap coverage; reference 0.5)
    float foamAmount = 5.0f;
    // Wavenumber band [kMin, kMax) this cascade owns (rad/m). Ocean::init
    // assigns disjoint bands so cascades never double-count spectral energy
    // (FM deviation: the reference lets every cascade carry its full range).
    float kMin = 0.0f;
    float kMax = 1e30f;
};

struct Settings {
    int resolution = 64;             // FFT size per cascade (power of two)
    float depth = 20.0f;             // water depth (m) for dispersion + TMA
    std::uint32_t seed = 1234;
    std::vector<CascadeParams> cascades{CascadeParams{250.0f, 1.0f, 1.0f}, CascadeParams{67.0f, 0.75f, 1.0f},
                                        CascadeParams{17.0f, 0.5f, 1.0f}};
};

// One sample of the summed ocean field at a world xz position.
struct Sample {
    Vec3 displacement;   // x/z choppy offset, y height
    Vec3 normal{0, 1, 0};
    float foam = 0.0f;   // [0, 1]
};

// In-place radix-2 complex FFT (inverse when inverse == true, unscaled).
inline void fft1d(cplx* a, int n, int stride, bool inverse, std::vector<cplx>& tmp) {
    tmp.resize(std::size_t(n));
    for (int i = 0; i < n; ++i) tmp[std::size_t(i)] = a[i * stride];
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(tmp[std::size_t(i)], tmp[std::size_t(j)]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float ang = 2.0f * kPi / float(len) * (inverse ? 1.0f : -1.0f);
        const cplx wl(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            cplx w(1.0f, 0.0f);
            for (int k = 0; k < len / 2; ++k) {
                const cplx u = tmp[std::size_t(i + k)], v = tmp[std::size_t(i + k + len / 2)] * w;
                tmp[std::size_t(i + k)] = u + v;
                tmp[std::size_t(i + k + len / 2)] = u - v;
                w *= wl;
            }
        }
    }
    for (int i = 0; i < n; ++i) a[i * stride] = tmp[std::size_t(i)];
}

inline void fft2d(std::vector<cplx>& a, int n, bool inverse, std::vector<cplx>& tmp) {
    for (int y = 0; y < n; ++y) fft1d(a.data() + y * n, n, 1, inverse, tmp);
    for (int x = 0; x < n; ++x) fft1d(a.data() + x, n, n, inverse, tmp);
}

class Cascade {
public:
    void init(const CascadeParams& p, int n, float depth, std::uint32_t seed) {
        params_ = p;
        n_ = n;
        depth_ = depth;
        const std::size_t nn = std::size_t(n) * std::size_t(n);
        h0_.assign(nn, cplx());
        h0conj_.assign(nn, cplx());
        omega_.assign(nn, 0.0f);
        kx_.assign(nn, 0.0f);
        kz_.assign(nn, 0.0f);
        for (auto& f : fields_) f.assign(nn, cplx());
        disp_.assign(nn, Vec3());
        grad_.assign(nn, Vec3());
        foam_.assign(nn, 0.0f);
        jacobian_.assign(nn, 1.0f);
        computeSpectrum(seed);
    }

    // spectrum_compute.glsl
    void computeSpectrum(std::uint32_t seed) {
        const int n = n_;
        const float L = params_.tileLength;
        const float dk = 2.0f * kPi / L;
        const float U = std::max(0.1f, params_.windSpeed);
        const float F = std::max(1.0f, params_.fetchLength) * 1000.0f;
        const float alpha = 0.076f * std::pow(U * U / (F * kG), 0.22f);
        // Fetch-limited JONSWAP peak, saturated at the fully developed
        // Pierson-Moskowitz peak 0.855 g/U (FM addition: the reference keeps
        // growing waves for long fetches at low wind speeds).
        const float omegaP = std::max(22.0f * std::cbrt(kG * kG / (U * F)), 0.855f * kG / U);
        const float windRad = params_.windDirection * kPi / 180.0f;
        std::uint32_t rng = seed * 2654435761u + 0x9E3779B9u;
        auto rnd = [&]() {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            return (float(rng >> 8) + 0.5f) * (1.0f / 16777216.0f);
        };
        auto gauss = [&]() {  // Box-Muller
            const float u1 = rnd(), u2 = rnd();
            const float r = std::sqrt(-2.0f * std::log(u1));
            return cplx(r * std::cos(2.0f * kPi * u2), r * std::sin(2.0f * kPi * u2));
        };
        std::vector<cplx> h0(std::size_t(n) * std::size_t(n));
        for (int z = 0; z < n; ++z)
            for (int x = 0; x < n; ++x) {
                const std::size_t i = std::size_t(z) * std::size_t(n) + std::size_t(x);
                const float kx = float(x - n / 2) * dk, kz = float(z - n / 2) * dk;
                kx_[i] = kx;
                kz_[i] = kz;
                const float k = std::sqrt(kx * kx + kz * kz);
                const cplx g = gauss();  // consume the RNG for every texel (stable layout)
                if (k < 1e-6f || k < params_.kMin || k >= params_.kMax) {
                    h0[i] = cplx();
                    if (k >= 1e-6f) { float dw = 0.0f; omega_[i] = dispersion(k, depth_, dw); }
                    else omega_[i] = 0.0f;
                    continue;
                }
                float dOmega = 0.0f;
                const float omega = dispersion(k, depth_, dOmega);
                omega_[i] = omega;
                const float theta = std::atan2(kx, kz) - windRad;  // reference: atan(k.x, k.y) - angle
                const float S = tmaSpectrum(omega, omegaP, alpha, depth_);
                const float D = directional(theta, omega, omegaP, U) * std::exp(-(1.0f - params_.detail) * (1.0f - params_.detail) * k * k);
                // Energy-consistent amplitude: g is complex with E|g|^2 = 2 and the
                // real field adds h0(k) and conj(h0(-k)), so E|h0|^2 = E(k) dk^2 / 2
                // makes the surface variance equal the spectrum's m0 = ∫S(ω)dω.
                // (FM deviation: the reference's sqrt(2 S D dω/k dk²) yields 4× m0.)
                const float amp = std::sqrt(std::max(0.0f, 0.25f * S * D * dOmega / k * dk * dk));
                h0[i] = g * amp;
            }
        // h0conj(k) = conj(h0(-k))
        for (int z = 0; z < n; ++z)
            for (int x = 0; x < n; ++x) {
                const int mx = (n - x) % n, mz = (n - z) % n;
                h0_[std::size_t(z) * std::size_t(n) + std::size_t(x)] = h0[std::size_t(z) * std::size_t(n) + std::size_t(x)];
                h0conj_[std::size_t(z) * std::size_t(n) + std::size_t(x)] = std::conj(h0[std::size_t(mz) * std::size_t(n) + std::size_t(mx)]);
            }
    }

    // spectrum_modulate.glsl + IFFT + fft_unpack.glsl
    void update(float time, float dt) {
        const int n = n_;
        const std::size_t nn = std::size_t(n) * std::size_t(n);
        const cplx I(0.0f, 1.0f);
        for (std::size_t i = 0; i < nn; ++i) {
            const float w = omega_[i] * time;
            const cplx e(std::cos(w), std::sin(w));
            const cplx h = h0_[i] * e + h0conj_[i] * std::conj(e);
            const float kx = kx_[i], kz = kz_[i];
            const float k = std::sqrt(kx * kx + kz * kz);
            const float ik = k > 1e-6f ? 1.0f / k : 0.0f;
            const cplx dx = I * kx * ik * h, dz = I * kz * ik * h;           // choppy displacement
            const cplx hx = I * kx * h, hz = I * kz * h;                      // height slope
            const cplx dxx = -kx * kx * ik * h, dzz = -kz * kz * ik * h;      // displacement derivatives
            const cplx dxz = -kx * kz * ik * h;
            // Pack 8 real fields into 4 complex IFFTs (A + iB).
            fields_[0][i] = dx + I * h;
            fields_[1][i] = dz + I * dxz;
            fields_[2][i] = hx + I * hz;
            fields_[3][i] = dxx + I * dzz;
        }
        for (auto& f : fields_) fft2d(f, n, true, tmp_);
        const CascadeParams& p = params_;
        const float grow = dt * p.foamAmount * 7.5f;
        const float decay = dt * std::max(0.5f, 10.0f - p.foamAmount) * 1.15f;
        const float decayMul = std::exp(-decay);
        for (int z = 0; z < n; ++z)
            for (int x = 0; x < n; ++x) {
                const std::size_t i = std::size_t(z) * std::size_t(n) + std::size_t(x);
                const float sign = ((x + z) & 1) ? -1.0f : 1.0f;  // undo the centred-k shift
                const cplx a = fields_[0][i] * sign, b = fields_[1][i] * sign, c = fields_[2][i] * sign, d = fields_[3][i] * sign;
                const float Dx = a.real() * p.displacementScale, Hy = a.imag() * p.displacementScale, Dz = b.real() * p.displacementScale;
                const float Dxz = b.imag() * p.displacementScale;
                const float Hx = c.real() * p.normalScale, Hz = c.imag() * p.normalScale;
                const float Dxx = d.real() * p.displacementScale, Dzz = d.imag() * p.displacementScale;
                disp_[i] = Vec3(Dx, Hy, Dz);
                const float jac = (1.0f + Dxx) * (1.0f + Dzz) - Dxz * Dxz;
                jacobian_[i] = jac;
                float foam = foam_[i] * decayMul + std::max(0.0f, p.whitecap - jac) * grow;
                foam_[i] = std::clamp(foam, 0.0f, 1.0f);
                grad_[i] = Vec3(Hx / (1.0f + std::fabs(Dxx)), 0.0f, Hz / (1.0f + std::fabs(Dzz)));
            }
    }

    // Bilinear, tiling sample at world xz.
    void sample(float wx, float wz, Vec3& disp, Vec3& grad, float& foam) const {
        const int n = n_;
        const float u = wx / params_.tileLength * float(n), v = wz / params_.tileLength * float(n);
        const float fu = std::floor(u), fv = std::floor(v);
        const float tx = u - fu, tz = v - fv;
        auto wrap = [n](int a) { a %= n; return a < 0 ? a + n : a; };
        const int x0 = wrap(int(fu)), z0 = wrap(int(fv)), x1 = wrap(x0 + 1), z1 = wrap(z0 + 1);
        auto at = [&](int x, int z) { return std::size_t(z) * std::size_t(n) + std::size_t(x); };
        const float w00 = (1 - tx) * (1 - tz), w10 = tx * (1 - tz), w01 = (1 - tx) * tz, w11 = tx * tz;
        disp += disp_[at(x0, z0)] * w00 + disp_[at(x1, z0)] * w10 + disp_[at(x0, z1)] * w01 + disp_[at(x1, z1)] * w11;
        grad += grad_[at(x0, z0)] * w00 + grad_[at(x1, z0)] * w10 + grad_[at(x0, z1)] * w01 + grad_[at(x1, z1)] * w11;
        foam += foam_[at(x0, z0)] * w00 + foam_[at(x1, z0)] * w10 + foam_[at(x0, z1)] * w01 + foam_[at(x1, z1)] * w11;
    }

    const CascadeParams& params() const { return params_; }
    const std::vector<Vec3>& displacement() const { return disp_; }
    const std::vector<float>& jacobian() const { return jacobian_; }
    const std::vector<float>& foam() const { return foam_; }
    const std::vector<cplx>& h0() const { return h0_; }
    const std::vector<float>& omega() const { return omega_; }
    int resolution() const { return n_; }

    // ω = sqrt(g k tanh(k d)), with dω/dk.
    static float dispersion(float k, float depth, float& dOmegaDk) {
        const float kd = std::min(k * depth, 20.0f);
        const float th = std::tanh(kd);
        const float omega = std::sqrt(kG * k * th);
        const float sech = 1.0f / std::cosh(kd);
        dOmegaDk = omega > 0.0f ? kG * (th + kd * sech * sech) / (2.0f * omega) : 0.0f;
        return omega;
    }
    static float tmaSpectrum(float omega, float omegaP, float alpha, float depth) {
        if (omega <= 0.0f) return 0.0f;
        const float sigma = omega <= omegaP ? 0.07f : 0.09f;
        const float r = std::exp(-(omega - omegaP) * (omega - omegaP) / (2.0f * sigma * sigma * omegaP * omegaP));
        const float jonswap = alpha * kG * kG / std::pow(omega, 5.0f) * std::exp(-1.25f * std::pow(omegaP / omega, 4.0f)) * std::pow(3.3f, r);
        const float wh = std::min(omega * std::sqrt(depth / kG), 2.0f);
        const float kitaigorodskii = wh <= 1.0f ? 0.5f * wh * wh : 1.0f - 0.5f * (2.0f - wh) * (2.0f - wh);
        return jonswap * kitaigorodskii;
    }
    // Longuet-Higgins normalisation approximation (as in the reference).
    static float normalisation(float s) {
        const float a = std::sqrt(s);
        return s < 0.4f ? (0.5f / kPi) + s * (0.220636f + s * (-0.109f + s * 0.090f))
                        : (1.0f / std::sqrt(kPi)) * (a * 0.5f + (1.0f / a) * 0.0625f);
    }
    // Hasselmann spreading with swell, mixed towards isotropic by `spread`.
    float directional(float theta, float omega, float omegaP, float U) const {
        const float p = omega / omegaP;
        const float s = omega <= omegaP ? 6.97f * std::pow(std::fabs(p), 4.06f)
                                        : 9.77f * std::pow(std::fabs(p), -2.33f - 1.45f * (U * omegaP / kG - 1.17f));
        const float sXi = 16.0f * std::tanh(omegaP / omega) * params_.swell * params_.swell;
        const float st = s + sXi;
        const float lh = normalisation(st) * std::pow(std::fabs(std::cos(theta * 0.5f)), 2.0f * st);
        const float sp = std::clamp(params_.spread, 0.0f, 1.0f);
        return (0.5f / kPi) + (lh - 0.5f / kPi) * (1.0f - sp);
    }

private:
    CascadeParams params_;
    int n_ = 64;
    float depth_ = 20.0f;
    std::vector<cplx> h0_, h0conj_, tmp_;
    std::vector<float> omega_, kx_, kz_, foam_, jacobian_;
    std::vector<cplx> fields_[4];
    std::vector<Vec3> disp_, grad_;
};

class Ocean {
public:
    void init(const Settings& s) {
        settings_ = s;
        int n = 1;
        while (n < std::clamp(s.resolution, 8, 512)) n <<= 1;
        settings_.resolution = n;
        if (settings_.cascades.empty()) settings_.cascades.push_back(CascadeParams{});
        if (settings_.cascades.size() > 4) settings_.cascades.resize(4);
        // Disjoint wavenumber bands: order cascades by tile length (largest
        // first); cascade i+1 starts where it resolves 4 full waves per tile,
        // which is always below the coarser cascade's Nyquist pi*n/L.
        {
            std::vector<std::size_t> order(settings_.cascades.size());
            for (std::size_t c = 0; c < order.size(); ++c) order[c] = c;
            std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
                return settings_.cascades[a].tileLength > settings_.cascades[b].tileLength;
            });
            for (std::size_t j = 0; j < order.size(); ++j) {
                auto& cp = settings_.cascades[order[j]];
                cp.tileLength = std::max(0.5f, cp.tileLength);
                cp.kMin = 0.0f;
                cp.kMax = 1e30f;
                if (j > 0) {
                    const auto& coarse = settings_.cascades[order[j - 1]];
                    const float lo = std::min(8.0f * kPi / cp.tileLength, kPi * float(n) / coarse.tileLength);
                    cp.kMin = lo;
                    settings_.cascades[order[j - 1]].kMax = lo;
                }
            }
        }
        cascades_.assign(settings_.cascades.size(), Cascade());
        for (std::size_t c = 0; c < cascades_.size(); ++c)
            cascades_[c].init(settings_.cascades[c], n, std::max(0.5f, settings_.depth), settings_.seed + std::uint32_t(c) * 7919u);
        time_ = 0.0f;
        initialised_ = true;
        update(0.0f);
    }
    void update(float dt) {
        if (!initialised_ || !(dt >= 0.0f) || !std::isfinite(dt)) return;
        time_ += dt;
        for (auto& c : cascades_) c.update(time_, dt);
    }
    Sample sample(float wx, float wz) const {
        Sample s;
        Vec3 grad;
        float foam = 0.0f;
        for (const auto& c : cascades_) c.sample(wx, wz, s.displacement, grad, foam);
        s.normal = Vec3(-grad.x, 1.0f, -grad.z).normalized();
        s.foam = std::clamp(foam, 0.0f, 1.0f);
        return s;
    }
    // Water surface height at world xz (accounts for choppy displacement with
    // two fixed-point iterations) — used for buoyancy / gameplay queries.
    float heightAt(float wx, float wz) const {
        float x = wx, z = wz;
        for (int i = 0; i < 3; ++i) {
            const Sample s = sample(x, z);
            x = wx - s.displacement.x;
            z = wz - s.displacement.z;
        }
        return sample(x, z).displacement.y;
    }
    const Settings& settings() const { return settings_; }
    const std::vector<Cascade>& cascades() const { return cascades_; }
    float time() const { return time_; }
    bool initialised() const { return initialised_; }

private:
    Settings settings_;
    std::vector<Cascade> cascades_;
    float time_ = 0.0f;
    bool initialised_ = false;
};

}  // namespace ocean
}  // namespace fm
