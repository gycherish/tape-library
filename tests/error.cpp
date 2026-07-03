#include <catch2/catch_test_macros.hpp>
#include "tl/error.hpp"

TEST_CASE("error_code is a std error code with the tl category", "[error]")
{
    std::error_code ec = tl::error_code::unknown;
    CHECK(ec.category() == tl::error_category());
    CHECK(ec == tl::error_code::unknown);
}

TEST_CASE("result carries either value or the unified code", "[error]")
{
    tl::result<int> ok{42};
    REQUIRE(ok.has_value());
    CHECK(*ok == 42);

    tl::result<int> bad{std::unexpected(tl::make_error_code(tl::error_code::unknown))};
    REQUIRE(!bad.has_value());
    CHECK(bad.error() == tl::error_code::unknown);
}
