#include "tl/scsi/inquiry.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "tl/scsi/endian.hpp"

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t opcode_inquiry = 0x12;
inline constexpr std::uint8_t evpd_bit = 0x01;

// INQUIRY CDB (SPC): opcode, EVPD/page, allocation length in bytes 3..4.
inline constexpr std::size_t cdb_page_offset = 2;
inline constexpr std::size_t cdb_alloc_high_offset = 3;
inline constexpr std::size_t cdb_alloc_low_offset = 4;
inline constexpr std::uint8_t byte_shift = 8;
inline constexpr std::uint16_t byte_mask = 0xFF;

// Standard INQUIRY data layout (SPC).
inline constexpr std::size_t inquiry_min_length = 5; // through additional-length byte
inline constexpr std::size_t inquiry_full_length = 36; // through revision
inline constexpr std::uint8_t device_type_mask = 0x1F;
inline constexpr std::uint8_t removable_mask = 0x80;
inline constexpr std::size_t flags_offset = 1;
inline constexpr std::size_t vendor_offset = 8;
inline constexpr std::size_t vendor_length = 8;
inline constexpr std::size_t product_offset = 16;
inline constexpr std::size_t product_length = 16;
inline constexpr std::size_t revision_offset = 32;
inline constexpr std::size_t revision_length = 4;

// VPD page layout (SPC): page code in byte 1, big-endian page length in bytes
// 2..3, page contents from byte 4.
inline constexpr std::size_t vpd_header_length = 4;
inline constexpr std::size_t vpd_page_code_offset = 1;
inline constexpr std::size_t vpd_page_length_offset = 2;
inline constexpr std::size_t vpd_contents_offset = 4;

// VPD 0x83 designation descriptor (SPC): byte 0 holds protocol id (7..4) and
// code set (3..0); byte 1 holds PIV (7), association (5..4) and designator type
// (3..0); byte 3 is the designator length; the designator follows from byte 4.
inline constexpr std::size_t designator_header_length = 4;
inline constexpr std::size_t designator_code_set_offset = 0;
inline constexpr std::size_t designator_type_offset = 1;
inline constexpr std::size_t designator_length_offset = 3;
inline constexpr std::size_t designator_id_offset = 4;
inline constexpr std::uint8_t designator_nibble_mask = 0x0F;
inline constexpr std::uint8_t association_mask = 0x30; // byte 1, bits 5..4
inline constexpr std::uint8_t association_shift = 4;
inline constexpr std::uint8_t association_logical_unit = 0x00;
inline constexpr std::uint8_t association_target_device = 0x02;

std::array<std::byte, 6> build_cdb(
    std::uint8_t evpd, std::uint8_t page, std::uint16_t allocation_length) noexcept {
    std::array<std::byte, 6> cdb{};
    cdb[0] = std::byte{opcode_inquiry};
    cdb[1] = std::byte{evpd};
    cdb[cdb_page_offset] = std::byte{page};
    cdb[cdb_alloc_high_offset] =
        std::byte{static_cast<std::uint8_t>(allocation_length >> byte_shift)};
    cdb[cdb_alloc_low_offset] =
        std::byte{static_cast<std::uint8_t>(allocation_length & byte_mask)};
    return cdb;
}

} // namespace

std::array<std::byte, 6> build_inquiry(std::uint16_t allocation_length) noexcept {
    return build_cdb(0x00, 0x00, allocation_length);
}

std::array<std::byte, 6> build_inquiry_vpd(
    std::uint8_t page, std::uint16_t allocation_length) noexcept {
    return build_cdb(evpd_bit, page, allocation_length);
}

inquiry_data parse_inquiry(std::span<const std::byte> raw) {
    inquiry_data data{};
    if (raw.size() < inquiry_min_length) {
        return data;
    }
    data.valid = true;
    data.peripheral_device_type = read_u8(raw, 0) & device_type_mask;
    data.removable = (read_u8(raw, flags_offset) & removable_mask) != 0;

    if (raw.size() >= inquiry_full_length) {
        data.vendor = read_ascii(raw.subspan(vendor_offset, vendor_length));
        data.product = read_ascii(raw.subspan(product_offset, product_length));
        data.revision = read_ascii(raw.subspan(revision_offset, revision_length));
    }
    return data;
}

std::string parse_unit_serial(std::span<const std::byte> raw) {
    if (raw.size() < vpd_header_length
        || read_u8(raw, vpd_page_code_offset) != vpd_page_unit_serial) {
        return {};
    }
    const std::size_t declared = read_be<std::uint16_t>(raw, vpd_page_length_offset);
    const std::size_t available = raw.size() - vpd_contents_offset;
    const std::size_t length = declared < available ? declared : available;
    return read_ascii(raw.subspan(vpd_contents_offset, length));
}

std::vector<device_designator> parse_device_identification(std::span<const std::byte> raw) {
    std::vector<device_designator> designators;
    if (raw.size() < vpd_header_length
        || read_u8(raw, vpd_page_code_offset) != vpd_page_device_id) {
        return designators;
    }

    const std::size_t declared = read_be<std::uint16_t>(raw, vpd_page_length_offset);
    const std::size_t available = raw.size() - vpd_contents_offset;
    const std::size_t list_end = vpd_contents_offset + (declared < available ? declared : available);

    std::size_t offset = vpd_contents_offset;
    while (offset + designator_header_length <= list_end) {
        const std::uint8_t code_set =
            read_u8(raw, offset + designator_code_set_offset) & designator_nibble_mask;
        const std::uint8_t type_byte = read_u8(raw, offset + designator_type_offset);
        const std::uint8_t association = (type_byte & association_mask) >> association_shift;
        const std::size_t id_length = read_u8(raw, offset + designator_length_offset);
        const std::size_t id_start = offset + designator_id_offset;
        if (id_start + id_length > list_end) {
            break; // truncated descriptor
        }
        // Keep only designators that name the device itself, not one of its ports.
        if (association == association_logical_unit || association == association_target_device) {
            const auto bytes = raw.subspan(id_start, id_length);
            designators.push_back(device_designator{
                .code_set = code_set,
                .designator_type = static_cast<std::uint8_t>(type_byte & designator_nibble_mask),
                .id = {bytes.begin(), bytes.end()}});
        }
        offset = id_start + id_length;
    }
    return designators;
}

} // namespace tl::scsi
