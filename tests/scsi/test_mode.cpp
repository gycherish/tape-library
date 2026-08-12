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

TEST_CASE("parse_element_addresses reads the numbering a changer declares",
    "[scsi][mode]")
{
    // A real changer's page 1Dh: header with no block descriptor, then the page
    // (PS bit set over the code) with its four (first address, count) pairs and
    // two reserved bytes.
    const std::vector<std::byte> raw{
        std::byte{0x17}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x9D}, std::byte{0x12},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x01}, // transport 0, 1 of them
        std::byte{0x03}, std::byte{0xE8}, std::byte{0x00}, std::byte{0x14}, // storage 1000, 20
        std::byte{0x00}, std::byte{0x0A}, std::byte{0x00}, std::byte{0x04}, // import/export 10, 4
        std::byte{0x01}, std::byte{0xF4}, std::byte{0x00}, std::byte{0x04}, // data transfer 500, 4
        std::byte{0x00}, std::byte{0x00}};

    const auto addresses = tl::scsi::parse_element_addresses(raw);

    REQUIRE(addresses.valid);
    CHECK(addresses.first_transport == 0);
    CHECK(addresses.transport_count == 1);
    CHECK(addresses.first_storage == 1000);
    CHECK(addresses.storage_count == 20);
    CHECK(addresses.first_import_export == 10);
    CHECK(addresses.import_export_count == 4);
    CHECK(addresses.first_data_transfer == 500);
    CHECK(addresses.data_transfer_count == 4);
}

TEST_CASE("parse_element_addresses skips block descriptors and other pages",
    "[scsi][mode]")
{
    // header with an 8-byte block descriptor, then the compression page, then
    // page 1Dh: the walk has to step over both to find it.
    std::vector<std::byte> raw{
        std::byte{0x2B}, std::byte{0x00}, std::byte{0x00}, std::byte{0x08},
        std::byte{0x5A}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x0F}, std::byte{0x0E}};
    raw.resize(raw.size() + 14); // the compression page's body
    raw.insert(raw.end(), {std::byte{0x1D}, std::byte{0x12},
        std::byte{0x00}, std::byte{0x01}, std::byte{0x00}, std::byte{0x01},
        std::byte{0x10}, std::byte{0x00}, std::byte{0x00}, std::byte{0x08},
        std::byte{0x00}, std::byte{0x10}, std::byte{0x00}, std::byte{0x04},
        std::byte{0x01}, std::byte{0x00}, std::byte{0x00}, std::byte{0x03},
        std::byte{0x00}, std::byte{0x00}});

    const auto addresses = tl::scsi::parse_element_addresses(raw);

    REQUIRE(addresses.valid);
    CHECK(addresses.first_storage == 4096);
    CHECK(addresses.storage_count == 8);
    CHECK(addresses.first_data_transfer == 256);
    CHECK(addresses.data_transfer_count == 3);
}

TEST_CASE("parse_element_addresses reports nothing rather than a partial page",
    "[scsi][mode]")
{
    // No page 1Dh at all: a changer that will not say how it numbers.
    const std::vector<std::byte> none{
        std::byte{0x03}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
    CHECK_FALSE(tl::scsi::parse_element_addresses(none).valid);

    // The page is there but the reply stops inside it. A count without its
    // first address says nothing usable, so this is not read in part.
    const std::vector<std::byte> cut{
        std::byte{0x0B}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
        std::byte{0x1D}, std::byte{0x12},
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x01},
        std::byte{0x10}, std::byte{0x00}};
    CHECK_FALSE(tl::scsi::parse_element_addresses(cut).valid);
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
