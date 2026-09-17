#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "tl/error.hpp"
#include "tl/scsi/inquiry.hpp"
#include "tl/scsi/sense.hpp"
#include "tl/xfer/channel.hpp"

namespace tl::scsi {

/// Classify a completed SCSI command outcome into the library error code. Pure
/// and hardware-free: it reads the status byte and, for a CHECK CONDITION, the
/// parsed sense. GOOD/CONDITION MET and informational sense (NO SENSE, RECOVERED
/// ERROR, BLANK CHECK/EOD, COMPLETED) classify as success; the device layer
/// consumes informational conditions (filemark, EOM, EOD) as result fields
/// rather than errors.
error_code classify(std::uint8_t status, const sense_data& sense) noexcept;

/// Result of a command the device accepted: how many bytes moved plus the
/// parsed sense, whose informational bits (filemark, EOM, EOD) the device layer
/// folds into read/write results.
struct command_outcome {
    std::size_t transferred{};
    sense_data sense;
};

/// How much a READ(6) or WRITE(6) of `requested` bytes actually moved. `unit` is
/// what the residual counts: the block size in fixed-block mode, 1 in variable.
///
/// A command that ends in CHECK CONDITION cannot trust the transport's count:
/// Windows SPTI reports nothing moved, where Linux SG_IO reports the residual.
/// SSC puts that residual in INFORMATION whenever the sense says it is VALID, so
/// the count is taken from there. A negative residual is a record longer than
/// the buffer, which therefore filled. Without a valid residual a write that
/// drew a warning (early warning at end of medium) still completed, while a read
/// keeps the transport's count.
std::size_t stream_transferred(const command_outcome& out, xfer::data_direction direction,
    std::size_t requested, std::size_t unit) noexcept;

/// Execute one command on `channel` and fold its outcome into the library error
/// model: transport failures pass through, a device-reported condition is
/// classified (a real error is returned as such, informational sense is not),
/// and a successful command yields its transfer count and parsed sense.
inline result<command_outcome> execute(xfer::channel& channel, const xfer::command& cmd) {
    auto response = channel.execute(cmd);
    if (!response) {
        return std::unexpected(response.error());
    }
    sense_data sense = parse_sense(response->sense);
    const error_code ec = classify(response->status, sense);
    if (ec != error_code::success) {
        return std::unexpected(make_error_code(ec));
    }
    return command_outcome{response->transferred, std::move(sense)};
}

/// Verify the device answers a standard INQUIRY with peripheral device type
/// `expected` (e.g. device_type_tape). A cheap open-time guard so opening the
/// wrong kind of device node fails early rather than silently. Returns
/// error_code::device_type_mismatch when the type does not match.
inline result<void> verify_device_type(xfer::channel& channel, std::uint8_t expected) {
    std::array<std::byte, 96> buf{};
    const auto cdb = build_inquiry(static_cast<std::uint16_t>(buf.size()));
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_in,
        .data = buf,
        .timeout = std::chrono::seconds{30}};
    auto out = execute(channel, cmd);
    if (!out) {
        return std::unexpected(out.error());
    }
    const inquiry_data info = parse_inquiry(std::span{buf}.first(out->transferred));
    if (!info.valid || info.peripheral_device_type != expected) {
        return std::unexpected(make_error_code(error_code::device_type_mismatch));
    }
    return {};
}

} // namespace tl::scsi
