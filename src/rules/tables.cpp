#include "tables.hpp"

#include <array>
#include <span>

namespace tl::rules {
namespace {

// Rule data for every tape family, grouped by category. To add a family, add a
// tape_family enumerator and append its rows to the sections below (with a
// sourced comment). No engine or header changes are needed.

// --- barcode prefixes (label class; family-agnostic) ---
inline constexpr std::array barcode_prefixes{
    barcode_prefix_rule{.prefix = "CLN", .type = tape_type::clean},
};

// --- barcode suffixes (media identifier) ---
inline constexpr std::array barcode_suffixes{
    // LTO. Source: IBM LTO bar code labels,
    // https://www.ibm.com/docs/en/dtl/2.11.3?topic=media-lto-bar-code-labels
    barcode_suffix_rule{.suffix = "L1", .generation = {tape_family::lto, 1}},
    barcode_suffix_rule{.suffix = "L2", .generation = {tape_family::lto, 2}},
    barcode_suffix_rule{.suffix = "L3", .generation = {tape_family::lto, 3}},
    barcode_suffix_rule{.suffix = "L4", .generation = {tape_family::lto, 4}},
    barcode_suffix_rule{.suffix = "L5", .generation = {tape_family::lto, 5}},
    barcode_suffix_rule{.suffix = "L6", .generation = {tape_family::lto, 6}},
    barcode_suffix_rule{.suffix = "L7", .generation = {tape_family::lto, 7}},
    barcode_suffix_rule{.suffix = "L8", .generation = {tape_family::lto, 8}},
    barcode_suffix_rule{.suffix = "L9", .generation = {tape_family::lto, 9}},
    barcode_suffix_rule{.suffix = "LA", .generation = {tape_family::lto, 10}},
    barcode_suffix_rule{.suffix = "M8", .generation = {tape_family::lto, 8}},
    barcode_suffix_rule{.suffix = "LT", .generation = {tape_family::lto, 3}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LU", .generation = {tape_family::lto, 4}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LV", .generation = {tape_family::lto, 5}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LW", .generation = {tape_family::lto, 6}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LX", .generation = {tape_family::lto, 7}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LY", .generation = {tape_family::lto, 8}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LZ", .generation = {tape_family::lto, 9}, .is_worm = true},
    barcode_suffix_rule{.suffix = "LH", .generation = {tape_family::lto, 10}, .is_worm = true},
    // StorageTek T10000. Source: mhvtl library_contents convention ("TA" =
    // T10000+); real StorageTek label conventions to be verified. Carries only
    // the family, not the generation.
    barcode_suffix_rule{.suffix = "TA", .generation = {tape_family::t10000, 0}},
};

// --- drive product strings (vendor-scoped) ---
inline constexpr std::array drive_products{
    // IBM LTO. Source: IBM TS4500 LTO specifications,
    // https://www.ibm.com/docs/en/ts4500-tape-library?topic=performance-lto-specifications
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD1", .generation = {tape_family::lto, 1}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD2", .generation = {tape_family::lto, 2}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD3", .generation = {tape_family::lto, 3}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD4", .generation = {tape_family::lto, 4}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD5", .generation = {tape_family::lto, 5}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD6", .generation = {tape_family::lto, 6}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD7", .generation = {tape_family::lto, 7}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD8", .generation = {tape_family::lto, 8}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD9", .generation = {tape_family::lto, 9}},
    drive_product_rule{.vendor_contains = "IBM", .product_token = "TD10", .generation = {tape_family::lto, 10}},
    // StorageTek T10000. Vendor reports "STK"; generations A..D map to 1..4.
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000A", .generation = {tape_family::t10000, 1}},
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000B", .generation = {tape_family::t10000, 2}},
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000C", .generation = {tape_family::t10000, 3}},
    drive_product_rule{.vendor_contains = "STK", .product_token = "T10000D", .generation = {tape_family::t10000, 4}},
};

// --- density codes (T10-registered) ---
inline constexpr std::array densities{
    // LTO. 0x5D is an LTO-8 drive writing an LTO-7 (Type M / M8) cartridge at
    // 9 TB; it maps to the LTO-8 format like 0x5E.
    density_rule{.code = 0x40, .generation = {tape_family::lto, 1}},
    density_rule{.code = 0x42, .generation = {tape_family::lto, 2}},
    density_rule{.code = 0x44, .generation = {tape_family::lto, 3}},
    density_rule{.code = 0x46, .generation = {tape_family::lto, 4}},
    density_rule{.code = 0x58, .generation = {tape_family::lto, 5}},
    density_rule{.code = 0x5A, .generation = {tape_family::lto, 6}},
    density_rule{.code = 0x5C, .generation = {tape_family::lto, 7}},
    density_rule{.code = 0x5D, .generation = {tape_family::lto, 8}}, // M8
    density_rule{.code = 0x5E, .generation = {tape_family::lto, 8}},
    density_rule{.code = 0x60, .generation = {tape_family::lto, 9}},
    // StorageTek T10000, confirmed on a T10000B drive via REPORT DENSITY
    // SUPPORT (0x4A "T1 - 500 GB", 0x4B "T1 - 1000 GB"). C/D to be added once
    // their codes are confirmed.
    density_rule{.code = 0x4A, .generation = {tape_family::t10000, 1}},
    density_rule{.code = 0x4B, .generation = {tape_family::t10000, 2}},
};

} // namespace

std::span<const barcode_prefix_rule> all_barcode_prefix_rules() noexcept {
    return barcode_prefixes;
}

std::span<const barcode_suffix_rule> all_barcode_suffix_rules() noexcept {
    return barcode_suffixes;
}

std::span<const drive_product_rule> all_drive_product_rules() noexcept {
    return drive_products;
}

std::span<const density_rule> all_density_rules() noexcept {
    return densities;
}

} // namespace tl::rules
