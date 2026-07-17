#include "tl/scsi/log_sense.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "tl/scsi/endian.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_log_sense = 0x4D;
inline constexpr std::uint8_t page_control_cumulative = 0x40; // PC = 01b in byte 2 bits 7..6
inline constexpr std::uint8_t page_code_mask = 0x3F;
inline constexpr std::size_t cdb_page_code_offset = 2;
inline constexpr std::size_t cdb_alloc_offset = 7;
inline constexpr std::uint8_t byte_shift = 8;
inline constexpr std::uint16_t byte_mask = 0xFF;

// Log page header (SPC): page code in byte 0 (low 6 bits), page length in bytes
// 2..3; log parameters from byte 4.
inline constexpr std::size_t log_header_length = 4;
inline constexpr std::size_t log_page_code_offset = 0;
inline constexpr std::size_t log_page_length_offset = 2;

// Log parameter (SPC): parameter code in bytes 0..1, length in byte 3, value
// from byte 4.
inline constexpr std::size_t param_header_length = 4;
inline constexpr std::size_t param_length_offset = 3;
inline constexpr std::size_t param_value_offset = 4;
inline constexpr std::size_t capacity_value_size = 4; // 4-byte megabyte value

// Tape Capacity page (0x31) parameter codes; values are in MiB.
inline constexpr std::uint16_t param_main_remaining = 0x0001;
inline constexpr std::uint16_t param_main_maximum = 0x0003;
inline constexpr std::uint64_t bytes_per_mib = 1024ULL * 1024ULL;

} // namespace

std::array<std::byte, 10> build_log_sense(
    std::uint8_t page_code, std::uint16_t allocation_length) noexcept {
    std::array<std::byte, 10> cdb{};
    cdb[0] = std::byte{opcode_log_sense};
    cdb[cdb_page_code_offset] =
        std::byte{static_cast<std::uint8_t>(page_control_cumulative | (page_code & page_code_mask))};
    cdb[cdb_alloc_offset] = std::byte{static_cast<std::uint8_t>(allocation_length >> byte_shift)};
    cdb[cdb_alloc_offset + 1] = std::byte{static_cast<std::uint8_t>(allocation_length & byte_mask)};
    return cdb;
}

std::optional<tape_capacity_log> parse_tape_capacity(std::span<const std::byte> raw) {
    if (raw.size() < log_header_length
        || (read_u8(raw, log_page_code_offset) & page_code_mask) != log_page_tape_capacity) {
        return std::nullopt;
    }
    const std::size_t page_length = read_be<std::uint16_t>(raw, log_page_length_offset);
    const std::size_t declared_end = log_header_length + page_length;
    const std::size_t end = declared_end < raw.size() ? declared_end : raw.size();

    tape_capacity_log cap;
    std::size_t offset = log_header_length;
    while (offset + param_header_length <= end) {
        const std::uint16_t code = read_be<std::uint16_t>(raw, offset);
        const std::size_t length = read_u8(raw, offset + param_length_offset);
        if (offset + param_value_offset + length > raw.size()) {
            break; // truncated parameter
        }
        if (length >= capacity_value_size) {
            const std::uint64_t mib = read_be<std::uint32_t>(raw, offset + param_value_offset);
            if (code == param_main_maximum) {
                cap.max_bytes = mib * bytes_per_mib;
            } else if (code == param_main_remaining) {
                cap.remaining_bytes = mib * bytes_per_mib;
            }
        }
        offset += param_header_length + length;
    }
    return cap;
}

} // namespace tl::scsi
