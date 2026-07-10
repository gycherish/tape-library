#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

#include "tl/error.hpp"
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

} // namespace tl::scsi
