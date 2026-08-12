#include "tl/xfer/channel.hpp"

#if defined(_WIN32)

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include <windows.h>

#include <ntddscsi.h>
#include <winioctl.h>

namespace tl::xfer {
namespace {

// SCSI sense data caps at 252 bytes (SPC additional-length field). The buffer
// travels with the request rather than on the stack: SPTD takes the sense area
// as an offset into the same allocation as the header.
inline constexpr std::size_t sense_buffer_size = 252;

// Fallback when the caller leaves command::timeout at zero. Matches the Linux
// channel: tape commands can block for minutes (rewind, locate, long write).
inline constexpr std::chrono::milliseconds default_timeout{300'000};

// SPTD carries a fixed 16-byte CDB. Longer command descriptor blocks need
// SCSI_PASS_THROUGH_DIRECT_EX; no command this library builds reaches that far,
// so one is rejected rather than silently truncated.
inline constexpr std::size_t max_cdb_size = 16;

// The kernel takes the deadline in whole seconds and treats 0 as "no timeout",
// so anything under a second rounds up rather than down.
ULONG to_timeout_seconds(std::chrono::milliseconds timeout) noexcept {
    const auto seconds = (timeout.count() + 999) / 1000;
    return static_cast<ULONG>(seconds);
}

/// Where a device sits on a SCSI bus, and the adapter to reach it through.
///
/// A device that has a function driver has its own node, and a handle to that
/// node is all it takes to command it; the port driver fills the address in.
/// A device that has none -- a medium changer that matched no vendor driver is
/// the usual case, and Windows leaves it as an "Unknown Medium Changer" with no
/// service attached -- has no node at all. The only way in is the adapter it
/// hangs off, with the address supplied per request.
///
/// The scanner spells such a device `\\.\Scsi2:0:0:1`: the adapter, then path,
/// target and lun. Everything the caller keeps about a device is that one
/// string, which is what the library records and what a caller stores, so
/// carrying the address alongside it would mean carrying it everywhere the
/// string already goes.
struct routed_target {
    std::wstring adapter;
    UCHAR path{};
    UCHAR target{};
    UCHAR lun{};
};

/// Split `\\.\Scsi2:0:0:1` into the adapter and the address, or return nothing
/// if the path does not end in three numeric fields -- in which case it names a
/// device node directly and is opened as it stands.
std::optional<routed_target> parse_routed(const std::wstring& text) {
    routed_target routed;
    UCHAR* const fields[] = {&routed.lun, &routed.target, &routed.path};
    std::size_t end = text.size();
    for (UCHAR* field : fields) {
        const std::size_t colon = text.rfind(L':', end - 1);
        if (colon == std::wstring::npos || colon + 1 >= end) {
            return std::nullopt;
        }
        unsigned value = 0;
        for (std::size_t i = colon + 1; i < end; ++i) {
            if (text[i] < L'0' || text[i] > L'9' || value > 255) {
                return std::nullopt;
            }
            value = value * 10 + static_cast<unsigned>(text[i] - L'0');
        }
        if (value > 255) {
            return std::nullopt;
        }
        *field = static_cast<UCHAR>(value);
        end = colon;
    }
    // What is left is the adapter, whose own name ends in the colon that the
    // last field was split on: `\\.\Scsi2` becomes `\\.\Scsi2:`.
    routed.adapter = text.substr(0, end) + L':';
    if (routed.adapter.size() <= 1) {
        return std::nullopt;
    }
    return routed;
}

UCHAR to_sptd_direction(data_direction dir) noexcept {
    switch (dir) {
    case data_direction::data_in: return SCSI_IOCTL_DATA_IN;
    case data_direction::data_out: return SCSI_IOCTL_DATA_OUT;
    case data_direction::none: break;
    }
    return SCSI_IOCTL_DATA_UNSPECIFIED;
}

// Win32 status codes are their own numbering, and libstdc++'s system_category
// on this target reads a value as errno -- ERROR_ACCESS_DENIED (5) would come
// back as EIO. The few conditions callers actually test for are therefore
// mapped onto std::errc by hand; scanner.cpp, for one, tells an absent device
// node from a real failure this way.
std::error_code from_win32(DWORD status) noexcept {
    switch (status) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_UNIT:
    case ERROR_DEV_NOT_EXIST:
        return std::make_error_code(std::errc::no_such_file_or_directory);
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
        return std::make_error_code(std::errc::permission_denied);
    case ERROR_SEM_TIMEOUT:
    case WAIT_TIMEOUT:
        return std::make_error_code(std::errc::timed_out);
    case ERROR_INVALID_PARAMETER:
        return std::make_error_code(std::errc::invalid_argument);
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
        return std::make_error_code(std::errc::not_enough_memory);
    default:
        return std::make_error_code(std::errc::io_error);
    }
}

std::error_code last_error() noexcept {
    return from_win32(::GetLastError());
}

// How many sense bytes the device wrote. Windows reports no count for the sense
// area -- unlike SG_IO's sb_len_wr -- so the length comes from the sense data
// itself: both the fixed (0x70/0x71) and descriptor (0x72/0x73) formats put the
// additional length in byte 7, after a 8-byte header. A zero response code
// means the device wrote nothing.
std::size_t sense_length(const UCHAR* sense, std::size_t capacity) noexcept {
    if (capacity < 8 || sense[0] == 0) {
        return 0;
    }
    const std::size_t declared = 8U + static_cast<std::size_t>(sense[7]);
    return std::min(declared, capacity);
}

// The request header and its sense area in one allocation, as SPTD expects:
// SenseInfoOffset is a byte offset from the start of the header.
struct request {
    SCSI_PASS_THROUGH_DIRECT sptd;
    UCHAR sense[sense_buffer_size];
};

} // namespace

struct channel::impl {
    HANDLE handle{INVALID_HANDLE_VALUE};

    // Where to send a request when `handle` is an adapter rather than the device
    // itself. Left at zero for a device handle, which is what the port driver
    // expects: it overwrites these with the address it already knows.
    UCHAR path{};
    UCHAR target{};
    UCHAR lun{};

    // The storage adapter's DMA alignment requirement, as a mask of address bits
    // that must be zero (0 == no constraint). A miniport rejects a transfer whose
    // buffer violates it, and the buffer belongs to the caller, so a misaligned
    // one is copied through `bounce` instead.
    ULONG alignment_mask{0};
    std::vector<std::byte> bounce;

    impl() = default;
    impl(const impl&) = delete;
    impl& operator=(const impl&) = delete;

    ~impl() {
        if (handle != INVALID_HANDLE_VALUE) {
            ::CloseHandle(handle);
        }
    }

    bool aligned(const void* address) const noexcept {
        return (reinterpret_cast<std::uintptr_t>(address) & alignment_mask) == 0;
    }

    // `size` bytes out of `bounce`, positioned to satisfy the adapter's
    // alignment. Reused across calls: one exchange at a time (the channel is not
    // thread-safe), so the previous call's buffer is free by now.
    std::span<std::byte> aligned_bounce(std::size_t size) {
        bounce.resize(size + alignment_mask);
        void* start = bounce.data();
        std::size_t room = bounce.size();
        void* fitted = std::align(static_cast<std::size_t>(alignment_mask) + 1, size, start, room);
        return {static_cast<std::byte*>(fitted != nullptr ? fitted : bounce.data()), size};
    }
};

channel::channel() noexcept : impl_(std::make_unique<impl>()) {}
channel::channel(channel&&) noexcept = default;
channel& channel::operator=(channel&&) noexcept = default;
channel::~channel() = default;

result<channel> channel::open(const std::filesystem::path& path) noexcept try {
    // A device node opens as it stands; an adapter-routed device names the
    // adapter to open and the address to put on every request.
    const std::optional<routed_target> routed = parse_routed(path.native());
    const wchar_t* target = routed ? routed->adapter.c_str() : path.c_str();

    // Shared read/write: a tape or changer is commonly open elsewhere (the
    // class driver's own handle, another tool), and an exclusive request would
    // fail against a device that is perfectly usable for passthrough.
    const HANDLE handle = ::CreateFileW(target, GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return std::unexpected(last_error());
    }

    channel ch;
    ch.impl_->handle = handle;
    if (routed) {
        ch.impl_->path = routed->path;
        ch.impl_->target = routed->target;
        ch.impl_->lun = routed->lun;
    }

    // Best effort: a device whose adapter will not answer this query is assumed
    // to have no alignment constraint, which is what the mask means anyway.
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageAdapterProperty;
    query.QueryType = PropertyStandardQuery;
    STORAGE_ADAPTER_DESCRIPTOR adapter{};
    DWORD returned = 0;
    if (::DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &adapter,
            sizeof(adapter), &returned, nullptr)
        != 0) {
        ch.impl_->alignment_mask = adapter.AlignmentMask;
    }
    return ch;
} catch (const std::bad_alloc&) {
    // open() is noexcept, and parsing the path allocates.
    return std::unexpected(std::make_error_code(std::errc::not_enough_memory));
}

result<response> channel::execute(const command& cmd) noexcept try {
    if (cmd.cdb.empty() || cmd.cdb.size() > max_cdb_size) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    const std::size_t requested = cmd.data.size();
    std::span<std::byte> buffer = cmd.data;
    const bool bounced = requested > 0 && !impl_->aligned(buffer.data());
    if (bounced) {
        buffer = impl_->aligned_bounce(requested);
        if (cmd.direction == data_direction::data_out) {
            std::copy_n(cmd.data.data(), requested, buffer.data());
        }
    }

    request req{};
    req.sptd.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
    // Zero unless the channel was opened on an adapter, where these route the
    // request; on a device handle the port driver replaces them regardless.
    req.sptd.PathId = impl_->path;
    req.sptd.TargetId = impl_->target;
    req.sptd.Lun = impl_->lun;
    req.sptd.CdbLength = static_cast<UCHAR>(cmd.cdb.size());
    req.sptd.DataIn = to_sptd_direction(cmd.direction);
    req.sptd.DataTransferLength = static_cast<ULONG>(requested);
    req.sptd.DataBuffer = requested > 0 ? buffer.data() : nullptr;
    req.sptd.SenseInfoLength = static_cast<UCHAR>(sense_buffer_size);
    req.sptd.SenseInfoOffset = offsetof(request, sense);
    std::copy_n(reinterpret_cast<const UCHAR*>(cmd.cdb.data()), cmd.cdb.size(), req.sptd.Cdb);

    const std::chrono::milliseconds timeout =
        cmd.timeout.count() > 0 ? cmd.timeout : default_timeout;
    req.sptd.TimeOutValue = to_timeout_seconds(timeout);

    // METHOD_BUFFERED, so the header travels as both input and output; the data
    // itself moves through DataBuffer and is not part of either.
    DWORD returned = 0;
    if (::DeviceIoControl(impl_->handle, IOCTL_SCSI_PASS_THROUGH_DIRECT, &req, sizeof(req), &req,
            sizeof(req), &returned, nullptr)
        == 0) {
        return std::unexpected(last_error());
    }

    response resp;
    resp.status = req.sptd.ScsiStatus;
    // The driver rewrites DataTransferLength with what actually moved, so this
    // is the residual already subtracted -- no separate residual field exists.
    resp.transferred = std::min(static_cast<std::size_t>(req.sptd.DataTransferLength), requested);

    if (bounced && cmd.direction == data_direction::data_in) {
        std::copy_n(buffer.data(), resp.transferred, cmd.data.data());
    }

    if (const std::size_t written = sense_length(req.sense, sense_buffer_size); written > 0) {
        const auto* begin = reinterpret_cast<const std::byte*>(req.sense);
        resp.sense.assign(begin, begin + written);
    }
    return resp;
} catch (const std::bad_alloc&) {
    // execute() is noexcept, and the bounce buffer is the one allocation here.
    return std::unexpected(std::make_error_code(std::errc::not_enough_memory));
}

} // namespace tl::xfer

#endif // defined(_WIN32)
