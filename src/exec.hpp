#pragma once

#include <cstddef>
#include <utility>

#include "tl/error.hpp"
#include "tl/scsi/classify.hpp"
#include "tl/scsi/sense.hpp"
#include "tl/xfer/channel.hpp"

namespace tl::device {

/// Result of a command that the device accepted: how many bytes moved plus the
/// parsed sense, whose informational bits (filemark, EOM, EOD) the device layer
/// folds into read/write results.
struct command_outcome {
    std::size_t transferred{};
    scsi::sense_data sense;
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
    scsi::sense_data sense = scsi::parse_sense(response->sense);
    const error_code ec = scsi::classify(response->status, sense);
    if (ec != error_code::success) {
        return std::unexpected(make_error_code(ec));
    }
    return command_outcome{response->transferred, std::move(sense)};
}

} // namespace tl::device
