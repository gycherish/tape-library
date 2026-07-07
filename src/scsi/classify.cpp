#include "tl/scsi/classify.hpp"

#include <cstdint>

#include "tl/error.hpp"
#include "tl/scsi/sense.hpp"

namespace tl::scsi {
namespace {

// SCSI status byte values (SAM). Only the ones that carry a distinct outcome
// are named; anything else is treated as a benign, non-error status.
inline constexpr std::uint8_t status_good = 0x00;
inline constexpr std::uint8_t status_check_condition = 0x02;
inline constexpr std::uint8_t status_condition_met = 0x04;
inline constexpr std::uint8_t status_busy = 0x08;
inline constexpr std::uint8_t status_reservation_conflict = 0x18;
inline constexpr std::uint8_t status_task_set_full = 0x28;
inline constexpr std::uint8_t status_aca_active = 0x30;
inline constexpr std::uint8_t status_task_aborted = 0x40;

// NOT READY with this ASC means the drive is empty rather than merely not yet
// ready, which callers act on differently (load a tape vs. wait/retry).
inline constexpr std::uint8_t asc_medium_not_present = 0x3A;

error_code classify_sense(const sense_data& sense) noexcept {
    // A CHECK CONDITION whose sense could not be parsed is still a real fault;
    // report it generically rather than swallowing it as success.
    if (!sense.valid) {
        return error_code::hardware_error;
    }

    switch (sense.key) {
    case sense_key::not_ready:
        return sense.asc == asc_medium_not_present ? error_code::no_medium
                                                   : error_code::not_ready;
    case sense_key::medium_error:
    case sense_key::volume_overflow: // wrote past end-of-medium; fold into medium_error
        return error_code::medium_error;
    case sense_key::hardware_error:
    case sense_key::copy_aborted: // no dedicated bucket yet; nearest is a device fault
    case sense_key::miscompare:
    case sense_key::vendor_specific:
        return error_code::hardware_error;
    case sense_key::illegal_request:
        return error_code::illegal_request;
    case sense_key::unit_attention:
        return error_code::unit_attention;
    case sense_key::data_protect:
        return error_code::write_protected;
    case sense_key::aborted_command:
        return error_code::aborted;
    case sense_key::no_sense:
    case sense_key::recovered_error:
    case sense_key::blank_check: // end-of-data; informational, handled as a field
    case sense_key::completed:
        return error_code::success;
    }
    return error_code::success; // sense key value outside the defined set
}

} // namespace

error_code classify(std::uint8_t status, const sense_data& sense) noexcept {
    switch (status) {
    case status_good:
    case status_condition_met:
        return error_code::success;
    case status_busy:
    case status_task_set_full:
    case status_aca_active:
        return error_code::busy;
    case status_reservation_conflict:
        return error_code::reservation_conflict;
    case status_task_aborted:
        return error_code::aborted;
    case status_check_condition:
        return classify_sense(sense);
    default:
        return error_code::success; // no other status byte denotes an error
    }
}

} // namespace tl::scsi
