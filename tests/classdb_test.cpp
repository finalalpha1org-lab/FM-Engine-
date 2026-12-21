// ============================================================================
// FM Engine — ClassDB Test (Step 28b)
// ============================================================================

#include "scripting/ClassDB.h"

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
// Test classes
// ============================================================================

class TestNode : public fm::Object {
public:
    TestNode() { setClassName("TestNode"); }

    int getValue() const { return value_; }
    void setValue(int v) { value_ = v; }

    int value_ = 42;
};

class TestScene : public fm::Object {
public:
    TestScene() { setClassName("TestScene"); }

    int count() const { return itemCount_; }
    void addItem() { ++itemCount_; }

    int itemCount_ = 0;
};

// Abstract base
class TestBase : public fm::Object {
public:
    TestBase() { setClassName("TestBase"); }
    virtual ~TestBase() = default;
};

class TestDerived : public TestBase {
public:
    TestDerived() { setClassName("TestDerived"); }
};

// ============================================================================
// Test registration
// ============================================================================

static void testRegistration() {
    std::cout << "\n-- Registration --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    // Register classes
    db.registerClass("TestNode", "Object",
                     []() -> fm::Object* { return new TestNode(); });
    db.registerClass("TestScene", "Object",
                     []() -> fm::Object* { return new TestScene(); });

    CHECK(db.hasClass("TestNode"));
    CHECK(db.hasClass("TestScene"));
    CHECK(!db.hasClass("NonExistent"));

    const fm::ClassInfo* nodeInfo = db.getClass("TestNode");
    CHECK(nodeInfo != nullptr);
    if (nodeInfo) {
        CHECK(nodeInfo->name == "TestNode");
        CHECK(nodeInfo->baseClass == "Object");
        CHECK(nodeInfo->canInstantiate);
        CHECK(nodeInfo->constructor != nullptr);
    }

    // Re-register (should replace, not duplicate)
    db.registerClass("TestNode", "Object",
                     []() -> fm::Object* { return new TestNode(); });
    CHECK(db.classCount() >= 2);  // no new class added

    std::cout << "  ok: Registration basics\n";
}

// ============================================================================
// Test abstract classes
// ============================================================================

static void testAbstractClasses() {
    std::cout << "\n-- Abstract Classes --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    db.registerAbstract("TestBase", "Object");
    db.registerClass("TestDerived", "TestBase",
                     []() -> fm::Object* { return new TestDerived(); });

    CHECK(db.hasClass("TestBase"));
    CHECK(db.hasClass("TestDerived"));

    const fm::ClassInfo* baseInfo = db.getClass("TestBase");
    CHECK(baseInfo != nullptr);
    if (baseInfo) {
        CHECK(!baseInfo->canInstantiate);
    }

    // Cannot instantiate abstract class
    fm::Object* obj = db.instantiate("TestBase");
    CHECK(obj == nullptr);

    // Can instantiate derived class
    obj = db.instantiate("TestDerived");
    CHECK(obj != nullptr);
    delete obj;

    std::cout << "  ok: Abstract class handling\n";
}

// ============================================================================
// Test instantiation
// ============================================================================

static void testInstantiation() {
    std::cout << "\n-- Instantiation --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    // Instantiate TestNode
    fm::Object* node = db.instantiate("TestNode");
    CHECK(node != nullptr);
    if (node) {
        CHECK(node->getClass() == "TestNode");
        delete node;
    }

    // Instantiate TestScene
    fm::Object* scene = db.instantiate("TestScene");
    CHECK(scene != nullptr);
    if (scene) {
        CHECK(scene->getClass() == "TestScene");
        delete scene;
    }

    // Cannot instantiate unknown class
    fm::Object* bad = db.instantiate("UnknownClass");
    CHECK(bad == nullptr);

    // Cannot instantiate abstract class
    fm::Object* abs = db.instantiate("TestBase");
    CHECK(abs == nullptr);

    std::cout << "  ok: Instantiation\n";
}

// ============================================================================
// Test class hierarchy
// ============================================================================

static void testHierarchy() {
    std::cout << "\n-- Class Hierarchy --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    CHECK(db.isClassDerived("TestNode", "Object"));
    CHECK(db.isClassDerived("TestScene", "Object"));
    CHECK(db.isClassDerived("TestDerived", "TestBase"));
    CHECK(db.isClassDerived("TestDerived", "Object"));
    CHECK(!db.isClassDerived("Object", "TestNode"));
    CHECK(!db.isClassDerived("TestNode", "TestScene"));

    // is_a: same class
    CHECK(db.isClassDerived("TestNode", "TestNode"));

    // Get base class
    CHECK(db.getBaseClass("TestNode") == "Object");
    CHECK(db.getBaseClass("TestDerived") == "TestBase");
    CHECK(db.getBaseClass("Object") == "");

    // Invalid
    CHECK(db.getBaseClass("NonExistent") == "");

    std::cout << "  ok: Class hierarchy\n";
}

// ============================================================================
// Test Object::isClass
// ============================================================================

static void testObjectIsClass() {
    std::cout << "\n-- Object::isClass --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    fm::Object* node = db.instantiate("TestNode");
    CHECK(node != nullptr);
    if (node) {
        CHECK(node->isClass("TestNode"));
        CHECK(node->isClass("Object"));
        CHECK(!node->isClass("TestScene"));
        CHECK(!node->isClass("NonExistent"));
        delete node;
    }

    fm::Object* derived = db.instantiate("TestDerived");
    CHECK(derived != nullptr);
    if (derived) {
        CHECK(derived->isClass("TestDerived"));
        CHECK(derived->isClass("TestBase"));
        CHECK(derived->isClass("Object"));
        CHECK(!derived->isClass("TestNode"));
        delete derived;
    }

    std::cout << "  ok: Object::isClass\n";
}

// ============================================================================
// Test properties
// ============================================================================

static void testProperties() {
    std::cout << "\n-- Properties --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    // Register properties
    db.registerProperty("TestNode", "value", typeid(int), 42);
    db.registerProperty("TestNode", "name", typeid(std::string), std::string("default"));

    fm::Object* node = db.instantiate("TestNode");
    CHECK(node != nullptr);
    if (node) {
        CHECK(node->hasProperty("value"));
        CHECK(node->hasProperty("name"));
        CHECK(!node->hasProperty("missing"));

        // Get default values
        std::any val = node->getProperty("value");
        CHECK(val.type() == typeid(int));
        CHECK(std::any_cast<int>(val) == 42);

        std::any name = node->getProperty("name");
        CHECK(name.type() == typeid(std::string));
        CHECK(std::any_cast<std::string>(name) == "default");

        // Get property type
        CHECK(node->getPropertyType("value") == typeid(int));
        CHECK(node->getPropertyType("name") == typeid(std::string));

        // Set properties
        node->setProperty("value", 100);
        val = node->getProperty("value");
        CHECK(std::any_cast<int>(val) == 100);

        node->setProperty("name", std::string("custom"));
        name = node->getProperty("name");
        CHECK(std::any_cast<std::string>(name) == "custom");

        // Property names
        auto names = node->getPropertyNames();
        CHECK(names.size() == 2);
        bool hasValue = false, hasName = false;
        for (const auto& n : names) {
            if (n == "value") hasValue = true;
            if (n == "name") hasName = true;
        }
        CHECK(hasValue);
        CHECK(hasName);

        delete node;
    }

    std::cout << "  ok: Properties\n";
}

// ============================================================================
// Test property type mismatch
// ============================================================================

static void testPropertyTypeMismatch() {
    std::cout << "\n-- Property Type Mismatch --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    fm::Object* node = db.instantiate("TestNode");
    CHECK(node != nullptr);
    if (node) {
        bool threw = false;
        try {
            node->setProperty("value", std::string("wrong type"));
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);
        delete node;
    }

    std::cout << "  ok: Type mismatch throws\n";
}

// ============================================================================
// Test methods
// ============================================================================

static void testMethods() {
    std::cout << "\n-- Methods --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    // Register a method that increments an int property
    db.registerMethod("TestScene", "addOne",
        [](fm::Object& self, std::vector<std::any> args) -> std::any {
            int val = std::any_cast<int>(self.getProperty("counter"));
            return val + 1;
        });

    db.registerProperty("TestScene", "counter", typeid(int), 0);

    fm::Object* scene = db.instantiate("TestScene");
    CHECK(scene != nullptr);
    if (scene) {
        CHECK(scene->hasMethod("addOne"));
        CHECK(!scene->hasMethod("missingMethod"));

        // Call method
        std::any result = scene->call("addOne");
        CHECK(result.type() == typeid(int));
        CHECK(std::any_cast<int>(result) == 1);

        // Call again
        result = scene->call("addOne");
        CHECK(std::any_cast<int>(result) == 1);  // still 1, since we don't persist

        // Method names
        auto names = scene->getMethodNames();
        bool hasAddOne = false;
        for (const auto& n : names) {
            if (n == "addOne") hasAddOne = true;
        }
        CHECK(hasAddOne);

        // Call unknown method
        bool threw = false;
        try {
            scene->call("missingMethod");
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);

        delete scene;
    }

    std::cout << "  ok: Methods\n";
}

// ============================================================================
// Test property/method inheritance
// ============================================================================

static void testInheritedPropertiesAndMethods() {
    std::cout << "\n-- Inherited Properties & Methods --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    // Register property on base class
    db.registerProperty("TestBase", "baseProp", typeid(float), 1.0f);

    // Register a method on base class
    db.registerMethod("TestBase", "baseMethod",
        [](fm::Object& self, std::vector<std::any> args) -> std::any {
            return std::string("base");
        });

    // Derived should have access
    fm::Object* derived = db.instantiate("TestDerived");
    CHECK(derived != nullptr);
    if (derived) {
        CHECK(derived->hasProperty("baseProp"));
        CHECK(derived->hasMethod("baseMethod"));

        std::any val = derived->getProperty("baseProp");
        CHECK(std::any_cast<float>(val) == 1.0f);

        std::any result = derived->call("baseMethod");
        CHECK(std::any_cast<std::string>(result) == "base");

        // Property names include inherited
        auto names = derived->getPropertyNames();
        bool hasBaseProp = false;
        for (const auto& n : names) {
            if (n == "baseProp") hasBaseProp = true;
        }
        CHECK(hasBaseProp);

        // Method names include inherited
        auto methodNames = derived->getMethodNames();
        bool hasBaseMethod = false;
        for (const auto& n : methodNames) {
            if (n == "baseMethod") hasBaseMethod = true;
        }
        CHECK(hasBaseMethod);

        delete derived;
    }

    std::cout << "  ok: Inherited properties & methods\n";
}

// ============================================================================
// Test class names listing
// ============================================================================

static void testClassNames() {
    std::cout << "\n-- Class Names Listing --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    auto names = db.getClassNames();
    CHECK(!names.empty());

    bool hasTestNode = false, hasTestScene = false;
    for (const auto& n : names) {
        if (n == "TestNode") hasTestNode = true;
        if (n == "TestScene") hasTestScene = true;
    }
    CHECK(hasTestNode);
    CHECK(hasTestScene);

    // Sorted
    bool sorted = true;
    for (size_t i = 1; i < names.size(); ++i) {
        if (names[i-1] > names[i]) { sorted = false; break; }
    }
    CHECK(sorted);

    std::cout << "  ok: Class names listing (" << names.size() << " classes)\n";
}

// ============================================================================
// Test macros
// ============================================================================

class MacroTest : public fm::Object {
public:
    MacroTest() { setClassName("MacroTest"); }
    int macroValue = 0;
};

FM_REGISTER_CLASS(MacroTest, Object);
FM_REGISTER_PROPERTY(MacroTest, macroValue, int, 99);

static void testMacros() {
    std::cout << "\n-- Macros --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    // Trigger registration
    MacroTest_classdb_register();
    MacroTest_macroValue_prop_register();

    CHECK(db.hasClass("MacroTest"));

    fm::Object* obj = db.instantiate("MacroTest");
    CHECK(obj != nullptr);
    if (obj) {
        CHECK(obj->hasProperty("macroValue"));
        std::any val = obj->getProperty("macroValue");
        CHECK(std::any_cast<int>(val) == 99);
        delete obj;
    }

    std::cout << "  ok: Macros\n";
}

// ============================================================================
// Test clear
// ============================================================================

static void testClear() {
    std::cout << "\n-- Clear --\n";
    fm::ClassDB& db = fm::ClassDB::getInstance();

    size_t before = db.classCount();
    CHECK(before > 0);

    db.clear();
    CHECK(db.classCount() == 0);
    CHECK(!db.hasClass("TestNode"));

    std::cout << "  ok: Clear (" << before << " classes removed)\n";
}

// ============================================================================
// Main
// ============================================================================

int main() {
    std::cout << "=== FM Engine ClassDB Tests ===\n";

    testRegistration();
    testAbstractClasses();
    testInstantiation();
    testHierarchy();
    testObjectIsClass();
    testProperties();
    testPropertyTypeMismatch();
    testMethods();
    testInheritedPropertiesAndMethods();
    testClassNames();
    testMacros();
    testClear();

    std::cout << "\n=== Results: " << g_pass << " passed, " << g_fail << " failed ===\n";
    return g_fail > 0 ? 1 : 0;
}
