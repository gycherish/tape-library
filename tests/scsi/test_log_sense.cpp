#include <cstddef>
#include <cstdint>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "tl/scsi/log_sense.hpp"

TEST_CASE("build_log_sense encodes the CDB with cumulative page control", "[scsi][capacity]")
{
    const auto cdb = tl::scsi::build_log_sense(tl::scsi::log_page_tape_capacity, 64);
    CHECK(cdb[0] == std::byte{0x4D});
    CHECK(cdb[2] == std::byte{0x71}); // PC=01b (0x40) | page 0x31
    CHECK(cdb[7] == std::byte{0x00}); // allocation length 64
    CHECK(cdb[8] == std::byte{0x40});
}

TEST_CASE("parse_tape_capacity reads maximum and remaining in bytes", "[scsi][capacity]")
{
    // Page 0x31 with parameter 0x0001 (remaining 100 MiB) and 0x0003 (max 1000 MiB).
    const std::vector<std::byte> raw{
        std::byte{0x31}, std::byte{0x00}, std::byte{0x00}, std::byte{0x10}, // page, subpage, length 16
        std::byte{0x00}, std::byte{0x01}, std::byte{0xC0}, std::byte{0x04}, // remaining param
        std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x64}, // 100
        std::byte{0x00}, std::byte{0x03}, std::byte{0xC0}, std::byte{0x04}, // maximum param
        std::byte{0x00}, std::byte{0x00}, std::byte{0x03}, std::byte{0xE8}}; // 1000

    const auto cap = tl::scsi::parse_tape_capacity(raw);

    REQUIRE(cap.has_value());
    CHECK(cap->max_bytes == 1000ULL * 1024 * 1024);
    CHECK(cap->remaining_bytes == 100ULL * 1024 * 1024);
}

TEST_CASE("parse_tape_capacity rejects a wrong or short page", "[scsi][capacity]")
{
    CHECK_FALSE(tl::scsi::parse_tape_capacity(std::vector<std::byte>(3, std::byte{0x00})).has_value());

    const std::vector<std::byte> wrong_page{
        std::byte{0x30}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
    CHECK_FALSE(tl::scsi::parse_tape_capacity(wrong_page).has_value());
}
