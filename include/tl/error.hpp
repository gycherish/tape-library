#pragma once

#include <expected>
#include <system_error>

namespace tl {

/// Unified error code of the library. Enumerators are added as features need
/// them; the library keeps no speculative error taxonomy.
enum class error_code {
    success = 0,
    unknown = 1,
};

const std::error_category& error_category() noexcept;

std::error_code make_error_code(error_code code) noexcept;

/// Return type of every fallible operation. Informational tape conditions
/// (filemark, EOM, EOD) are not errors; operations report them as fields of
/// their value type instead.
template <typename T> using result = std::expected<T, std::error_code>;

} // namespace tl

template <> struct std::is_error_code_enum<tl::error_code> : std::true_type {};
