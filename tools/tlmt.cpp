// tlmt — a drop-in for the common `mt` operations, over tl::drive.
//
//   tlmt -f <device> <command> [args]
//
// Each command is an argparse subcommand; run `tlmt --help` for the full list.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <format>
#include <functional>
#include <list>
#include <print>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include <argparse/argparse.hpp>

#include "tl/drive.hpp"
#include "tl/types.hpp"

namespace {

using parser = argparse::ArgumentParser;

/// One tlmt subcommand: its name, help text, how it configures its arguments,
/// and what it runs against the opened drive.
struct command {
    std::string name;
    std::string description;
    std::function<void(parser&)> configure;
    std::function<int(tl::drive&, const parser&)> run;
};

int fail(const std::error_code& ec) {
    std::println(stderr, "tlmt: {}", ec.message());
    return 1;
}

int to_exit(const tl::result<void>& r) {
    return r ? 0 : fail(r.error());
}

const char* access_name(tl::access_perm a) {
    switch (a) {
    case tl::access_perm::read_write: return "read/write";
    case tl::access_perm::read_only: return "read only";
    case tl::access_perm::denied: return "denied";
    case tl::access_perm::unknown: return "unknown";
    }
    return "unknown";
}

std::string format_bytes(std::uint64_t bytes) {
    constexpr const char* units[]{"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    constexpr std::size_t count = sizeof(units) / sizeof(units[0]);
    double value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < count) {
        value /= 1024.0;
        ++unit;
    }
    return unit == 0 ? std::format("{} {}", bytes, units[unit])
                     : std::format("{:.1f} {}", value, units[unit]);
}

// I/O record size for the read/write data commands. Written records use this
// size (bar the last, partial one); reads accept records up to this size.
inline constexpr std::size_t io_record_bytes = 256 * 1024;

// Stream an input file (or stdin when `path` is empty) to the tape as records,
// then a filemark to delimit the file. Writes start at the current position.
int do_write(tl::drive& d, const std::string& path) {
    std::FILE* in = path.empty() ? stdin : std::fopen(path.c_str(), "rb");
    if (!in) {
        std::println(stderr, "tlmt: cannot open {}", path);
        return 1;
    }
    std::vector<std::byte> buf(io_record_bytes);
    std::uint64_t total = 0;
    for (;;) {
        const std::size_t n = std::fread(buf.data(), 1, buf.size(), in);
        if (n == 0) {
            break;
        }
        auto r = d.write(std::span{buf}.first(n));
        if (!r) {
            if (in != stdin) {
                std::fclose(in);
            }
            return fail(r.error());
        }
        total += r->bytes;
        if (r->end_of_medium) {
            std::println(stderr, "tlmt: early end of medium, stopping");
            break;
        }
    }
    if (in != stdin) {
        std::fclose(in);
    }
    if (auto r = d.write_filemarks(1); !r) {
        return fail(r.error());
    }
    std::println(stderr, "tlmt: wrote {} bytes", total);
    return 0;
}

// Stream records from the tape (at the current position) up to the next
// filemark into an output file (or stdout when `path` is empty).
int do_read(tl::drive& d, const std::string& path) {
    std::FILE* out = path.empty() ? stdout : std::fopen(path.c_str(), "wb");
    if (!out) {
        std::println(stderr, "tlmt: cannot open {}", path);
        return 1;
    }
    std::vector<std::byte> buf(io_record_bytes);
    std::uint64_t total = 0;
    int status = 0;
    for (;;) {
        auto r = d.read(buf);
        if (!r) {
            status = fail(r.error());
            break;
        }
        if (r->filemark || r->bytes == 0) {
            break; // a filemark (or end of data) delimits the file
        }
        if (std::fwrite(buf.data(), 1, r->bytes, out) != r->bytes) {
            std::println(stderr, "tlmt: cannot write output");
            status = 1;
            break;
        }
        total += r->bytes;
    }
    if (out != stdout) {
        std::fclose(out);
    }
    if (status == 0) {
        std::println(stderr, "tlmt: read {} bytes", total);
    }
    return status;
}

void configure_count(parser& p) {
    p.add_argument("count")
        .help("count (default 1)")
        .scan<'i', long>()
        .nargs(argparse::nargs_pattern::optional)
        .default_value(1L);
}

// --- command factories ---

command cmd_status() {
    return {"status", "show drive and medium status", [](parser&) {},
        [](tl::drive& d, const parser&) {
            auto loaded = d.is_tape_loaded();
            if (!loaded) {
                return fail(loaded.error());
            }
            std::println("tape loaded: {}", *loaded ? "yes" : "no");
            if (!*loaded) {
                return 0;
            }
            if (auto gen = d.get_tape_generation()) {
                std::println("generation:  {}", tl::tape_generation_name(*gen));
            }
            if (auto acc = d.get_access_perm()) {
                std::println("access:      {}", access_name(*acc));
            }
            if (auto cap = d.get_capacity()) {
                std::println("capacity:    {} total, {} remaining",
                             format_bytes(cap->total), format_bytes(cap->remaining));
            }
            if (auto m = d.get_mam()) {
                std::println("serial:      {} ({}, {} loads)",
                             m->serial, m->manufacturer, m->load_count);
            }
            if (auto bs = d.get_block_size()) {
                if (*bs == 0) {
                    std::println("block size:  variable");
                } else {
                    std::println("block size:  {}", *bs);
                }
            }
            if (auto wp = d.is_write_protected()) {
                std::println("write prot.: {}", *wp ? "yes" : "no");
            }
            if (auto comp = d.is_compression_enabled()) {
                std::println("compression: {}", *comp ? "on" : "off");
            }
            if (auto pos = d.get_position()) {
                std::println("position:    file {}, block {}", pos->filemark, pos->block);
            }
            return 0;
        }};
}

command cmd_tell() {
    return {"tell", "report the current position", [](parser&) {},
        [](tl::drive& d, const parser&) {
            auto pos = d.get_position();
            if (!pos) {
                return fail(pos.error());
            }
            std::println("file {}, block {}", pos->filemark, pos->block);
            return 0;
        }};
}

command cmd_rewind() {
    return {"rewind", "rewind to the beginning of the tape", [](parser&) {},
        [](tl::drive& d, const parser&) { return to_exit(d.rewind()); }};
}

command cmd_eod() {
    return {"eod", "space forward to end of data", [](parser&) {},
        [](tl::drive& d, const parser&) { return to_exit(d.space_to_eod()); }};
}

command cmd_load() {
    return {"load", "thread and ready the tape", [](parser&) {},
        [](tl::drive& d, const parser&) { return to_exit(d.load()); }};
}

command cmd_offline() {
    return {"offline", "rewind and eject the tape", [](parser&) {},
        [](tl::drive& d, const parser&) { return to_exit(d.unload()); }};
}

command cmd_lock() {
    return {"lock", "lock the tape in the drive", [](parser&) {},
        [](tl::drive& d, const parser&) { return to_exit(d.lock()); }};
}

command cmd_unlock() {
    return {"unlock", "allow the tape to be removed", [](parser&) {},
        [](tl::drive& d, const parser&) { return to_exit(d.unlock()); }};
}

command cmd_weof() {
    return {"weof", "write filemarks", configure_count, [](tl::drive& d, const parser& p) {
                return to_exit(d.write_filemarks(static_cast<std::uint64_t>(p.get<long>("count"))));
            }};
}

command cmd_fsf() {
    return {"fsf", "forward space filemarks", configure_count,
        [](tl::drive& d, const parser& p) { return to_exit(d.space_filemarks(p.get<long>("count"))); }};
}

command cmd_bsf() {
    return {"bsf", "backward space filemarks", configure_count,
        [](tl::drive& d, const parser& p) { return to_exit(d.space_filemarks(-p.get<long>("count"))); }};
}

command cmd_fsr() {
    return {"fsr", "forward space records", configure_count,
        [](tl::drive& d, const parser& p) { return to_exit(d.space_blocks(p.get<long>("count"))); }};
}

command cmd_bsr() {
    return {"bsr", "backward space records", configure_count,
        [](tl::drive& d, const parser& p) { return to_exit(d.space_blocks(-p.get<long>("count"))); }};
}

command cmd_seek() {
    return {"seek", "locate to an absolute block",
        [](parser& p) { p.add_argument("block").help("target block number").scan<'i', long>(); },
        [](tl::drive& d, const parser& p) {
            return to_exit(d.locate_to_block(static_cast<std::uint64_t>(p.get<long>("block"))));
        }};
}

command cmd_setblk() {
    return {"setblk", "set the record length (0 selects variable-length)",
        [](parser& p) { p.add_argument("size").help("record length in bytes").scan<'i', long>(); },
        [](tl::drive& d, const parser& p) {
            return to_exit(d.set_block_size(static_cast<std::size_t>(p.get<long>("size"))));
        }};
}

command cmd_compression() {
    return {"compression", "enable or disable hardware data compression",
        [](parser& p) { p.add_argument("mode").help("on or off").choices("on", "off"); },
        [](tl::drive& d, const parser& p) {
            return to_exit(p.get("mode") == "on" ? d.enable_compression() : d.disable_compression());
        }};
}

void configure_file(parser& p, const char* help) {
    p.add_argument("file").help(help).nargs(argparse::nargs_pattern::optional).default_value(std::string{});
}

command cmd_write() {
    return {"write", "write records from a file (or stdin), then a filemark",
        [](parser& p) { configure_file(p, "input file (default: stdin)"); },
        [](tl::drive& d, const parser& p) { return do_write(d, p.get<std::string>("file")); }};
}

command cmd_read() {
    return {"read", "read records to a file (or stdout) up to the next filemark",
        [](parser& p) { configure_file(p, "output file (default: stdout)"); },
        [](tl::drive& d, const parser& p) { return do_read(d, p.get<std::string>("file")); }};
}

std::vector<command> all_commands() {
    return {cmd_status(), cmd_tell(), cmd_rewind(), cmd_eod(), cmd_load(), cmd_offline(), cmd_lock(),
        cmd_unlock(), cmd_weof(), cmd_fsf(), cmd_bsf(), cmd_fsr(), cmd_bsr(), cmd_seek(), cmd_setblk(),
        cmd_compression(), cmd_write(), cmd_read()};
}

} // namespace

int main(int argc, char** argv) {
    parser program("tlmt");
    program.add_argument("-f", "--file").required().help("tape device node, e.g. /dev/sg4");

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
        std::print(stderr, "tlmt: {}\n\n{}", e.what(), program.help().str());
        return 2;
    }

    auto opened = tl::drive::open(program.get("--file"), tl::invalid_number);
    if (!opened) {
        return fail(opened.error());
    }
    for (std::size_t i = 0; i < commands.size(); ++i) {
        if (program.is_subcommand_used(commands[i].name)) {
            return commands[i].run(*opened, *subparsers[i]);
        }
    }
    std::print(stderr, "tlmt: no command given\n\n{}", program.help().str());
    return 2;
}
