#pragma once
#include "../ecs/Scene.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// FM Engine HierarchyEditor — scene hierarchy manipulation with undo/redo.
//
// Wraps the Scene API to provide editor-friendly operations:
//   - createNode(name, parent)        create an entity with a name and parent
//   - deleteNode(entity)              destroy an entity AND its subtree
//   - renameNode(entity, name)        change an entity's name
//   - reparentNode(entity, parent)    change hierarchy parent (cycle-safe,
//                                     optionally keeping the global transform)
//   - setTransform(entity, t)         edit a local transform
//   - editComponents(entity, label, fn)  edit data owned by the host (mesh,
//                                     physics, script... via HierarchyHooks)
//   - duplicateNode(entity)           copy a subtree (Godot Ctrl+D)
//
// Every mutating operation is a Scene::Command submitted through
// scene.executeCommand(), so undo/redo and the History panel
// (Scene::undoLabels) see them all.
//
// Stable handles: the EntityManager recycles slots with a new generation,
// so an entity recreated by undo gets a NEW handle. Earlier versions made
// "undo delete" a no-op for that reason. Now every command stores the
// handle it was given and resolves it through a shared HierarchyContext
// that records old-handle -> current-handle remaps, so delete, undo,
// redo, rename, reparent... chain correctly in any order (Godot's
// UndoRedo keeps the removed Node object alive for the same effect).
//
// HierarchyView builds the read-only tree for editor UIs.

namespace fm {

// Decomposes a T*R*S matrix (no shear) into a Transform.
inline Transform transformFromMatrix(const Mat4& m) {
    Transform t;
    t.position = Vec3(m.m[3][0], m.m[3][1], m.m[3][2]);
    Vec3 c0(m.m[0][0], m.m[0][1], m.m[0][2]);
    Vec3 c1(m.m[1][0], m.m[1][1], m.m[1][2]);
    Vec3 c2(m.m[2][0], m.m[2][1], m.m[2][2]);
    float sx = c0.length(), sy = c1.length(), sz = c2.length();
    // A mirrored basis (negative determinant) is expressed as a negative X.
    if (c0.dot(c1.cross(c2)) < 0.0f) sx = -sx;
    t.scale = Vec3(sx, sy, sz);
    if (std::fabs(sx) < 1e-8f || std::fabs(sy) < 1e-8f || std::fabs(sz) < 1e-8f) {
        t.rotation = Quat::identity();
        return t;
    }
    // Rotation matrix r[row][col] from the normalized columns.
    const float r00 = c0.x / sx, r10 = c0.y / sx, r20 = c0.z / sx;
    const float r01 = c1.x / sy, r11 = c1.y / sy, r21 = c1.z / sy;
    const float r02 = c2.x / sz, r12 = c2.y / sz, r22 = c2.z / sz;
    const float trace = r00 + r11 + r22;
    float qx, qy, qz, qw;
    if (trace > 0.0f) {
        float s = std::sqrt(trace + 1.0f) * 2.0f;
        qw = 0.25f * s; qx = (r21 - r12) / s; qy = (r02 - r20) / s; qz = (r10 - r01) / s;
    } else if (r00 > r11 && r00 > r22) {
        float s = std::sqrt(1.0f + r00 - r11 - r22) * 2.0f;
        qw = (r21 - r12) / s; qx = 0.25f * s; qy = (r01 + r10) / s; qz = (r02 + r20) / s;
    } else if (r11 > r22) {
        float s = std::sqrt(1.0f + r11 - r00 - r22) * 2.0f;
        qw = (r02 - r20) / s; qx = (r01 + r10) / s; qy = 0.25f * s; qz = (r12 + r21) / s;
    } else {
        float s = std::sqrt(1.0f + r22 - r00 - r11) * 2.0f;
        qw = (r10 - r01) / s; qx = (r02 + r20) / s; qy = (r12 + r21) / s; qz = 0.25f * s;
    }
    t.rotation = Quat(qx, qy, qz, qw).normalized();
    return t;
}

// Host data (components the Scene does not own: meshes, physics settings,
// scripts...) that must survive delete/undo/duplicate. All optional.
struct HierarchyHooks {
    // Serialize the host data of an entity (called before it is destroyed).
    std::function<std::string(const Entity&)> capture;
    // Put captured data back on a (re)created entity: undo of delete,
    // redo of create, component edits.
    std::function<void(const Entity&, const std::string&)> restore;
    // A COPY was made from captured data (duplicateNode). Hosts that keep
    // unique ids give the copy a fresh one here. Defaults to `restore`.
    std::function<void(const Entity&, const std::string&)> duplicate;
    // The entity is about to be destroyed; drop host data for it.
    std::function<void(const Entity&)> release;
};

// State shared by the editor and its commands.
class HierarchyContext {
public:
    explicit HierarchyContext(Scene* scene) : scene_(scene) {}

    Scene* scene() const { return scene_; }
    HierarchyHooks& hooks() { return hooks_; }

    // The current handle of an entity that may have been recreated.
    Entity resolve(const Entity& e) const {
        auto it = remap_.find(e);
        return it == remap_.end() ? e : it->second;
    }
    void remap(const Entity& from, const Entity& to) {
        if (from == to) return;
        for (auto& kv : remap_)
            if (kv.second == from) kv.second = to;
        remap_[from] = to;
    }

    std::vector<Entity> childrenOf(const Entity& parent) const {
        std::vector<Entity> out;
        if (!scene_) return out;
        scene_->forEachEntity([&](const Entity& e, const Transform&) {
            if (scene_->getHierarchy(e).parent == parent && e != parent) out.push_back(e);
        });
        return out;
    }
    // True if `node` is `ancestor` or lies below it.
    bool isSelfOrDescendant(const Entity& node, const Entity& ancestor) const {
        if (!scene_) return false;
        Entity cur = node;
        for (int guard = 0; guard < 4096 && cur.isValid() && scene_->isAlive(cur); ++guard) {
            if (cur == ancestor) return true;
            cur = scene_->getHierarchy(cur).parent;
        }
        return false;
    }

    struct NodeState {
        Entity handle;             // handle at capture time
        Entity parent;             // parent handle at capture time
        std::string name;
        Transform transform;
        std::string extra;         // HierarchyHooks::capture
    };
    // Pre-order (parents before children) snapshot of a subtree.
    std::vector<NodeState> captureSubtree(const Entity& root) const {
        std::vector<NodeState> out;
        if (!scene_ || !scene_->isAlive(root)) return out;
        std::vector<Entity> stack{root};
        std::unordered_set<Entity, EntityHash> seen;
        while (!stack.empty()) {
            Entity e = stack.back();
            stack.pop_back();
            if (!seen.insert(e).second) continue;
            NodeState n;
            n.handle = e;
            n.parent = scene_->getHierarchy(e).parent;
            n.name = scene_->getName(e);
            n.transform = scene_->getTransform(e);
            if (hooks_.capture) n.extra = hooks_.capture(e);
            out.push_back(std::move(n));
            std::vector<Entity> kids = childrenOf(e);
            for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
        }
        return out;
    }
    // Destroys a captured subtree (children first).
    void destroy(const std::vector<NodeState>& nodes) {
        for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
            Entity e = resolve(it->handle);
            if (!scene_->isAlive(e)) continue;
            if (hooks_.release) hooks_.release(e);
            scene_->destroyEntity(e);
        }
    }
    // Recreates a captured subtree; old handles are remapped to new ones.
    void recreate(const std::vector<NodeState>& nodes) {
        for (const NodeState& n : nodes) {
            Entity e = scene_->createEntity();
            remap(n.handle, e);
            scene_->getTransform(e) = n.transform;
            Entity p = resolve(n.parent);
            scene_->getHierarchy(e).parent = (p.isValid() && scene_->isAlive(p)) ? p : nullEntity;
            if (!n.name.empty()) scene_->setName(e, n.name);
            if (hooks_.restore) hooks_.restore(e, n.extra);
        }
    }

private:
    Scene* scene_;
    HierarchyHooks hooks_;
    std::unordered_map<Entity, Entity, EntityHash> remap_;
};

// ============================================================================
// Command implementations — each implements Scene::Command.
// ============================================================================

// CreateEntityCommand: the entity exists when the command is recorded.
// Undo destroys it (keeping a snapshot); redo recreates it from that.
class CreateEntityCommand : public Scene::Command {
public:
    CreateEntityCommand(std::shared_ptr<HierarchyContext> ctx, Entity entity,
                        std::string name, Entity parent)
        : ctx_(std::move(ctx)), entity_(entity), parent_(parent), name_(std::move(name)) {}

    void execute() override {
        Scene* s = ctx_->scene();
        Entity e = ctx_->resolve(entity_);
        if (!s->isAlive(e)) {
            if (!snapshot_.empty()) { ctx_->recreate(snapshot_); return; }
            e = s->createEntity();
            ctx_->remap(entity_, e);
        }
        if (!name_.empty()) s->setName(e, name_);
        Entity p = ctx_->resolve(parent_);
        if (p.isValid() && s->isAlive(p)) s->getHierarchy(e).parent = p;
    }
    void undo() override {
        Entity e = ctx_->resolve(entity_);
        if (!ctx_->scene()->isAlive(e)) return;
        snapshot_ = ctx_->captureSubtree(e);
        ctx_->destroy(snapshot_);
    }
    std::string label() const override { return "Create Node '" + name_ + "'"; }

private:
    std::shared_ptr<HierarchyContext> ctx_;
    Entity entity_, parent_;
    std::string name_;
    std::vector<HierarchyContext::NodeState> snapshot_;
};

// DeleteEntityCommand: destroys an entity and its subtree. Undo recreates
// them all (names, transforms, parents, host data); handles are remapped.
class DeleteEntityCommand : public Scene::Command {
public:
    DeleteEntityCommand(std::shared_ptr<HierarchyContext> ctx, Entity entity)
        : ctx_(std::move(ctx)), entity_(entity) {
        name_ = ctx_->scene()->getName(ctx_->resolve(entity));
    }
    void execute() override {
        Entity e = ctx_->resolve(entity_);
        if (!ctx_->scene()->isAlive(e)) return;
        snapshot_ = ctx_->captureSubtree(e);
        ctx_->destroy(snapshot_);
    }
    void undo() override { ctx_->recreate(snapshot_); }
    std::string label() const override {
        return snapshot_.size() > 1 ? "Delete Node '" + name_ + "' (+" + std::to_string(snapshot_.size() - 1) + ")"
                                    : "Delete Node '" + name_ + "'";
    }

private:
    std::shared_ptr<HierarchyContext> ctx_;
    Entity entity_;
    std::string name_;
    std::vector<HierarchyContext::NodeState> snapshot_;
};

// RenameEntityCommand: changes an entity's name. Undo restores the old one.
class RenameEntityCommand : public Scene::Command {
public:
    RenameEntityCommand(std::shared_ptr<HierarchyContext> ctx, Entity entity,
                        std::string oldName, std::string newName)
        : ctx_(std::move(ctx)), entity_(entity), oldName_(std::move(oldName)), newName_(std::move(newName)) {}

    void execute() override { apply(newName_, oldName_); }
    void undo() override { apply(oldName_, newName_); }
    std::string label() const override { return "Rename Node '" + oldName_ + "' to '" + newName_ + "'"; }

private:
    void apply(const std::string& to, const std::string& from) {
        Scene* s = ctx_->scene();
        Entity e = ctx_->resolve(entity_);
        if (!s->isAlive(e)) return;
        if (!to.empty()) s->setName(e, to);
        else if (s->getEntityByName(from) == e) s->removeName(from);
    }
    std::shared_ptr<HierarchyContext> ctx_;
    Entity entity_;
    std::string oldName_, newName_;
};

// ReparentEntityCommand: changes an entity's parent. With keepGlobal the
// local transform is recomputed so the node does not move on screen
// (Godot's editor reparent).
class ReparentEntityCommand : public Scene::Command {
public:
    ReparentEntityCommand(std::shared_ptr<HierarchyContext> ctx, Entity entity,
                          Entity oldParent, Entity newParent, bool keepGlobal = false)
        : ctx_(std::move(ctx)), entity_(entity), oldParent_(oldParent), newParent_(newParent),
          keepGlobal_(keepGlobal) {}

    void execute() override {
        Scene* s = ctx_->scene();
        Entity e = ctx_->resolve(entity_);
        if (!s->isAlive(e)) return;
        oldLocal_ = s->getTransform(e);
        Entity p = ctx_->resolve(newParent_);
        if (keepGlobal_) {
            Mat4 world = s->worldMatrix(e);
            Mat4 parentWorld = (p.isValid() && s->isAlive(p)) ? s->worldMatrix(p) : Mat4::identity();
            s->getTransform(e) = transformFromMatrix(parentWorld.inverse() * world);
        }
        s->getHierarchy(e).parent = (p.isValid() && s->isAlive(p)) ? p : nullEntity;
    }
    void undo() override {
        Scene* s = ctx_->scene();
        Entity e = ctx_->resolve(entity_);
        if (!s->isAlive(e)) return;
        Entity p = ctx_->resolve(oldParent_);
        s->getHierarchy(e).parent = (p.isValid() && s->isAlive(p)) ? p : nullEntity;
        if (keepGlobal_) s->getTransform(e) = oldLocal_;
    }
    std::string label() const override { return "Reparent Node"; }

private:
    std::shared_ptr<HierarchyContext> ctx_;
    Entity entity_, oldParent_, newParent_;
    bool keepGlobal_;
    Transform oldLocal_;
};

// TransformEntityCommand: before/after local transform.
class TransformEntityCommand : public Scene::Command {
public:
    TransformEntityCommand(std::shared_ptr<HierarchyContext> ctx, Entity entity, Transform before,
                           Transform after, std::string label)
        : ctx_(std::move(ctx)), entity_(entity), before_(before), after_(after), label_(std::move(label)) {}
    void execute() override { set(after_); }
    void undo() override { set(before_); }
    std::string label() const override { return label_; }

private:
    void set(const Transform& t) {
        Entity e = ctx_->resolve(entity_);
        if (ctx_->scene()->isAlive(e)) ctx_->scene()->getTransform(e) = t;
    }
    std::shared_ptr<HierarchyContext> ctx_;
    Entity entity_;
    Transform before_, after_;
    std::string label_;
};

// ComponentEditCommand: host data before/after (HierarchyHooks::restore).
class ComponentEditCommand : public Scene::Command {
public:
    ComponentEditCommand(std::shared_ptr<HierarchyContext> ctx, Entity entity, std::string before,
                         std::string after, std::string label)
        : ctx_(std::move(ctx)), entity_(entity), before_(std::move(before)), after_(std::move(after)),
          label_(std::move(label)) {}
    void execute() override { set(after_); }
    void undo() override { set(before_); }
    std::string label() const override { return label_; }

private:
    void set(const std::string& data) {
        Entity e = ctx_->resolve(entity_);
        if (ctx_->scene()->isAlive(e) && ctx_->hooks().restore) ctx_->hooks().restore(e, data);
    }
    std::shared_ptr<HierarchyContext> ctx_;
    Entity entity_;
    std::string before_, after_, label_;
};

// DuplicateEntityCommand: copies a subtree next to the original.
class DuplicateEntityCommand : public Scene::Command {
public:
    using NameFn = std::function<std::string(const std::string&)>;
    DuplicateEntityCommand(std::shared_ptr<HierarchyContext> ctx, Entity source, NameFn uniqueName)
        : ctx_(std::move(ctx)), source_(source), uniqueName_(std::move(uniqueName)) {}

    void execute() override {
        if (!copies_.empty()) { ctx_->recreate(copies_); return; }
        Scene* s = ctx_->scene();
        Entity src = ctx_->resolve(source_);
        if (!s->isAlive(src)) return;
        std::vector<HierarchyContext::NodeState> nodes = ctx_->captureSubtree(src);
        std::unordered_map<Entity, Entity, EntityHash> made;
        auto& hooks = ctx_->hooks();
        for (const auto& n : nodes) {
            Entity e = s->createEntity();
            made[n.handle] = e;
            s->getTransform(e) = n.transform;
            auto it = made.find(n.parent);
            Entity p = n.handle == src ? n.parent : (it != made.end() ? it->second : nullEntity);
            s->getHierarchy(e).parent = (p.isValid() && s->isAlive(p)) ? p : nullEntity;
            const std::string name = uniqueName_ ? uniqueName_(n.name.empty() ? "Node" : n.name) : n.name;
            if (!name.empty()) s->setName(e, name);
            if (hooks.duplicate) hooks.duplicate(e, n.extra);
            else if (hooks.restore) hooks.restore(e, n.extra);
            if (n.handle == src) root_ = e;
        }
    }
    void undo() override {
        Entity r = ctx_->resolve(root_);
        if (!ctx_->scene()->isAlive(r)) return;
        copies_ = ctx_->captureSubtree(r);
        ctx_->destroy(copies_);
    }
    std::string label() const override { return "Duplicate Node"; }
    Entity root() const { return ctx_->resolve(root_); }

private:
    std::shared_ptr<HierarchyContext> ctx_;
    Entity source_;
    NameFn uniqueName_;
    Entity root_;
    std::vector<HierarchyContext::NodeState> copies_;
};

// ============================================================================
// HierarchyEditor — mutating operations with undo/redo integration.
// ============================================================================
class HierarchyEditor {
public:
    explicit HierarchyEditor(Scene* scene)
        : scene_(scene), ctx_(std::make_shared<HierarchyContext>(scene)) {}

    // Host component hooks (see HierarchyHooks).
    void setHooks(HierarchyHooks hooks) { ctx_->hooks() = std::move(hooks); }
    const std::shared_ptr<HierarchyContext>& context() const { return ctx_; }

    // Current handle of an entity that may have been recreated by undo.
    Entity resolve(const Entity& e) const { return ctx_->resolve(e); }
    std::vector<Entity> children(const Entity& e) const { return ctx_->childrenOf(ctx_->resolve(e)); }

    // ---- Create a node ----
    Entity createNode(const std::string& name,
                      const Entity& parent = nullEntity) {
        if (!scene_) return nullEntity;
        Entity p = ctx_->resolve(parent);
        Entity e = scene_->createEntity();
        scene_->getTransform(e).position = Vec3{0.0f, 0.0f, 0.0f};
        if (!name.empty()) scene_->setName(e, name);
        if (p.isValid() && scene_->isAlive(p)) scene_->getHierarchy(e).parent = p;
        scene_->executeCommand(std::make_unique<CreateEntityCommand>(ctx_, e, name, p));
        return e;
    }

    // ---- Delete a node (and its subtree) ----
    bool deleteNode(const Entity& entity) {
        if (!scene_) return false;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e)) return false;
        scene_->executeCommand(std::make_unique<DeleteEntityCommand>(ctx_, e));
        return true;
    }

    // ---- Rename a node ----
    bool renameNode(const Entity& entity, const std::string& newName) {
        if (!scene_) return false;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e) || newName.empty()) return false;
        std::string oldName = scene_->getName(e);
        if (oldName == newName) return false;
        scene_->executeCommand(std::make_unique<RenameEntityCommand>(ctx_, e, oldName, newName));
        return true;
    }

    // ---- Reparent a node ----
    // Refuses to parent a node under itself or its own subtree. An invalid
    // `newParent` makes it a root. keepGlobalTransform keeps it in place.
    bool reparentNode(const Entity& entity, const Entity& newParent, bool keepGlobalTransform = false) {
        if (!scene_) return false;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e)) return false;
        Entity p = ctx_->resolve(newParent);
        if (p.isValid() && (!scene_->isAlive(p) || ctx_->isSelfOrDescendant(p, e))) return false;
        Entity oldParent = scene_->getHierarchy(e).parent;
        if (oldParent == p) return false;
        scene_->executeCommand(std::make_unique<ReparentEntityCommand>(ctx_, e, oldParent, p, keepGlobalTransform));
        return true;
    }

    // ---- Transform ----
    bool setTransform(const Entity& entity, const Transform& t, const std::string& label = "Transform Node") {
        if (!scene_) return false;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e)) return false;
        scene_->executeCommand(std::make_unique<TransformEntityCommand>(ctx_, e, scene_->getTransform(e), t, label));
        return true;
    }
    // Records a transform change that was already applied (gizmo drags
    // update the transform live, then commit once).
    bool commitTransform(const Entity& entity, const Transform& before, const std::string& label) {
        if (!scene_) return false;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e)) return false;
        scene_->executeCommand(std::make_unique<TransformEntityCommand>(ctx_, e, before, scene_->getTransform(e), label));
        return true;
    }

    // ---- Host components ----
    // Runs `mutate` and records the host data before/after (via the
    // capture/restore hooks) as one undoable step. No-op if unchanged.
    bool editComponents(const Entity& entity, const std::string& label, const std::function<void()>& mutate) {
        if (!scene_ || !ctx_->hooks().capture || !ctx_->hooks().restore) return false;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e)) return false;
        std::string before = ctx_->hooks().capture(e);
        mutate();
        std::string after = ctx_->hooks().capture(e);
        if (after == before) return false;
        scene_->executeCommand(std::make_unique<ComponentEditCommand>(ctx_, e, before, after, label));
        return true;
    }

    // ---- Duplicate ----
    Entity duplicateNode(const Entity& entity) {
        if (!scene_) return nullEntity;
        Entity e = ctx_->resolve(entity);
        if (!scene_->isAlive(e)) return nullEntity;
        auto cmd = std::make_unique<DuplicateEntityCommand>(
            ctx_, e, [this](const std::string& base) { return uniqueName(base); });
        auto* raw = cmd.get();
        scene_->executeCommand(std::move(cmd));
        return raw->root();
    }

    // Godot-style unique name: "Box" -> "Box2" -> "Box3" (the Scene keeps
    // one global name map, so names are unique scene-wide).
    std::string uniqueName(const std::string& base) const {
        std::string b = base.empty() ? std::string("Node") : base;
        if (!scene_ || !scene_->hasName(b)) return b;
        std::size_t end = b.size();
        while (end > 0 && std::isdigit(static_cast<unsigned char>(b[end - 1]))) --end;
        std::string stem = b.substr(0, end);
        if (stem.empty()) stem = b;
        int n = (end < b.size() && stem != b) ? std::atoi(b.c_str() + end) + 1 : 2;
        for (;; ++n) {
            std::string candidate = stem + std::to_string(n);
            if (!scene_->hasName(candidate)) return candidate;
        }
    }

    // ---- Undo / Redo ----
    void undo() {
        if (scene_) scene_->undo();
    }
    void redo() {
        if (scene_) scene_->redo();
    }
    bool canUndo() const { return scene_ && scene_->canUndo(); }
    bool canRedo() const { return scene_ && scene_->canRedo(); }

private:
    Scene* scene_;
    std::shared_ptr<HierarchyContext> ctx_;
};

// ============================================================================
// HierarchyView — read-only tree view of the scene hierarchy.
// ============================================================================
class HierarchyView {
public:
    explicit HierarchyView(const Scene* scene)
        : scene_(scene) {}

    struct TreeNode {
        Entity entity = nullEntity;
        std::string name;
        Vec3 position{0.0f, 0.0f, 0.0f};
        std::vector<TreeNode> children;
    };

    // Optional sibling order (e.g. a stable creation id). Default: the
    // Scene's iteration order.
    void setOrderKey(std::function<std::uint64_t(const Entity&)> key) { orderKey_ = std::move(key); }

    // Root nodes (no parent, or a dead parent) with their subtrees. Built
    // recursively from child lists, so any depth and any iteration order
    // work (the previous version moved nodes out of a map before their own
    // children were attached and lost grandchildren for some orders).
    std::vector<TreeNode> buildTree() const {
        std::vector<TreeNode> result;
        if (!scene_) return result;
        std::vector<Entity> all;
        scene_->forEachEntity([&](const Entity& e, const Transform&) { all.push_back(e); });
        if (orderKey_) {
            std::stable_sort(all.begin(), all.end(),
                             [&](const Entity& a, const Entity& b) { return orderKey_(a) < orderKey_(b); });
        }
        std::unordered_map<Entity, std::vector<Entity>, EntityHash> kids;
        std::vector<Entity> roots;
        for (const Entity& e : all) {
            Entity p = scene_->getHierarchy(e).parent;
            if (p.isValid() && p != e && scene_->isAlive(p)) kids[p].push_back(e);
            else roots.push_back(e);
        }
        std::unordered_set<Entity, EntityHash> visited;
        std::function<TreeNode(const Entity&)> make = [&](const Entity& e) {
            TreeNode n;
            n.entity = e;
            n.name = scene_->getName(e);
            n.position = scene_->getTransform(e).position;
            visited.insert(e);
            auto it = kids.find(e);
            if (it != kids.end())
                for (const Entity& c : it->second)
                    if (!visited.count(c)) n.children.push_back(make(c));
            return n;
        };
        for (const Entity& r : roots) result.push_back(make(r));
        // Parent cycles have no root; show each cycle once at the top.
        for (const Entity& e : all)
            if (!visited.count(e)) result.push_back(make(e));
        return result;
    }

    struct FlatEntry {
        Entity entity = nullEntity;
        std::string name;
        int depth = 0;
        Vec3 position{0.0f, 0.0f, 0.0f};
    };

    std::vector<FlatEntry> flatList() const {
        std::vector<FlatEntry> result;
        std::function<void(const TreeNode&, int)> visit = [&](const TreeNode& node, int depth) {
            result.push_back({node.entity, node.name, depth, node.position});
            for (const auto& child : node.children) visit(child, depth + 1);
        };
        for (const auto& root : buildTree()) visit(root, 0);
        return result;
    }

    size_t treeSize() const { return flatList().size(); }

    int treeDepth() const {
        int maxDepth = 0;
        for (const auto& e : flatList()) maxDepth = std::max(maxDepth, e.depth);
        return maxDepth;
    }

private:
    const Scene* scene_;
    std::function<std::uint64_t(const Entity&)> orderKey_;
};

} // namespace fm
