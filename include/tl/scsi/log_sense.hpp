#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace tl::scsi {

/// Log page code for the Tape Capacity page (SSC/LTO).
inline constexpr std::uint8_t log_page_tape_capacity = 0x31;

/// Main-partition maximum and remaining capacity in bytes, from the Tape
/// Capacity log page (the page reports megabytes, 1 MiB = 2^20 bytes).
struct tape_capacity_log {
    std::uint64_t max_bytes{};
    std::uint64_t remaining_bytes{};
};

/// Build a 10-byte CDB for LOG SENSE of `page_code`, requesting the current
/// cumulative values (PC = 01b) up to `allocation_length` bytes.
std::array<std::byte, 10> build_log_sense(
    std::uint8_t page_code, std::uint16_t allocation_length) noexcept;

/// Parse a Tape Capacity log page (0x31) buffer into the main-partition maximum
/// and remaining capacity. Returns nullopt when the buffer is too short or is
/// not page 0x31; a missing capacity parameter leaves its field at 0.
std::optional<tape_capacity_log> parse_tape_capacity(std::span<const std::byte> raw);

} // namespace tl::scsi
