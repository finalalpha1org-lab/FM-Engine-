// FM Engine — Particle System test (Step 18u)
//
// Test groups:
//   1. Spawn — pool limits, single/burst spawn
//   2. Simulation — gravity, drag, lifetime, culling
//   3. Size shrink — size decreases over lifetime
//   4. Instance packing — GPU buffer layout & count
//   5. Render — instanced draw via Null backend

#include "rendering/ParticleSystem.h"
#include "rhi/null/NullBackend.h"

#include <cmath>
#include <cstdio>

static int gPass = 0, gFail = 0;
#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        if (cond) {                                                         \
            ++gPass;                                                        \
        } else {                                                            \
            ++gFail;                                                        \
            std::printf("FAIL: %s\n", msg);                                 \
        }                                                                   \
    } while (0)

int main() {
    using namespace fm;
    using namespace fm::nullrhi;

    // ==================================================================
    // Group 1: Spawn
    // ==================================================================
    {
        ParticleSystem ps(16);
        CHECK(ps.maxParticles() == 16, "max particles configured");
        CHECK(ps.aliveCount() == 0, "initially empty");

        // Single spawn.
        Particle* p = ps.spawn();
        CHECK(p != nullptr, "spawn returns particle");
        CHECK(ps.aliveCount() == 1, "alive count after spawn");
        CHECK(p->alive, "spawned particle is alive");
        CHECK(p->life > 0.0f && p->life <= p->maxLife,
              "spawned particle has positive life");

        // Burst spawn.
        int spawned = ps.spawnBurst(100);
        CHECK(spawned == 15, "burst capped by pool (16 total)");
        CHECK(ps.aliveCount() == 16, "alive count capped at max");

        // Pool full.
        CHECK(ps.spawn() == nullptr, "spawn returns null when full");
    }

    // ==================================================================
    // Group 2: Simulation — gravity, drag, lifetime, culling
    // ==================================================================
    {
        ParticleSystem ps(8);
        ps.config.gravity = Vec3(0.0f, -9.81f, 0.0f);
        ps.config.drag = 0.0f;
        ps.config.lifetime = 2.0f;
        ps.config.lifetimeJitter = 0.0f;
        ps.config.baseVelocity = Vec3(0.0f, 0.0f, 0.0f);
        ps.spawnBurst(1);

        Particle* p = const_cast<Particle*>(&ps.particles()[0]);
        Vec3 startPos = p->position;
        float startLife = p->life;

        // Step 1 second with gravity — velocity gains downward.
        ps.update(1.0f);
        CHECK(p->velocity.y < -5.0f, "gravity accelerates velocity downward");
        CHECK(p->position.y < startPos.y, "position moves down under gravity");
        CHECK(p->life < startLife, "life decreases over time");

        // Step past lifetime — particle dies.
        ps.update(2.0f);
        CHECK(ps.aliveCount() == 0, "particle dies when life runs out");
    }

    // ==================================================================
    // Group 3: Size shrink
    // ==================================================================
    {
        ParticleSystem ps(4);
        ps.config.lifetime = 2.0f;
        ps.config.lifetimeJitter = 0.0f;
        ps.config.size = 1.0f;
        ps.config.sizeShrink = 0.5f;
        ps.config.gravity = Vec3(0, 0, 0);
        ps.spawnBurst(1);
        Particle* p = const_cast<Particle*>(&ps.particles()[0]);
        CHECK(std::abs(p->size - 1.0f) < 1e-4f, "initial size is full");

        // Halfway through life — size should shrink by half of shrink.
        ps.update(1.0f);
        CHECK(std::abs(p->size - 0.75f) < 0.05f,
              "size shrinks halfway through life");
    }

    // ==================================================================
    // Group 4: Instance packing
    // ==================================================================
    {
        ParticleSystem ps(8);
        ps.config.lifetime = 100.0f;
        ps.config.gravity = Vec3(0, 0, 0);
        ps.spawnBurst(4);

        NullBackend backend;
        RHIBuffer* buf = nullptr;
        std::uint32_t count = ps.packInstances(backend, &buf);
        CHECK(count == 4, "packs all alive particles");
        CHECK(buf != nullptr, "instance buffer created");

        if (buf) {
            float* data = static_cast<float*>(buf->map());
            CHECK(data != nullptr, "instance buffer mappable");
            if (data) {
                // First instance: 8 floats (pos3 + color4 + size).
                CHECK(data[0] == ps.particles()[0].position.x,
                      "instance[0] position.x");
                CHECK(data[3] == ps.particles()[0].color.x,
                      "instance[0] color.x");
                CHECK(data[7] == ps.particles()[0].size,
                      "instance[0] size");
            }
            buf->unmap();
            delete buf;
        }

        // Packing with no particles returns 0.
        ps.clear();
        buf = nullptr;
        count = ps.packInstances(backend, &buf);
        CHECK(count == 0 && buf == nullptr, "empty pack returns 0");
    }

    // ==================================================================
    // Group 5: Render — instanced draw via Null backend
    // ==================================================================
    {
        ParticleSystem ps(8);
        ps.config.lifetime = 100.0f;
        ps.config.gravity = Vec3(0, 0, 0);
        ps.spawnBurst(3);

        NullBackend backend;
        auto pipeline = backend.createPipeline();
        auto cmd = backend.createCommandList();
        auto nullCmd = dynamic_cast<NullCommandList*>(cmd.get());
        int drawsBefore = nullCmd ? nullCmd->draws.size() : 0;

        // quadVertexCount = 4 (a quad), 3 instances.
        std::uint32_t drawn = ps.render(backend, *cmd, pipeline.get(), 4);
        CHECK(drawn == 3, "render draws 3 instances");
        CHECK(nullCmd && nullCmd->draws.size() > drawsBefore,
              "render issues a draw call");
        if (nullCmd && nullCmd->draws.size() > drawsBefore) {
            const NullCommandList::DrawRecord& rec = nullCmd->draws.back();
            CHECK(!rec.indexed, "particle draw is non-indexed instanced");
            CHECK(rec.count == 4, "particle draw vertex count = quad");
            CHECK(rec.instanceCount == 3, "particle draw instance count");
        }

        // Empty system draws nothing.
        ps.clear();
        drawn = ps.render(backend, *cmd, pipeline.get(), 4);
        CHECK(drawn == 0, "empty system draws nothing");
    }

    std::printf("\n==== particle_test: %d checks, %d failed ====\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
