#include "tl/scsi/read_position.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "tl/scsi/endian.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_read_position = 0x34;
inline constexpr std::uint8_t service_action_long = 0x06; // CDB byte 1, bits 4..0

// READ POSITION long-form data (SSC): flags in byte 0, partition in 4..7,
// logical object number in 8..15, logical file identifier in 16..23.
inline constexpr std::size_t data_min_length = 32;
inline constexpr std::size_t flags_offset = 0;
inline constexpr std::uint8_t bop_mask = 0x80;
inline constexpr std::uint8_t eop_mask = 0x40;
inline constexpr std::size_t partition_offset = 4;
inline constexpr std::size_t block_offset = 8;
inline constexpr std::size_t file_offset = 16;

} // namespace

std::array<std::byte, 10> build_read_position() noexcept {
    std::array<std::byte, 10> cdb{};
    cdb[0] = std::byte{opcode_read_position};
    cdb[1] = std::byte{service_action_long};
    return cdb;
}

position_data parse_read_position(std::span<const std::byte> raw) noexcept {
    position_data data{};
    if (raw.size() < data_min_length) {
        return data;
    }
    const std::uint8_t flags = read_u8(raw, flags_offset);
    data.begin_of_partition = (flags & bop_mask) != 0;
    data.end_of_partition = (flags & eop_mask) != 0;
    data.partition = read_be<std::uint32_t>(raw, partition_offset);
    data.block = read_be<std::uint64_t>(raw, block_offset);
    data.file = read_be<std::uint64_t>(raw, file_offset);
    return data;
}

} // namespace tl::scsi
