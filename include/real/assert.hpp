#ifndef REAL_ASSERT_HPP
#define REAL_ASSERT_HPP

// Assertions catch programmer errors: broken preconditions and violated invariants.
// They are not a way to handle recoverable failures; see docs/conventions.md.
//
//   REAL_ASSERT(condition)
//   REAL_ASSERT(condition, "message")   the message must be a string literal
//   REAL_UNREACHABLE()                  fatal in every build
//
// A failed assertion reports the failure on stderr and in the debugger output, breaks
// into an attached debugger, and aborts. With REAL_ENABLE_ASSERTS set to 0, REAL_ASSERT
// does not evaluate its condition, so the condition must not have side effects the
// program relies on. A condition with a top-level comma needs its own parentheses.

#include <source_location>
#include <string_view>

#ifndef REAL_ENABLE_ASSERTS
#error "REAL_ENABLE_ASSERTS is not defined; link against the real::engine CMake target"
#endif

namespace real::detail {

[[noreturn]] void assertionFailed(std::string_view condition, std::string_view message,
                                  const std::source_location& location) noexcept;

[[noreturn]] void unreachableReached(const std::source_location& location) noexcept;

[[nodiscard]] bool isDebuggerAttached() noexcept;

} // namespace real::detail

// The debugger break is in the macro, not in assertionFailed(), so that the debugger
// stops on the line that failed. __debugbreak() is supported by MSVC and clang-cl.
// NOLINTBEGIN(cppcoreguidelines-macro-usage): only a macro can capture the condition's
// text and break at the caller's line, and only a macro can compile the check out.
#define REAL_DETAIL_BREAK_IF_DEBUGGING()                                                           \
    do {                                                                                           \
        if (::real::detail::isDebuggerAttached()) {                                                \
            __debugbreak();                                                                        \
        }                                                                                          \
    } while (false)

#if REAL_ENABLE_ASSERTS

// `"" __VA_ARGS__` concatenates the optional message onto an empty string literal, which
// makes the message optional and rejects anything but a string literal.
#define REAL_ASSERT(condition, ...)                                                                \
    do {                                                                                           \
        if (!static_cast<bool>(condition)) [[unlikely]] {                                          \
            REAL_DETAIL_BREAK_IF_DEBUGGING();                                                      \
            ::real::detail::assertionFailed(#condition, "" __VA_ARGS__,                            \
                                            std::source_location::current());                      \
        }                                                                                          \
    } while (false)

#else

// sizeof is an unevaluated context: the condition and message are still type-checked, so
// a disabled assertion cannot rot, and variables used only in it do not become unused.
#define REAL_ASSERT(condition, ...)                                                                \
    do {                                                                                           \
        static_cast<void>(sizeof(static_cast<bool>(condition)));                                   \
        static_cast<void>(sizeof("" __VA_ARGS__));                                                 \
    } while (false)

#endif

#define REAL_UNREACHABLE()                                                                         \
    do {                                                                                           \
        REAL_DETAIL_BREAK_IF_DEBUGGING();                                                          \
        ::real::detail::unreachableReached(std::source_location::current());                       \
    } while (false)
// NOLINTEND(cppcoreguidelines-macro-usage)

#endif // REAL_ASSERT_HPP
