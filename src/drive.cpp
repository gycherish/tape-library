#include "tl/drive.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "rules/rules.hpp"
#include "tl/scsi/commands.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/endian.hpp"
#include "tl/scsi/log_sense.hpp"
#include "tl/scsi/mode.hpp"
#include "tl/scsi/read_attribute.hpp"
#include "tl/scsi/read_position.hpp"
#include "tl/scsi/report_density_support.hpp"
#include "tl/xfer/channel.hpp"

namespace tl {
namespace {

using namespace std::chrono_literals;

// Positioning and I/O can block for minutes; queries return promptly.
inline constexpr std::chrono::milliseconds query_timeout = 30s;
inline constexpr std::chrono::milliseconds io_timeout = 10min;

inline constexpr std::uint8_t mode_page_all = 0x3F;
inline constexpr std::uint8_t mode_sense_alloc = 64;
inline constexpr std::size_t density_alloc = 1024;
inline constexpr std::size_t mam_alloc = 4096; // holds the device and medium attributes

// LTO read/write compatibility (LTO Program): generations 1-7 read+write N and
// N-1 and read N-2; LTO-8/9 read+write N and N-1 only; LTO-10 is N only.
access_perm lto_access(std::uint8_t drive_gen, std::uint8_t tape_gen) {
    if (drive_gen <= 7) {
        if (tape_gen == drive_gen || tape_gen + 1 == drive_gen) {
            return access_perm::read_write;
        }
        if (tape_gen + 2 == drive_gen) {
            return access_perm::read_only;
        }
        return access_perm::denied;
    }
    if (drive_gen <= 9) {
        if (tape_gen == drive_gen || tape_gen + 1 == drive_gen) {
            return access_perm::read_write;
        }
        return access_perm::denied;
    }
    if (drive_gen == 10 && tape_gen == drive_gen) {
        return access_perm::read_write;
    }
    return access_perm::denied;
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

    /// REPORT DENSITY SUPPORT into a fresh buffer trimmed to the transfer count.
    result<std::vector<std::byte>> report_density_support() {
        std::vector<std::byte> buf(density_alloc);
        const auto cdb = scsi::build_report_density_support(static_cast<std::uint16_t>(buf.size()));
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

access_perm drive::access_for(const tape_info& tape, const drive_info& info) {
    const tape_generation& t = tape.generation;
    const tape_generation& d = info.generation;
    if (tape.type == tape_type::clean) {
        return access_perm::denied; // a cleaning cartridge is not data media
    }
    if (t.family == tape_family::unknown || d.family == tape_family::unknown
        || t.number == 0 || d.number == 0) {
        return access_perm::unknown; // cannot be judged from the descriptors
    }
    if (t.family != d.family) {
        return access_perm::denied; // different families are incompatible
    }
    if (t.family == tape_family::lto) {
        return lto_access(d.number, t.number);
    }
    return access_perm::unknown;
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
    const std::size_t unit = fixed ? impl_->block_size : 1;
    return read_result{
        .bytes = scsi::stream_transferred(*out, xfer::data_direction::data_in, buffer.size(), unit),
        .filemark = out->sense.filemark,
        .end_of_medium = out->sense.eom};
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
    const std::size_t unit = fixed ? impl_->block_size : 1;
    return write_result{
        .bytes = scsi::stream_transferred(*out, xfer::data_direction::data_out, data.size(), unit),
        .end_of_medium = out->sense.eom};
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
    // LOCATE(10) wherever the address fits: older drives refuse LOCATE(16) as an illegal request,
    // and no drive takes 2^32 blocks at the block sizes a tape is written with.
    if (block <= std::numeric_limits<std::uint32_t>::max()) {
        const auto cdb = scsi::build_locate10(static_cast<std::uint32_t>(block));
        return impl_->control(cdb, io_timeout);
    }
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

result<tape_generation> drive::get_tape_generation() const {
    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    return rules::density_to_generation(scsi::parse_mode_parameters(*buf).density_code);
}

result<access_perm> drive::get_access_perm() const {
    auto loaded = is_tape_loaded();
    if (!loaded) {
        return std::unexpected(loaded.error());
    }
    if (!*loaded) {
        return std::unexpected(make_error_code(error_code::no_medium));
    }

    auto buf = impl_->mode_sense();
    if (!buf) {
        return std::unexpected(buf.error());
    }
    const scsi::mode_parameters mp = scsi::parse_mode_parameters(*buf);
    if (mp.write_protected) {
        return access_perm::read_only;
    }

    // Whether the drive can write the loaded medium's density (WRTOK).
    auto densities = impl_->report_density_support();
    if (!densities) {
        return std::unexpected(densities.error());
    }
    for (const scsi::density_support& ds : scsi::parse_density_support(*densities)) {
        if (ds.code == mp.density_code) {
            return ds.writable ? access_perm::read_write : access_perm::read_only;
        }
    }
    // The drive did not name the density the medium reports, so it has said
    // nothing about writing it. read_only would read as a decision, and a caller
    // that declines to write on one would decline on every drive that reports a
    // partial list -- which the emulated ones do.
    return access_perm::unknown;
}

result<tape_capacity> drive::get_capacity() const {
    auto loaded = is_tape_loaded();
    if (!loaded) {
        return std::unexpected(loaded.error());
    }
    if (!*loaded) {
        return std::unexpected(make_error_code(error_code::no_medium));
    }

    std::array<std::byte, 64> buf{}; // the tape capacity page is ~36 bytes
    const auto cdb = scsi::build_log_sense(
        scsi::log_page_tape_capacity, static_cast<std::uint16_t>(buf.size()));
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_in,
        .data = buf,
        .timeout = query_timeout};
    auto out = scsi::execute(impl_->channel, cmd);
    if (!out) {
        return std::unexpected(out.error());
    }
    const auto cap = scsi::parse_tape_capacity(std::span{buf}.first(out->transferred));
    if (!cap) {
        return std::unexpected(make_error_code(error_code::hardware_error));
    }
    return tape_capacity{.total = cap->max_bytes, .remaining = cap->remaining_bytes};
}

result<mam_info> drive::get_mam() const {
    // READ ATTRIBUTE is a medium-access command: on an empty drive it fails with
    // NOT READY (mapped to no_medium), so no explicit medium check is needed.
    std::array<std::byte, mam_alloc> buf{};
    const auto cdb = scsi::build_read_attribute(0, static_cast<std::uint32_t>(buf.size()));
    const xfer::command cmd{.cdb = cdb,
        .direction = xfer::data_direction::data_in,
        .data = buf,
        .timeout = query_timeout};
    auto out = scsi::execute(impl_->channel, cmd);
    if (!out) {
        return std::unexpected(out.error());
    }

    mam_info info;
    for (const scsi::mam_attribute& attr :
        scsi::parse_attributes(std::span{buf}.first(out->transferred))) {
        switch (attr.id) {
        case scsi::mam_medium_serial_number:
            info.serial = scsi::read_ascii(attr.value);
            break;
        case scsi::mam_medium_manufacturer:
            info.manufacturer = scsi::read_ascii(attr.value);
            break;
        case scsi::mam_medium_manufacture_date:
            info.manufacture_date = scsi::read_ascii(attr.value);
            break;
        case scsi::mam_load_count:
            info.load_count = scsi::read_be_uint(attr.value);
            break;
        default:
            break;
        }
    }
    return info;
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
