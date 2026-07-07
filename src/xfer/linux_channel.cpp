#include "tl/xfer/channel.hpp"

#if defined(__linux__)

#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <memory>
#include <system_error>

#include <fcntl.h>
#include <scsi/sg.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace tl::xfer {
namespace {

// SCSI sense data caps at 252 bytes (SPC additional-length field). One buffer
// per exchange lives on the stack; only the bytes the driver wrote are kept.
inline constexpr std::size_t sense_buffer_size = 252;

// Fallback when the caller leaves command::timeout at zero. Tape commands can
// block for minutes (rewind, locate, long write), so the floor is generous;
// callers that know better pass an explicit per-command timeout.
inline constexpr std::chrono::milliseconds default_timeout{300'000};

// Linux host status codes reported in sg_io_hdr_t::host_status. DID_TIME_OUT is
// a transport-level failure, distinct from a device CHECK CONDITION.
inline constexpr int host_status_ok = 0x00;
inline constexpr int host_status_timeout = 0x03; // DID_TIME_OUT

constexpr int sg_interface_id = 'S';

int to_sg_direction(data_direction dir) noexcept {
    switch (dir) {
    case data_direction::data_in: return SG_DXFER_FROM_DEV;
    case data_direction::data_out: return SG_DXFER_TO_DEV;
    case data_direction::none: break;
    }
    return SG_DXFER_NONE;
}

} // namespace

struct channel::impl {
    int fd{-1};

    impl() = default;
    impl(const impl&) = delete;
    impl& operator=(const impl&) = delete;

    ~impl() {
        if (fd >= 0) {
            ::close(fd);
        }
    }
};

channel::channel() noexcept : impl_(std::make_unique<impl>()) {}
channel::channel(channel&&) noexcept = default;
channel& channel::operator=(channel&&) noexcept = default;
channel::~channel() = default;

result<channel> channel::open(const std::filesystem::path& path) noexcept {
    const int fd = ::open(path.c_str(), O_RDWR);
    if (fd < 0) {
        return std::unexpected(std::error_code(errno, std::system_category()));
    }
    channel ch;
    ch.impl_->fd = fd;
    return ch;
}

result<response> channel::execute(const command& cmd) noexcept {
    std::array<unsigned char, sense_buffer_size> sense{};

    sg_io_hdr_t hdr{};
    hdr.interface_id = sg_interface_id;
    hdr.dxfer_direction = to_sg_direction(cmd.direction);
    hdr.cmd_len = static_cast<unsigned char>(cmd.cdb.size());
    hdr.cmdp = const_cast<unsigned char*>(
        reinterpret_cast<const unsigned char*>(cmd.cdb.data()));
    hdr.dxfer_len = static_cast<unsigned int>(cmd.data.size());
    hdr.dxferp = cmd.data.empty() ? nullptr : cmd.data.data();
    hdr.mx_sb_len = static_cast<unsigned char>(sense.size());
    hdr.sbp = sense.data();

    const std::chrono::milliseconds timeout =
        cmd.timeout.count() > 0 ? cmd.timeout : default_timeout;
    hdr.timeout = static_cast<unsigned int>(timeout.count());

    if (::ioctl(impl_->fd, SG_IO, &hdr) < 0) {
        return std::unexpected(std::error_code(errno, std::system_category()));
    }
    if (hdr.host_status == host_status_timeout) {
        return std::unexpected(std::make_error_code(std::errc::timed_out));
    }
    if (hdr.host_status != host_status_ok) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    response resp;
    resp.status = hdr.status;

    const std::size_t requested = cmd.data.size();
    const std::size_t residual = hdr.resid > 0 ? static_cast<std::size_t>(hdr.resid) : 0;
    resp.transferred = residual <= requested ? requested - residual : 0;

    if (hdr.sb_len_wr > 0) {
        const auto* begin = reinterpret_cast<const std::byte*>(sense.data());
        resp.sense.assign(begin, begin + hdr.sb_len_wr);
    }
    return resp;
}

} // namespace tl::xfer

#endif // defined(__linux__)
