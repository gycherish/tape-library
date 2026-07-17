#include <cstddef>
#include <cstdint>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/report_density_support.hpp"

TEST_CASE("build_report_density_support encodes the CDB", "[scsi][density]")
{
    const auto cdb = tl::scsi::build_report_density_support(1024);
    CHECK(cdb[0] == std::byte{0x44});
    CHECK(cdb[7] == std::byte{0x04}); // allocation length 1024 = 0x0400
    CHECK(cdb[8] == std::byte{0x00});
}

TEST_CASE("parse_density_support reads codes and the WRTOK bit", "[scsi][density]")
{
    // Header + two 52-byte density blocks: 0x5E writable, 0x5C read-only.
    std::vector<std::byte> raw(4 + 52 * 2, std::byte{0x00});
    raw[0] = std::byte{0x00}; // available length = 2 (reserved) + 104 (blocks) = 106
    raw[1] = std::byte{0x6A};
    raw[4] = std::byte{0x5E}; // block 1 primary density code
    raw[6] = std::byte{0x80}; // WRTOK set
    raw[4 + 52] = std::byte{0x5C}; // block 2 primary density code
    raw[6 + 52] = std::byte{0x00}; // WRTOK clear

    const auto densities = tl::scsi::parse_density_support(raw);

    REQUIRE(densities.size() == 2);
    CHECK(densities[0].code == 0x5E);
    CHECK(densities[0].writable);
    CHECK(densities[1].code == 0x5C);
    CHECK_FALSE(densities[1].writable);
}

TEST_CASE("parse_density_support rejects a short buffer", "[scsi][density]")
{
    CHECK(tl::scsi::parse_density_support(std::vector<std::byte>(3, std::byte{0x00})).empty());
}
