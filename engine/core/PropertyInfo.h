// ============================================================================
// FM Engine — Core: PropertyInfo (ported from Godot
// core/object/property_info.h, MIT)
// ----------------------------------------------------------------------------
// Property metadata for reflection/serialization, ported from Godot's
// PropertyInfo, adapted to FM Engine.
//
//   PropertyInfo  — describes a property's type, name, hint, and
//                   usage flags. Used by the editor and serialization
//                   systems to introspect object properties.
//
// Design notes (from Godot):
//   - Enums PropertyHint and PropertyUsageFlags for editor hints.
//   - Type field uses a Variant::Type-like enum.
//   - added_usage() returns a copy with extra usage flags.
//   - Conversion to/from Dictionary for serialization.
//
// FM Engine adaptation:
//   - Uses std::string instead of Godot's String/StringName.
//   - Uses a simple Type enum (matching Godot's Variant::Type).
//   - Dictionary conversion via the JSONValue/Dictionary types.
//
// License: MIT (ported from Godot Engine) / FM Engine.
// ============================================================================
#pragma once

#include <core/Dictionary.h>

#include <cstdint>
#include <string>

namespace fm {

enum PropertyHint {
    PROPERTY_HINT_NONE,
    PROPERTY_HINT_RANGE,
    PROPERTY_HINT_ENUM,
    PROPERTY_HINT_ENUM_SUGGESTION,
    PROPERTY_HINT_EXP_EASING,
    PROPERTY_HINT_LINK,
    PROPERTY_HINT_FLAGS,
    PROPERTY_HINT_LAYERS_2D_RENDER,
    PROPERTY_HINT_LAYERS_2D_PHYSICS,
    PROPERTY_HINT_LAYERS_2D_NAVIGATION,
    PROPERTY_HINT_LAYERS_3D_RENDER,
    PROPERTY_HINT_LAYERS_3D_PHYSICS,
    PROPERTY_HINT_LAYERS_3D_NAVIGATION,
    PROPERTY_HINT_FILE,
    PROPERTY_HINT_DIR,
    PROPERTY_HINT_GLOBAL_FILE,
    PROPERTY_HINT_GLOBAL_DIR,
    PROPERTY_HINT_RESOURCE_TYPE,
    PROPERTY_HINT_MULTILINE_TEXT,
    PROPERTY_HINT_EXPRESSION,
    PROPERTY_HINT_PLACEHOLDER_TEXT,
    PROPERTY_HINT_COLOR_NO_ALPHA,
    PROPERTY_HINT_OBJECT_ID,
    PROPERTY_HINT_TYPE_STRING,
    PROPERTY_HINT_NODE_PATH_TO_EDITED_NODE,
    PROPERTY_HINT_OBJECT_TOO_BIG,
    PROPERTY_HINT_NODE_PATH_VALID_TYPES,
    PROPERTY_HINT_SAVE_FILE,
    PROPERTY_HINT_GLOBAL_SAVE_FILE,
    PROPERTY_HINT_INT_IS_OBJECTID,
    PROPERTY_HINT_INT_IS_POINTER,
    PROPERTY_HINT_ARRAY_TYPE,
    PROPERTY_HINT_LOCALE_ID,
    PROPERTY_HINT_LOCALIZABLE_STRING,
    PROPERTY_HINT_NODE_TYPE,
    PROPERTY_HINT_HIDE_QUATERNION_EDIT,
    PROPERTY_HINT_PASSWORD,
    PROPERTY_HINT_LAYERS_AVOIDANCE,
    PROPERTY_HINT_DICTIONARY_TYPE,
    PROPERTY_HINT_TOOL_BUTTON,
    PROPERTY_HINT_ONESHOT,
    PROPERTY_HINT_NO_NODEPATH,
    PROPERTY_HINT_GROUP_ENABLE,
    PROPERTY_HINT_INPUT_NAME,
    PROPERTY_HINT_FILE_PATH,
    PROPERTY_HINT_AUDIO_BUS,
    PROPERTY_HINT_MAX
};

enum PropertyUsageFlags {
    PROPERTY_USAGE_NONE = 0,
    PROPERTY_USAGE_STORAGE = 1 << 1,
    PROPERTY_USAGE_EDITOR = 1 << 2,
    PROPERTY_USAGE_INTERNAL = 1 << 3,
    PROPERTY_USAGE_CHECKABLE = 1 << 4,
    PROPERTY_USAGE_CHECKED = 1 << 5,
    PROPERTY_USAGE_GROUP = 1 << 6,
    PROPERTY_USAGE_CATEGORY = 1 << 7,
    PROPERTY_USAGE_SUBGROUP = 1 << 8,
    PROPERTY_USAGE_CLASS_IS_BITFIELD = 1 << 9,
    PROPERTY_USAGE_NO_INSTANCE_STATE = 1 << 10,
    PROPERTY_USAGE_RESTART_IF_CHANGED = 1 << 11,
    PROPERTY_USAGE_SCRIPT_VARIABLE = 1 << 12,
    PROPERTY_USAGE_STORE_IF_NULL = 1 << 13,
    PROPERTY_USAGE_UPDATE_ALL_IF_MODIFIED = 1 << 14,
    PROPERTY_USAGE_SCRIPT_DEFAULT_VALUE = 1 << 15,
    PROPERTY_USAGE_CLASS_IS_ENUM = 1 << 16,
    PROPERTY_USAGE_NIL_IS_VARIANT = 1 << 17,
    PROPERTY_USAGE_ARRAY = 1 << 18,
    PROPERTY_USAGE_ALWAYS_DUPLICATE = 1 << 19,
    PROPERTY_USAGE_NEVER_DUPLICATE = 1 << 20,
    PROPERTY_USAGE_HIGH_END_GFX = 1 << 21,
    PROPERTY_USAGE_NODE_PATH_FROM_SCENE_ROOT = 1 << 22,
    PROPERTY_USAGE_RESOURCE_NOT_PERSISTENT = 1 << 23,
    PROPERTY_USAGE_KEYING_INCREMENTS = 1 << 24,
    PROPERTY_USAGE_DEFERRED_SET_RESOURCE = 1 << 25,
    PROPERTY_USAGE_EDITOR_INSTANTIATE_OBJECT = 1 << 26,
    PROPERTY_USAGE_EDITOR_BASIC_SETTING = 1 << 27,
    PROPERTY_USAGE_READ_ONLY = 1 << 28,
    PROPERTY_USAGE_SECRET = 1 << 29,
    PROPERTY_USAGE_DEFAULT = PROPERTY_USAGE_STORAGE | PROPERTY_USAGE_EDITOR,
    PROPERTY_USAGE_NO_EDITOR = PROPERTY_USAGE_STORAGE
};

enum PropertyType {
    PROPERTY_TYPE_NIL,
    PROPERTY_TYPE_BOOL,
    PROPERTY_TYPE_INT,
    PROPERTY_TYPE_FLOAT,
    PROPERTY_TYPE_STRING,
    PROPERTY_TYPE_VECTOR2,
    PROPERTY_TYPE_VECTOR3,
    PROPERTY_TYPE_COLOR,
    PROPERTY_TYPE_OBJECT,
    PROPERTY_TYPE_ARRAY,
    PROPERTY_TYPE_DICTIONARY
};

struct PropertyInfo {
    PropertyType type = PROPERTY_TYPE_NIL;
    std::string name;
    std::string className;
    PropertyHint hint = PROPERTY_HINT_NONE;
    std::string hintString;
    std::uint32_t usage = PROPERTY_USAGE_DEFAULT;

    PropertyInfo() = default;

    PropertyInfo(PropertyType pType, const std::string& pName,
                 PropertyHint pHint = PROPERTY_HINT_NONE,
                 const std::string& pHintString = "",
                 std::uint32_t pUsage = PROPERTY_USAGE_DEFAULT,
                 const std::string& pClassName = "")
        : type(pType), name(pName), className(pClassName),
          hint(pHint), hintString(pHintString), usage(pUsage) {}

    PropertyInfo(PropertyType pType, const char* pName,
                 PropertyHint pHint = PROPERTY_HINT_NONE,
                 const char* pHintString = "",
                 std::uint32_t pUsage = PROPERTY_USAGE_DEFAULT,
                 const char* pClassName = nullptr)
        : type(pType), name(pName ? pName : ""),
          className(pClassName ? pClassName : ""),
          hint(pHint), hintString(pHintString ? pHintString : ""),
          usage(pUsage) {}

    PropertyInfo(const std::string& pClassName)
        : type(PROPERTY_TYPE_OBJECT), className(pClassName) {}

    PropertyInfo addedUsage(std::uint32_t pFlags) const {
        PropertyInfo pi = *this;
        pi.usage |= pFlags;
        return pi;
    }

    Dictionary toDict() const {
        Dictionary d;
        d.set("type", JSONValue(static_cast<int>(type)));
        d.set("name", JSONValue(name));
        if (!className.empty()) d.set("class_name", JSONValue(className));
        d.set("hint", JSONValue(static_cast<int>(hint)));
        if (!hintString.empty()) d.set("hint_string", JSONValue(hintString));
        d.set("usage", JSONValue(static_cast<int>(usage)));
        return d;
    }

    static PropertyInfo fromDict(const Dictionary& pDict) {
        PropertyInfo pi;
        auto t = pDict.get("type", JSONValue(0));
        pi.type = static_cast<PropertyType>(t.as_int());
        pi.name = pDict.get("name", JSONValue("")).as_string();
        pi.className = pDict.get("class_name", JSONValue("")).as_string();
        pi.hint = static_cast<PropertyHint>(
            pDict.get("hint", JSONValue(0)).as_int());
        pi.hintString = pDict.get("hint_string", JSONValue("")).as_string();
        pi.usage = static_cast<std::uint32_t>(
            pDict.get("usage", JSONValue(0)).as_int());
        return pi;
    }

    bool operator==(const PropertyInfo& pInfo) const {
        return type == pInfo.type && name == pInfo.name &&
               className == pInfo.className && hint == pInfo.hint &&
               hintString == pInfo.hintString && usage == pInfo.usage;
    }
    bool operator!=(const PropertyInfo& pInfo) const {
        return !(*this == pInfo);
    }
};

}  // namespace fm
