#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ranges>
#include <span>
#include <string>

namespace tl::scsi {

/// Read the unsigned byte at `offset` from a raw byte view. Shared by the
/// protocol-layer parsers, which decode fixed byte offsets out of borrowed
/// buffers.
inline std::uint8_t read_u8(std::span<const std::byte> raw, std::size_t offset) noexcept {
    return std::to_integer<std::uint8_t>(raw[offset]);
}

/// Read a big-endian unsigned integer of type T at `offset`; the caller
/// guarantees sizeof(T) bytes are available from there. SCSI wire fields are
/// big-endian, so the bytes are loaded verbatim and byte-swapped on
/// little-endian hosts.
template <std::unsigned_integral T>
T read_be(std::span<const std::byte> raw, std::size_t offset) noexcept {
    T value{};
    std::memcpy(&value, raw.data() + offset, sizeof(T));
    if constexpr (std::endian::native == std::endian::little) {
        value = std::byteswap(value);
    }
    return value;
}

/// Read a big-endian 24-bit field at `offset` into a 32-bit value; the caller
/// guarantees three bytes are available. SCSI byte-count fields are often
/// 24-bit, which has no native integer type, so this is a dedicated reader.
inline std::uint32_t read_be24(std::span<const std::byte> raw, std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(read_u8(raw, offset)) << 16)
        | (static_cast<std::uint32_t>(read_u8(raw, offset + 1)) << 8)
        | read_u8(raw, offset + 2);
}

/// Read a big-endian unsigned integer spanning the whole of `field` (the
/// runtime length, up to 8 bytes). Unlike read_be, the width is not fixed at
/// compile time; used for variable-width fields such as MAM attribute values.
inline std::uint64_t read_be_uint(std::span<const std::byte> field) noexcept {
    std::uint64_t value = 0;
    for (const std::byte b : field) {
        value = (value << 8) | std::to_integer<std::uint8_t>(b);
    }
    return value;
}

/// Decode a fixed-width ASCII field from a raw byte view, dropping trailing
/// space and NUL padding. SCSI identification strings and volume tags are
/// space-padded on the wire.
inline std::string read_ascii(std::span<const std::byte> field) {
    constexpr auto is_padding = [](char c) { return c == ' ' || c == '\0'; };
    return field
        | std::views::transform(
            [](std::byte b) { return static_cast<char>(std::to_integer<unsigned char>(b)); })
        | std::views::reverse | std::views::drop_while(is_padding) | std::views::reverse
        | std::ranges::to<std::string>();
}

} // namespace tl::scsi
