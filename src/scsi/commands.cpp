#include "tl/scsi/commands.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t byte_mask = 0xFF;
inline constexpr std::uint8_t shift_8 = 8;
inline constexpr std::uint8_t shift_16 = 16;

// Opcodes.
inline constexpr std::uint8_t opcode_test_unit_ready = 0x00;
inline constexpr std::uint8_t opcode_rewind = 0x01;
inline constexpr std::uint8_t opcode_read = 0x08;
inline constexpr std::uint8_t opcode_write = 0x0A;
inline constexpr std::uint8_t opcode_write_filemarks = 0x10;
inline constexpr std::uint8_t opcode_space = 0x11;
inline constexpr std::uint8_t opcode_load_unload = 0x1B;
inline constexpr std::uint8_t opcode_prevent_allow = 0x1E;
inline constexpr std::uint8_t opcode_locate10 = 0x2B;
inline constexpr std::uint8_t opcode_locate16 = 0x92;
inline constexpr std::uint8_t opcode_move_medium = 0xA5;
inline constexpr std::uint8_t opcode_initialize_element_status = 0x07;

inline constexpr std::uint8_t fixed_bit = 0x01; // READ(6)/WRITE(6) byte 1
inline constexpr std::uint8_t setmark_bit = 0x02; // WRITE FILEMARKS byte 1 (WSMK)
inline constexpr std::uint8_t load_bit = 0x01; // LOAD UNLOAD byte 4
inline constexpr std::uint8_t prevent_bit = 0x01; // PREVENT ALLOW byte 4
inline constexpr std::uint8_t change_partition_bit = 0x02; // LOCATE(10)/LOCATE(16) byte 1 CP
inline constexpr std::uint8_t dest_type_shift = 3; // LOCATE(16) byte 1 DEST_TYPE

std::uint8_t high24(std::uint32_t v) noexcept {
    return static_cast<std::uint8_t>((v >> shift_16) & byte_mask);
}
std::uint8_t mid24(std::uint32_t v) noexcept {
    return static_cast<std::uint8_t>((v >> shift_8) & byte_mask);
}
std::uint8_t low24(std::uint32_t v) noexcept {
    return static_cast<std::uint8_t>(v & byte_mask);
}

/// Write a big-endian value of `width` bytes into `cdb` starting at `offset`.
template <std::size_t N>
void put_be(std::array<std::byte, N>& cdb, std::size_t offset, std::uint64_t value,
    std::size_t width) noexcept {
    for (std::size_t i = 0; i < width; ++i) {
        const std::size_t shift = (width - 1 - i) * 8;
        cdb[offset + i] = std::byte{static_cast<std::uint8_t>((value >> shift) & byte_mask)};
    }
}

} // namespace

std::array<std::byte, 6> build_test_unit_ready() noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_test_unit_ready};
    return cdb;
}

std::array<std::byte, 6> build_rewind() noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_rewind};
    return cdb;
}

std::array<std::byte, 6> build_space(space_code code, std::int64_t count) noexcept {
    const auto magnitude = static_cast<std::uint32_t>(count); // low 24 bits are two's-complement
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_space};
    cdb[1] = std::byte{static_cast<std::uint8_t>(code)};
    cdb[2] = std::byte{high24(magnitude)};
    cdb[3] = std::byte{mid24(magnitude)};
    cdb[4] = std::byte{low24(magnitude)};
    return cdb;
}

std::array<std::byte, 10> build_locate10(std::uint32_t block, std::uint32_t partition) noexcept {
    std::array<std::byte, 10> cdb{};
    cdb[0] = std::byte{opcode_locate10};
    if (partition != 0) {
        cdb[1] = std::byte{change_partition_bit};
    }
    put_be(cdb, 3, block, 4);
    cdb[8] = std::byte{static_cast<std::uint8_t>(partition & byte_mask)};
    return cdb;
}

std::array<std::byte, 16> build_locate(
    locate_target target, std::uint64_t identifier, std::uint32_t partition) noexcept {
    std::array<std::byte, 16> cdb{};
    cdb[0] = std::byte{opcode_locate16};
    std::uint8_t flags = static_cast<std::uint8_t>(static_cast<std::uint8_t>(target) << dest_type_shift);
    if (partition != 0) {
        flags |= change_partition_bit;
    }
    cdb[1] = std::byte{flags};
    cdb[3] = std::byte{static_cast<std::uint8_t>(partition & byte_mask)};
    put_be(cdb, 4, identifier, 8);
    return cdb;
}

std::array<std::byte, 6> build_write_filemarks(std::uint32_t count, bool setmarks) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_write_filemarks};
    cdb[1] = std::byte{static_cast<std::uint8_t>(setmarks ? setmark_bit : 0)};
    cdb[2] = std::byte{high24(count)};
    cdb[3] = std::byte{mid24(count)};
    cdb[4] = std::byte{low24(count)};
    return cdb;
}

std::array<std::byte, 6> build_read(std::uint32_t length, bool fixed) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_read};
    cdb[1] = std::byte{static_cast<std::uint8_t>(fixed ? fixed_bit : 0)};
    cdb[2] = std::byte{high24(length)};
    cdb[3] = std::byte{mid24(length)};
    cdb[4] = std::byte{low24(length)};
    return cdb;
}

std::array<std::byte, 6> build_write(std::uint32_t length, bool fixed) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_write};
    cdb[1] = std::byte{static_cast<std::uint8_t>(fixed ? fixed_bit : 0)};
    cdb[2] = std::byte{high24(length)};
    cdb[3] = std::byte{mid24(length)};
    cdb[4] = std::byte{low24(length)};
    return cdb;
}

std::array<std::byte, 6> build_load_unload(bool load) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_load_unload};
    cdb[4] = std::byte{static_cast<std::uint8_t>(load ? load_bit : 0)};
    return cdb;
}

std::array<std::byte, 6> build_prevent_allow(bool prevent) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_prevent_allow};
    cdb[4] = std::byte{static_cast<std::uint8_t>(prevent ? prevent_bit : 0)};
    return cdb;
}

std::array<std::byte, 12> build_move_medium(
    std::uint16_t transport, std::uint16_t source, std::uint16_t destination) noexcept {
    std::array<std::byte, 12> cdb{};
    cdb[0] = std::byte{opcode_move_medium};
    put_be(cdb, 2, transport, 2);
    put_be(cdb, 4, source, 2);
    put_be(cdb, 6, destination, 2);
    return cdb;
}

std::array<std::byte, 6> build_initialize_element_status() noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_initialize_element_status};
    return cdb;
}

} // namespace tl::scsi
