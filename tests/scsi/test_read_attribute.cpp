#include <cstddef>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/endian.hpp"
#include "tl/scsi/read_attribute.hpp"

TEST_CASE("build_read_attribute encodes the CDB", "[scsi][mam]")
{
    const auto cdb = tl::scsi::build_read_attribute(0x0400, 4096);
    CHECK(cdb[0] == std::byte{0x8C}); // READ ATTRIBUTE
    CHECK(cdb[1] == std::byte{0x00}); // service action: attribute values
    CHECK(cdb[8] == std::byte{0x04}); // first attribute 0x0400
    CHECK(cdb[9] == std::byte{0x00});
    CHECK(cdb[10] == std::byte{0x00}); // allocation length 4096 = 0x00001000
    CHECK(cdb[11] == std::byte{0x00});
    CHECK(cdb[12] == std::byte{0x10});
    CHECK(cdb[13] == std::byte{0x00});
}

TEST_CASE("parse_attributes walks the attribute entries", "[scsi][mam]")
{
    const std::vector<std::byte> raw{
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x10}, // available data 16
        std::byte{0x00}, std::byte{0x03}, std::byte{0x00}, // load count, binary
        std::byte{0x00}, std::byte{0x02}, std::byte{0x00}, std::byte{0x05}, // len 2, value 5
        std::byte{0x04}, std::byte{0x01}, std::byte{0x01}, // serial, ascii
        std::byte{0x00}, std::byte{0x04}, // len 4
        std::byte{0x41}, std::byte{0x42}, std::byte{0x43}, std::byte{0x44}}; // "ABCD"

    const auto attrs = tl::scsi::parse_attributes(raw);

    REQUIRE(attrs.size() == 2);
    CHECK(attrs[0].id == tl::scsi::mam_load_count);
    CHECK(attrs[0].format == tl::scsi::mam_format_binary);
    CHECK(attrs[0].value == std::vector<std::byte>{std::byte{0x00}, std::byte{0x05}});
    CHECK(attrs[1].id == tl::scsi::mam_medium_serial_number);
    CHECK(attrs[1].format == tl::scsi::mam_format_ascii);
    CHECK(tl::scsi::read_ascii(attrs[1].value) == "ABCD");
}

TEST_CASE("parse_attributes rejects a short header and drops a truncated entry", "[scsi][mam]")
{
    CHECK(tl::scsi::parse_attributes(std::vector<std::byte>(3, std::byte{0x00})).empty());

    const std::vector<std::byte> truncated{
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, // header
        std::byte{0x00}, std::byte{0x03}, std::byte{0x00}, // load count
        std::byte{0x00}, std::byte{0x0A}, // claims 10 value bytes
        std::byte{0x01}, std::byte{0x02}}; // but only 2 present
    CHECK(tl::scsi::parse_attributes(truncated).empty());
}
