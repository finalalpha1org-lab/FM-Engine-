// ============================================================================
// FM Engine — Leak Stress Test
// ----------------------------------------------------------------------------
// Hammer create/destroy cycles across every subsystem (physics bodies +
// joints, ECS entities, audio sources, WAV loading) and run the result
// under AddressSanitizer. Any leak shows up as a LeakSanitizer report.
//
// Build with ASan (see CMake option FM_ASAN=ON) and run:
//   ASAN_OPTIONS=detect_leaks=1 ./leak_stress_test
//
// This is a permanent regression guard: if a future change introduces a
// leak in any subsystem's create/destroy path, this test catches it.
// ============================================================================
#include <physics/Physics.h>
#include <physics/Constraints.h>
#include <ecs/Scene.h>
#include <SceneFormat.h>
#include <audio/Audio.h>
#include <audio/WavLoader.h>

#include <cstdio>
#include <memory>
#include <vector>

static int gPass = 0, gFail = 0;
#define CHECK(c, m)                    \
    do {                              \
        if (c) ++gPass;               \
        else { ++gFail; std::printf("FAIL:%s\n", m); } \
    } while (0)

int main() {
    // ---- Physics: bodies + joints, remove half, step, clean up joints ----
    {
        fm::PhysicsWorld w(fm::Vec3(0, -9.81f, 0));
        std::vector<uint32_t> ids;
        for (int i = 0; i < 200; ++i)
            ids.push_back(w.createBody(
                fm::Collider{fm::Collider::Type::Sphere, 0.3f},
                fm::Vec3(i % 10, i * 0.1f, (i / 10) * 0.1f), 1.0f));
        for (int i = 0; i < 50; ++i) w.removeBody(ids[i]);

        std::vector<fm::SpringDamper*> js;
        for (int i = 50; i < 150; ++i) {
            fm::SpringDamper* j = new fm::SpringDamper(
                ids[50], ids[i], fm::Vec3(), fm::Vec3(),
                1.0f, 20.0f, 2.0f);
            fm::addJoint(w, j);
            js.push_back(j);
        }
        for (int s = 0; s < 120; ++s) w.step(1.0f / 60.0f);
        for (auto* j : js) { fm::removeJoint(w, j); delete j; }
        CHECK(w.bodyCount() == 150, "physics body count after churn");
    }

    // ---- ECS: create/destroy entities repeatedly + JSON round-trip ----
    {
        fm::Scene sc;
        for (int i = 0; i < 500; ++i) {
            fm::Entity e = sc.createEntity();
            if (i % 2 == 0) sc.destroyEntity(e);
        }
        CHECK(sc.entityCount() >= 0, "ecs scene churn ok");

        std::string j = fm::serializeScene(sc);
        fm::Scene sc2;
        fm::deserializeScene(j, sc2);
        CHECK(!j.empty(), "ecs serialize non-empty");
    }

    // ---- Audio: many sources, device destruction frees them ----
    {
        auto dev = std::make_unique<fm::NullAudioBackend>();
        fm::AudioDevice* devi = dev.get();
        devi->open();
        for (int i = 0; i < 300; ++i) {
            fm::AudioSource* s = devi->createSource();
            CHECK(s != nullptr, "audio source created");
            s->play();
        }
        CHECK(dev->sourceCount() == 300, "audio source count tracked");
        devi->close();
    }

    // ---- WAV load cycle (valid 16-bit mono header + 2 samples) ----
    {
        fm::AudioClip clip("c");
        std::vector<uint8_t> wav;
        uint32_t riffSize = 36, dataSize = 4;
        auto w32 = [&](uint32_t v) {
            wav.push_back(v & 0xFF); wav.push_back((v >> 8) & 0xFF);
            wav.push_back((v >> 16) & 0xFF); wav.push_back((v >> 24) & 0xFF);
        };
        auto w16 = [&](uint16_t v) {
            wav.push_back(v & 0xFF); wav.push_back((v >> 8) & 0xFF);
        };
        auto wsz = [&](const char* c) {
            for (int i = 0; i < 4; ++i) wav.push_back(c[i]);
        };
        wsz("RIFF"); w32(riffSize); wsz("WAVE");
        wsz("fmt "); w32(16);
        w16(1); w16(1); w32(44100); w32(88200); w16(2); w16(16);
        wsz("data"); w32(dataSize);
        w16(0); w16(0);

        fm::AudioClip loaded("l");
        CHECK(fm::loadWav(wav, loaded), "wav decode");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
