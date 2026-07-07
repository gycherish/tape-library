#pragma once

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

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

} // namespace tl::scsi
