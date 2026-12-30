// ============================================================================
// FM Engine — FFT ocean tests (engine/rendering/OceanFFT.h)
// FFT round trip, dispersion, spectrum energy, Hermitian symmetry -> real
// fields, animation, foam bounds, height queries, determinism.
// ============================================================================
#include "rendering/OceanFFT.h"

#include <chrono>
#include <cmath>
#include <cstdio>

using namespace fm;
using namespace fm::ocean;

static int passCount = 0, failCount = 0;
#define CHECK(c) do { if (c) ++passCount; else { ++failCount; std::printf("FAIL: %s (line %d)\n", #c, __LINE__); } } while (0)

static void testFFT() {
    const int n = 16;
    std::vector<cplx> a(n * n), orig;
    for (int i = 0; i < n * n; ++i) a[i] = cplx(std::sin(i * 0.37f), std::cos(i * 0.11f));
    orig = a;
    std::vector<cplx> tmp;
    fft2d(a, n, false, tmp);
    fft2d(a, n, true, tmp);
    float err = 0.0f;
    for (int i = 0; i < n * n; ++i) err = std::max(err, std::abs(a[i] / float(n * n) - orig[i]));
    CHECK(err < 1e-4f);
    // A single frequency bin -> a pure cosine wave.
    std::vector<cplx> b(n * n);
    b[3] = cplx(1, 0);
    fft2d(b, n, true, tmp);
    CHECK(std::fabs(b[0].real() - 1.0f) < 1e-5f && std::fabs(b[1].real() - std::cos(2 * kPi * 3 / n)) < 1e-4f);
}

static void testDispersion() {
    float d = 0.0f;
    const float k = 0.5f;
    const float w = Cascade::dispersion(k, 1000.0f, d);  // deep water: w^2 = g k
    CHECK(std::fabs(w * w - kG * k) < 1e-3f);
    CHECK(std::fabs(d - 0.5f * std::sqrt(kG / k)) < 1e-3f);  // group velocity = c/2
    const float ws = Cascade::dispersion(k, 1.0f, d);       // shallow water is slower
    CHECK(ws < w);
    CHECK(Cascade::tmaSpectrum(0.0f, 1.0f, 0.01f, 20.0f) == 0.0f);
    CHECK(Cascade::tmaSpectrum(0.9f, 0.9f, 0.01f, 20.0f) > Cascade::tmaSpectrum(3.0f, 0.9f, 0.01f, 20.0f));
}

static double heightStd(const Ocean& o, float extent) {
    double s = 0, s2 = 0;
    int n = 0;
    for (float z = 0; z < extent; z += extent / 64)
        for (float x = 0; x < extent; x += extent / 64) {
            const double h = o.sample(x, z).displacement.y;
            s += h; s2 += h * h; ++n;
        }
    const double m = s / n;
    return std::sqrt(std::max(0.0, s2 / n - m * m));
}

// Surface variance must equal the spectrum's zeroth moment m0 = ∫S(ω)dω over
// the resolved band (disjoint cascades, energy-consistent amplitudes), and
// the classic fetch-limited JONSWAP significant wave height Hs ≈ 4·sqrt(m0).
static void testEnergy() {
    for (float wind : {10.0f, 20.0f}) {
        Settings st;
        st.depth = 1000.0f;
        for (auto& c : st.cascades) { c.windSpeed = wind; c.fetchLength = 100.0f; }
        const float U = wind, F = 100.0f * 1000.0f;
        const float alpha = 0.076f * std::pow(U * U / (F * kG), 0.22f);
        const float wp = std::max(22.0f * std::cbrt(kG * kG / (U * F)), 0.855f * kG / U);
        float dw = 0.0f;
        const float w0 = Cascade::dispersion(2.0f * kPi / 250.0f, st.depth, dw);
        const float w1 = Cascade::dispersion(kPi * 64.0f / 17.0f, st.depth, dw);
        double m0 = 0.0;
        const int steps = 20000;
        for (int i = 0; i < steps; ++i) {
            const double w = w0 + (w1 - w0) * (i + 0.5) / steps;
            m0 += Cascade::tmaSpectrum(float(w), wp, alpha, st.depth) * (w1 - w0) / steps;
        }
        double var = 0.0;
        const int seeds = 6;
        for (int sd = 0; sd < seeds; ++sd) {
            st.seed = 100u + std::uint32_t(sd) * 31u;
            Ocean o;
            o.init(st);
            const double h = heightStd(o, 250.0f);
            var += h * h / seeds;
        }
        const double ratio = std::sqrt(var / m0);
        std::printf("  wind %.0f m/s fetch 100 km: std %.3f m vs sqrt(m0) %.3f m (ratio %.2f), Hs %.2f m\n", wind,
                    std::sqrt(var), std::sqrt(m0), ratio, 4.0 * std::sqrt(var));
        CHECK(ratio > 0.8 && ratio < 1.2);
    }
}

// Whitecap coverage vs Monahan & O'Muircheartaigh (1980), W = 3.84e-6 U^3.41
// (~1% at 10 m/s): defaults (whitecap 0.85, lambda 1.3) stay in range.
static double coverage(float wind) {
    Settings st;
    const float ds[3] = {1.0f, 0.75f, 0.5f};
    int i = 0;
    for (auto& c : st.cascades) { c.windSpeed = wind; c.fetchLength = 100.0f; c.displacementScale = ds[i++] * 1.3f; }
    Ocean o;
    o.init(st);
    for (int f = 0; f < 240; ++f) o.update(1.0f / 60.0f);
    int hi = 0, n = 0;
    for (float x = 0; x < 250; x += 1.1f)
        for (float z = 0; z < 250; z += 1.1f) { hi += o.sample(x, z).foam > 0.5f; ++n; }
    return double(hi) / n;
}
static void testWhitecaps() {
    const double c5 = coverage(5.0f), c10 = coverage(10.0f), c20 = coverage(20.0f);
    std::printf("  whitecap coverage: 5 m/s %.2f%%, 10 m/s %.2f%% (Monahan 1.0%%), 20 m/s %.2f%%\n", 100 * c5, 100 * c10, 100 * c20);
    CHECK(c5 < 0.003);
    CHECK(c10 > 0.002 && c10 < 0.04);
    CHECK(c20 > c10 * 1.5);
}

static void testOcean() {
    Settings st;
    Ocean o;
    o.init(st);
    CHECK(o.initialised() && o.cascades().size() == 3 && o.settings().resolution == 64);
    // Hermitian packing => the IFFT of each packed pair is real per field.
    const double sd = heightStd(o, 250.0f);
    std::printf("  height std %.3f m (Hs ~ %.2f m)\n", sd, 4 * sd);
    CHECK(sd > 0.2 && sd < 6.0);
    // Calmer wind => smaller waves.
    Settings calm = st;
    for (auto& c : calm.cascades) c.windSpeed = 5.0f;
    Ocean oc;
    oc.init(calm);
    CHECK(heightStd(oc, 250.0f) < sd * 0.5);
    // Animation changes the surface; all samples finite; foam in range.
    const float h0 = o.sample(12.0f, 7.0f).displacement.y;
    bool finite = true, foamOk = true;
    float maxFoam = 0.0f;
    for (int f = 0; f < 120; ++f) {
        o.update(1.0f / 60.0f);
        for (float x = 0; x < 100; x += 3.3f) {
            const Sample s = o.sample(x, x * 0.7f);
            finite = finite && std::isfinite(s.displacement.x) && std::isfinite(s.displacement.y) && std::isfinite(s.normal.y);
            foamOk = foamOk && s.foam >= 0.0f && s.foam <= 1.0f;
            maxFoam = std::max(maxFoam, s.foam);
        }
    }
    CHECK(finite && foamOk);
    CHECK(std::fabs(o.sample(12.0f, 7.0f).displacement.y - h0) > 1e-4f);
    CHECK(maxFoam > 0.0f);  // 20 m/s wind breaks
    CHECK(std::fabs(o.time() - 2.0f) < 1e-3f);
    // Normals point up and are unit length.
    const Sample s = o.sample(3.0f, 4.0f);
    CHECK(s.normal.y > 0.2f && std::fabs(s.normal.length() - 1.0f) < 1e-4f);
    // Tiling: one full tile of the largest cascade apart -> identical sample
    // only for that cascade; check a single-cascade ocean instead.
    Settings one = st;
    one.cascades = {CascadeParams{40.0f}};
    Ocean o1;
    o1.init(one);
    CHECK(std::fabs(o1.sample(5.0f, 9.0f).displacement.y - o1.sample(45.0f, 49.0f).displacement.y) < 1e-4f);
    // heightAt finds the surface under a displaced point.
    const Sample ps = o.sample(20.0f, 30.0f);
    const float hq = o.heightAt(20.0f + ps.displacement.x, 30.0f + ps.displacement.z);
    CHECK(std::fabs(hq - ps.displacement.y) < 0.15f);
    // Determinism + seed sensitivity.
    Ocean a, b, c;
    a.init(st); b.init(st);
    Settings st2 = st; st2.seed = 99;
    c.init(st2);
    a.update(0.5f); b.update(0.5f); c.update(0.5f);
    CHECK(a.sample(1, 2).displacement.y == b.sample(1, 2).displacement.y);
    CHECK(a.sample(1, 2).displacement.y != c.sample(1, 2).displacement.y);
    // Bad dt ignored; resolution rounded to a power of two.
    a.update(-1.0f); a.update(std::nanf(""));
    CHECK(std::fabs(a.time() - 0.5f) < 1e-6f);
    Settings odd = st; odd.resolution = 50;
    Ocean od; od.init(odd);
    CHECK(od.settings().resolution == 64);
}

static void testPerf() {
    Settings st;
    Ocean o;
    o.init(st);
    auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < 60; ++f) o.update(1.0f / 60.0f);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 60;
    std::printf("  3 cascades x 64^2: %.2f ms/update\n", ms);
    CHECK(ms < 50.0);
}

int main() {
    testFFT();
    testDispersion();
    testEnergy();
    testWhitecaps();
    testOcean();
    testPerf();
    std::printf("\nPassed: %d, Failed: %d\n", passCount, failCount);
    return failCount ? 1 : 0;
}
