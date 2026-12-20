// ============================================================================
// FM Engine — ClassDB: Runtime Class Registry (Step 28b)
// ----------------------------------------------------------------------------
// A runtime class registry system providing:
//   - Class registration with name, base class, constructor
//   - Runtime instance creation by class name
//   - Class hierarchy introspection (is_a, get_base_class)
//   - Property binding (get/set by name, typed)
//   - Method binding (invoke by name with variadic args)
//   - Object base class with class_name/is_class/get/set/call
//   - Global ClassDB singleton for registration and lookup
//
// This complements the Reflection system (engine/core/Reflection.h) by
// providing a higher-level class registry with runtime instance creation,
// inheritance checking, and script-friendly method/property invocation.
// Ported from Godot ClassDB concepts (MIT).
// ============================================================================
#pragma once

#include <core/Logger.h>

#include <any>
#include <functional>
#include <memory>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace fm {

class Object;

// ============================================================================
// Property Descriptor (for ClassDB)
// ============================================================================

struct ClassProperty {
    std::string name;
    std::type_index type;
    std::any    defaultValue;

    ClassProperty(std::string n, std::type_index t, std::any dv)
        : name(std::move(n)), type(t), defaultValue(std::move(dv)) {}
};

// ============================================================================
// Method Descriptor (for ClassDB)
// ============================================================================

struct ClassMethod {
    std::string name;
    // Invokes the method on the given object with any arguments.
    std::function<std::any(Object&, std::vector<std::any>)> invoke;
};

// ============================================================================
// Object — base class for all ClassDB-registered objects
// ============================================================================

class Object {
public:
    virtual ~Object() = default;

    // Returns the registered class name of this object.
    virtual std::string getClass() const { return class_name_; }

    // Returns true if this object's class is or derives from the named class.
    bool isClass(const std::string& className) const;

    // Returns true if the class has a property with the given name.
    bool hasProperty(const std::string& name) const;

    // Get a property value by name. Throws if not found.
    std::any getProperty(const std::string& name) const;

    // Set a property value by name. Throws if not found.
    void setProperty(const std::string& name, std::any value);

    // Get the type index of a property by name. Throws if not found.
    std::type_index getPropertyType(const std::string& name) const;

    // Returns true if the class has a method with the given name.
    bool hasMethod(const std::string& name) const;

    // Call a method by name with arguments. Returns the result.
    std::any call(const std::string& name, std::vector<std::any> args = {});

    // Returns the property names for this object's class.
    std::vector<std::string> getPropertyNames() const;

    // Returns the method names for this object's class.
    std::vector<std::string> getMethodNames() const;

    // Sets the class name (called by ClassDB on registration / instantiation).
    void setClassName(const std::string& name) { class_name_ = name; }

protected:
    std::string class_name_ = "Object";
    std::unordered_map<std::string, std::any> propertyOverrides_;
};

// ============================================================================
// ClassInfo — metadata for a registered class
// ============================================================================

struct ClassInfo {
    std::string name;
    std::string baseClass;        // base class name, empty for root classes
    bool canInstantiate = false;  // whether instances can be created at runtime

    // Factory function that creates a new instance
    std::function<Object*()> constructor;

    // Properties
    std::vector<ClassProperty> properties;

    // Methods
    std::vector<ClassMethod> methods;

    // Find a property by name
    const ClassProperty* findProperty(const std::string& name) const {
        for (const auto& p : properties) {
            if (p.name == name) return &p;
        }
        return nullptr;
    }

    // Find a method by name
    const ClassMethod* findMethod(const std::string& name) const {
        for (const auto& m : methods) {
            if (m.name == name) return &m;
        }
        return nullptr;
    }
};

// ============================================================================
// ClassDB — global class registry
// ============================================================================

class ClassDB {
public:
    // Get the global singleton instance.
    static ClassDB& getInstance();

    // Register a class with its name, base class, and constructor.
    void registerClass(const std::string& name,
                       const std::string& baseClass,
                       std::function<Object*()> ctor,
                       bool canInstantiate = true);

    // Register a class without a constructor (abstract / non-instantiable).
    void registerAbstract(const std::string& name,
                          const std::string& baseClass);

    // Register a property for a class.
    void registerProperty(const std::string& className,
                          const std::string& propName,
                          std::type_index type,
                          std::any defaultValue);

    // Register a method for a class.
    void registerMethod(const std::string& className,
                        const std::string& methodName,
                        std::function<std::any(Object&, std::vector<std::any>)> invoke);

    // Instantiate a class by name. Returns nullptr if not found or not instantiable.
    Object* instantiate(const std::string& className) const;

    // Check if a class is registered.
    bool hasClass(const std::string& className) const;

    // Get class info by name. Returns nullptr if not found.
    const ClassInfo* getClass(const std::string& className) const;

    // Check if className is a class or derives from baseName.
    bool isClassDerived(const std::string& className,
                        const std::string& baseName) const;

    // Get the immediate base class name.
    std::string getBaseClass(const std::string& className) const;

    // Get the list of all registered class names (sorted).
    std::vector<std::string> getClassNames() const;

    // Get the number of registered classes.
    size_t classCount() const { return classes_.size(); }

    // Clear all registered classes (for testing).
    void clear();

private:
    ClassDB() {
        // Register the root Object class
        ClassInfo root;
        root.name = "Object";
        root.baseClass = "";
        root.canInstantiate = true;
        root.constructor = []() -> Object* { return new Object(); };
        classes_["Object"] = std::move(root);
    }

    std::unordered_map<std::string, ClassInfo> classes_;
};

// ============================================================================
// Macros for easy registration
// ============================================================================

// Register a class with a constructor.
#define FM_REGISTER_CLASS(ClassName, BaseClass)                        \
    static bool ClassName##_classdb_registered = false;                \
    static void ClassName##_classdb_register() {                       \
        if (ClassName##_classdb_registered) return;                    \
        ClassName##_classdb_registered = true;                         \
        fm::ClassDB::getInstance().registerClass(                      \
            #ClassName, #BaseClass,                                    \
            []() -> fm::Object* { return new ClassName(); });          \
    }

// Register an abstract (non-instantiable) class.
#define FM_REGISTER_ABSTRACT_CLASS(ClassName, BaseClass)              \
    static bool ClassName##_classdb_registered = false;                \
    static void ClassName##_classdb_register() {                       \
        if (ClassName##_classdb_registered) return;                    \
        ClassName##_classdb_registered = true;                         \
        fm::ClassDB::getInstance().registerAbstract(                   \
            #ClassName, #BaseClass);                                  \
    }

// Register a property on a class.
#define FM_REGISTER_PROPERTY(ClassName, PropName, PropType, DefaultVal) \
    static bool ClassName##_##PropName##_prop_registered = false;     \
    static void ClassName##_##PropName##_prop_register() {            \
        if (ClassName##_##PropName##_prop_registered) return;          \
        ClassName##_##PropName##_prop_registered = true;               \
        fm::ClassDB::getInstance().registerProperty(                   \
            #ClassName, #PropName,                                     \
            std::type_index(typeid(PropType)),                        \
            std::any(DefaultVal));                                    \
    }

// Register a method on a class.
#define FM_REGISTER_METHOD(ClassName, MethodName)                     \
    static bool ClassName##_##MethodName##_method_registered = false; \
    static void ClassName##_##MethodName##_method_register() {        \
        if (ClassName##_##MethodName##_method_registered) return;     \
        ClassName##_##MethodName##_method_registered = true;          \
        fm::ClassDB::getInstance().registerMethod(                    \
            #ClassName, #MethodName,                                  \
            [](fm::Object& self, std::vector<std::any> args) -> std::any { \
                return std::any();                                     \
            });                                                       \
    }

} // namespace fm
