#ifndef REAL_SCENE_SCENE_HPP
#define REAL_SCENE_SCENE_HPP

#include "real/scene/lighting.hpp"

#include <glm/mat4x4.hpp>

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace real::scene {

// A scene object's identity within its scene (see "scene object" in CONTEXT.md). A scoped enum
// makes it a type of its own: it converts neither to nor from a plain integer without a cast, and
// it compares, orders and hashes as its number does.
enum class ObjectId : std::uint32_t {};

// The ID no object has: what a lookup names to mean "nothing", such as an empty selection.
inline constexpr ObjectId kNoObject{};

struct SceneObject {
    ObjectId id = kNoObject;
    std::string name;
    // The model file it shows, as given, also when relative; it is the model's identity.
    std::filesystem::path model;
    // Places the model in world space. A matrix rather than position, rotation and scale, because
    // that is what both drawing and the gizmo take; the inspector converts it.
    glm::mat4 transform{1.0F};

    bool operator==(const SceneObject&) const = default;
};

// A flat list of scene objects in the order they were added, and the lighting they are seen in (see
// "scene" in CONTEXT.md). A new scene has the default lighting.
//
// IDs start at 1 and increase with every object added, so no two objects of one scene, deleted
// ones included, ever share one. A scene hands out at most 2^32 - 1 of them.
//
// An ID that names no object, because the object was deleted or the ID is kNoObject, is not a
// programmer error: picking answers a frame or two after a click, so the object it names may be
// gone by then. Functions taking an ID report it instead: find gives nullptr, remove, rename and
// setTransform give false, and duplicate gives kNoObject.
class Scene {
  public:
    Scene() = default;

    // A scene with objects in that order, whose next new object gets the ID after lastId, as a
    // scene file restores it. Each object's ID must be unique, not kNoObject, and not above lastId.
    Scene(std::vector<SceneObject> objects, ObjectId lastId, Lighting lighting);

    // Adds an object at the end of the list and returns its new ID.
    ObjectId add(std::string name, std::filesystem::path model, const glm::mat4& transform);

    // Deletes the object with id; the others keep their IDs and order. Returns whether there was
    // one.
    bool remove(ObjectId id);

    // Adds a copy of the object with id at the end of the list, with a new ID, the same model and
    // transform, and a name no object in the scene has: the original's, without any number that
    // ends it after a space, followed by a space and the lowest number from 2 up that makes it
    // unique ("Crate" and "Crate 3" both give "Crate 2" while that is free). Returns the copy's ID,
    // or kNoObject if no object has id.
    ObjectId duplicate(ObjectId id);

    // Gives the object with id a new name, which need not be unique. Returns whether there was one.
    bool rename(ObjectId id, std::string name);

    // Places the object with id where transform puts it. Returns whether there was one.
    bool setTransform(ObjectId id, const glm::mat4& transform);

    // The object with id, or nullptr if there is none. Valid until the scene next changes.
    [[nodiscard]] const SceneObject* find(ObjectId id) const;

    // Every object, in the order they were added. Valid until the scene next changes.
    [[nodiscard]] std::span<const SceneObject> objects() const noexcept;

    // The highest ID the scene has handed out, deleted objects included, or kNoObject if none.
    [[nodiscard]] ObjectId lastId() const noexcept {
        return static_cast<ObjectId>(m_lastId);
    }

    // The scene's lighting. Any values its comments allow make a valid scene, so it is edited in
    // place.
    [[nodiscard]] Lighting& lighting() noexcept {
        return m_lighting;
    }
    [[nodiscard]] const Lighting& lighting() const noexcept {
        return m_lighting;
    }

    // Equal when the objects, in order, the last ID and the lighting are.
    bool operator==(const Scene&) const = default;

  private:
    std::vector<SceneObject>::iterator findObject(ObjectId id);

    std::vector<SceneObject> m_objects;
    std::uint32_t m_lastId = 0;
    Lighting m_lighting;
};

} // namespace real::scene

#endif // REAL_SCENE_SCENE_HPP
