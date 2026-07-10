#include <cstdlib>
#include <filesystem>
#include <catch2/catch_test_macros.hpp>
#include "tl/changer.hpp"

// The changer layer performs real SMC I/O, so it is exercised by mhvtl
// integration tests. Opening reads the element geometry (a harmless query);
// move round-trips are covered by the end-to-end tests.
TEST_CASE("changer opens a real device", "[changer][.integration]")
{
    const char* node = std::getenv("TL_TEST_SG_CHANGER");
    if (node == nullptr) {
        SKIP("set TL_TEST_SG_CHANGER to a changer sg node (e.g. /dev/sg3) to run");
    }

    auto c = tl::changer::open(std::filesystem::path{node});
    REQUIRE(c.has_value());
}
