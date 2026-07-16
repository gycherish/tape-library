#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tl::scsi {

// MAM (medium auxiliary memory) attribute identifiers, from SPC/SSC. Only the
// attributes the library reads are named here; more are added as needed.
inline constexpr std::uint16_t mam_load_count = 0x0003;
inline constexpr std::uint16_t mam_medium_manufacturer = 0x0400;
inline constexpr std::uint16_t mam_medium_serial_number = 0x0401;
inline constexpr std::uint16_t mam_medium_manufacture_date = 0x0406;

// Attribute FORMAT (low bits of the attribute's flag byte): how the value reads.
inline constexpr std::uint8_t mam_format_binary = 0x00;
inline constexpr std::uint8_t mam_format_ascii = 0x01;
inline constexpr std::uint8_t mam_format_text = 0x02;

/// One attribute returned by READ ATTRIBUTE: its identifier, format and raw
/// value bytes. The caller interprets the value per the format.
struct mam_attribute {
    std::uint16_t id{};
    std::uint8_t format{};
    std::vector<std::byte> value;
};

/// Build the 16-byte CDB for READ ATTRIBUTE (ATTRIBUTE VALUES), returning the
/// attributes of partition 0 starting at `first_attribute` (use 0 for all), up
/// to `allocation_length` bytes.
std::array<std::byte, 16> build_read_attribute(
    std::uint16_t first_attribute, std::uint32_t allocation_length) noexcept;

/// Parse an ATTRIBUTE VALUES buffer into its attributes. A buffer too short for
/// the header yields an empty list; a truncated trailing attribute is dropped.
std::vector<mam_attribute> parse_attributes(std::span<const std::byte> raw);

} // namespace tl::scsi
