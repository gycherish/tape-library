#include "tl/scsi/read_attribute.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "tl/scsi/endian.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_read_attribute = 0x8C;
inline constexpr std::uint8_t service_action_values = 0x00; // byte 1 bits 4..0
inline constexpr std::uint8_t byte_shift = 8;
inline constexpr std::uint32_t byte_mask = 0xFF;

// CDB (16 bytes): first attribute identifier in bytes 8..9 (big-endian),
// allocation length in bytes 10..13 (big-endian).
inline constexpr std::size_t cdb_first_attr_offset = 8;
inline constexpr std::size_t cdb_alloc_offset = 10;

// Response: a 4-byte available-data header, then attribute entries. Each entry
// is a 2-byte identifier, a flag byte (bit 7 read-only, low bits FORMAT), a
// 2-byte value length and the value.
inline constexpr std::size_t header_length = 4;
inline constexpr std::size_t entry_header_length = 5;
inline constexpr std::size_t entry_id_offset = 0;
inline constexpr std::size_t entry_flags_offset = 2;
inline constexpr std::size_t entry_length_offset = 3;
inline constexpr std::size_t entry_value_offset = 5;
inline constexpr std::uint8_t format_mask = 0x03; // FORMAT is the low 2 bits

} // namespace

std::array<std::byte, 16> build_read_attribute(
    std::uint16_t first_attribute, std::uint32_t allocation_length) noexcept {
    std::array<std::byte, 16> cdb{};
    cdb[0] = std::byte{opcode_read_attribute};
    cdb[1] = std::byte{service_action_values};
    cdb[cdb_first_attr_offset] = std::byte{static_cast<std::uint8_t>(first_attribute >> byte_shift)};
    cdb[cdb_first_attr_offset + 1] = std::byte{static_cast<std::uint8_t>(first_attribute & byte_mask)};
    cdb[cdb_alloc_offset] = std::byte{static_cast<std::uint8_t>((allocation_length >> 24) & byte_mask)};
    cdb[cdb_alloc_offset + 1] = std::byte{static_cast<std::uint8_t>((allocation_length >> 16) & byte_mask)};
    cdb[cdb_alloc_offset + 2] = std::byte{static_cast<std::uint8_t>((allocation_length >> byte_shift) & byte_mask)};
    cdb[cdb_alloc_offset + 3] = std::byte{static_cast<std::uint8_t>(allocation_length & byte_mask)};
    return cdb;
}

std::vector<mam_attribute> parse_attributes(std::span<const std::byte> raw) {
    std::vector<mam_attribute> attrs;
    if (raw.size() < header_length) {
        return attrs;
    }
    std::size_t offset = header_length;
    while (offset + entry_header_length <= raw.size()) {
        const std::uint16_t id = read_be<std::uint16_t>(raw, offset + entry_id_offset);
        const std::uint8_t format = read_u8(raw, offset + entry_flags_offset) & format_mask;
        const std::size_t length = read_be<std::uint16_t>(raw, offset + entry_length_offset);
        const std::size_t value_start = offset + entry_value_offset;
        if (value_start + length > raw.size()) {
            break; // truncated trailing attribute
        }
        const auto value = raw.subspan(value_start, length);
        attrs.push_back(mam_attribute{
            .id = id, .format = format, .value = {value.begin(), value.end()}});
        offset = value_start + length;
    }
    return attrs;
}

} // namespace tl::scsi
