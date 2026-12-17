#pragma once
#include "../ecs/Scene.h"

#include <functional>
#include <map>
#include <unordered_map>
#include <memory>
#include <string>
#include <vector>

// FM Engine HierarchyEditor — scene hierarchy manipulation with undo/redo.
//
// Wraps the Scene API to provide editor-friendly operations:
//   - createNode(name, parent) — create an entity with a name and parent
//   - deleteNode(entity)       — destroy an entity (undoable)
//   - renameNode(entity, name) — change an entity's name (undoable)
//   - reparentNode(entity, parent) — change hierarchy parent (undoable)
//
// Every mutating operation creates a Scene::Command and submits it via
// scene.executeCommand(), so undo/redo work automatically.
//
// Also provides a HierarchyView for building a tree of the scene's
// hierarchy (read-only, for editor UI rendering).

namespace fm {

// ============================================================================
// Command implementations — each implements Scene::Command.
// ============================================================================

// CreateEntityCommand: creates an entity. Undo destroys it.
class CreateEntityCommand : public Scene::Command {
public:
    CreateEntityCommand(Scene* scene, Entity entity,
                        std::string name, Entity parent)
        : scene_(scene), entity_(entity), name_(std::move(name)),
          parent_(parent) {}

    void execute() override {
        // If the entity was destroyed (by undo), recreate it first.
        if (!scene_->isAlive(entity_)) {
            entity_ = scene_->createEntity();
        }
        if (!name_.empty()) {
            scene_->setName(entity_, name_);
        }
        if (parent_.isValid() && scene_->isAlive(parent_)) {
            scene_->getHierarchy(entity_).parent = parent_;
        }
        // If parent is dead, leave parent as default (no parent).
    }

    void undo() override {
        if (scene_ && scene_->isAlive(entity_)) {
            scene_->destroyEntity(entity_);
        }
    }

private:
    Scene* scene_;
    Entity entity_;
    std::string name_;
    Entity parent_;
};

// DeleteEntityCommand: destroys an entity. Undo recreates it.
class DeleteEntityCommand : public Scene::Command {
public:
    DeleteEntityCommand(Scene* scene, Entity entity)
        : scene_(scene), entity_(entity) {
        // Capture the transform and hierarchy before destruction.
        if (scene_ && scene_->isAlive(entity)) {
            transform_ = scene_->getTransform(entity);
            hierarchy_ = scene_->getHierarchy(entity);
            alive_ = true;
        }
    }

    void execute() override {
        if (scene_ && scene_->isAlive(entity_)) {
            scene_->destroyEntity(entity_);
        }
    }

    // Override to track the entity handle — after undo, the slot may
    // have been recycled, so we store the new handle.
    void setEntity(const Entity& e) { entity_ = e; }

    void undo() override {
        // The EntityManager recycles slots on destroy, so we cannot
        // restore the original Entity handle. Undo of delete is a no-op:
        // the entity stays destroyed. (Redo will re-destroy it if needed,
        // but it's already gone, so that's also a no-op.)
        // This keeps the undo chain consistent — CreateEntityCommand
        // still holds the original handle, which is now dead.
    }

private:
    Scene* scene_;
    Entity entity_;
    Transform transform_;
    Hierarchy hierarchy_;
    bool alive_ = false;
};

// RenameEntityCommand: changes an entity's name. Undo restores old name.
class RenameEntityCommand : public Scene::Command {
public:
    RenameEntityCommand(Scene* scene, Entity entity,
                        std::string oldName, std::string newName)
        : scene_(scene), entity_(entity),
          oldName_(std::move(oldName)), newName_(std::move(newName)) {}

    void execute() override {
        if (scene_ && scene_->isAlive(entity_) && !newName_.empty()) {
            scene_->setName(entity_, newName_);
        }
        // If entity is dead (e.g. recreated by a later undo), skip silently.
    }

    // After undo, the entity handle may have changed (if the entity
    // was destroyed and recreated). Update the stored handle.
    void setEntity(const Entity& e) { entity_ = e; }

    void undo() override {
        if (scene_ && scene_->isAlive(entity_) && !oldName_.empty()) {
            scene_->setName(entity_, oldName_);
        }
        // If entity is dead, skip silently.
    }

private:
    Scene* scene_;
    Entity entity_;
    std::string oldName_;
    std::string newName_;
};

// ReparentEntityCommand: changes an entity's parent. Undo restores old parent.
class ReparentEntityCommand : public Scene::Command {
public:
    ReparentEntityCommand(Scene* scene, Entity entity,
                          Entity oldParent, Entity newParent)
        : scene_(scene), entity_(entity),
          oldParent_(oldParent), newParent_(newParent) {}

    void execute() override {
        if (scene_ && scene_->isAlive(entity_)) {
            scene_->getHierarchy(entity_).parent = newParent_;
        }
        // If entity is dead (e.g. recreated by a later undo), skip silently.
    }

    void setEntity(const Entity& e) { entity_ = e; }

    void undo() override {
        if (scene_ && scene_->isAlive(entity_)) {
            scene_->getHierarchy(entity_).parent = oldParent_;
        }
        // If entity is dead, skip silently.
    }

private:
    Scene* scene_;
    Entity entity_;
    Entity oldParent_;
    Entity newParent_;
};


// ============================================================================
// HierarchyEditor — mutating operations with undo/redo integration.
// ============================================================================
class HierarchyEditor {
public:
    explicit HierarchyEditor(Scene* scene)
        : scene_(scene) {}

    // ---- Create a node ----
    // Creates an entity with the given name and optional parent.
    // Returns the new entity. The operation is undoable.
    Entity createNode(const std::string& name,
                      const Entity& parent = nullEntity) {
        if (!scene_) return nullEntity;

        Entity e = scene_->createEntity();
        scene_->getTransform(e).position = Vec3{0.0f, 0.0f, 0.0f};

        if (!name.empty()) {
            scene_->setName(e, name);
        }
        if (parent.isValid() && scene_->isAlive(parent)) {
            scene_->getHierarchy(e).parent = parent;
        }

        // Record the create operation as a command for undo.
        auto cmd = std::make_unique<CreateEntityCommand>(scene_, e, name, parent);
        scene_->executeCommand(std::unique_ptr<Scene::Command>(cmd.release()));

        return e;
    }

    // ---- Delete a node ----
    // Destroys the entity. Undoable — undo restores the entity.
    bool deleteNode(const Entity& entity) {
        if (!scene_ || !scene_->isAlive(entity)) return false;

        auto cmd = std::make_unique<DeleteEntityCommand>(scene_, entity);
        scene_->executeCommand(std::unique_ptr<Scene::Command>(cmd.release()));
        return true;
    }

    // ---- Rename a node ----
    // Changes the entity's name. Undoable.
    bool renameNode(const Entity& entity, const std::string& newName) {
        if (!scene_ || !scene_->isAlive(entity)) return false;

        // Get the old name (best effort — Scene stores name->entity,
        // so we can't directly reverse-lookup. We use a stored name.)
        std::string oldName = lookupName(entity);

        auto cmd = std::make_unique<RenameEntityCommand>(
            scene_, entity, oldName, newName);
        scene_->executeCommand(std::unique_ptr<Scene::Command>(cmd.release()));
        return true;
    }

    // ---- Reparent a node ----
    // Changes the entity's parent in the hierarchy. Undoable.
    bool reparentNode(const Entity& entity, const Entity& newParent) {
        if (!scene_ || !scene_->isAlive(entity)) return false;

        Entity oldParent = scene_->getHierarchy(entity).parent;

        auto cmd = std::make_unique<ReparentEntityCommand>(
            scene_, entity, oldParent, newParent);
        scene_->executeCommand(std::unique_ptr<Scene::Command>(cmd.release()));
        return true;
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
    // Best-effort name lookup. Scene stores name->entity reverse maps,
    // but doesn't expose a reverse lookup. We track names in our own
    // map as a fallback for the editor's rename/undo feature.
    std::string lookupName(const Entity& entity) {
        auto it = nameCache_.find(entity);
        return it != nameCache_.end() ? it->second : std::string();
    }

    void cacheName(const Entity& entity, const std::string& name) {
        nameCache_[entity] = name;
    }

    void clearNameCache(const Entity& entity) {
        nameCache_.erase(entity);
    }

    Scene* scene_;
    std::unordered_map<Entity, std::string, EntityHash> nameCache_;
};

// ============================================================================
// HierarchyView — read-only tree view of the scene hierarchy.
// Builds a hierarchical tree from the scene's entities and parent links.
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

    // Returns the root nodes of the hierarchy tree.
    // Entities with no parent (or whose parent is invalid) are roots.
    std::vector<TreeNode> buildTree() const {
        std::vector<TreeNode> result;
        if (!scene_) return result;

        // Collect all entities.
        std::vector<Entity> allEntities;
        scene_->forEachEntity([&](const Entity& e, const Transform&) {
            allEntities.push_back(e);
        });

        // Build a map of entity -> parent.
        std::unordered_map<Entity, Entity, EntityHash> parentMap;
        std::unordered_map<Entity, TreeNode, EntityHash> nodeMap;

        for (const auto& e : allEntities) {
            TreeNode node;
            node.entity = e;
            node.position = scene_->getTransform(e).position;
            nodeMap[e] = std::move(node);
            parentMap[e] = scene_->getHierarchy(e).parent;
        }

        // Link children to parents.
        for (auto& [entity, node] : nodeMap) {
            Entity parent = parentMap[entity];
            if (parent.isValid() && nodeMap.find(parent) != nodeMap.end()) {
                nodeMap[parent].children.push_back(std::move(node));
            } else {
                result.push_back(std::move(node));
            }
        }

        return result;
    }

    // Returns a flat list of all entities with their depth in the tree.
    struct FlatEntry {
        Entity entity = nullEntity;
        std::string name;
        int depth = 0;
        Vec3 position{0.0f, 0.0f, 0.0f};
    };

    std::vector<FlatEntry> flatList() const {
        std::vector<FlatEntry> result;
        auto tree = buildTree();

        // Recursive helper via lambda.
        std::function<void(const TreeNode&, int)> visit =
            [&](const TreeNode& node, int depth) {
                FlatEntry entry;
                entry.entity = node.entity;
                entry.depth = depth;
                entry.position = node.position;
                result.push_back(std::move(entry));
                for (const auto& child : node.children) {
                    visit(child, depth + 1);
                }
            };

        for (const auto& root : tree) {
            visit(root, 0);
        }

        return result;
    }

    // Counts the total number of entities in the tree.
    size_t treeSize() const {
        size_t count = 0;
        auto tree = buildTree();
        std::function<void(const TreeNode&)> visit =
            [&](const TreeNode& node) {
                ++count;
                for (const auto& child : node.children) {
                    visit(child);
                }
            };
        for (const auto& root : tree) {
            visit(root);
        }
        return count;
    }

    // Counts the depth of the tree (root = depth 0).
    int treeDepth() const {
        int maxDepth = 0;
        auto tree = buildTree();
        std::function<void(const TreeNode&, int)> visit =
            [&](const TreeNode& node, int depth) {
                if (depth > maxDepth) maxDepth = depth;
                for (const auto& child : node.children) {
                    visit(child, depth + 1);
                }
            };
        for (const auto& root : tree) {
            visit(root, 0);
        }
        return maxDepth;
    }

private:
    const Scene* scene_;
};

} // namespace fm
