#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tl::scsi {

/// CODE SET values (SPC). The identifier bytes are, respectively, raw binary,
/// ASCII graphic codes, or UTF-8.
inline constexpr std::uint8_t code_set_binary = 0x01;
inline constexpr std::uint8_t code_set_ascii = 0x02;
inline constexpr std::uint8_t code_set_utf8 = 0x03;

/// DESIGNATOR TYPE values (SPC). Only the ones this library reasons about are
/// named; the field is carried verbatim so other types still round-trip.
inline constexpr std::uint8_t designator_type_vendor_specific = 0x00;
inline constexpr std::uint8_t designator_type_t10_vendor_id = 0x01;
inline constexpr std::uint8_t designator_type_eui64 = 0x02;
inline constexpr std::uint8_t designator_type_naa = 0x03;

/// A SCSI device identification designator: the (code set, designator type,
/// identifier) triple shared by the INQUIRY VPD page 0x83 designation
/// descriptors and the READ ELEMENT STATUS DVCID area. Two designators name the
/// same device when all three fields are equal, which lets a changer's reported
/// drive identifier be matched against a drive's own designators regardless of
/// whether it is an ASCII serial or a binary NAA/EUI-64 value.
struct device_designator {
    std::uint8_t code_set{}; ///< CODE SET (binary/ASCII/UTF-8)
    std::uint8_t designator_type{}; ///< DESIGNATOR TYPE (vendor/T10/EUI-64/NAA/...)
    std::vector<std::byte> id; ///< raw identifier bytes, exactly as on the wire

    bool operator==(const device_designator&) const = default;
};

} // namespace tl::scsi
