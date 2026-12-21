// ============================================================================
// FM Engine — ScriptServer Test (Step 28c)
// ============================================================================

#include "scripting/ScriptServer.h"

#include <iostream>
#include <string>
#include <vector>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (cond) { ++g_pass; }                                         \
        else { ++g_fail; std::cerr << "  FAIL: " << #cond               \
                                   << " (line " << __LINE__ << ")\n"; } \
    } while (0)

// ============================================================================
// Test script classes
// ============================================================================

class GameScript : public fm::Object {
public:
    GameScript() { setClassName("GameScript"); }

    int health = 100;
    int score = 0;
    float speed = 5.0f;
    bool alive = true;
    std::string name = "unnamed";
};

class NPCScript : public fm::Object {
public:
    NPCScript() { setClassName("NPCScript"); }

    int dialogue = 0;
    int gold = 0;
};

// ============================================================================
// Registration
// ============================================================================

static void testRegisterScriptClass() {
    std::cout << "\n-- Register Script Class --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    server.registerScriptClass("GameScript", "Object",
        []() -> fm::Object* { return new GameScript(); });

    CHECK(server.hasScriptClass("GameScript"));
    CHECK(!server.hasScriptClass("NonExistent"));

    const fm::ScriptClass* cls = server.getScriptClass("GameScript");
    CHECK(cls != nullptr);
    if (cls) {
        CHECK(cls->name == "GameScript");
        CHECK(cls->baseClass == "Object");
        CHECK(cls->methods.empty());
        CHECK(cls->properties.empty());
    }

    // Also registered in ClassDB
    CHECK(fm::ClassDB::getInstance().hasClass("GameScript"));

    std::cout << "  ok: Script class registration\n";
}

// ============================================================================
// Instance creation
// ============================================================================

static void testCreateInstance() {
    std::cout << "\n-- Create Instance --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    // Create by name
    fm::ScriptInstance* inst = server.createInstanceByName("GameScript");
    CHECK(inst != nullptr);
    if (inst) {
        CHECK(inst->getClassName() == "GameScript");
        CHECK(inst->getObject() != nullptr);
        CHECK(inst->getObject()->getClass() == "GameScript");
        CHECK(server.instanceCount() == 1);
    }

    // Create from existing object
    auto* obj = new GameScript();
    fm::ScriptInstance* inst2 = server.createInstance(obj);
    CHECK(inst2 != nullptr);
    if (inst2) {
        CHECK(inst2->getObject() == obj);
    }

    // Cannot create for non-script class
    fm::Object* plainObj = fm::ClassDB::getInstance().instantiate("Object");
    CHECK(plainObj != nullptr);
    fm::ScriptInstance* bad = server.createInstance(plainObj);
    CHECK(bad == nullptr);
    delete plainObj;

    // Clean up instances
    if (inst) server.destroyInstance(inst);
    if (inst2) server.destroyInstance(inst2);

    std::cout << "  ok: Instance creation (" << server.instanceCount() << " instances)\n";
}

// ============================================================================
// Methods
// ============================================================================

static void testMethods() {
    std::cout << "\n-- Script Methods --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    server.registerMethod("GameScript", "takeDamage",
        [](fm::ScriptInstance& self, std::vector<std::any> args) -> std::any {
            int dmg = std::any_cast<int>(args[0]);
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->health -= dmg;
            if (gs->health <= 0) {
                gs->alive = false;
            }
            return gs->health;
        });

    server.registerMethod("GameScript", "addScore",
        [](fm::ScriptInstance& self, std::vector<std::any> args) -> std::any {
            int points = std::any_cast<int>(args[0]);
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->score += points;
            return gs->score;
        });

    server.registerMethod("GameScript", "getHealth",
        [](fm::ScriptInstance& self, std::vector<std::any>) -> std::any {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            return gs->health;
        });

    fm::ScriptInstance* inst = server.createInstanceByName("GameScript");
    CHECK(inst != nullptr);
    if (inst) {
        CHECK(inst->hasMethod("takeDamage"));
        CHECK(inst->hasMethod("addScore"));
        CHECK(inst->hasMethod("getHealth"));
        CHECK(!inst->hasMethod("missing"));

        // Call takeDamage
        std::any result = inst->callMethod("takeDamage", {20});
        CHECK(result.type() == typeid(int));
        CHECK(std::any_cast<int>(result) == 80);

        // Call getHealth
        result = inst->callMethod("getHealth");
        CHECK(std::any_cast<int>(result) == 80);

        // Call addScore
        result = inst->callMethod("addScore", {50});
        CHECK(std::any_cast<int>(result) == 50);

        // Take more damage to kill
        result = inst->callMethod("takeDamage", {80});
        CHECK(std::any_cast<int>(result) == 0);
        GameScript* gs = static_cast<GameScript*>(inst->getObject());
        CHECK(!gs->alive);

        // Call unknown method
        bool threw = false;
        try {
            inst->callMethod("missing");
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);

        server.destroyInstance(inst);
    }

    std::cout << "  ok: Script methods\n";
}

// ============================================================================
// Properties
// ============================================================================

static void testProperties() {
    std::cout << "\n-- Script Properties --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    server.registerProperty("GameScript", "health", typeid(int),
        [](fm::ScriptInstance& self) -> std::any {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            return gs->health;
        },
        [](fm::ScriptInstance& self, std::any val) {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->health = std::any_cast<int>(val);
        });

    server.registerProperty("GameScript", "speed", typeid(float),
        [](fm::ScriptInstance& self) -> std::any {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            return gs->speed;
        },
        [](fm::ScriptInstance& self, std::any val) {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->speed = std::any_cast<float>(val);
        });

    server.registerProperty("GameScript", "name", typeid(std::string),
        [](fm::ScriptInstance& self) -> std::any {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            return gs->name;
        },
        [](fm::ScriptInstance& self, std::any val) {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->name = std::any_cast<std::string>(val);
        });

    fm::ScriptInstance* inst = server.createInstanceByName("GameScript");
    CHECK(inst != nullptr);
    if (inst) {
        CHECK(inst->hasProperty("health"));
        CHECK(inst->hasProperty("speed"));
        CHECK(inst->hasProperty("name"));
        CHECK(!inst->hasProperty("missing"));

        // Get default
        std::any val = inst->getProperty("health");
        CHECK(val.type() == typeid(int));
        CHECK(std::any_cast<int>(val) == 100);

        val = inst->getProperty("speed");
        CHECK(std::any_cast<float>(val) == 5.0f);

        // Set
        inst->setProperty("health", 250);
        val = inst->getProperty("health");
        CHECK(std::any_cast<int>(val) == 250);

        inst->setProperty("speed", 15.5f);
        val = inst->getProperty("speed");
        CHECK(std::any_cast<float>(val) == 15.5f);

        inst->setProperty("name", std::string("hero"));
        val = inst->getProperty("name");
        CHECK(std::any_cast<std::string>(val) == "hero");

        // Get property type
        CHECK(inst->getPropertyType("health") == typeid(int));
        CHECK(inst->getPropertyType("speed") == typeid(float));
        CHECK(inst->getPropertyType("name") == typeid(std::string));

        // Get non-existent property
        bool threw = false;
        try {
            inst->getProperty("missing");
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);

        server.destroyInstance(inst);
    }

    std::cout << "  ok: Script properties\n";
}

// ============================================================================
// Lifecycle hooks
// ============================================================================

static int g_initCount = 0;
static int g_updateCount = 0;
static float g_totalDt = 0.0f;
static int g_destroyCount = 0;

static void testLifecycle() {
    std::cout << "\n-- Lifecycle Hooks --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    server.registerOnInit("GameScript",
        [](fm::ScriptInstance& self) {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->health = 50;
            ++g_initCount;
        });

    server.registerOnUpdate("GameScript",
        [](fm::ScriptInstance& self, float dt) {
            GameScript* gs = static_cast<GameScript*>(self.getObject());
            gs->score += static_cast<int>(dt * 10);
            ++g_updateCount;
            g_totalDt += dt;
        });

    server.registerOnDestroy("GameScript",
        [](fm::ScriptInstance& self) {
            ++g_destroyCount;
        });

    // Create instance (auto-calls onInit via createInstanceByName)
    fm::ScriptInstance* inst = server.createInstanceByName("GameScript");
    CHECK(inst != nullptr);
    if (inst) {
        GameScript* gs = static_cast<GameScript*>(inst->getObject());
        CHECK(gs->health == 50);  // onInit set it
        CHECK(g_initCount == 1);

        // Manual update
        inst->update(0.1f);
        CHECK(g_updateCount == 1);
        CHECK(g_totalDt == 0.1f);

        // Multiple updates
        inst->update(0.2f);
        inst->update(0.3f);
        CHECK(g_updateCount == 3);
        CHECK(g_totalDt == 0.6f);

        // Call onInit again manually
        inst->init();
        CHECK(g_initCount == 2);

        // Destroy
        server.destroyInstance(inst);
        CHECK(g_destroyCount == 1);
    }

    // Test updateAll
    fm::ScriptInstance* inst2 = server.createInstanceByName("GameScript");
    fm::ScriptInstance* inst3 = server.createInstanceByName("GameScript");
    CHECK(server.instanceCount() == 2);

    g_updateCount = 0;
    server.updateAll(0.5f);
    CHECK(g_updateCount == 2);  // both instances updated

    // Test initAll
    g_initCount = 0;
    server.initAll();
    CHECK(g_initCount == 2);

    // Test destroyAll
    g_destroyCount = 0;
    server.destroyAll();
    CHECK(g_destroyCount == 2);
    CHECK(server.instanceCount() == 0);

    std::cout << "  ok: Lifecycle hooks\n";
}

// ============================================================================
// Multiple script classes
// ============================================================================

static void testMultipleScriptClasses() {
    std::cout << "\n-- Multiple Script Classes --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    server.registerScriptClass("NPCScript", "Object",
        []() -> fm::Object* { return new NPCScript(); });

    server.registerMethod("NPCScript", "giveGold",
        [](fm::ScriptInstance& self, std::vector<std::any> args) -> std::any {
            int amount = std::any_cast<int>(args[0]);
            NPCScript* npc = static_cast<NPCScript*>(self.getObject());
            npc->gold += amount;
            return npc->gold;
        });

    CHECK(server.hasScriptClass("GameScript"));
    CHECK(server.hasScriptClass("NPCScript"));

    auto names = server.getScriptClassNames();
    CHECK(names.size() == 2);
    bool hasGame = false, hasNPC = false;
    for (const auto& n : names) {
        if (n == "GameScript") hasGame = true;
        if (n == "NPCScript") hasNPC = true;
    }
    CHECK(hasGame);
    CHECK(hasNPC);

    // Create instances of both
    auto* game = server.createInstanceByName("GameScript");
    auto* npc = server.createInstanceByName("NPCScript");
    CHECK(game != nullptr);
    CHECK(npc != nullptr);

    // NPC method
    auto result = npc->callMethod("giveGold", {100});
    CHECK(std::any_cast<int>(result) == 100);
    NPCScript* npcObj = static_cast<NPCScript*>(npc->getObject());
    CHECK(npcObj->gold == 100);

    // Verify instances don't interfere
    GameScript* gameObj = static_cast<GameScript*>(game->getObject());
    CHECK(gameObj->health == 50);  // GameScript health unchanged by NPC

    server.destroyInstance(game);
    server.destroyInstance(npc);

    std::cout << "  ok: Multiple script classes\n";
}

// ============================================================================
// Object-level method/property dispatch
// ============================================================================

static void testObjectDispatch() {
    std::cout << "\n-- Object-Level Dispatch --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    // Create a raw object and register it as a script
    auto* obj = new GameScript();
    fm::ScriptInstance* inst = server.createInstance(obj);
    CHECK(inst != nullptr);

    // Call method via object dispatch
    bool called = server.callObjectMethod(*obj, "takeDamage", {30});
    CHECK(called);

    GameScript* gs = static_cast<GameScript*>(obj);
    CHECK(gs->health == 70);  // 100 - 30

    // Call non-existent method via object
    bool notCalled = server.callObjectMethod(*obj, "missing");
    CHECK(!notCalled);

    // Property via object dispatch
    server.setObjectProperty(*obj, "health", 999);
    std::any val = server.getObjectProperty(*obj, "health");
    CHECK(std::any_cast<int>(val) == 999);

    server.destroyInstance(inst);

    std::cout << "  ok: Object-level dispatch\n";
}

// ============================================================================
// Unregister and clear
// ============================================================================

static void testUnregisterAndClear() {
    std::cout << "\n-- Unregister & Clear --\n";
    fm::ScriptServer& server = fm::ScriptServer::getInstance();

    // Unregister a class
    server.unregisterScriptClass("NPCScript");
    CHECK(!server.hasScriptClass("NPCScript"));
    CHECK(server.hasScriptClass("GameScript"));

    // Clear all
    server.clear();
    CHECK(server.scriptClassCount() == 0);
    CHECK(server.instanceCount() == 0);
    CHECK(!server.hasScriptClass("GameScript"));

    std::cout << "  ok: Unregister & clear\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=== FM Engine ScriptServer Tests ===\n";

    testRegisterScriptClass();
    testCreateInstance();
    testMethods();
    testProperties();
    testLifecycle();
    testMultipleScriptClasses();
    testObjectDispatch();
    testUnregisterAndClear();

    std::cout << "\n=== Results: " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail > 0 ? 1 : 0;
}
