#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace tl::scsi {

/// SCSI sense key (low nibble of the sense data). Wire format fixed by SPC, so
/// the enumerators carry the protocol values verbatim and keep no invalid-first
/// sentinel.
enum class sense_key : std::uint8_t {
    no_sense = 0x00,
    recovered_error = 0x01,
    not_ready = 0x02,
    medium_error = 0x03,
    hardware_error = 0x04,
    illegal_request = 0x05,
    unit_attention = 0x06,
    data_protect = 0x07,
    blank_check = 0x08,
    vendor_specific = 0x09,
    copy_aborted = 0x0A,
    aborted_command = 0x0B,
    volume_overflow = 0x0D,
    miscompare = 0x0E,
    completed = 0x0F,
};

/// Parsed SCSI sense data. A pure protocol-layer value: it describes what the
/// device reported and carries no judgement about whether the condition is an
/// error. Mapping to the library-wide error code belongs to the seam where the
/// device layer meets the public interface, not here.
struct sense_data {
    bool valid{}; ///< true when a sense structure was successfully parsed
    std::uint8_t response_code{}; ///< 0x70/0x71 fixed, 0x72/0x73 descriptor
    sense_key key{sense_key::no_sense};
    std::uint8_t asc{}; ///< additional sense code
    std::uint8_t ascq{}; ///< additional sense code qualifier
    bool filemark{}; ///< a filemark was encountered
    bool eom{}; ///< end-of-medium was reached
    bool ili{}; ///< incorrect length indicator (block length mismatch)
    bool eod{}; ///< end-of-data (blank check, or ASC/ASCQ 0x00/0x05)
    std::uint32_t information{}; ///< INFORMATION field, e.g. transfer residual
    bool information_valid{}; ///< the VALID bit: INFORMATION holds a defined value
};

/// Parse a raw SCSI sense buffer into a structured value, accepting both the
/// fixed (0x70/0x71) and descriptor (0x72/0x73) formats. A buffer that is empty,
/// too short, or carries an unrecognised response code yields a value with
/// valid == false and all fields at their defaults.
sense_data parse_sense(std::span<const std::byte> raw) noexcept;

} // namespace tl::scsi
