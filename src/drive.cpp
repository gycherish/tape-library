#include "tl/drive.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "tl/scsi/commands.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/mode.hpp"
#include "tl/scsi/read_position.hpp"
#include "tl/xfer/channel.hpp"

namespace tl {
namespace {

using namespace std::chrono_literals;

// Positioning and I/O can block for minutes; queries return promptly.
inline constexpr std::chrono::milliseconds query_timeout = 30s;
inline constexpr std::chrono::milliseconds io_timeout = 10min;

inline constexpr std::uint8_t mode_page_all = 0x3F;
inline constexpr std::uint8_t mode_sense_alloc = 64;

lto_gen density_to_lto(std::uint8_t density) noexcept {
    switch (density) {
    case 0x40: return lto_gen::lto1;
    case 0x42: return lto_gen::lto2;
    case 0x44: return lto_gen::lto3;
    case 0x46: return lto_gen::lto4;
    case 0x58: return lto_gen::lto5;
    case 0x5A: return lto_gen::lto6;
    case 0x5C: return lto_gen::lto7;
    case 0x5E: return lto_gen::lto8;
    case 0x60: return lto_gen::lto9;
    default: return lto_gen::unknown;
    }
}

} // namespace

struct drive::impl {
    xfer::channel channel;
    int number;
    std::uint32_t block_size{}; ///< cached record length; 0 == variable

    impl(xfer::channel ch, int num) : channel(std::move(ch)), number(num) {}

    /// Issue a command carrying no data segment.
    result<void> control(std::span<const std::byte> cdb, std::chrono::milliseconds timeout) {
        const xfer::command cmd{
            .cdb = cdb, .direction = xfer::data_direction::none, .data = {}, .timeout = timeout};
        auto out = scsi::execute(channel, cmd);
        if (!out) {
            return std::unexpected(out.error());
        }
        return {};
    }

    /// Issue a data-out command (host -> device).
    result<void> write_out(std::span<const std::byte> cdb, std::span<std::byte> data) {
        const xfer::command cmd{.cdb = cdb,
            .direction = xfer::data_direction::data_out,
            .data = data,
            .timeout = query_timeout};
        auto out = scsi::execute(channel, cmd);
        if (!out) {
            return std::unexpected(out.error());
        }
        return {};
    }

    /// MODE SENSE all pages into a fresh buffer trimmed to the transfer count.
    result<std::vector<std::byte>> mode_sense() {
        std::vector<std::byte> buf(mode_sense_alloc);
        const auto cdb = scsi::build_mode_sense(mode_page_all, mode_sense_alloc);
        const xfer::command cmd{.cdb = cdb,
            .direction = xfer::data_direction::data_in,
            .data = buf,
            .timeout = query_timeout};
        auto out = scsi::execute(channel, cmd);
        if (!out) {
            return std::unexpected(out.error());
        }
        buf.resize(out->transferred);
        return buf;
    }
};

drive::drive() noexcept = default;
drive::drive(drive&&) noexcept = default;
drive& drive::operator=(drive&&) noexcept = default;
drive::~drive() = default;

result<drive> drive::open(const std::filesystem::path& node, int num) {
    auto channel = xfer::channel::open(node);
    if (!channel) {
        return std::unexpected(channel.error());
    }
    if (auto ok = scsi::verify_device_type(*channel, scsi::device_type_tape); !ok) {
        return std::unexpected(ok.error());
    }
    drive d;
    d.impl_ = std::make_unique<impl>(std::move(*channel), num);
    if (auto size = d.get_block_size()) {
        d.impl_->block_size = static_cast<std::uint32_t>(*size);
    }
    return d;
}

int drive::get_number() const {
    return impl_->number;
}

result<read_result> drive::read(std::span<std::byte> buffer) {
    const bool fixed = impl_->block_size != 0;
    const auto length = static_cast<std::uint32_t>(
        fixed ? buffer.size() / impl_->block_size : buffer.size());
    const auto cdb = scsi::build_read(length, fixed);
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_in,
        .data = buffer,
        .timeout = io_timeout};
    auto out = scsi::execute(impl_->channel, cmd);
    if (!out) {
        return std::unexpected(out.error());
    }
    return read_result{
        .bytes = out->transferred, .filemark = out->sense.filemark, .end_of_medium = out->sense.eom};
}

result<write_result> drive::write(std::span<const std::byte> data) {
    const bool fixed = impl_->block_size != 0;
    const auto length = static_cast<std::uint32_t>(
        fixed ? data.size() / impl_->block_size : data.size());
    const auto cdb = scsi::build_write(length, fixed);
    // The channel borrows a mutable view; a data-out transfer only reads from it.
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_out,
        .data = std::span<std::byte>{const_cast<std::byte*>(data.data()), data.size()},
        .timeout = io_timeout};
    auto out = scsi::execute(impl_->channel, cmd);
    if (!out) {
        return std::unexpected(out.error());
    }
    return write_result{.bytes = out->transferred, .end_of_medium = out->sense.eom};
}

result<void> drive::write_filemarks(std::uint64_t count) {
    const auto cdb = scsi::build_write_filemarks(static_cast<std::uint32_t>(count), false);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::write_setmarks(std::uint64_t count) {
    const auto cdb = scsi::build_write_filemarks(static_cast<std::uint32_t>(count), true);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::rewind() {
    const auto cdb = scsi::build_rewind();
    return impl_->control(cdb, io_timeout);
}

result<void> drive::space_blocks(std::int64_t count) {
    const auto cdb = scsi::build_space(scsi::space_code::blocks, count);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::space_filemarks(std::int64_t count) {
    const auto cdb = scsi::build_space(scsi::space_code::filemarks, count);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::space_setmarks(std::int64_t count) {
    const auto cdb = scsi::build_space(scsi::space_code::setmarks, count);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::space_to_eod() {
    const auto cdb = scsi::build_space(scsi::space_code::end_of_data, 0);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::locate_to_block(std::uint64_t block) {
    const auto cdb = scsi::build_locate(scsi::locate_target::block, block);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::locate_to_filemark(std::uint64_t filemark) {
    const auto cdb = scsi::build_locate(scsi::locate_target::file, filemark);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::load() {
    const auto cdb = scsi::build_load_unload(true);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::unload() {
    const auto cdb = scsi::build_load_unload(false);
    return impl_->control(cdb, io_timeout);
}

result<void> drive::lock() {
    const auto cdb = scsi::build_prevent_allow(true);
    return impl_->control(cdb, query_timeout);
}

result<void> drive::unlock() {
    const auto cdb = scsi::build_prevent_allow(false);
    return impl_->control(cdb, query_timeout);
}

result<std::size_t> drive::get_block_size() const {
    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    return scsi::parse_mode_parameters(*buf).block_length;
}

result<void> drive::set_block_size(std::size_t size) {
    // Read-modify-write: the MODE SELECT block descriptor sets density and block
    // length together, so read the current density and carry it back unchanged;
    // building a fresh descriptor would otherwise reset the medium density.
    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    const std::uint8_t density = scsi::parse_mode_parameters(*buf).density_code;
    auto params = scsi::build_block_length_parameters(density, static_cast<std::uint32_t>(size));
    const auto cdb = scsi::build_mode_select(static_cast<std::uint8_t>(params.size()));
    if (auto r = impl_->write_out(cdb, params); !r) {
        return r;
    }
    impl_->block_size = static_cast<std::uint32_t>(size);
    return {};
}

result<position> drive::get_position() const {
    std::array<std::byte, 32> buf{};
    const auto cdb = scsi::build_read_position();
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_in,
        .data = buf,
        .timeout = query_timeout};
    auto out = scsi::execute(impl_->channel, cmd);
    if (!out) {
        return std::unexpected(out.error());
    }
    const scsi::position_data pos = scsi::parse_read_position(std::span{buf}.first(out->transferred));
    return position{.filemark = pos.file, .block = pos.block};
}

result<lto_gen> drive::get_lto_gen() const {
    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    return density_to_lto(scsi::parse_mode_parameters(*buf).density_code);
}

result<bool> drive::is_tape_loaded() const {
    const auto cdb = scsi::build_test_unit_ready();
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::none,
        .data = {},
        .timeout = query_timeout};
    auto out = scsi::execute(impl_->channel, cmd);
    if (out) {
        return true;
    }
    if (out.error() == make_error_code(error_code::no_medium)
        || out.error() == make_error_code(error_code::not_ready)) {
        return false;
    }
    return std::unexpected(out.error());
}

result<bool> drive::is_write_protected() const {
    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    return scsi::parse_mode_parameters(*buf).write_protected;
}

result<bool> drive::is_compression_enabled() const {
    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    return scsi::parse_compression_enabled(*buf);
}

result<void> drive::enable_compression() {
    auto params = scsi::build_compression_parameters(true);
    const auto cdb = scsi::build_mode_select(static_cast<std::uint8_t>(params.size()));
    return impl_->write_out(cdb, params);
}

result<void> drive::disable_compression() {
    auto params = scsi::build_compression_parameters(false);
    const auto cdb = scsi::build_mode_select(static_cast<std::uint8_t>(params.size()));
    return impl_->write_out(cdb, params);
}

} // namespace tl
