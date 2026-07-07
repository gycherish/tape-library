#include "tl/scsi/sense.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace tl::scsi {
namespace {

inline constexpr std::uint8_t response_code_mask = 0x7F;
inline constexpr std::uint8_t response_fixed_current = 0x70;
inline constexpr std::uint8_t response_fixed_deferred = 0x71;
inline constexpr std::uint8_t response_descriptor_current = 0x72;
inline constexpr std::uint8_t response_descriptor_deferred = 0x73;

inline constexpr std::uint8_t filemark_mask = 0x80;
inline constexpr std::uint8_t eom_mask = 0x40;
inline constexpr std::uint8_t ili_mask = 0x20;
inline constexpr std::uint8_t sense_key_mask = 0x0F;

/// A filemark encountered at end-of-file reports ASC/ASCQ 0x00/0x05 for
/// end-of-data; that combination also marks EOD on a NO SENSE key.
inline constexpr std::uint8_t asc_no_additional_sense = 0x00;
inline constexpr std::uint8_t ascq_end_of_data = 0x05;

// Fixed-format layout (SPC): flags+key in byte 2, INFORMATION in bytes 3..6,
// ASC in byte 12, ASCQ in byte 13. Require the 8-byte header through the
// additional-sense-length field before trusting the buffer.
inline constexpr std::size_t fixed_min_length = 8;
inline constexpr std::size_t fixed_flags_offset = 2;
inline constexpr std::size_t fixed_information_offset = 3;
inline constexpr std::size_t fixed_asc_offset = 12;
inline constexpr std::size_t fixed_ascq_offset = 13;

// Descriptor-format layout (SPC): key in byte 1, ASC in byte 2, ASCQ in byte 3,
// descriptor list from byte 8.
inline constexpr std::size_t descriptor_min_length = 8;
inline constexpr std::size_t descriptor_key_offset = 1;
inline constexpr std::size_t descriptor_asc_offset = 2;
inline constexpr std::size_t descriptor_ascq_offset = 3;
inline constexpr std::size_t descriptor_list_offset = 8;
inline constexpr std::size_t descriptor_type_size = 2; ///< type + length bytes

inline constexpr std::uint8_t stream_descriptor_type = 0x04;
inline constexpr std::uint8_t stream_descriptor_min_body = 2; ///< flags + reserved
inline constexpr std::size_t stream_flags_offset = 0; ///< within descriptor body

inline constexpr std::uint8_t information_descriptor_type = 0x00;
inline constexpr std::uint8_t information_descriptor_min_body = 0x0A;
inline constexpr std::size_t information_field_size = 8; ///< within descriptor body
inline constexpr std::size_t information_body_offset = 2; ///< info field start in body

inline constexpr std::size_t u32_size = 4;

std::uint8_t octet(std::span<const std::byte> raw, std::size_t offset) noexcept {
    return std::to_integer<std::uint8_t>(raw[offset]);
}

/// Read the low 32 bits of a big-endian field of u32_size bytes at offset.
std::uint32_t read_be32(std::span<const std::byte> raw, std::size_t offset) noexcept {
    std::uint32_t value{};
    for (std::size_t i = 0; i < u32_size; ++i) {
        value = (value << 8) | octet(raw, offset + i);
    }
    return value;
}

bool is_end_of_data(const sense_data& sense) noexcept {
    return sense.key == sense_key::blank_check
        || (sense.asc == asc_no_additional_sense && sense.ascq == ascq_end_of_data);
}

sense_data parse_fixed(std::span<const std::byte> raw, std::uint8_t response) noexcept {
    sense_data sense{};
    if (raw.size() < fixed_min_length) {
        return sense;
    }
    sense.valid = true;
    sense.response_code = response;

    const std::uint8_t flags = octet(raw, fixed_flags_offset);
    sense.filemark = (flags & filemark_mask) != 0;
    sense.eom = (flags & eom_mask) != 0;
    sense.ili = (flags & ili_mask) != 0;
    sense.key = static_cast<sense_key>(flags & sense_key_mask);
    sense.information = read_be32(raw, fixed_information_offset);

    if (raw.size() > fixed_asc_offset) {
        sense.asc = octet(raw, fixed_asc_offset);
    }
    if (raw.size() > fixed_ascq_offset) {
        sense.ascq = octet(raw, fixed_ascq_offset);
    }
    sense.eod = is_end_of_data(sense);
    return sense;
}

void apply_descriptor(sense_data& sense, std::uint8_t type, std::uint8_t body_length,
    std::span<const std::byte> body) noexcept {
    if (type == stream_descriptor_type && body_length >= stream_descriptor_min_body) {
        const std::uint8_t flags = octet(body, stream_flags_offset);
        sense.filemark = (flags & filemark_mask) != 0;
        sense.eom = (flags & eom_mask) != 0;
        sense.ili = (flags & ili_mask) != 0;
    }
    else if (type == information_descriptor_type
        && body_length >= information_descriptor_min_body) {
        // Keep the low 32 bits of the 8-byte big-endian INFORMATION field.
        const std::size_t low_offset =
            information_body_offset + (information_field_size - u32_size);
        sense.information = read_be32(body, low_offset);
    }
}

sense_data parse_descriptor(std::span<const std::byte> raw, std::uint8_t response) noexcept {
    sense_data sense{};
    if (raw.size() < descriptor_min_length) {
        return sense;
    }
    sense.valid = true;
    sense.response_code = response;
    sense.key = static_cast<sense_key>(octet(raw, descriptor_key_offset) & sense_key_mask);
    sense.asc = octet(raw, descriptor_asc_offset);
    sense.ascq = octet(raw, descriptor_ascq_offset);

    std::size_t offset = descriptor_list_offset;
    while (offset + descriptor_type_size <= raw.size()) {
        const std::uint8_t type = octet(raw, offset);
        const std::uint8_t body_length = octet(raw, offset + 1);
        const std::size_t body_start = offset + descriptor_type_size;
        if (body_start + body_length > raw.size()) {
            break; // truncated descriptor
        }
        apply_descriptor(sense, type, body_length, raw.subspan(body_start, body_length));
        offset = body_start + body_length;
    }
    sense.eod = is_end_of_data(sense);
    return sense;
}

} // namespace

sense_data parse_sense(std::span<const std::byte> raw) noexcept {
    if (raw.empty()) {
        return {};
    }
    const std::uint8_t response = octet(raw, 0) & response_code_mask;
    switch (response) {
    case response_fixed_current:
    case response_fixed_deferred:
        return parse_fixed(raw, response);
    case response_descriptor_current:
    case response_descriptor_deferred:
        return parse_descriptor(raw, response);
    default:
        return {};
    }
}

} // namespace tl::scsi
