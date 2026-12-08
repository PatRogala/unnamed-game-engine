#include "real/scene/scene_file.hpp"

#include "real/io/error.hpp"
#include "real/io/file.hpp"
#include "real/io/utf8_path.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
// nlohmann/json's binary reader, which Json::sax_parse instantiates, byte-swaps numbers with if
// constexpr branches that return early, and MSVC reports the code after them as unreachable (C4702)
// when it generates the instantiation, where marking the headers as external does not reach.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4702)
#endif
#include <nlohmann/json.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

namespace real::scene {
namespace {

// nlohmann/json with floats as its numbers, so that each is written in the fewest digits that read
// back as the same float ("0.1"), not as the double it widens to ("0.10000000149011612"), and with
// members kept in the order they are written in rather than sorted.
using Json = nlohmann::basic_json<nlohmann::ordered_map, std::vector, std::string, bool,
                                  std::int64_t, std::uint64_t, float>;

constexpr std::uint64_t kVersion = 1;
constexpr std::uint64_t kMaxId = std::numeric_limits<std::uint32_t>::max();

// Writing

Json toJson(const glm::vec3& vector) {
    return Json::array({vector.x, vector.y, vector.z});
}

// value_ptr gives the 16 floats column by column, as the file holds them.
std::span<const float, 16> numbersOf(const glm::mat4& matrix) {
    return std::span<const float, 16>(glm::value_ptr(matrix), 16);
}

std::span<float, 16> numbersOf(glm::mat4& matrix) {
    return std::span<float, 16>(glm::value_ptr(matrix), 16);
}

Json toJson(const glm::mat4& matrix) {
    Json numbers = Json::array();
    for (const float number : numbersOf(matrix)) {
        numbers.push_back(number);
    }
    return numbers;
}

Json toJson(const Lighting& lighting) {
    const DirectionalLight& light = lighting.light;
    const AmbientLight& ambient = lighting.ambient;
    const Environment& environment = lighting.environment;
    return {
        {"light",
         {
             {"elevation", light.elevation},
             {"azimuth", light.azimuth},
             {"color", toJson(light.color)},
             {"illuminance", light.illuminance},
         }},
        {"ambient",
         {
             {"skyColor", toJson(ambient.skyColor)},
             {"skyLuminance", ambient.skyLuminance},
             {"groundColor", toJson(ambient.groundColor)},
             {"groundLuminance", ambient.groundLuminance},
         }},
        {"environment",
         {
             {"panorama", environment.panorama ? Json(*environment.panorama) : Json(nullptr)},
             {"yaw", environment.yaw},
             {"shown", environment.shown},
             {"illuminance", environment.illuminance},
             {"luminanceCeiling", environment.luminanceCeiling},
         }},
        {"ev100", lighting.ev100},
    };
}

// model as the file writes it: relative to folder, which is absolute and normalized, with forward
// slashes; or absolute when it has no path relative to folder, such as on another drive. A
// relative model is relative to the working directory, as everywhere else.
std::expected<std::string, Error> modelText(const std::filesystem::path& model,
                                            const std::filesystem::path& folder) {
    std::error_code error;
    const std::filesystem::path absoluteModel =
        std::filesystem::absolute(model, error).lexically_normal();
    if (error) {
        return std::unexpected(Error{
            .code = ErrorCode::FileUnwritable,
            .detail = std::format("the model path \"{}\" cannot be made absolute: {}",
                                  io::toUtf8(model), error.message()),
        });
    }
    const std::filesystem::path relative = absoluteModel.lexically_relative(folder);
    // A backslash cannot be part of a file name on Windows, so every one is a separator.
    std::string text = io::toUtf8(relative.empty() ? absoluteModel : relative);
    std::ranges::replace(text, '\\', '/');
    return text;
}

// The absolute, normalized folder the scene file at path is in.
std::expected<std::filesystem::path, std::error_code> folderOf(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::path absolutePath = std::filesystem::absolute(path, error);
    if (error) {
        return std::unexpected(error);
    }
    return absolutePath.lexically_normal().parent_path();
}

// Reading

// Where in the file a value is, as the user reads it: "objects[2].transform".
std::string memberPath(std::string_view where, std::string_view key) {
    return where.empty() ? std::string(key) : std::format("{}.{}", where, key);
}

// Reads the members of one JSON object, the one at where. A missing or wrong member records an
// error and gives a default value, so that reading can go on without checking each one; only the
// first error is kept. Read nothing from what a reader gives once its error is set.
class ObjectReader {
  public:
    ObjectReader(const Json& object, std::string where, std::optional<Error>& error)
        : m_object(&object), m_where(std::move(where)), m_error(&error) {
        if (!object.is_object()) {
            fail(ErrorCode::InvalidValue, std::format("{} must be an object", describe()));
            m_object = &emptyObject();
        }
    }

    [[nodiscard]] float number(std::string_view key) {
        const Json& value = member(key);
        if (!value.is_number()) {
            invalid(key, "a number");
            return 0.0F;
        }
        return value.get<float>();
    }

    [[nodiscard]] std::uint64_t wholeNumber(std::string_view key, std::uint64_t min,
                                            std::uint64_t max) {
        const Json& value = member(key);
        if (!value.is_number_unsigned() || value.get<std::uint64_t>() < min ||
            value.get<std::uint64_t>() > max) {
            invalid(key, std::format("a whole number from {} to {}", min, max));
            return min;
        }
        return value.get<std::uint64_t>();
    }

    [[nodiscard]] bool boolean(std::string_view key) {
        const Json& value = member(key);
        if (!value.is_boolean()) {
            invalid(key, "true or false");
            return false;
        }
        return value.get<bool>();
    }

    [[nodiscard]] std::string text(std::string_view key) {
        const Json& value = member(key);
        if (!value.is_string()) {
            invalid(key, "a string");
            return {};
        }
        return value.get<std::string>();
    }

    [[nodiscard]] std::optional<std::string> textOrNull(std::string_view key) {
        const Json& value = member(key);
        if (value.is_null() && m_object->contains(key)) {
            return std::nullopt;
        }
        if (!value.is_string()) {
            invalid(key, "a string or null");
            return std::nullopt;
        }
        return value.get<std::string>();
    }

    [[nodiscard]] glm::vec3 color(std::string_view key) {
        glm::vec3 result{};
        readNumbers(key, std::span<float, 3>(glm::value_ptr(result), 3));
        return result;
    }

    [[nodiscard]] glm::mat4 matrix(std::string_view key) {
        glm::mat4 result{1.0F};
        readNumbers(key, numbersOf(result));
        return result;
    }

    [[nodiscard]] ObjectReader object(std::string_view key) {
        return {member(key), memberPath(m_where, key), *m_error};
    }

    // The array named key, or an empty one after recording an error.
    [[nodiscard]] const Json& array(std::string_view key) {
        const Json& value = member(key);
        if (!value.is_array()) {
            invalid(key, "an array");
            return emptyArray();
        }
        return value;
    }

    // A reader of value, which is at where, that records its errors with this one's.
    [[nodiscard]] ObjectReader reader(const Json& value, std::string where) const {
        return {value, std::move(where), *m_error};
    }

    void fail(ErrorCode code, std::string detail) {
        if (!m_error->has_value()) {
            *m_error = Error{.code = code, .detail = std::move(detail)};
        }
    }

  private:
    static const Json& emptyObject() {
        static const Json empty = Json::object();
        return empty;
    }

    static const Json& emptyArray() {
        static const Json empty = Json::array();
        return empty;
    }

    [[nodiscard]] std::string describe() const {
        return m_where.empty() ? std::string("the file") : m_where;
    }

    // The member named key, or null after recording MissingField.
    [[nodiscard]] const Json& member(std::string_view key) {
        static const Json null;
        const auto found = m_object->find(key);
        if (found == m_object->end()) {
            fail(ErrorCode::MissingField, std::format("{} has no \"{}\"", describe(), key));
            return null;
        }
        return *found;
    }

    void invalid(std::string_view key, std::string_view expected) {
        // A missing member has already recorded MissingField, which this does not replace.
        fail(ErrorCode::InvalidValue,
             std::format("{} must be {}", memberPath(m_where, key), expected));
    }

    // Fills numbers from the array named key, which must hold exactly as many numbers; leaves
    // them as they are after recording an error.
    void readNumbers(std::string_view key, std::span<float> numbers) {
        const Json& value = member(key);
        const bool valid =
            value.is_array() && value.size() == numbers.size() &&
            std::ranges::all_of(value, [](const Json& item) { return item.is_number(); });
        if (!valid) {
            invalid(key, std::format("an array of {} numbers", numbers.size()));
            return;
        }
        std::ranges::transform(value, numbers.begin(),
                               [](const Json& item) { return item.get<float>(); });
    }

    const Json* m_object;
    std::string m_where;
    std::optional<Error>* m_error;
};

Lighting readLighting(ObjectReader lighting) {
    ObjectReader light = lighting.object("light");
    ObjectReader ambient = lighting.object("ambient");
    ObjectReader environment = lighting.object("environment");
    return {
        .light =
            {
                .elevation = light.number("elevation"),
                .azimuth = light.number("azimuth"),
                .color = light.color("color"),
                .illuminance = light.number("illuminance"),
            },
        .ambient =
            {
                .skyColor = ambient.color("skyColor"),
                .skyLuminance = ambient.number("skyLuminance"),
                .groundColor = ambient.color("groundColor"),
                .groundLuminance = ambient.number("groundLuminance"),
            },
        .environment =
            {
                .panorama = environment.textOrNull("panorama"),
                .yaw = environment.number("yaw"),
                .shown = environment.boolean("shown"),
                .illuminance = environment.number("illuminance"),
                .luminanceCeiling = environment.number("luminanceCeiling"),
            },
        .ev100 = lighting.number("ev100"),
    };
}

// The model path the file holds, resolved against folder, absolute and normalized.
std::filesystem::path resolveModel(const std::string& text, const std::filesystem::path& folder) {
    const std::filesystem::path model = io::pathFromUtf8(text);
    return (model.is_absolute() ? model : folder / model).lexically_normal();
}

std::vector<SceneObject> readObjects(ObjectReader& root, const std::filesystem::path& folder) {
    const Json& objects = root.array("objects");
    std::vector<SceneObject> result;
    result.reserve(objects.size());
    std::size_t index = 0;
    for (const Json& item : objects) {
        ObjectReader object = root.reader(item, std::format("objects[{}]", index));
        ++index;
        result.push_back({
            .id = static_cast<ObjectId>(object.wholeNumber("id", 1, kMaxId)),
            .name = object.text("name"),
            .model = resolveModel(object.text("model"), folder),
            .transform = object.matrix("transform"),
        });
    }
    return result;
}

// Whether every object has an ID of its own, none above lastId, as Scene requires. Records the
// first object that breaks it.
void checkIds(ObjectReader& root, std::span<const SceneObject> objects, ObjectId lastId) {
    std::unordered_map<ObjectId, std::size_t> indexOfId;
    std::size_t index = 0;
    for (const SceneObject& object : objects) {
        const ObjectId id = object.id;
        if (id > lastId) {
            root.fail(ErrorCode::IdAboveLastId,
                      std::format("objects[{}] has ID {}, above lastId {}", index,
                                  std::to_underlying(id), std::to_underlying(lastId)));
            return;
        }
        const auto [existing, inserted] = indexOfId.try_emplace(id, index);
        if (!inserted) {
            root.fail(ErrorCode::DuplicateId,
                      std::format("objects[{}] and objects[{}] both have ID {}", existing->second,
                                  index, std::to_underlying(id)));
            return;
        }
        ++index;
    }
}

// What nlohmann/json says is wrong, without the "[json.exception.parse_error.101] " it starts with.
std::string_view withoutExceptionId(std::string_view message) {
    const std::size_t end = message.find("] ");
    return message.starts_with("[json.exception.") && end != std::string_view::npos
               ? message.substr(end + 2)
               : message;
}

// A SAX handler that keeps only what nlohmann/json says is wrong with text that is not valid JSON,
// such as "parse error at line 3, column 15: ...". It is how the location is found without an
// exception: Json::parse without exceptions says only that the text is invalid.
// NOLINTBEGIN(readability-identifier-naming): nlohmann/json calls these by its own names.
class ParseErrorCollector {
  public:
    static bool null() {
        return true;
    }
    static bool boolean(bool /*value*/) {
        return true;
    }
    static bool number_integer(Json::number_integer_t /*value*/) {
        return true;
    }
    static bool number_unsigned(Json::number_unsigned_t /*value*/) {
        return true;
    }
    static bool number_float(Json::number_float_t /*value*/, const std::string& /*text*/) {
        return true;
    }
    static bool string(std::string& /*value*/) {
        return true;
    }
    static bool binary(Json::binary_t& /*value*/) {
        return true;
    }
    static bool start_object(std::size_t /*size*/) {
        return true;
    }
    static bool key(std::string& /*name*/) {
        return true;
    }
    static bool end_object() {
        return true;
    }
    static bool start_array(std::size_t /*size*/) {
        return true;
    }
    static bool end_array() {
        return true;
    }
    bool parse_error(std::size_t /*position*/, const std::string& /*lastToken*/,
                     const Json::exception& error) {
        m_message = withoutExceptionId(error.what());
        return false;
    }
    // NOLINTEND(readability-identifier-naming)

    [[nodiscard]] const std::string& message() const noexcept {
        return m_message;
    }

  private:
    std::string m_message;
};

// What is wrong with text, which nlohmann/json has found not to be valid JSON.
std::string parseErrorIn(std::string_view text) {
    ParseErrorCollector collector;
    if (Json::sax_parse(text, &collector) || collector.message().empty()) {
        return "the file is not valid JSON";
    }
    return collector.message();
}

} // namespace

std::expected<void, Error> save(const Scene& scene, const std::filesystem::path& path) {
    const auto folder = folderOf(path);
    if (!folder) {
        return std::unexpected(Error{
            .code = ErrorCode::FileUnwritable,
            .detail = std::format("its path cannot be made absolute: {}", folder.error().message()),
        });
    }

    Json objects = Json::array();
    for (const SceneObject& object : scene.objects()) {
        auto model = modelText(object.model, *folder);
        if (!model) {
            return std::unexpected(std::move(model).error());
        }
        objects.push_back({
            {"id", std::to_underlying(object.id)},
            {"name", object.name},
            {"model", *std::move(model)},
            {"transform", toJson(object.transform)},
        });
    }

    const Json file = {
        {"version", kVersion},
        {"lastId", std::to_underlying(scene.lastId())},
        {"objects", std::move(objects)},
        {"lighting", toJson(scene.lighting())},
    };
    // A name that is not valid UTF-8 has its bad bytes replaced rather than failing the save.
    std::string text = file.dump(4, ' ', false, Json::error_handler_t::replace);
    text.push_back('\n');

    return io::writeFileAtomically(path, std::as_bytes(std::span(text)))
        .transform_error([](io::Error error) {
            return Error{.code = ErrorCode::FileUnwritable,
                         .detail = std::string(io::toString(error))};
        });
}

std::expected<Scene, Error> load(const std::filesystem::path& path) {
    const auto bytes = io::readFile(path);
    if (!bytes) {
        return std::unexpected(Error{
            .code = bytes.error() == io::Error::NotFound ? ErrorCode::FileNotFound
                                                         : ErrorCode::FileUnreadable,
            .detail = std::string(io::toString(bytes.error())),
        });
    }

    // Without exceptions, which docs/conventions.md prefers where a library offers the choice.
    const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    const Json file = Json::parse(text, nullptr, false);
    if (file.is_discarded()) {
        return std::unexpected(Error{.code = ErrorCode::InvalidJson, .detail = parseErrorIn(text)});
    }

    const auto folder = folderOf(path);
    if (!folder) {
        return std::unexpected(Error{
            .code = ErrorCode::FileUnreadable,
            .detail = std::format("its path cannot be made absolute: {}", folder.error().message()),
        });
    }

    std::optional<Error> error;
    ObjectReader root(file, "", error);

    // The version first: a newer file may differ in anything else.
    const std::uint64_t version =
        root.wholeNumber("version", 1, std::numeric_limits<std::uint64_t>::max());
    if (!error && version > kVersion) {
        return std::unexpected(Error{
            .code = ErrorCode::NewerVersion,
            .detail = std::format("the file is version {}, and this engine reads only version {}",
                                  version, kVersion),
        });
    }

    const auto lastId = static_cast<ObjectId>(root.wholeNumber("lastId", 0, kMaxId));
    std::vector<SceneObject> objects = readObjects(root, *folder);
    const Lighting lighting = readLighting(root.object("lighting"));
    if (!error) {
        checkIds(root, objects, lastId);
    }
    if (error) {
        return std::unexpected(*std::move(error));
    }
    return Scene(std::move(objects), lastId, lighting);
}

} // namespace real::scene
