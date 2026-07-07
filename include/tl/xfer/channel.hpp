#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#include "tl/error.hpp"

namespace tl::xfer {

/// Direction of the optional data segment in one command exchange. A command
/// with no data payload (e.g. TEST UNIT READY, REWIND) uses `none`.
enum class data_direction : std::uint8_t {
    none, ///< no data phase
    data_in, ///< device -> host (READ, INQUIRY, READ ELEMENT STATUS)
    data_out, ///< host -> device (WRITE, MODE SELECT)
};

/// One SCSI command exchange to submit on a channel. Every buffer is a view
/// borrowed from the caller for the duration of the call; the channel neither
/// copies nor retains them. `data` is the data-in target when direction is
/// data_in and the data-out source when data_out, and is empty for none.
struct command {
    std::span<const std::byte> cdb; ///< command descriptor block, 6..32 bytes
    data_direction direction{data_direction::none};
    std::span<std::byte> data{}; ///< data-in target / data-out source
    std::chrono::milliseconds timeout{}; ///< kernel-enforced; 0 == driver default
};

/// Result of a command that was successfully delivered to the device. A CHECK
/// CONDITION is a normal outcome here: `status` carries the status byte and
/// `sense` the raw sense buffer, left for the device layer to interpret. No
/// sense decoding or error judgement happens at this layer.
struct response {
    std::uint8_t status{}; ///< SCSI status byte (0x00 GOOD, 0x02 CHECK CONDITION, ...)
    std::size_t transferred{}; ///< bytes actually moved (requested minus residual)
    std::vector<std::byte> sense; ///< raw sense bytes as returned; empty when none
};

/// A blocking passthrough command channel to one opened SCSI device node.
/// Synchronous and coroutine-free by design (see ADR-0002): asynchrony is
/// provided only by the scheduling layer, which wraps blocking calls on
/// per-device worker threads. The platform implementation (Linux SG_IO /
/// Windows SPTI) is selected at compile time inside the implementation file;
/// the platform handle is held via pimpl, so this header carries no platform
/// branch. The channel is not thread-safe: a single user must serialise calls,
/// matching the SCSI requirement that commands to one device do not overlap.
class channel {
public:
    /// Open the device node at `path` (Linux: /dev/sg*). Returns a ready channel
    /// or an error if the node cannot be opened.
    static result<channel> open(const std::filesystem::path& path) noexcept;

    channel(channel&&) noexcept;
    channel& operator=(channel&&) noexcept;
    channel(const channel&) = delete; ///< owns an OS handle; not copyable
    channel& operator=(const channel&) = delete;
    ~channel();

    /// Execute one command exchange, blocking until the device completes it or
    /// the timeout fires. Returns a response when the command was delivered
    /// (CHECK CONDITION included); returns an error only when the exchange
    /// itself could not complete (I/O failure, timeout).
    result<response> execute(const command& cmd) noexcept;

private:
    channel() noexcept;

    struct impl;
    std::unique_ptr<impl> impl_; ///< platform-private handle (pimpl)
};

} // namespace tl::xfer
