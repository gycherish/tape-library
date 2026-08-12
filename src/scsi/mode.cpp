#include "tl/scsi/mode.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/endian.hpp"
#include "tl/xfer/channel.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_mode_sense = 0x1A;
inline constexpr std::uint8_t opcode_mode_select = 0x15;
inline constexpr std::uint8_t page_format_bit = 0x10; // MODE SELECT byte 1 PF
inline constexpr std::uint8_t page_code_offset = 2; // MODE SENSE byte 2
inline constexpr std::uint8_t alloc_offset = 4; // MODE SENSE byte 4
inline constexpr std::uint8_t param_length_offset = 4; // MODE SELECT byte 4

// MODE SENSE(6) parameter header: mode data length, medium type,
// device-specific parameter (WP is bit 7), block descriptor length.
inline constexpr std::size_t header_length = 4;
inline constexpr std::size_t device_specific_offset = 2;
inline constexpr std::uint8_t write_protect_mask = 0x80;
inline constexpr std::size_t block_descriptor_length_offset = 3;

// Block descriptor: density code, number of blocks (3), reserved, block length (3).
inline constexpr std::size_t block_descriptor_length = 8;
inline constexpr std::size_t density_code_offset = 0; // within the descriptor
inline constexpr std::size_t block_length_offset = 5; // within the descriptor

// Mode page header: page code in the low 6 bits of byte 0, length in byte 1.
inline constexpr std::uint8_t page_code_mask = 0x3F;
inline constexpr std::size_t page_length_offset = 1;
inline constexpr std::size_t page_header_length = 2;

// Element Address Assignment page (0x1D): four (first address, count) pairs, in
// the order medium transport, storage, import/export, data transfer, each a
// big-endian 16-bit field, from byte 2 of the page.
inline constexpr std::size_t element_addresses_body = 16; // the eight fields, past the header
inline constexpr std::size_t first_transport_offset = 2; // within the page
inline constexpr std::size_t transport_count_offset = 4;
inline constexpr std::size_t first_storage_offset = 6;
inline constexpr std::size_t storage_count_offset = 8;
inline constexpr std::size_t first_import_export_offset = 10;
inline constexpr std::size_t import_export_count_offset = 12;
inline constexpr std::size_t first_data_transfer_offset = 14;
inline constexpr std::size_t data_transfer_count_offset = 16;
// Header, a block descriptor should one appear, and the page itself, rounded up.
inline constexpr std::uint8_t element_addresses_alloc = 64;

// Data compression page (0x0F): DCE (enable) in byte 2 bit 7, DDE (decompress)
// in byte 3 bit 7; total page length 16 bytes.
inline constexpr std::size_t compression_page_length = 14; // excludes the 2-byte header
inline constexpr std::size_t compression_flags_offset = 2; // within the page
inline constexpr std::size_t decompress_flags_offset = 3;
inline constexpr std::uint8_t compression_enable_bit = 0x80; // DCE
inline constexpr std::uint8_t decompress_enable_bit = 0x80; // DDE

} // namespace

std::array<std::byte, 6> build_mode_sense(
    std::uint8_t page_code, std::uint8_t allocation_length) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_mode_sense};
    cdb[page_code_offset] = std::byte{page_code}; // PC current (0), page code
    cdb[alloc_offset] = std::byte{allocation_length};
    return cdb;
}

std::array<std::byte, 6> build_mode_select(std::uint8_t parameter_length) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_mode_select};
    cdb[1] = std::byte{page_format_bit};
    cdb[param_length_offset] = std::byte{parameter_length};
    return cdb;
}

mode_parameters parse_mode_parameters(std::span<const std::byte> raw) noexcept {
    mode_parameters params{};
    if (raw.size() < header_length) {
        return params;
    }
    params.valid = true;
    params.write_protected = (read_u8(raw, device_specific_offset) & write_protect_mask) != 0;

    const std::size_t bdl = read_u8(raw, block_descriptor_length_offset);
    if (bdl >= block_descriptor_length && raw.size() >= header_length + block_descriptor_length) {
        params.density_code = read_u8(raw, header_length + density_code_offset);
        params.block_length = read_be24(raw, header_length + block_length_offset);
    }
    return params;
}

std::array<std::byte, 12> build_block_length_parameters(
    std::uint8_t density_code, std::uint32_t block_length) noexcept {
    std::array<std::byte, 12> params{};
    // Parameter header: reserved mode data length / medium type / device-specific,
    // then an 8-byte block descriptor.
    params[block_descriptor_length_offset] = std::byte{block_descriptor_length};
    // Block descriptor: carry back the current density (the descriptor sets density
    // and block length together), then set the block length.
    params[header_length + density_code_offset] = std::byte{density_code};
    const std::size_t bl = header_length + block_length_offset;
    params[bl] = std::byte{static_cast<std::uint8_t>((block_length >> 16) & 0xFF)};
    params[bl + 1] = std::byte{static_cast<std::uint8_t>((block_length >> 8) & 0xFF)};
    params[bl + 2] = std::byte{static_cast<std::uint8_t>(block_length & 0xFF)};
    return params;
}

element_addresses parse_element_addresses(std::span<const std::byte> raw) noexcept {
    if (raw.size() < header_length) {
        return {};
    }
    std::size_t offset = header_length + read_u8(raw, block_descriptor_length_offset);
    while (offset + page_header_length <= raw.size()) {
        const std::uint8_t code = read_u8(raw, offset) & page_code_mask;
        const std::size_t length = read_u8(raw, offset + page_length_offset);
        if (code == mode_page_element_addresses) {
            // A page too short for all eight fields is not usable in part: a
            // count without its first address says nothing about numbering.
            if (length < element_addresses_body
                || offset + page_header_length + element_addresses_body > raw.size()) {
                return {};
            }
            return element_addresses{
                .valid = true,
                .first_transport = read_be<std::uint16_t>(raw, offset + first_transport_offset),
                .transport_count = read_be<std::uint16_t>(raw, offset + transport_count_offset),
                .first_storage = read_be<std::uint16_t>(raw, offset + first_storage_offset),
                .storage_count = read_be<std::uint16_t>(raw, offset + storage_count_offset),
                .first_import_export =
                    read_be<std::uint16_t>(raw, offset + first_import_export_offset),
                .import_export_count =
                    read_be<std::uint16_t>(raw, offset + import_export_count_offset),
                .first_data_transfer =
                    read_be<std::uint16_t>(raw, offset + first_data_transfer_offset),
                .data_transfer_count =
                    read_be<std::uint16_t>(raw, offset + data_transfer_count_offset)};
        }
        offset += page_header_length + length;
    }
    return {};
}

element_addresses read_element_addresses(
    xfer::channel& channel, std::chrono::milliseconds timeout) {
    std::vector<std::byte> buf(element_addresses_alloc);
    const auto cdb = build_mode_sense(mode_page_element_addresses, element_addresses_alloc);
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_in,
        .data = buf,
        .timeout = timeout};
    auto out = execute(channel, cmd);
    if (!out) {
        return {};
    }
    return parse_element_addresses(std::span{buf}.first(out->transferred));
}

bool parse_compression_enabled(std::span<const std::byte> raw) noexcept {
    if (raw.size() < header_length) {
        return false;
    }
    std::size_t offset = header_length + read_u8(raw, block_descriptor_length_offset);
    while (offset + page_header_length <= raw.size()) {
        const std::uint8_t code = read_u8(raw, offset) & page_code_mask;
        const std::size_t length = read_u8(raw, offset + page_length_offset);
        if (code == mode_page_compression && offset + compression_flags_offset < raw.size()) {
            return (read_u8(raw, offset + compression_flags_offset) & compression_enable_bit) != 0;
        }
        offset += page_header_length + length;
    }
    return false;
}

std::array<std::byte, 20> build_compression_parameters(bool enable) noexcept {
    std::array<std::byte, 20> params{};
    // Header with no block descriptor, then the data compression page.
    const std::size_t page = header_length;
    params[page] = std::byte{mode_page_compression};
    params[page + page_length_offset] = std::byte{compression_page_length};
    if (enable) {
        params[page + compression_flags_offset] = std::byte{compression_enable_bit};
        params[page + decompress_flags_offset] = std::byte{decompress_enable_bit};
    }
    return params;
}

} // namespace tl::scsi
