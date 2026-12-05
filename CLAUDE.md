## Project

This repository contains a custom 3D game engine written in modern C++.

The project is currently in its foundation stage. Prefer small, testable
increments. Do not introduce complex architecture before there is a
concrete need.

## Core philosophy

-   Prefer established, mature third-party libraries over implementing
    solved functionality ourselves.
-   Do not reinvent math libraries, ECS frameworks, physics engines,
    audio systems, image decoders, model importers, compression, or
    serialization without a specific and documented reason.
-   Spend development effort on engine-specific architecture, rendering,
    integration, tooling, and features that provide real value.
-   Before proposing a custom implementation, investigate suitable
    existing libraries.
-   Do not add a dependency just because it exists. Explain why it is
    needed now.
-   Do not create abstraction layers or wrappers that add no meaningful
    boundary or behavior.
-   Do not optimize based on guesses. Identify a bottleneck, profile it,
    and verify the result.
-   Prefer understandable, maintainable code over clever code.

## Language and toolchain

-   Use C++23.
-   Use CMake for project configuration and build orchestration.
-   Use Ninja as the build generator.
-   Use vcpkg manifest mode for third-party dependencies.
-   Support MSVC as the primary compiler and clang-cl as an additional
    compiler.
-   Keep compiler-specific extensions and workarounds isolated.
-   Do not silently lower the language standard or rely on undocumented
    compiler behavior.

## C++ guidelines

-   Use RAII and deterministic resource lifetime.
-   Make ownership and borrowing clear.
-   Prefer value semantics where appropriate.
-   Use `const` when it communicates immutability; use `constexpr` when
    compile-time evaluation is genuinely useful.
-   Avoid premature abstractions, unnecessary templates, and clever
    metaprogramming.
-   Avoid raw owning pointers. Use smart pointers or explicit resource
    handles where appropriate.
-   Be deliberate about allocations and copies in performance-sensitive
    code.
-   Prefer data-oriented design when it makes the workload and memory
    access better, not as a blanket rule.
-   Keep public interfaces small and explicit.
-   Use standard library facilities when they are sufficient.
-   Follow the engine-wide type, error-handling, ownership, and layout
    conventions in `docs/conventions.md`.

## Third-party dependencies

Before adding or replacing a dependency, evaluate:

1.  Is it actively maintained and used?
2.  Is its license compatible with this project?
3.  Does it support our target platforms and compilers?
4.  Does it work with our CMake and vcpkg workflow?
5.  Is its API and documentation good enough?
6.  Does it solve a current problem better than the alternatives?
7.  What are its transitive dependencies and long-term costs?

Prefer libraries that are portable and well-integrated with CMake.
Isolate third-party implementation details where useful, but do not
build wrappers without a concrete reason.

Potential library areas include:

-   Math: GLM
-   Windowing and input: SDL3 or another deliberately selected platform
    library
-   Model import: Assimp or a more focused importer, depending on
    required formats
-   Image loading: stb_image or an appropriate maintained alternative
-   Physics: Jolt Physics or another engine-appropriate library
-   Audio: miniaudio
-   ECS: EnTT, if an ECS is actually needed
-   Profiling: Tracy
-   Serialization: choose a format and library based on actual use
    cases; do not confuse ECS with serialization

These are candidates, not an instruction to add all of them immediately.

## Math conventions

Use GLM initially rather than implementing custom vector, matrix, and
quaternion types.

Before graphics integration, explicitly document and test: -
coordinate-system handedness, - vector and matrix conventions, - matrix
storage and multiplication conventions, - angle units, -
projection/depth conventions required by the selected graphics API, -
CPU-to-GPU data layout and alignment.

Do not assume that a mathematically correct transform is automatically
correct for the chosen graphics API.

## Architecture

-   Keep modules focused and dependencies intentional.
-   Avoid circular dependencies.
-   Keep platform and graphics API details out of unrelated core code
    where practical.
-   Make resource ownership and destruction order explicit.
-   Do not create a generic plugin system, job system, allocator
    framework, or render graph before a concrete use case justifies it.
-   Prefer a working vertical slice over a large collection of
    speculative abstractions.

## Build and tests

-   All project targets must build through CMake.
-   Keep dependencies declared in the vcpkg manifest.
-   Add tests for deterministic logic and important invariants.
-   Use Catch2 v3.
-   Keep warnings enabled and fix warnings instead of suppressing them
    without explanation.
-   Run formatting, static analysis, build, and tests after relevant
    changes.
-   Ensure both MSVC and clang-cl remain supported.

## Code quality

-   Follow the repository's `.clang-format` and `.clang-tidy`
    configuration.
-   Use include guards rather than `#pragma once`.
-   Use descriptive names and avoid unnecessary comments.
-   Comments should explain intent, constraints, or non-obvious
    decisions, not restate the code.
-   Keep functions focused.
-   Do not add TODOs unless they describe a real, actionable follow-up.

## Working with the developer

-   Explain important trade-offs before making architectural decisions.
-   The developer is learning engine development and modern C++; explain
    unfamiliar language or graphics concepts when they matter.
-   Do not replace learning opportunities with unexplained large code
    dumps.
-   When changing code, inspect the existing project structure and
    conventions first.
-   Prefer small changes that can be built and tested.
-   Never claim that code builds or tests pass unless they were actually
    run.
-   If a requirement is ambiguous and affects architecture, ask before
    committing to a direction.

## Definition of done

A change is done when: - it solves the stated problem, - it follows
project conventions, - it builds with the relevant compiler
configuration, - relevant tests pass, - dependencies and architectural
consequences are justified, - documentation is updated when behavior or
setup changes.

## Agent skills

### Issue tracker

Issues are tracked in GitHub Issues via the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Default five-role vocabulary (needs-triage, needs-info, ready-for-agent, ready-for-human, wontfix). See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: one `CONTEXT.md` and `docs/adr/` at the repo root. See `docs/agents/domain.md`.
