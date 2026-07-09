#include <cstddef>
#include <cstdint>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/read_position.hpp"

namespace {

void append_be(std::vector<std::byte>& out, std::uint64_t value, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        const std::size_t shift = (width - 1 - i) * 8;
        out.push_back(std::byte{static_cast<std::uint8_t>((value >> shift) & 0xFF)});
    }
}

} // namespace

TEST_CASE("build_read_position selects the long form", "[scsi][read_position]")
{
    const auto cdb = tl::scsi::build_read_position();
    CHECK(cdb[0] == std::byte{0x34}); // READ POSITION opcode
    CHECK(cdb[1] == std::byte{0x06}); // long-form service action
}

TEST_CASE("parse_read_position decodes partition, block and file",
    "[scsi][read_position]")
{
    std::vector<std::byte> raw;
    raw.push_back(std::byte{0x80}); // flags: BOP set
    raw.push_back(std::byte{0x00}); // byte 1
    append_be(raw, 0, 2); // bytes 2..3 reserved
    append_be(raw, 1, 4); // partition 1
    append_be(raw, 100, 8); // block 100
    append_be(raw, 3, 8); // file 3
    append_be(raw, 0, 8); // set identifier

    const tl::scsi::position_data data = tl::scsi::parse_read_position(raw);

    CHECK(data.begin_of_partition);
    CHECK_FALSE(data.end_of_partition);
    CHECK(data.partition == 1);
    CHECK(data.block == 100);
    CHECK(data.file == 3);
}

TEST_CASE("parse_read_position rejects a short buffer", "[scsi][read_position]")
{
    const std::vector<std::byte> raw(16, std::byte{0x00});
    const tl::scsi::position_data data = tl::scsi::parse_read_position(raw);
    CHECK(data.block == 0);
    CHECK(data.file == 0);
}
