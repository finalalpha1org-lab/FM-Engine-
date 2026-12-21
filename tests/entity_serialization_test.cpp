// ============================================================================
// FM Engine — Entity Serialization & Prefab System Tests (Step 31aa)
// ----------------------------------------------------------------------------
// Tests for IComponentSerializer, ComponentSerializerRegistry,
// SerializedEntity, SerializedScene, Prefab, and PrefabSystem.
//
// License: MIT / FM Engine.
// ============================================================================
#include "ecs/EntitySerialization.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while(0)

using fm::IComponentSerializer;
using fm::ComponentSerializerRegistry;
using fm::SerializedEntity;
using fm::SerializedScene;
using fm::Prefab;
using fm::PrefabSystem;
using fm::Scene;
using fm::Entity;
using fm::Transform;
using fm::Camera;
using fm::Vec3;
using fm::Quat;
using fm::JSONValue;
using fm::JSONObject;

// ============================================================================
// Test ComponentSerializer: a simple IntComponent serializer
// ============================================================================

struct IntComponent {
    int value = 0;
    float multiplier = 1.0f;
};

class IntComponentSerializer : public IComponentSerializer {
public:
    std::string typeName() const override { return "IntComponent"; }

    void serialize(const void* component, JSONValue& out) const override {
        const IntComponent* c = static_cast<const IntComponent*>(component);
        JSONObject obj;
        obj.emplace_back("value", JSONValue(c->value));
        obj.emplace_back("multiplier", JSONValue(c->multiplier));
        out = JSONValue(obj);
    }

    bool deserialize(const JSONValue& in, void* component) const override {
        IntComponent* c = static_cast<IntComponent*>(component);
        auto* v = in.find("value");
        if (v) c->value = v->as_int();
        auto* m = in.find("multiplier");
        if (m) c->multiplier = static_cast<float>(m->as_double());
        return true;
    }

    void* createComponent() const override {
        return new IntComponent();
    }

    void destroyComponent(void* component) const override {
        delete static_cast<IntComponent*>(component);
    }
};

// ============================================================================
// ComponentSerializerRegistry
// ============================================================================

static void test_registry_register() {
    std::printf("  test_registry_register...\n");

    auto& reg = ComponentSerializerRegistry::instance();
    reg.clear();

    CHECK(reg.registerSerializer(std::make_shared<IntComponentSerializer>()));
    CHECK(reg.hasSerializer("IntComponent"));
    CHECK(reg.count() == 1);

    // Duplicate registration should fail
    CHECK(!reg.registerSerializer(std::make_shared<IntComponentSerializer>()));
    CHECK(reg.count() == 1);
}

static void test_registry_unregister() {
    std::printf("  test_registry_unregister...\n");

    auto& reg = ComponentSerializerRegistry::instance();
    reg.clear();

    reg.registerSerializer(std::make_shared<IntComponentSerializer>());
    CHECK(reg.unregisterSerializer("IntComponent"));
    CHECK(!reg.hasSerializer("IntComponent"));
    CHECK(reg.count() == 0);

    CHECK(!reg.unregisterSerializer("NonExistent"));
}

static void test_registry_get() {
    std::printf("  test_registry_get...\n");

    auto& reg = ComponentSerializerRegistry::instance();
    reg.clear();

    CHECK(reg.getSerializer("NonExistent") == nullptr);

    reg.registerSerializer(std::make_shared<IntComponentSerializer>());
    auto* s = reg.getSerializer("IntComponent");
    CHECK(s != nullptr);
    CHECK(s->typeName() == "IntComponent");
}

static void test_registry_type_names() {
    std::printf("  test_registry_type_names...\n");

    auto& reg = ComponentSerializerRegistry::instance();
    reg.clear();

    reg.registerSerializer(std::make_shared<IntComponentSerializer>());
    auto names = reg.typeNames();
    CHECK(names.size() == 1);
    CHECK(names[0] == "IntComponent");
}

static void test_serializer_serialize_deserialize() {
    std::printf("  test_serializer_serialize_deserialize...\n");

    auto serializer = std::make_shared<IntComponentSerializer>();

    IntComponent c{42, 2.5f};

    JSONValue out;
    serializer->serialize(&c, out);
    CHECK(out.is_object());
    CHECK(out.find("value") != nullptr);
    CHECK(out.find("value")->as_int() == 42);
    CHECK(out.find("multiplier") != nullptr);

    IntComponent c2;
    CHECK(serializer->deserialize(out, &c2));
    CHECK(c2.value == 42);
    CHECK(c2.multiplier == 2.5f);
}

static void test_serializer_create_destroy() {
    std::printf("  test_serializer_create_destroy...\n");

    auto serializer = std::make_shared<IntComponentSerializer>();

    void* comp = serializer->createComponent();
    CHECK(comp != nullptr);
    auto* ic = static_cast<IntComponent*>(comp);
    CHECK(ic->value == 0);
    CHECK(ic->multiplier == 1.0f);

    serializer->destroyComponent(comp);
    // Destroyed — no crash
}

// ============================================================================
// SerializedEntity
// ============================================================================

static void test_serialized_entity_to_from_json() {
    std::printf("  test_serialized_entity_to_from_json...\n");

    SerializedEntity se;
    se.index = 5;
    se.generation = 10;
    se.position = Vec3(1.0f, 2.0f, 3.0f);
    se.rotation = Quat(0.0f, 0.0f, 0.0f, 1.0f);
    se.scale = Vec3(1.0f, 1.0f, 1.0f);
    se.parentIndex = -1;
    se.tag = "enemy";
    se.name = "Goblin";

    JSONValue obj = se.toJson();
    CHECK(obj.is_object());
    CHECK(obj.find("index") != nullptr);
    CHECK(obj.find("index")->as_int() == 5);
    CHECK(obj.find("tag") != nullptr);
    CHECK(obj.find("tag")->as_string() == "enemy");

    SerializedEntity se2;
    CHECK(se2.fromJson(obj));
    CHECK(se2.index == 5);
    CHECK(se2.generation == 10);
    CHECK(se2.position.x == 1.0f);
    CHECK(se2.position.y == 2.0f);
    CHECK(se2.position.z == 3.0f);
    CHECK(se2.tag == "enemy");
    CHECK(se2.name == "Goblin");
}

static void test_serialized_entity_components() {
    std::printf("  test_serialized_entity_components...\n");

    SerializedEntity se;
    se.position = Vec3(10.0f, 0.0f, 0.0f);

    // Add a component
    IntComponent c{99, 3.0f};
    JSONValue compData;
    IntComponentSerializer ser;
    ser.serialize(&c, compData);

    SerializedEntity::ComponentData cd;
    cd.typeName = "IntComponent";
    cd.data = compData;
    se.components.push_back(cd);

    JSONValue obj = se.toJson();
    CHECK(obj.find("components") != nullptr);
    CHECK(obj.find("components")->is_array());
    CHECK(obj.find("components")->as_array().size() == 1);

    SerializedEntity se2;
    CHECK(se2.fromJson(obj));
    CHECK(se2.components.size() == 1);
    CHECK(se2.components[0].typeName == "IntComponent");

    // Deserialize component data
    IntComponent c2;
    CHECK(ser.deserialize(se2.components[0].data, &c2));
    CHECK(c2.value == 99);
    CHECK(c2.multiplier == 3.0f);
}

// ============================================================================
// SerializedScene
// ============================================================================

static void test_serialized_scene_to_from_json() {
    std::printf("  test_serialized_scene_to_from_json...\n");

    SerializedScene scene;
    scene.name = "TestScene";

    SerializedEntity e1;
    e1.index = 1;
    e1.position = Vec3(0.0f, 0.0f, 0.0f);
    scene.entities.push_back(e1);

    SerializedEntity e2;
    e2.index = 2;
    e2.position = Vec3(5.0f, 0.0f, 0.0f);
    e2.parentIndex = 1;
    scene.entities.push_back(e2);

    JSONValue obj = scene.toJson();
    CHECK(obj.is_object());
    CHECK(obj.find("name")->as_string() == "TestScene");
    CHECK(obj.find("entities")->as_array().size() == 2);

    SerializedScene scene2;
    CHECK(scene2.fromJson(obj));
    CHECK(scene2.name == "TestScene");
    CHECK(scene2.entities.size() == 2);
    CHECK(scene2.entities[0].position.x == 0.0f);
    CHECK(scene2.entities[1].position.x == 5.0f);
    CHECK(scene2.entities[1].parentIndex == 1);
}

static void test_serialized_scene_string() {
    std::printf("  test_serialized_scene_string...\n");

    SerializedScene scene;
    scene.name = "StringTest";
    SerializedEntity e;
    e.position = Vec3(1.0f, 2.0f, 3.0f);
    scene.entities.push_back(e);

    std::string json = scene.serialize();
    CHECK(!json.empty());

    SerializedScene scene2;
    CHECK(scene2.deserialize(json));
    CHECK(scene2.name == "StringTest");
    CHECK(scene2.entities.size() == 1);
}

// ============================================================================
// Prefab
// ============================================================================

static void test_prefab_to_from_json() {
    std::printf("  test_prefab_to_from_json...\n");

    Prefab p;
    p.name = "PlayerSpawn";
    p.basePrefab = "BaseEntity";
    p.entity.position = Vec3(100.0f, 0.0f, 0.0f);
    p.entity.tag = "player";

    JSONValue obj = p.toJson();
    CHECK(obj.is_object());
    CHECK(obj.find("name")->as_string() == "PlayerSpawn");
    CHECK(obj.find("basePrefab")->as_string() == "BaseEntity");

    Prefab p2;
    CHECK(p2.fromJson(obj));
    CHECK(p2.name == "PlayerSpawn");
    CHECK(p2.basePrefab == "BaseEntity");
    CHECK(p2.entity.position.x == 100.0f);
    CHECK(p2.entity.tag == "player");
}

static void test_prefab_string() {
    std::printf("  test_prefab_string...\n");

    Prefab p;
    p.name = "TestPrefab";
    p.entity.position = Vec3(5.0f, 5.0f, 5.0f);

    std::string json = p.serialize();
    CHECK(!json.empty());

    Prefab p2;
    CHECK(p2.deserialize(json));
    CHECK(p2.name == "TestPrefab");
    CHECK(p2.entity.position.x == 5.0f);
}

// ============================================================================
// PrefabSystem — registration
// ============================================================================

static void test_prefab_system_register() {
    std::printf("  test_prefab_system_register...\n");

    PrefabSystem sys;

    Prefab p;
    p.name = "BasicEnemy";
    p.entity.position = Vec3(0.0f, 0.0f, 0.0f);
    p.entity.tag = "enemy";

    CHECK(sys.registerPrefab(p));
    CHECK(sys.hasPrefab("BasicEnemy"));
    CHECK(sys.prefabCount() == 1);

    // Duplicate should fail
    CHECK(!sys.registerPrefab(p));
    CHECK(sys.prefabCount() == 1);
}

static void test_prefab_system_unregister() {
    std::printf("  test_prefab_system_unregister...\n");

    PrefabSystem sys;
    Prefab p;
    p.name = "TestPrefab";
    sys.registerPrefab(p);

    CHECK(sys.unregisterPrefab("TestPrefab"));
    CHECK(!sys.hasPrefab("TestPrefab"));
    CHECK(sys.prefabCount() == 0);
}

static void test_prefab_system_get() {
    std::printf("  test_prefab_system_get...\n");

    PrefabSystem sys;
    Prefab p;
    p.name = "Goblin";
    p.entity.position = Vec3(10.0f, 0.0f, 0.0f);
    sys.registerPrefab(p);

    auto* retrieved = sys.getPrefab("Goblin");
    CHECK(retrieved != nullptr);
    CHECK(retrieved->name == "Goblin");
    CHECK(retrieved->entity.position.x == 10.0f);

    CHECK(sys.getPrefab("NonExistent") == nullptr);
}

static void test_prefab_system_names() {
    std::printf("  test_prefab_system_names...\n");

    PrefabSystem sys;
    for (int i = 0; i < 3; ++i) {
        Prefab p;
        p.name = "Prefab" + std::to_string(i);
        sys.registerPrefab(p);
    }

    auto names = sys.prefabNames();
    CHECK(names.size() == 3);
}

// ============================================================================
// PrefabSystem — inheritance
// ============================================================================

static void test_prefab_inheritance_resolve() {
    std::printf("  test_prefab_inheritance_resolve...\n");

    PrefabSystem sys;

    // Base prefab
    Prefab base;
    base.name = "BaseEntity";
    base.entity.position = Vec3(0.0f, 0.0f, 0.0f);
    base.entity.scale = Vec3(1.0f, 1.0f, 1.0f);
    sys.registerPrefab(base);

    // Child prefab — overrides position, adds tag
    Prefab child;
    child.name = "ChildEntity";
    child.basePrefab = "BaseEntity";
    child.entity.position = Vec3(50.0f, 0.0f, 0.0f);
    child.entity.tag = "child";
    sys.registerPrefab(child);

    // Resolve child — should get child's position, base's scale
    SerializedEntity resolved;
    CHECK(sys.resolvePrefab("ChildEntity", resolved));
    CHECK(resolved.position.x == 50.0f);  // child overrides
    CHECK(resolved.tag == "child");        // child's tag

    // Base position should not override child
    CHECK(resolved.position.x != 0.0f);
}

static void test_prefab_inheritance_component_merge() {
    std::printf("  test_prefab_inheritance_component_merge...\n");

    PrefabSystem sys;

    // Base has IntComponent value=10
    Prefab base;
    base.name = "BaseComp";
    IntComponent c1{10, 1.0f};
    IntComponentSerializer ser;
    JSONValue c1Data;
    ser.serialize(&c1, c1Data);
    base.entity.components.push_back({"IntComponent", c1Data});
    sys.registerPrefab(base);

    // Child overrides IntComponent value=20
    Prefab child;
    child.name = "ChildComp";
    child.basePrefab = "BaseComp";
    IntComponent c2{20, 2.0f};
    JSONValue c2Data;
    ser.serialize(&c2, c2Data);
    child.entity.components.push_back({"IntComponent", c2Data});
    sys.registerPrefab(child);

    SerializedEntity resolved;
    CHECK(sys.resolvePrefab("ChildComp", resolved));
    CHECK(resolved.components.size() == 1);
    CHECK(resolved.components[0].typeName == "IntComponent");

    IntComponent resolvedComp;
    CHECK(ser.deserialize(resolved.components[0].data, &resolvedComp));
    CHECK(resolvedComp.value == 20);  // child overrides
    CHECK(resolvedComp.multiplier == 2.0f);  // child overrides
}

static void test_prefab_circular_inheritance() {
    std::printf("  test_prefab_circular_inheritance...\n");

    PrefabSystem sys;

    Prefab a;
    a.name = "PrefabA";
    a.basePrefab = "PrefabB";

    Prefab b;
    b.name = "PrefabB";
    b.basePrefab = "PrefabA";

    // Register A first — base doesn't exist yet, should fail
    CHECK(!sys.registerPrefab(a));

    // Register B first — base doesn't exist yet, should fail
    CHECK(!sys.registerPrefab(b));

    // Register B without base
    b.basePrefab = "";
    CHECK(sys.registerPrefab(b));

    // Now register A with base B
    a.basePrefab = "PrefabB";
    CHECK(sys.registerPrefab(a));

    // A -> B -> (none) is NOT circular
    CHECK(!sys.hasCircularInheritance("PrefabA"));
    CHECK(!sys.hasCircularInheritance("PrefabB"));

    // Self-referencing prefab should be rejected (base doesn't exist)
    Prefab selfRef;
    selfRef.name = "SelfRef";
    selfRef.basePrefab = "SelfRef";
    CHECK(!sys.registerPrefab(selfRef));
}

// ============================================================================
// PrefabSystem — instantiation
// ============================================================================

static void test_prefab_instantiate() {
    std::printf("  test_prefab_instantiate...\n");

    PrefabSystem sys;
    Scene scene;

    Prefab p;
    p.name = "Player";
    p.entity.position = Vec3(100.0f, 50.0f, 0.0f);
    p.entity.tag = "player";
    sys.registerPrefab(p);

    Entity e = sys.instantiate("Player", scene);
    CHECK(e != fm::nullEntity);
    CHECK(scene.isAlive(e));

    Transform& t = scene.getTransform(e);
    CHECK(t.position.x == 100.0f);
    CHECK(t.position.y == 50.0f);
}

static void test_prefab_instantiate_at() {
    std::printf("  test_prefab_instantiate_at...\n");

    PrefabSystem sys;
    Scene scene;

    Prefab p;
    p.name = "Enemy";
    p.entity.position = Vec3(0.0f, 0.0f, 0.0f);
    sys.registerPrefab(p);

    Entity e = sys.instantiateAt("Enemy", Vec3(200.0f, 0.0f, 100.0f), scene);
    CHECK(e != fm::nullEntity);

    Transform& t = scene.getTransform(e);
    CHECK(t.position.x == 200.0f);
    CHECK(t.position.z == 100.0f);
}

static void test_prefab_instantiate_inherited() {
    std::printf("  test_prefab_instantiate_inherited...\n");

    PrefabSystem sys;
    Scene scene;

    Prefab base;
    base.name = "Base";
    base.entity.position = Vec3(10.0f, 0.0f, 0.0f);
    sys.registerPrefab(base);

    Prefab child;
    child.name = "Child";
    child.basePrefab = "Base";
    child.entity.position = Vec3(20.0f, 0.0f, 0.0f);
    sys.registerPrefab(child);

    Entity e = sys.instantiate("Child", scene);
    CHECK(e != fm::nullEntity);

    Transform& t = scene.getTransform(e);
    CHECK(t.position.x == 20.0f);  // child overrides
}

static void test_prefab_instantiate_nonexistent() {
    std::printf("  test_prefab_instantiate_nonexistent...\n");

    PrefabSystem sys;
    Scene scene;

    Entity e = sys.instantiate("NonExistent", scene);
    CHECK(e == fm::nullEntity);
}

static void test_prefab_instantiate_callback() {
    std::printf("  test_prefab_instantiate_callback...\n");

    PrefabSystem sys;
    Scene scene;

    int instantiated = 0;
    std::string lastName;
    Entity lastEntity;
    sys.setOnInstantiated([&](const std::string& name, const Entity& e) {
        ++instantiated;
        lastName = name;
        lastEntity = e;
    });

    Prefab p;
    p.name = "CallbackTest";
    sys.registerPrefab(p);

    Entity e = sys.instantiate("CallbackTest", scene);
    CHECK(instantiated == 1);
    CHECK(lastName == "CallbackTest");
    CHECK(lastEntity == e);
}

// ============================================================================
// PrefabSystem — cloning
// ============================================================================

static void test_clone_entity() {
    std::printf("  test_clone_entity...\n");

    PrefabSystem sys;
    Scene scene;

    Entity source = scene.createEntity();
    scene.getTransform(source).position = Vec3(5.0f, 10.0f, 15.0f);
    scene.setTag(source, "cloneable");

    Entity clone = sys.cloneEntity(source, scene);
    CHECK(clone != fm::nullEntity);
    CHECK(clone != source);
    CHECK(scene.isAlive(clone));

    Transform& ct = scene.getTransform(clone);
    CHECK(ct.position.x == 5.0f);
    CHECK(ct.position.y == 10.0f);
    CHECK(ct.position.z == 15.0f);
}

static void test_clone_entity_dead() {
    std::printf("  test_clone_entity_dead...\n");

    PrefabSystem sys;
    Scene scene;

    Entity dead = fm::nullEntity;
    Entity clone = sys.cloneEntity(dead, scene);
    CHECK(clone == fm::nullEntity);
}

static void test_clone_entity_with_camera() {
    std::printf("  test_clone_entity_with_camera...\n");

    PrefabSystem sys;
    Scene scene;

    Entity source = scene.createEntity();
    scene.getTransform(source).position = Vec3(1.0f, 2.0f, 3.0f);
    Camera cam;
    cam.fovY = 75.0f;
    cam.near = 0.5f;
    cam.far = 2000.0f;
    scene.addCamera(source, cam);

    Entity clone = sys.cloneEntity(source, scene);
    CHECK(clone != fm::nullEntity);
    CHECK(scene.hasCamera(clone));

    Camera& clonedCam = scene.getCamera(clone);
    CHECK(clonedCam.fovY == 75.0f);
    CHECK(clonedCam.near == 0.5f);
    CHECK(clonedCam.far == 2000.0f);
}

static void test_clone_entity_as_child() {
    std::printf("  test_clone_entity_as_child...\n");

    PrefabSystem sys;
    Scene scene;

    Entity parent = scene.createEntity();
    scene.getTransform(parent).position = Vec3(100.0f, 0.0f, 0.0f);

    Entity source = scene.createEntity();
    scene.getTransform(source).position = Vec3(105.0f, 0.0f, 0.0f);

    Entity clone = sys.cloneEntityAsChild(source, parent, scene);
    CHECK(clone != fm::nullEntity);
    CHECK(scene.isAlive(clone));
    CHECK(scene.getParent(clone) == parent);
}

// ============================================================================
// PrefabSystem — scene serialization
// ============================================================================

static void test_scene_serialize_deserialize() {
    std::printf("  test_scene_serialize_deserialize...\n");

    PrefabSystem sys;
    Scene scene;

    Entity e1 = scene.createEntity();
    scene.getTransform(e1).position = Vec3(0.0f, 0.0f, 0.0f);

    Entity e2 = scene.createEntity();
    scene.getTransform(e2).position = Vec3(10.0f, 5.0f, 2.0f);
    scene.setParent(e2, e1);

    // Serialize
    SerializedScene ss = sys.serializeScene(scene);
    CHECK(ss.entities.size() == 2);
    CHECK(ss.entities[0].position.x == 0.0f);
    CHECK(ss.entities[1].position.x == 10.0f);
    CHECK(ss.entities[1].parentIndex == static_cast<int>(e1.index));

    // Deserialize into new scene
    Scene scene2;
    CHECK(sys.deserializeScene(ss, scene2));
    CHECK(scene2.entityCount() == 2);

    // Verify positions
    bool found0 = false, found10 = false;
    scene2.forEachEntity([&](const Entity& e, const Transform& t) {
        if (t.position.x == 0.0f) found0 = true;
        if (t.position.x == 10.0f) found10 = true;
    });
    CHECK(found0);
    CHECK(found10);
}

static void test_scene_serialize_to_json() {
    std::printf("  test_scene_serialize_to_json...\n");

    PrefabSystem sys;
    Scene scene;

    Entity e = scene.createEntity();
    scene.getTransform(e).position = Vec3(1.0f, 2.0f, 3.0f);

    std::string json = sys.serializeSceneToJson(scene);
    CHECK(!json.empty());

    Scene scene2;
    CHECK(sys.deserializeSceneFromJson(json, scene2));
    CHECK(scene2.entityCount() == 1);
}

static void test_scene_serialize_with_camera() {
    std::printf("  test_scene_serialize_with_camera...\n");

    PrefabSystem sys;
    Scene scene;

    Entity e = scene.createEntity();
    scene.getTransform(e).position = Vec3(5.0f, 0.0f, 0.0f);
    Camera cam;
    cam.fovY = 90.0f;
    cam.near = 0.1f;
    cam.far = 500.0f;
    scene.addCamera(e, cam);

    SerializedScene ss = sys.serializeScene(scene);
    CHECK(ss.entities.size() == 1);
    CHECK(ss.entities[0].components.size() == 1);
    CHECK(ss.entities[0].components[0].typeName == "Camera");

    // Deserialize
    Scene scene2;
    CHECK(sys.deserializeScene(ss, scene2));
    CHECK(scene2.entityCount() == 1);

    // Check camera was restored
    bool hasCamera = false;
    scene2.forEachEntity([&](const Entity& e2, const Transform&) {
        if (scene2.hasCamera(e2)) {
            hasCamera = true;
            CHECK(scene2.getCamera(e2).fovY == 90.0f);
            CHECK(scene2.getCamera(e2).far == 500.0f);
        }
    });
    CHECK(hasCamera);
}

static void test_scene_roundtrip() {
    std::printf("  test_scene_roundtrip...\n");

    PrefabSystem sys;
    Scene scene;

    // Create a multi-entity scene
    for (int i = 0; i < 5; ++i) {
        Entity e = scene.createEntity();
        scene.getTransform(e).position = Vec3(
            static_cast<float>(i), 0.0f, 0.0f);
        if (i == 1) {
            Camera cam;
            scene.addCamera(e, cam);
        }
    }

    std::string json = sys.serializeSceneToJson(scene);
    CHECK(!json.empty());

    Scene scene2;
    CHECK(sys.deserializeSceneFromJson(json, scene2));
    CHECK(scene2.entityCount() == 5);
}

// ============================================================================
// PrefabSystem — register from JSON
// ============================================================================

static void test_register_prefab_from_json() {
    std::printf("  test_register_prefab_from_json...\n");

    PrefabSystem sys;

    Prefab p;
    p.name = "JsonPrefab";
    p.entity.position = Vec3(30.0f, 0.0f, 0.0f);
    std::string json = p.serialize();

    CHECK(sys.registerPrefabFromJson(json));
    CHECK(sys.hasPrefab("JsonPrefab"));
}

// ============================================================================
// Edge cases
// ============================================================================

static void test_resolve_nonexistent_prefab() {
    std::printf("  test_resolve_nonexistent_prefab...\n");

    PrefabSystem sys;
    SerializedEntity out;
    CHECK(!sys.resolvePrefab("NonExistent", out));
}

static void test_resolve_missing_base() {
    std::printf("  test_resolve_missing_base...\n");

    PrefabSystem sys;

    Prefab p;
    p.name = "Orphan";
    p.basePrefab = "MissingBase";

    // Can't register — base doesn't exist
    CHECK(!sys.registerPrefab(p));
}

static void test_prefab_clear() {
    std::printf("  test_prefab_clear...\n");

    PrefabSystem sys;
    for (int i = 0; i < 5; ++i) {
        Prefab p;
        p.name = "P" + std::to_string(i);
        sys.registerPrefab(p);
    }
    CHECK(sys.prefabCount() == 5);

    sys.clearPrefabs();
    CHECK(sys.prefabCount() == 0);
}

static void test_clone_multiple_times() {
    std::printf("  test_clone_multiple_times...\n");

    PrefabSystem sys;
    Scene scene;

    Entity source = scene.createEntity();
    scene.getTransform(source).position = Vec3(1.0f, 1.0f, 1.0f);
    Camera cam;
    scene.addCamera(source, cam);

    std::vector<Entity> clones;
    for (int i = 0; i < 3; ++i) {
        Entity clone = sys.cloneEntity(source, scene);
        CHECK(clone != fm::nullEntity);
        clones.push_back(clone);
    }

    // All clones are unique entities
    CHECK(clones[0] != clones[1]);
    CHECK(clones[1] != clones[2]);
    CHECK(clones[0] != clones[2]);

    // All have cameras
    for (const auto& c : clones) {
        CHECK(scene.hasCamera(c));
    }
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::printf("=== Entity Serialization & Prefab System Tests (Step 31aa) ===\n\n");

    std::printf("-- ComponentSerializerRegistry --\n");
    test_registry_register();
    test_registry_unregister();
    test_registry_get();
    test_registry_type_names();
    test_serializer_serialize_deserialize();
    test_serializer_create_destroy();

    std::printf("\n-- SerializedEntity --\n");
    test_serialized_entity_to_from_json();
    test_serialized_entity_components();

    std::printf("\n-- SerializedScene --\n");
    test_serialized_scene_to_from_json();
    test_serialized_scene_string();

    std::printf("\n-- Prefab --\n");
    test_prefab_to_from_json();
    test_prefab_string();

    std::printf("\n-- PrefabSystem: Registration --\n");
    test_prefab_system_register();
    test_prefab_system_unregister();
    test_prefab_system_get();
    test_prefab_system_names();

    std::printf("\n-- PrefabSystem: Inheritance --\n");
    test_prefab_inheritance_resolve();
    test_prefab_inheritance_component_merge();
    test_prefab_circular_inheritance();

    std::printf("\n-- PrefabSystem: Instantiation --\n");
    test_prefab_instantiate();
    test_prefab_instantiate_at();
    test_prefab_instantiate_inherited();
    test_prefab_instantiate_nonexistent();
    test_prefab_instantiate_callback();

    std::printf("\n-- PrefabSystem: Cloning --\n");
    test_clone_entity();
    test_clone_entity_dead();
    test_clone_entity_with_camera();
    test_clone_entity_as_child();
    test_clone_multiple_times();

    std::printf("\n-- PrefabSystem: Scene Serialization --\n");
    test_scene_serialize_deserialize();
    test_scene_serialize_to_json();
    test_scene_serialize_with_camera();
    test_scene_roundtrip();

    std::printf("\n-- PrefabSystem: From JSON --\n");
    test_register_prefab_from_json();

    std::printf("\n-- Edge Cases --\n");
    test_resolve_nonexistent_prefab();
    test_resolve_missing_base();
    test_prefab_clear();

    std::printf("\n=== Results: %d passed, %d failed ===\n", g_passed, g_failed);
    return g_failed > 0 ? 1 : 0;
}
