#include "tl/scsi/read_element_status.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/endian.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_read_element_status = 0xB8;
inline constexpr std::uint8_t voltag_bit = 0x10; // CDB byte 1 bit 4
inline constexpr std::uint8_t devid_bit = 0x01; // CDB byte 6 bit 0
inline constexpr std::uint8_t element_type_code_mask = 0x0F;
inline constexpr std::uint8_t byte_shift = 8;
inline constexpr std::uint32_t byte_mask = 0xFF;

// READ ELEMENT STATUS CDB (SMC): element type + VOLTAG in byte 1, starting
// address in 2..3, count in 4..5, flags (DVCID) in byte 6, allocation length in
// 7..9.
inline constexpr std::size_t cdb_address_offset = 2;
inline constexpr std::size_t cdb_count_offset = 4;
inline constexpr std::size_t cdb_flags_offset = 6;
inline constexpr std::size_t cdb_alloc_offset = 7;
inline constexpr std::uint8_t alloc_shift_high = 16;
inline constexpr std::uint8_t alloc_shift_mid = 8;

// Element status data header (SMC): first element address in 0..1, number of
// elements available in 2..3, byte count of the report available in 5..7.
inline constexpr std::size_t header_length = element_status_header_length;
inline constexpr std::size_t header_first_address_offset = 0;
inline constexpr std::size_t header_element_count_offset = 2;
inline constexpr std::size_t header_byte_count_offset = 5;

// Ask for every element the device has; the allocation length, not this count,
// is what actually bounds the transfer.
inline constexpr std::uint16_t all_element_count = 0xFFFF;
// Enough for a few hundred elements, so the common library needs one command.
inline constexpr std::size_t initial_report_buffer = 16384;
// A device asking for more than this is not believed. 64K elements at the
// widest descriptor still fits, so no real library reaches it.
inline constexpr std::size_t max_report_buffer = 8u * 1024 * 1024;

// Element status page header (SMC): type, tag flags, descriptor length in 2..3,
// byte count of descriptor data in 5..7, descriptors from byte 8.
inline constexpr std::size_t page_header_length = 8;
inline constexpr std::size_t page_type_offset = 0;
inline constexpr std::size_t page_flags_offset = 1;
inline constexpr std::uint8_t pvoltag_mask = 0x80;
inline constexpr std::uint8_t avoltag_mask = 0x40;
inline constexpr std::size_t page_desc_len_offset = 2;
inline constexpr std::size_t page_desc_count_offset = 5;

// Element descriptor (SMC): address in 0..1, flags in byte 2 (FULL is bit 0),
// then a 12-byte common area; the primary volume tag (36 bytes, first 32 the
// barcode) follows when the page carries PVOLTAG, then the alternate tag when
// AVOLTAG, then any type-specific data.
inline constexpr std::size_t desc_common_length = 12;
inline constexpr std::size_t desc_address_offset = 0;
inline constexpr std::size_t desc_flags_offset = 2;
inline constexpr std::uint8_t full_mask = 0x01;
inline constexpr std::size_t barcode_offset = 12; // within the descriptor
inline constexpr std::size_t barcode_length = 32; // first 32 bytes of the 36-byte tag
inline constexpr std::size_t volume_tag_length = 36;

// Device identifier (DVCID) on a data-transfer descriptor, after the volume
// tags: code set, identifier type, reserved, identifier length, identifier.
inline constexpr std::size_t dvcid_header_length = 4;
inline constexpr std::size_t dvcid_code_set_offset = 0;
inline constexpr std::size_t dvcid_id_type_offset = 1;
inline constexpr std::size_t dvcid_id_length_offset = 3;
inline constexpr std::size_t dvcid_id_offset = 4;
inline constexpr std::uint8_t designator_nibble_mask = 0x0F; // code set / type low nibble

} // namespace

std::array<std::byte, 12> build_read_element_status(element_type type,
    std::uint16_t starting_address, std::uint16_t element_count, bool voltag, bool devid,
    std::uint32_t allocation_length) noexcept {
    std::array<std::byte, 12> cdb{};
    cdb[0] = std::byte{opcode_read_element_status};
    cdb[1] = std::byte{static_cast<std::uint8_t>(
        (voltag ? voltag_bit : 0) | (static_cast<std::uint8_t>(type) & element_type_code_mask))};
    cdb[cdb_address_offset] = std::byte{static_cast<std::uint8_t>(starting_address >> byte_shift)};
    cdb[cdb_address_offset + 1] = std::byte{static_cast<std::uint8_t>(starting_address & byte_mask)};
    cdb[cdb_count_offset] = std::byte{static_cast<std::uint8_t>(element_count >> byte_shift)};
    cdb[cdb_count_offset + 1] = std::byte{static_cast<std::uint8_t>(element_count & byte_mask)};
    cdb[cdb_flags_offset] = std::byte{static_cast<std::uint8_t>(devid ? devid_bit : 0)};
    cdb[cdb_alloc_offset] =
        std::byte{static_cast<std::uint8_t>((allocation_length >> alloc_shift_high) & byte_mask)};
    cdb[cdb_alloc_offset + 1] =
        std::byte{static_cast<std::uint8_t>((allocation_length >> alloc_shift_mid) & byte_mask)};
    cdb[cdb_alloc_offset + 2] =
        std::byte{static_cast<std::uint8_t>(allocation_length & byte_mask)};
    return cdb;
}

element_status_report parse_element_status_report(std::span<const std::byte> raw) {
    if (raw.size() < header_length) {
        return {};
    }
    return element_status_report{
        .first_address = read_be<std::uint16_t>(raw, header_first_address_offset),
        .elements_available = read_be<std::uint16_t>(raw, header_element_count_offset),
        .bytes_available = read_be24(raw, header_byte_count_offset),
        .valid = true};
}

result<std::vector<element_status>> read_all_elements(xfer::channel& channel, element_type type,
    bool voltag, bool devid, std::chrono::milliseconds timeout) {
    std::vector<std::byte> buffer(initial_report_buffer);
    std::size_t transferred = 0;
    // Two passes at most: the first covers any ordinary library outright and, when it does not,
    // its header says how much room the report really needs; the second takes the whole thing.
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto cdb = build_read_element_status(type, 0, all_element_count, voltag, devid,
            static_cast<std::uint32_t>(buffer.size()));
        const xfer::command cmd{.cdb = cdb,
            .direction = xfer::data_direction::data_in,
            .data = buffer,
            .timeout = timeout};
        auto out = execute(channel, cmd);
        if (!out) {
            return std::unexpected(out.error());
        }
        transferred = out->transferred;
        const auto report = parse_element_status_report(std::span{buffer}.first(transferred));
        const std::size_t needed = header_length + report.bytes_available;
        if (!report.valid || needed <= buffer.size()) {
            break;
        }
        buffer.assign(std::min(needed, max_report_buffer), std::byte{});
    }
    return parse_element_status(std::span{buffer}.first(transferred));
}

std::vector<element_status> parse_element_status(std::span<const std::byte> raw) {
    std::vector<element_status> elements;
    if (raw.size() < header_length) {
        return elements;
    }

    std::size_t offset = header_length;
    while (offset + page_header_length <= raw.size()) {
        const auto type = static_cast<element_type>(read_u8(raw, offset + page_type_offset));
        const std::uint8_t flags = read_u8(raw, offset + page_flags_offset);
        const bool pvoltag = (flags & pvoltag_mask) != 0;
        const bool avoltag = (flags & avoltag_mask) != 0;
        const std::size_t descriptor_length = read_be<std::uint16_t>(raw, offset + page_desc_len_offset);
        const std::size_t descriptor_data = read_be24(raw, offset + page_desc_count_offset);
        offset += page_header_length;
        if (descriptor_length == 0) {
            break; // malformed page; avoid a zero-stride loop
        }

        std::size_t consumed = 0;
        while (consumed + descriptor_length <= descriptor_data
            && offset + descriptor_length <= raw.size()) {
            element_status element;
            element.type = type;
            element.address = read_be<std::uint16_t>(raw, offset + desc_address_offset);
            element.full = (read_u8(raw, offset + desc_flags_offset) & full_mask) != 0;

            std::size_t tail = desc_common_length;
            if (pvoltag && descriptor_length >= barcode_offset + barcode_length) {
                element.barcode =
                    read_ascii(raw.subspan(offset + barcode_offset, barcode_length));
            }
            if (pvoltag) {
                tail += volume_tag_length;
            }
            if (avoltag) {
                tail += volume_tag_length;
            }

            if (type == element_type::data_transfer && descriptor_length > tail
                && offset + descriptor_length <= raw.size()) {
                // Everything past the fields understood above, kept as it came.
                // The device identifier is in here when the changer writes one
                // the standard way, and so is whatever it writes instead.
                const auto rest = raw.subspan(offset + tail, descriptor_length - tail);
                element.descriptor_tail.assign(rest.begin(), rest.end());
            }

            if (type == element_type::data_transfer
                && descriptor_length >= tail + dvcid_header_length) {
                const std::size_t dvcid = offset + tail;
                const std::size_t id_length = read_u8(raw, dvcid + dvcid_id_length_offset);
                if (id_length > 0 && tail + dvcid_header_length + id_length <= descriptor_length) {
                    // Keep the designator verbatim (code set, type, raw bytes); the DVCID
                    // may be an ASCII serial or a binary NAA/EUI-64, so it must not be
                    // coerced to text here.
                    const auto bytes = raw.subspan(dvcid + dvcid_id_offset, id_length);
                    element.device_id = device_designator{
                        .code_set = static_cast<std::uint8_t>(
                            read_u8(raw, dvcid + dvcid_code_set_offset) & designator_nibble_mask),
                        .designator_type = static_cast<std::uint8_t>(
                            read_u8(raw, dvcid + dvcid_id_type_offset) & designator_nibble_mask),
                        .id = {bytes.begin(), bytes.end()}};
                }
            }

            elements.push_back(std::move(element));
            offset += descriptor_length;
            consumed += descriptor_length;
        }
        if (consumed < descriptor_data) {
            break; // the report advertised more than the buffer holds
        }
    }
    return elements;
}

} // namespace tl::scsi
