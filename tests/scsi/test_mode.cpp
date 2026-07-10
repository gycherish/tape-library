#include <cstddef>
#include <cstdint>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/mode.hpp"

TEST_CASE("build_mode_sense and build_mode_select encode their CDBs",
    "[scsi][mode]")
{
    const auto sense = tl::scsi::build_mode_sense(0x3F, 64);
    CHECK(sense[0] == std::byte{0x1A});
    CHECK(sense[2] == std::byte{0x3F}); // all pages
    CHECK(sense[4] == std::byte{0x40}); // allocation length 64

    const auto select = tl::scsi::build_mode_select(12);
    CHECK(select[0] == std::byte{0x15});
    CHECK(select[1] == std::byte{0x10}); // PF set
    CHECK(select[4] == std::byte{0x0C}); // parameter length 12
}

TEST_CASE("parse_mode_parameters reads WP, density and block length",
    "[scsi][mode]")
{
    // header: data length, medium type, device-specific (WP set), bdl=8; then
    // an 8-byte block descriptor with density 0x5A and block length 65536.
    const std::vector<std::byte> raw{
        std::byte{0x0B}, std::byte{0x00}, std::byte{0x80}, std::byte{0x08},
        std::byte{0x5A}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x01}, std::byte{0x00}, std::byte{0x00}};

    const tl::scsi::mode_parameters params = tl::scsi::parse_mode_parameters(raw);

    REQUIRE(params.valid);
    CHECK(params.write_protected);
    CHECK(params.density_code == 0x5A);
    CHECK(params.block_length == 65536); // 0x010000
}

TEST_CASE("parse_mode_parameters handles a missing block descriptor",
    "[scsi][mode]")
{
    const std::vector<std::byte> raw{
        std::byte{0x03}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
    const tl::scsi::mode_parameters params = tl::scsi::parse_mode_parameters(raw);
    REQUIRE(params.valid);
    CHECK_FALSE(params.write_protected);
    CHECK(params.block_length == 0); // variable / unknown
}

TEST_CASE("build_block_length_parameters sets the block descriptor length",
    "[scsi][mode]")
{
    const auto params = tl::scsi::build_block_length_parameters(0x5E, 0); // variable
    CHECK(params[3] == std::byte{0x08}); // block descriptor length
    CHECK(params[4] == std::byte{0x5E}); // density carried back unchanged
    CHECK(params[9] == std::byte{0x00}); // block length = 0
    CHECK(params[10] == std::byte{0x00});
    CHECK(params[11] == std::byte{0x00});

    const auto fixed = tl::scsi::build_block_length_parameters(0x5E, 1024);
    CHECK(fixed[4] == std::byte{0x5E}); // density preserved when changing block length
    CHECK(fixed[9] == std::byte{0x00}); // 1024 = 0x000400
    CHECK(fixed[10] == std::byte{0x04});
    CHECK(fixed[11] == std::byte{0x00});
}

TEST_CASE("compression page round-trips through build and parse", "[scsi][mode]")
{
    const auto on = tl::scsi::build_compression_parameters(true);
    CHECK(on[4] == std::byte{0x0F}); // page code
    CHECK(on[5] == std::byte{0x0E}); // page length
    CHECK(on[6] == std::byte{0x80}); // DCE set

    const auto off = tl::scsi::build_compression_parameters(false);
    CHECK(off[6] == std::byte{0x00}); // DCE clear

    // A MODE SENSE buffer: header (no block descriptor) + compression page with DCE.
    const std::vector<std::byte> sense{
        std::byte{0x13}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x0F}, std::byte{0x0E}, std::byte{0x80}, std::byte{0x80},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
    CHECK(tl::scsi::parse_compression_enabled(sense));

    const std::vector<std::byte> no_page{
        std::byte{0x03}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
    CHECK_FALSE(tl::scsi::parse_compression_enabled(no_page));
}
