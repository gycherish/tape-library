#include <catch2/catch_test_macros.hpp>
#include "tl/error.hpp"

TEST_CASE("error_code is a std error code with the tl category", "[error]")
{
    std::error_code ec = tl::error_code::success;
    CHECK(ec.category() == tl::error_category());
    CHECK(ec == tl::error_code::success);
}

TEST_CASE("result carries either a value or an error", "[error]")
{
    tl::result<int> ok{42};
    REQUIRE(ok.has_value());
    CHECK(*ok == 42);

    // tl::result stores a std::error_code, so it carries codes from any
    // category; a stdlib code stands in until the library defines its own.
    tl::result<int> bad{std::unexpected(std::make_error_code(std::errc::io_error))};
    REQUIRE(!bad.has_value());
    CHECK(bad.error() == std::errc::io_error);
}
