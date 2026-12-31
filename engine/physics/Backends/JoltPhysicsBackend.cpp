// FM Engine — Jolt Physics backend "jolt" (see JoltPhysicsBackend.h)
#include "physics/Backends/JoltPhysicsBackend.h"

#if defined(FM_ENABLE_JOLT) && FM_ENABLE_JOLT

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/IssueReporting.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#if !defined(__wasi__) && !defined(__EMSCRIPTEN__)
#include <Jolt/Core/JobSystemThreadPool.h>
#include <thread>
#endif

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fm::physics {

namespace {

#define FM_JOLT_STR2(x) #x
#define FM_JOLT_STR(x) FM_JOLT_STR2(x)
constexpr const char* kJoltVersion = FM_JOLT_STR(JPH_VERSION_MAJOR) "." FM_JOLT_STR(JPH_VERSION_MINOR) "." FM_JOLT_STR(JPH_VERSION_PATCH);

constexpr JPH::ObjectLayer kLayerStatic = 0;
constexpr JPH::ObjectLayer kLayerMoving = 1;
constexpr JPH::uint kNumObjectLayers = 2;
constexpr JPH::uint kNumBroadPhaseLayers = 2;

// Jolt's diagnostics (e.g. a define mismatch between FM and the Jolt library)
// go to stderr, which reaches the browser console on the Web.
void joltTrace(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::fputs("[jolt] ", stderr);
    std::vfprintf(stderr, fmt, args);
    std::fputc('\n', stderr);
    va_end(args);
}

// Jolt's allocator, factory and type registry are process-wide. They are set
// up once and kept for the lifetime of the process, because several worlds
// may be alive (editor + preview) and re-registering is not supported while
// one exists.
void joltGlobalInit() {
    static bool done = false;
    if (done) return;
    done = true;
    JPH::RegisterDefaultAllocator();
    JPH::Trace = joltTrace;
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
}

// Material combining: FM's own solver uses min(a, b) for friction and for
// restitution (Physics.h). Jolt defaults to sqrt(a*b) friction and max(a, b)
// restitution. FM uses min for both on Jolt too, so switching a project's
// backend does not change how its materials behave (a bouncy floor does not
// make every box bounce).
float combineMinFriction(const JPH::Body& a, const JPH::SubShapeID&, const JPH::Body& b, const JPH::SubShapeID&) {
    return std::min(a.GetFriction(), b.GetFriction());
}
float combineMinRestitution(const JPH::Body& a, const JPH::SubShapeID&, const JPH::Body& b, const JPH::SubShapeID&) {
    return std::min(a.GetRestitution(), b.GetRestitution());
}

inline JPH::Vec3 toJ(const fm::Vec3& v) { return JPH::Vec3(v.x, v.y, v.z); }
inline JPH::RVec3 toJR(const fm::Vec3& v) { return JPH::RVec3(v.x, v.y, v.z); }
inline JPH::Quat toJ(const fm::Quat& q) {
    // Jolt requires a normalised quaternion; fall back to identity for zero/NaN.
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(n > 1e-6f) || !std::isfinite(n)) return JPH::Quat::sIdentity();
    return JPH::Quat(q.x / n, q.y / n, q.z / n, q.w / n);
}
inline fm::Vec3 fromJ(JPH::Vec3Arg v) { return fm::Vec3(v.GetX(), v.GetY(), v.GetZ()); }
#ifdef JPH_DOUBLE_PRECISION
inline fm::Vec3 fromJ(JPH::RVec3Arg v) { return fm::Vec3(float(v.GetX()), float(v.GetY()), float(v.GetZ())); }
#endif
inline fm::Quat fromJ(JPH::QuatArg q) { return fm::Quat(q.GetX(), q.GetY(), q.GetZ(), q.GetW()); }
inline bool finite3(const fm::Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Touching pairs, kept from OnContactAdded until OnContactRemoved. Jolt keeps
// contacts while both bodies sleep and does not call OnContactRemoved for them.
// A sleeping box on the floor therefore stays "touching", as it should.
class ContactTracker final : public JPH::ContactListener {
public:
    void OnContactAdded(const JPH::Body& b1, const JPH::Body& b2, const JPH::ContactManifold&, JPH::ContactSettings&) override {
        add(b1.GetID(), b2.GetID());
    }
    void OnContactRemoved(const JPH::SubShapeIDPair& p) override {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = pairs_.find(key(p.GetBody1ID(), p.GetBody2ID()));
        if (it != pairs_.end() && --it->second <= 0) pairs_.erase(it);
    }
    void forget(JPH::BodyID id) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = pairs_.begin(); it != pairs_.end();)
            it = (it->first.first == id.GetIndexAndSequenceNumber() || it->first.second == id.GetIndexAndSequenceNumber()) ? pairs_.erase(it) : std::next(it);
    }
    template <class F> void forEach(F&& f) const {
        for (const auto& [k, n] : pairs_) f(JPH::BodyID(k.first), JPH::BodyID(k.second));
    }

private:
    using Key = std::pair<JPH::uint32, JPH::uint32>;
    static Key key(JPH::BodyID a, JPH::BodyID b) {
        const JPH::uint32 x = a.GetIndexAndSequenceNumber(), y = b.GetIndexAndSequenceNumber();
        return x < y ? Key{x, y} : Key{y, x};
    }
    void add(JPH::BodyID a, JPH::BodyID b) {
        std::lock_guard<std::mutex> lock(mutex_);
        ++pairs_[key(a, b)];
    }
    std::mutex mutex_;
    std::map<Key, int> pairs_;  // count = number of sub-shape pairs in contact
};

class JoltPhysicsBackend final : public PhysicsBackend {
public:
    JoltPhysicsBackend() : objectFilter_(kNumObjectLayers), bpInterface_(kNumObjectLayers, kNumBroadPhaseLayers) {
        objectFilter_.EnableCollision(kLayerStatic, kLayerMoving);
        objectFilter_.EnableCollision(kLayerMoving, kLayerMoving);
        bpInterface_.MapObjectToBroadPhaseLayer(kLayerStatic, JPH::BroadPhaseLayer(0));
        bpInterface_.MapObjectToBroadPhaseLayer(kLayerMoving, JPH::BroadPhaseLayer(1));
        // This table is computed from the two above when it is constructed, so it
        // must be built after they are configured (otherwise nothing collides).
        ovbFilter_ = std::make_unique<JPH::ObjectVsBroadPhaseLayerFilterTable>(bpInterface_, kNumBroadPhaseLayers, objectFilter_, kNumObjectLayers);
    }
    ~JoltPhysicsBackend() override {
        if (system_) {
            JPH::BodyInterface& bi = system_->GetBodyInterface();
            for (const auto& [fid, jid] : bodies_) { bi.RemoveBody(jid); bi.DestroyBody(jid); }
        }
        system_.reset();
        jobs_.reset();
        temp_.reset();
    }

    const char* id() const override { return "jolt"; }
    std::string displayName() const override { return std::string("Jolt Physics ") + kJoltVersion; }

    bool init(const WorldSettings& s, std::string& error) override {
        joltGlobalInit();
        const JPH::uint maxBodies = std::clamp<JPH::uint>(s.maxBodies, 16u, 65536u);
        // 8 MB arena; a step that needs more (very large scenes) falls back to
        // malloc instead of aborting.
        temp_ = std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(8u * 1024u * 1024u);
#if !defined(__wasi__) && !defined(__EMSCRIPTEN__)
        const int hw = int(std::thread::hardware_concurrency());
        jobs_ = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, std::clamp(hw - 1, 1, 4));
#else
        jobs_ = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
#endif
        system_ = std::make_unique<JPH::PhysicsSystem>();
        if (!system_) { error = "Jolt PhysicsSystem allocation failed"; return false; }
        system_->Init(maxBodies, 0, maxBodies, std::max<JPH::uint>(1024u, maxBodies / 2), bpInterface_, *ovbFilter_, objectFilter_);
        system_->SetContactListener(&contacts_);
        system_->SetCombineFriction(combineMinFriction);
        system_->SetCombineRestitution(combineMinRestitution);
        system_->SetGravity(toJ(s.gravity));
        return true;
    }

    void setGravity(const fm::Vec3& g) override { system_->SetGravity(toJ(g)); }
    fm::Vec3 gravity() const override { return fromJ(system_->GetGravity()); }

    BodyId createBody(const BodyDesc& d, std::string& error) override {
        if (!finite3(d.position)) { error = "body position is not finite"; return kInvalidBody; }
        JPH::ShapeSettings::ShapeResult shape = makeShape(d.shape);
        if (shape.HasError()) { error = std::string("Jolt shape: ") + shape.GetError().c_str(); return kInvalidBody; }
        const JPH::EMotionType mt = d.motion == MotionType::Static ? JPH::EMotionType::Static
                                  : d.motion == MotionType::Kinematic ? JPH::EMotionType::Kinematic
                                                                      : JPH::EMotionType::Dynamic;
        JPH::BodyCreationSettings bcs(shape.Get(), toJR(d.position), toJ(d.rotation), mt,
                                      mt == JPH::EMotionType::Static ? kLayerStatic : kLayerMoving);
        bcs.mFriction = std::max(0.0f, d.friction);
        bcs.mRestitution = std::clamp(d.restitution, 0.0f, 1.0f);
        bcs.mLinearDamping = std::max(0.0f, d.linearDamping);
        bcs.mAngularDamping = std::max(0.0f, d.angularDamping);
        if (mt == JPH::EMotionType::Dynamic) {
            bcs.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            bcs.mMassPropertiesOverride.mMass = (d.mass > 0.0f && std::isfinite(d.mass)) ? d.mass : 1.0f;
        }
        const BodyId fid = nextId_;
        bcs.mUserData = fid;
        JPH::BodyInterface& bi = system_->GetBodyInterface();
        const JPH::BodyID jid = bi.CreateAndAddBody(bcs, mt == JPH::EMotionType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
        if (jid.IsInvalid()) { error = "Jolt: body limit reached (" + std::to_string(system_->GetMaxBodies()) + ")"; return kInvalidBody; }
        ++nextId_;
        bodies_[fid] = jid;
        owners_[jid.GetIndexAndSequenceNumber()] = fid;
        return fid;
    }
    bool removeBody(BodyId id) override {
        auto it = bodies_.find(id);
        if (it == bodies_.end()) return false;
        JPH::BodyInterface& bi = system_->GetBodyInterface();
        contacts_.forget(it->second);
        owners_.erase(it->second.GetIndexAndSequenceNumber());
        bi.RemoveBody(it->second);
        bi.DestroyBody(it->second);
        bodies_.erase(it);
        return true;
    }
    bool hasBody(BodyId id) const override { return bodies_.count(id) != 0; }
    std::size_t bodyCount() const override { return bodies_.size(); }

    bool getState(BodyId id, BodyState& out) const override {
        const JPH::BodyID jid = find(id);
        if (jid.IsInvalid()) return false;
        JPH::BodyLockRead lock(system_->GetBodyLockInterface(), jid);
        if (!lock.Succeeded()) return false;
        const JPH::Body& b = lock.GetBody();
        out.position = fromJ(b.GetPosition());
        out.rotation = fromJ(b.GetRotation());
        out.linearVelocity = fromJ(b.GetLinearVelocity());
        out.angularVelocity = fromJ(b.GetAngularVelocity());
        out.motion = b.IsStatic() ? MotionType::Static : b.IsKinematic() ? MotionType::Kinematic : MotionType::Dynamic;
        out.sleeping = !b.IsStatic() && !b.IsActive();
        return true;
    }
    bool setTransform(BodyId id, const fm::Vec3& p, const fm::Quat& q, bool wake) override {
        const JPH::BodyID jid = find(id);
        if (jid.IsInvalid() || !finite3(p)) return false;
        system_->GetBodyInterface().SetPositionAndRotation(jid, toJR(p), toJ(q), wake ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
        return true;
    }
    bool setLinearVelocity(BodyId id, const fm::Vec3& v) override {
        const JPH::BodyID jid = find(id);
        if (jid.IsInvalid() || !finite3(v)) return false;
        JPH::BodyInterface& bi = system_->GetBodyInterface();
        if (bi.GetMotionType(jid) != JPH::EMotionType::Dynamic) return false;
        bi.SetLinearVelocity(jid, toJ(v));
        bi.ActivateBody(jid);
        return true;
    }
    bool addImpulse(BodyId id, const fm::Vec3& j) override {
        const JPH::BodyID jid = find(id);
        if (jid.IsInvalid() || !finite3(j)) return false;
        JPH::BodyInterface& bi = system_->GetBodyInterface();
        if (bi.GetMotionType(jid) != JPH::EMotionType::Dynamic) return false;
        bi.AddImpulse(jid, toJ(j));  // delta-v = impulse / mass; activates the body
        return true;
    }
    bool wake(BodyId id) override {
        const JPH::BodyID jid = find(id);
        if (jid.IsInvalid()) return false;
        system_->GetBodyInterface().ActivateBody(jid);
        return true;
    }

    void step(float dt, const ContactPairFn& onPair) override {
        if (!(dt > 0.0f) || !std::isfinite(dt)) return;
        system_->Update(dt, 1, temp_.get(), jobs_.get());
        if (!onPair) return;
        contacts_.forEach([&](JPH::BodyID a, JPH::BodyID b) {
            auto ia = owners_.find(a.GetIndexAndSequenceNumber());
            auto ib = owners_.find(b.GetIndexAndSequenceNumber());
            if (ia != owners_.end() && ib != owners_.end()) onPair(std::min(ia->second, ib->second), std::max(ia->second, ib->second));
        });
    }

    RayHit raycast(const fm::Vec3& origin, const fm::Vec3& direction, float maxDistance) const override {
        RayHit r;
        const float len = direction.length();
        if (!(len > 1e-8f) || !finite3(origin) || !finite3(direction)) return r;
        const float dist = std::min(std::isfinite(maxDistance) ? maxDistance : 1e5f, 1e5f);
        const fm::Vec3 dir = direction * (1.0f / len);
        JPH::RRayCast ray{toJR(origin), toJ(dir * dist)};
        JPH::RayCastResult hit;
        if (!system_->GetNarrowPhaseQuery().CastRay(ray, hit)) return r;
        auto owner = owners_.find(hit.mBodyID.GetIndexAndSequenceNumber());
        if (owner == owners_.end()) return r;
        r.hit = true;
        r.body = owner->second;
        r.distance = hit.mFraction * dist;
        r.point = origin + dir * r.distance;
        JPH::BodyLockRead lock(system_->GetBodyLockInterface(), hit.mBodyID);
        if (lock.Succeeded()) r.normal = fromJ(lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, toJR(r.point)));
        return r;
    }

private:
    JPH::BodyID find(BodyId id) const {
        auto it = bodies_.find(id);
        return it == bodies_.end() ? JPH::BodyID() : it->second;
    }
    static JPH::ShapeSettings::ShapeResult makeShape(const ShapeDesc& s) {
        auto pos = [](float v) { return std::isfinite(v) ? std::max(v, 1e-3f) : 0.5f; };
        switch (s.type) {
            case ShapeDesc::Type::Sphere:
                return JPH::SphereShapeSettings(pos(s.radius)).Create();
            case ShapeDesc::Type::Capsule:
                return JPH::CapsuleShapeSettings(pos(s.halfHeight), pos(s.radius)).Create();
            case ShapeDesc::Type::Cylinder: {
                const float hh = pos(s.halfHeight), r = pos(s.radius);
                return JPH::CylinderShapeSettings(hh, r, std::min(0.05f, 0.5f * std::min(hh, r))).Create();
            }
            case ShapeDesc::Type::Box:
            default: {
                const JPH::Vec3 he(pos(s.halfExtents.x), pos(s.halfExtents.y), pos(s.halfExtents.z));
                return JPH::BoxShapeSettings(he, std::min(0.05f, 0.5f * he.ReduceMin())).Create();
            }
        }
    }

    JPH::ObjectLayerPairFilterTable objectFilter_;
    JPH::BroadPhaseLayerInterfaceTable bpInterface_;
    std::unique_ptr<JPH::ObjectVsBroadPhaseLayerFilterTable> ovbFilter_;
    std::unique_ptr<JPH::TempAllocator> temp_;
    std::unique_ptr<JPH::JobSystem> jobs_;
    std::unique_ptr<JPH::PhysicsSystem> system_;
    ContactTracker contacts_;
    std::unordered_map<BodyId, JPH::BodyID> bodies_;
    std::unordered_map<JPH::uint32, BodyId> owners_;
    BodyId nextId_ = 1;
};

}  // namespace

std::unique_ptr<PhysicsBackend> createJoltPhysicsBackend() {
    joltGlobalInit();  // the backend's members allocate through Jolt's allocator
    return std::make_unique<JoltPhysicsBackend>();
}
const char* joltPhysicsVersion() { return kJoltVersion; }

}  // namespace fm::physics

#endif  // FM_ENABLE_JOLT
