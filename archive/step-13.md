# Step 13 — Scene Container & JSON Format (engine/ecs + shared)

**Status:** Done
**Phase:** 3 — Data-Oriented ECS & Scene Model

## What was done
- Added `engine/ecs/Scene.h`: the `Scene` container — owns an
  `EntityManager` and gives every entity a `Transform` and `Hierarchy`
  component by default. Creates/destroys entities (components removed
  together), exposes component access and entity iteration.
- Added `shared/Json.h`: a minimal, dependency-free JSON value type with
  a recursive-descent parser and compact serializer (null, bool,
  number, string, array, object). No external libraries.
- Added `shared/SceneFormat.h`: scene serialization format —
  `serializeScene(scene)` writes entities (id, position, rotation,
  scale, parent) to JSON; `deserializeScene(json, scene)` recreates the
  scene, recreating entities in order so parent ids stay valid.
- Exposed `shared` as an include directory on `FMEngineCore`.

## Verification
- JSON test: parser handles the scene document (object, array, numbers).
- Scene test (temporary, in /tmp): scene with parented entities
  serializes to clean JSON; deserializing into a fresh scene restores
  entity count, transforms (position/scale) and hierarchy correctly;
  malformed JSON is rejected (exit 0).
- Fixed during testing: parser wrote nested values to the shared `out`
  instead of per-member temporaries (object members were lost); fixed by
  giving `parseValue` an output reference parameter.
- CMake configure + build + demo run: OK (no regression).
