// ============================================================================
// FM Engine — Reflection System Test (Step 24b)
// ----------------------------------------------------------------------------
// Tests the reflection system: type registration, property registration,
// enum registration, runtime property get/set, method registration,
// serialization, and enum lookup.
// ============================================================================

#include "core/Reflection.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <any>

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) \
    do { \
        if (cond) { ++g_passed; std::printf("  ok: %s\n", msg); } \
        else { ++g_failed; std::printf("  FAIL: %s (line %d)\n", msg, __LINE__); } \
    } while(0)

#define SECTION(msg) std::printf("\n-- %s --\n", msg)

// Test enum.
enum class Color {
    Red    = 0,
    Green  = 1,
    Blue   = 2,
    Black  = 3,
};

REFLECT_ENUM_VALUES(Color, "int32",
    {"Red", 0}, {"Green", 1}, {"Blue", 2}, {"Black", 3})

// Test class with reflected properties.
struct Transform {
    float x       = 0.0f;
    float y       = 0.0f;
    float z       = 0.0f;
    float scale   = 1.0f;
    bool  visible = true;
    std::string   name = "unnamed";
    Color         color = Color::Red;
    const int     id = 42;  // readonly field for testing

    void setPosition(float nx, float ny, float nz) {
        x = nx; y = ny; z = nz;
    }
};

REFLECT_TYPE(Transform, Class)
REFLECT_PROPERTY(Transform, y, float)
REFLECT_PROPERTY(Transform, z, float)
REFLECT_PROPERTY(Transform, visible, bool)
REFLECT_PROPERTY(Transform, name, std::string)
REFLECT_PROPERTY(Transform, color, Color)
REFLECT_PROPERTY_LABEL(Transform, x, float, "X Position")
REFLECT_PROPERTY_RANGE(Transform, scale, float, 0.0f, 100.0f)
REFLECT_PROPERTY_READONLY(Transform, id, int)
REFLECT_METHOD(Transform, setPosition)

// Simple counter class for property/method tests.
struct Counter {
    int value = 0;

    void increment(int amount) { value += amount; }
    void reset() { value = 0; }
    int get() const { return value; }
};

REFLECT_TYPE(Counter, Class)
REFLECT_PROPERTY(Counter, value, int)
REFLECT_METHOD(Counter, increment)
REFLECT_METHOD(Counter, reset)

int main() {
    std::printf("=== Reflection 24b: Type System + Properties ===\n");
    fm::TypeRegistry& reg = fm::TypeRegistry::instance();

    // ---- Type Registration ----
    SECTION("Type Registration");

    const fm::TypeDescriptor* t = reg.getType("Transform");
    CHECK(t != nullptr, "Transform type is registered");
    if (t) {
        CHECK(t->name == "Transform", "Transform type name correct");
        CHECK(t->size == sizeof(Transform), "Transform type size correct");
        CHECK(t->alignment == alignof(Transform), "Transform alignment correct");
        CHECK(t->kind == fm::TypeKind::Class, "Transform kind is Class");
    }

    const fm::TypeDescriptor* c = reg.getType("Counter");
    CHECK(c != nullptr, "Counter type is registered");
    if (c) {
        CHECK(c->name == "Counter", "Counter type name correct");
        CHECK(c->kind == fm::TypeKind::Class, "Counter kind is Class");
    }

    CHECK(reg.hasType("Transform"), "hasType(Transform) true");
    CHECK(!reg.hasType("NonexistentType"), "hasType(NonexistentType) false");

    // ---- Property Registration ----
    SECTION("Property Registration");

    auto& transformProps = reg.getProperties("Transform");
    CHECK(!transformProps.empty(), "Transform has properties");
    CHECK(transformProps.size() >= 8, "Transform has at least 8 properties");

    const fm::PropertyDescriptor* px = reg.findProperty("Transform", "x");
    CHECK(px != nullptr, "Property 'x' found");
    if (px) {
        CHECK(px->kind == fm::TypeKind::Float, "Property 'x' is Float");
        CHECK(px->offset >= 0, "Property 'x' has valid offset");
        CHECK(px->size == sizeof(float), "Property 'x' size correct");
    }

    const fm::PropertyDescriptor* pvisible = reg.findProperty("Transform", "visible");
    CHECK(pvisible != nullptr, "Property 'visible' found");
    if (pvisible) {
        CHECK(pvisible->kind == fm::TypeKind::Bool, "Property 'visible' is Bool");
    }

    const fm::PropertyDescriptor* pname = reg.findProperty("Transform", "name");
    CHECK(pname != nullptr, "Property 'name' found");
    if (pname) {
        CHECK(pname->kind == fm::TypeKind::String, "Property 'name' is String");
    }

    const fm::PropertyDescriptor* pcolor = reg.findProperty("Transform", "color");
    CHECK(pcolor != nullptr, "Property 'color' found");
    if (pcolor) {
        CHECK(pcolor->kind == fm::TypeKind::Enum, "Property 'color' is Enum");
    }

    // Label.
    if (px) {
        CHECK(px->label() == "X Position", "Property 'x' label is 'X Position'");
    }

    // Range.
    const fm::PropertyDescriptor* pscale = reg.findProperty("Transform", "scale");
    if (pscale) {
        CHECK(pscale->hasRange, "Property 'scale' has range");
        CHECK(pscale->min == 0.0f, "Property 'scale' min is 0");
        CHECK(pscale->max == 100.0f, "Property 'scale' max is 100");
    }

    // Readonly.
    const fm::PropertyDescriptor* pid = reg.findProperty("Transform", "id");
    CHECK(pid != nullptr, "Property 'id' found");
    if (pid) {
        CHECK(pid->readonly, "Property 'id' is readonly");
    }

    CHECK(reg.findProperty("Transform", "nonexistent") == nullptr,
          "Nonexistent property returns nullptr");

    // ---- Enum Registration ----
    SECTION("Enum Registration");

    const fm::EnumDescriptor* colorEnum = reg.getEnum("Color");
    CHECK(colorEnum != nullptr, "Color enum is registered");
    if (colorEnum) {
        CHECK(colorEnum->name == "Color", "Color enum name correct");
        CHECK(colorEnum->values.size() == 4, "Color enum has 4 values");
        CHECK(colorEnum->underlyingMin == 0, "Color enum min is 0");
        CHECK(colorEnum->underlyingMax == 3, "Color enum max is 3");

        const fm::EnumValue* red = colorEnum->find(0);
        CHECK(red != nullptr, "Color enum value 0 found");
        if (red) CHECK(red->name == "Red", "Color value 0 is 'Red'");

        const fm::EnumValue* green = colorEnum->find(1);
        CHECK(green != nullptr, "Color enum value 1 found");
        if (green) CHECK(green->name == "Green", "Color value 1 is 'Green'");

        const fm::EnumValue* blue = colorEnum->findByName("Blue");
        CHECK(blue != nullptr, "Color enum 'Blue' found by name");
        if (blue) CHECK(blue->value == 2, "Color 'Blue' value is 2");

        CHECK(colorEnum->isValid(0), "Color enum 0 is valid");
        CHECK(colorEnum->isValid(3), "Color enum 3 is valid");
        CHECK(!colorEnum->isValid(99), "Color enum 99 is invalid");
    }

    CHECK(reg.hasEnum("Color"), "hasEnum(Color) true");
    CHECK(!reg.hasEnum("NonexistentEnum"), "hasEnum(NonexistentEnum) false");

    // ---- Runtime Property Get ----
    SECTION("Runtime Property Get");

    Transform tf;
    tf.x = 5.0f;
    tf.y = 3.0f;
    tf.z = 4.0f;
    tf.scale = 2.0f;
    tf.visible = false;
    tf.name = "Entity1";
    tf.color = Color::Green;

    std::any val;

    CHECK(reg.getProperty(tf, "Transform", "x", val), "getProperty x succeeds");
    CHECK(val.type() == typeid(float), "getProperty x returns float");
    CHECK(std::abs(std::any_cast<float>(val) - 5.0f) < 0.001f, "getProperty x == 5.0");

    CHECK(reg.getProperty(tf, "Transform", "y", val), "getProperty y succeeds");
    CHECK(std::abs(std::any_cast<float>(val) - 3.0f) < 0.001f, "getProperty y == 3.0");

    CHECK(reg.getProperty(tf, "Transform", "visible", val), "getProperty visible succeeds");
    CHECK(val.type() == typeid(bool), "getProperty visible returns bool");
    CHECK(std::any_cast<bool>(val) == false, "getProperty visible == false");

    CHECK(reg.getProperty(tf, "Transform", "name", val), "getProperty name succeeds");
    CHECK(val.type() == typeid(std::string), "getProperty name returns string");
    CHECK(std::any_cast<std::string>(val) == "Entity1", "getProperty name == 'Entity1'");

    CHECK(reg.getProperty(tf, "Transform", "color", val), "getProperty color succeeds");
    CHECK(val.type() == typeid(int64_t), "getProperty color returns int64_t");
    CHECK(std::any_cast<int64_t>(val) == 1, "getProperty color == 1 (Green)");

    CHECK(!reg.getProperty(tf, "Transform", "nonexistent", val),
          "getProperty nonexistent returns false");

    // ---- Runtime Property Set ----
    SECTION("Runtime Property Set");

    CHECK(reg.setProperty(tf, "Transform", "x", 10.0f), "setProperty x succeeds");
    CHECK(tf.x == 10.0f, "setProperty x changed value");

    CHECK(reg.setProperty(tf, "Transform", "scale", 5.0f), "setProperty scale succeeds");
    CHECK(tf.scale == 5.0f, "setProperty scale changed value");

    CHECK(reg.setProperty(tf, "Transform", "visible", true), "setProperty visible succeeds");
    CHECK(tf.visible == true, "setProperty visible changed value");

    CHECK(reg.setProperty(tf, "Transform", "name", std::string("Updated")),
          "setProperty name succeeds");
    CHECK(tf.name == "Updated", "setProperty name changed value");

    CHECK(reg.setProperty(tf, "Transform", "color", int64_t(2)), "setProperty color succeeds");
    CHECK(tf.color == Color::Blue, "setProperty color changed value");

    // Wrong type should fail.
    CHECK(!reg.setProperty(tf, "Transform", "x", std::string("not a float")),
          "setProperty x with string fails");

    CHECK(!reg.setProperty(tf, "Transform", "nonexistent", 1.0f),
          "setProperty nonexistent fails");

    // ---- Readonly Property ----
    SECTION("Readonly Property");

    CHECK(!reg.setProperty(tf, "Transform", "id", int64_t(99)),
          "setProperty on readonly 'id' fails");

    // ---- Serialization ----
    SECTION("Serialization");

    std::string serialized = reg.serialize(tf, "Transform");
    CHECK(!serialized.empty(), "serialize returns non-empty string");
    CHECK(serialized.find("x=") != std::string::npos, "serialized contains x");
    CHECK(serialized.find("y=") != std::string::npos, "serialized contains y");
    CHECK(serialized.find("name=") != std::string::npos, "serialized contains name");
    CHECK(serialized.find("Updated") != std::string::npos, "serialized contains name value");

    // ---- Method Registration ----
    SECTION("Method Registration");

    auto& transformMethods = reg.getMethods("Transform");
    CHECK(!transformMethods.empty(), "Transform has methods");

    const fm::MethodDescriptor* setPos = reg.findMethod("Transform", "setPosition");
    CHECK(setPos != nullptr, "Method 'setPosition' found");
    if (setPos) {
        CHECK(setPos->name == "setPosition", "Method name correct");
    }

    auto& counterMethods = reg.getMethods("Counter");
    CHECK(!counterMethods.empty(), "Counter has methods");

    const fm::MethodDescriptor* incMethod = reg.findMethod("Counter", "increment");
    CHECK(incMethod != nullptr, "Method 'increment' found");

    const fm::MethodDescriptor* resetMethod = reg.findMethod("Counter", "reset");
    CHECK(resetMethod != nullptr, "Method 'reset' found");

    CHECK(reg.findMethod("Transform", "nonexistent") == nullptr,
          "Nonexistent method returns nullptr");

    // ---- Counter Property Access ----
    SECTION("Counter Property Access");

    Counter cnt;
    cnt.value = 42;

    std::any cval;
    CHECK(reg.getProperty(cnt, "Counter", "value", cval), "getProperty Counter value succeeds");
    CHECK(cval.type() == typeid(int64_t), "Counter value returns int64_t");
    CHECK(std::any_cast<int64_t>(cval) == 42, "Counter value == 42");

    CHECK(reg.setProperty(cnt, "Counter", "value", int64_t(100)), "setProperty Counter value succeeds");
    CHECK(cnt.value == 100, "Counter value set to 100");

    // ---- Display Names ----
    SECTION("Display Names");

    const fm::PropertyDescriptor* py = reg.findProperty("Transform", "y");
    if (py) {
        CHECK(py->label() == "y", "Property 'y' label defaults to name");
    }

    // ---- Summary ----
    std::printf("\n--- Results: %d passed, %d failed ---\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
