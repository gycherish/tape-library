#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/sense.hpp"

namespace {

/// Build a byte buffer from raw octet values for feeding parse_sense.
std::vector<std::byte> sense_bytes(std::initializer_list<std::uint8_t> octets) {
    std::vector<std::byte> out;
    out.reserve(octets.size());
    for (std::uint8_t octet : octets) {
        out.push_back(std::byte{octet});
    }
    return out;
}

} // namespace

TEST_CASE("fixed-format sense yields key, asc and ascq", "[scsi][sense]")
{
    // NOT READY / medium not present (ASC 0x3A).
    const auto raw = sense_bytes({0x70, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x0A,
        0x00, 0x00, 0x00, 0x00, 0x3A, 0x00, 0x00, 0x00, 0x00, 0x00});
    const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);

    REQUIRE(sense.valid);
    CHECK(sense.response_code == 0x70);
    CHECK(sense.key == tl::scsi::sense_key::not_ready);
    CHECK(sense.asc == 0x3A);
    CHECK(sense.ascq == 0x00);
    CHECK_FALSE(sense.filemark);
    CHECK_FALSE(sense.eom);
    CHECK_FALSE(sense.ili);
    CHECK_FALSE(sense.eod);
    CHECK(sense.information == 0);
}

TEST_CASE("fixed-format sense decodes filemark, ili and big-endian information",
    "[scsi][sense]")
{
    // NO SENSE with FILEMARK+ILI set, residual 5 in the INFORMATION field,
    // ASC/ASCQ 0x00/0x01 (filemark detected).
    const auto raw = sense_bytes({0x70, 0x00, 0xA0, 0x00, 0x00, 0x00, 0x05, 0x0A,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00});
    const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);

    REQUIRE(sense.valid);
    CHECK(sense.key == tl::scsi::sense_key::no_sense);
    CHECK(sense.filemark);
    CHECK(sense.ili);
    CHECK_FALSE(sense.eom);
    CHECK(sense.information == 5);
    CHECK(sense.asc == 0x00);
    CHECK(sense.ascq == 0x01);
    CHECK_FALSE(sense.eod);
}

TEST_CASE("fixed-format sense reports end-of-medium", "[scsi][sense]")
{
    const auto raw = sense_bytes({0x70, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x0A,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00});
    const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);

    REQUIRE(sense.valid);
    CHECK(sense.eom);
    CHECK_FALSE(sense.filemark);
    CHECK_FALSE(sense.information_valid);
}

TEST_CASE("fixed-format sense reports whether INFORMATION is valid", "[scsi][sense]")
{
    // A write in the early-warning zone as a FalconStor VTL answers it: VALID set, NO SENSE, EOM,
    // ASC/ASCQ 00/02, INFORMATION 0 -- nothing of the block was left unwritten.
    const auto warning = sense_bytes({0xF0, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x16,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00});
    const tl::scsi::sense_data at_warning = tl::scsi::parse_sense(warning);
    REQUIRE(at_warning.valid);
    CHECK(at_warning.response_code == 0x70);
    CHECK(at_warning.eom);
    CHECK(at_warning.information_valid);
    CHECK(at_warning.information == 0);

    // The write past the end: VOLUME OVERFLOW, VALID set, one block left unwritten.
    const auto overflow = sense_bytes({0xF0, 0x00, 0x4D, 0x00, 0x00, 0x00, 0x01, 0x16,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00});
    const tl::scsi::sense_data at_overflow = tl::scsi::parse_sense(overflow);
    REQUIRE(at_overflow.valid);
    CHECK(at_overflow.key == tl::scsi::sense_key::volume_overflow);
    CHECK(at_overflow.information_valid);
    CHECK(at_overflow.information == 1);
}

TEST_CASE("end-of-data is inferred from blank check and from ASC/ASCQ 00/05",
    "[scsi][sense]")
{
    SECTION("blank check sense key") {
        const auto raw = sense_bytes({0x70, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00,
            0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
        const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);
        REQUIRE(sense.valid);
        CHECK(sense.key == tl::scsi::sense_key::blank_check);
        CHECK(sense.eod);
    }

    SECTION("no sense with end-of-data ASC/ASCQ") {
        const auto raw = sense_bytes({0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00});
        const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);
        REQUIRE(sense.valid);
        CHECK(sense.key == tl::scsi::sense_key::no_sense);
        CHECK(sense.eod);
    }
}

TEST_CASE("descriptor-format sense yields key, asc and ascq", "[scsi][sense]")
{
    // NOT READY / medium not present, no descriptors.
    const auto raw = sense_bytes({0x72, 0x02, 0x3A, 0x00, 0x00, 0x00, 0x00, 0x00});
    const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);

    REQUIRE(sense.valid);
    CHECK(sense.response_code == 0x72);
    CHECK(sense.key == tl::scsi::sense_key::not_ready);
    CHECK(sense.asc == 0x3A);
    CHECK(sense.ascq == 0x00);
    CHECK_FALSE(sense.filemark);
}

TEST_CASE("descriptor-format sense decodes the stream commands descriptor",
    "[scsi][sense]")
{
    // NO SENSE, ASC/ASCQ 0x00/0x01, plus a stream descriptor with FILEMARK set.
    const auto raw = sense_bytes({0x72, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x04,
        0x04, 0x02, 0x80, 0x00});
    const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);

    REQUIRE(sense.valid);
    CHECK(sense.key == tl::scsi::sense_key::no_sense);
    CHECK(sense.ascq == 0x01);
    CHECK(sense.filemark);
    CHECK_FALSE(sense.eom);
    CHECK_FALSE(sense.ili);
}

TEST_CASE("descriptor-format sense decodes the information descriptor",
    "[scsi][sense]")
{
    // MEDIUM ERROR with an information descriptor carrying residual 0x1234.
    const auto raw = sense_bytes({0x72, 0x03, 0x11, 0x00, 0x00, 0x00, 0x00, 0x0C,
        0x00, 0x0A, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34});
    const tl::scsi::sense_data sense = tl::scsi::parse_sense(raw);

    REQUIRE(sense.valid);
    CHECK(sense.key == tl::scsi::sense_key::medium_error);
    CHECK(sense.asc == 0x11);
    CHECK(sense.information == 0x1234);
    CHECK(sense.information_valid);

    // The same descriptor with its VALID bit clear.
    const auto unset = sense_bytes({0x72, 0x03, 0x11, 0x00, 0x00, 0x00, 0x00, 0x0C,
        0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34});
    CHECK_FALSE(tl::scsi::parse_sense(unset).information_valid);
}

TEST_CASE("malformed sense buffers are rejected", "[scsi][sense]")
{
    SECTION("empty buffer") {
        CHECK_FALSE(tl::scsi::parse_sense({}).valid);
    }

    SECTION("truncated fixed-format buffer") {
        const auto raw = sense_bytes({0x70, 0x00, 0x02});
        CHECK_FALSE(tl::scsi::parse_sense(raw).valid);
    }

    SECTION("unrecognised response code") {
        const auto raw = sense_bytes({0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
            0x0A, 0x00, 0x00, 0x00, 0x00, 0x3A, 0x00});
        CHECK_FALSE(tl::scsi::parse_sense(raw).valid);
    }
}
