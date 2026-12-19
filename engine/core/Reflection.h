// ============================================================================
// FM Engine — Reflection System (Step 24b)
// ----------------------------------------------------------------------------
// A lightweight runtime type reflection system for editor property editing,
// serialization, and debugging.
//
// Provides:
//   - TypeDescriptor: runtime type info (name, size, alignment, kind)
//   - PropertyDescriptor: member variable info (name, type, offset)
//   - MethodDescriptor: member function info (name, signature, invoke)
//   - EnumDescriptor: enum type info with named values
//   - TypeRegistry: central registry for all registered types
//   - Macros: REFLECT_TYPE, REFLECT_PROPERTY, REFLECT_ENUM for easy setup
//   - Runtime access: getProperty/setProperty, invokeMethod, enum values
//
// The system is header-only and uses offset-based property access so it
// works with any type without virtual inheritance requirements.
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <any>
#include <type_traits>
#include <tuple>
#include <utility>

namespace fm {

// ============================================================================
// Type kind
// ============================================================================

enum class TypeKind {
    Void,
    Bool,
    Integer,
    Float,
    Enum,
    String,
    Pointer,
    Class,
    Array,
    Unknown,
};

// ============================================================================
// TypeDescriptor
// ============================================================================

struct TypeDescriptor {
    std::string name;
    size_t      size = 0;
    size_t      alignment = 0;
    TypeKind    kind = TypeKind::Unknown;
    std::string enumType;   // if kind == Enum, the underlying type name
    bool        isAbstract = false;

    const TypeDescriptor* base = nullptr;  // base class descriptor (if any)
};

// ============================================================================
// PropertyDescriptor
// ============================================================================

struct PropertyDescriptor {
    std::string name;
    std::string typeName;   // name of the type this property holds
    TypeKind     kind = TypeKind::Unknown;
    size_t       offset = 0;  // byte offset from object start
    size_t       size = 0;    // byte size of the property value
    bool         readonly = false;
    std::string  displayName;  // human-readable label (defaults to name)
    double       min = -3.4e38;
    double       max = 3.4e38;
    bool         hasRange = false;  // min/max are meaningful
    std::string  enumType;   // if kind == Enum, the enum type name

    std::string label() const { return displayName.empty() ? name : displayName; }
};

// ============================================================================
// MethodDescriptor
// ============================================================================

struct MethodDescriptor {
    std::string name;
    std::string signature;  // human-readable signature string
    size_t      index = 0;  // method index for invocation
    // Invoker: takes an object pointer and an argument pack.
    std::function<void(void*, std::vector<std::any>&)> invoker;
};

// ============================================================================
// EnumDescriptor
// ============================================================================

struct EnumValue {
    std::string   name;
    int64_t       value = 0;
};

struct EnumDescriptor {
    std::string   name;
    std::string   underlyingType;  // e.g. "int32"
    int64_t       underlyingMin = 0;
    int64_t       underlyingMax = 0;
    std::vector<EnumValue> values;

    const EnumValue* find(int64_t val) const {
        for (const auto& v : values)
            if (v.value == val) return &v;
        return nullptr;
    }

    const EnumValue* findByName(const std::string& name) const {
        for (const auto& v : values)
            if (v.name == name) return &v;
        return nullptr;
    }

    bool isValid(int64_t val) const { return find(val) != nullptr; }
};

// ============================================================================
// TypeRegistry
// ============================================================================

class TypeRegistry {
public:
    static TypeRegistry& instance() {
        static TypeRegistry reg;
        return reg;
    }

    // ---- Type registration ----

    void registerType(const TypeDescriptor& desc) {
        types_[desc.name] = desc;
    }

    const TypeDescriptor* getType(const std::string& name) const {
        auto it = types_.find(name);
        return it != types_.end() ? &it->second : nullptr;
    }

    bool hasType(const std::string& name) const {
        return types_.find(name) != types_.end();
    }

    // ---- Property registration ----

    void registerProperty(const std::string& typeName,
                          const PropertyDescriptor& prop) {
        properties_[typeName].push_back(prop);
    }

    const std::vector<PropertyDescriptor>& getProperties(
        const std::string& typeName) const {
        auto it = properties_.find(typeName);
        if (it != properties_.end()) return it->second;
        static const std::vector<PropertyDescriptor> empty;
        return empty;
    }

    const PropertyDescriptor* findProperty(const std::string& typeName,
                                            const std::string& propName) const {
        auto it = properties_.find(typeName);
        if (it == properties_.end()) return nullptr;
        for (const auto& p : it->second)
            if (p.name == propName) return &p;
        return nullptr;
    }

    // ---- Method registration ----

    void registerMethod(const std::string& typeName,
                        const MethodDescriptor& method) {
        methods_[typeName].push_back(method);
    }

    const std::vector<MethodDescriptor>& getMethods(
        const std::string& typeName) const {
        auto it = methods_.find(typeName);
        if (it != methods_.end()) return it->second;
        static const std::vector<MethodDescriptor> empty;
        return empty;
    }

    const MethodDescriptor* findMethod(const std::string& typeName,
                                        const std::string& methodName) const {
        auto it = methods_.find(typeName);
        if (it == methods_.end()) return nullptr;
        for (const auto& m : it->second)
            if (m.name == methodName) return &m;
        return nullptr;
    }

    // ---- Enum registration ----

    void registerEnum(const EnumDescriptor& desc) {
        enums_[desc.name] = desc;
    }

    const EnumDescriptor* getEnum(const std::string& name) const {
        auto it = enums_.find(name);
        return it != enums_.end() ? &it->second : nullptr;
    }

    bool hasEnum(const std::string& name) const {
        return enums_.find(name) != enums_.end();
    }

    // ---- Runtime property access ----

    template <typename T>
    bool getProperty(T& obj, const std::string& typeName,
                     const std::string& propName, std::any& out) const {
        const PropertyDescriptor* p = findProperty(typeName, propName);
        if (!p) return false;
        char* base = reinterpret_cast<char*>(&obj);
        char* ptr = base + p->offset;

        // Dispatch on kind for known types.
        switch (p->kind) {
            case TypeKind::Bool: {
                out = *reinterpret_cast<bool*>(ptr);
                return true;
            }
            case TypeKind::Integer: {
                if (p->size <= 4) {
                    int32_t v = *reinterpret_cast<int32_t*>(ptr);
                    out = static_cast<int64_t>(v);
                } else {
                    out = *reinterpret_cast<int64_t*>(ptr);
                }
                return true;
            }
            case TypeKind::Float: {
                out = *reinterpret_cast<float*>(ptr);
                return true;
            }
            case TypeKind::String: {
                out = *reinterpret_cast<std::string*>(ptr);
                return true;
            }
            case TypeKind::Enum: {
                if (p->size <= 4) {
                    int32_t v = *reinterpret_cast<int32_t*>(ptr);
                    out = static_cast<int64_t>(v);
                } else {
                    out = *reinterpret_cast<int64_t*>(ptr);
                }
                return true;
            }
            default:
                // Unknown kinds (custom classes) can't be safely extracted
                // via std::any without type knowledge at runtime.
                return false;
        }
    }

    template <typename T>
    bool setProperty(T& obj, const std::string& typeName,
                     const std::string& propName, const std::any& value) {
        const PropertyDescriptor* p = findProperty(typeName, propName);
        if (!p || p->readonly) return false;
        char* base = reinterpret_cast<char*>(&obj);
        char* ptr = base + p->offset;

        switch (p->kind) {
            case TypeKind::Bool:
                if (value.type() == typeid(bool))
                    *reinterpret_cast<bool*>(ptr) = std::any_cast<bool>(value);
                else return false;
                return true;
            case TypeKind::Integer:
                if (value.type() == typeid(int64_t)) {
                    int64_t v = std::any_cast<int64_t>(value);
                    if (p->size <= 4)
                        *reinterpret_cast<int32_t*>(ptr) = static_cast<int32_t>(v);
                    else
                        *reinterpret_cast<int64_t*>(ptr) = v;
                    return true;
                }
                return false;
            case TypeKind::Float:
                if (value.type() == typeid(float))
                    *reinterpret_cast<float*>(ptr) = std::any_cast<float>(value);
                else if (value.type() == typeid(double))
                    *reinterpret_cast<float*>(ptr) = static_cast<float>(std::any_cast<double>(value));
                else return false;
                return true;
            case TypeKind::String:
                if (value.type() == typeid(std::string))
                    *reinterpret_cast<std::string*>(ptr) = std::any_cast<std::string>(value);
                else return false;
                return true;
            case TypeKind::Enum:
                if (value.type() == typeid(int64_t)) {
                    int64_t v = std::any_cast<int64_t>(value);
                    if (p->size <= 4)
                        *reinterpret_cast<int32_t*>(ptr) = static_cast<int32_t>(v);
                    else
                        *reinterpret_cast<int64_t*>(ptr) = v;
                    return true;
                }
                return false;
            default:
                return false;
        }
    }

    // ---- Runtime method invocation ----

    template <typename T>
    bool invokeMethod(T& obj, const std::string& typeName,
                      const std::string& methodName,
                      std::vector<std::any>& args,
                      std::any& result) {
        const MethodDescriptor* m = findMethod(typeName, methodName);
        if (!m || !m->invoker) return false;
        m->invoker(&obj, args);
        return true;
    }

    // ---- Serialization helpers ----

    // Serialize all properties of an object to a string (key=value pairs).
    template <typename T>
    std::string serialize(T& obj, const std::string& typeName) const {
        std::string result;
        for (const auto& p : getProperties(typeName)) {
            result += p.name + "=";
            std::any val;
            if (getProperty(obj, typeName, p.name, val)) {
                result += anyToString(val);
            }
            result += ";";
        }
        return result;
    }

    static std::string anyToString(const std::any& val) {
        if (val.type() == typeid(bool))
            return std::any_cast<bool>(val) ? "true" : "false";
        if (val.type() == typeid(int))
            return std::to_string(std::any_cast<int>(val));
        if (val.type() == typeid(int64_t))
            return std::to_string(std::any_cast<int64_t>(val));
        if (val.type() == typeid(float))
            return std::to_string(std::any_cast<float>(val));
        if (val.type() == typeid(double))
            return std::to_string(std::any_cast<double>(val));
        if (val.type() == typeid(std::string))
            return std::any_cast<std::string>(val);
        return "<unknown>";
    }

private:
    TypeRegistry() = default;

    std::unordered_map<std::string, TypeDescriptor>          types_;
    std::unordered_map<std::string, std::vector<PropertyDescriptor>> properties_;
    std::unordered_map<std::string, std::vector<MethodDescriptor>>    methods_;
    std::unordered_map<std::string, EnumDescriptor>          enums_;
};

// ============================================================================
// Macros for type registration
// ============================================================================

// Register a type descriptor.
#define REFLECT_TYPE(Type, Kind)                                          \
    namespace {                                                         \
    struct Type##_ReflectionRegistrar {                                  \
        Type##_ReflectionRegistrar() {                                  \
            fm::TypeDescriptor d;                                      \
            d.name = #Type;                                            \
            d.size = sizeof(Type);                                      \
            d.alignment = alignof(Type);                               \
            d.kind = fm::TypeKind::Kind;                               \
            fm::TypeRegistry::instance().registerType(d);               \
        }                                                              \
    } Type##_reflection_instance;                                      \
    }

// Register a property of a type.
#define REFLECT_PROPERTY(Type, Property, PropertyType)                 \
    namespace {                                                         \
    struct Type##_##Property##_ReflectionRegistrar {                   \
        Type##_##Property##_ReflectionRegistrar() {                    \
            fm::PropertyDescriptor p;                                  \
            p.name = #Property;                                        \
            p.typeName = #PropertyType;                                \
            p.offset = offsetof(Type, Property);                       \
            p.size = sizeof(PropertyType);                             \
            p.kind = fm::reflection_type_kind<PropertyType>::value;    \
            fm::TypeRegistry::instance().registerProperty(#Type, p);   \
        }                                                              \
    } Type##_##Property##_reflection_instance;                        \
    }

// Register a property with a display name.
#define REFLECT_PROPERTY_LABEL(Type, Property, PropertyType, Label)   \
    namespace {                                                         \
    struct Type##_##Property##_ReflectionRegistrar {                   \
        Type##_##Property##_ReflectionRegistrar() {                    \
            fm::PropertyDescriptor p;                                  \
            p.name = #Property;                                        \
            p.typeName = #PropertyType;                                \
            p.offset = offsetof(Type, Property);                       \
            p.size = sizeof(PropertyType);                             \
            p.kind = fm::reflection_type_kind<PropertyType>::value;    \
            p.displayName = Label;                                     \
            fm::TypeRegistry::instance().registerProperty(#Type, p);   \
        }                                                              \
    } Type##_##Property##_reflection_instance;                        \
    }

// Register a property with min/max range.
#define REFLECT_PROPERTY_RANGE(Type, Property, PropertyType, Min, Max) \
    namespace {                                                         \
    struct Type##_##Property##_ReflectionRegistrar {                   \
        Type##_##Property##_ReflectionRegistrar() {                    \
            fm::PropertyDescriptor p;                                  \
            p.name = #Property;                                        \
            p.typeName = #PropertyType;                                \
            p.offset = offsetof(Type, Property);                       \
            p.size = sizeof(PropertyType);                             \
            p.kind = fm::reflection_type_kind<PropertyType>::value;    \
            p.min = (Min);                                             \
            p.max = (Max);                                             \
            p.hasRange = true;                                         \
            fm::TypeRegistry::instance().registerProperty(#Type, p);   \
        }                                                              \
    } Type##_##Property##_reflection_instance;                        \
    }

// Register a readonly property.
#define REFLECT_PROPERTY_READONLY(Type, Property, PropertyType)       \
    namespace {                                                         \
    struct Type##_##Property##_ReflectionRegistrar {                   \
        Type##_##Property##_ReflectionRegistrar() {                    \
            fm::PropertyDescriptor p;                                  \
            p.name = #Property;                                        \
            p.typeName = #PropertyType;                                \
            p.offset = offsetof(Type, Property);                       \
            p.size = sizeof(PropertyType);                             \
            p.kind = fm::reflection_type_kind<PropertyType>::value;    \
            p.readonly = true;                                         \
            fm::TypeRegistry::instance().registerProperty(#Type, p);   \
        }                                                              \
    } Type##_##Property##_reflection_instance;                        \
    }

// Register a method of a type.
#define REFLECT_METHOD(Type, Method)                                   \
    namespace {                                                         \
    struct Type##_##Method##_ReflectionRegistrar {                     \
        Type##_##Method##_ReflectionRegistrar() {                     \
            fm::MethodDescriptor m;                                    \
            m.name = #Method;                                          \
            m.signature = #Type "::" #Method "()";                     \
            fm::TypeRegistry::instance().registerMethod(#Type, m);     \
        }                                                              \
    } Type##_##Method##_reflection_instance;                           \
    }

// Register an enum with explicit name/value pairs.
// Usage: REFLECT_ENUM_VALUES(MyEnum, "int32", MY_A, MY_B, MY_C)
#define REFLECT_ENUM_VALUES(EnumName, UnderlyingType, ...)             \
    namespace {                                                         \
    struct EnumName##_ReflectionRegistrar {                            \
        EnumName##_ReflectionRegistrar() {                            \
            fm::EnumDescriptor d;                                      \
            d.name = #EnumName;                                        \
            d.underlyingType = UnderlyingType;                        \
            fm::reflection_enum_register_values(                      \
                d, {__VA_ARGS__});                                    \
            fm::TypeRegistry::instance().registerEnum(d);              \
        }                                                              \
    } EnumName##_reflection_instance;                                  \
    }

// ============================================================================
// Type kind helper
// ============================================================================

template <typename T, typename = void>
struct reflection_type_kind {
    static constexpr TypeKind value = TypeKind::Class;
};

template <typename T>
struct reflection_type_kind<T, std::enable_if_t<std::is_enum<T>::value>> {
    static constexpr TypeKind value = TypeKind::Enum;
};

template <> struct reflection_type_kind<bool>       { static constexpr TypeKind value = TypeKind::Bool; };
template <> struct reflection_type_kind<int>         { static constexpr TypeKind value = TypeKind::Integer; };
template <> struct reflection_type_kind<unsigned>    { static constexpr TypeKind value = TypeKind::Integer; };
template <> struct reflection_type_kind<long>        { static constexpr TypeKind value = TypeKind::Integer; };
template <> struct reflection_type_kind<long long>   { static constexpr TypeKind value = TypeKind::Integer; };
template <> struct reflection_type_kind<float>       { static constexpr TypeKind value = TypeKind::Float; };
template <> struct reflection_type_kind<double>      { static constexpr TypeKind value = TypeKind::Float; };
template <> struct reflection_type_kind<std::string> { static constexpr TypeKind value = TypeKind::String; };
template <> struct reflection_type_kind<const char*> { static constexpr TypeKind value = TypeKind::String; };
template <> struct reflection_type_kind<void>        { static constexpr TypeKind value = TypeKind::Void; };

// ============================================================================
// Enum registration helper
// ============================================================================

// Registers named enum values into a descriptor. Called by REFLECT_ENUM_VALUES.
// The macro expands __VA_ARGS__ to a vector of {name, value} pairs.
inline void reflection_enum_register_values(EnumDescriptor& d,
                                            const std::vector<std::pair<std::string, int64_t>>& pairs) {
    int64_t minVal = 0, maxVal = 0;
    bool first = true;
    for (const auto& p : pairs) {
        d.values.push_back({p.first, p.second});
        if (first) { minVal = p.second; maxVal = p.second; first = false; }
        else { if (p.second < minVal) minVal = p.second; if (p.second > maxVal) maxVal = p.second; }
    }
    d.underlyingMin = minVal;
    d.underlyingMax = maxVal;
}

} // namespace fm
