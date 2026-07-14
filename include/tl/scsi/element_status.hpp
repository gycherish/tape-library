#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "tl/scsi/designator.hpp"

namespace tl::scsi {

/// SMC element type codes, as used in the READ ELEMENT STATUS CDB and reported
/// in each element status page.
enum class element_type : std::uint8_t {
    all = 0x00, ///< request every type
    transport = 0x01, ///< medium transport (arm)
    storage = 0x02, ///< storage slot
    import_export = 0x03, ///< import/export (mailslot)
    data_transfer = 0x04, ///< data transfer (drive)
};

/// One element reported by READ ELEMENT STATUS.
struct element_status {
    element_type type{}; ///< element kind
    std::uint16_t address{}; ///< element address
    bool full{}; ///< FULL bit: a medium is present
    std::string barcode; ///< primary volume tag, trimmed; empty when none or not requested
    std::optional<device_designator> device_id; ///< DVCID for a data-transfer element (its drive's identifier); nullopt otherwise
};

/// Build a 12-byte CDB for READ ELEMENT STATUS over `element_count` elements
/// from `starting_address`, restricted to `type` (element_type::all for every
/// type). `voltag` requests volume tags (barcodes); `devid` requests device
/// identifiers (DVCID) on data-transfer elements; `allocation_length` bounds the
/// data-in transfer.
std::array<std::byte, 12> build_read_element_status(element_type type,
    std::uint16_t starting_address, std::uint16_t element_count, bool voltag, bool devid,
    std::uint32_t allocation_length) noexcept;

/// Parse a READ ELEMENT STATUS data-in buffer into a flat list of elements
/// across all reported pages. A buffer too short for the header yields an empty
/// list; a truncated page stops parsing cleanly at the truncation.
std::vector<element_status> parse_element_status(std::span<const std::byte> raw);

} // namespace tl::scsi
