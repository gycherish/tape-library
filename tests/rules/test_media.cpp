#include <cstdint>
#include <catch2/catch_test_macros.hpp>

#include "../../src/rules/media.hpp"

using tl::tape_family;
using tl::tape_generation;

namespace {
constexpr tape_generation lto(std::uint8_t n) { return {tape_family::lto, n}; }
constexpr tape_generation t10000(std::uint8_t n) { return {tape_family::t10000, n}; }
} // namespace

TEST_CASE("media rules infer LTO generation from barcode suffix", "[rules][media]")
{
    CHECK(tl::rules::infer_tape_from_barcode("E01001L1").generation == lto(1));
    CHECK(tl::rules::infer_tape_from_barcode("E01001L8").generation == lto(8));
    CHECK(tl::rules::infer_tape_from_barcode("E01001LA").generation == lto(10));
    CHECK(tl::rules::infer_tape_from_barcode("E01001M8").generation == lto(8));
    CHECK(tl::rules::infer_tape_from_barcode("E01001la").generation == lto(10));
}

TEST_CASE("media rules infer T10000 family from barcode suffix", "[rules][media]")
{
    const auto tape = tl::rules::infer_tape_from_barcode("G03011TA");
    CHECK(tape.generation.family == tape_family::t10000);
    CHECK(tape.generation.number == 0); // barcode carries the family, not the generation
    CHECK(tape.type == tl::tape_type::data);

    // A T10000 cleaning cartridge is still classified as cleaning.
    CHECK(tl::rules::infer_tape_from_barcode("CLN303TA").type == tl::tape_type::clean);
}

TEST_CASE("media rule providers do not expose empty match keys", "[rules][media]")
{
    for (const auto& rule : tl::rules::lto_barcode_prefix_rules()) {
        CHECK_FALSE(rule.prefix.empty());
    }
    for (const auto& rule : tl::rules::lto_barcode_suffix_rules()) {
        CHECK_FALSE(rule.suffix.empty());
    }
    for (const auto& rule : tl::rules::t10000_barcode_suffix_rules()) {
        CHECK_FALSE(rule.suffix.empty());
    }
    for (const auto& rule : tl::rules::ibm_drive_product_rules()) {
        CHECK_FALSE(rule.vendor_contains.empty());
        CHECK_FALSE(rule.product_token.empty());
    }
    for (const auto& rule : tl::rules::t10000_drive_product_rules()) {
        CHECK_FALSE(rule.vendor_contains.empty());
        CHECK_FALSE(rule.product_token.empty());
    }
}

TEST_CASE("media rules mark WORM barcode suffixes", "[rules][media]")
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

TEST_CASE("media rules identify cleaning barcodes", "[rules][media]")
{
    const auto cleaning = tl::rules::infer_tape_from_barcode("CLNU01L7");
    CHECK(cleaning.type == tl::tape_type::clean);
    CHECK_FALSE(cleaning.is_worm);

    const auto data = tl::rules::infer_tape_from_barcode("E01001L7");
    CHECK(data.type == tl::tape_type::data);
}

TEST_CASE("media rules infer drive generation from product strings", "[rules][media]")
{
    using tl::rules::infer_drive_generation_from_product;

    // IBM LTO drives.
    CHECK(infer_drive_generation_from_product("IBM", "ULT3580-TD7") == lto(7));
    CHECK(infer_drive_generation_from_product("IBM", "ULTRIUM-TD9") == lto(9));
    CHECK(infer_drive_generation_from_product("ibm", "ult3580-td8") == lto(8));
    CHECK(infer_drive_generation_from_product("IBM", "ULT3580-TD10") == lto(10));
    CHECK(infer_drive_generation_from_product("IBM", "ULT3580-TD 8").family == tape_family::unknown);
    CHECK(infer_drive_generation_from_product("IBM", "LTO-10").family == tape_family::unknown);
    CHECK(infer_drive_generation_from_product("ACME", "ULT3580-TD7").family == tape_family::unknown);

    // StorageTek T10000 drives.
    CHECK(infer_drive_generation_from_product("STK", "T10000B") == t10000(2));
    CHECK(infer_drive_generation_from_product("STK", "T10000D") == t10000(4));
    CHECK(infer_drive_generation_from_product("IBM", "T10000B").family == tape_family::unknown);
}

TEST_CASE("density_to_generation maps T10-registered density codes", "[rules][media]")
{
    // LTO codes.
    CHECK(tl::rules::density_to_generation(0x46) == lto(4));
    CHECK(tl::rules::density_to_generation(0x60) == lto(9));
    CHECK(tl::rules::density_to_generation(0x5D) == lto(8)); // M8

    // T10000 codes sit in the gap between LTO-4 (0x46) and LTO-5 (0x58); they
    // must classify as T10000, not collide with an LTO generation.
    CHECK(tl::rules::density_to_generation(0x4A) == t10000(1));
    CHECK(tl::rules::density_to_generation(0x4B) == t10000(2));
    CHECK(tl::rules::density_to_generation(0x4A).family == tape_family::t10000);

    // Unassigned codes are unknown.
    CHECK(tl::rules::density_to_generation(0x00).family == tape_family::unknown);
    CHECK(tl::rules::density_to_generation(0x48).family == tape_family::unknown);
}

TEST_CASE("tape_generation_name renders each family", "[rules][media]")
{
    CHECK(tl::tape_generation_name(lto(8)) == "LTO-8");
    CHECK(tl::tape_generation_name(lto(10)) == "LTO-10");
    CHECK(tl::tape_generation_name(lto(0)) == "LTO");
    CHECK(tl::tape_generation_name(t10000(2)) == "T10000B");
    CHECK(tl::tape_generation_name(t10000(0)) == "T10000");
    CHECK(tl::tape_generation_name({}) == "unknown");
}
