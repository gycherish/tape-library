#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace tl::scsi {

/// Parsed READ POSITION (long form) data.
struct position_data {
    std::uint32_t partition{}; ///< current partition
    std::uint64_t block{}; ///< logical object (block) number
    std::uint64_t file{}; ///< logical file identifier (filemarks from the start)
    bool begin_of_partition{}; ///< positioned at the start of the partition
    bool end_of_partition{}; ///< positioned at the end of the partition
};

/// Build a 10-byte CDB for READ POSITION in long form (service action 0x06),
/// which reports the partition, block and file position.
std::array<std::byte, 10> build_read_position() noexcept;

/// Parse a READ POSITION long-form data-in buffer. A buffer shorter than the
/// 32-byte long-form structure yields a default-constructed value.
position_data parse_read_position(std::span<const std::byte> raw) noexcept;

} // namespace tl::scsi
