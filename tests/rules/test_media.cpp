#include <catch2/catch_test_macros.hpp>

#include "../../src/rules/media.hpp"

TEST_CASE("media rules infer tape generation from LTO barcode suffix",
    "[rules][media]")
{
    CHECK(tl::rules::infer_tape_from_barcode("E01001L1").supported_lto == tl::lto_gen::lto1);
    CHECK(tl::rules::infer_tape_from_barcode("E01001L8").supported_lto == tl::lto_gen::lto8);
    CHECK(tl::rules::infer_tape_from_barcode("E01001LA").supported_lto == tl::lto_gen::lto10);
    CHECK(tl::rules::infer_tape_from_barcode("E01001M8").supported_lto == tl::lto_gen::lto8);
    CHECK(tl::rules::infer_tape_from_barcode("E01001la").supported_lto == tl::lto_gen::lto10);
}

TEST_CASE("media rule providers do not expose empty match keys",
    "[rules][media]")
{
    for (const auto& rule : tl::rules::lto_barcode_prefix_rules()) {
        CHECK_FALSE(rule.prefix.empty());
    }
    for (const auto& rule : tl::rules::lto_barcode_suffix_rules()) {
        CHECK_FALSE(rule.suffix.empty());
    }
    for (const auto& rule : tl::rules::ibm_drive_product_rules()) {
        CHECK_FALSE(rule.vendor_contains.empty());
        CHECK_FALSE(rule.product_token.empty());
    }
}

TEST_CASE("media rules mark WORM barcode suffixes",
    "[rules][media]")
{
    const auto lto3_worm = tl::rules::infer_tape_from_barcode("E01001LT");
    CHECK(lto3_worm.supported_lto == tl::lto_gen::lto3);
    CHECK(lto3_worm.is_worm);

    const auto lto10_worm = tl::rules::infer_tape_from_barcode("E01001LH");
    CHECK(lto10_worm.supported_lto == tl::lto_gen::lto10);
    CHECK(lto10_worm.is_worm);

    const auto data = tl::rules::infer_tape_from_barcode("E01001L8");
    CHECK_FALSE(data.is_worm);
}

TEST_CASE("media rules identify cleaning barcodes",
    "[rules][media]")
{
    const auto cleaning = tl::rules::infer_tape_from_barcode("CLNU01L7");
    CHECK(cleaning.type == tl::tape_type::clean);
    CHECK_FALSE(cleaning.is_worm);

    const auto data = tl::rules::infer_tape_from_barcode("E01001L7");
    CHECK(data.type == tl::tape_type::data);
}

TEST_CASE("media rules infer IBM drive generation from product strings",
    "[rules][media]")
{
    CHECK(tl::rules::infer_drive_lto_from_product("IBM", "ULT3580-TD7") == tl::lto_gen::lto7);
    CHECK(tl::rules::infer_drive_lto_from_product("IBM", "ULTRIUM-TD9") == tl::lto_gen::lto9);
    CHECK(tl::rules::infer_drive_lto_from_product("ibm", "ult3580-td8") == tl::lto_gen::lto8);
    CHECK(tl::rules::infer_drive_lto_from_product("IBM", "ULT3580-TD10") == tl::lto_gen::lto10);
    CHECK(tl::rules::infer_drive_lto_from_product("IBM", "ULT3580-TD 8") == tl::lto_gen::unknown);
    CHECK(tl::rules::infer_drive_lto_from_product("IBM", "ULT3580-TD10") != tl::lto_gen::lto1);
    CHECK(tl::rules::infer_drive_lto_from_product("IBM", "LTO-10") == tl::lto_gen::unknown);
    CHECK(tl::rules::infer_drive_lto_from_product("ACME", "ULT3580-TD7") == tl::lto_gen::unknown);
    CHECK(tl::rules::infer_drive_lto_from_product("HUAWEI", "ULT3580-TD7") == tl::lto_gen::unknown);
}
