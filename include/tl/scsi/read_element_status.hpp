#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "tl/error.hpp"
#include "tl/scsi/inquiry.hpp"
#include "tl/xfer/channel.hpp"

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

    /// A data-transfer descriptor's bytes past the fields above, verbatim.
    ///
    /// This is where the device identifier lives when a changer supplies one in
    /// the form the standard describes, and `device_id` is then what it means.
    /// Kept even so, because not every changer uses that form: one writes its
    /// drive's serial into this area behind a header that decodes as nothing,
    /// leaving the identity plainly readable but not parseable. A caller that
    /// knows what it is looking for can still find it here.
    std::vector<std::byte> descriptor_tail;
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

/// Length of the element status data header that precedes the first page.
inline constexpr std::size_t element_status_header_length = 8;

/// The header every READ ELEMENT STATUS data-in buffer begins with. It describes
/// the whole report the device has, not just the part that fit in the buffer, so
/// a caller can tell a truncated transfer from a complete one.
struct element_status_report {
    std::uint16_t first_address{}; ///< address of the first element reported
    std::uint16_t elements_available{}; ///< elements the device holds in the requested range
    std::uint32_t bytes_available{}; ///< bytes of element pages available, excluding this header
    bool valid{}; ///< false when the buffer is too short to hold a header
};

/// Parse the report header. `element_status_header_length + bytes_available` is
/// the allocation length a complete transfer needs.
element_status_report parse_element_status_report(std::span<const std::byte> raw);

/// Read every element of `type` from `channel`, sized from the device's own
/// report so nothing is silently left out.
///
/// A fixed buffer cannot do this. Descriptors are 12 to ~90 bytes depending on
/// the volume tags and device identifiers requested, so how many fit is a
/// property of the library, not of any constant; and READ ELEMENT STATUS returns
/// its pages in element-type order, with data transfer (the drives) last. A
/// buffer one element short therefore does not lose one slot -- it loses the
/// drives, and a library that reports no drives looks like no library at all.
/// The header states the full report size, so the fix is to read it and, if the
/// first transfer did not cover it, re-issue once with the size it asked for.
result<std::vector<element_status>> read_all_elements(xfer::channel& channel, element_type type,
    bool voltag, bool devid, std::chrono::milliseconds timeout);

} // namespace tl::scsi
