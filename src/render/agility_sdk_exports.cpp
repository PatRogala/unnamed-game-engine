// Tells the Direct3D 12 loader to use the Agility SDK runtime shipped next to the executable
// instead of the operating system's. The loader looks these names up among the executable's own
// exports, so this file is compiled into each application by real_use_agility_sdk() rather than
// into the engine library. See docs/adr/0010-graphics-device-initialization.md.

#include <directx/d3d12.h>

// The names and types are fixed by the loader. NOLINTBEGIN: the names cannot follow the project's
// naming rules, and D3D12SDKPath must be a mutable, non-const pointer for the loader to read it.
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
__declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}
// NOLINTEND
