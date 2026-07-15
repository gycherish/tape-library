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

#include "rules/rules.hpp"
#include "tl/scsi/designator.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/element_status.hpp"
#include "tl/scsi/endian.hpp"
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
    tape_generation generation;
    std::vector<scsi::device_designator> designators; ///< VPD 0x83 device identifiers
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

std::vector<scsi::device_designator> read_designators(xfer::channel& channel) {
    std::array<std::byte, vpd_buffer_size> buffer{};
    const auto cdb = scsi::build_inquiry_vpd(scsi::vpd_page_device_id, static_cast<std::uint16_t>(buffer.size()));
    auto out = execute_data_in(channel, cdb, buffer);
    if (!out) {
        return {};
    }
    return scsi::parse_device_identification(std::span{buffer}.first(out->transferred));
}

tape_info tape_from_barcode(const std::string& barcode) {
    const rules::tape_rule_result inferred = rules::infer_tape_from_barcode(barcode);
    tape_info tape;
    tape.barcode = barcode;
    tape.type = inferred.type;
    tape.generation = inferred.generation;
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
    device.generation = rules::infer_drive_generation_from_product(device.id.vendor, device.id.product);
    device.designators = read_designators(*channel);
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

// A changer reports a drive's identity in the DVCID area using the same
// designator framework (code set, type, identifier bytes) as INQUIRY VPD page
// 0x83, so a data-transfer element's DVCID names a drive when it equals one of
// that drive's own designators. This is type-agnostic and matches binary
// NAA/EUI-64 identifiers as well as ASCII ones.
bool designator_names_drive(
    const scsi::device_designator& dvcid, const discovered_device& drive) {
    return std::ranges::find(drive.designators, dvcid) != drive.designators.end();
}

// Fallback for changers that report only an ASCII serial the drive does not also
// expose in VPD 0x83: an identifier type 0 (bare serial) or a T10 vendor-ID
// based type 1 (vendor, product and serial joined by spaces, e.g.
// "IBM     ULT3580-TD8     XYZZY_A1"). Match when the drive's unit serial equals
// one of the identifier's space-delimited tokens.
bool ascii_id_names_serial(const scsi::device_designator& dvcid, std::string_view serial) {
    if (serial.empty()
        || (dvcid.code_set != scsi::code_set_ascii && dvcid.code_set != scsi::code_set_utf8)) {
        return false;
    }
    const std::string text = scsi::read_ascii(dvcid.id);
    const std::string_view id{text};
    for (std::size_t pos = 0; pos <= id.size();) {
        const std::size_t space = id.find(' ', pos);
        const std::size_t end = space == std::string_view::npos ? id.size() : space;
        if (id.substr(pos, end - pos) == serial) {
            return true;
        }
        if (space == std::string_view::npos) {
            break;
        }
        pos = space + 1;
    }
    return false;
}

std::optional<std::size_t> find_drive_for_element(
    const scsi::device_designator& dvcid, const std::vector<discovered_device>& drives,
    const std::vector<bool>& matched) {
    for (std::size_t i = 0; i < drives.size(); ++i) {
        if (!matched[i]
            && (designator_names_drive(dvcid, drives[i])
                || ascii_id_names_serial(dvcid, drives[i].id.serial))) {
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
    const std::vector<discovered_device>& drives, std::vector<bool>& matched) {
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

        // Match this drive element to a probed drive by its device identifier.
        if (element.device_id) {
            if (const auto found = find_drive_for_element(*element.device_id, drives, matched)) {
                const auto& discovered = drives[*found];
                drive.path = discovered.path;
                drive.id = discovered.id;
                drive.generation = discovered.generation;
                matched[*found] = true;
            }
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

// A library is supported when at least one of its drives is an LTO drive; other
// families are not handled yet and their libraries are filtered out of a scan.
bool supports_lto(const library_info& library) {
    return std::ranges::any_of(library.drives, [](const drive_info& drive) {
        return drive.generation.family == tape_family::lto;
    });
}

} // namespace

result<library_infos> scan() {
    const auto nodes = enumerate_sg_nodes();
    std::vector<discovered_device> changers;
    std::vector<discovered_device> drives;

    for (const auto& node : nodes) {
        auto device = probe_device(node);
        if (!device) {
            continue;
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

    std::vector<bool> matched(drives.size(), false);
    library_infos libraries;
    for (const auto& changer : changers) {
        auto library = build_library(changer, drives, matched);
        if (!library) {
            continue;
        }
        if (!supports_lto(*library)) {
            continue; // skip libraries with no supported (LTO) drive
        }
        libraries.push_back(std::move(*library));
    }

    return libraries;
}

} // namespace tl
