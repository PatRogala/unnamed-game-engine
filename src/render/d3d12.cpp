#include "d3d12.hpp"

#include <cstdint>
#include <format>
#include <system_error>

namespace real::render::detail {

std::string describe(HRESULT result) {
    // Microsoft's standard library implements system_category().message() with FormatMessage,
    // which also knows the D3D12 and DXGI codes.
    std::string message = std::system_category().message(result);
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r')) {
        message.pop_back();
    }
    return std::format("{:#010x} ({})", static_cast<std::uint32_t>(result), message);
}

std::string toUtf8(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    const int wideLength = static_cast<int>(text.size());
    // NOLINTBEGIN(bugprone-suspicious-stringview-data-usage): the length is passed alongside the
    // pointer, so the text need not be null-terminated.
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), wideLength, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), wideLength, result.data(), length, nullptr,
                        nullptr);
    // NOLINTEND(bugprone-suspicious-stringview-data-usage)
    return result;
}

} // namespace real::render::detail
