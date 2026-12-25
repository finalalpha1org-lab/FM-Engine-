// FM Engine test: Godot core ports batch 7 — MethodInfo.
#include <core/MethodInfo.h>

#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testMethodInfo() {
    fm::MethodInfo mi("set_position",
        fm::PropertyInfo(fm::PROPERTY_TYPE_VECTOR3, "ret"));
    mi.id = 42;
    mi.flags = fm::METHOD_FLAG_CONST;

    CHECK(mi.name == "set_position", "name is set_position");
    CHECK(mi.id == 42, "id is 42");
    CHECK(mi.flags == fm::METHOD_FLAG_CONST, "flags is CONST");
    CHECK(mi.returnVal.name == "ret", "return val name ret");

    // Arguments
    mi.arguments.push_back(
        fm::PropertyInfo(fm::PROPERTY_TYPE_FLOAT, "x"));
    mi.arguments.push_back(
        fm::PropertyInfo(fm::PROPERTY_TYPE_FLOAT, "y"));
    mi.arguments.push_back(
        fm::PropertyInfo(fm::PROPERTY_TYPE_FLOAT, "z"));
    CHECK(mi.arguments.size() == 3, "3 arguments");

    // Default arguments
    mi.defaultArguments.push_back(fm::JSONValue(0.0));
    mi.defaultArguments.push_back(fm::JSONValue(0.0));
    mi.defaultArguments.push_back(fm::JSONValue(0.0));

    // getArgumentMeta
    CHECK(mi.getArgumentMeta(-1) == 0, "return meta 0");
    CHECK(mi.getArgumentMeta(0) == 0, "arg 0 meta 0");
    CHECK(mi.getArgumentMeta(10) == 0, "out of range meta 0");

    // Equality
    fm::MethodInfo mi2("set_position",
        fm::PropertyInfo(fm::PROPERTY_TYPE_VECTOR3, "ret"));
    mi2.id = 42;
    mi2.flags = fm::METHOD_FLAG_CONST;
    mi2.arguments.push_back(
        fm::PropertyInfo(fm::PROPERTY_TYPE_FLOAT, "x"));
    mi2.arguments.push_back(
        fm::PropertyInfo(fm::PROPERTY_TYPE_FLOAT, "y"));
    mi2.arguments.push_back(
        fm::PropertyInfo(fm::PROPERTY_TYPE_FLOAT, "z"));
    CHECK(mi == mi2, "equality by id + name");

    fm::MethodInfo mi3("get_position");
    CHECK(mi != mi3, "inequality");

    // Less-than
    fm::MethodInfo mi4("foo");
    mi4.id = 1;
    CHECK(mi4 < mi, "id 1 < id 42");
    CHECK(!(mi < mi4), "id 42 > id 1");

    // toDict / fromDict round-trip
    fm::Dictionary d = mi.toDict();
    CHECK(d.has("name"), "dict has name");
    CHECK(d.has("return_val"), "dict has return_val");
    CHECK(d.has("flags"), "dict has flags");
    CHECK(d.has("id"), "dict has id");
    CHECK(d.has("arguments"), "dict has arguments");

    fm::MethodInfo mi5 = fm::MethodInfo::fromDict(d);
    CHECK(mi5.name == "set_position", "round-trip name");
    CHECK(mi5.id == 42, "round-trip id");
    CHECK(mi5.flags == fm::METHOD_FLAG_CONST, "round-trip flags");
    CHECK(mi5.arguments.size() == 3, "round-trip 3 arguments");
    CHECK(mi5.arguments[0].name == "x", "round-trip arg 0 name");
    CHECK(mi5.arguments[1].name == "y", "round-trip arg 1 name");
    CHECK(mi5.arguments[2].name == "z", "round-trip arg 2 name");

    // Compatibility hash
    std::uint32_t hash = mi.getCompatibilityHash();
    CHECK(hash > 0, "compatibility hash > 0");
    std::uint32_t hash2 = mi2.getCompatibilityHash();
    CHECK(hash == hash2, "same method same hash");

    // Default MethodInfo
    fm::MethodInfo def;
    CHECK(def.name.empty(), "default name empty");
    CHECK(def.id == 0, "default id 0");
    CHECK(def.flags == fm::METHOD_FLAGS_DEFAULT, "default flags");
}

int main() {
    testMethodInfo();

    std::printf("\nGodot core batch 7 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
