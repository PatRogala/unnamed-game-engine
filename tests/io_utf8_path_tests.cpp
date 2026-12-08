#include "real/io/utf8_path.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

namespace {

// "C:/models/Łódź.glb", whose Ł no Western European code page holds, in UTF-8.
constexpr const char* kUtf8 = "C:/models/\xC5\x81\xC3\xB3"
                              "d\xC5\xBA.glb";

} // namespace

TEST_CASE("A path becomes UTF-8 text, whatever the system's code page", "[io][utf8_path]") {
    const std::filesystem::path path{u8"C:/models/\u0141\u00F3d\u017A.glb"};

    CHECK(real::io::toUtf8(path) == kUtf8);
    CHECK(real::io::toUtf8(path.stem()) == std::string{"\xC5\x81\xC3\xB3"
                                                       "d\xC5\xBA"});
}

TEST_CASE("UTF-8 text becomes the path it spells", "[io][utf8_path]") {
    CHECK(real::io::pathFromUtf8(kUtf8) ==
          std::filesystem::path{u8"C:/models/\u0141\u00F3d\u017A.glb"});
    CHECK(real::io::toUtf8(real::io::pathFromUtf8(kUtf8)) == kUtf8);
}
