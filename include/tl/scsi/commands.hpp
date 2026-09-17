#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace tl::scsi {

/// What a SPACE command steps over (SPACE(6) code field).
enum class space_code : std::uint8_t {
    blocks = 0x00,
    filemarks = 0x01,
    sequential_filemarks = 0x02,
    end_of_data = 0x03,
    setmarks = 0x04,
};

/// LOCATE(16) destination type: a logical block or a logical file.
enum class locate_target : std::uint8_t {
    block = 0x00,
    file = 0x01,
};

// --- drive (SSC) commands ---

/// TEST UNIT READY: probe whether the device is ready.
std::array<std::byte, 6> build_test_unit_ready() noexcept;

/// REWIND: reposition to the beginning of the medium.
std::array<std::byte, 6> build_rewind() noexcept;

/// SPACE(6): step over `count` units of `code`, forward (positive) or backward
/// (negative). The count is a 24-bit two's-complement field.
std::array<std::byte, 6> build_space(space_code code, std::int64_t count) noexcept;

/// LOCATE(10): seek to logical block `block`, optionally within `partition`.
/// Blocks only, with a 32-bit address -- but every SSC drive has it, where
/// LOCATE(16) is refused by older ones (DLT8000 and its generation).
std::array<std::byte, 10> build_locate10(std::uint32_t block, std::uint32_t partition = 0) noexcept;

/// LOCATE(16): seek to `identifier` interpreted per `target` (block or file),
/// optionally within `partition`. The DEST_TYPE bit layout is confirmed against
/// a real drive in the device-layer tests.
std::array<std::byte, 16> build_locate(
    locate_target target, std::uint64_t identifier, std::uint32_t partition = 0) noexcept;

/// WRITE FILEMARKS(6): write `count` filemarks, or setmarks when `setmarks` is
/// set. `count == 0` flushes buffered data without writing a mark.
std::array<std::byte, 6> build_write_filemarks(std::uint32_t count, bool setmarks = false) noexcept;

/// READ(6): read one record (variable length) or `length` bytes/blocks. With
/// `fixed` the transfer length counts fixed-size blocks, otherwise bytes.
std::array<std::byte, 6> build_read(std::uint32_t length, bool fixed) noexcept;

/// WRITE(6): write `length` bytes (variable) or blocks (fixed) as records.
std::array<std::byte, 6> build_write(std::uint32_t length, bool fixed) noexcept;

/// LOAD UNLOAD: thread/ready the medium when `load`, otherwise rewind and eject.
std::array<std::byte, 6> build_load_unload(bool load) noexcept;

/// PREVENT ALLOW MEDIUM REMOVAL: lock the medium in the drive when `prevent`.
std::array<std::byte, 6> build_prevent_allow(bool prevent) noexcept;

// --- changer (SMC) commands ---

/// MOVE MEDIUM: move a cartridge from `source` to `destination` using the
/// `transport` (arm) element.
std::array<std::byte, 12> build_move_medium(
    std::uint16_t transport, std::uint16_t source, std::uint16_t destination) noexcept;

/// INITIALIZE ELEMENT STATUS: make the changer physically re-inventory.
std::array<std::byte, 6> build_initialize_element_status() noexcept;

} // namespace tl::scsi
