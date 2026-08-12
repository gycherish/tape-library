#include "tl/changer.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "tl/scsi/commands.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/mode.hpp"
#include "tl/scsi/read_element_status.hpp"
#include "tl/xfer/channel.hpp"

namespace tl {
namespace {

using namespace std::chrono_literals;

inline constexpr std::chrono::milliseconds move_timeout = 5min;
inline constexpr std::chrono::milliseconds inventory_timeout = 10min;
inline constexpr std::chrono::milliseconds query_timeout = 30s;

bool in_range(int index, std::size_t size) noexcept {
    return index >= 0 && static_cast<std::size_t>(index) < size;
}

/// The element the changer's own numbering puts at `num`: the Element Address
/// Assignment page states the first address of each element type, and number N
/// of a type is the element at `first + N`.
///
/// Still checked against `reported`, the elements the changer listed. The page
/// declares a range, not an inventory, and moving a medium to an address inside
/// that range with nothing behind it is not a request worth issuing.
std::optional<std::uint16_t> declared_address(
    const std::vector<std::uint16_t>& reported, std::uint16_t first, int num) {
    if (num < 0 || num > std::numeric_limits<std::uint16_t>::max() - static_cast<int>(first)) {
        return std::nullopt;
    }
    const auto address = static_cast<std::uint16_t>(first + num);
    if (std::ranges::find(reported, address) == reported.end()) {
        return std::nullopt;
    }
    return address;
}

/// Position in the changer's report, for a changer that will not say how it
/// numbers its elements: the Nth element of a type it listed is number N.
std::optional<std::uint16_t> listed_address(
    const std::vector<std::uint16_t>& reported, int num) {
    if (!in_range(num, reported.size())) {
        return std::nullopt;
    }
    return reported[static_cast<std::size_t>(num)];
}

} // namespace

struct changer::impl {
    xfer::channel channel;
    std::uint16_t transport{}; ///< transport (arm) element address for MOVE MEDIUM
    std::vector<std::uint16_t> slots; ///< storage element addresses, in report order
    std::vector<std::uint16_t> drives; ///< data-transfer element addresses, in report order
    scsi::element_addresses addresses; ///< the changer's own numbering, when it states one

    explicit impl(xfer::channel ch) : channel(std::move(ch)) {}

    /// The element addresses behind slot and drive numbers, or nullopt when the
    /// changer has no such element.
    std::optional<std::uint16_t> slot_address(int num) const {
        return addresses.valid ? declared_address(slots, addresses.first_storage, num)
                               : listed_address(slots, num);
    }

    std::optional<std::uint16_t> drive_address(int num) const {
        return addresses.valid ? declared_address(drives, addresses.first_data_transfer, num)
                               : listed_address(drives, num);
    }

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
    /// data-transfer element addresses, along with the numbering the changer
    /// assigns them.
    result<void> read_geometry() {
        // Where each type's addresses begin. This is the changer stating how it
        // numbers its own elements, so it is what "drive 2" means here -- and
        // the same page the scanner reads, so a number from a scan addresses
        // the drive that scan described.
        addresses = scsi::read_element_addresses(channel, query_timeout);

        // No volume tags: only the addresses matter here, and a barcode-free descriptor is a
        // third the size. The whole report is read regardless of how large the library is --
        // a geometry missing its tail would silently make those elements unaddressable.
        auto elements = scsi::read_all_elements(
            channel, scsi::element_type::all, false, false, inventory_timeout);
        if (!elements) {
            return std::unexpected(elements.error());
        }
        for (const auto& element : *elements) {
            switch (element.type) {
            case scsi::element_type::transport: transport = element.address; break;
            case scsi::element_type::storage: slots.push_back(element.address); break;
            case scsi::element_type::data_transfer: drives.push_back(element.address); break;
            default: break;
            }
        }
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
    const auto source = impl_->slot_address(slot);
    const auto destination = impl_->drive_address(drive);
    if (!source || !destination) {
        return std::unexpected(make_error_code(error_code::illegal_request));
    }
    return impl_->move(*source, *destination);
}

result<void> changer::unload(int drive, int slot) {
    const auto source = impl_->drive_address(drive);
    const auto destination = impl_->slot_address(slot);
    if (!source || !destination) {
        return std::unexpected(make_error_code(error_code::illegal_request));
    }
    return impl_->move(*source, *destination);
}

result<void> changer::rescan() {
    const auto cdb = scsi::build_initialize_element_status();
    return impl_->control(cdb, inventory_timeout);
}

} // namespace tl
