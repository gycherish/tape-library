#include "tl/scanner.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#endif

#if defined(_WIN32)
// INITGUID gives this translation unit the definitions of the device interface
// GUIDs below, rather than declarations to be resolved out of libuuid.
#define INITGUID
#include <windows.h>

#include <ntddscsi.h>
#include <ntddstor.h>
#include <setupapi.h>
#endif

#include "rules/rules.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/endian.hpp"
#include "tl/scsi/inquiry.hpp"
#include "tl/scsi/mode.hpp"
#include "tl/scsi/read_element_status.hpp"
#include "tl/xfer/channel.hpp"

namespace tl {
namespace {

using namespace std::chrono_literals;

inline constexpr std::chrono::milliseconds query_timeout = 30s;
inline constexpr std::size_t inquiry_buffer_size = 96;
inline constexpr std::size_t vpd_buffer_size = 255;

struct discovered_device {
    std::filesystem::path path;
    scsi_id id;
    std::uint8_t type{};
    tape_generation generation;
    std::vector<scsi::device_designator> designators; ///< VPD 0x83 device identifiers
};

#ifdef __linux__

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

#elif defined(_WIN32)

/// A way to reach one device, and how good a way it is.
///
/// The same drive answers to as many as three names, which differ in more than
/// spelling. `\\.\Tape3` is short and opens for anyone. The device interface
/// path opens for anyone too but runs to a hundred characters, most of it a
/// GUID, and it ends up in logs and databases. `\\.\Scsi2:0:0:1` is short again
/// but goes through the adapter, which only opens with administrator rights.
///
/// So they are ranked, and the best route to each device is the one reported.
/// The order matters only within one device: `route` never decides which device
/// comes first, only which of its names is kept.
enum class route : std::uint8_t {
    dos_name = 0, ///< \\.\Tape3 -- short, and opens unprivileged
    interface_path = 1, ///< \\?\scsi#... -- opens unprivileged, but unreadable
    adapter = 2, ///< \\.\Scsi2:0:0:1 -- short, but needs elevation to open
};

struct candidate {
    std::filesystem::path path;
    route route{};
    std::uint64_t address{};
};

inline constexpr std::uint64_t unknown_address = ~std::uint64_t{0};

/// Append the tape and changer names in the MS-DOS device namespace.
///
/// These are what the class drivers publish for a device they have bound, and
/// they are the friendliest thing on offer: `\\.\Tape3` rather than a hundred
/// characters of device instance path. A device without a driver has none, and
/// so does not appear here -- which is why the other two routes exist.
void append_dos_devices(std::vector<candidate>& candidates) {
    std::wstring names(1 << 16, L'\0');
    ::DWORD length = 0;
    for (;;) {
        length = ::QueryDosDeviceW(nullptr, names.data(), static_cast<::DWORD>(names.size()));
        if (length != 0) {
            break;
        }
        if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER || names.size() > (1u << 22)) {
            return;
        }
        names.resize(names.size() * 2);
    }

    // A run of NUL-terminated names, ended by an empty one.
    for (std::size_t start = 0; start < length && names[start] != L'\0';) {
        const std::size_t end = names.find(L'\0', start);
        const std::wstring_view name{names.data() + start, end - start};
        start = end + 1;
        if (name.starts_with(L"Tape") || name.starts_with(L"Changer")) {
            candidates.emplace_back(std::filesystem::path{LR"(\\.\)" + std::wstring{name}},
                route::dos_name);
        }
    }
}

/// Append every present device registering `interface_guid`, by the path that
/// opens it.
///
/// Windows has no /dev to list, and the familiar \\.\Tape0 and \\.\Changer0 are
/// not something to count on: those symbolic links belong to the inbox class
/// drivers, and a device bound to a vendor driver need not have one, nor is the
/// numbering promised to be dense. What a driver does register is a device
/// interface, which is what this asks about -- so the answer covers exactly the
/// devices attached right now, whatever they are called, and needs no guess at
/// how many there might be.
void append_interface_devices(std::vector<candidate>& candidates,
    const ::GUID& interface_guid) {
    const ::HDEVINFO devices = ::SetupDiGetClassDevsW(
        &interface_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devices == INVALID_HANDLE_VALUE) {
        return;
    }

    ::SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (::DWORD index = 0;
        ::SetupDiEnumDeviceInterfaces(devices, nullptr, &interface_guid, index, &iface) != 0;
        ++index) {
        // Asked twice, as this family of calls wants: once for the size of a
        // detail block whose path is variable-length, once for the contents.
        ::DWORD needed = 0;
        ::SetupDiGetDeviceInterfaceDetailW(devices, &iface, nullptr, 0, &needed, nullptr);
        if (needed < sizeof(::SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
            continue;
        }
        std::vector<std::byte> block(needed);
        auto* detail = reinterpret_cast<::PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(block.data());
        // The size of the fixed header, not of the allocation: the call uses it
        // to recognise the struct version, and rejects the true length.
        detail->cbSize = sizeof(::SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (::SetupDiGetDeviceInterfaceDetailW(devices, &iface, detail, needed, nullptr, nullptr)
            != 0) {
            candidates.emplace_back(
                std::filesystem::path{detail->DevicePath}, route::interface_path);
        }
    }

    ::SetupDiDestroyDeviceInfoList(devices);
}

/// Append every tape drive and medium changer reachable through a storage
/// adapter, spelled `<adapter>:<path>:<target>:<lun>`.
///
/// This is what finds a device that has no function driver, and so no node of
/// its own to open. A medium changer is the common case: Windows ships no
/// generic changer driver, so one that matches no vendor package is left as an
/// "Unknown Medium Changer" with no service attached. It is on the bus and
/// answers SCSI perfectly well; there is simply nothing to open.
///
/// Adapters can be enumerated by anyone, but opening one needs administrator
/// rights, so an unprivileged scan quietly finds nothing here and reports only
/// what the device interfaces gave it.
void append_adapter_devices(std::vector<candidate>& candidates) {
    const ::HDEVINFO adapters = ::SetupDiGetClassDevsW(&GUID_DEVINTERFACE_STORAGEPORT, nullptr,
        nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (adapters == INVALID_HANDLE_VALUE) {
        return;
    }

    ::SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (::DWORD index = 0; ::SetupDiEnumDeviceInterfaces(
             adapters, nullptr, &GUID_DEVINTERFACE_STORAGEPORT, index, &iface)
        != 0;
        ++index) {
        ::DWORD needed = 0;
        ::SetupDiGetDeviceInterfaceDetailW(adapters, &iface, nullptr, 0, &needed, nullptr);
        if (needed < sizeof(::SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
            continue;
        }
        std::vector<std::byte> block(needed);
        auto* detail = reinterpret_cast<::PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(block.data());
        detail->cbSize = sizeof(::SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (::SetupDiGetDeviceInterfaceDetailW(adapters, &iface, detail, needed, nullptr, nullptr)
            == 0) {
            continue;
        }

        const ::HANDLE adapter = ::CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (adapter == INVALID_HANDLE_VALUE) {
            continue; // most often access denied, for want of elevation
        }

        // The port number turns the interface path into the short `\\.\ScsiN:`
        // form, which is what goes on to name the device and is far easier to
        // read in a log or a database column than the interface path is.
        ::SCSI_ADDRESS address{};
        address.Length = sizeof(address);
        ::DWORD returned = 0;
        std::vector<std::byte> inquiry(64 * 1024);
        if (::DeviceIoControl(adapter, IOCTL_SCSI_GET_ADDRESS, nullptr, 0, &address,
                sizeof(address), &returned, nullptr)
                != 0
            && ::DeviceIoControl(adapter, IOCTL_SCSI_GET_INQUIRY_DATA, nullptr, 0, inquiry.data(),
                   static_cast<::DWORD>(inquiry.size()), &returned, nullptr)
                != 0) {
            const auto* bus_info = reinterpret_cast<const ::SCSI_ADAPTER_BUS_INFO*>(inquiry.data());
            for (::UCHAR bus = 0; bus < bus_info->NumberOfBuses; ++bus) {
                ::ULONG offset = bus_info->BusData[bus].InquiryDataOffset;
                while (offset != 0 && offset < returned) {
                    const auto* device =
                        reinterpret_cast<const ::SCSI_INQUIRY_DATA*>(inquiry.data() + offset);
                    const auto type =
                        static_cast<std::uint8_t>(device->InquiryData[0] & 0x1F);
                    if (type == scsi::device_type_tape || type == scsi::device_type_medium_changer) {
                        candidates.emplace_back(
                            std::filesystem::path{std::format(LR"(\\.\Scsi{}:{}:{}:{})",
                                address.PortNumber, device->PathId, device->TargetId, device->Lun)},
                            route::adapter);
                    }
                    offset = device->NextInquiryDataOffset;
                }
            }
        }
        ::CloseHandle(adapter);
    }

    ::SetupDiDestroyDeviceInfoList(adapters);
}

/// A device's position on its bus, packed so it sorts the way the bus is laid
/// out. Used only to order what the enumeration found: element-to-drive
/// matching falls back on that order when a changer cannot name its drives.
///
/// An adapter-routed path carries the address already. A device node does not,
/// so it is asked -- which works without elevation, the handle being opened for
/// no access at all, enough for a query that needs none.
std::uint64_t address_key(const std::filesystem::path& node) {
    ::SCSI_ADDRESS address{};
    address.Length = sizeof(address);

    const std::wstring text = node.native();
    unsigned port = 0;
    unsigned parsed[3]{};
    if (std::swscanf(text.c_str(), LR"(\\.\Scsi%u:%u:%u:%u)", &port, &parsed[0], &parsed[1],
            &parsed[2])
        == 4) {
        address.PortNumber = static_cast<::UCHAR>(port);
        address.PathId = static_cast<::UCHAR>(parsed[0]);
        address.TargetId = static_cast<::UCHAR>(parsed[1]);
        address.Lun = static_cast<::UCHAR>(parsed[2]);
    } else {
        const ::HANDLE handle = ::CreateFileW(node.c_str(), 0,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return unknown_address;
        }
        ::DWORD returned = 0;
        const bool asked = ::DeviceIoControl(handle, IOCTL_SCSI_GET_ADDRESS, nullptr, 0, &address,
                               sizeof(address), &returned, nullptr)
            != 0;
        ::CloseHandle(handle);
        if (!asked) {
            return unknown_address;
        }
    }

    return (static_cast<std::uint64_t>(address.PortNumber) << 24)
        | (static_cast<std::uint64_t>(address.PathId) << 16)
        | (static_cast<std::uint64_t>(address.TargetId) << 8)
        | static_cast<std::uint64_t>(address.Lun);
}

#endif

std::vector<std::filesystem::path> enumerate_device_nodes() {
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

    std::ranges::sort(nodes, [](const auto& lhs, const auto& rhs) {
        return sg_number(lhs) < sg_number(rhs);
    });
#elif defined(_WIN32)
    // One device can be reachable three ways, and they are not equally good, so
    // all three are gathered and then each device is kept under its best one.
    std::vector<candidate> candidates;
    append_dos_devices(candidates);
    append_interface_devices(candidates, GUID_DEVINTERFACE_MEDIUMCHANGER);
    append_interface_devices(candidates, GUID_DEVINTERFACE_TAPE);
    append_adapter_devices(candidates);

    // Each device's address is read once, here: it both orders the result and
    // says which candidates are the same device. Reading it opens the device, so
    // it is not read again -- and never as a sort projection, which would reopen
    // every node on every comparison and, for one that happened to be busy,
    // answer differently the second time. An order that contradicts itself is
    // undefined behaviour rather than merely odd.
    for (candidate& one : candidates) {
        one.address = address_key(one.path);
    }

    // By address, then by how good the route is, so the best route to a device
    // comes first among its own entries. Bus order is what the result wants
    // anyway: SetupAPI promises no order at all, and returned four drives here
    // as lun 2, 4, 3, 1. The Linux branch sorts for the same reason.
    std::ranges::sort(candidates, [](const candidate& lhs, const candidate& rhs) {
        return lhs.address != rhs.address ? lhs.address < rhs.address : lhs.route < rhs.route;
    });

    for (auto it = candidates.begin(); it != candidates.end(); ++it) {
        // A device whose address could not be read cannot be told from another
        // in the same state, so every one of those is kept. The alternative is
        // dropping a device for being unreadable in a way that says nothing
        // about whether it is the same as any other.
        const bool duplicate = it->address != unknown_address && it != candidates.begin()
            && std::prev(it)->address == it->address;
        if (!duplicate) {
            nodes.push_back(std::move(it->path));
        }
    }
#endif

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

/// Every element the changer has, with each data transfer element carrying the
/// identity of its drive where the changer will say.
///
/// Asked as two commands rather than one, and the second asks for the
/// identifiers alone.
///
/// Requesting volume tags and device identifiers together is the obvious thing
/// to do and the thing changers handle worst. One refuses the combination
/// outright with an illegal request. Another accepts it and answers with a
/// descriptor that contradicts itself: the page says a primary volume tag is
/// present, the length allows for one, and the identifier sits where it would
/// be if there were none. Asked for identifiers without volume tags, that same
/// changer answers exactly as the standard describes.
///
/// So the layout is read once with volume tags and no identifiers, which every
/// changer answers, and the identifiers are fetched separately without them.
/// Each element's barcode comes from the first reply, its device from the
/// second, and a changer that will not do the second loses only the device.
result<std::vector<scsi::element_status>> read_elements(xfer::channel& channel) {
    auto elements =
        scsi::read_all_elements(channel, scsi::element_type::all, true, false, query_timeout);
    if (!elements) {
        return elements;
    }

    auto identified = scsi::read_all_elements(
        channel, scsi::element_type::data_transfer, false, true, query_timeout);
    if (!identified) {
        return elements; // this changer will not name its drives; the rest stands
    }

    for (const scsi::element_status& source : *identified) {
        if (!source.device_id) {
            continue;
        }
        const auto same_address = [&](scsi::element_status& target) {
            return target.type == scsi::element_type::data_transfer
                && target.address == source.address;
        };
        if (const auto found = std::ranges::find_if(*elements, same_address);
            found != elements->end()) {
            found->device_id = source.device_id;
        }
    }
    return elements;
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

/// The drive whose serial appears in a data transfer descriptor, for changers
/// that put it there without a device identifier to read it by.
///
/// One VTL writes its drive's serial into the descriptor behind four bytes that
/// decode as no identifier header anyone recognises. The serial itself is plain
/// ASCII and matches what the drive reports for its own unit serial, so it is
/// searched for rather than parsed: no offset is assumed, and a changer that
/// moves it or pads it differently is still handled.
///
/// A found serial is evidence, not a guess -- an arbitrary run of bytes does
/// not happen to spell a serial that a real drive on this bus also reports. The
/// guard is against ambiguity rather than coincidence: if the descriptor names
/// more than one drive, nothing is concluded, because there is then no way to
/// say which of them the element holds.
std::optional<std::size_t> find_drive_by_embedded_serial(const scsi::element_status& element,
    const std::vector<discovered_device>& drives, const std::vector<bool>& matched) {
    const std::string haystack = scsi::read_ascii(element.descriptor_tail);
    std::optional<std::size_t> only;
    for (std::size_t i = 0; i < drives.size(); ++i) {
        const std::string& serial = drives[i].id.serial;
        if (matched[i] || serial.empty() || haystack.find(serial) == std::string::npos) {
            continue;
        }
        if (only) {
            return std::nullopt; // more than one drive named; nothing to conclude
        }
        only = i;
    }
    return only;
}

/// The number the changer gives an element: its distance from the first address
/// of its type, which the Element Address Assignment page states.
///
/// `position` -- where the element fell in the report -- stands in when the
/// changer does not answer for that page. It is the same number in every case
/// seen so far, since a changer lists a type's elements from its first address
/// upwards, but it is an inference from the order rather than something the
/// changer said, so it is only used when there is nothing better.
int element_number(
    std::optional<std::uint16_t> first, std::uint16_t address, std::size_t position) {
    if (first && address >= *first) {
        return static_cast<int>(address - *first);
    }
    return static_cast<int>(position);
}

void append_slots(library_info& library, const std::vector<scsi::element_status>& elements,
    slot_type type, std::optional<std::uint16_t> first) {
    for (std::size_t i = 0; i < elements.size(); ++i) {
        slot_info slot;
        slot.num = element_number(first, elements[i].address, i);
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

    auto elements = read_elements(*channel);
    if (!elements) {
        return std::unexpected(elements.error());
    }
    const auto addresses = scsi::read_element_addresses(*channel, query_timeout);
    // The first address of each type, or nothing when the changer will not say.
    const auto declared = [&addresses](std::uint16_t first) {
        return addresses.valid ? std::optional<std::uint16_t>{first} : std::nullopt;
    };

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

    library_info library;
    library.path = changer.path;
    library.id = changer.id;

    // Data transfer elements (drives).
    //
    // A drive is named here only when its element says which drive it is. DVCID
    // is the one mechanism SMC defines for that, and a changer may refuse it --
    // this one answers an illegal request, which the read above falls back from.
    // Then the elements are reported without a device: the library's shape is
    // known, which drive to open for a given element is not.
    //
    // Nothing is guessed in that case. Pairing elements to drives by order of
    // address would be right on most libraries and silently wrong on the rest,
    // and being wrong here means loading a tape into one drive and writing
    // through another. An unattributed element is a gap the caller can see; a
    // misattributed one is not.
    for (std::size_t i = 0; i < data_transfer_elements.size(); ++i) {
        const auto& element = data_transfer_elements[i];
        drive_info drive;
        drive.num = element_number(declared(addresses.first_data_transfer), element.address, i);
        if (element.full) {
            drive.tape_barcode = element.barcode;
            add_tape(library, element.barcode);
        }

        // Match this drive element to a probed drive by its device identifier,
        // or failing that by a serial the changer left in the descriptor.
        std::optional<std::size_t> found;
        if (element.device_id) {
            found = find_drive_for_element(*element.device_id, drives, matched);
        }
        if (!found) {
            found = find_drive_by_embedded_serial(element, drives, matched);
        }
        if (found) {
            const auto& discovered = drives[*found];
            drive.path = discovered.path;
            drive.id = discovered.id;
            drive.generation = discovered.generation;
            matched[*found] = true;
        }
        library.drives.push_back(std::move(drive));
    }

    append_slots(library, storage_elements, slot_type::data, declared(addresses.first_storage));
    append_slots(
        library, import_export_elements, slot_type::mail, declared(addresses.first_import_export));
    std::ranges::sort(library.tapes, [](const tape_info& lhs, const tape_info& rhs) {
        return lhs.barcode < rhs.barcode;
    });
    return library;
}

// Whether two probes landed on the same physical device. One device can be
// reachable by more than one route -- on Windows a drive has both a node of its
// own and an address on its adapter -- and each route probes as its own entry.
// The comparison is on what the device says about itself: its VPD 0x83
// designators, which are meant to be unique, and failing those the serial the
// unit reports, which is the same identity the changer's DVCID matching leans
// on. A device offering neither is treated as distinct, since there is nothing
// left to tell it apart by.
bool same_device(const discovered_device& lhs, const discovered_device& rhs) {
    if (!lhs.designators.empty() && !rhs.designators.empty()) {
        return lhs.designators == rhs.designators;
    }
    return !lhs.id.serial.empty() && lhs.id.serial == rhs.id.serial
        && lhs.id.vendor == rhs.id.vendor && lhs.id.product == rhs.id.product;
}

} // namespace

result<library_infos> scan() {
    const auto nodes = enumerate_device_nodes();
    std::vector<discovered_device> changers;
    std::vector<discovered_device> drives;

    const auto already_found = [&](const discovered_device& device) {
        const auto& seen = device.type == scsi::device_type_medium_changer ? changers : drives;
        return std::ranges::any_of(
            seen, [&](const discovered_device& other) { return same_device(device, other); });
    };

    for (const auto& node : nodes) {
        auto device = probe_device(node);
        if (!device) {
            continue;
        }
        if (!*device) {
            continue;
        }
        if (already_found(**device)) {
            continue; // reached again by another route; keep the first path
        }

        if ((*device)->type == scsi::device_type_medium_changer) {
            changers.push_back(std::move(**device));
        } else {
            drives.push_back(std::move(**device));
        }
    }

    // Every library the host presents is reported, whatever its drives are.
    // Discovery asks only for INQUIRY and READ ELEMENT STATUS, which every
    // medium changer answers, so recognising the tape family is enrichment
    // rather than a precondition: a drive whose product string matches no rule
    // gets tape_family::unknown, and drive::access_for already answers
    // access_perm::unknown for it instead of guessing.
    std::vector<bool> matched(drives.size(), false);
    library_infos libraries;
    for (const auto& changer : changers) {
        auto library = build_library(changer, drives, matched);
        if (!library) {
            continue;
        }
        libraries.push_back(std::move(*library));
    }

    return libraries;
}

} // namespace tl
