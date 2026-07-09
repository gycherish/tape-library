#pragma once

#include <filesystem>
#include <memory>

#include "tl/error.hpp"

namespace tl {

/// A medium changer: a blocking, single-user handle to one changer (SMC).
/// Elements are addressed by the same user-facing numbers a scan reports
/// (drive N, slot N); raw SCSI element addresses are an internal detail. Only
/// operations live here — reading the layout is the scanner's job. Not
/// thread-safe — a single user must serialise access; running devices
/// concurrently is the application's concern (see the examples).
class changer {
public:
    /// Open the changer at `node` (e.g. /dev/sg3).
    static result<changer> open(const std::filesystem::path& node);

    changer(changer&&) noexcept;
    changer& operator=(changer&&) noexcept;
    changer(const changer&) = delete;
    changer& operator=(const changer&) = delete;
    ~changer();

    /// Load the cartridge in storage slot `slot` into drive `drive`.
    result<void> load(int slot, int drive);

    /// Unload the cartridge in drive `drive` back to storage slot `slot`. The
    /// drive must have ejected the tape first (drive::unload); a tape still
    /// threaded in the drive cannot be picked.
    result<void> unload(int drive, int slot);

    /// Force the changer to physically re-inventory its elements, rebuilding its
    /// cached element status. Needed only after tapes were changed out of band
    /// (e.g. inserted or removed by hand); the changer keeps its cache current
    /// for its own moves. This drives the transport, so a scan never triggers
    /// it. It refreshes the cache but returns no layout — read the new state
    /// with a scanner scan.
    result<void> rescan();

private:
    changer() noexcept;
    struct impl;
    std::unique_ptr<impl> impl_;
};

} // namespace tl
