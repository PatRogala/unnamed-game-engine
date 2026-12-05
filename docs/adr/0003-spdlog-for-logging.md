# ADR-0003: spdlog for logging, behind thin engine macros

- Status: Accepted
- Date: 2026-12-05

## Context

The engine needs to emit log messages tagged with a log category (the subsystem a message comes
from) and a log level. The project prefers a maintained library over its own logging framework.
All candidates below are MIT-licensed and available in vcpkg without extra dependencies:

1. **spdlog.** The most widely used C++ logging library. Logging is synchronous by default, with
   an optional async mode. The vcpkg port uses `std::format` instead of the fmt library when its
   default `fmt` feature is turned off.
2. **quill.** An asynchronous, low-latency logger: a background thread does the formatting and
   writing, so the calling thread does less work. That thread has to be started and managed,
   all logging goes through macros, and a crash can lose messages that were not yet written.
3. **plog.** Small and simple, but less used and less actively developed.

Nothing has shown that the cost of logging matters yet.

## Decision

The engine uses spdlog 1.x with `std::format` (`"default-features": false` in `vcpkg.json`), and
logs synchronously to stderr and to the debugger output.

Engine code logs through `REAL_LOG_TRACE` … `REAL_LOG_CRITICAL` in `real/log.hpp`, which expand to
`SPDLOG_LOGGER_CALL`. The macros exist to:

- record the caller's file and line, which a function with a variadic, compile-time-checked
  format string cannot capture;
- limit the category to the closed `real::log::Category` list;
- keep spdlog's API out of call sites, so the backend can change without touching them.

Every level is compiled into every build; levels are filtered at runtime, per category, starting
at Debug without `NDEBUG` and Info otherwise.

Each category is a separate `spdlog::logger`, created on first use as a function-local static and
not added to spdlog's global registry. There is no initialization call.

Assertions do not go through logging (ADR-0002): a failed assertion must report even when logging
is broken or not running, and synchronous logging leaves nothing buffered when the program aborts.

## Consequences

- spdlog is a PUBLIC dependency of `real::engine`, because the macros expand in the code that uses
  them.
- A log call evaluates its arguments even when its level is filtered out, unlike a disabled
  assertion.
- The loggers are destroyed after `main()` returns, so logging from a static object's destructor
  is not supported.
- Move to an explicit, RAII-owned logging setup when there is something to configure at startup,
  such as a log file or levels loaded from settings. Call sites do not change.
- Revisit async logging or quill only if profiling shows logging costing frame time.
- Compile-time removal of low levels (`SPDLOG_ACTIVE_LEVEL`) can be added inside the macros if a
  measured need appears.
