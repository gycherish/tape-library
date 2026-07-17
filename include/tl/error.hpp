#pragma once

#include <expected>
#include <system_error>

namespace tl {

/// Unified error code of the library. Every failure — SCSI sense, status byte
/// or OS call — is mapped onto these values, so callers recognise one set.
/// Enumerators are added as features need them; the library keeps no
/// speculative error taxonomy.
enum class error_code {
    success = 0,
    timeout, ///< a command did not complete within its deadline
    no_device, ///< the target device node is absent
    access_denied, ///< the caller may not open or issue to the device
    device_type_mismatch, ///< the device is not the kind expected (e.g. a changer, not a drive)
    not_ready, ///< device present but not ready (loading, spinning up)
    no_medium, ///< no medium is loaded
    medium_error, ///< unrecoverable read/write medium fault (incl. volume overflow)
    write_protected, ///< the medium is write protected
    hardware_error, ///< an unrecoverable device hardware fault
    illegal_request, ///< the command or its parameters were rejected as invalid
    unit_attention, ///< device state changed (reset, medium change) since last command
    aborted, ///< the command was aborted
    busy, ///< device is busy or its task set is full
    reservation_conflict, ///< the device is reserved by another initiator
};

const std::error_category& error_category() noexcept;

std::error_code make_error_code(error_code code) noexcept;

/// Return type of every fallible operation. Informational tape conditions
/// (filemark, EOM, EOD) are not errors; operations report them as fields of
/// their value type instead.
template <typename T> using result = std::expected<T, std::error_code>;

} // namespace tl

// Register tl::error_code with the std::error_code machinery. Hidden from
// Doxygen via \cond: it is plumbing, not API surface, and the std:: partial
// specialization confuses Doxygen's scope resolution.
/// \cond
template <> struct std::is_error_code_enum<tl::error_code> : std::true_type {};
/// \endcond
