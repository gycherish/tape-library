#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>

#include "tl/xfer/channel.hpp"

namespace tl::scsi {

/// Essentials from the MODE SENSE parameter header and its block descriptor.
struct mode_parameters {
    bool valid{}; ///< true when a parameter header was present
    bool write_protected{}; ///< device-specific byte, WP bit
    std::uint8_t density_code{}; ///< block descriptor density code (identifies the medium)
    std::uint32_t block_length{}; ///< block descriptor block length; 0 == variable-length records
};

/// Build a MODE SENSE(6) CDB for `page_code` (0x3F requests all pages)
/// requesting `allocation_length` bytes, block descriptors included.
std::array<std::byte, 6> build_mode_sense(
    std::uint8_t page_code, std::uint8_t allocation_length) noexcept;

/// Build a MODE SELECT(6) CDB carrying a `parameter_length`-byte parameter list.
std::array<std::byte, 6> build_mode_select(std::uint8_t parameter_length) noexcept;

/// Parse the MODE SENSE(6) parameter header and its block descriptor when
/// present. A buffer too short for the 4-byte header yields valid == false.
mode_parameters parse_mode_parameters(std::span<const std::byte> raw) noexcept;

/// Build a MODE SELECT parameter list (4-byte header + 8-byte block descriptor)
/// that sets the record length to `block_length` (0 selects variable-length).
/// The block descriptor carries density and block length together, so the
/// caller must pass the drive's current `density_code` (from MODE SENSE) to
/// carry it back unchanged; sending 0 would reset the density.
std::array<std::byte, 12> build_block_length_parameters(
    std::uint8_t density_code, std::uint32_t block_length) noexcept;

/// Element Address Assignment mode page code.
inline constexpr std::uint8_t mode_page_element_addresses = 0x1D;

/// Where each kind of element starts and how many there are, from the Element
/// Address Assignment page.
///
/// This is how a changer states its own numbering. An element has an address
/// and nothing else identifying it, so "drive 2" has to mean something: it
/// means the element at `first_data_transfer + 2`, each kind occupying a
/// contiguous run of addresses that this page delimits. Reading it is what
/// makes a drive or slot number the changer's rather than the caller's, and it
/// is the same arithmetic the Linux ch driver and mtx do, so the numbers agree
/// with what other tools and the library's own panel show.
struct element_addresses {
    bool valid{}; ///< false when the page was absent or too short
    std::uint16_t first_transport{};
    std::uint16_t transport_count{};
    std::uint16_t first_storage{};
    std::uint16_t storage_count{};
    std::uint16_t first_import_export{};
    std::uint16_t import_export_count{};
    std::uint16_t first_data_transfer{};
    std::uint16_t data_transfer_count{};
};

/// Parse the Element Address Assignment page out of a MODE SENSE buffer.
/// Returns valid == false when the page is not there, which a changer that does
/// not answer for it leaves the caller to work around.
element_addresses parse_element_addresses(std::span<const std::byte> raw) noexcept;

/// Ask `channel` for the Element Address Assignment page.
///
/// Returns valid == false for a changer that will not answer for the page as
/// well as for one that has no such page, because there is nothing to tell them
/// apart from here and nothing to do differently: either way the caller is left
/// to number the elements itself.
element_addresses read_element_addresses(
    xfer::channel& channel, std::chrono::milliseconds timeout);

/// Data compression mode page code.
inline constexpr std::uint8_t mode_page_compression = 0x0F;

/// Whether hardware data compression is enabled, from a MODE SENSE buffer that
/// includes the data compression page. False when the page is absent.
bool parse_compression_enabled(std::span<const std::byte> raw) noexcept;

/// Build a MODE SELECT parameter list (header + data compression page) that
/// enables or disables hardware data compression.
std::array<std::byte, 20> build_compression_parameters(bool enable) noexcept;

} // namespace tl::scsi
