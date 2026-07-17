#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace tl::scsi {

/// Peripheral device types reported in standard INQUIRY byte 0. Only the two
/// this library discovers are named; the field is exposed as its raw value so
/// other types pass through without a speculative enumeration.
inline constexpr std::uint8_t device_type_tape = 0x01;
inline constexpr std::uint8_t device_type_medium_changer = 0x08;

/// VPD page codes used by discovery.
inline constexpr std::uint8_t vpd_page_unit_serial = 0x80;
inline constexpr std::uint8_t vpd_page_device_id = 0x83;

/// Standard INQUIRY data (SPC), trimmed to what device discovery needs. String
/// fields have their trailing ASCII padding (spaces and NULs) removed.
struct inquiry_data {
    bool valid{}; ///< true when the mandatory header was present
    std::uint8_t peripheral_device_type{}; ///< low 5 bits of byte 0
    bool removable{}; ///< RMB, byte 1 bit 7
    std::string vendor; ///< T10 vendor identification, bytes 8..15
    std::string product; ///< product identification, bytes 16..31
    std::string revision; ///< product revision level, bytes 32..35
};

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

/// Build a 6-byte CDB for a standard INQUIRY requesting `allocation_length`
/// bytes of data-in.
std::array<std::byte, 6> build_inquiry(std::uint16_t allocation_length) noexcept;

/// Build a 6-byte CDB for an INQUIRY of VPD `page` (EVPD set), requesting
/// `allocation_length` bytes of data-in.
std::array<std::byte, 6> build_inquiry_vpd(std::uint8_t page, std::uint16_t allocation_length) noexcept;

/// Parse a standard INQUIRY data-in buffer. A buffer too short to carry the
/// mandatory header yields valid == false; vendor/product/revision are filled
/// only when the buffer reaches through byte 35.
inquiry_data parse_inquiry(std::span<const std::byte> raw);

/// Parse the unit serial number from a VPD page 0x80 buffer. Returns an empty
/// string when the page is absent, malformed, or carries no serial.
std::string parse_unit_serial(std::span<const std::byte> raw);

/// Parse the device identification designators from a VPD page 0x83 buffer.
/// Returns the designators that identify the device itself (association: logical
/// unit or target device), carrying each one's code set, designator type and
/// raw identifier bytes verbatim so binary NAA/EUI-64 values survive intact.
/// Port designators are dropped; a wrong or truncated page yields an empty list.
std::vector<device_designator> parse_device_identification(std::span<const std::byte> raw);

} // namespace tl::scsi
