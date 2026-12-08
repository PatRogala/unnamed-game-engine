# ADR-0010: Graphics device initialization

- Status: Accepted; its rule on validation warnings is superseded by
  [ADR-0012](0012-validation-warnings-fail.md)
- Date: 2026-12-06

## Context

[ADR-0007](0007-direct3d-12-on-windows.md) chose Direct3D 12 with the Agility SDK, a feature
level 12_2 baseline, and the debug layer and DRED in builds with assertions enabled. It left open
how the engine picks a GPU, how an executable loads the Agility SDK's runtime, and what happens
when the debug layer reports a mistake. The first renderer code has to settle all three, and each
is awkward to change once applications depend on it.

## Decision

- **The renderer owns the device.** `real::render::Renderer` creates the DXGI factory, the
  device, a direct command queue, and a fence. There is no public device type: with one window at a
  time ([ADR-0009](0009-platform-api-shape.md)), one renderer owning one device is accurate. A
  separate device type is introduced when a second window or renderer needs to share it.
- **Adapter selection checks the whole baseline up front.** Adapters are enumerated in
  high-performance order, software adapters are skipped, and the first one that supports feature
  level 12_2, Shader Model 6.6, resource binding tier 3, and Enhanced Barriers is used. There is no
  WARP fallback and no override. Creation fails with `NoSuitableAdapter` and logs every adapter
  with the reason it was rejected, instead of failing later inside a draw. The selection rule is a
  pure function, unit-tested without a GPU. Adapters after the first suitable one are listed but
  get no device: creating one only to destroy it can deadlock NVIDIA's driver, whose background
  shader compilation for the new device calls back into the runtime while the destruction holds
  a lock, and DXGI may list the chosen GPU a second time, for example beside a virtual display
  adapter (added 2026-12-08).
- **The Agility SDK is loaded through exported globals.** `D3D12SDKVersion` and `D3D12SDKPath` must
  be exported from the executable, and a static library cannot export them on its behalf: the
  linker drops an object nothing references. The CMake function `real_use_agility_sdk(target)`
  therefore adds the exports to the executable and copies the SDK's DLLs into a `D3D12/` folder
  next to it. Every application that creates a renderer calls it. The loaded runtime version and
  its location are logged at startup, because an executable without the exports silently gets
  the operating system's runtime. With the exports but without the DLLs, device creation fails,
  and the HRESULT saying so is logged for each adapter.
- **Validation errors end the program.** A debug-layer message of severity ERROR or CORRUPTION is
  API misuse, which this codebase treats as a programmer error: it is logged under the `render`
  category and then fails an assertion. Warnings and below are only logged (superseded: warnings
  fail too since [ADR-0012](0012-validation-warnings-fail.md)). A message ID that
  proves to be noise is suppressed individually, with the reason next to it.
- **GPU-based validation** is requested through the renderer's creation description, which the
  sandbox sets from `--gpu-validation`. If the debug layer cannot be enabled, the renderer warns
  and continues.

## Considered options

- **`ID3D12SDKConfiguration1::CreateDeviceFactory`** loads the Agility SDK from a path chosen in
  code and needs no exports, so it would work from inside the static library. Rejected for now:
  it is newer and less documented, and it configures the debug layer and DRED through the factory
  instead of the calls every sample and reference uses.
- **Logging validation errors and continuing**, or breaking only when a debugger is attached.
  Rejected: an error that can be scrolled past gets ignored, and ignored API misuse surfaces later
  as a device removal far from its cause.

## Consequences

- Running anything that creates a renderer, including the `sandbox.lifecycle` test, needs a
  DirectX 12 Ultimate GPU. Such tests carry the CTest label `gpu`, which CI's GPU-less runners
  exclude; locally they still fail when no suitable GPU is found.
- DRED is enabled before device creation, but reading its report on device removal is added by
  the change that first records commands, when there is something to report.
