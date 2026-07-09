#include <cstdlib>
#include <filesystem>
#include <catch2/catch_test_macros.hpp>
#include "tl/drive.hpp"
#include "tl/types.hpp"

// The drive layer performs real SSC I/O, so it is exercised by mhvtl integration
// tests. This one probes a drive with queries that work whether or not a tape is
// loaded; the full write/read-back round-trip is covered by the end-to-end tests.
TEST_CASE("drive opens and probes a real device", "[drive][.integration]")
{
    const char* node = std::getenv("TL_TEST_SG_DEVICE");
    if (node == nullptr) {
        SKIP("set TL_TEST_SG_DEVICE to a drive sg node (e.g. /dev/sg4) to run");
    }

    auto d = tl::drive::open(std::filesystem::path{node}, tl::invalid_number);
    REQUIRE(d.has_value());
    CHECK(d->get_number() == tl::invalid_number);
    CHECK(d->get_block_size().has_value());
    CHECK(d->is_write_protected().has_value());
}
