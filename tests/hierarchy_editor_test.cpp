// FM Engine — Step 24e: HierarchyEditor test.
// Covers: createNode, deleteNode, renameNode, reparentNode,
// undo/redo, HierarchyView tree/flat/depth, undo-redo integration.

#include <editor/HierarchyEditor.h>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) ++gPass; else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

int main() {
    using namespace fm;

    // =====================================================================
    // 1. createNode — basic creation
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        CHECK(scene.entityCount() == 0, "hierarchy: empty scene");
        CHECK(!editor.canUndo(), "hierarchy: no undo initially");

        Entity root = editor.createNode("Root");
        CHECK(root.isValid(), "hierarchy: root created");
        CHECK(scene.entityCount() == 1, "hierarchy: scene has 1 entity");
        CHECK(editor.canUndo(), "hierarchy: can undo after create");
    }

    // =====================================================================
    // 2. createNode with parent
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity root = editor.createNode("Root");
        Entity child = editor.createNode("Child", root);
        Entity grandchild = editor.createNode("Grandchild", child);

        CHECK(scene.entityCount() == 3, "hierarchy: 3 entities with parents");

        // Verify hierarchy
        CHECK(scene.getHierarchy(child).parent == root, "hierarchy: child parent");
        CHECK(scene.getHierarchy(grandchild).parent == child, "hierarchy: grandchild parent");
    }

    // =====================================================================
    // 3. deleteNode + undo
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity e = editor.createNode("Temp");
        CHECK(scene.entityCount() == 1, "hierarchy: 1 entity before delete");

        CHECK(editor.deleteNode(e), "hierarchy: delete returns true");
        CHECK(scene.entityCount() == 0, "hierarchy: 0 entities after delete");
        CHECK(!scene.isAlive(e), "hierarchy: deleted entity not alive");

        editor.undo();
        CHECK(scene.entityCount() == 1, "hierarchy: undo of delete restores the entity");
        CHECK(scene.isAlive(editor.resolve(e)), "hierarchy: old handle resolves to the restored entity");
        CHECK(scene.getName(editor.resolve(e)) == "Temp", "hierarchy: restored name");
        CHECK(editor.canRedo(), "hierarchy: can redo after undo");

        editor.redo();
        CHECK(scene.entityCount() == 0, "hierarchy: redo re-deletes");
    }

    // =====================================================================
    // 4. deleteNode + undo preserves transform
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity e = editor.createNode("Positioned");
        scene.getTransform(e).position = Vec3{10.0f, 20.0f, 30.0f};

        editor.deleteNode(e);
        editor.undo();

        // After undo, the entity is back with its transform (under a new
        // handle; the editor resolves the old one).
        CHECK(scene.entityCount() == 1, "hierarchy: undo of delete restores");
        Entity back = editor.resolve(e);
        CHECK(back != e && scene.isAlive(back), "hierarchy: restored under a new handle");
        CHECK(scene.getTransform(back).position.y == 20.0f, "hierarchy: undo of delete preserves transform");
    }

    // =====================================================================
    // 5. renameNode + undo
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity e = editor.createNode("OldName");
        CHECK(editor.renameNode(e, "NewName"), "hierarchy: rename returns true");

        CHECK(scene.getName(e) == "NewName" && !scene.hasName("OldName"), "hierarchy: renamed, old name dropped");
        editor.undo();
        CHECK(scene.isAlive(e), "hierarchy: entity alive after rename undo");
        CHECK(scene.getName(e) == "OldName" && scene.getEntityByName("OldName") == e, "hierarchy: undo restores old name");

        editor.redo();
        CHECK(scene.isAlive(e), "hierarchy: entity alive after rename redo");
        CHECK(scene.getName(e) == "NewName", "hierarchy: redo renames again");
    }

    // =====================================================================
    // 6. reparentNode + undo
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity root1 = editor.createNode("Root1");
        Entity root2 = editor.createNode("Root2");
        Entity child = editor.createNode("Child", root1);

        CHECK(scene.getHierarchy(child).parent == root1, "hierarchy: child under root1");

        CHECK(editor.reparentNode(child, root2), "hierarchy: reparent returns true");
        CHECK(scene.getHierarchy(child).parent == root2, "hierarchy: child under root2");

        editor.undo();
        CHECK(scene.getHierarchy(child).parent == root1, "hierarchy: undo reparent");

        editor.redo();
        CHECK(scene.getHierarchy(child).parent == root2, "hierarchy: redo reparent");
    }

    // =====================================================================
    // 7. Multiple operations + undo chain
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity a = editor.createNode("A");
        Entity b = editor.createNode("B");
        Entity c = editor.createNode("C");

        CHECK(scene.entityCount() == 3, "hierarchy: 3 entities created");

        editor.deleteNode(c);
        CHECK(scene.entityCount() == 2, "hierarchy: deleted C");

        editor.undo();
        CHECK(scene.entityCount() == 3, "hierarchy: undo of delete restores C");

        editor.undo(); // undo create C (resolves the restored handle)
        CHECK(scene.entityCount() == 2, "hierarchy: undo removed C again");

        editor.undo(); // undo create B
        CHECK(scene.entityCount() == 1, "hierarchy: undo removed B");

        editor.undo(); // undo create A
        CHECK(scene.entityCount() == 0, "hierarchy: undo removed A");
        CHECK(!editor.canUndo(), "hierarchy: no more undo");
    }

    // =====================================================================
    // 8. Redo chain
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        editor.createNode("A");
        editor.createNode("B");
        editor.createNode("C");

        // Undo all
        editor.undo();
        editor.undo();
        editor.undo();
        CHECK(scene.entityCount() == 0, "hierarchy: all undone");

        // Redo all
        editor.redo();
        CHECK(scene.entityCount() == 1, "hierarchy: redo 1");
        editor.redo();
        CHECK(scene.entityCount() == 2, "hierarchy: redo 2");
        editor.redo();
        CHECK(scene.entityCount() == 3, "hierarchy: redo 3");
        CHECK(!editor.canRedo(), "hierarchy: no more redo");
    }

    // =====================================================================
    // 9. New operation after undo clears redo stack
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        editor.createNode("A");
        editor.createNode("B");
        editor.undo();
        CHECK(editor.canRedo(), "hierarchy: can redo before new op");

        editor.createNode("C");
        CHECK(!editor.canRedo(), "hierarchy: redo cleared after new op");
    }

    // =====================================================================
    // 10. deleteNode on already-dead entity
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity e = editor.createNode("Temp");
        editor.deleteNode(e);
        CHECK(!editor.deleteNode(e), "hierarchy: delete dead entity returns false");
    }

    // =====================================================================
    // 11. renameNode / reparentNode on dead entity
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);

        Entity e = editor.createNode("Temp");
        editor.deleteNode(e);
        CHECK(!editor.renameNode(e, "NewName"), "hierarchy: rename dead entity fails");
        CHECK(!editor.reparentNode(e, e), "hierarchy: reparent dead entity fails");
    }

    // =====================================================================
    // 12. createNode on null scene
    // =====================================================================
    {
        HierarchyEditor editor(nullptr);
        CHECK(!editor.createNode("Test").isValid(), "hierarchy: null scene create");
        CHECK(!editor.deleteNode(Entity{1, 1}), "hierarchy: null scene delete");
        CHECK(!editor.renameNode(Entity{1, 1}, "New"), "hierarchy: null scene rename");
        CHECK(!editor.reparentNode(Entity{1, 1}, Entity{2, 2}), "hierarchy: null scene reparent");
        CHECK(!editor.canUndo(), "hierarchy: null scene no undo");
        CHECK(!editor.canRedo(), "hierarchy: null scene no redo");
    }

    // =====================================================================
    // 13. HierarchyView — buildTree
    // =====================================================================
    {
        Scene scene;
        HierarchyView view(&scene);

        // Empty scene
        CHECK(view.buildTree().empty(), "hierarchy: empty tree");
        CHECK(view.treeSize() == 0, "hierarchy: empty tree size");
        CHECK(view.treeDepth() == 0, "hierarchy: empty tree depth");

        // Build a tree: root -> child -> grandchild
        Entity root = scene.createEntity();
        Entity child = scene.createEntity();
        Entity grandchild = scene.createEntity();

        scene.getHierarchy(child).parent = root;
        scene.getHierarchy(grandchild).parent = child;

        auto tree = view.buildTree();
        CHECK(tree.size() == 1, "hierarchy: tree has 1 root");
        CHECK(tree[0].entity == root, "hierarchy: root entity matches");
        CHECK(tree[0].children.size() == 1, "hierarchy: root has 1 child");
        CHECK(tree[0].children[0].entity == child, "hierarchy: child entity matches");
        CHECK(tree[0].children[0].children.size() == 1, "hierarchy: child has 1 grandchild");
        CHECK(tree[0].children[0].children[0].entity == grandchild,
              "hierarchy: grandchild entity matches");

        CHECK(view.treeSize() == 3, "hierarchy: tree size 3");
        CHECK(view.treeDepth() == 2, "hierarchy: tree depth 2");
    }

    // =====================================================================
    // 14. HierarchyView — multiple roots
    // =====================================================================
    {
        Scene scene;
        HierarchyView view(&scene);

        Entity r1 = scene.createEntity();
        Entity r2 = scene.createEntity();
        Entity c1 = scene.createEntity();
        Entity c2 = scene.createEntity();

        // c1 under r1, c2 under r2
        scene.getHierarchy(c1).parent = r1;
        scene.getHierarchy(c2).parent = r2;

        auto tree = view.buildTree();
        CHECK(tree.size() == 2, "hierarchy: 2 roots");
        CHECK(view.treeSize() == 4, "hierarchy: 4 total in tree");
        CHECK(view.treeDepth() == 1, "hierarchy: depth 1 with 2 roots");
    }

    // =====================================================================
    // 15. HierarchyView — flatList with depth
    // =====================================================================
    {
        Scene scene;
        HierarchyView view(&scene);

        Entity root = scene.createEntity();
        Entity child = scene.createEntity();
        Entity grandchild = scene.createEntity();
        scene.getHierarchy(child).parent = root;
        scene.getHierarchy(grandchild).parent = child;

        auto flat = view.flatList();
        CHECK(flat.size() == 3, "hierarchy: flat list size");
        CHECK(flat[0].entity == root, "hierarchy: flat root");
        CHECK(flat[0].depth == 0, "hierarchy: root depth 0");
        CHECK(flat[1].entity == child, "hierarchy: flat child");
        CHECK(flat[1].depth == 1, "hierarchy: child depth 1");
        CHECK(flat[2].entity == grandchild, "hierarchy: flat grandchild");
        CHECK(flat[2].depth == 2, "hierarchy: grandchild depth 2");
    }

    // =====================================================================
    // 16. HierarchyView — null scene
    // =====================================================================
    {
        HierarchyView view(nullptr);
        CHECK(view.buildTree().empty(), "hierarchy: null scene empty tree");
        CHECK(view.treeSize() == 0, "hierarchy: null scene tree size 0");
        CHECK(view.flatList().empty(), "hierarchy: null scene flat empty");
    }

    // =====================================================================
    // 17. Full workflow: create → reparent → rename → delete → undo chain
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);
        HierarchyView view(&scene);

        // Create a 3-level tree
        Entity root = editor.createNode("Root");
        Entity child = editor.createNode("Child", root);
        Entity grandchild = editor.createNode("Grandchild", child);

        CHECK(scene.entityCount() == 3, "hierarchy: workflow 3 entities");
        CHECK(view.treeDepth() == 2, "hierarchy: workflow depth 2");

        // Reparent grandchild to root
        editor.reparentNode(grandchild, root);
        CHECK(scene.getHierarchy(grandchild).parent == root, "hierarchy: workflow reparent");
        CHECK(view.treeDepth() == 1, "hierarchy: workflow depth 1 after reparent");

        // Rename child
        editor.renameNode(child, "RenamedChild");
        CHECK(scene.isAlive(child), "hierarchy: workflow rename alive");

        // Delete grandchild
        editor.deleteNode(grandchild);
        CHECK(scene.entityCount() == 2, "hierarchy: workflow 2 after delete");

        // Undo delete — grandchild comes back under root
        editor.undo();
        CHECK(scene.entityCount() == 3, "hierarchy: workflow 3 after undo delete");
        CHECK(scene.getHierarchy(editor.resolve(grandchild)).parent == root, "hierarchy: workflow restored parent");

        // Undo rename
        editor.undo();
        CHECK(scene.getName(child) == "Child", "hierarchy: workflow undo rename");

        // Undo reparent
        editor.undo();
        CHECK(scene.getHierarchy(editor.resolve(grandchild)).parent == child, "hierarchy: workflow undo reparent");

        // Undo create grandchild
        editor.undo();
        CHECK(scene.entityCount() == 2, "hierarchy: workflow 2 after undo create");

        // Undo create child
        editor.undo();
        CHECK(scene.entityCount() == 1, "hierarchy: workflow 1 after undo create");

        // Undo create root
        editor.undo();
        CHECK(scene.entityCount() == 0, "hierarchy: workflow 0 after all undo");
        CHECK(!editor.canUndo(), "hierarchy: workflow no more undo");
    }

    // =====================================================================
    // 18. Subtree delete + undo, reparent cycle guard, keep-global reparent
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);
        Entity a = editor.createNode("A");
        Entity b = editor.createNode("B", a);
        Entity c = editor.createNode("C", b);
        scene.getTransform(a).position = Vec3{5.0f, 0.0f, 0.0f};
        scene.getTransform(b).position = Vec3{0.0f, 2.0f, 0.0f};
        CHECK(!editor.reparentNode(a, c), "hierarchy: cannot parent under own descendant");
        CHECK(!editor.reparentNode(a, a), "hierarchy: cannot parent to self");
        CHECK(editor.deleteNode(a) && scene.entityCount() == 0, "hierarchy: delete removes subtree");
        editor.undo();
        CHECK(scene.entityCount() == 3, "hierarchy: undo restores subtree");
        Entity a2 = editor.resolve(a), b2 = editor.resolve(b), c2 = editor.resolve(c);
        CHECK(scene.getHierarchy(b2).parent == a2 && scene.getHierarchy(c2).parent == b2, "hierarchy: subtree links");
        CHECK(scene.getName(c2) == "C", "hierarchy: subtree names");
        Mat4 w = scene.worldMatrix(b2);
        CHECK(w.m[3][0] == 5.0f && w.m[3][1] == 2.0f, "hierarchy: world matrix composes parents");
        CHECK(editor.reparentNode(b, nullEntity, true), "hierarchy: reparent to root keeping global");
        CHECK(scene.getTransform(b2).position.x == 5.0f && scene.getTransform(b2).position.y == 2.0f,
              "hierarchy: global transform kept");
        editor.undo();
        CHECK(scene.getHierarchy(b2).parent == a2 && scene.getTransform(b2).position.x == 0.0f,
              "hierarchy: undo restores parent and local transform");
    }

    // =====================================================================
    // 19. Transform / component edits, duplicate, unique names, labels
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);
        std::unordered_map<Entity, std::string, EntityHash> data;
        int fresh = 0;
        HierarchyHooks hooks;
        hooks.capture = [&](const Entity& e) { auto it = data.find(e); return it == data.end() ? std::string() : it->second; };
        hooks.restore = [&](const Entity& e, const std::string& d) { data[e] = d; };
        hooks.duplicate = [&](const Entity& e, const std::string& d) { data[e] = d + "#copy"; ++fresh; };
        hooks.release = [&](const Entity& e) { data.erase(e); };
        editor.setHooks(hooks);

        Entity box = editor.createNode("Box");
        Transform t; t.position = Vec3{1.0f, 2.0f, 3.0f};
        CHECK(editor.setTransform(box, t), "hierarchy: set transform");
        editor.undo();
        CHECK(scene.getTransform(box).position.x == 0.0f, "hierarchy: undo transform");
        editor.redo();
        CHECK(scene.getTransform(box).position.z == 3.0f, "hierarchy: redo transform");

        CHECK(editor.editComponents(box, "Set Mesh", [&] { data[box] = "mesh=cube"; }), "hierarchy: component edit");
        CHECK(!editor.editComponents(box, "noop", [] {}), "hierarchy: unchanged edit not recorded");
        editor.undo();
        CHECK(data[box].empty(), "hierarchy: undo component edit");
        editor.redo();
        CHECK(data[box] == "mesh=cube", "hierarchy: redo component edit");

        Entity child = editor.createNode("Box2", box);
        CHECK(editor.uniqueName("Box") == "Box3", "hierarchy: unique name skips taken numbers");
        Entity dup = editor.duplicateNode(box);
        CHECK(scene.isAlive(dup) && scene.getName(dup) == "Box3", "hierarchy: duplicate gets a unique name");
        CHECK(editor.children(dup).size() == 1 && scene.getName(editor.children(dup)[0]) == "Box4",
              "hierarchy: duplicate copies children with unique names");
        CHECK(data[dup] == "mesh=cube#copy" && fresh == 2, "hierarchy: duplicate hook per copied node");
        CHECK(scene.getTransform(dup).position.x == 1.0f, "hierarchy: duplicate copies transform");
        editor.undo();
        CHECK(!scene.isAlive(dup) && scene.entityCount() == 2, "hierarchy: undo duplicate");
        editor.redo();
        CHECK(scene.entityCount() == 4, "hierarchy: redo duplicate");

        CHECK(editor.deleteNode(box), "hierarchy: delete with host data");
        CHECK(data.find(box) == data.end(), "hierarchy: release hook");
        editor.undo();
        CHECK(data[editor.resolve(box)] == "mesh=cube", "hierarchy: restore hook brings host data back");
        CHECK(scene.getHierarchy(editor.resolve(child)).parent == editor.resolve(box), "hierarchy: child restored");

        auto labels = scene.undoLabels();
        CHECK(!labels.empty() && labels[0] == "Create Node 'Box'", "hierarchy: history labels");
        CHECK(labels.back() == "Duplicate Node", "hierarchy: last label");
        CHECK(scene.redoLabels().size() == 1 && scene.redoLabels()[0].find("Delete Node 'Box'") == 0,
              "hierarchy: redo labels");
    }

    // =====================================================================
    // 20. HierarchyView names, order key, deep trees in any order
    // =====================================================================
    {
        Scene scene;
        HierarchyEditor editor(&scene);
        Entity gc = scene.createEntity();
        Entity c = scene.createEntity();
        Entity r = scene.createEntity();
        scene.getHierarchy(gc).parent = c;
        scene.getHierarchy(c).parent = r;
        scene.setName(r, "R");
        HierarchyView view(&scene);
        auto flat = view.flatList();
        CHECK(flat.size() == 3 && flat[0].entity == r && flat[0].name == "R" && flat[2].depth == 2,
              "hierarchy: grandchild created before its parent is kept");
        view.setOrderKey([&](const Entity& e) { return e == r ? 0u : 1u; });
        CHECK(view.buildTree().size() == 1, "hierarchy: order key");
    }

    std::printf("\n%d passed, %d failed\n", gPass, gFail);
    return gFail > 0 ? 1 : 0;
}
