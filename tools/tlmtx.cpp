// tlmtx — a drop-in for the common `mtx` operations, over tl::changer.
//
//   tlmtx -f <device> <command> [args]
//
// Each command is an argparse subcommand; run `tlmtx --help` for the full list.
// Elements are numbered 0-based per kind (drive N, slot N), the same numbers
// load/unload take. status issues only harmless queries.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <list>
#include <print>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include <argparse/argparse.hpp>

#include "tl/changer.hpp"
#include "tl/scsi/dispatch.hpp"
#include "tl/scsi/inquiry.hpp"
#include "tl/scsi/read_element_status.hpp"
#include "tl/xfer/channel.hpp"

namespace {

using namespace std::chrono_literals;
using parser = argparse::ArgumentParser;

/// One tlmtx subcommand: its name, help text, how it configures its arguments,
/// and what it runs against the changer at `node`.
struct command {
    std::string name;
    std::string description;
    std::function<void(parser&)> configure;
    std::function<int(const std::string& node, const parser&)> run;
};

int fail(const std::error_code& ec) {
    std::println(stderr, "tlmtx: {}", ec.message());
    return 1;
}

int to_exit(const tl::result<void>& r) {
    return r ? 0 : fail(r.error());
}

/// Open the changer and run one operation on it.
int changer_op(const std::string& node, const std::function<tl::result<void>(tl::changer&)>& op) {
    auto c = tl::changer::open(node);
    if (!c) {
        return fail(c.error());
    }
    return to_exit(op(*c));
}

void configure_move(parser& p) {
    p.add_argument("slot").help("slot number").scan<'i', long>();
    p.add_argument("drive")
        .help("drive number (default 0)")
        .scan<'i', long>()
        .nargs(argparse::nargs_pattern::optional)
        .default_value(0L);
}

int show_status(const std::string& node) {
    auto channel = tl::xfer::channel::open(node);
    if (!channel) {
        return fail(channel.error());
    }
    if (auto ok = tl::scsi::verify_device_type(*channel, tl::scsi::device_type_medium_changer); !ok) {
        return fail(ok.error());
    }
    std::vector<std::byte> buf(16384);
    const auto cdb = tl::scsi::build_read_element_status(
        tl::scsi::element_type::all, 0, 1000, true, false, static_cast<std::uint32_t>(buf.size()));
    const tl::xfer::command cmd{.cdb = cdb,
        .direction = tl::xfer::data_direction::data_in,
        .data = buf,
        .timeout = 30s};
    auto out = tl::scsi::execute(*channel, cmd);
    if (!out) {
        return fail(out.error());
    }

    std::vector<tl::scsi::element_status> drives;
    std::vector<tl::scsi::element_status> slots;
    std::vector<tl::scsi::element_status> mailslots;
    for (auto& e : tl::scsi::parse_element_status(std::span{buf}.first(out->transferred))) {
        switch (e.type) {
        case tl::scsi::element_type::data_transfer: drives.push_back(std::move(e)); break;
        case tl::scsi::element_type::storage: slots.push_back(std::move(e)); break;
        case tl::scsi::element_type::import_export: mailslots.push_back(std::move(e)); break;
        default: break;
        }
    }
    const auto by_address = [](const auto& a, const auto& b) { return a.address < b.address; };
    std::ranges::sort(drives, by_address);
    std::ranges::sort(slots, by_address);
    std::ranges::sort(mailslots, by_address);

    std::println("Storage Changer {}: {} Drives, {} Slots ( {} Import/Export )", node, drives.size(),
        slots.size(), mailslots.size());
    const auto line = [](const char* label, std::size_t i, const tl::scsi::element_status& e) {
        if (!e.full) {
            std::println("{} {}:Empty", label, i);
        } else if (e.barcode.empty()) {
            std::println("{} {}:Full", label, i);
        } else {
            std::println("{} {}:Full :VolumeTag={}", label, i, e.barcode);
        }
    };
    for (std::size_t i = 0; i < drives.size(); ++i) {
        line("Data Transfer Element", i, drives[i]);
    }
    for (std::size_t i = 0; i < mailslots.size(); ++i) {
        line("      Import/Export Element", i, mailslots[i]);
    }
    for (std::size_t i = 0; i < slots.size(); ++i) {
        line("      Storage Element", i, slots[i]);
    }
    return 0;
}

// --- command factories ---

command cmd_status() {
    return {"status", "show drives, slots and import/export elements", [](parser&) {},
        [](const std::string& node, const parser&) { return show_status(node); }};
}

command cmd_load() {
    return {"load", "move a slot's cartridge into a drive", configure_move,
        [](const std::string& node, const parser& p) {
            return changer_op(node, [&](tl::changer& c) {
                return c.load(
                    static_cast<int>(p.get<long>("slot")), static_cast<int>(p.get<long>("drive")));
            });
        }};
}

command cmd_unload() {
    return {"unload", "move a drive's cartridge back to a slot", configure_move,
        [](const std::string& node, const parser& p) {
            return changer_op(node, [&](tl::changer& c) {
                return c.unload(
                    static_cast<int>(p.get<long>("drive")), static_cast<int>(p.get<long>("slot")));
            });
        }};
}

command cmd_inventory() {
    return {"inventory", "make the changer physically re-inventory its elements", [](parser&) {},
        [](const std::string& node, const parser&) {
            return changer_op(node, [](tl::changer& c) { return c.rescan(); });
        }};
}

std::vector<command> all_commands() {
    return {cmd_status(), cmd_load(), cmd_unload(), cmd_inventory()};
}

} // namespace

int main(int argc, char** argv) {
    parser program("tlmtx");
    program.add_argument("-f", "--file").required().help("changer device node, e.g. /dev/sg3");

    const auto commands = all_commands();
    std::list<parser> subs; // stable storage for the subparser objects
    std::vector<parser*> subparsers;
    for (const auto& c : commands) {
        auto& p = subs.emplace_back(c.name);
        p.add_description(c.description);
        c.configure(p);
        program.add_subparser(p);
        subparsers.push_back(&p);
    }

    try {
        program.parse_args(argc, argv);
    } catch (const std::exception& e) {
        std::print(stderr, "tlmtx: {}\n\n{}", e.what(), program.help().str());
        return 2;
    }

    const auto node = program.get("--file");
    for (std::size_t i = 0; i < commands.size(); ++i) {
        if (program.is_subcommand_used(commands[i].name)) {
            return commands[i].run(node, *subparsers[i]);
        }
    }
    std::print(stderr, "tlmtx: no command given\n\n{}", program.help().str());
    return 2;
}
