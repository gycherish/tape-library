#include "tl/scanner.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "rules/media.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/element_status.hpp"
#include "tl/scsi/inquiry.hpp"
#include "tl/xfer/channel.hpp"

namespace tl {
namespace {

using namespace std::chrono_literals;

inline constexpr std::chrono::milliseconds query_timeout = 30s;
inline constexpr std::size_t inquiry_buffer_size = 96;
inline constexpr std::size_t vpd_buffer_size = 255;
inline constexpr std::size_t element_status_buffer_size = 16384;
inline constexpr std::uint16_t max_elements = 1000;

struct discovered_device {
    std::filesystem::path path;
    scsi_id id;
    std::uint8_t type{};
    lto_gen supported_lto{lto_gen::unknown};
};

bool is_sg_name(std::string_view name) noexcept {
    if (name.size() <= 2 || name[0] != 's' || name[1] != 'g') {
        return false;
    }
    return std::ranges::all_of(name.substr(2), [](char ch) {
        return ch >= '0' && ch <= '9';
    });
}

int sg_number(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    int number = 0;
    for (std::size_t i = 2; i < name.size(); ++i) {
        number = number * 10 + (name[i] - '0');
    }
    return number;
}

std::vector<std::filesystem::path> enumerate_sg_nodes() {
    std::vector<std::filesystem::path> nodes;

#ifdef __linux__
    const std::filesystem::path scsi_generic_class = "/sys/class/scsi_generic";
    std::error_code ec;

    if (std::filesystem::exists(scsi_generic_class, ec) && !ec) {
        std::filesystem::directory_iterator it{
            scsi_generic_class, std::filesystem::directory_options::skip_permission_denied, ec};
        const std::filesystem::directory_iterator end;
        while (!ec && it != end) {
            if (it->is_symlink(ec)) {
                const auto name = it->path().filename().string();
                if (is_sg_name(name)) {
                    nodes.emplace_back(std::filesystem::path{"/dev"} / name);
                }
            }
            it.increment(ec);
        }
    }

    if (nodes.empty()) {
        const std::filesystem::path dev_dir = "/dev";
        ec.clear();
        std::filesystem::directory_iterator it{
            dev_dir, std::filesystem::directory_options::skip_permission_denied, ec};
        const std::filesystem::directory_iterator end;
        while (!ec && it != end) {
            const auto name = it->path().filename().string();
            if (is_sg_name(name)) {
                nodes.push_back(it->path());
            }
            it.increment(ec);
        }
    }
#endif

    std::ranges::sort(nodes, [](const auto& lhs, const auto& rhs) {
        return sg_number(lhs) < sg_number(rhs);
    });
    return nodes;
}

result<scsi::command_outcome> execute_data_in(xfer::channel& channel, std::span<const std::byte> cdb,
    std::span<std::byte> buffer) {
    const xfer::command cmd{
        .cdb = cdb, .direction = xfer::data_direction::data_in, .data = buffer, .timeout = query_timeout};
    return scsi::execute(channel, cmd);
}

result<scsi::inquiry_data> read_inquiry(xfer::channel& channel) {
    std::array<std::byte, inquiry_buffer_size> buffer{};
    const auto cdb = scsi::build_inquiry(static_cast<std::uint16_t>(buffer.size()));
    auto out = execute_data_in(channel, cdb, buffer);
    if (!out) {
        return std::unexpected(out.error());
    }
    return scsi::parse_inquiry(std::span{buffer}.first(out->transferred));
}

std::string read_unit_serial(xfer::channel& channel) {
    std::array<std::byte, vpd_buffer_size> buffer{};
    const auto cdb =
        scsi::build_inquiry_vpd(scsi::vpd_page_unit_serial, static_cast<std::uint16_t>(buffer.size()));
    auto out = execute_data_in(channel, cdb, buffer);
    if (!out) {
        return {};
    }
    return scsi::parse_unit_serial(std::span{buffer}.first(out->transferred));
}

tape_info tape_from_barcode(const std::string& barcode) {
    const rules::tape_rule_result inferred = rules::infer_tape_from_barcode(barcode);
    tape_info tape;
    tape.barcode = barcode;
    tape.type = inferred.type;
    tape.supported_lto = inferred.supported_lto;
    tape.is_worm = inferred.is_worm;
    return tape;
}

void add_tape(library_info& library, const std::string& barcode) {
    if (barcode.empty()) {
        return;
    }
    const auto same_barcode = [&](const tape_info& tape) { return tape.barcode == barcode; };
    if (std::ranges::none_of(library.tapes, same_barcode)) {
        library.tapes.push_back(tape_from_barcode(barcode));
    }
}

result<std::optional<discovered_device>> probe_device(const std::filesystem::path& path) {
    auto channel = xfer::channel::open(path);
    if (!channel) {
        if (channel.error() == std::make_error_code(std::errc::no_such_file_or_directory)) {
            return std::optional<discovered_device>{};
        }
        return std::unexpected(channel.error());
    }

    auto inquiry = read_inquiry(*channel);
    if (!inquiry) {
        return std::unexpected(inquiry.error());
    }
    if (!inquiry->valid
        || (inquiry->peripheral_device_type != scsi::device_type_tape
            && inquiry->peripheral_device_type != scsi::device_type_medium_changer)) {
        return std::optional<discovered_device>{};
    }

    scsi_id id;
    id.vendor = std::move(inquiry->vendor);
    id.product = std::move(inquiry->product);
    id.revision = std::move(inquiry->revision);
    id.serial = read_unit_serial(*channel);

    discovered_device device;
    device.path = path;
    device.id = std::move(id);
    device.type = inquiry->peripheral_device_type;
    device.supported_lto = rules::infer_drive_lto_from_product(device.id.vendor, device.id.product);
    return device;
}

result<std::vector<scsi::element_status>> read_elements(
    xfer::channel& channel, bool include_device_ids) {
    std::vector<std::byte> buffer(element_status_buffer_size);
    const auto cdb = scsi::build_read_element_status(scsi::element_type::all, 0, max_elements, true,
        include_device_ids, static_cast<std::uint32_t>(buffer.size()));
    auto out = execute_data_in(channel, cdb, buffer);
    if (!out) {
        return std::unexpected(out.error());
    }
    return scsi::parse_element_status(std::span{buffer}.first(out->transferred));
}

std::optional<std::size_t> find_drive_by_serial(
    std::string_view serial, const std::vector<discovered_device>& drives,
    const std::vector<char>& matched) {
    if (serial.empty()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < drives.size(); ++i) {
        if (matched[i] == 0 && drives[i].id.serial == serial) {
            return i;
        }
    }
    return std::nullopt;
}

void append_slots(library_info& library, const std::vector<scsi::element_status>& elements,
    slot_type type) {
    for (std::size_t i = 0; i < elements.size(); ++i) {
        slot_info slot;
        slot.num = static_cast<int>(i);
        slot.type = type;
        if (elements[i].full) {
            slot.tape_barcode = elements[i].barcode;
            add_tape(library, elements[i].barcode);
        }
        library.slots.push_back(std::move(slot));
    }
}

result<library_info> build_library(const discovered_device& changer,
    const std::vector<discovered_device>& drives, std::vector<char>& matched) {
    auto channel = xfer::channel::open(changer.path);
    if (!channel) {
        return std::unexpected(channel.error());
    }

    // Try with DVCID; fall back if not supported.
    auto elements = read_elements(*channel, true);
    if (!elements && elements.error() == make_error_code(error_code::illegal_request)) {
        elements = read_elements(*channel, false);
    }
    if (!elements) {
        return std::unexpected(elements.error());
    }

    std::vector<scsi::element_status> data_transfer_elements;
    std::vector<scsi::element_status> storage_elements;
    std::vector<scsi::element_status> import_export_elements;
    for (auto& element : *elements) {
        switch (element.type) {
        case scsi::element_type::data_transfer:
            data_transfer_elements.push_back(std::move(element));
            break;
        case scsi::element_type::storage:
            storage_elements.push_back(std::move(element));
            break;
        case scsi::element_type::import_export:
            import_export_elements.push_back(std::move(element));
            break;
        default:
            break;
        }
    }

    const auto by_address = [](const scsi::element_status& lhs, const scsi::element_status& rhs) {
        return lhs.address < rhs.address;
    };
    std::ranges::sort(data_transfer_elements, by_address);
    std::ranges::sort(storage_elements, by_address);
    std::ranges::sort(import_export_elements, by_address);

    library_info library;
    library.path = changer.path;
    library.id = changer.id;

    // Data transfer elements (drives).
    for (std::size_t i = 0; i < data_transfer_elements.size(); ++i) {
        const auto& element = data_transfer_elements[i];
        drive_info drive;
        drive.num = static_cast<int>(i);
        if (element.full) {
            drive.tape_barcode = element.barcode;
            add_tape(library, element.barcode);
        }

        // Try to match by DVCID.
        if (const auto found = find_drive_by_serial(element.device_id, drives, matched)) {
            const auto& discovered = drives[*found];
            drive.path = discovered.path;
            drive.id = discovered.id;
            drive.supported_lto = discovered.supported_lto;
            matched[*found] = 1;
        }
        library.drives.push_back(std::move(drive));
    }

    append_slots(library, storage_elements, slot_type::data);
    append_slots(library, import_export_elements, slot_type::mail);
    std::ranges::sort(library.tapes, [](const tape_info& lhs, const tape_info& rhs) {
        return lhs.barcode < rhs.barcode;
    });
    return library;
}

} // namespace

result<library_infos> scan() {
    const auto nodes = enumerate_sg_nodes();
    std::vector<discovered_device> changers;
    std::vector<discovered_device> drives;

    for (const auto& node : nodes) {
        auto device = probe_device(node);
        if (!device) {
            return std::unexpected(device.error());
        }
        if (!*device) {
            continue;
        }

        if ((*device)->type == scsi::device_type_medium_changer) {
            changers.push_back(std::move(**device));
        } else {
            drives.push_back(std::move(**device));
        }
    }

    std::vector<char> matched(drives.size(), 0);
    library_infos libraries;
    for (const auto& changer : changers) {
        auto library = build_library(changer, drives, matched);
        if (!library) {
            return std::unexpected(library.error());
        }
        libraries.push_back(std::move(*library));
    }

    return libraries;
}

} // namespace tl
