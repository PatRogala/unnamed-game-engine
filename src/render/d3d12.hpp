#ifndef REAL_RENDER_D3D12_HPP
#define REAL_RENDER_D3D12_HPP

// The Windows and Direct3D 12 headers for the render subsystem's implementation, in the one order
// that works: the Agility SDK's <directx/d3d12.h> must come before anything that could pull in the
// Windows SDK's older d3d12.h, and NOMINMAX must be defined before anything includes windows.h.
// Include Direct3D helper headers here rather than ahead of this header. Never included from a
// public header.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <directx/d3d12.h>
#include <directx/d3d12sdklayers.h>
#include <directx/d3dx12_check_feature_support.h>
#include <wrl/client.h>

#include <string>
#include <string_view>

#include <Windows.h>
#include <dxgi1_6.h>
#include <dxgidebug.h>

namespace real::render::detail {

using Microsoft::WRL::ComPtr;

// "0x80070057 (The parameter is incorrect.)", for logging a failed call.
[[nodiscard]] std::string describe(HRESULT result);

// Converts text from a Win32 or DXGI structure to UTF-8.
[[nodiscard]] std::string toUtf8(std::wstring_view text);

} // namespace real::render::detail

#endif // REAL_RENDER_D3D12_HPP
