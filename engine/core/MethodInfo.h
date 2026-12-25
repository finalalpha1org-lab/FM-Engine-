// ============================================================================
// FM Engine — Core: MethodInfo (ported from Godot
// core/object/method_info.h, MIT)
// ----------------------------------------------------------------------------
// Method metadata for reflection, ported from Godot's MethodInfo,
// adapted to FM Engine.
//
//   MethodInfo  — describes a method's name, return type, flags,
//                 arguments, and default values. Used by ClassDB
//                 and the editor's scripting/inspector system.
//
// Design notes (from Godot):
//   - Method flags: NORMAL, EDITOR, CONST, VIRTUAL, VARARG, STATIC, etc.
//   - Return value and arguments are PropertyInfo descriptors.
//   - Default arguments stored as Variant values.
//   - Dictionary conversion for serialization.
//
// FM Engine adaptation:
//   - Uses JSONValue instead of Godot's Variant for default values.
//   - Uses std::string / std::vector instead of Godot's String/Vector.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/Dictionary.h>
#include <core/PropertyInfo.h>

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

enum MethodFlags {
    METHOD_FLAG_NORMAL = 1,
    METHOD_FLAG_EDITOR = 2,
    METHOD_FLAG_CONST = 4,
    METHOD_FLAG_VIRTUAL = 8,
    METHOD_FLAG_VARARG = 16,
    METHOD_FLAG_STATIC = 32,
    METHOD_FLAG_OBJECT_CORE = 64,
    METHOD_FLAG_VIRTUAL_REQUIRED = 128,
    METHOD_FLAGS_DEFAULT = METHOD_FLAG_NORMAL,
};

struct MethodInfo {
    std::string name;
    PropertyInfo returnVal;
    std::uint32_t flags = METHOD_FLAGS_DEFAULT;
    int id = 0;
    std::vector<PropertyInfo> arguments;
    std::vector<JSONValue> defaultArguments;
    int returnValMetadata = 0;
    std::vector<int> argumentsMetadata;

    MethodInfo() = default;

    MethodInfo(const std::string& pName, const PropertyInfo& pReturnVal = PropertyInfo())
        : name(pName), returnVal(pReturnVal) {}

    int getArgumentMeta(int pArg) const {
        if (pArg < -1 || pArg > static_cast<int>(arguments.size())) return 0;
        if (pArg == -1) return returnValMetadata;
        return argumentsMetadata.size() > static_cast<std::size_t>(pArg)
                   ? argumentsMetadata[pArg] : 0;
    }

    bool operator==(const MethodInfo& pMethod) const {
        return id == pMethod.id && name == pMethod.name;
    }
    bool operator!=(const MethodInfo& pMethod) const {
        return !(*this == pMethod);
    }
    bool operator<(const MethodInfo& pMethod) const {
        if (id == pMethod.id) return name < pMethod.name;
        return id < pMethod.id;
    }

    Dictionary toDict() const {
        Dictionary d;
        d.set("name", JSONValue(name));
        // Convert returnVal Dictionary to JSONObject and wrap as JSONValue.
        {
            Dictionary rd = returnVal.toDict();
            JSONObject obj;
            for (auto it = rd.begin(); it != rd.end(); ++it) {
                obj.emplace_back(it.key(), it.value());
            }
            d.set("return_val", JSONValue(obj));
        }
        d.set("flags", JSONValue(static_cast<int>(flags)));
        d.set("id", JSONValue(id));
        std::vector<JSONValue> argsArr;
        for (const auto& arg : arguments) {
            Dictionary ad = arg.toDict();
            JSONObject obj;
            for (auto it = ad.begin(); it != ad.end(); ++it) {
                obj.emplace_back(it.key(), it.value());
            }
            argsArr.push_back(JSONValue(obj));
        }
        d.set("arguments", JSONValue(argsArr));
        return d;
    }

    static MethodInfo fromDict(const Dictionary& pDict) {
        MethodInfo mi;
        mi.name = pDict.get("name", JSONValue("")).as_string();
        auto returnValVal = pDict.get("return_val", JSONValue("{}"));
        if (returnValVal.is_object()) {
            Dictionary rd;
            for (const auto& kv : returnValVal.as_object()) {
                rd.set(kv.first, kv.second);
            }
            mi.returnVal = PropertyInfo::fromDict(rd);
        }
        mi.flags = static_cast<std::uint32_t>(
            pDict.get("flags", JSONValue(0)).as_int());
        mi.id = pDict.get("id", JSONValue(0)).as_int();
        auto args = pDict.get("arguments", JSONValue(std::vector<JSONValue>()));
        if (args.is_array()) {
            for (const auto& arg : args.as_array()) {
                if (arg.is_object()) {
                    Dictionary ad;
                    for (const auto& kv : arg.as_object()) {
                        ad.set(kv.first, kv.second);
                    }
                    mi.arguments.push_back(PropertyInfo::fromDict(ad));
                }
            }
        }
        return mi;
    }

    std::uint32_t getCompatibilityHash() const {
        std::uint32_t h = 0x811c9dc5u;
        for (char c : name) {
            h ^= static_cast<std::uint32_t>(static_cast<unsigned char>(c));
            h *= 0x01000193u;
        }
        h ^= static_cast<std::uint32_t>(id);
        h *= 0x01000193u;
        h ^= static_cast<std::uint32_t>(flags);
        h *= 0x01000193u;
        for (const auto& arg : arguments) {
            h ^= static_cast<std::uint32_t>(arg.name.size());
            h *= 0x01000193u;
        }
        return h;
    }
};

}  // namespace fm
