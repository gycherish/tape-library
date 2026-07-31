#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/read_element_status.hpp"

namespace {

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
    out.push_back(std::byte{static_cast<std::uint8_t>(value >> 8)});
    out.push_back(std::byte{static_cast<std::uint8_t>(value & 0xFF)});
}

void append_u24(std::vector<std::byte>& out, std::uint32_t value) {
    out.push_back(std::byte{static_cast<std::uint8_t>((value >> 16) & 0xFF)});
    out.push_back(std::byte{static_cast<std::uint8_t>((value >> 8) & 0xFF)});
    out.push_back(std::byte{static_cast<std::uint8_t>(value & 0xFF)});
}

void append_zeros(std::vector<std::byte>& out, std::size_t count) {
    out.insert(out.end(), count, std::byte{0x00});
}

void append_ascii(std::vector<std::byte>& out, std::string_view text, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        const char c = i < text.size() ? text[i] : ' ';
        out.push_back(std::byte{static_cast<unsigned char>(c)});
    }
}

/// Element status data header (8 bytes): first element address, number of
/// elements available, then the byte count of the report available.
void append_data_header(std::vector<std::byte>& out, std::uint16_t first_address = 0,
    std::uint16_t elements_available = 0, std::uint32_t bytes_available = 0) {
    append_u16(out, first_address);
    append_u16(out, elements_available);
    append_zeros(out, 1);
    append_u24(out, bytes_available);
}

void append_page_header(std::vector<std::byte>& out, tl::scsi::element_type type, bool pvoltag,
    bool avoltag, std::uint16_t descriptor_length, std::uint32_t descriptor_data) {
    out.push_back(std::byte{static_cast<std::uint8_t>(type)});
    out.push_back(std::byte{static_cast<std::uint8_t>(
        (pvoltag ? std::uint8_t{0x80} : 0) | (avoltag ? std::uint8_t{0x40} : 0))});
    append_u16(out, descriptor_length);
    append_zeros(out, 1);
    append_u24(out, descriptor_data);
}

/// 12-byte common area (address + FULL flag) followed by a 36-byte primary
/// volume tag (first 32 bytes the barcode).
void append_tagged_descriptor(std::vector<std::byte>& out, std::uint16_t address, bool full,
    std::string_view barcode) {
    append_u16(out, address);
    out.push_back(std::byte{full ? std::uint8_t{0x01} : std::uint8_t{0x00}});
    append_zeros(out, 9);
    append_ascii(out, barcode, 32);
    append_zeros(out, 4);
}

/// A device identifier area: code set, identifier type, reserved, length, id.
void append_dvcid(std::vector<std::byte>& out, std::string_view id) {
    out.push_back(std::byte{0x02}); // code set: ASCII
    out.push_back(std::byte{0x00}); // identifier type
    out.push_back(std::byte{0x00}); // reserved
    out.push_back(std::byte{static_cast<std::uint8_t>(id.size())});
    append_ascii(out, id, id.size());
}

std::vector<std::byte> to_bytes(std::string_view text) {
    std::vector<std::byte> out;
    for (const char c : text) {
        out.push_back(std::byte{static_cast<unsigned char>(c)});
    }
    return out;
}

} // namespace

TEST_CASE("build_read_element_status encodes the CDB", "[scsi][element_status]")
{
    const auto cdb = tl::scsi::build_read_element_status(
        tl::scsi::element_type::all, 0, 1000, true, true, 16384);
    CHECK(cdb[0] == std::byte{0xB8}); // opcode
    CHECK(cdb[1] == std::byte{0x10}); // VOLTAG set, element type 0
    CHECK(cdb[4] == std::byte{0x03}); // element count high (1000 = 0x03E8)
    CHECK(cdb[5] == std::byte{0xE8});
    CHECK(cdb[6] == std::byte{0x01}); // DVCID set (byte 6 bit 0)
    CHECK(cdb[7] == std::byte{0x00}); // allocation length (16384 = 0x004000)
    CHECK(cdb[8] == std::byte{0x40});
    CHECK(cdb[9] == std::byte{0x00});
}

TEST_CASE("parse_element_status reads storage slots with barcodes",
    "[scsi][element_status]")
{
    std::vector<std::byte> raw;
    append_data_header(raw);
    append_page_header(raw, tl::scsi::element_type::storage, true, false, 48, 96);
    append_tagged_descriptor(raw, 1000, true, "E01001L8");
    append_tagged_descriptor(raw, 1001, false, "");

    const auto elements = tl::scsi::parse_element_status(raw);

    REQUIRE(elements.size() == 2);
    CHECK(elements[0].type == tl::scsi::element_type::storage);
    CHECK(elements[0].address == 1000);
    CHECK(elements[0].full);
    CHECK(elements[0].barcode == "E01001L8");
    CHECK_FALSE(elements[0].device_id.has_value());
    CHECK(elements[1].address == 1001);
    CHECK_FALSE(elements[1].full);
    CHECK(elements[1].barcode.empty());
}

TEST_CASE("parse_element_status reads a data-transfer element with DVCID",
    "[scsi][element_status]")
{
    std::vector<std::byte> raw;
    append_data_header(raw);
    // descriptor: 12 common + 36 volume tag + (4 + 8) DVCID = 60 bytes.
    append_page_header(raw, tl::scsi::element_type::data_transfer, true, false, 60, 60);
    append_tagged_descriptor(raw, 500, true, "E01001L8");
    append_dvcid(raw, "DRIVE_A1");

    const auto elements = tl::scsi::parse_element_status(raw);

    REQUIRE(elements.size() == 1);
    CHECK(elements[0].type == tl::scsi::element_type::data_transfer);
    CHECK(elements[0].address == 500);
    CHECK(elements[0].full);
    CHECK(elements[0].barcode == "E01001L8");
    REQUIRE(elements[0].device_id.has_value());
    CHECK(elements[0].device_id->code_set == 0x02); // ASCII
    CHECK(elements[0].device_id->designator_type == 0x00); // vendor specific
    CHECK(elements[0].device_id->id == to_bytes("DRIVE_A1"));
}

TEST_CASE("parse_element_status leaves device_id empty without DVCID",
    "[scsi][element_status]")
{
    std::vector<std::byte> raw;
    append_data_header(raw);
    append_page_header(raw, tl::scsi::element_type::data_transfer, false, false, 12, 12);
    append_u16(raw, 500);
    raw.push_back(std::byte{0x00}); // not full
    append_zeros(raw, 9);

    const auto elements = tl::scsi::parse_element_status(raw);
    REQUIRE(elements.size() == 1);
    CHECK(elements[0].address == 500);
    CHECK_FALSE(elements[0].device_id.has_value());
    CHECK(elements[0].barcode.empty());
}

TEST_CASE("parse_element_status rejects a short buffer and stops at truncation",
    "[scsi][element_status]")
{
    CHECK(tl::scsi::parse_element_status(std::vector<std::byte>(4, std::byte{0x00})).empty());

    std::vector<std::byte> raw;
    append_data_header(raw);
    append_page_header(raw, tl::scsi::element_type::storage, true, false, 48, 96);
    append_tagged_descriptor(raw, 1000, true, "E01001L8"); // only one of the two
    const auto elements = tl::scsi::parse_element_status(raw);
    REQUIRE(elements.size() == 1);
    CHECK(elements[0].address == 1000);
}

TEST_CASE("parse_element_status_report exposes the report's true size",
    "[scsi][element_status]")
{
    CHECK_FALSE(tl::scsi::parse_element_status_report(
        std::vector<std::byte>(4, std::byte{0x00})).valid);

    // A buffer that carried one descriptor while the device has 400 elements and
    // 20800 bytes to give. Pages come out in element-type order with the drives
    // last, so a caller that stopped here would report a library with no drives:
    // the header is the only thing that says the transfer came up short.
    std::vector<std::byte> raw;
    append_data_header(raw, 1000, 400, 20800);
    append_page_header(raw, tl::scsi::element_type::storage, true, false, 48, 19200);
    append_tagged_descriptor(raw, 1000, true, "E01001L8");

    const auto report = tl::scsi::parse_element_status_report(raw);
    REQUIRE(report.valid);
    CHECK(report.first_address == 1000);
    CHECK(report.elements_available == 400);
    CHECK(report.bytes_available == 20800);
    // What the next allocation length has to be to take the whole report.
    CHECK(tl::scsi::element_status_header_length + report.bytes_available > raw.size());
}
