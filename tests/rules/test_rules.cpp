#include <cstdint>
#include <catch2/catch_test_macros.hpp>

#include "../../src/rules/rules.hpp"
#include "../../src/rules/tables.hpp"

using tl::tape_family;
using tl::tape_generation;

namespace {
constexpr tape_generation lto(std::uint8_t n) { return {tape_family::lto, n}; }
} // namespace

TEST_CASE("rules infer LTO generation from barcode suffix", "[rules]")
{
    CHECK(tl::rules::infer_tape_from_barcode("E01001L1").generation == lto(1));
    CHECK(tl::rules::infer_tape_from_barcode("E01001L8").generation == lto(8));
    CHECK(tl::rules::infer_tape_from_barcode("E01001LA").generation == lto(10));
    CHECK(tl::rules::infer_tape_from_barcode("E01001M8").generation == lto(8));
    CHECK(tl::rules::infer_tape_from_barcode("E01001la").generation == lto(10));
}

TEST_CASE("infer_tape_from_barcode yields unknown for an unrecognized suffix", "[rules]")
{
    const auto tape = tl::rules::infer_tape_from_barcode("G03011ZZ");
    CHECK(tape.generation.family == tape_family::unknown);
    CHECK(tape.type == tl::tape_type::data);
}

TEST_CASE("rule tables do not expose empty match keys", "[rules]")
{
    for (const auto& rule : tl::rules::all_barcode_prefix_rules()) {
        CHECK_FALSE(rule.prefix.empty());
    }
    for (const auto& rule : tl::rules::all_barcode_suffix_rules()) {
        CHECK_FALSE(rule.suffix.empty());
    }
    for (const auto& rule : tl::rules::all_drive_product_rules()) {
        CHECK_FALSE(rule.vendor_contains.empty());
        CHECK_FALSE(rule.product_token.empty());
    }
    for (const auto& rule : tl::rules::all_density_rules()) {
        CHECK(rule.code != 0);
    }
}

TEST_CASE("rules mark WORM barcode suffixes", "[rules]")
{
    const auto lto3_worm = tl::rules::infer_tape_from_barcode("E01001LT");
    CHECK(lto3_worm.generation == lto(3));
    CHECK(lto3_worm.is_worm);

    const auto lto10_worm = tl::rules::infer_tape_from_barcode("E01001LH");
    CHECK(lto10_worm.generation == lto(10));
    CHECK(lto10_worm.is_worm);

    const auto data = tl::rules::infer_tape_from_barcode("E01001L8");
    CHECK_FALSE(data.is_worm);
}

TEST_CASE("rules identify cleaning barcodes", "[rules]")
{
    const auto cleaning = tl::rules::infer_tape_from_barcode("CLNU01L7");
    CHECK(cleaning.type == tl::tape_type::clean);
    CHECK_FALSE(cleaning.is_worm);

    const auto data = tl::rules::infer_tape_from_barcode("E01001L7");
    CHECK(data.type == tl::tape_type::data);
}

TEST_CASE("rules infer IBM LTO drive generation from product strings", "[rules]")
{
    using tl::rules::infer_drive_generation_from_product;

    CHECK(infer_drive_generation_from_product("IBM", "ULT3580-TD7") == lto(7));
    CHECK(infer_drive_generation_from_product("IBM", "ULTRIUM-TD9") == lto(9));
    CHECK(infer_drive_generation_from_product("ibm", "ult3580-td8") == lto(8));
    CHECK(infer_drive_generation_from_product("IBM", "ULT3580-TD10") == lto(10));
    CHECK(infer_drive_generation_from_product("IBM", "ULT3580-TD 8").family == tape_family::unknown);
    CHECK(infer_drive_generation_from_product("IBM", "LTO-10").family == tape_family::unknown);
    CHECK(infer_drive_generation_from_product("ACME", "ULT3580-TD7").family == tape_family::unknown);
}

TEST_CASE("density_to_generation maps LTO density codes", "[rules]")
{
    CHECK(tl::rules::density_to_generation(0x46) == lto(4));
    CHECK(tl::rules::density_to_generation(0x60) == lto(9));
    CHECK(tl::rules::density_to_generation(0x5D) == lto(8)); // M8
    CHECK(tl::rules::density_to_generation(0x00).family == tape_family::unknown);
}

TEST_CASE("tape_generation_name renders LTO generations", "[rules]")
{
    CHECK(tl::tape_generation_name(lto(8)) == "LTO-8");
    CHECK(tl::tape_generation_name(lto(10)) == "LTO-10");
    CHECK(tl::tape_generation_name(lto(0)) == "LTO");
    CHECK(tl::tape_generation_name({}) == "unknown");
}

TEST_CASE("from_tape_generation_name parses canonical generation names", "[rules]")
{
    CHECK(tl::from_tape_generation_name("unknown") == tape_generation{});
    CHECK(tl::from_tape_generation_name("LTO") == lto(0));
    for (unsigned int number = 1; number <= 10; ++number) {
        const auto generation = lto(static_cast<std::uint8_t>(number));
        CHECK(tl::from_tape_generation_name(tl::tape_generation_name(generation)) == generation);
    }
}

TEST_CASE("from_tape_generation_name rejects noncanonical names", "[rules]")
{
    CHECK(tl::from_tape_generation_name("") == tape_generation{});
    CHECK(tl::from_tape_generation_name("lto-8") == tape_generation{});
    CHECK(tl::from_tape_generation_name("LTO-0") == tape_generation{});
    CHECK(tl::from_tape_generation_name("LTO-01") == tape_generation{});
    CHECK(tl::from_tape_generation_name("LTO-11") == tape_generation{});
    CHECK(tl::from_tape_generation_name("LTO-8x") == tape_generation{});
}
