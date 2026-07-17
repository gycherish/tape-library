#include "tl/changer.hpp"

#include <algorithm>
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
#include "tl/scsi/read_element_status.hpp"
#include "tl/xfer/channel.hpp"

namespace tl {
namespace {

using namespace std::chrono_literals;

inline constexpr std::chrono::milliseconds move_timeout = 5min;
inline constexpr std::chrono::milliseconds inventory_timeout = 10min;
inline constexpr std::size_t element_status_buffer = 16384;
inline constexpr std::uint16_t max_elements = 1000;

bool in_range(int index, std::size_t size) noexcept {
    return index >= 0 && static_cast<std::size_t>(index) < size;
}

} // namespace

struct changer::impl {
    xfer::channel channel;
    std::uint16_t transport{}; ///< transport (arm) element address for MOVE MEDIUM
    std::vector<std::uint16_t> slots; ///< storage element addresses, by user-facing slot number
    std::vector<std::uint16_t> drives; ///< data-transfer element addresses, by user-facing drive number

    explicit impl(xfer::channel ch) : channel(std::move(ch)) {}

    result<void> control(std::span<const std::byte> cdb, std::chrono::milliseconds timeout) {
        const xfer::command cmd{
            .cdb = cdb, .direction = xfer::data_direction::none, .data = {}, .timeout = timeout};
        auto out = scsi::execute(channel, cmd);
        if (!out) {
            return std::unexpected(out.error());
        }
        return {};
    }

    /// Learn the element geometry: the transport address plus the storage and
    /// data-transfer element addresses, sorted so their index is the user-facing
    /// slot / drive number.
    result<void> read_geometry() {
        std::vector<std::byte> buf(element_status_buffer);
        const auto cdb = scsi::build_read_element_status(
            scsi::element_type::all, 0, max_elements, false, false,
            static_cast<std::uint32_t>(buf.size()));
        const xfer::command cmd{.cdb = cdb,
            .direction = xfer::data_direction::data_in,
            .data = buf,
            .timeout = inventory_timeout};
        auto out = scsi::execute(channel, cmd);
        if (!out) {
            return std::unexpected(out.error());
        }
        for (const auto& element : scsi::parse_element_status(std::span{buf}.first(out->transferred))) {
            switch (element.type) {
            case scsi::element_type::transport: transport = element.address; break;
            case scsi::element_type::storage: slots.push_back(element.address); break;
            case scsi::element_type::data_transfer: drives.push_back(element.address); break;
            default: break;
            }
        }
        std::ranges::sort(slots);
        std::ranges::sort(drives);
        return {};
    }

    result<void> move(std::uint16_t source, std::uint16_t destination) {
        const auto cdb = scsi::build_move_medium(transport, source, destination);
        return control(cdb, move_timeout);
    }
};

changer::changer() noexcept = default;
changer::changer(changer&&) noexcept = default;
changer& changer::operator=(changer&&) noexcept = default;
changer::~changer() = default;

result<changer> changer::open(const std::filesystem::path& node) {
    auto channel = xfer::channel::open(node);
    if (!channel) {
        return std::unexpected(channel.error());
    }
    if (auto ok = scsi::verify_device_type(*channel, scsi::device_type_medium_changer); !ok) {
        return std::unexpected(ok.error());
    }
    changer c;
    c.impl_ = std::make_unique<impl>(std::move(*channel));
    if (auto r = c.impl_->read_geometry(); !r) {
        return std::unexpected(r.error());
    }
    return c;
}

result<void> changer::load(int slot, int drive) {
    if (!in_range(slot, impl_->slots.size()) || !in_range(drive, impl_->drives.size())) {
        return std::unexpected(make_error_code(error_code::illegal_request));
    }
    return impl_->move(impl_->slots[slot], impl_->drives[drive]);
}

result<void> changer::unload(int drive, int slot) {
    if (!in_range(drive, impl_->drives.size()) || !in_range(slot, impl_->slots.size())) {
        return std::unexpected(make_error_code(error_code::illegal_request));
    }
    return impl_->move(impl_->drives[drive], impl_->slots[slot]);
}

result<void> changer::rescan() {
    const auto cdb = scsi::build_initialize_element_status();
    return impl_->control(cdb, inventory_timeout);
}

} // namespace tl
