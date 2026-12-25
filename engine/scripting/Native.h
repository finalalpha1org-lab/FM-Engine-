// ============================================================================
// FM Engine — FM Native: C++ Gameplay Scripting API (Step 22)
// ----------------------------------------------------------------------------
// The foundation scripting layer. Three types:
//
//   GameComponent — base class for gameplay behavior. Lifecycle hooks:
//                   onStart, onUpdate (per frame), onFixedUpdate (per
//                   physics step), onDestroy.
//   GameObject    — wraps an ECS entity + its components + optional physics
//                   body. Transform access, component add/get, force/velocity.
//   GameScene     — owns a Scene + PhysicsWorld + the ECS<->Physics bridge.
//                   Creates/destroys objects, drives the component lifecycle,
//                   runs physics, and manages named-node lookup.
//
// This is the "direct C++" scripting path: full type safety, zero runtime
// overhead, full IDE/debugger support. FM Script and FM Flow both compile
// down to calls against this API.
//
// Ownership rules (no leaks):
//   * GameScene owns all GameObjects (unique_ptr in a deque — stable
//     addresses, no vector reallocation invalidates pointers).
//   * Each GameObject owns its components (unique_ptr in a map keyed by
//     type_index — automatic cleanup in ~GameObject).
//   * Physics bodies are owned by PhysicsWorld; GameObject stores only the
//     body id and the scene owns the bridge.
// ============================================================================
#pragma once

#include <ecs/Entity.h>
#include <ecs/Scene.h>
#include <ecs/Transform.h>
#include <physics/Physics.h>
#include <physics/PhysicsScene.h>
#include <core/Math.h>
#include <audio/Audio.h>

#include <deque>
#include <memory>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace fm {

class GameScene;
class GameObject;

// ============================================================================
// GameComponent — base class for gameplay behavior
// ============================================================================
class GameComponent {
public:
    virtual ~GameComponent() = default;

    // onStart — called once when the object is added to the scene and the
    // scene starts. Use this for setup (spawn entities, init state).
    virtual void onStart(GameScene& scene) {}

    // onUpdate — called every frame with the frame delta time. For
    // frame-rate-dependent logic (camera, UI, non-physics movement).
    virtual void onUpdate(GameScene& scene, float dt) {}

    // onFixedUpdate — called every fixed step with the fixed delta time.
    // For physics-dependent logic. Physics runs before this callback.
    virtual void onFixedUpdate(GameScene& scene, float dt) {}

    // onDestroy — called when the object is being destroyed. Use this for
    // cleanup (remove events, release resources). Components are destroyed
    // after this call.
    virtual void onDestroy(GameScene& scene) {}

    // onCollision — called when this component's owner collides with
    // another body. bodyId is the other body's ID.
    virtual void onCollision(GameScene& scene, uint32_t bodyId) {}

    // onActivate/onDeactivate — called when the scene is paused/resumed.
    virtual void onActivate(GameScene& scene) {}
    virtual void onDeactivate(GameScene& scene) {}

    GameObject* owner() const { return owner_; }
    void setOwner(GameObject* owner) { owner_ = owner; }

private:
    GameObject* owner_ = nullptr;
};

// ============================================================================
// GameObject — wraps an ECS entity + components + optional physics body
// ============================================================================
class GameObject {
public:
    GameObject(GameScene* scene, Entity entity, std::string name)
        : scene_(scene), entity_(entity), name_(std::move(name)) {}
    ~GameObject() {
        // Detach components from this object so their owner pointers don't
        // dangle. Components are then destroyed by the unique_ptr map.
        for (auto& [ti, comp] : components_) {
            comp->setOwner(nullptr);
        }
    }

    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;

    Entity entity() const { return entity_; }
    GameScene* scene() const { return scene_; }
    const std::string& name() const { return name_; }
    void setName(const std::string& n) { name_ = n; }

    // ---- Transform (reads/writes the Scene's Transform component) ----
    Vec3 position() const;
    Quat rotation() const;
    Vec3 scale() const;
    void setPosition(const Vec3& p);
    void setRotation(const Quat& r);
    void setScale(const Vec3& s);

    // ---- Physics (only if a body was created) ----
    bool hasPhysics() const { return bodyId_ != 0; }
    uint32_t bodyId() const { return bodyId_; }

    void setVelocity(const Vec3& v);
    Vec3 velocity() const;
    void applyForce(const Vec3& f);
    void applyImpulse(const Vec3& imp);

    // ---- Component management ----
    template <typename T>
    T* addComponent() {
        static_assert(std::is_base_of<GameComponent, T>::value,
                      "T must derive from GameComponent");
        auto it = components_.find(std::type_index(typeid(T)));
        if (it != components_.end())
            return static_cast<T*>(it->second.get());
        auto comp = std::make_unique<T>();
        comp->setOwner(this);
        T* raw = comp.get();
        components_[std::type_index(typeid(T))] = std::move(comp);
        return raw;
    }

    template <typename T>
    T* getComponent() {
        auto it = components_.find(std::type_index(typeid(T)));
        return it != components_.end() ? static_cast<T*>(it->second.get()) : nullptr;
    }
    template <typename T>
    const T* getComponent() const {
        auto it = components_.find(std::type_index(typeid(T)));
        return it != components_.end() ? static_cast<const T*>(it->second.get()) : nullptr;
    }

    bool hasComponent(std::type_index ti) const {
        return components_.find(ti) != components_.end();
    }
    std::size_t componentCount() const { return components_.size(); }

    // Script binding: associate an FM Script or FM Flow graph with this
    // object. The script/flow system drives the object's behavior.
    void setScript(const std::string& name) { scriptName_ = name; }
    const std::string& script() const { return scriptName_; }

    // Internal: iterate all components (for lifecycle dispatch).
    void forEachComponent(const std::function<void(GameComponent&)>& fn) {
        for (auto& [ti, comp] : components_) fn(*comp);
    }

private:
    GameScene* scene_;
    Entity entity_;
    std::string name_;
    uint32_t bodyId_ = 0;
    std::string scriptName_;
    std::unordered_map<std::type_index, std::unique_ptr<GameComponent>> components_;

    friend class GameScene;
};

// ============================================================================
// GameScene — owns Scene + PhysicsWorld + bridge, drives the lifecycle
// ============================================================================
class GameScene {
public:
    explicit GameScene(Vec3 gravity = Vec3(0.0f, -9.81f, 0.0f))
        : scene_(), physics_(gravity), bridge_(physics_, scene_) {}

    Scene& scene() { return scene_; }
    const Scene& scene() const { return scene_; }
    PhysicsWorld& physics() { return physics_; }
    const PhysicsWorld& physics() const { return physics_; }
    PhysicsScene& bridge() { return bridge_; }

    // ---- Object lifecycle ----
    // Create a GameObject (entity + Transform + Hierarchy, no physics body).
    GameObject* createGameObject(const std::string& name = "") {
        Entity e = scene_.createEntity();
        auto obj = std::make_unique<GameObject>(this, e, name);
        GameObject* raw = obj.get();
        // Register in name map (if named) and the object list.
        if (!name.empty()) nameToObject_[name] = raw;
        objects_.push_back(std::move(obj));
        return raw;
    }

    // Create a GameObject with a physics body.
    GameObject* createPhysicsObject(const std::string& name,
                                    const Collider& collider, float mass = 1.0f,
                                    bool isStatic = false) {
        GameObject* obj = createGameObject(name);
        uint32_t bodyId = bridge_.createBody(obj->entity_, collider, mass, isStatic);
        obj->bodyId_ = bodyId;
        return obj;
    }

    // Destroy a GameObject: calls onDestroy on all components, removes the
    // physics body (if any), removes the entity, and cleans up mappings.
    void destroy(GameObject* obj) {
        if (!obj) return;
        // Call onDestroy on all components.
        obj->forEachComponent([this](GameComponent& c) { c.onDestroy(*this); });
        // Remove physics body + mapping.
        if (obj->bodyId_) {
            bridge_.removeBody(obj->entity_);
            obj->bodyId_ = 0;
        }
        // Remove from name map.
        if (!obj->name().empty()) {
            auto it = nameToObject_.find(obj->name());
            if (it != nameToObject_.end() && it->second == obj)
                nameToObject_.erase(it);
        }
        // Destroy the entity (removes Transform + Hierarchy).
        scene_.destroyEntity(obj->entity_);
        // Remove from the object list (swap-remove from the deque by
        // finding the index). deque is stable for pointers, but we need
        // to actually remove the unique_ptr to free the object.
        for (auto it = objects_.begin(); it != objects_.end(); ++it) {
            if (it->get() == obj) {
                objects_.erase(it);
                break;
            }
        }
    }

    // Destroy by name (returns false if not found).
    bool destroyByName(const std::string& name) {
        auto it = nameToObject_.find(name);
        if (it == nameToObject_.end()) return false;
        destroy(it->second);
        return true;
    }

    // ---- Named-node lookup (used by FM Script / FM Flow) ----
    GameObject* getNode(const std::string& name) {
        auto it = nameToObject_.find(name);
        return it == nameToObject_.end() ? nullptr : it->second;
    }

    // ---- Lifecycle driving ----
    // Call onStart on all components of all objects.
    void start() {
        started_ = true;
        for (auto& obj : objects_) {
            obj->forEachComponent([this](GameComponent& c) { c.onStart(*this); });
        }
    }

    // Counterpart of start(): marks the scene stopped. FM Script's `stop`
    // statement generates scene.stop(), which previously did not exist (the
    // generated C++ failed to compile).
    void stop() { started_ = false; }

    // Call onUpdate on all components + sync transforms from physics.
    void update(float dt) {
        for (auto& obj : objects_) {
            obj->forEachComponent([this, dt](GameComponent& c) { c.onUpdate(*this, dt); });
        }
        // Sync dynamic body transforms into ECS Transform components.
        bridge_.syncToTransforms();
    }

    // Step physics + call onFixedUpdate on all components.
    void fixedUpdate(float dt) {
        // Kinematic/static bodies follow their Transforms first.
        bridge_.syncFromTransforms();
        physics_.step(dt);
        for (auto& obj : objects_) {
            obj->forEachComponent([this, dt](GameComponent& c) { c.onFixedUpdate(*this, dt); });
        }
    }

    // ---- Audio (delegated to the engine's audio device) ----
    // Set by FMEngine so GameScene can play sounds. If not set, silent.
    void setAudioDevice(fm::AudioDevice* audio) { audio_ = audio; }
    fm::AudioDevice* audio() const { return audio_; }

    // Play a named sound clip. Currently uses the first clip registered
    // with that name (the real backend would load by name).
    void playSound(const std::string& name) {
        if (!audio_) return;
        // The clip registry is populated by the caller; here we just
        // trigger a source if a clip is registered. For v1, this is a
        // hook — the actual clip loading is done via the audio API.
        (void)name;
    }

    // ---- Accessors ----
    std::size_t objectCount() const { return objects_.size(); }
    bool isStarted() const { return started_; }
    const std::deque<std::unique_ptr<GameObject>>& objects() const { return objects_; }

private:
    Scene scene_;
    PhysicsWorld physics_;
    PhysicsScene bridge_;
    // deque<unique_ptr<GameObject>> — stable object addresses (the unique_ptr
    // moves on erase, but the GameObject itself is heap-allocated and its
    // address never changes).
    std::deque<std::unique_ptr<GameObject>> objects_;
    std::unordered_map<std::string, GameObject*> nameToObject_;
    fm::AudioDevice* audio_ = nullptr;
    bool started_ = false;
};

// ============================================================================
// GameObject method definitions (out-of-line; need GameScene complete)
// ============================================================================
inline Vec3 GameObject::position() const {
    return scene_->scene().getTransform(entity_).position;
}
inline Quat GameObject::rotation() const {
    return scene_->scene().getTransform(entity_).rotation;
}
inline Vec3 GameObject::scale() const {
    return scene_->scene().getTransform(entity_).scale;
}
inline void GameObject::setPosition(const Vec3& p) {
    scene_->scene().getTransform(entity_).position = p;
}
inline void GameObject::setRotation(const Quat& r) {
    scene_->scene().getTransform(entity_).rotation = r;
}
inline void GameObject::setScale(const Vec3& s) {
    scene_->scene().getTransform(entity_).scale = s;
}
inline void GameObject::setVelocity(const Vec3& v) {
    if (bodyId_) scene_->physics().body(bodyId_)->velocity = v;
}
inline Vec3 GameObject::velocity() const {
    if (bodyId_) return scene_->physics().body(bodyId_)->velocity;
    return Vec3(0, 0, 0);
}
inline void GameObject::applyForce(const Vec3& f) {
    if (bodyId_) scene_->physics().body(bodyId_)->force += f;
}
inline void GameObject::applyImpulse(const Vec3& imp) {
    if (!bodyId_) return;
    RigidBody* b = scene_->physics().body(bodyId_);
    b->velocity += imp * b->invMass;
}

} // namespace fm
