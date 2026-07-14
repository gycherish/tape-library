#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/inquiry.hpp"

namespace {

/// Write `text` into `buf` at `offset`, space-padded to `width` bytes, mirroring
/// how devices pad the ASCII identification fields.
void put_field(std::vector<std::byte>& buf, std::size_t offset, std::string_view text,
    std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        const char c = i < text.size() ? text[i] : ' ';
        buf[offset + i] = std::byte{static_cast<unsigned char>(c)};
    }
}

} // namespace

TEST_CASE("build_inquiry encodes a standard INQUIRY CDB", "[scsi][inquiry]")
{
    const auto cdb = tl::scsi::build_inquiry(96);
    CHECK(cdb[0] == std::byte{0x12}); // INQUIRY opcode
    CHECK(cdb[1] == std::byte{0x00}); // EVPD clear
    CHECK(cdb[2] == std::byte{0x00}); // page code
    CHECK(cdb[3] == std::byte{0x00}); // allocation length high
    CHECK(cdb[4] == std::byte{0x60}); // allocation length low (96)
    CHECK(cdb[5] == std::byte{0x00}); // control
}

TEST_CASE("build_inquiry_vpd sets EVPD and page code", "[scsi][inquiry]")
{
    const auto cdb = tl::scsi::build_inquiry_vpd(tl::scsi::vpd_page_unit_serial, 255);
    CHECK(cdb[0] == std::byte{0x12});
    CHECK(cdb[1] == std::byte{0x01}); // EVPD set
    CHECK(cdb[2] == std::byte{0x80}); // unit serial page
    CHECK(cdb[3] == std::byte{0x00});
    CHECK(cdb[4] == std::byte{0xFF}); // allocation length low (255)
}

TEST_CASE("parse_inquiry decodes type, removable flag and identification",
    "[scsi][inquiry]")
{
    std::vector<std::byte> buf(36, std::byte{0x00});
    buf[0] = std::byte{0x01}; // peripheral device type: tape
    buf[1] = std::byte{0x80}; // RMB set (removable)
    buf[4] = std::byte{0x1F}; // additional length
    put_field(buf, 8, "IBM", 8);
    put_field(buf, 16, "ULT3580-TD7", 16);
    put_field(buf, 32, "M8A1", 4);

    const tl::scsi::inquiry_data data = tl::scsi::parse_inquiry(buf);

    REQUIRE(data.valid);
    CHECK(data.peripheral_device_type == tl::scsi::device_type_tape);
    CHECK(data.removable);
    CHECK(data.vendor == "IBM");
    CHECK(data.product == "ULT3580-TD7");
    CHECK(data.revision == "M8A1");
}

TEST_CASE("parse_inquiry masks the device type to its low five bits",
    "[scsi][inquiry]")
{
    std::vector<std::byte> buf(36, std::byte{0x00});
    buf[0] = std::byte{0xA8}; // peripheral qualifier 0b101 + device type 0x08 (changer)

    const tl::scsi::inquiry_data data = tl::scsi::parse_inquiry(buf);

    REQUIRE(data.valid);
    CHECK(data.peripheral_device_type == tl::scsi::device_type_medium_changer);
}

TEST_CASE("parse_inquiry rejects a buffer shorter than the header", "[scsi][inquiry]")
{
    const std::vector<std::byte> buf(3, std::byte{0x00});
    CHECK_FALSE(tl::scsi::parse_inquiry(buf).valid);
}

TEST_CASE("parse_unit_serial reads and trims the VPD 0x80 serial", "[scsi][inquiry]")
{
    // Header: type, page 0x80, page length 8; then an 8-byte padded serial.
    std::vector<std::byte> buf{std::byte{0x01}, std::byte{0x80}, std::byte{0x00},
        std::byte{0x08}};
    const std::string_view serial = "ABC123  ";
    for (const char c : serial) {
        buf.push_back(std::byte{static_cast<unsigned char>(c)});
    }

    CHECK(tl::scsi::parse_unit_serial(buf) == "ABC123");
}

TEST_CASE("parse_unit_serial rejects a wrong or truncated page", "[scsi][inquiry]")
{
    SECTION("wrong page code") {
        const std::vector<std::byte> buf{std::byte{0x01}, std::byte{0x83},
            std::byte{0x00}, std::byte{0x00}};
        CHECK(tl::scsi::parse_unit_serial(buf).empty());
    }

    SECTION("truncated header") {
        const std::vector<std::byte> buf{std::byte{0x01}, std::byte{0x80}};
        CHECK(tl::scsi::parse_unit_serial(buf).empty());
    }
}

TEST_CASE("parse_device_identification reads and filters VPD 0x83 designators",
    "[scsi][inquiry]")
{
    std::vector<std::byte> buf;
    const auto push = [&](std::uint8_t b) { buf.push_back(std::byte{b}); };
    const auto push_ascii = [&](std::string_view s) {
        for (const char c : s) {
            push(static_cast<unsigned char>(c));
        }
    };
    // Page header: peripheral type, page code 0x83, page length (patched below).
    push(0x01);
    push(0x83);
    push(0x00);
    push(0x00);
    // Descriptor 1: T10 vendor ID (type 1), code set ASCII (2), association LU (0).
    push(0x02); // protocol id 0, code set 2
    push(0x01); // PIV 0, association 0, designator type 1
    push(0x00); // reserved
    push(0x0A); // designator length 10
    push_ascii("IBM_TD8_A1");
    // Descriptor 2: NAA (type 3), code set binary (1), association LU (0).
    push(0x01);
    push(0x03);
    push(0x00);
    push(0x08);
    push(0x60);
    push(0x00);
    push(0x11);
    push(0x22);
    push(0x33);
    push(0x44);
    push(0x55);
    push(0x66);
    // Descriptor 3: a target-port designator (association 1) — must be dropped.
    push(0x01);
    push(0x13); // association 1, designator type 3
    push(0x00);
    push(0x08);
    for (int i = 0; i < 8; ++i) {
        push(0xEE);
    }
    // Patch the page length: the number of bytes after the 4-byte page header.
    const auto page_length = static_cast<std::uint16_t>(buf.size() - 4);
    buf[2] = std::byte{static_cast<std::uint8_t>(page_length >> 8)};
    buf[3] = std::byte{static_cast<std::uint8_t>(page_length & 0xFF)};

    const auto designators = tl::scsi::parse_device_identification(buf);

    REQUIRE(designators.size() == 2); // the target-port designator is filtered out
    CHECK(designators[0].code_set == tl::scsi::code_set_ascii);
    CHECK(designators[0].designator_type == tl::scsi::designator_type_t10_vendor_id);
    CHECK(designators[0].id.size() == 10);
    CHECK(designators[1].code_set == tl::scsi::code_set_binary);
    CHECK(designators[1].designator_type == tl::scsi::designator_type_naa);
    CHECK(designators[1].id.size() == 8);
    CHECK(designators[1].id.front() == std::byte{0x60});
}

TEST_CASE("parse_device_identification rejects a wrong page", "[scsi][inquiry]")
{
    const std::vector<std::byte> buf{
        std::byte{0x01}, std::byte{0x80}, std::byte{0x00}, std::byte{0x00}};
    CHECK(tl::scsi::parse_device_identification(buf).empty());
}

TEST_CASE("device_designator compares by all three fields", "[scsi][inquiry]")
{
    using tl::scsi::device_designator;
    const device_designator a{0x02, 0x01, {std::byte{0x41}, std::byte{0x42}}};
    CHECK(a == device_designator{0x02, 0x01, {std::byte{0x41}, std::byte{0x42}}});
    CHECK(a != device_designator{0x01, 0x01, {std::byte{0x41}, std::byte{0x42}}}); // code set
    CHECK(a != device_designator{0x02, 0x03, {std::byte{0x41}, std::byte{0x42}}}); // type
    CHECK(a != device_designator{0x02, 0x01, {std::byte{0x41}}}); // identifier bytes
}
