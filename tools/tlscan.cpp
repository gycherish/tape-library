// tlscan - scan tape libraries and print the discovered topology.
//
//   tlscan [--json]

#include <cstddef>
#include <cstdio>
#include <exception>
#include <print>
#include <string>
#include <system_error>

#include <argparse/argparse.hpp>
#include <nlohmann/json.hpp>

#include "tl/scanner.hpp"
#include "tl/types.hpp"

namespace {

const char* tape_type_name(tl::tape_type type) {
    switch (type) {
    case tl::tape_type::data:
        return "data";
    case tl::tape_type::clean:
        return "clean";
    default:
        return "unknown";
    }
}

const char* slot_type_name(tl::slot_type type) {
    switch (type) {
    case tl::slot_type::data:
        return "slot";
    case tl::slot_type::mail:
        return "mail";
    default:
        return "unknown";
    }
}

std::string device_name(const tl::scsi_id& id) {
    std::string name;
    if (!id.vendor.empty()) {
        name += id.vendor;
    }
    if (!id.product.empty()) {
        if (!name.empty()) {
            name += ' ';
        }
        name += id.product;
    }
    if (!id.revision.empty()) {
        if (!name.empty()) {
            name += ' ';
        }
        name += id.revision;
    }
    return name.empty() ? "unknown" : name;
}

int fail(const std::error_code& ec) {
    std::println(stderr, "tlscan: {}", ec.message());
    return 1;
}

void print_id(const char* indent, const tl::scsi_id& id) {
    std::println("{}id: {}", indent, device_name(id));
    if (!id.serial.empty()) {
        std::println("{}serial: {}", indent, id.serial);
    }
}

void print_drive(const tl::drive_info& drive) {
    const std::string path = drive.path.empty() ? "(unmatched)" : drive.path.string();
    std::println("    drive {}: {}", drive.num, path);
    print_id("      ", drive.id);
    std::println("      generation: {}", tl::tape_generation_name(drive.generation));
    if (drive.tape_barcode.empty()) {
        std::println("      loaded: empty");
    }
    else {
        std::println("      loaded: {}", drive.tape_barcode);
    }
}

void print_slot(const tl::slot_info& slot) {
    const char* label = slot_type_name(slot.type);
    if (slot.tape_barcode.empty()) {
        std::println("    {} {}: empty", label, slot.num);
    }
    else {
        std::println("    {} {}: {}", label, slot.num, slot.tape_barcode);
    }
}

void print_tape(const tl::tape_info& tape) {
    std::println("    {}: {} {}{}", tape.barcode, tape_type_name(tape.type),
                 tl::tape_generation_name(tape.generation), tape.is_worm ? " WORM" : "");
}

void print_library(std::size_t index, const tl::library_info& library) {
    std::println("Library {}: {}", index, library.path.string());
    print_id("  ", library.id);
    std::println("  drives: {}", library.drives.size());
    for (const auto& drive : library.drives) {
        print_drive(drive);
    }

    std::println("  slots: {}", library.slots.size());
    for (const auto& slot : library.slots) {
        print_slot(slot);
    }

    std::println("  tapes: {}", library.tapes.size());
    for (const auto& tape : library.tapes) {
        print_tape(tape);
    }
}

} // namespace

int main(int argc, char** argv) {
    argparse::ArgumentParser program("tlscan");
    program.add_description("scan tape libraries and print their topology");
    program.add_argument("--json").help("print topology as JSON").flag();

    try {
        program.parse_args(argc, argv);
    } catch (const std::exception& e) {
        std::print(stderr, "tlscan: {}\n\n{}", e.what(), program.help().str());
        return 2;
    }

    auto libraries = tl::scan();
    if (!libraries) {
        return fail(libraries.error());
    }

    if (program.get<bool>("--json")) {
        std::println("{}", nlohmann::json(*libraries).dump(2));
        return 0;
    }

    if (libraries->empty()) {
        std::println("No tape libraries found.");
#if defined(_WIN32)
        // Worth saying, because the failure looks like absent hardware and is
        // not. A medium changer that matches no vendor driver gets no driver at
        // all on Windows, and with no driver there is no device to open: the
        // only way to it is the SCSI adapter it hangs off, which does not open
        // without elevation. The drives are unaffected, but a library is
        // assembled around its changer, so losing the changer loses all of it.
        std::println("If a library is attached, note that its medium changer may have no driver");
        std::println("of its own, in which case reaching it needs this run to be elevated.");
#endif
        return 0;
    }

    for (std::size_t i = 0; i < libraries->size(); ++i) {
        if (i != 0) {
            std::println("");
        }
        print_library(i, (*libraries)[i]);
    }
    return 0;
}
