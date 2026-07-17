#include "tl/scsi/report_density_support.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "tl/scsi/endian.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_report_density_support = 0x44;
inline constexpr std::size_t cdb_alloc_offset = 7; // allocation length in bytes 7..8
inline constexpr std::uint8_t byte_shift = 8;
inline constexpr std::uint16_t byte_mask = 0xFF;

// Header (SSC): AVAILABLE DENSITY SUPPORT LENGTH in bytes 0..1 (counts from
// byte 2), then reserved; density support data blocks from byte 4.
inline constexpr std::size_t header_length = 4;
inline constexpr std::size_t available_length_offset = 0;
inline constexpr std::size_t length_field_bytes = 2; // the length counts from byte 2
inline constexpr std::size_t contents_offset = 4;

// Density support data block (SSC): 52 bytes; primary density code in byte 0,
// WRTOK is byte 2 bit 7.
inline constexpr std::size_t descriptor_length = 52;
inline constexpr std::size_t primary_code_offset = 0;
inline constexpr std::size_t flags_offset = 2;
inline constexpr std::uint8_t wrtok_mask = 0x80;

} // namespace

std::array<std::byte, 10> build_report_density_support(std::uint16_t allocation_length) noexcept {
    std::array<std::byte, 10> cdb{};
    cdb[0] = std::byte{opcode_report_density_support};
    cdb[cdb_alloc_offset] = std::byte{static_cast<std::uint8_t>(allocation_length >> byte_shift)};
    cdb[cdb_alloc_offset + 1] = std::byte{static_cast<std::uint8_t>(allocation_length & byte_mask)};
    return cdb;
}

std::vector<density_support> parse_density_support(std::span<const std::byte> raw) {
    std::vector<density_support> out;
    if (raw.size() < header_length) {
        return out;
    }
    const std::size_t available = read_be<std::uint16_t>(raw, available_length_offset);
    const std::size_t declared_end = length_field_bytes + available;
    const std::size_t end = declared_end < raw.size() ? declared_end : raw.size();

    std::size_t offset = contents_offset;
    while (offset + descriptor_length <= end) {
        out.push_back(density_support{
            .code = read_u8(raw, offset + primary_code_offset),
            .writable = (read_u8(raw, offset + flags_offset) & wrtok_mask) != 0});
        offset += descriptor_length;
    }
    return out;
}

} // namespace tl::scsi
