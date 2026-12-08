#include "real/scene/scene.hpp"

#include "real/assert.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

namespace real::scene {
namespace {

// name without a number that ends it after a space: "Crate 12" gives "Crate"; "Crate", "Room101"
// and "Crate 2b" are kept whole.
std::string_view withoutNumber(std::string_view name) {
    const std::size_t lastSpace = name.find_last_of(' ');
    if (lastSpace == std::string_view::npos || lastSpace + 1 == name.size()) {
        return name;
    }
    const std::string_view suffix = name.substr(lastSpace + 1);
    const bool allDigits = std::ranges::all_of(
        suffix, [](char character) { return character >= '0' && character <= '9'; });
    return allDigits ? name.substr(0, lastSpace) : name;
}

} // namespace

Scene::Scene(std::vector<SceneObject> objects, ObjectId lastId, Lighting lighting)
    : m_objects(std::move(objects)), m_lastId(std::to_underlying(lastId)),
      m_lighting(std::move(lighting)) {
#if REAL_ENABLE_ASSERTS
    std::vector<ObjectId> ids;
    ids.reserve(m_objects.size());
    for (const SceneObject& object : m_objects) {
        REAL_ASSERT(object.id != kNoObject && object.id <= lastId,
                    "an object's ID is kNoObject or above the last ID");
        ids.push_back(object.id);
    }
    std::ranges::sort(ids);
    REAL_ASSERT(std::ranges::adjacent_find(ids) == ids.end(), "two objects share an ID");
#endif
}

ObjectId Scene::add(std::string name, std::filesystem::path model, const glm::mat4& transform) {
    ++m_lastId;
    const auto id = static_cast<ObjectId>(m_lastId);
    m_objects.push_back({
        .id = id,
        .name = std::move(name),
        .model = std::move(model),
        .transform = transform,
    });
    return id;
}

bool Scene::remove(ObjectId id) {
    const auto object = findObject(id);
    if (object == m_objects.end()) {
        return false;
    }
    m_objects.erase(object);
    return true;
}

ObjectId Scene::duplicate(ObjectId id) {
    const auto original = findObject(id);
    if (original == m_objects.end()) {
        return kNoObject;
    }

    const std::string_view base = withoutNumber(original->name);
    const auto isTaken = [this](const std::string& name) {
        return std::ranges::contains(m_objects, name, &SceneObject::name);
    };
    std::string name;
    for (int number = 2;; ++number) {
        name = std::format("{} {}", base, number);
        if (!isTaken(name)) {
            break;
        }
    }

    // Copied before add, which may reallocate the list and so invalidate original.
    std::filesystem::path model = original->model;
    const glm::mat4 transform = original->transform;
    return add(std::move(name), std::move(model), transform);
}

bool Scene::rename(ObjectId id, std::string name) {
    const auto object = findObject(id);
    if (object == m_objects.end()) {
        return false;
    }
    object->name = std::move(name);
    return true;
}

bool Scene::setTransform(ObjectId id, const glm::mat4& transform) {
    const auto object = findObject(id);
    if (object == m_objects.end()) {
        return false;
    }
    object->transform = transform;
    return true;
}

const SceneObject* Scene::find(ObjectId id) const {
    const auto object = std::ranges::find(m_objects, id, &SceneObject::id);
    return object == m_objects.end() ? nullptr : std::to_address(object);
}

std::span<const SceneObject> Scene::objects() const noexcept {
    return m_objects;
}

std::vector<SceneObject>::iterator Scene::findObject(ObjectId id) {
    // kNoObject is never an object's ID, so searching for it finds nothing, as it should.
    return std::ranges::find(m_objects, id, &SceneObject::id);
}

} // namespace real::scene
