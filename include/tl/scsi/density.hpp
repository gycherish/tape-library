#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tl::scsi {

/// One density a drive supports, from REPORT DENSITY SUPPORT: its primary
/// density code and whether the drive can write it (the WRTOK bit; cleared
/// means read-only).
struct density_support {
    std::uint8_t code{};
    bool writable{};
};

/// Build a 10-byte CDB for REPORT DENSITY SUPPORT reporting the densities the
/// drive supports (not media-type specific), up to `allocation_length` bytes.
std::array<std::byte, 10> build_report_density_support(std::uint16_t allocation_length) noexcept;

/// Parse a REPORT DENSITY SUPPORT data-in buffer into the supported densities.
/// A buffer too short for the header yields an empty list.
std::vector<density_support> parse_density_support(std::span<const std::byte> raw);

} // namespace tl::scsi
