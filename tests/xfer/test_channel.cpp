#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <catch2/catch_test_macros.hpp>
#include "tl/xfer/channel.hpp"

// The channel implementation is platform-specific and exercised end-to-end by
// the mhvtl integration tests. The value-type cases below pin the public shape
// so the header keeps compiling; the tagged integration case drives a real
// device when one is provided.

TEST_CASE("command defaults describe an empty no-data exchange", "[xfer][channel]")
{
    const tl::xfer::command cmd{};
    CHECK(cmd.cdb.empty());
    CHECK(cmd.direction == tl::xfer::data_direction::none);
    CHECK(cmd.data.empty());
    CHECK(cmd.timeout == std::chrono::milliseconds{0});
}

TEST_CASE("response defaults describe a GOOD result with no sense", "[xfer][channel]")
{
    const tl::xfer::response resp{};
    CHECK(resp.status == 0);
    CHECK(resp.transferred == 0);
    CHECK(resp.sense.empty());
}

// Hidden by the leading-dot tag: excluded from the default run, opt in with the
// [.integration] tag on a host wired to a real (or mhvtl) sg device.
TEST_CASE("channel delivers TEST UNIT READY to a real device",
    "[xfer][channel][.integration]")
{
    const char* device = std::getenv("TL_TEST_SG_DEVICE");
    if (device == nullptr) {
        SKIP("set TL_TEST_SG_DEVICE to an sg device node (e.g. /dev/sg0) to run");
    }

    auto opened = tl::xfer::channel::open(device);
    REQUIRE(opened.has_value());

    const std::array<std::byte, 6> test_unit_ready{}; // 6-byte all-zero CDB
    tl::xfer::command cmd{
        .cdb = test_unit_ready,
        .direction = tl::xfer::data_direction::none,
        .data = {},
        .timeout = std::chrono::seconds{10},
    };

    // The command must be delivered; GOOD or CHECK CONDITION are both normal
    // outcomes, so we only assert the exchange itself completed.
    const auto result = opened->execute(cmd);
    REQUIRE(result.has_value());
}
