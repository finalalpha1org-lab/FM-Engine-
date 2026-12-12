#pragma once
#include "../engine/ecs/Scene.h"
#include "Json.h"

// FM Engine shared — scene serialization format.
//
// Scenes are serialized to a compact JSON document:
//
//   {
//     "entities": [
//       {
//         "id": 0,
//         "position": [x, y, z],
//         "rotation": [x, y, z, w],
//         "scale": [sx, sy, sz],
//         "parent": <parent entity id> | null
//       },
//       ...
//     ]
//   }
//
// Entities are written in creation order; deserialization recreates
// them in the same order so parent ids stay valid.

namespace fm {

inline std::string serializeScene(const Scene& scene) {
    std::vector<JsonValue> entityArray;

    scene.forEachEntity([&](const Entity& entity, const Transform& transform) {
        entityArray.push_back(JsonValue::makeObject({
            {"id", JsonValue::makeNumber(entity.index)},
            {"position", JsonValue::makeArray({
                JsonValue::makeNumber(transform.position.x),
                JsonValue::makeNumber(transform.position.y),
                JsonValue::makeNumber(transform.position.z)})}
            ,
            {"rotation", JsonValue::makeArray({
                JsonValue::makeNumber(transform.rotation.x),
                JsonValue::makeNumber(transform.rotation.y),
                JsonValue::makeNumber(transform.rotation.z),
                JsonValue::makeNumber(transform.rotation.w)})}
            ,
            {"scale", JsonValue::makeArray({
                JsonValue::makeNumber(transform.scale.x),
                JsonValue::makeNumber(transform.scale.y),
                JsonValue::makeNumber(transform.scale.z)})}
            ,
            {"parent", JsonValue::makeNumber(scene.getHierarchy(entity).parent.index)},
        }));
    });

    JsonValue root = JsonValue::makeObject({
        {"entities", JsonValue::makeArray(std::move(entityArray))},
    });
    return serializeJson(root);
}

inline bool deserializeScene(const std::string& jsonText, Scene& scene) {
    JsonValue root;
    if (!parseJson(jsonText, root)) return false;

    const JsonValue* entities = root.find("entities");
    if (entities == nullptr || entities->type() != JsonValue::Type::Array) {
        return false;
    }

    // Recreate entities in order; all fresh entities start at generation 0.
    std::vector<Entity> created;
    created.reserve(entities->asArray().size());
    for (const JsonValue& entityJson : entities->asArray()) {
        if (entityJson.type() != JsonValue::Type::Object) return false;

        const JsonValue* position = entityJson.find("position");
        const JsonValue* rotation = entityJson.find("rotation");
        const JsonValue* scale = entityJson.find("scale");
        const JsonValue* parent = entityJson.find("parent");
        if (position == nullptr || rotation == nullptr ||
            scale == nullptr || parent == nullptr) {
            return false;
        }
        if (position->type() != JsonValue::Type::Array ||
            rotation->type() != JsonValue::Type::Array ||
            scale->type() != JsonValue::Type::Array) {
            return false;
        }
        if (position->asArray().size() != 3 ||
            rotation->asArray().size() != 4 ||
            scale->asArray().size() != 3) {
            return false;
        }

        Entity entity = scene.createEntity();

        Transform transform;
        transform.position = Vec3(
            static_cast<float>(position->asArray()[0].asNumber()),
            static_cast<float>(position->asArray()[1].asNumber()),
            static_cast<float>(position->asArray()[2].asNumber()));
        transform.rotation = Quat(
            static_cast<float>(rotation->asArray()[0].asNumber()),
            static_cast<float>(rotation->asArray()[1].asNumber()),
            static_cast<float>(rotation->asArray()[2].asNumber()),
            static_cast<float>(rotation->asArray()[3].asNumber()));
        transform.scale = Vec3(
            static_cast<float>(scale->asArray()[0].asNumber()),
            static_cast<float>(scale->asArray()[1].asNumber()),
            static_cast<float>(scale->asArray()[2].asNumber()));
        scene.getTransform(entity) = transform;

        if (!parent->isNull()) {
            scene.getHierarchy(entity).parent =
                Entity{static_cast<std::uint32_t>(parent->asNumber()), 0};
        }

        created.push_back(entity);
    }
    return true;
}

} // namespace fm
